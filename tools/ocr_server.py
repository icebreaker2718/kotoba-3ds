#!/usr/bin/env python3
"""
ocr_server.py - the PC side of the Kotoba3DS plugin: makes Anki cards of the words you saved
(Select > Make Anki cards) and sends the words of your Anki cards (Select > Known words).

Run it on your PC with Anki open, on the same Wi-Fi as the 3DS:

    py -3.12 tools\\ocr_server.py

The plugin finds it automatically on your home network (or type the address shown below under
"PC" in the plugin's menu). The 3DS reads the screen itself: no OCR runs here, whatever the name says.

Uses the same config.json as mine.py. Better with: pip install pillow (smaller screenshots on the cards)
"""
import argparse
import json
import os
import re
import socket
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

PORT = 7331
DISCOVERY_ASK = b"KOTOBA3DS?"
DISCOVERY_REPLY = b"KOTOBA3DS!"
MAX_BODY = 4 * 1024 * 1024

# ---------------------------------------------------------------------------
# screenshots
# ---------------------------------------------------------------------------
def decode_screen(data):
    """A screenshot as an RGB image (the top screen, the touchscreen, or both, as the plugin saved
    it), from the plugin's compact RGB565 upload (a BMP of an older version) or any image file."""
    import mine
    import picture
    if data.startswith(b"K3RGB565 "):
        nl = data.index(b"\n")
        w, h = (int(v) for v in data[9:nl].split())
        picture.check_size(w, h)
        if picture.pillow_missing():
            return picture.rgb565(w, h, data[nl + 1:])
        from PIL import Image
        return Image.frombytes("RGB", (w, h), data[nl + 1:nl + 1 + w * h * 2], "raw", "BGR;16")
    return mine.open_screenshot(data)


class Shots:
    """The last screenshots the 3DS sent, so that another word of the same one needn't send it again."""

    def __init__(self, cfg):
        self.cfg = cfg
        self.lock = threading.Lock()
        self.shots = {}

    def remember(self, title_id, shot_name, img):
        if not shot_name:
            return
        with self.lock:
            self.shots[(title_id, shot_name)] = img
            while len(self.shots) > 30:
                self.shots.pop(next(iter(self.shots)))

    def screenshot(self, title_id, shot_name):
        with self.lock:
            return self.shots.get((title_id, shot_name))


# ---------------------------------------------------------------------------
# in-game card creation
# ---------------------------------------------------------------------------
WAITING_DIR = os.path.join(HERE, "waiting_cards")


