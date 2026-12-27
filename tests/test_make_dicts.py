#!/usr/bin/env python3
"""tools/make_dicts.py on small made-up Yomitan zips: each zip recognized, the files made and named after the
dictionaries, made again only when something changed, files of zips taken away removed, and no SD card touched.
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


def file_title(path):
    """The dictionary's name inside a .ktd (version 3 on) or .ktm file, or None."""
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
    folder = os.path.join(tmp, "dictionaries")
    os.makedirs(folder)
    code, out = run("--folder", folder)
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
    code, out = run("--folder", folder)
    made = os.path.join(folder, "for-3ds")
    check(code == 0, "the first run works (exit 0)")
    check(sorted(n for n in os.listdir(made) if n != "made.json") == ["jitendex.ktd", "jpdbv2.ktm", "kanjium.ktm"],
          "named after the dictionaries: " + ", ".join(sorted(os.listdir(made))))
    check("KANJIDIC.zip: skipped - a kanji dictionary" in out and "bundle.zip: skipped - holds other .zip files" in out
          and "broken.zip: skipped - not a zip file" in out, "kanji dictionaries, bundles and broken zips skipped, saying why")
    check("most common first by JPDBv2" in out, "words ranked by the frequency dictionary in the folder")
    check(file_title(os.path.join(made, "jitendex.ktd")) == "Jitendex.org" and
          file_title(os.path.join(made, "jpdbv2.ktm")) == "JPDBv2" and
          file_title(os.path.join(made, "kanjium.ktm")) == "Kanjium",
          "the files carry the dictionaries' names (revision and ㋕ left out)")
    check("nothing was copied to the SD card" in out and not hasattr(make_dicts, "copy_to_card")
          and not hasattr(make_dicts, "find_cards"), "no SD card copying: says to copy the files by hand")
    try:
        with contextlib.redirect_stderr(io.StringIO()):
            make_dicts.main(["--folder", folder, "--sd", tmp])
        check(False, "--sd is no longer an option")
    except SystemExit as e:
        check(e.code == 2, "--sd is no longer an option")

    stamp = os.path.getmtime(os.path.join(made, "kanjium.ktm"))
    code, out = run("--folder", folder)
    check(code == 0 and out.count("up to date") == 3 and "Making" not in out, "run again: nothing made again")
    check(os.path.getmtime(os.path.join(made, "kanjium.ktm")) == stamp, "the made file untouched")

    time.sleep(0.05)
    yomitan_zip(os.path.join(folder, "JPDB_v2.2_Frequency_Kana.zip"), "JPDBv2㋕",
                {"term_meta_bank_1.json": [["本", "freq", {"reading": "ほん", "frequency": 99}]]}, revision="2026-02-01")
    code, out = run("--folder", folder)
    check("Making jpdbv2.ktm" in out and "Making jitendex.ktd" in out and "kanjium.ktm: up to date" in out,
          "a changed frequency zip: it and the term dictionaries it ranks are made again, the rest not")

    os.remove(os.path.join(folder, "[Pitch] Kanjium.zip"))
    code, out = run("--folder", folder)
    check(not os.path.exists(os.path.join(made, "kanjium.ktm")) and "kanjium.ktm: removed" in out,
          "a zip taken away: its made file goes")

    yomitan_zip(os.path.join(folder, "DOJG_v2.zip"), "日本語文法辞典 (DOJG v2)", terms(("ばかり", "ばかり", "only")))
    code, out = run("--folder", folder)
    check(code == 0 and os.path.exists(os.path.join(made, "dojg-v2.ktd")) and "Making dojg-v2.ktd" in out
          and "jitendex.ktd: up to date" in out, "a new zip: only it is made")

    # Ctrl+C while the second of two changed dictionaries is being made
    for n, w in (("DOJG_v2.zip", "だけ"), ("jitendex-yomitan.zip", "本")):
        yomitan_zip(os.path.join(folder, n), {"D": "日本語文法辞典 (DOJG v2)", "j": "Jitendex.org"}[n[0]], terms((w, w, "new")))
    real_build, calls = make_dicts.build, []

    def stopped(item, freq, out_path):
        calls.append(item["name"])
        if len(calls) == 2:
            raise KeyboardInterrupt
        return real_build(item, freq, out_path)
    make_dicts.build = stopped
    try:
        run("--folder", folder)
    except KeyboardInterrupt:
        pass
    make_dicts.build = real_build
    code, out = run("--folder", folder)
    check(code == 0 and len(calls) == 2 and "dojg-v2.ktd: up to date" in out and "Making jitendex.ktd" in out
          and "jpdbv2.ktm: up to date" in out, "stopped partway: what was made already isn't made again")
finally:
    shutil.rmtree(tmp)

print(f"{fails} FAILED" if fails else "ALL PASSED")
sys.exit(1 if fails else 0)
