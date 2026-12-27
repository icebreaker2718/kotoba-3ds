"""Version 3 dictionary files (dicts/): Yomitan structured content -> display paragraphs -> display runs.
Builds a small Yomitan zip (Jitendex-style and plain entries), writes dict.bin and a dicts/ file from it, and
checks the paragraphs, the encoding and the file. No network, no real dictionary needed.
    python3 tests/test_display_runs.py
"""
import json
import os
import struct
import sys
import tempfile
import zipfile

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "tools"))
import build_dict as b  # noqa: E402
import yomitan as y  # noqa: E402

fails = 0


def check(ok, what):
    global fails
    print(("ok   " if ok else "FAIL ") + what)
    if not ok:
        fails += 1


def decode_runs(data, tags):
    """Display runs -> [(kind, indent, text with chips as [label] and ruby as base(reading))]."""
    out, i, n = [], 0, len(data)
    while i < n:
        c = data[i]
        if c == 1:
            out.append([data[i + 1], data[i + 2] - 1, ""])
            i += 3
        elif c == 2:
            i += 2
        elif c == 3:
            t = (data[i + 1] - 1) * 255 + data[i + 2] - 1
            out[-1][2] += f"[{tags[t][2]}]"
            i += 3
        elif c == 4:
            i += 1
        elif c == 5:
            j = data.index(6, i)
            k = data.index(7, j)
            out[-1][2] += data[i + 1:j].decode() + "(" + data[j + 1:k].decode() + ")"
            i = k + 1
        else:
            j = i
            while j < n and data[j] >= 0x20:
                j += 1
            out[-1][2] += data[i:j].decode()
            i = j
    return [tuple(p) for p in out]


def chip(code, label, title, kind="part-of-speech-info"):
    return {"tag": "span", "title": title, "data": {"class": "tag", "code": code, "content": kind}, "content": label}


def sense(marker, glosses, extra=None):
    node = {"tag": "li", "data": {"content": "sense"},
            "content": [{"tag": "ul", "data": {"content": "glossary"}, "content": [{"tag": "li", "content": g} for g in glosses]}]}
    if marker:
        node["style"] = {"listStyleType": f'"{marker}"'}
    if extra:
        node["content"].append({"tag": "div", "data": {"content": "extra-info"}, "content": extra})
    return node


EXAMPLE = {"tag": "div", "data": {"class": "extra-box", "content": "example-sentence"}, "content": [
    {"tag": "div", "data": {"content": "example-sentence-a"}, "content": {"tag": "span", "lang": "ja", "content": [
        {"tag": "ruby", "content": ["果", {"tag": "rt", "content": "くだ"}]}, "を",
        {"tag": "span", "data": {"content": "example-keyword"}, "content": [{"tag": "ruby", "content": ["食", {"tag": "rt", "content": "た"}]}, "べる"]}]}},
    {"tag": "div", "data": {"content": "example-sentence-b"}, "content": [
        {"tag": "span", "lang": "en", "content": "Eat fruit."}, {"tag": "span", "data": {"content": "attribution-footnote"}, "content": "[1]"}]}]}
NOTE = {"tag": "div", "data": {"class": "extra-box", "content": "sense-note"}, "content": [
    {"tag": "div", "data": {"content": "sense-note-label"}, "content": "Note"},
    {"tag": "div", "data": {"content": "sense-note-content"}, "content": "a note\twith a tab"}]}
XREF = {"tag": "div", "data": {"class": "extra-box", "content": "xref"}, "content": [
    {"tag": "div", "data": {"content": "xref-content"}, "content": [
        {"tag": "span", "data": {"content": "reference-label"}, "content": "See also"},
        {"tag": "a", "href": "?query=x", "content": "喰う"}]},
    {"tag": "div", "data": {"content": "xref-glossary"}, "content": "① to eat"}]}
JITENDEX = [{"type": "structured-content", "content": [
    {"tag": "ul", "data": {"content": "sense-groups"}, "content": [
        {"tag": "li", "data": {"content": "sense-group"}, "content": [
            chip("v1", "1-dan", "Ichidan verb"), chip("vt", "transitive", "transitive verb"),
            {"tag": "ol", "content": [sense("①", ["to eat"], [EXAMPLE, NOTE]),
                                      sense("②", ["to live on", "to subsist on"], [XREF])]}]}]},
    {"tag": "div", "data": {"content": "attribution"}, "content": "JMdict"}]}]
