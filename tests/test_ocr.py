"""Runs tools/ocr_server.py with a stand-in OCR model and drives it with the plugin's own
network code (tests/test_net.cpp, compiled natively).
    python3 tests/test_ocr.py path/to/dict.bin
"""
import os, socket, subprocess, sys, tempfile, threading
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "tools"))
from PIL import Image
import mine, ocr_server

seen = []
def fake_model(img):
    seen.append(img.size)
    return "もう何も 食べられなかった。"

import json, time
from http.server import BaseHTTPRequestHandler, HTTPServer
notes = []
class Anki(BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def do_POST(self):
        req = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        a, p = req["action"], req.get("params", {})
        res, err = 1, None
        if a == "findNotes":
            res = list(range(1, len(notes) + 1))
        elif a == "notesInfo":
            res = [{"noteId": i, "fields": {k: {"value": v, "order": 0} for k, v in notes[i - 1]["fields"].items()}}
                   for i in p["notes"]]
        elif a == "modelFieldNames":
            res = list(mine.DEFAULT_CONFIG["anki"]["fields"]) if p["modelName"] == "Lapis" else None
            err = None if res else "model was not found: " + p["modelName"]
        elif a == "deckNames":
            res = ["Default", "Mining Deck"]
        elif a == "addNote":
            if any(n["fields"]["Expression"] == p["note"]["fields"]["Expression"] for n in notes):
                err = "cannot create note because it is a duplicate"
            else:
                notes.append(p["note"])
        body = json.dumps({"result": res, "error": err}).encode()
        self.send_response(200); self.send_header("Content-Length", str(len(body))); self.end_headers(); self.wfile.write(body)
anki_srv = HTTPServer(("127.0.0.1", 0), Anki)
threading.Thread(target=anki_srv.serve_forever, daemon=True).start()
mine.STATE_FILE = os.path.join(tempfile.mkdtemp(), "imported.json")
ocr_server.WAITING_DIR = os.path.join(tempfile.mkdtemp(), "waiting_cards")

s = socket.socket(); s.bind(("127.0.0.1", 0)); port = s.getsockname()[1]; s.close()
cfg = json.loads(json.dumps(mine.DEFAULT_CONFIG))
cfg["ocr"]["game_crops"] = {"0004000000123400": [0, 160, 400, 240]}
cfg["anki"]["url"] = f"http://127.0.0.1:{anki_srv.server_port}"
cfg["audio"]["enabled"] = False
cfg["dictionaries"] = {"folder": "", "glossary": [], "pitch": [], "frequency": []}
cfg["games"]["0004000000123400"] = "Test Game"
ready, stop = threading.Event(), threading.Event()
threading.Thread(target=ocr_server.serve, kwargs=dict(cfg=cfg, port=port, engine="fake", preload=False,
                 ready=ready, stop=stop, model=fake_model, log=lambda *a: print("  server:", *a)), daemon=True).start()
ready.wait(5)
bmp = os.path.join(tempfile.mkdtemp(), "shot - 000.bmp")
Image.new("RGB", (400, 480), (20, 20, 60)).save(bmp)
subprocess.run(["make", "-s", "-C", HERE, "test_net"], check=True)
line = ("2026-10-19 18:50:00\t0004000000123400\t宝箱\tたからばこ\t1. (n) treasure chest\tshot - 007.bmp"
        "\t宝箱\t\t4000\tこの先に宝箱があるらしいぞ。")
r = subprocess.run([os.path.join(HERE, "test_net"), str(port), bmp, sys.argv[1], line])
for _ in range(50):
    if len(notes) >= 2: break
    time.sleep(0.1)
for _ in range(20):
    if mine.row_key(mine.parse_log(line.encode())[0]) in mine.load_state(): break
    time.sleep(0.1)
notes = [n for n in notes if n["fields"]["Expression"] == "宝箱"] + [n for n in notes if n["fields"]["Expression"] != "宝箱"]
card_ok = (len(notes) == 2 and notes[0]["deckName"] == "Mining Deck"
           and notes[0]["fields"]["Sentence"] == "この先に<b>宝箱</b>があるらしいぞ。"
           and notes[0]["fields"]["Picture"].startswith("<img")
           and mine.row_key(mine.parse_log(line.encode())[0]) in mine.load_state())
print("in-game card made in Anki:", card_ok, notes[0]["fields"]["Sentence"] if notes else None)
import urllib.request
again = urllib.request.urlopen(urllib.request.Request(f"http://127.0.0.1:{port}/mine", data=(line + "\n").encode()), timeout=5).read().decode()
print("sending the same word again:", again.strip().replace(chr(10), " "))
card_ok = card_ok and "already" in again
# Select > Known words: the words of the Anki cards
known = urllib.request.urlopen(urllib.request.Request(f"http://127.0.0.1:{port}/known", data=b""), timeout=5).read().decode()
print("words of the Anki cards:", known.splitlines()[2:])
card_ok = card_ok and known.startswith("KNOWN1\n") and "宝箱" in known.splitlines()
# a word is only taken when its card can be made: else the 3DS keeps it
import urllib.error
def send(data, path="/mine"):
    try:
        with urllib.request.urlopen(urllib.request.Request(f"http://127.0.0.1:{port}{path}", data=data), timeout=10) as r:
            return r.status, r.read().decode()
    except urllib.error.HTTPError as e:
        return e.code, e.read().decode()
word = ("2026-12-17 10:00:00\t0004000000123400\t剣\tけん\t1. (n) sword\t\t剣\t\t1\t剣がある。\n").encode()
def refused(what, part, code=503):
    global card_ok
    before = len(notes)
    got = send(word)
    ok = got[0] == code and got[1].startswith("ERR\n") and part in got[1] and len(notes) == before
    print(("ok   " if ok else "FAIL ") + f"{what}: {got[0]} {got[1].strip()[:110]!r}")
    card_ok = card_ok and ok
a = cfg["anki"]
s = socket.socket(); s.bind(("127.0.0.1", 0)); closed = s.getsockname()[1]; s.close()
url, a["url"] = a["url"], f"http://127.0.0.1:{closed}"
refused("Anki closed", "Can't reach AnkiConnect")
a["url"], a["note_type"] = url, "Missing"
refused("no such note type", "model was not found")
a["note_type"], a["deck"] = "Lapis", "Missing"
refused("no such deck", 'no deck "Missing"')
a["deck"], fields = "mining deck", a["fields"]  # Anki's deck names ignore case
a["fields"] = {"Word": "{expression}"}
refused("another note type's fields", "fills the first field")
a["fields"] = fields
with open(mine.STATE_FILE, encoding="utf-8") as f: state = f.read()
with open(mine.STATE_FILE, "w", encoding="utf-8") as f: f.write(state[:20])
refused("a damaged imported.json", "imported.json", 500)
with open(mine.STATE_FILE, "w", encoding="utf-8") as f: f.write(state)
# a request cut off partway (Wi-Fi lost) isn't half a word; a length that isn't a number isn't a crash
for what, length, body in (("a request cut off partway", len(word), word[:60]), ("a bad Content-Length", "abc", b"x")):
    with socket.create_connection(("127.0.0.1", port)) as c:
        c.settimeout(5)
        c.sendall(f"POST /mine HTTP/1.1\r\nHost: x\r\nContent-Length: {length}\r\n\r\n".encode() + body)
        c.shutdown(socket.SHUT_WR)
        ok = c.recv(1000).startswith(b"HTTP/1.1 400")
    print(("ok   " if ok else "FAIL ") + what + ": refused"); card_ok = card_ok and ok
# the same word sent twice before its card is made: one card, also where Anki allows duplicates
made = []
real_make = mine.make_card
def slow_make(cfg_, enricher, row, *rest, **kw):
    made.append(row["expression"]); time.sleep(0.3)
    return real_make(cfg_, enricher, row, *rest, **kw)
mine.make_card = slow_make
got = [send(word) for _ in range(2)]
for _ in range(50):
    if any(n["fields"]["Expression"] == "剣" for n in notes) and "|剣" in "".join(mine.load_state()): break
    time.sleep(0.1)
time.sleep(0.5)
mine.make_card = real_make
ok = [g[1].startswith("OK") for g in got] == [True, True] and made == ["剣"]
print(("ok   " if ok else "FAIL ") + f"sent twice while waiting: made once ({made})"); card_ok = card_ok and ok
# imported.json, read and written by several threads at once
bad = []
def marks(k):
    for i in range(50):
        try:
            mine.mark_done({"time": f"{k}-{i}", "title_id": "T", "expression": "e"}); mine.load_state()
        except ValueError as e: bad.append(e)
ts = [threading.Thread(target=marks, args=(k,)) for k in range(4)]
[t.start() for t in ts]; [t.join() for t in ts]
ok = not bad and sum("|T|e" in x for x in mine.load_state()) == 200
print(("ok   " if ok else "FAIL ") + f"imported.json from four threads: {len(bad)} errors, nothing lost"); card_ok = card_ok and ok
# pick_crop.py's Test button: X-Crop overrides the configured box
import urllib.request
req = urllib.request.Request(f"http://127.0.0.1:{port}/ocr", data=open(bmp, "rb").read(),
                             headers={"X-Title-Id": "0004000000123400", "X-Crop": "10,20,110,60"})
reply = urllib.request.urlopen(req, timeout=10).read().decode()
stop.set()
last = os.path.join(os.path.dirname(ocr_server.__file__), "cache", "last_screens", "0004000000123400.png")
had_last = os.path.exists(last)
if had_last: os.remove(last)
print("server cropped to the game's text box:", seen, "| last screen saved for pick_crop:", had_last)
ok = (r.returncode == 0 and seen == [(400, 80), (400, 80), (100, 40)] and reply.startswith("KOTOBA1") and had_last
      and card_ok)
print("ALL PASSED" if ok else "FAILED")
sys.exit(0 if ok else 1)
