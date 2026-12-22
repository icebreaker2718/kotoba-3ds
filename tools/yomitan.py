"""
yomitan.py - reads Yomitan dictionary .zip files (Jitendex, JMdict-yomitan, monolingual
dictionaries, pitch-accent and frequency dictionaries).

Used by build_dict.py (to build the 3DS dictionary) and mine.py (to put the full, styled
definition, pitch accent and frequencies on the Anki card).

Format reference: https://github.com/yomidevs/yomitan/tree/master/ext/data/schemas
  term_bank_N.json       [expression, reading, defTags, rules, score, glossary[], sequence, termTags]
  term_meta_bank_N.json  [expression, "freq"|"pitch"|"ipa", data]
"""
import html
import json
import re
import zipfile

# ---------------------------------------------------------------------------
# zip access
# ---------------------------------------------------------------------------
_bank_num = re.compile(r"(\d+)\.json$")


def _read(z, name):
    """Reads a zip member without checking its CRC. Some popular dictionaries (e.g. the NHK2016
    pitch zip) ship with wrong checksums; Yomitan ignores them, so we do too."""
    with z.open(name) as f:
        f._expected_crc = None
        return f.read()


def _banks(z, prefix):
    names = [n for n in z.namelist() if n.split("/")[-1].startswith(prefix) and n.endswith(".json")]
    return sorted(names, key=lambda n: int(_bank_num.search(n).group(1)) if _bank_num.search(n) else 0)


def read_index(path):
    with zipfile.ZipFile(path) as z:
        name = next((n for n in z.namelist() if n.split("/")[-1] == "index.json"), None)
        return json.loads(_read(z, name)) if name else {}


def read_styles(path):
    with zipfile.ZipFile(path) as z:
        name = next((n for n in z.namelist() if n.split("/")[-1] == "styles.css"), None)
        return _read(z, name).decode("utf-8", "replace") if name else ""


def iter_terms(path):
    """Yields term rows: (expression, reading, defTags, rules, score, glossary, sequence, termTags)."""
    with zipfile.ZipFile(path) as z:
        for name in _banks(z, "term_bank_"):
            for row in json.loads(_read(z, name)):
                row = list(row) + [None] * (8 - len(row))
                yield row[:8]


def read_tags(path):
    """The dictionary's tag banks: {name: (category, notes)}."""
    out = {}
    with zipfile.ZipFile(path) as z:
        for name in _banks(z, "tag_bank_"):
            for row in json.loads(_read(z, name)):
                if isinstance(row, list) and row and isinstance(row[0], str):
                    row = row + [""] * (3 - len(row))
                    out[row[0]] = (str(row[1] or ""), str(row[3] if len(row) > 3 and row[3] else ""))
    return out


def iter_meta(path):
    """Yields term meta rows: (expression, mode, data)."""
    with zipfile.ZipFile(path) as z:
        for name in _banks(z, "term_meta_bank_"):
            for row in json.loads(_read(z, name)):
                if len(row) >= 3:
                    yield row[0], row[1], row[2]


def dictionary_kind(path):
    """'terms', 'pitch', 'freq' or 'unknown' - by peeking at the banks."""
    with zipfile.ZipFile(path) as z:
        if _banks(z, "term_bank_"):
            return "terms"
        metas = _banks(z, "term_meta_bank_")
        if metas:
            rows = json.loads(_read(z, metas[0]))
            modes = {r[1] for r in rows[:200] if len(r) >= 2}
            if "pitch" in modes:
                return "pitch"
            if "freq" in modes:
                return "freq"
    return "unknown"


# ---------------------------------------------------------------------------
# structured content helpers
# ---------------------------------------------------------------------------
def _items(glossary):
    """Normalizes a glossary list into structured-content nodes / strings."""
    out = []
    for g in glossary or []:
        if isinstance(g, str):
            out.append(g)
        elif isinstance(g, dict):
            t = g.get("type")
            if t == "structured-content":
                out.append(g.get("content"))
            elif t == "text":
                out.append(g.get("text", ""))
            # images and other types are skipped
        elif isinstance(g, list):  # deinflection-style glossary [term, [rules]]
            continue
    return out


def _data(node, key):
    d = node.get("data") if isinstance(node, dict) else None
    return d.get(key) if isinstance(d, dict) else None


def _children(node):
    c = node.get("content") if isinstance(node, dict) else None
    if c is None:
        return []
    return c if isinstance(c, list) else [c]


def text_of(node, skip_rt=True):
    """Plain text of a node (ruby readings dropped)."""
    if node is None:
        return ""
    if isinstance(node, str):
        return node
    if isinstance(node, list):
        return "".join(text_of(n, skip_rt) for n in node)
    if isinstance(node, dict):
        tag = node.get("tag")
        if tag in ("rt", "rp") and skip_rt:
            return ""
        if tag == "img":
            return ""
        if tag == "br":
            return "\n"
        return "".join(text_of(c, skip_rt) for c in _children(node))
    return ""