PLAIN = [{"type": "structured-content", "content": [
    {"tag": "ol", "content": [{"tag": "li", "content": ["一つ目", {"tag": "span", "style": {"fontWeight": "bold"}, "content": "強"}]},
                              {"tag": "li", "content": "二つ目"}]},
    {"tag": "img", "path": "x.png"}]}, "and a plain line"]

# --- paragraphs
paras = y.display_paragraphs(JITENDEX)
kinds = [p.kind for p in paras]
check(kinds == [y.P_GROUP, y.P_SENSE, y.P_EX_JA, y.P_EX_EN, y.P_NOTE, y.P_SENSE, y.P_XREF],
      f"Jitendex: group, senses, example, note, cross-reference in order ({kinds})")
check([i[1][1] for i in paras[0].items] == ["v1", "vt"], "the group's tags as chips")
check(paras[1].plain() == "1. to eat" and ("hang",) in paras[1].items, "a sense: its number (①: 1.), a hang, the glosses")
check(paras[5].plain() == "2. to live on; to subsist on", "glosses joined with ;")
ex = paras[2].items
check(("ruby", y.S_EXAMPLE, "果", "くだ") in ex and ("ruby", y.S_KEYWORD, "食", "た") in ex and ("text", y.S_KEYWORD, "べる") in ex,
      "example: furigana kept, the keyword marked")
check(paras[3].plain() == "Eat fruit.", "the translation without its footnote")
check(paras[4].plain() == "Note: a note with a tab", "a note with its label, control characters gone")
check(y._clean("Shintō Tōkyō") == "Shinto Tokyo", "vowels with a macron made plain (not in the 3DS font)")
check(paras[6].plain() == "See also 喰う · 1. to eat" and paras[6].items[1][1] == y.S_LINK, "a cross-reference, its word a link")
gp = y.display_paragraphs(PLAIN)
check([p.plain() for p in gp] == ["1. 一つ目強", "2. 二つ目", "and a plain line"], f"other dictionaries: lists numbered ({[p.plain() for p in gp]})")
check(("text", y.S_KEYWORD, "強") in gp[0].items, "bold kept")

# other dictionaries: definition tags as chips (described by the tag bank), plain definitions numbered
names = y.rows_paragraphs([("surname", ["いちのせ", "いつえ"]), ("place", ["たなか"]), ("place", ["たなか"])],
                          {"surname": ("name", "family or surname")})
check([p.kind for p in names] == [y.P_GROUP, y.P_SENSE, y.P_SENSE, y.P_PLAIN], f"rows: tags, numbered, one-line, duplicate dropped ({names})")
check(names[0].items[0] == ("chip", (y.TAG_OTHER, "surname", "surname", "family or surname")), "a tag's description from the tag bank")
check(names[1].plain() == "1. いちのせ" and names[3].items[0][0] == "chip", "a single definition gets its tag on its line")

# a dictionary's stylesheet, for layout only: room between text becomes a space, display none / block honoured
def sc(tag, content, cls=None, **kw):
    n = {"tag": tag, "content": content}
    if cls:
        n["data"] = {"class": cls}
    n.update(kw)
    return n


