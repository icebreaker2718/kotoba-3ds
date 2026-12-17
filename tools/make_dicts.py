#!/usr/bin/env python3
"""
make_dicts.py - makes the 3DS's dictionary files from the Yomitan dictionaries in one folder. No options needed:

  1. Put Yomitan dictionary .zip files in tools/dictionaries/ (the folder mine.py reads for Anki cards too):
     term dictionaries (Jitendex, JMnedict, DOJG...), pitch accent (Kanjium, NHK...) and frequency (JPDB, BCCWJ...).
  2. Run `python tools/make_dicts.py` (on Windows: double-click "Make 3DS dictionaries.bat").

Each zip is recognized by what's in it: a term dictionary becomes a .ktd file, a pitch accent or frequency
dictionary a .ktm file, named after the dictionary (Jitendex.org -> jitendex.ktd). They're made in
tools/dictionaries/for-3ds/, only when a zip is new or changed (or these tools are). Term dictionaries list common
words first by a frequency dictionary in the folder (JPDB's when there is one).

Nothing is copied to the SD card: copy the files you want from for-3ds/ to SD:/3ds/kotoba3ds/dicts/ yourself. The
plugin opens the first .ktd there by file name, and Select switches to the next.

  --folder DIR   the zips' folder (default: mine.py's config.json "dictionaries" folder, else tools/dictionaries)
  --rebuild      make every file again
"""
import argparse
import hashlib
import json
import os
import re
import struct
import subprocess
import sys
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import yomitan  # noqa: E402

OUT_DIR = "for-3ds"
STATE = "made.json"


def say(msg=""):
    print(msg, flush=True)


# ---------------------------------------------------------------------------
# the zips
# ---------------------------------------------------------------------------
def clean_title(title):
    """The dictionary's name as build_dict.py writes it into the file: without a trailing [revision] or ㋕."""
    t = re.sub(r"\s*\[[^\]]*\]\s*$", "", title or "")
    return re.sub(r"\s*㋕", "", t).strip()


def slug(text):
    text = re.sub(r"\.(org|com|net|io)$", "", (text or "").strip(), flags=re.I)  # Jitendex.org -> jitendex
    s = re.sub(r"[^a-z0-9]+", "-", text.lower()).strip("-")
    return s[:40].strip("-")


def zip_signature(path):
    st = os.stat(path)
    return [st.st_size, st.st_mtime_ns]


def tools_signature():
    """A change to the converter makes every file again."""
    h = hashlib.sha256()
    for name in ("build_dict.py", "yomitan.py"):
        with open(os.path.join(HERE, name), "rb") as f:
            h.update(f.read())
    return h.hexdigest()[:16]


def classify(path):
    """-> (kind, title, problem): kind 'terms', 'pitch', 'freq' or None (problem says why)."""
    name = os.path.basename(path)
    try:
        with zipfile.ZipFile(path) as z:
            names = [n.split("/")[-1] for n in z.namelist()]
    except (zipfile.BadZipFile, OSError) as e:
        return None, "", f"not a zip file that can be read ({e})"
    if "index.json" not in names:
        inner = [n for n in names if n.lower().endswith(".zip")]
        if inner:
            return None, "", "holds other .zip files: extract those into this folder"
        return None, "", "not a Yomitan dictionary (no index.json)"
    try:
        kind = yomitan.dictionary_kind(path)
        title = clean_title(yomitan.read_index(path).get("title", "")) or os.path.splitext(name)[0]
    except Exception as e:  # a broken bank or index
        return None, "", f"could not be read ({e})"
    if kind == "unknown":
        if any(n.startswith("kanji_bank_") for n in names):
            return None, title, "a kanji dictionary: the plugin looks up words, not single kanji"
        return None, title, "has no terms, pitch accent or frequency data the plugin uses"
    return kind, title, ""


def pick_frequency(freqs):
    """The frequency dictionary that orders term dictionaries' words: JPDB's when there is one (the ranks Jitendex
    is built with), else the first by file name."""
    if not freqs:
        return None
    jpdb = [f for f in freqs if re.search(r"jpdb", f["title"] + " " + f["name"], re.I)]
    return sorted(jpdb or freqs, key=lambda f: f["name"].lower())[0]


# ---------------------------------------------------------------------------
# the files' own names
# ---------------------------------------------------------------------------
def file_title(path):
    """The dictionary's name inside a .ktd (version 3) or .ktm file, or None."""
    try:
        with open(path, "rb") as f:
            head = f.read(64)
            if head[:4] == b"KTB1" and len(head) >= 64 and struct.unpack_from("<I", head, 4)[0] >= 3:
                off = struct.unpack_from("<I", head, 60)[0]
            elif head[:4] == b"KTM1" and len(head) >= 36:
                off = struct.unpack_from("<I", head, 32)[0]
            else:
                return None
            f.seek(off)
            raw = f.read(512)
    except OSError:
        return None
    return raw.split(b"\0", 1)[0].decode("utf-8", "replace")


# ---------------------------------------------------------------------------
def default_folder():
    cfg = os.path.join(HERE, "config.json")
    folder = "dictionaries"
    if os.path.exists(cfg):
        try:
            with open(cfg, encoding="utf-8") as f:
                folder = (json.load(f).get("dictionaries") or {}).get("folder") or folder
        except (OSError, ValueError, AttributeError):
            pass
    folder = os.path.expanduser(folder)
    return folder if os.path.isabs(folder) else os.path.join(HERE, folder)