def find_all(node, pred, out=None):
    if out is None:
        out = []
    if isinstance(node, list):
        for n in node:
            find_all(n, pred, out)
    elif isinstance(node, dict):
        if pred(node):
            out.append(node)
            return out
        for c in _children(node):
            find_all(c, pred, out)
    return out


def is_jitendex_like(glossary):
    """True when the entry uses Jitendex's data-content markers (sense / glossary)."""
    items = _items(glossary)
    return bool(find_all(items, lambda n: _data(n, "content") in ("sense", "glossary")))


def is_redirect(glossary):
    items = _items(glossary)
    return bool(find_all(items, lambda n: _data(n, "content") == "redirect-glossary")) and \
        not find_all(items, lambda n: _data(n, "content") == "glossary")


def jitendex_senses(glossary):
    """-> list of (pos_codes, misc_codes, [glosses]) like JMdict senses."""
    senses = []
    items = _items(glossary)
    groups = find_all(items, lambda n: _data(n, "content") == "sense-group") or [{"content": items}]
    tag_kinds = ("part-of-speech-info", "misc-info", "field-info", "dialect-info")
    for g in groups:
        # tags that sit on the group (before the senses) apply to every sense in it
        group_pos, group_misc = [], []
        for c in _children(g):
            if isinstance(c, dict) and _data(c, "content") in tag_kinds:
                (group_pos if _data(c, "content") == "part-of-speech-info" else group_misc).append(
                    _data(c, "code") or text_of(c))
        sense_nodes = find_all(g, lambda n: _data(n, "content") == "sense")
        for s in sense_nodes:
            pos, misc = list(group_pos), list(group_misc)
            for t in find_all(s, lambda n: _data(n, "content") in tag_kinds):
                code = _data(t, "code") or text_of(t)
                (pos if _data(t, "content") == "part-of-speech-info" else misc).append(code)
            glosses = []
            for gl in find_all(s, lambda n: _data(n, "content") == "glossary"):
                lis = [c for c in _children(gl) if isinstance(c, dict) and c.get("tag") == "li"]
                glosses += [text_of(li).strip() for li in lis] if lis else [text_of(gl).strip()]
            notes = [text_of(n).strip() for n in find_all(s, lambda n: _data(n, "content") == "sense-note-content")]
            glosses = [x for x in glosses if x]
            if notes:
                glosses.append("(" + "; ".join(notes) + ")")
            if glosses:
                senses.append((pos, misc, glosses))
    return senses


# ---------------------------------------------------------------------------
# display paragraphs (what the 3DS draws: build_dict.py encodes them, see its DISPLAY RUNS)
# ---------------------------------------------------------------------------
# paragraph kinds (the 3DS spaces and indents by kind; dict.cpp derives the plain senses from SENSE / GROUP)
P_PLAIN, P_GROUP, P_SENSE, P_EX_JA, P_EX_EN, P_NOTE, P_XREF = 1, 2, 3, 4, 5, 6, 7
# text styles (colour on the 3DS); S_SMALL is added for the smaller size
S_TEXT, S_DIM, S_KEYWORD, S_LINK, S_EXAMPLE = 1, 2, 3, 4, 5
S_SMALL = 0x40
# tag (chip) categories
TAG_POS, TAG_MISC, TAG_FIELD, TAG_DIALECT, TAG_OTHER = 1, 2, 3, 4, 5
_TAG_KINDS = {"part-of-speech-info": TAG_POS, "misc-info": TAG_MISC, "field-info": TAG_FIELD,
              "dialect-info": TAG_DIALECT}
_CTRL = re.compile(r"[\x00-\x1f]+")
# ①..⑳ (Jitendex's sense numbers) as 1. .. 20.: the 3DS's system font may not have them
_CIRCLED = re.compile("[\u2460-\u2473]")


# Vowels with a macron (Shintō, Tōkyō) as plain vowels: the 3DS's system font has no glyph for them (it drew "Shint?")
_MACRON = str.maketrans("āēīōūĀĒĪŌŪ", "aeiouAEIOU")


def _clean(s):
    return _CIRCLED.sub(lambda m: f"{ord(m.group(0)) - 0x245F}.", _CTRL.sub(" ", s)).translate(_MACRON)


class Para:
    """One paragraph: kind, indent level, items. Items: ("text", style, str), ("ruby", style, base, reading),
    ("chip", (category, code, label, description)), ("hang",) = later rows start where this item is."""
    __slots__ = ("kind", "indent", "items", "pend")

    def __init__(self, kind, indent=0):
        self.kind, self.indent, self.items = kind, indent, []
        self.pend = False  # a space owed before the next text (the stylesheet's margins / gaps; Styler)

    def gap(self, style):
        """Pays a pending space, unless the paragraph is empty or already ends with white space."""
        if not self.pend:
            return
        self.pend = False
        if not self.items:
            return
        last = self.items[-1]
        if last[0] == "text" and last[2][-1:].isspace():
            return
        if last[0] == "text" and last[1] == style:
            self.items[-1] = ("text", style, last[2] + " ")
        else:
            self.items.append(("text", style, " "))

    def text(self, style, s):
        s = _clean(s)
        if not s:
            return
        if self.pend:
            if s[:1].isspace():
                self.pend = False
            else:
                self.gap(style)
        if self.items and self.items[-1][0] == "text" and self.items[-1][1] == style:
            self.items[-1] = ("text", style, self.items[-1][2] + s)
        else:
            self.items.append(("text", style, s))

    def plain(self):
        return "".join(i[2] if i[0] == "text" else i[2] if i[0] == "ruby" else "" for i in self.items)

    def __repr__(self):
        return f"Para({self.kind},{self.indent},{self.items!r})"


