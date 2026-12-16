#!/usr/bin/env python3
"""tools/make_dicts.py on small made-up Yomitan zips and a made-up SD card: each zip recognized, the files made and
named after the dictionaries, made again only when something changed, copied to the card, the card's file for the
same dictionary replaced whatever it is called, nothing else on the card touched.
    python3 tests/test_make_dicts.py"""
import contextlib
import io
import json
import os
import shutil
import struct
import sys
import tempfile
import time
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "tools"))
import make_dicts  # noqa: E402

fails = 0


def check(ok, what):
    global fails
    print(("ok   " if ok else "FAIL ") + what)
    fails += not ok


def yomitan_zip(path, title, banks, revision="2026-01-01"):
    with zipfile.ZipFile(path, "w") as z:
        z.writestr("index.json", json.dumps({"title": f"{title} [{revision}]", "revision": revision, "format": 3}))
        for name, rows in banks.items():
            z.writestr(name, json.dumps(rows, ensure_ascii=False))


def terms(*words):
    return {"term_bank_1.json": [[w, r, "", "", 0, [gloss], i + 1, ""] for i, (w, r, gloss) in enumerate(words)]}


def run(*args):
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        code = make_dicts.main(list(args))
    return code, out.getvalue()


tmp = tempfile.mkdtemp()
try:
    folder, card = os.path.join(tmp, "dictionaries"), os.path.join(tmp, "card")
    os.makedirs(folder)
    os.makedirs(os.path.join(card, "3ds", "kotoba3ds", "dicts"))
    code, out = run("--folder", folder, "--sd", card)
    check(code == 1 and "No dictionaries yet" in out, "an empty folder: says where to put the zips")

    yomitan_zip(os.path.join(folder, "jitendex-yomitan.zip"), "Jitendex.org",
                terms(("本", "ほん", "book"), ("読む", "よむ", "to read"), ("二人", "ふたり", "two people")))
    yomitan_zip(os.path.join(folder, "[Pitch] Kanjium.zip"), "Kanjium",
                {"term_meta_bank_1.json": [["本", "pitch", {"reading": "ほん", "pitches": [{"position": 1}]}]]})
    yomitan_zip(os.path.join(folder, "JPDB_v2.2_Frequency_Kana.zip"), "JPDBv2㋕",
                {"term_meta_bank_1.json": [["本", "freq", {"reading": "ほん", "frequency": {"value": 120,
                                                                                         "displayValue": "120"}}]]})
    yomitan_zip(os.path.join(folder, "KANJIDIC.zip"), "KANJIDIC", {"kanji_bank_1.json": [["本", "ホン", "もと", "", ["book"], {}]]})
    with zipfile.ZipFile(os.path.join(folder, "bundle.zip"), "w") as z:
        z.writestr("inner.zip", b"")
    with open(os.path.join(folder, "broken.zip"), "wb") as f:
        f.write(b"not a zip")
    # on the card already: Jitendex under another name (an older build), and a file of the owner's own
    shutil.copyfile(os.path.join(HERE, "..", "tools", "build_dict.py"), os.path.join(card, "3ds", "kotoba3ds",
                                                                                      "dicts", "notes.txt"))
    old = os.path.join(card, "3ds", "kotoba3ds", "dicts", "jitendex.ktd")
    with open(old, "wb") as f:  # a version 3 header whose title is at 64
        f.write(b"KTB1" + struct.pack("<I", 3) + b"\0" * 52 + struct.pack("<I", 64) + b"Jitendex.org\0")

    code, out = run("--folder", folder, "--sd", card)
    made = os.path.join(folder, "for-3ds")
    check(code == 0, "the first run works (exit 0)")
    check(sorted(n for n in os.listdir(made) if n != "made.json") == ["jitendex.ktd", "jpdbv2.ktm", "kanjium.ktm"],
          "named after the dictionaries: " + ", ".join(sorted(os.listdir(made))))
    check("KANJIDIC.zip: skipped - a kanji dictionary" in out and "bundle.zip: skipped - holds other .zip files" in out
          and "broken.zip: skipped - not a zip file" in out, "kanji dictionaries, bundles and broken zips skipped, saying why")
    check("most common first by JPDBv2" in out, "words ranked by the frequency dictionary in the folder")
    check(make_dicts.file_title(os.path.join(made, "jitendex.ktd")) == "Jitendex.org" and
          make_dicts.file_title(os.path.join(made, "jpdbv2.ktm")) == "JPDBv2" and
          make_dicts.file_title(os.path.join(made, "kanjium.ktm")) == "Kanjium",
          "the files carry the dictionaries' names (revision and ㋕ left out)")
    dicts = os.path.join(card, "3ds", "kotoba3ds", "dicts")
    check(sorted(os.listdir(dicts)) == ["jitendex.ktd", "jpdbv2.ktm", "kanjium.ktm", "notes.txt"],
          "on the card: Jitendex replaced under its own name, the others added, nothing else touched: "
          + ", ".join(sorted(os.listdir(dicts))))
    check(make_dicts.same_file(os.path.join(made, "jitendex.ktd"), old) and "jitendex.ktd: replaced" in out,
          "the card's jitendex.ktd is the new file")
    check("jitendex.ktd opens first" in out, "says which dictionary opens first")

    stamp = os.path.getmtime(os.path.join(made, "kanjium.ktm"))
    code, out = run("--folder", folder, "--sd", card)
    check(code == 0 and out.count("up to date") == 3 and out.count("already on the card") == 3,
          "run again: nothing made or copied again")
    check(os.path.getmtime(os.path.join(made, "kanjium.ktm")) == stamp, "the made file untouched")

    time.sleep(0.05)
    yomitan_zip(os.path.join(folder, "JPDB_v2.2_Frequency_Kana.zip"), "JPDBv2㋕",
                {"term_meta_bank_1.json": [["本", "freq", {"reading": "ほん", "frequency": 99}]]}, revision="2026-02-01")
    code, out = run("--folder", folder, "--sd", card)
    check("Making jpdbv2.ktm" in out and "Making jitendex.ktd" in out and "kanjium.ktm: up to date" in out,
          "a changed frequency zip: it and the term dictionaries it ranks are made again, the rest not")

    os.remove(os.path.join(folder, "[Pitch] Kanjium.zip"))
    code, out = run("--folder", folder, "--no-copy")
    check(not os.path.exists(os.path.join(made, "kanjium.ktm")) and os.path.exists(os.path.join(dicts, "kanjium.ktm")),
          "a zip taken away: its made file goes, the card's stays")

    os.rename(old, os.path.join(dicts, "a-jitendex.ktd"))
    code, out = run("--folder", folder, "--sd", card)
    check(sorted(n for n in os.listdir(dicts) if n.endswith(".ktd")) == ["a-jitendex.ktd"],
          "the card's file found by the dictionary's name, whatever the file is called")

    # which dictionary opens first: a new one never takes the place of the card's first; on an empty card, Jitendex
    os.rename(os.path.join(dicts, "a-jitendex.ktd"), os.path.join(dicts, "jitendex.ktd"))
    yomitan_zip(os.path.join(folder, "DOJG_v2.zip"), "日本語文法辞典 (DOJG v2)", terms(("ばかり", "ばかり", "only")))
    code, out = run("--folder", folder, "--sd", card)
    check(sorted(n for n in os.listdir(dicts) if n.endswith(".ktd")) == ["jitendex.ktd", "z-dojg-v2.ktd"] and
          "jitendex.ktd opens first" in out, "a new dictionary that would sort first gets z- in front: "
          + ", ".join(sorted(os.listdir(dicts))))
    fresh = os.path.join(tmp, "fresh")
    os.makedirs(os.path.join(fresh, "3ds", "kotoba3ds"))
    code, out = run("--folder", folder, "--sd", fresh)
    check(sorted(os.listdir(os.path.join(fresh, "3ds", "kotoba3ds", "dicts"))) ==
          ["jitendex.ktd", "jpdbv2.ktm", "z-dojg-v2.ktd"] and "jitendex.ktd opens first" in out,
          "a card without dictionaries (no dicts/ yet): Jitendex opens first, dicts/ made")

    code, out = run("--folder", folder, "--sd", os.path.join(tmp, "nowhere"))
    check(code == 1 and "no 3ds/kotoba3ds folder" in out, "--sd somewhere without Kotoba3DS: refused")
finally:
    shutil.rmtree(tmp)

print(f"{fails} FAILED" if fails else "ALL PASSED")
sys.exit(1 if fails else 0)
