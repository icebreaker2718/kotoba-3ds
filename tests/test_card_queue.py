"""Make Anki cards: a word the PC said "OK" to is never lost. Runs tools/ocr_server.py as its own process against a
stand-in AnkiConnect, kills it with words still waiting, closes Anki partway, and checks every word gets one card.
    python3 tests/test_card_queue.py
Then once more with a server that has no Pillow."""
import base64, io, json, os, shutil, socket, subprocess, sys, tempfile, threading, time, urllib.error, urllib.request
from http.server import BaseHTTPRequestHandler, HTTPServer
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.join(HERE, "..", "tools")
sys.path.insert(0, TOOLS)
import mine  # noqa: E402

NO_PILLOW = os.environ.get("NO_PILLOW") == "1"  # the server's side only
fails = 0


def check(ok, what):
    global fails
    print(("ok   " if ok else "FAIL ") + what)
    fails += not ok


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


notes, media, refuse, slow, closing = [], {}, set(), [0.0], threading.Event()


class Anki(BaseHTTPRequestHandler):
    def log_message(self, *a): pass

    def do_POST(self):
        req = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        a, p, res, err = req["action"], req.get("params", {}), 1, None
        if a == "modelFieldNames":
            res = list(mine.DEFAULT_CONFIG["anki"]["fields"])
        elif a == "deckNames":
            res = ["Mining Deck"]
        elif a == "storeMediaFile":
            media[p["filename"]] = base64.b64decode(p["data"])
        elif a == "addNote":
            if closing.wait(slow[0]):  # Anki closed over it: no card, no answer
                return
            w = p["note"]["fields"]["Expression"]
            if w in refuse:
                err = "something Anki doesn't like"
            elif any(n["fields"]["Expression"] == w for n in notes):
                err = "cannot create note because it is a duplicate"
            else:
                notes.append(p["note"])
        body = json.dumps({"result": res, "error": err}).encode()
        try:
            self.send_response(200); self.send_header("Content-Length", str(len(body))); self.end_headers()
            self.wfile.write(body)
        except OSError:
            pass  # the server was killed while it waited


anki_port, anki = free_port(), None


def anki_open():
    global anki
    closing.clear()
    anki = HTTPServer(("127.0.0.1", anki_port), Anki)
    threading.Thread(target=anki.serve_forever, daemon=True).start()


def anki_close():
    closing.set()
    anki.shutdown()
    anki.server_close()


work = tempfile.mkdtemp()
cfg = json.loads(json.dumps(mine.DEFAULT_CONFIG))
cfg["anki"]["url"] = f"http://127.0.0.1:{anki_port}"
cfg["audio"]["enabled"] = False
cfg["dictionaries"] = {"folder": "", "glossary": [], "pitch": [], "frequency": []}
with open(os.path.join(work, "config.json"), "w", encoding="utf-8") as f:
    json.dump(cfg, f)
waiting = os.path.join(work, "waiting_cards")
port, server, logs = free_port(), None, []
RUN = """import sys, os, json
if os.environ.get("NO_PILLOW") == "1":
    sys.modules["PIL"] = None  # import PIL: ImportError
sys.path.insert(0, sys.argv[1])
import mine, ocr_server
w = sys.argv[2]
mine.STATE_FILE = os.path.join(w, "imported.json")
ocr_server.WAITING_DIR = os.path.join(w, "waiting_cards")
ocr_server.CardMaker.RETRY = 0.2
cfg = json.load(open(os.path.join(w, "config.json"), encoding="utf-8"))
ocr_server.serve(cfg, int(sys.argv[3]), log=lambda *a: print(*a, flush=True))
"""


def start():
    global server
    out = open(os.path.join(work, f"log{len(logs)}.txt"), "w+", encoding="utf-8")
    logs.append(out)
    server = subprocess.Popen([sys.executable, "-c", RUN, TOOLS, work, str(port)], stdout=out, stderr=out,
                              env=dict(os.environ, PYTHONIOENCODING="utf-8"))
    for _ in range(100):
        try:
            urllib.request.urlopen(f"http://127.0.0.1:{port}/ping", timeout=1).read()
            return
        except OSError:
            time.sleep(0.1)
    raise SystemExit("the server didn't start:\n" + log())


def log():
    with open(logs[-1].name, encoding="utf-8") as f:
        return f.read()


def kill():
    server.kill()  # as when the window is closed: no goodbye
    server.wait()


def post(path, data, shot=""):
    r = urllib.request.Request(f"http://127.0.0.1:{port}{path}", data=data,
                               headers={"X-Title-Id": "0004000000123400", "X-Shot-Name": shot})
    try:
        with urllib.request.urlopen(r, timeout=10) as x:
            return x.read().decode()
    except urllib.error.HTTPError as e:
        return e.read().decode()