def _chip(node):
    d = node.get("data") or {}
    code = d.get("code") or text_of(node)
    return (_TAG_KINDS.get(d.get("content"), TAG_OTHER), _clean(code), _clean(text_of(node) or code),
            _clean(node.get("title") or ""))


def _is_chip(node):
    return isinstance(node, dict) and _data(node, "content") in _TAG_KINDS


def _inline(node, p, style, sty=None, anc=()):
    """Appends a node's text to paragraph p: ruby kept, example keywords and links styled, chips as chips.
    sty: the dictionary's stylesheet (Styler) for the room it puts around and between elements; anc: the
    node's ancestors (outermost first), for its selectors."""
    if node is None:
        return
    if isinstance(node, str):
        p.text(style, node)
        return
    if isinstance(node, list):
        for n in node:
            _inline(n, p, style, sty, anc)
        return
    if not isinstance(node, dict):
        return
    tag = node.get("tag")
    kind = _data(node, "content")
    if tag in ("rt", "rp", "img") or kind in ("attribution", "attribution-footnote", "graphic"):
        return
    lay = sty.layout(node, anc) if sty else None
    if lay and lay.hidden:
        return
    if lay and lay.before:
        p.pend = True
    if _is_chip(node):
        p.gap(style)
        p.items.append(("chip", _chip(node)))
        if lay and lay.after:
            p.pend = True
        return
    if tag == "br":
        p.text(style, " ")
        return
    if tag == "ruby":
        base = "".join(text_of(c) for c in _children(node) if not (isinstance(c, dict) and c.get("tag") in ("rt", "rp")))
        reading = "".join(text_of(c, skip_rt=False) for c in _children(node)
                          if isinstance(c, dict) and c.get("tag") == "rt")
        if base and reading:
            p.gap(style)
            p.items.append(("ruby", style, _clean(base), _clean(reading)))
        else:
            p.text(style, base)
        if lay and lay.after:
            p.pend = True
        return
    small = style & S_SMALL
    if kind == "example-keyword":
        style = S_KEYWORD | small
    elif tag == "a" and not str(node.get("href", "")).startswith(("http://", "https://")):
        style = S_LINK | small
    elif isinstance(node.get("style"), dict) and node["style"].get("fontWeight") in ("bold", 700, "700"):
        style = S_KEYWORD | small
    inner = anc + (node,) if sty else anc
    for k, c in enumerate(_children(node)):
        if k and lay and (lay.between or lay.stack):  # inside a line, a column's items get a space too
            p.pend = True
        _inline(c, p, style, sty, inner)
    if lay and lay.after:
        p.pend = True


def _extra_box(box, out, indent):
    """Jitendex's extra boxes under a sense: examples, notes, cross-references."""
    kind = _data(box, "content")
    if kind == "example-sentence":
        a = find_all(box, lambda n: _data(n, "content") == "example-sentence-a")
        b = find_all(box, lambda n: _data(n, "content") == "example-sentence-b")
        if a:
            p = Para(P_EX_JA, indent)
            _inline(_children(a[0]), p, S_EXAMPLE)
            out.append(p)
        if b:
            p = Para(P_EX_EN, indent)
            en = find_all(b[0], lambda n: n.get("lang") == "en") or _children(b[0])
            _inline(en, p, S_DIM | S_SMALL)
            out.append(p)
    elif kind in ("xref", "antonym"):
        p = Para(P_XREF, indent)
        label = find_all(box, lambda n: _data(n, "content") == "reference-label")
        content = find_all(box, lambda n: _data(n, "content") in ("xref-content", "antonym-content"))
        gloss = find_all(box, lambda n: _data(n, "content") in ("xref-glossary", "antonym-glossary"))
        if label:
            p.text(S_DIM | S_SMALL, text_of(label[0]).strip() + " ")
        for c in (_children(content[0]) if content else []):
            if not (isinstance(c, dict) and _data(c, "content") == "reference-label"):
                _inline(c, p, S_LINK)
        if gloss:
            p.text(S_DIM | S_SMALL, " · " + text_of(gloss[0]).strip())
        out.append(p)
    elif kind in ("sense-note", "lang-source", "info-gloss") or kind:
        if kind in ("graphic",):
            return
        label = find_all(box, lambda n: str(_data(n, "content") or "").endswith("-label"))
        content = find_all(box, lambda n: str(_data(n, "content") or "").endswith("-content"))
        p = Para(P_NOTE, indent)
        if label:
            p.text(S_DIM | S_SMALL, text_of(label[0]).strip() + ": ")
        _inline(content[0] if content else box, p, S_TEXT | S_SMALL)
        if p.items:
            out.append(p)