css = """/* a comment { margin: 9em } */
[data-sc-class~="label"] { margin-right: 0.5em; opacity: 0.6 }
[data-sc-class~="romaji"], [data-sc-class~="source"] { margin-left: 0.5em; }
[data-sc-class~="row"] > [data-sc-class~="label"] { margin: 0; }
[data-sc-class~="row"] { display: flex; gap: 0.4em; }
[data-sc-class~="col"] { display: flex; flex-direction: column; gap: 1em; }
[data-sc-class~="hide"] { display: none; }
span[data-sc-class~="own-line"] { display: block; }
[data-sc-class~="sib"] + [data-sc-class~="sib"] { margin-left: 2em; }
.some-yomitan-class { margin-left: 1em; }
[data-sc-class~="pill"] { padding: 0 0.4em; }
[data-sc-class~="tight"] { margin-left: 0; }"""
st = y.styler(css)
g = {"type": "structured-content", "content": [
    sc("div", [sc("span", "あげる", "headword"), sc("span", "1", "sense"), sc("span", "ageru", "romaji"),
               sc("span", "Basic pp. 73", "source")]),
    sc("div", [sc("span", "Meaning", "label"), sc("span", "Someone gives something.")]),
    sc("div", [sc("span", "(a)", "label"), sc("span", "大野さん")], "row"),
    sc("div", [sc("span", "A"), sc("span", "B")], "col"),
    sc("div", ["見える", sc("span", "隠す", "hide"), "テキスト"]),
    sc("div", ["前", sc("span", "別の行", "own-line"), "後"]),
    sc("div", [sc("span", "x", "sib"), sc("span", "y", "sib")]),
    sc("div", ["Key Sentences", sc("span", "4", "pill")]),
    sc("div", ["no", sc("span", "room", "romaji tight")]),
    sc("div", ["in", sc("span", "line", style={"marginLeft": "0.3em"})]),
    sc("table", [sc("thead", [sc("tr", [sc("th", "Non-past"), sc("th", "Past")])]),
                 sc("tbody", [sc("tr", [sc("td", "だ"), sc("td", "だった")])])])]}
got = [p.plain() for p in y.generic_paragraphs([g], sty=st)]
want = ["あげる1 ageru Basic pp. 73", "Meaning Someone gives something.", "(a) 大野さん", "A", "B", "見えるテキスト",
        "前", "別の行", "後", "xy", "Key Sentences 4", "noroom", "in line", "Non-past  Past", "だ  だった"]
check(got == want, f"stylesheet: margins, padding, flex gap, column, none, block, later margin 0, sibling and class "
      f"rules ignored, inline style, thead / tbody rows ({got})")
check([p.plain() for p in y.generic_paragraphs([g])][:3] == ["あげる1ageruBasic pp. 73",
                                                            "MeaningSomeone gives something.", "(a)大野さん"],
      "without a stylesheet: as before (text run together)")
check(y.styler("") is None and y.styler(".x { color: red }") is None, "no stylesheet / no rule it uses: none")
check(all(isinstance(p.items[-1], tuple) and not p.items[-1][2].endswith(" ") for p in y.generic_paragraphs([g], sty=st)
          if p.items and p.items[-1][0] == "text"), "no space left at a paragraph's end")

# --- encoding
tags = b.TagTable()
runs = b.encode_runs(paras, tags)
check(min(runs) >= 1, "no NUL in the runs")
dec = decode_runs(runs, tags.rows)
check(dec[0] == (y.P_GROUP, 0, "[1-dan][transitive]") and dec[2][2] == "果(くだ)を食(た)べる" and dec[4][1] == 1,
      f"runs decode to the paragraphs ({dec[:3]})")
many = b.TagTable()
for k in range(300):  # ids past 255 take both bytes
    many.id((1, f"c{k}", f"l{k}", ""))
p = y.Para(y.P_GROUP)
p.items = [("chip", (1, "c299", "l299", ""))]
check(decode_runs(b.encode_runs([p], many), many.rows)[0][2] == "[l299]", "a tag id over 255")