def send(i, word):
    """As SendWordToPc in main.cpp."""
    shot = f"shot{i}.qoi"
    line = f"2026-12-17 10:00:{i:02d}\t0004000000123400\t{word}\tよみ\t1. (n) x\t{shot}\t{word}\t\t1\tこれは{word}だ。\n".encode()
    r = post("/mine", line, shot)
    if r.startswith("NEED_SHOT"):
        b = io.BytesIO()
        if NO_PILLOW:  # as the plugin sends it: one pixel, then runs of it
            n = 400 * 240 - 1
            b.write(b"qoif" + (400).to_bytes(4, "big") + (240).to_bytes(4, "big") + b"\x03\x00" +
                    bytes((0xFE, i * 20, 40, 200)) + b"\xfd" * (n // 62) + bytes([0xC0 + n % 62 - 1]) + bytes(7) + b"\x01")
        else:
            Image.new("RGB", (400, 240), (i * 20, 40, 200)).save(b, "PNG")
        check(post("/shot", b.getvalue(), shot).startswith("OK"), f"screenshot {i} taken")
        r = post("/mine", line, shot)
    return r


def wait(cond, secs=15):
    end = time.time() + secs
    while time.time() < end:
        if cond():
            return True
        time.sleep(0.05)
    return False


def files():
    return sorted(os.listdir(waiting)) if os.path.isdir(waiting) else []


words = ["犬", "猫", "鳥", "魚", "馬"]
made = lambda: [n["fields"]["Expression"] for n in notes]
try:
    anki_open()
    slow[0] = 0.6
    start()
    got = [send(i, w) for i, w in enumerate(words)]
    check(all(g.startswith("OK") for g in got), "five words taken")
    wait(lambda: len(made()) >= 1)
    kill()
    time.sleep(0.8)  # what Anki was doing when the window closed
    n = len(made())
    check(0 < n < 5 and len([f for f in files() if f.endswith(".json")]) >= 5 - n,
          f"window closed partway: {n} of 5 made, the others on disk ({len(files())} files)")
    with open(os.path.join(waiting, "00000000000000_bad.json"), "w") as f:
        f.write('{"time": "20')  # not ours: names written by submit() are whole
    slow[0] = 0
    start()
    check(wait(lambda: len(made()) == 5 and len(files()) == 1), "started again: the rest are made, nothing left on disk")
    check(made() == words, f"each once, in the order they were saved: {made()}")
    pics = [media.get(n["fields"]["Picture"].split('"')[1]) for n in notes]
    colours = [Image.open(io.BytesIO(p)).convert("RGB").getpixel((5, 5)) if p else None for p in pics]
    check(all(c and abs(c[0] - i * 20) < 12 for i, c in enumerate(colours)), f"each with its own screenshot {colours}")
    ends = {n["fields"]["Picture"].split('"')[1].rsplit(".")[-1] for n in notes}
    check(ends == {"png" if NO_PILLOW else "webp"} and ("Pillow isn't installed" in log()) == NO_PILLOW, f"pictures are {ends}")
    check("couldn't read" in log() and "from last time have no card yet" in log(), "a damaged file is named and skipped")
    os.remove(os.path.join(waiting, "00000000000000_bad.json"))
    check(send(0, "犬") == "OK\nalready a card\n", "a word that has its card: says so")

    # Anki closed while words wait: kept, and made once it is open again, without a restart
    slow[0] = 3  # so that Anki closes over the second card at the latest
    check(send(5, "牛").startswith("OK") and send(6, "羊").startswith("OK"), "two more taken")
    time.sleep(0.1)
    anki_close()
    said = wait(lambda: "waiting for their cards" in log())
    check(said, "Anki closed: the server says the words wait" + ("" if said else f" (made {made()}, on disk {files()})\n{log()}"))
    check(send(6, "羊").startswith("OK") or "羊" in made(), "a waiting word sent again: taken, not refused")
    check(send(7, "豚").startswith("ERR"), "a new word is refused: the 3DS keeps it")
    anki_open()
    slow[0] = 0
    check(wait(lambda: not files()) and sorted(made()[5:]) == sorted(["牛", "羊"]), f"Anki open again: both made once {made()[5:]}")

    # a word Anki refuses: kept for the next start, the others go on
    refuse.add("狐")
    check(send(8, "狐").startswith("OK") and send(9, "狸").startswith("OK"), "one Anki will refuse, and one after it")
    check(wait(lambda: "狸" in made()) and wait(lambda: len(files()) == 2), "the refused one stays on disk, the next is made")
    refuse.clear()
    kill()
    start()
    check(wait(lambda: not files()) and made().count("狐") == 1, "made at the next start")
    kill()

    # a card made just before the window closed, its files still there: no second one
    os.makedirs(waiting, exist_ok=True)
    row = dict(zip(mine.COLUMNS, ["2026-12-17 10:00:08", "0004000000123400", "狐"] + [""] * 7))
    with open(os.path.join(waiting, "20261217100008_x.json"), "w", encoding="utf-8") as f:
        json.dump(row, f)
    before = len(notes)
    start()
    check(wait(lambda: not files()) and len(notes) == before and "added" not in log(), "has its card already: only tidied up")
finally:
    if server and server.poll() is None:
        kill()
    if fails:
        print(log())
    for f in logs:
        f.close()
    shutil.rmtree(work, ignore_errors=True)
if not NO_PILLOW:
    print("--- the same without Pillow", flush=True)
    fails += subprocess.run([sys.executable, os.path.abspath(__file__)], env=dict(os.environ, NO_PILLOW="1")).returncode
print(f"{fails} FAILED" if fails else "ALL PASSED")
sys.exit(1 if fails else 0)