def _jitendex_sense(s, marker, out):
    p = Para(P_SENSE, 0)
    if marker:
        p.text(S_DIM, marker + " ")
        p.items.append(("hang",))
    for c in _children(s):  # the sense's own tags (misc, field, dialect)
        if _is_chip(c):
            p.items.append(("chip", _chip(c)))
    glosses = []
    for gl in find_all(s, lambda n: _data(n, "content") == "glossary"):
        lis = [c for c in _children(gl) if isinstance(c, dict) and c.get("tag") == "li"]
        glosses += lis or [gl]
    for i, g in enumerate(glosses):
        if i:
            p.text(S_TEXT, "; ")
        _inline(_children(g) if isinstance(g, dict) else g, p, S_TEXT)
    if p.items:
        out.append(p)
    for extra in find_all(s, lambda n: _data(n, "content") == "extra-info"):
        for box in find_all(extra, lambda n: isinstance(n, dict) and (_data(n, "class") == "extra-box" or
                                                                      _data(n, "content") == "graphic")):
            _extra_box(box, out, 1)


def jitendex_paragraphs(glossary):
    out = []
    items = _items(glossary)
    for g in find_all(items, lambda n: _data(n, "content") == "sense-group"):
        chips = [c for c in _children(g) if _is_chip(c)]
        if chips:
            p = Para(P_GROUP, 0)
            for c in chips:
                p.items.append(("chip", _chip(c)))
            out.append(p)
        for s in find_all(g, lambda n: _data(n, "content") == "sense"):
            st = s.get("style") if isinstance(s.get("style"), dict) else {}
            marker = str(st.get("listStyleType", "")).strip("\"'") if st else ""
            _jitendex_sense(s, marker, out)
    return out


# ---------------------------------------------------------------------------
# A dictionary's styles.css, read only for layout: what it hides, what it shows as a block or inline, and
# where it puts room between pieces of text (margins and padding at an element's sides, gaps in a row). The
# 3DS draws no CSS, so that room becomes a space; without it some dictionaries' text runs together
# ("MeaningSomeone gives", DOJG). Rules on Yomitan's own page (classes) and anything else are ignored.
# ---------------------------------------------------------------------------
_CSS_COMMENT = re.compile(r"/\*.*?\*/", re.S)
_CSS_ATTR = re.compile(r'\[\s*([\w-]+)\s*(?:([~|^$*]?=)\s*(?:"([^"]*)"|\'([^\']*)\'|([^\]\s]+))\s*)?\]')
_CSS_LEN = re.compile(r"^(-?[\d.]+)(em|rem|px|ex|ch|pt|%|vw|vh)?$")
_CSS_BLOCK = {"block", "flex", "grid", "list-item", "table", "flow-root"}
_CSS_INLINE = {"inline", "inline-block", "inline-flex", "inline-grid", "contents", "ruby"}


def _css_room(v):
    """True if a margin / padding / gap value leaves room (a positive length)."""
    m = _CSS_LEN.match(v.strip())
    return bool(m) and float(m.group(1)) > 0


def _css_sides(v):
    """A margin / padding shorthand -> (left, right) values."""
    p = v.split()
    if not p:
        return None, None
    if len(p) == 1:
        return p[0], p[0]
    if len(p) <= 3:
        return p[1], p[1]
    return p[3], p[1]


class _Layout:
    __slots__ = ("hidden", "display", "before", "after", "between", "stack")

    def __init__(self):
        self.hidden = False
        self.display = None   # True: a block of its own; False: inline; None: as its tag
        self.before = self.after = self.between = False
        self.stack = False    # a column (flex-direction: column): each child on its own line


def _attr_of(node, name):
    if name.startswith("data-sc-"):
        key = name[8:]
        d = node.get("data") if isinstance(node.get("data"), dict) else {}
        for k, v in d.items():  # Yomitan writes data keys as data-sc-<key>, camelCase to kebab-case
            if re.sub(r"([A-Z])", lambda m: "-" + m.group(1).lower(), k) == key:
                return str(v)
        return None
    v = node.get(name)
    return None if v is None or isinstance(v, (dict, list)) else str(v)


def _attr_ok(have, op, want):
    if have is None:
        return False
    if not op:
        return True
    if op == "=":
        return have == want
    if op == "~=":
        return want in have.split()
    if op == "^=":
        return have.startswith(want)
    if op == "$=":
        return have.endswith(want)
    if op == "*=":
        return want in have
    return have == want or have.startswith(want + "-")  # |=