class CardMaker:
    """Makes Anki cards for words saved on the 3DS, one at a time in the background.

    The 3DS may forget a word once it is told "OK", so a word is on disk (waiting_cards/: its line as .json, its
    screenshot as .png) before that and until it has its card: closing this window loses nothing, the next start
    goes on with them."""
    RETRY = 15  # seconds between tries while Anki is closed
    TRIES = 3   # for one word, when Anki goes away while its card is made

    def __init__(self, shots, log):
        import queue
        self.shots, self.log = shots, log
        self.jobs = queue.Queue()
        self.enricher = None
        self.lock = threading.Lock()
        self.waiting = {}  # row_key -> file name (without extension) of the words in the queue
        self._load()
        threading.Thread(target=self._run, daemon=True).start()

    @staticmethod
    def _name(row):
        import hashlib
        import mine
        # in the order the words were saved
        return (re.sub(r"[^0-9]", "", row["time"])[:14] + "_" +
                hashlib.sha1(mine.row_key(row).encode("utf-8")).hexdigest()[:16])

    def _load(self):
        """The words of last time that have no card yet."""
        if not os.path.isdir(WAITING_DIR):
            return
        import mine
        for n in sorted(os.listdir(WAITING_DIR)):
            if not n.endswith(".json"):
                continue
            path = os.path.join(WAITING_DIR, n)
            try:
                with open(path, encoding="utf-8") as f:
                    got = json.load(f)
                row = {c: str(got.get(c, "")) for c in mine.COLUMNS}
            except (OSError, ValueError, AttributeError) as e:
                self.log(f"WARNING: couldn't read {path}: {e}")
                continue
            img = None
            if os.path.exists(path[:-5] + ".png"):
                try:
                    with open(path[:-5] + ".png", "rb") as f:
                        img = mine.open_screenshot(f.read())
                except Exception as e:
                    self.log(f"WARNING: {row['expression']}: its screenshot can't be read, the card gets none ({e})")
            self.waiting[mine.row_key(row)] = n[:-5]
            self.jobs.put((row, img))
        if self.waiting:
            self.log(f"{len(self.waiting)} word(s) from last time have no card yet: making them now.")

    def has(self, row):
        """Whether the word is in the queue already."""
        import mine
        with self.lock:
            return mine.row_key(row) in self.waiting

    def submit(self, row, img):
        """Puts the word on disk and in the queue. OSError when it can't be written: it isn't taken then."""
        import mine
        key, name = mine.row_key(row), self._name(row)
        with self.lock:
            if key in self.waiting:
                return
            os.makedirs(WAITING_DIR, exist_ok=True)
            path = os.path.join(WAITING_DIR, name)
            if img is not None:
                img.save(path + ".png")
            with open(path + ".tmp", "w", encoding="utf-8") as f:
                json.dump(row, f, ensure_ascii=False, indent=1)
            os.replace(path + ".tmp", path + ".json")  # last, and whole: a word that is there is complete
            self.waiting[key] = name
        self.jobs.put((row, img))

    def _finished(self, row, has_card):
        """Out of the queue. Without a card its files stay, for the next start."""
        import mine
        with self.lock:
            name = self.waiting.pop(mine.row_key(row), None)
            if has_card and name:
                for ext in (".json", ".png"):
                    try:
                        os.remove(os.path.join(WAITING_DIR, name + ext))
                    except FileNotFoundError:
                        pass
                    except OSError as e:
                        self.log(f"  (couldn't remove {name + ext} from waiting_cards: {e})")

    def _prepare(self):
        """At start: opens the dictionaries (indexing them the first time) and says what cards
        will get, with a warning when there are no definitions or pitch accent to add."""
        import mine
        try:
            self.enricher = mine.Enricher(self.shots.cfg, log=self.log)
        except Exception as e:
            self.log(f"WARNING: could not open the dictionaries: {type(e).__name__}: {e}")
            return
        e, d = self.enricher, self.shots.cfg.get("dictionaries", {})
        names = lambda items: ", ".join(x.title for x in items) or "none"
        self.log(f"Cards get: definitions {names(e.glossaries)}; pitch accent {names(e.pitches)}; "
                 f"frequency {names(e.freqs)}.")
        folder = mine._resolve(d.get("folder") or "dictionaries")
        if not e.glossaries:
            self.log("WARNING: no Yomitan definitions dictionary (e.g. jitendex-yomitan.zip) found in "
                     f"{folder}: cards get only the 3DS's short definition. Put the zip there (don't "
                     "unzip it), or list its path under dictionaries.glossary in config.json, then restart.")
        if not e.pitches:
            self.log(f"WARNING: no pitch accent dictionary found in {folder}: cards get no pitch accent.")

    def _wait_for_anki(self):
        """Until a card can be made (Anki open, its note type and deck there)."""
        import mine
        said = None
        while True:
            try:
                return mine.check_anki(self.shots.cfg)
            except mine.AnkiError as e:
                if str(e) != said:
                    said = str(e)
                    self.log(f"{said}\n  {len(self.waiting)} word(s) are waiting for their cards. They are kept on this "
                             "PC, also when you close this window, and made when Anki is ready.")
            time.sleep(self.RETRY)

    def _make(self, row, img):
        """One word. -> whether it has its card."""
        import mine
        if mine.is_done(row, mine.load_state()):  # made already: closed before its files were removed
            return True
        for _ in range(self.TRIES):
            self._wait_for_anki()
            cfg = self.shots.cfg
            if self.enricher is None:
                self.enricher = mine.Enricher(cfg, log=self.log)
            result = mine.make_card(cfg, self.enricher, row, img, log=self.log)
            if result in ("added", "duplicate"):
                mine.mark_done(row)
                return True
            if result != "unreachable":
                break
        return False

    def _run(self):
        import mine
        import queue
        self._prepare()
        while True:
            try:  # while idle, cards Anki wouldn't let be flagged (open in an editor) are tried again
                row, img = self.jobs.get(timeout=15 if mine.PENDING_FLAGS else None)
            except queue.Empty:
                try:
                    mine.retry_flags(self.shots.cfg, log=self.log)
                except Exception:
                    pass
                continue
            has_card = False
            try:
                has_card = self._make(row, img)
            except Exception as e:  # never kill the worker
                self.log(f"  card for {row.get('expression')} failed: {type(e).__name__}: {e}")
            if not has_card:
                self.log("  (No card yet: the word is kept on this PC and tried again the next time you start this.)")
            self._finished(row, has_card)


