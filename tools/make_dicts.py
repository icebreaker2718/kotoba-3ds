#!/usr/bin/env python3
"""
make_dicts.py - makes the 3DS's dictionary files from the Yomitan dictionaries in one folder, and puts them on the
SD card. No options needed:

  1. Put Yomitan dictionary .zip files in tools/dictionaries/ (the folder mine.py reads for Anki cards too):
     term dictionaries (Jitendex, JMnedict, DOJG...), pitch accent (Kanjium, NHK...) and frequency (JPDB, BCCWJ...).
  2. Run `python tools/make_dicts.py` (on Windows: double-click "Make 3DS dictionaries.bat").

Each zip is recognized by what's in it: a term dictionary becomes a .ktd file, a pitch accent or frequency
dictionary a .ktm file, named after the dictionary (Jitendex.org -> jitendex.ktd). They're made in
tools/dictionaries/for-3ds/, only when a zip is new or changed (or these tools are). Term dictionaries list common
words first by a frequency dictionary in the folder (JPDB's when there is one).

When an SD card with Kotoba3DS on it (3ds/kotoba3ds/) is plugged in, the files are copied to 3ds/kotoba3ds/dicts/:
a file already there for the same dictionary (by the name inside it, whatever the file is called) is replaced, others
are added; nothing on the card is deleted. The plugin opens the first .ktd by file name, Select switches to the next:
a new dictionary doesn't take the place of the one that opens first ("z-" goes in front of its name when it would),
and on a card without any, Jitendex (or JMdict) opens first.

  --folder DIR   the zips' folder (default: mine.py's config.json "dictionaries" folder, else tools/dictionaries)
  --sd PATH      the SD card (its root) when it isn't found, or there are several
  --no-copy      only make the files
  --rebuild      make every file again
"""
import argparse
import hashlib
import json
import os
import re
import shutil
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
# the files' own names (for finding the same dictionary on the card)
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
# the SD card
# ---------------------------------------------------------------------------
def find_cards():
    """Roots of mounted drives that have 3ds/kotoba3ds/."""
    roots = []
    if os.name == "nt":
        import ctypes
        import string
        try:  # an empty card reader shouldn't pop up "There is no disk in the drive"
            ctypes.windll.kernel32.SetErrorMode(1)
        except Exception:
            pass
        roots = [f"{c}:\\" for c in string.ascii_uppercase[3:]]
    else:
        for base in ("/Volumes", "/media", "/run/media", "/mnt"):
            if not os.path.isdir(base):
                continue
            for a in sorted(os.listdir(base)):
                p = os.path.join(base, a)
                roots.append(p)
                if base in ("/media", "/run/media") and os.path.isdir(p):  # /media/<user>/<card>
                    roots += [os.path.join(p, b) for b in sorted(os.listdir(p))]
    found = []
    for r in roots:
        try:
            if os.path.isdir(os.path.join(r, "3ds", "kotoba3ds")):
                found.append(r)
        except OSError:
            pass
    return found


def same_file(a, b):
    if not os.path.exists(b) or os.path.getsize(a) != os.path.getsize(b):
        return False
    with open(a, "rb") as fa, open(b, "rb") as fb:
        while True:
            x, y = fa.read(1 << 20), fb.read(1 << 20)
            if x != y:
                return False
            if not x:
                return True


GENERAL = re.compile(r"jitendex|jmdict", re.I)  # general dictionaries (mine.py puts them first too); not JMnedict


def card_names(made, there, existing):
    """The file name on the card for each made file: the card's own for a dictionary it has (by the name inside),
    else the made file's. The 3DS opens the first .ktd by name, so a new one never takes the place of the one that
    opens first now ("z-" in front when it would), and on a card with none yet Jitendex / JMdict opens first."""
    taken = {n.lower() for n in existing}
    names, written = [], set()
    for src, title, zipname in made:
        ext = os.path.splitext(src)[1].lower()
        name = there.get((ext, title))
        if name is not None and name in written:  # two zips of one dictionary (two revisions): both kept
            name = None
        names.append(name)
        if name:
            written.add(name)
    ktds = sorted(n for n in existing if n.lower().endswith(".ktd"))
    first = ktds[0] if ktds else None
    order = list(range(len(made)))
    if first is None:  # a card without dictionaries: the general one's name first
        general = [i for i in order if made[i][0].lower().endswith(".ktd") and
                   (GENERAL.search(made[i][1]) or GENERAL.search(made[i][2]))]
        order = general[:1] + [i for i in order if i not in general[:1]]
    for i in order:
        if names[i] is not None:
            continue
        src, title, zipname = made[i]
        ext = os.path.splitext(src)[1].lower()
        name = os.path.basename(src)
        if ext == ".ktd" and first is not None:
            while name < first:
                name = "z-" + name
        stem = os.path.splitext(name)[0]
        k = 2
        while name.lower() in taken:
            name = f"{stem}-{k}{ext}"
            k += 1
        taken.add(name.lower())
        names[i] = name
        if ext == ".ktd" and first is None:
            first = name
    return names