def _compound(text):
    """'span[data-sc-class~="x"]' -> (tag or None, [(attr, op, value)]), or None when it has something this
    reader can't check (classes, ids, pseudo-classes / -elements)."""
    attrs = []
    rest = _CSS_ATTR.sub(lambda m: attrs.append((m.group(1), m.group(2), next(
        (g for g in m.group(3, 4, 5) if g is not None), None))) or "", text)
    if not rest or rest == "*":
        return None, attrs
    if re.fullmatch(r"[a-zA-Z][\w-]*", rest):
        return rest.lower(), attrs
    return None


def _matches_compound(c, node):
    tag, attrs = c
    if tag and node.get("tag") != tag:
        return False
    return all(_attr_ok(_attr_of(node, a), op, v) for a, op, v in attrs)


def _css_rules(css):
    """-> [(selectors, declarations)] of the rules that apply on a screen: top-level ones and those inside
    @media screen / all (nested); other at-rules (@media print, (prefers-color-scheme ...), @supports, @font-face,
    @keyframes ...) are left out whole. Quoted strings (content: "}") don't count as braces."""
    out = []

    def skip_string(i):  # css[i] is a quote: the index after its closing quote
        q, i = css[i], i + 1
        while i < len(css) and css[i] != q:
            i += 2 if css[i] == "\\" else 1
        return i + 1

    def find(ch, i, end):  # the next ch outside quotes, or -1
        while i < end:
            if css[i] in "\"'":
                i = skip_string(i)
            elif css[i] == ch:
                return i
            else:
                i += 1
        return -1

    def block_end(i):  # css[i] == "{": the index of its matching "}" (or the end)
        depth = 0
        while i < len(css):
            c = css[i]
            if c in "\"'":
                i = skip_string(i)
                continue
            if c == "{":
                depth += 1
            elif c == "}":
                depth -= 1
                if depth == 0:
                    return i
            i += 1
        return len(css)

    def walk(i, end):
        while i < end:
            b = find("{", i, end)
            semi = find(";", i, end)
            prelude_end = b if b != -1 else end
            if semi != -1 and semi < prelude_end and css[i:semi].strip().startswith("@"):
                i = semi + 1  # @import ...; @charset ...;
                continue
            if b == -1:
                return
            prelude = css[i:b].strip()
            close = block_end(b)
            if prelude.startswith("@"):
                m = re.match(r"@media\s+(.*)$", prelude, re.S | re.I)
                if m and re.fullmatch(r"(only\s+)?(screen|all)", m.group(1).strip(), re.I):
                    walk(b + 1, close)
            elif prelude and "}" not in prelude:
                out.append((prelude, css[b + 1:close]))
            i = close + 1

    walk(0, len(css))
    return out


class Styler:
    """A dictionary's stylesheet, for layout only (see above). layout(node, ancestors) -> _Layout."""

    def __init__(self, css):
        self.rules = []  # (specificity, order, [compounds], [combinators], {property: value})
        for n, (sel_text, body) in enumerate(_css_rules(_CSS_COMMENT.sub("", css or ""))):
            props = {}
            for decl in body.split(";"):
                if ":" in decl:
                    k, v = decl.split(":", 1)
                    props[k.strip().lower()] = re.sub(r"\s*!important\s*$", "", v.strip())
            props = {k: v for k, v in props.items() if k in _LAYOUT_PROPS}
            if not props:
                continue
            for sel in sel_text.split(","):
                parsed = self._selector(sel.strip())
                if parsed:
                    comps, combs = parsed
                    spec = (sum(len(c[1]) for c in comps), sum(1 for c in comps if c[0]))
                    self.rules.append((spec, n, comps, combs, props))
        self.rules.sort(key=lambda r: (r[0], r[1]))
        self._memo = {}

    @staticmethod
    def _selector(sel):
        if not sel or sel.startswith("@") or re.search(r"[#:.](?![^\[]*\])", sel):
            return None  # ids, classes, pseudo-classes / -elements: not in structured content, or not checkable
        parts = re.findall(r'(?:\[[^\]]*\]|[^\s>+~\[]+)+|[>+~]', sel)
        comps, combs, want = [], [], " "
        for t in parts:
            if t in (">", "+", "~"):
                if t != ">":
                    return None  # sibling selectors: not checked
                want = ">"
                continue
            c = _compound(t)
            if c is None:
                return None
            if comps:
                combs.append(want)
            comps.append(c)
            want = " "
        return (comps, combs) if comps else None

    @staticmethod
    def _matches(comps, combs, node, anc):
        if not _matches_compound(comps[-1], node):
            return False
        i = len(anc) - 1
        for c, comb in zip(reversed(comps[:-1]), reversed(combs)):
            if comb == ">":
                if i < 0 or not _matches_compound(c, anc[i]):
                    return False
                i -= 1
            else:
                while i >= 0 and not _matches_compound(c, anc[i]):
                    i -= 1
                if i < 0:
                    return False
                i -= 1
        return True

    def forget(self):
        """Empties the per-node memo (it holds the nodes: one entry at a time)."""
        self._memo.clear()

    def layout(self, node, anc):
        key = (id(node), len(anc))
        hit = self._memo.get(key)
        if hit is not None and hit[0] is node:
            return hit[1]
        props, seq = {}, {}  # property -> value, and when it was set (a later setting wins, shorthand or not)
        n = 0
        for _spec, _n, comps, combs, p in self.rules:
            if self._matches(comps, combs, node, anc):
                for k, v in p.items():
                    n += 1
                    props[k], seq[k] = v, n
        st = node.get("style") if isinstance(node.get("style"), dict) else {}
        for k, v in st.items():  # the element's own style (structured content: camelCase keys) comes last
            k = re.sub(r"([A-Z])", lambda m: "-" + m.group(1).lower(), k)
            if k in _LAYOUT_PROPS:
                n += 1
                props[k], seq[k] = str(v), n
        lay = _Layout()
        disp = props.get("display", "").split()
        if "none" in disp:
            lay.hidden = True
        elif any(d in _CSS_BLOCK for d in disp):
            lay.display = True
        elif any(d in _CSS_INLINE for d in disp):
            lay.display = False
        def side(box, which):  # the latest of the shorthand and the side's own properties
            best, val = 0, None
            if box in props:
                best, val = seq[box], _css_sides(props[box])[0 if which == "left" else 1]
            for k in (f"{box}-{which}", f"{box}-inline-{'start' if which == 'left' else 'end'}"):
                if k in props and seq[k] > best:
                    best, val = seq[k], props[k]
            return bool(val) and _css_room(val)

        lay.before = side("margin", "left") or side("padding", "left")
        lay.after = side("margin", "right") or side("padding", "right")
        flex = any(d in ("flex", "inline-flex", "grid", "inline-grid") for d in disp)
        lay.stack = flex and "column" in props.get("flex-direction", "")
        g = props.get("column-gap") or (props.get("gap", "").split() or [""])[-1]
        lay.between = flex and not lay.stack and bool(g) and _css_room(g)
        self._memo[key] = (node, lay)
        return lay