# --- files from a small Yomitan zip
with tempfile.TemporaryDirectory() as tmp:
    z = os.path.join(tmp, "test.zip")
    with zipfile.ZipFile(z, "w") as zf:
        zf.writestr("index.json", json.dumps({"title": "Test Dict [2026-01-01]", "format": 3, "revision": "1"}))
        zf.writestr("term_bank_1.json", json.dumps([
            ["食べる", "たべる", "★", "v1", 200, JITENDEX, 100, ""],
            ["喰べる", "たべる", "", "v1", 0, [{"type": "structured-content", "content": {"tag": "div", "data": {"content": "redirect-glossary"}, "content": "食べる"}}], -100, ""],
            ["一つ", "ひとつ", "", "", 0, PLAIN, 0, ""]], ensure_ascii=False))
    entries = list(b.load_yomitan(z, keep_display=True))
    out2, out3 = os.path.join(tmp, "dict.bin"), os.path.join(tmp, "dicts", "test.ktd")
    os.makedirs(os.path.dirname(out3))
    b.build(entries, out2)
    b.build(entries, out3, version=4, title="Test Dict")
    d = open(out3, "rb").read()
    h = struct.unpack("<4s15I", d[:64])
    check(h[0] == b"KTB1" and h[1] == 4 and h[2] == 2, "version 4 header, 2 entries")
    tag_off, tag_n, title_off = h[13], h[14], h[15]
    check(d[title_off:d.index(b"\0", title_off)] == b"Test Dict", "the title")
    offs = struct.unpack(f"<{tag_n}I", d[tag_off:tag_off + 4 * tag_n])
    rows = [(d[o],) + tuple(x.decode() for x in d[o + 1:].split(b"\0")[:3]) for o in offs]
    check(rows[:2] == [(1, "v1", "1-dan", "Ichidan verb"), (1, "vt", "transitive", "transitive verb")], "the tag table")
    n, eoff = h[2], h[3]
    idx = struct.unpack(f"<{2 * (n + 1)}I", d[eoff:eoff + 8 * (n + 1)])
    rec = d[idx[0]:idx[2] - 1]
    machine, r = rec.split(b"\n", 1)
    check(machine.decode().split("\t")[:3] == ["食べる", "たべる", "v1,vt"] and "喰べる" in machine.decode(), "the machine line, redirect forms kept")
    check(decode_runs(r, rows)[1][2] == "1. to eat", "the record's runs")
    d2 = open(out2, "rb").read()
    check(d2[4:8] == struct.pack("<I", 2) and len(d2) > 64, "dict.bin from the same entries is still version 2")

    # the key blocks: dict.bin's keys, in the same order, with the same entries and masks
    def index_keys(d):
        n, at = struct.unpack_from("<2I", d, 16)
        recs = [struct.unpack_from("<3I", d, at + 12 * i) for i in range(n)]
        return [(d[s:d.index(b"\0", s)], eid, mask) for s, eid, mask in recs]

    def block_keys(d):
        """Every record of a version 4 file, and its fences checked: each after every key before its block, not after
        the block's first key."""
        at, (size, count, fence) = struct.unpack_from("<I", d, 20)[0], struct.unpack_from("<3I", d, 40)
        keys, ok = [], size == 4096 and at % 4096 == 0
        for i in range(count):
            block, p, key, before = d[at + i * size:at + (i + 1) * size], 0, b"", keys[-1][0] if keys else b""
            while p + 2 <= size and (block[p] or block[p + 1]):
                shared, rest = block[p], block[p + 1]
                ok = ok and shared <= len(key) and p + 7 + rest <= size
                key = key[:shared] + block[p + 2:p + 2 + rest]
                eid, mask = struct.unpack_from("<IB", block, p + 2 + rest)
                keys.append((key, eid, mask))
                if p == 0:
                    n = struct.unpack_from("<H", d, fence)[0]
                    f, fence = d[fence + 2:fence + 2 + n], fence + 2 + n
                    ok = ok and f <= key and (f > before or f == key == before)
                p += 7 + rest
            ok = ok and p > 0
        return keys, ok

    keys, ok = block_keys(d)
    check(ok and keys == index_keys(d2) and h[4] == len(keys) and len(keys) >= 4, f"its key blocks hold dict.bin's {len(keys)} keys")
    # enough words for several blocks: homographs that go on into the next block, keys that start one another, and a
    # headword too long to be looked up, which stays out of the blocks
    many = []
    for i in range(3000):
        w = b.Entry(i)
        w.kanji = [("山" * (i % 5 + 1) + chr(0x4e00 + i), [], [])] + ([("猫" * 100, [], [])] if i == 7 else [])
        w.kana = [("し" if i % 2 else "か" * (i % 60 + 1), [], [], False)]
        w.senses = [(["v1"] if i % 3 else ["n"], [], [f"gloss {i}"])]
        many.append(w)
    b.build(many, out2)
    b.build(many, out3, version=4, title="Many")
    d, d2 = open(out3, "rb").read(), open(out2, "rb").read()
    keys, ok = block_keys(d)
    old = [k for k in index_keys(d2) if len(k[0]) <= 255]
    blocks = struct.unpack_from("<I", d, 44)[0]
    check(ok and keys == old and blocks > 3 and len(old) == len(index_keys(d2)) - 1,
          f"{blocks} key blocks: the {len(keys)} keys dict.bin has, but the one too long to look up")
    # another dictionary's rows of one word: every row's rules count for deinflection, not only the longest's
    z2 = os.path.join(tmp, "rows.zip")
    with zipfile.ZipFile(z2, "w") as zf:
        zf.writestr("index.json", json.dumps({"title": "Rows", "format": 3, "revision": "1"}))
        zf.writestr("term_bank_1.json", json.dumps([
            ["勉強", "べんきょう", "", "", 0, ["study; a rather long first definition, longer than the other"], 0, ""],
            ["勉強", "べんきょう", "", "vs", 0, ["to study"], 0, ""]], ensure_ascii=False))
    rows_e = list(b.load_yomitan(z2, keep_display=True))
    codes = [c for s_ in rows_e[0].senses for c in s_[0]] if rows_e else []
    check(len(rows_e) == 1 and "vs" in codes and b.pos_mask(codes) != 0,
          f"rows of one word: the shorter row's rules (vs) kept ({codes})")
    # JMdict-style entries (no structured content): paragraphs from the senses
    e = b.Entry(1)
    e.kana = [("は", [], [], False)]
    e.senses = [(["prt"], [], ["topic marker"]), (["prt"], ["uk"], ["contrast"])]
    dp = decode_runs(b.encode_runs(b.paras_from_senses(e), b.TagTable()), b.TagTable().rows or [(1, "prt", "prt", ""), (2, "uk", "uk", "")])
    check([k for k, _, _ in dp] == [y.P_GROUP, y.P_SENSE, y.P_SENSE], "JMdict senses as paragraphs")