# ---------------------------------------------------------------------------
# HTTP + discovery
# ---------------------------------------------------------------------------
def make_handler(shots, log, maker=None):
    class Handler(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"

        def log_message(self, fmt, *args):
            pass

        def _send(self, code, body):
            data = body.encode("utf-8")
            self.send_response(code)
            self.send_header("Content-Type", "text/plain; charset=utf-8")
            self.send_header("Content-Length", str(len(data)))
            self.send_header("Connection", "close")
            self.end_headers()
            self.wfile.write(data)

        def do_GET(self):
            if self.path.startswith("/ping"):
                self._send(200, "KOTOBA3DS\n")
            else:
                self._send(404, "ERR\nnot found\n")

        def _body(self):
            """The request's body, whole, or None (none, too big, or the connection was lost partway)."""
            try:
                n = int(self.headers.get("Content-Length") or 0)
            except ValueError:
                return None
            if n <= 0 or n > MAX_BODY:
                return None
            body = b""
            while len(body) < n:
                part = self.rfile.read(n - len(body))
                if not part:
                    return None
                body += part
            return body

        def do_POST(self):
            if self.path.startswith("/shot"):
                return self._post_shot()
            if self.path.startswith("/mine"):
                return self._post_mine()
            if self.path.startswith("/known"):
                return self._post_known()
            if self.path.startswith("/ocr"):  # plugin versions before the 3DS read the screen itself
                self._body()  # taken in first: an answer in the middle of the upload only looks like a lost connection
                return self._send(404, "ERR\nthe PC no longer reads the screen: update the plugin on the 3DS\n")
            self._send(404, "ERR\nnot found\n")

        def _post_shot(self):
            body = self._body()
            if body is None:
                return self._send(400, "ERR\nbad image size\n")
            try:
                img = decode_screen(body)
            except Exception as e:
                return self._send(400, f"ERR\nthe PC couldn't read the screenshot: {e}\n")
            shots.remember(self.headers.get("X-Title-Id", "").upper(), self.headers.get("X-Shot-Name", ""), img)
            self._send(200, "OK\n")

        def _post_known(self):
            import mine
            try:
                words = mine.known_words(shots.cfg, log=lambda m: None)
            except mine.AnkiError as e:
                return self._send(503, f"ERR\n{e}\n")
            log(f"[{time.strftime('%H:%M:%S')}] sent the words of your Anki cards: {len(words)}")
            self._send(200, "KNOWN1\n" + mine.known_text(words))

        def _post_mine(self):
            import mine
            if maker is None:
                return self._send(503, "ERR\ncard creation is off\n")
            body = self._body()
            if body is None:
                return self._send(400, "ERR\nempty\n")
            rows = mine.parse_log(body)
            if not rows:
                return self._send(400, "ERR\nno word in request\n")
            row = rows[0]
            row["title_id"] = row["title_id"].upper()
            try:
                if mine.is_done(row, mine.load_state()):
                    return self._send(200, "OK\nalready a card\n")
            except ValueError:  # cut off while an older version wrote it
                log("imported.json is damaged: delete it (words that have cards already won't get a second one).")
                return self._send(500, "ERR\nimported.json on the PC is damaged: delete it and try again\n")
            if maker.has(row):  # sent again before its card was made
                return self._send(200, "OK\nqueued\n")
            try:  # "OK" lets the 3DS take the word off Saved words: not when no card can be made
                mine.check_anki(shots.cfg)
            except mine.AnkiError as e:
                log(f"{row['expression']}: no card: {e}")
                return self._send(503, f"ERR\n{e}\n")
            img = None
            if row["screenshot"]:
                img = shots.screenshot(row["title_id"], row["screenshot"])
                if img is None:
                    return self._send(200, "NEED_SHOT\n")
            try:
                maker.submit(row, img)
            except OSError as e:
                log(f"{row['expression']}: couldn't be written to {WAITING_DIR}: {e}")
                return self._send(500, "ERR\nthe PC couldn't keep the word (is its disk full?)\n")
            log(f"[{time.strftime('%H:%M:%S')}] making card: {row['expression']}【{row['reading']}】")
            self._send(200, "OK\nqueued\n")

    return Handler


def discovery_responder(port, log, stop):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    try:
        s.bind(("", port))
    except OSError as e:
        log(f"(automatic discovery unavailable: {e})")
        return
    s.settimeout(0.5)
    while not stop.is_set():
        try:
            data, addr = s.recvfrom(256)
        except socket.timeout:
            continue
        except OSError:
            break
        if data.strip() == DISCOVERY_ASK:
            s.sendto(DISCOVERY_REPLY + b" " + str(port).encode(), addr)
            log(f"3DS at {addr[0]} found this PC")


def local_ips():
    ips = set()
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.connect(("10.255.255.255", 1))
        ips.add(s.getsockname()[0])
        s.close()
    except OSError:
        pass
    try:
        for info in socket.getaddrinfo(socket.gethostname(), None, socket.AF_INET):
            ips.add(info[4][0])
    except OSError:
        pass
    return sorted(ip for ip in ips if not ip.startswith("127."))


def serve(cfg, port=PORT, log=print, ready=None, stop=None, cards=True):
    shots = Shots(cfg)
    maker = CardMaker(shots, log) if cards else None
    stop = stop or threading.Event()
    threading.Thread(target=discovery_responder, args=(port, log, stop), daemon=True).start()
    class Server(ThreadingHTTPServer):
        def handle_error(self, request, client_address):
            err = sys.exc_info()[1]
            if isinstance(err, (ConnectionResetError, ConnectionAbortedError, BrokenPipeError)):
                log(f"{client_address[0]} connected but closed the connection before sending anything")
            else:
                super().handle_error(request, client_address)

    httpd = Server(("0.0.0.0", port), make_handler(shots, log, maker))
    httpd.timeout = 0.5
    ips = local_ips()
    log(f"Kotoba3DS OCR server ready on port {port}.")
    log("Address for the plugin: " + (", ".join(f"{ip}:{port}" for ip in ips) or f"<this PC's IP>:{port}"))
    log("(If Windows asks, allow Python on private networks.)  Ctrl+C to stop.")
    if maker:
        import mine
        mine.pillow_note(log)
        log("On the 3DS: Select > Make Anki cards sends your saved words here (keep Anki open);")
        log("Select > Known words gets the words of your Anki cards (green in lookups).")
    if ready:
        ready.set()
    try:
        while not stop.is_set():
            httpd.handle_request()
    finally:
        httpd.server_close()
        stop.set()
        if maker and maker.waiting:
            log(f"{len(maker.waiting)} word(s) have no card yet: they are kept, and made the next time you start this.")


def main():
    import mine
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--config", default=os.path.join(HERE, "config.json"))
    ap.add_argument("--port", type=int, default=PORT)
    ap.add_argument("--no-cards", action="store_true", help="make no cards here (later, with mine.py): only send the words of your Anki cards")
    a = ap.parse_args()
    cfg = mine.load_config(a.config) or json.loads(json.dumps(mine.DEFAULT_CONFIG))
    try:
        serve(cfg, a.port, cards=not a.no_cards)
    except KeyboardInterrupt:
        print("stopped")


if __name__ == "__main__":
    main()