_LAYOUT_PROPS = {"display", "margin", "margin-left", "margin-right", "margin-inline-start", "margin-inline-end",
                 "padding", "padding-left", "padding-right", "padding-inline-start", "padding-inline-end",
                 "gap", "column-gap", "flex-direction"}


def styler(css):
    """A Styler for a dictionary's styles.css, or None when it has no rules this reader uses."""
    st = Styler(css) if css else None
    return st if st and st.rules else None


def generic_paragraphs(glossary, max_paras=200, sty=None):
    """Any dictionary's structured content: a paragraph per block element, list items numbered or bulleted
    (nested lists indented), tables a row per paragraph, ruby, bold and links kept. sty: the dictionary's
    stylesheet (Styler): what it hides or shows as a block, and spaces where it puts room between text."""
    out = []
    if sty:
        sty.forget()

    def is_block(node, anc):
        if not isinstance(node, dict):
            return False
        if sty and node.get("tag") not in ("br", "ol", "ul", "tr"):
            d = sty.layout(node, anc).display
            if d is not None:
                return d
        return node.get("tag") in _BLOCK

    def walk(node, cur, indent, anc=()):
        """cur: the open paragraph (or None). Returns the paragraph open after the node."""
        if node is None:
            return cur
        if isinstance(node, (str, list)) or not is_block(node, anc):
            if isinstance(node, list):
                for n in node:
                    cur = walk(n, cur, indent, anc)
                return cur
            if sty and isinstance(node, dict) and sty.layout(node, anc).hidden:
                return cur
            if cur is None:
                cur = Para(P_PLAIN, indent)
                out.append(cur)
            if isinstance(node, str):
                for k, part in enumerate(node.split("\n")):
                    if k:
                        cur = Para(P_PLAIN, indent)
                        out.append(cur)
                    cur.text(S_TEXT, part)
            else:
                _inline(node, cur, S_TEXT, sty, anc)
            return cur
        tag = node.get("tag")
        if _data(node, "content") in ("attribution",):
            return cur
        lay = sty.layout(node, anc) if sty else None
        if lay and lay.hidden:
            return cur
        inner = anc + (node,) if sty else anc
        if tag == "br":
            return None
        if tag in ("ol", "ul"):
            n = 0
            for li in _children(node):
                if isinstance(li, dict) and li.get("tag") == "li":
                    n += 1
                    p = Para(P_PLAIN, indent)
                    st = li.get("style") if isinstance(li.get("style"), dict) else {}
                    mark = str(st.get("listStyleType", "")).strip("\"'") if st else ""
                    if not mark or mark in ("decimal", "disc", "circle", "square", "none"):
                        mark = f"{n}." if tag == "ol" else "•" if mark != "none" else ""
                    if mark:
                        p.text(S_DIM, mark + " ")
                        p.items.append(("hang",))
                    out.append(p)
                    walk(_children(li), p, indent + 1, inner + (li,) if sty else anc)
                else:
                    walk(li, None, indent, inner)
            return None
        if tag == "tr":
            p = Para(P_PLAIN, indent)
            out.append(p)
            for k, cell in enumerate(_children(node)):
                if k:
                    p.text(S_TEXT, "  ")
                _inline(cell, p, S_DIM if isinstance(cell, dict) and cell.get("tag") == "th" else S_TEXT, sty, inner)
            return None
        cur = None  # div, p, table, details ...: a paragraph of their own
        for k, c in enumerate(_children(node)):
            if k and lay and lay.stack:  # a column: each item on its own line
                cur = None
            elif k and cur is not None and lay and lay.between:  # a row with room between its items (flex gap)
                cur.pend = True
            cur = walk(c, cur, indent, inner)
        return None

    for item in _items(glossary):
        walk(item, None, 0)
    return [p for p in out if p.items and p.plain().strip() or any(i[0] == "chip" for i in p.items)][:max_paras]