def copy_to_card(made, card):
    """made: [(path, title, zip name)] -> copies into card/3ds/kotoba3ds/dicts/. False when something failed."""
    dicts = os.path.join(card, "3ds", "kotoba3ds", "dicts")
    os.makedirs(dicts, exist_ok=True)
    existing = sorted(os.listdir(dicts))
    there = {}  # (extension, title) -> file name on the card
    for n in existing:
        ext = os.path.splitext(n)[1].lower()
        if ext in (".ktd", ".ktm"):
            t = file_title(os.path.join(dicts, n))
            if t is not None:
                there.setdefault((ext, t), n)
    ok = True
    for (src, title, _), name in zip(made, card_names(made, there, existing)):
        ext = os.path.splitext(src)[1].lower()
        dst = os.path.join(dicts, name)
        if same_file(src, dst):
            say(f"  {name}: already on the card")
            continue
        free = shutil.disk_usage(dicts).free + (os.path.getsize(dst) if os.path.exists(dst) else 0)
        if os.path.getsize(src) + (1 << 20) > free:
            say(f"  {name}: not enough room on the card ({os.path.getsize(src) / 1e6:.0f} MB needed)")
            ok = False
            continue
        tmp = dst + ".part"
        try:
            shutil.copyfile(src, tmp)
            os.replace(tmp, dst)
        except OSError as e:
            say(f"  {name}: could not be copied ({e})")
            try:
                os.remove(tmp)
            except OSError:
                pass
            ok = False
            continue
        if os.path.getsize(dst) != os.path.getsize(src):
            say(f"  {name}: the copy on the card is the wrong size - copy it again")
            ok = False
            continue
        say(f"  {name}: {'replaced' if there.get((ext, title)) == name else 'added'} ({os.path.getsize(src) / 1e6:.1f} MB)")
    # what the plugin will do with them
    names = sorted(n for n in os.listdir(dicts) if n.lower().endswith(".ktd"))  # the plugin's order (byte order)
    if names:
        say(f"  On the 3DS, {names[0]} opens first" + (f"; Select goes on to {', '.join(names[1:])}" if names[1:] else "")
            + ". (To change which opens first, rename the files: the plugin goes by name.)")
    metas = sorted(n for n in os.listdir(dicts) if n.lower().endswith(".ktm"))
    if metas:
        say(f"  Pitch accent / frequency: {', '.join(metas)}")
    return ok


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
                                             "and copies them to the SD card.")
    ap.add_argument("--folder", help="the folder with the Yomitan .zip files (default: tools/dictionaries)")
    ap.add_argument("--sd", help="the SD card's root, when it isn't found or there are several")
    ap.add_argument("--no-copy", action="store_true", help="only make the files")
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
    new_state, made, failed = {}, [], []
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
        new_state[i["name"]] = want
        made.append((i["out"], file_title(i["out"]) or i["title"], i["name"]))
    # files made from zips that are gone
    keep = {os.path.basename(i["out"]) for i in items} | {s.get("out") for s in new_state.values()}
    for n in os.listdir(out_dir):
        if n.lower().endswith((".ktd", ".ktm")) and n not in keep:
            os.remove(os.path.join(out_dir, n))
            say(f"{n}: removed (no zip in the folder makes it now)")
    with open(state_path, "w", encoding="utf-8") as f:
        json.dump(new_state, f, indent=1, ensure_ascii=False)
    say(f"\nThe files are in {out_dir}")

    ok = not failed
    if a.no_copy or not made:
        pass
    else:
        cards = [a.sd] if a.sd else find_cards()
        if a.sd and not os.path.isdir(os.path.join(a.sd, "3ds", "kotoba3ds")):
            say(f"{a.sd} has no 3ds/kotoba3ds folder: is it the SD card Kotoba3DS is on?")
            cards, ok = [], False
        if len(cards) == 1:
            say(f"Copying to the SD card ({cards[0]}):")
            ok = copy_to_card(made, cards[0]) and ok
        elif len(cards) > 1:
            say("Several SD cards with Kotoba3DS: " + ", ".join(cards) + ". Run again with --sd and the one to use.")
        else:
            say("No SD card with Kotoba3DS found. Plug it in and run this again, or copy the files above to "
                "SD:/3ds/kotoba3ds/dicts/ yourself.")
    if failed:
        say(f"\nNot made: {', '.join(failed)}")
    return 0 if ok else 1


def has_jamdict():
    import importlib.util
    return importlib.util.find_spec("jamdict") is not None


if __name__ == "__main__":
    sys.exit(main())