# --- pitch accent and frequency files (.ktm)
with tempfile.TemporaryDirectory() as tmp:
    def meta_zip(name, title, rows):
        z = os.path.join(tmp, name)
        with zipfile.ZipFile(z, "w") as zf:
            zf.writestr("index.json", json.dumps({"title": title, "format": 3, "revision": "1"}))
            zf.writestr("term_meta_bank_1.json", json.dumps(rows, ensure_ascii=False))
        return z

    def ktm_records(path):
        d = open(path, "rb").read()
        h = struct.unpack("<4s12I", d[:52])
        out = {}
        for k in range(h[5]):
            blk = d[h[6] + k * 4096:h[6] + (k + 1) * 4096]
            p = 0
            while p < 4096 and blk[p]:
                key_end = blk.index(0, p)
                val_end = blk.index(0, key_end + 1)
                out[blk[p:key_end].decode()] = blk[key_end + 1:val_end].decode()
                p = val_end + 1
        return h, out

    pz = meta_zip("p.zip", "Pitch Test [2026]", [
        ["食べる", "pitch", {"reading": "たべる", "pitches": [{"position": 2}]}],
        ["今日", "pitch", {"reading": "きょう", "pitches": [{"position": 1}, {"position": 0}, {"position": 1}]}]])
    b.build_meta(pz, os.path.join(tmp, "p.ktm"))
    h, recs = ktm_records(os.path.join(tmp, "p.ktm"))
    check(h[0] == b"KTM1" and h[2] == b.META_PITCH and recs == {"食べる\tたべる": "2", "今日\tきょう": "1,0"},
          f"pitch file: positions per (word, reading), duplicates once ({recs})")
    fz = meta_zip("f.zip", "JPDBv2㋕", [
        ["食べる", "freq", {"reading": "たべる", "frequency": {"value": 184, "displayValue": "184"}}],
        ["食べる", "freq", {"reading": "たべる", "frequency": {"value": 13390, "displayValue": "13390㋕"}}],
        ["たべる", "freq", 500],
        ["見る", "freq", {"reading": "みる", "frequency": 77}]])
    b.build_meta(fz, os.path.join(tmp, "f.ktm"))
    h, recs = ktm_records(os.path.join(tmp, "f.ktm"))
    title = open(os.path.join(tmp, "f.ktm"), "rb").read()[h[8]:].split(b"\0")[0].decode()
    check(h[2] == b.META_FREQ and recs == {"食べる\tたべる": "184, 13390 (kana)", "たべる\t": "500", "見る\tみる": "77"},
          f"frequency file: display values, ㋕ as (kana), a row without a reading for any reading ({recs})")
    check(title == "JPDBv2", f"title without ㋕ ({title})")
    lz = meta_zip("l.zip", "Pitch HL", [
        ["箸", "pitch", {"reading": "はし", "pitches": [{"position": "HLL"}]}],
        ["テレビ", "pitch", {"reading": "テレビ", "pitches": [{"position": 1}]}],
        ["端", "pitch", {"reading": "はし", "pitches": [{"position": "LHH"}]}]])
    b.build_meta(lz, os.path.join(tmp, "l.ktm"))
    h, recs = ktm_records(os.path.join(tmp, "l.ktm"))
    check(recs == {"箸\tはし": "1", "端\tはし": "0", "テレビ\tてれび": "1"},
          f"pitch file: \"HLL\" patterns as positions, readings in hiragana ({recs})")
    many = meta_zip("m.zip", "Many", [[f"語{i:06d}", "freq", i + 1] for i in range(40000)])
    b.build_meta(many, os.path.join(tmp, "m.ktm"))
    h, recs = ktm_records(os.path.join(tmp, "m.ktm"))
    check(len(recs) == 40000 and h[5] > 64 and h[10] == (h[5] + 63) // 64, f"many records: {h[5]} blocks in {h[10]} groups")

# --- stylesheets: at-rules
st = y.Styler('@charset "utf-8"; @media print { [data-sc-content="a"] { display: none } } '
              '[data-sc-content="b"] { display: block } @media screen { [data-sc-content="c"] { margin-left: 1em } } '
              '@media (prefers-color-scheme: dark) { [data-sc-content="d"] { display: none } } '
              '@supports (display: grid) { @media screen { [data-sc-content="e"] { display: none } } }')
got = sorted(r[2][0][1][0][2] for r in st.rules)
check(got == ["b", "c"], f"stylesheet: @media print / other queries / @supports left out, @media screen kept ({got})")

st = y.Styler('[data-sc-content="q"]::before { content: "}" } [data-sc-content="r"] { display: none }')
got = sorted(r[2][0][1][0][2] for r in st.rules)
check("r" in got, f"stylesheet: a brace inside quotes doesn't end the rule ({got})")

# --- other dictionaries' shapes
with tempfile.TemporaryDirectory() as tmp:
    z3 = os.path.join(tmp, "shapes.zip")
    sense_only = [{"type": "structured-content", "content": {"tag": "div", "data": {"content": "sense"},
                   "content": {"tag": "ul", "data": {"content": "glossary"}, "content": [{"tag": "li", "content": "to run"}]}}}]
    picture = [{"type": "structured-content", "content": {"tag": "img", "path": "a-very-long-picture-file-name.png",
                "width": 100, "height": 100, "title": "a picture with a long title that makes this row the longest"}}]
    uk_only = [{"type": "structured-content", "content": {"tag": "div", "data": {"content": "sense"}, "content": [
        chip("uk", "kana", "word usually written using kana alone", "misc-info"),
        {"tag": "ul", "data": {"content": "glossary"}, "content": [{"tag": "li", "content": "treasure chest"}]}]}}]
    with zipfile.ZipFile(z3, "w") as zf:
        zf.writestr("index.json", json.dumps({"title": "Shapes", "format": 3, "revision": "1"}))
        zf.writestr("term_bank_1.json", json.dumps([
            ["走る", "はしる", "", "v5", 0, sense_only, 0, ""],
            ["絵", "え", "", "", 0, picture, 0, ""],
            ["絵", "え", "", "", 0, ["picture"], 0, ""],
            ["宝箱", "", "", "n", 0, uk_only, 0, ""]], ensure_ascii=False))
    got = {e.kanji[0][0]: e for e in b.load_yomitan(z3, keep_display=True)}
    check("走る" in got and got["走る"].paras, "senses marked up without sense groups still show (paragraphs)")
    check("絵" in got and any("picture" in g for s_ in got["絵"].senses for g in s_[2]),
          "a picture-only longest row doesn't drop the entry: the other row's text is its sense")
    check("uk" in got["宝箱"].senses[0][1] and b.entry_blob(got["宝箱"]).startswith("宝箱\t宝箱\t"),
          "a kanji word usually written in kana that comes without its reading: shown as written")

print("FAILED" if fails else "all passed")
sys.exit(1 if fails else 0)