# Yomitan tag categories -> chip colours (yomitan.TAG_*): partOfSpeech blue, name types and the rest grey, ...
_TAG_CATEGORY = {"partOfSpeech": TAG_POS, "pos": TAG_POS, "name": TAG_OTHER, "archaism": TAG_MISC, "popular": TAG_MISC,
                 "frequent": TAG_MISC, "expression": TAG_MISC, "dictionary": TAG_OTHER, "field": TAG_FIELD,
                 "dialect": TAG_DIALECT}


def tag_chips(names, tags):
    """A row's definition tags (space-separated names) as chips, described by the tag bank."""
    out = []
    for name in (names or "").replace("\u00a0", " ").split():
        cat, notes = tags.get(name, ("", ""))
        if name == "\u2605":
            continue
        out.append(("chip", (_TAG_CATEGORY.get(cat, TAG_OTHER), _clean(name), _clean(name), _clean(notes))))
    return out


def rows_paragraphs(rows, tags, sty=None):
    """Several term rows of one entry (other dictionaries than Jitendex: a row per definition), each with its
    definition tags as chips over its content. rows: [(def_tags, glossary)]. sty: the zip's stylesheet (Styler)."""
    out, seen = [], set()
    for def_tags, glossary in rows:
        key = json.dumps(glossary, ensure_ascii=False, sort_keys=True)
        if key in seen:
            continue
        seen.add(key)
        chips = tag_chips(def_tags, tags)
        paras = display_paragraphs(glossary, sty)
        if chips:
            if paras and paras[0].kind in (P_PLAIN, P_SENSE) and not any(i[0] == "hang" for i in paras[0].items):
                paras[0].items[:0] = chips  # on the definition's first line
            else:
                g = Para(P_GROUP)
                g.items = chips
                out.append(g)
        out += paras
    return out


def display_paragraphs(glossary, sty=None):
    """-> [Para]: what the 3DS shows for one entry's glossary. Several definitions of plain text are numbered, as
    Yomitan lists them. sty: the dictionary's stylesheet (Styler; not used for Jitendex's own layout)."""
    if is_jitendex_like(glossary):
        paras = jitendex_paragraphs(glossary)
        if paras:
            return paras  # else Jitendex's markers without its sense groups: laid out like any other dictionary
    items = _items(glossary)
    if len(items) > 1 and all(isinstance(i, str) and "\n" not in i for i in items):
        out = []
        for n, text in enumerate(items, 1):
            p = Para(P_SENSE)
            p.text(S_DIM, f"{n}. ")
            p.items.append(("hang",))
            p.text(S_TEXT, text)
            out.append(p)
        return out
    return generic_paragraphs(glossary, sty=sty)


_BLOCK = {"div", "li", "ol", "ul", "p", "tr", "table", "thead", "tbody", "tfoot", "details", "summary", "br"}


def plain_lines(glossary, max_lines=14):
    """Generic flattening for any dictionary (monolingual etc.): one line per block element."""
    lines = []

    def walk(node, buf):
        if node is None:
            return
        if isinstance(node, str):
            buf.append(node)
            return
        if isinstance(node, list):
            for n in node:
                walk(n, buf)
            return
        if isinstance(node, dict):
            tag = node.get("tag")
            if tag in ("rt", "rp", "img"):
                return
            if tag in _BLOCK:
                flush(buf)
                for c in _children(node):
                    walk(c, buf)
                flush(buf)
            else:
                for c in _children(node):
                    walk(c, buf)

    def flush(buf):
        s = re.sub(r"\s+", " ", "".join(buf)).strip()
        if s:
            lines.append(s)
        buf.clear()

    for item in _items(glossary):
        buf = []
        if isinstance(item, str):
            for part in item.split("\n"):
                buf.append(part)
                flush(buf)
        else:
            walk(item, buf)
            flush(buf)
    return lines[:max_lines]


# ---------------------------------------------------------------------------
# HTML rendering (same markup Yomitan sends to Anki)
# ---------------------------------------------------------------------------
_HTML_TAGS = {"ruby", "rt", "rp", "table", "thead", "tbody", "tfoot", "tr", "td", "th", "div", "span",
              "ol", "ul", "li", "details", "summary", "br", "a", "img"}
_STYLE_UNITLESS = {"fontWeight", "lineHeight", "opacity", "zIndex", "flexGrow", "flexShrink"}