def build(item, freq, out):
    """Runs build_dict.py for one zip into out (through a .part file). True when it worked."""
    tmp = out + ".part"
    cmd = [sys.executable, os.path.join(HERE, "build_dict.py")]
    if item["kind"] == "terms":
        cmd += ["--yomitan", item["path"], "--dicts-out", tmp]
        if freq:
            cmd += ["--freq", freq["path"]]
    else:
        cmd += ["--meta", item["path"], "--meta-out", tmp]
    r = subprocess.run(cmd)
    if r.returncode != 0 or not os.path.exists(tmp):
        try:
            os.remove(tmp)
        except OSError:
            pass
        return False
    os.replace(tmp, out)
    return True


def main(argv=None):
    for s in (sys.stdout, sys.stderr):
        try:
            s.reconfigure(errors="replace")
        except (AttributeError, ValueError):
            pass
    ap = argparse.ArgumentParser(description="Makes the 3DS's dictionary files from the Yomitan zips in one folder "
                                             "(the SD card is left alone).")
    ap.add_argument("--folder", help="the folder with the Yomitan .zip files (default: tools/dictionaries)")
    ap.add_argument("--rebuild", action="store_true", help="make every file again")
    a = ap.parse_args(argv)

    folder = os.path.abspath(os.path.expanduser(a.folder)) if a.folder else default_folder()
    os.makedirs(folder, exist_ok=True)
    out_dir = os.path.join(folder, OUT_DIR)
    zips = sorted((n for n in os.listdir(folder) if n.lower().endswith(".zip")), key=str.lower)
    if not zips:
        say(f"No dictionaries yet. Put Yomitan dictionary .zip files in\n  {folder}\nand run this again.")
        say("Term dictionaries (Jitendex: https://jitendex.org, JMnedict...), pitch accent (Kanjium...) and frequency "
            "(JPDB...) all work.")
        return 1

    items = []
    say(f"Dictionaries in {folder}:")
    for n in zips:
        path = os.path.join(folder, n)
        kind, title, problem = classify(path)
        if not kind:
            say(f"  {n}: skipped - {problem}")
            continue
        items.append({"name": n, "path": path, "kind": kind, "title": title})
        say(f"  {n}: {title} ({ {'terms': 'term dictionary', 'pitch': 'pitch accent', 'freq': 'frequency'}[kind] })")
    if not items:
        say("Nothing to make.")
        return 1

    freq = pick_frequency([i for i in items if i["kind"] == "freq"])
    terms = [i for i in items if i["kind"] == "terms"]
    if terms and freq:
        say(f"Words are listed most common first by {freq['title']}.")
    elif terms:
        say("No frequency dictionary in the folder (JPDB's, say): words with the same spelling are listed in the "
            "dictionary's own order.")
    if terms and not (has_jamdict()):
        say("Note: the jamdict package isn't installed (pip install jamdict), so the kanji-parts search will be "
            "empty when one of these opens first.")

    # names: the dictionary's, once each
    used = set()
    for i in items:
        ext = ".ktd" if i["kind"] == "terms" else ".ktm"
        stem = slug(i["title"]) or slug(os.path.splitext(i["name"])[0]) or "dictionary"
        name, k = stem + ext, 2
        while name in used:
            name, k = f"{stem}-{k}{ext}", k + 1
        used.add(name)
        i["out"] = os.path.join(out_dir, name)

    os.makedirs(out_dir, exist_ok=True)
    state_path = os.path.join(out_dir, STATE)
    try:
        with open(state_path, encoding="utf-8") as f:
            state = json.load(f)
    except (OSError, ValueError):
        state = {}
    tools = tools_signature()
    new_state, failed = {}, []

    def save_made(made):
        with open(state_path + ".tmp", "w", encoding="utf-8") as f:
            json.dump(made, f, indent=1, ensure_ascii=False)
        os.replace(state_path + ".tmp", state_path)

    say()
    for i in items:
        want = {"zip": zip_signature(i["path"]), "tools": tools, "out": os.path.basename(i["out"]),
                "freq": [freq["name"]] + zip_signature(freq["path"]) if (freq and i["kind"] == "terms") else None}
        name = os.path.basename(i["out"])
        if not a.rebuild and state.get(i["name"]) == want and os.path.exists(i["out"]):
            say(f"{name}: up to date")
        else:
            say(f"Making {name} from {i['name']}" + (" (a big dictionary takes a few minutes)" if
                                                     os.path.getsize(i["path"]) > 5e6 else "") + "...")
            if not build(i, freq, i["out"]):
                say(f"{name}: FAILED (see the messages above)")
                failed.append(name)
                if i["name"] in state:  # keep the last good one, and try again next time
                    new_state[i["name"]] = dict(state[i["name"]], zip=[0, 0])
                continue
            # written down at once: stopped at a later dictionary (Ctrl+C), this one isn't made again
            save_made({**state, **new_state, i["name"]: want})
        new_state[i["name"]] = want
    # files made from zips that are gone
    keep = {os.path.basename(i["out"]) for i in items} | {s.get("out") for s in new_state.values()}
    for n in os.listdir(out_dir):
        if n.lower().endswith((".ktd", ".ktm")) and n not in keep:
            os.remove(os.path.join(out_dir, n))
            say(f"{n}: removed (no zip in the folder makes it now)")
    save_made(new_state)
    say(f"\nThe files are in {out_dir}")
    ktds = sorted(n for n in os.listdir(out_dir) if n.lower().endswith(".ktd"))
    if ktds:
        say("Copy the ones you want to SD:/3ds/kotoba3ds/dicts/ (nothing was copied to the SD card). On the 3DS the "
            "first .ktd there by file name opens first and Select goes on to the next: rename the files to change "
            "the order.")
    if failed:
        say(f"\nNot made: {', '.join(failed)}")
    return 1 if failed else 0


def has_jamdict():
    import importlib.util
    return importlib.util.find_spec("jamdict") is not None


if __name__ == "__main__":
    sys.exit(main())