def _css_name(k):
    return re.sub(r"[A-Z]", lambda m: "-" + m.group(0).lower(), k)


def _style(style):
    if not isinstance(style, dict):
        return ""
    parts = []
    for k, v in style.items():
        if isinstance(v, (int, float)) and k not in _STYLE_UNITLESS and v != 0:
            v = f"{v}em"
        if isinstance(v, list):
            v = " ".join(str(x) for x in v)
        parts.append(f"{_css_name(k)}:{v}")
    return ";".join(parts)


def render_html(node):
    if node is None:
        return ""
    if isinstance(node, str):
        return html.escape(node, quote=False).replace("\n", "<br>")
    if isinstance(node, list):
        return "".join(render_html(n) for n in node)
    if not isinstance(node, dict):
        return ""
    tag = node.get("tag")
    if tag not in _HTML_TAGS:
        return render_html(node.get("content"))
    if tag == "br":
        return "<br>"
    if tag == "img":
        return ""  # dictionary images aren't copied to Anki
    attrs = []
    if tag == "a":
        href = node.get("href", "")
        if not href.startswith(("http://", "https://")):
            # internal Yomitan search link: keep the text only
            return f'<span class="gloss-link">{render_html(node.get("content"))}</span>'
        attrs.append(f'href="{html.escape(href)}"')
    data = node.get("data")
    if isinstance(data, dict):
        for k, v in data.items():
            attrs.append(f'data-sc-{_css_name(k)}="{html.escape(str(v))}"')
    for k in ("lang", "title"):
        if node.get(k):
            attrs.append(f'{k}="{html.escape(str(node[k]))}"')
    st = _style(node.get("style"))
    if st:
        attrs.append(f'style="{html.escape(st)}"')
    for k in ("colSpan", "rowSpan"):
        if node.get(k):
            attrs.append(f'{k.lower()}="{node[k]}"')
    a = (" " + " ".join(attrs)) if attrs else ""
    return f"<{tag}{a}>{render_html(node.get('content'))}</{tag}>"


def _css_find(css, i, end, chars):
    """The next of `chars` from i on that isn't in a quoted string, () or [], or `end`."""
    inside = 0
    while i < end:
        c = css[i]
        if c == "\\":
            i += 1
        elif c in "\"'":
            i += 1
            while i < end and css[i] != c:
                i += 2 if css[i] == "\\" else 1
        elif not inside and c in chars:
            return i
        elif c in "([":
            inside += 1
        elif c in ")]" and inside:
            inside -= 1
        i += 1
    return end


def scope_css(css, scope):
    """Prefixes every rule's selectors with `scope`, those in @media, @supports, ... too. What is in a rule (nested
    rules too) and the other at-rules (@font-face, @keyframes, ...) stay as they are."""
    css = _CSS_COMMENT.sub("", css)

    def walk(i, end):
        out = []
        while i < end:
            j = _css_find(css, i, end, "{};")
            head = css[i:j].strip()
            if j == end:
                break
            if css[j] != "{":  # @import ...; or a stray } or ;
                if css[j] == ";" and head.startswith("@"):
                    out.append(head + ";")
                i = j + 1
                continue
            close, depth = j, 1
            while depth and close < end:
                close = _css_find(css, close + 1, end, "{}")
                if close < end:
                    depth += 1 if css[close] == "{" else -1
            if re.match(r"@(media|supports|container|layer|starting-style)\b", head, re.I):
                out.append(head + "{" + walk(j + 1, close) + "}")
            elif head.startswith("@"):
                out.append(head + "{" + css[j + 1:close] + "}")
            else:
                sels, k = [], i
                while k < j:
                    comma = _css_find(css, k, j, ",")
                    if css[k:comma].strip():
                        sels.append(f"{scope} {css[k:comma].strip()}")
                    k = comma + 1
                out.append(",".join(sels) + "{" + css[j + 1:close] + "}")
            i = close + 1
        return "".join(out)

    return walk(0, len(css))


def glossary_html(glossary, dict_title, def_tags="", css=""):
    """Markup like Yomitan's single-glossary for one entry (what Lapis' MainDefinition expects)."""
    tags = ", ".join([t for t in (def_tags or "").split() if t] + [dict_title])
    tags = tags.replace(" ", " ")
    body = []
    for item in _items(glossary):
        body.append(render_html(item))
    content = "".join(body) if len(body) <= 1 else "<ul>" + "".join(f"<li>{b}</li>" for b in body) + "</ul>"
    style = ""
    if css:
        title = dict_title.replace("\\", "\\\\").replace('"', '\\"')  # as a CSS string
        style = "<style>" + scope_css(css, f'.yomitan-glossary [data-dictionary="{title}"]') + "</style>"
    return (f'<div style="text-align: left;" class="yomitan-glossary"><ol>'
            f'<li data-dictionary="{html.escape(dict_title)}"><i>({html.escape(tags)})</i> '
            f"<span>{content}</span></li></ol>{style}</div>")
