#include <algorithm>
#include <cmath>
// Tests of the lookup screens (core/lookup_view, core/ui_text) with a made-up font of plain
// boxes: layout, tapping, moving between words and rows, paging, buttons, drawing.
//   test_ui dict.bin
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "core/bmp.hpp"
#include "core/kana.hpp"
#include "core/known_words.hpp"
#include "core/local_ocr.hpp"  // greyFromRGBInto
#include "core/net.hpp"  // MemReader
#include "core/lookup_view.hpp"
#include "core/menu_view.hpp"
#include "core/hotkeys.hpp"
#include "core/ui_text.hpp"

using namespace kt;

static int fails = 0;
static void check(bool ok, const std::string &what) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) fails++;
}

struct FileReader : Reader {
    FILE *f = nullptr;
    uint32_t sz = 0;
    explicit FileReader(const char *p) { f = fopen(p, "rb"); if (f) { fseek(f, 0, SEEK_END); sz = ftell(f); } }
    ~FileReader() { if (f) fclose(f); }
    bool read(uint32_t o, void *d, uint32_t n) override { return f && !fseek(f, o, SEEK_SET) && fread(d, 1, n, f) == n; }
    uint32_t size() override { return sz; }
};

// 24x30 cells like the 3DS font: full-width characters are 24 wide, ASCII 12, icons 25
struct BoxFont : GlyphSource {
    int cellWidth() const override { return 24; }
    int cellHeight() const override { return 30; }
    bool metrics(uint32_t cp, GlyphInfo &gi) override {
        if (cp == 0x2603) return false;  // a character the font lacks (☃)
        bool wide = cp >= 0x2E80;
        gi.left = 1;
        gi.width = wide ? 22 : 10;
        gi.advance = (cp >= 0xE000 && cp < 0xF000) ? 25 : (wide ? 24 : 12);
        return true;
    }
    bool pixels(uint32_t cp, uint8_t *out) override {
        GlyphInfo gi;
        if (!metrics(cp, gi)) return false;
        memset(out, 0, 24 * 30);
        for (int y = 4; y < 26; y++)
            for (int x = 0; x < gi.width; x++) out[y * 24 + x] = 255;
        return true;
    }
};

struct RgbCanvas : Canvas {
    std::vector<uint8_t> px;
    RgbCanvas(int w, int h) { width = w; height = h; px.assign((size_t)w * h * 3, 0); }
    void fill(int x, int y, int w, int h, Rgb c) override {
        for (int yy = std::max(0, y); yy < std::min(height, y + h); yy++)
            for (int xx = std::max(0, x); xx < std::min(width, x + w); xx++) set(xx, yy, c);
    }
    void blend(int x, int y, Rgb c, uint8_t a) override {
        if (x < 0 || y < 0 || x >= width || y >= height) return;
        uint8_t *p = &px[((size_t)y * width + x) * 3];
        p[0] = (uint8_t)((c.r * a + p[0] * (255 - a)) / 255);
        p[1] = (uint8_t)((c.g * a + p[1] * (255 - a)) / 255);
        p[2] = (uint8_t)((c.b * a + p[2] * (255 - a)) / 255);
    }
    void set(int x, int y, Rgb c) { uint8_t *p = &px[((size_t)y * width + x) * 3]; p[0] = c.r; p[1] = c.g; p[2] = c.b; }
    Rgb at(int x, int y) const { const uint8_t *p = &px[((size_t)y * width + x) * 3]; return Rgb(p[0], p[1], p[2]); }
};

static int cellOf(const LookupView &v, const char *ch, int nth = 0) {
    std::string s = ch;
    size_t i = 0;
    uint32_t cp = utf8Next(s, i);
    for (size_t k = 0; k < v.cells().size(); k++)
        if (v.cells()[k].cp == cp && nth-- == 0) return (int)k;
    return -1;
}

static bool tapCell(LookupView &v, int c) {
    const LookupView::Cell &cl = v.cells()[c];
    LookupView::Button b;
    // rows start at y = 8 on the touchscreen, 34 px each (no scrolling in these tests)
    return v.tap(cl.x + cl.w / 2, 8 + v.rows()[cl.row].y + 17, b);
}

int main(int argc, char **argv) {
    BoxFont font;
    TextRenderer tr(font);
    {   // measuring and drawing text
        check(tr.width("あいう", 30) == 72 && tr.width("abc", 30) == 36, "widths at the font's size");
        check(tr.width("あいう", 15) == 3 * 12, "widths scaled (24 * 15/30 = 12)");
        check(tr.advance(0x2603, 30) == tr.advance('?', 30), "a missing character falls back to ?");
        check(tr.advance(0xFF5E, 30) > 0, "～ is drawn (or its stand-in)");
        RgbCanvas c(100, 40);
        int end = tr.draw(c, 2, 0, "あa", 30, Rgb(255, 255, 255));
        check(end == 2 + 24 + 12, "draw returns the pen position");
        check(c.at(2 + 1 + 5, 15).r == 255 && c.at(2, 15).r == 0, "glyph pixels land after the left bearing");
        RgbCanvas s(60, 30);
        tr.draw(s, 0, 0, "あ", 15, Rgb(255, 255, 255));
        check(s.at(5, 8).r > 200 && s.at(5, 1).r == 0 && s.at(20, 8).r == 0, "scaled glyph covers half the cell");
        std::vector<std::string> w = tr.wrap("きょうはいいてんきですね", 30, 24 * 5);
        check(w.size() == 3 && w[0] == "きょうはい", "Japanese wraps by width");
        tr.draw(c, -20, -10, "あああああああ", 30, Rgb(1, 2, 3));  // clipped, no crash
    }
    {   // framebuffer pixel formats round trip (the console screens)
        const uint8_t rgb[3] = {0xF8, 0xFC, 0x08};
        for (int fmt = 0; fmt < 5; fmt++) {
            uint8_t px[4] = {0, 0, 0, 0}, back[3];
            rgbToFramebuffer(rgb, fmt, px);
            framebufferToRGB(px, 1, fmt, fmt == 0 ? 4 : (fmt == 1 ? 3 : 2), back);
            bool ok = back[0] == (fmt == 4 ? 0xF0 : 0xF8) && back[2] == (fmt == 4 ? 0x00 : 0x08);
            check(ok, "framebuffer format " + std::to_string(fmt) + " round trip");
        }
    }
    {   // the kept picture painted onto a screen (dimmed, see-through, the entry's band): the same bytes as the
        // per-pixel arithmetic it replaced (picturePixelRGB, the tone, the band's shade, rgbToFramebuffer), every
        // channel value, both picture sizes, every format, tone and a few shades
        auto reference = [](const uint8_t *pic, unsigned n, unsigned pb, int tone, unsigned from, unsigned keep, int fmt,
                            unsigned bpp, uint8_t *fb) {
            for (unsigned i = 0; i < n; i++, pic += pb, fb += bpp) {
                uint8_t c[3];
                picturePixelRGB(pic, pb, c);
                unsigned r = c[0], g = c[1], b = c[2];
                if (tone == 1) r = (r >> 3) + (r >> 4), g = (g >> 3) + (g >> 4), b = (b >> 3) + (b >> 4);
                else if (tone == 2) r >>= 1, g >>= 1, b >>= 1;
                if (i >= from) r = (r * keep) >> 8, g = (g * keep) >> 8, b = (b * keep) >> 8;
                const uint8_t o[3] = {(uint8_t)r, (uint8_t)g, (uint8_t)b};
                rgbToFramebuffer(o, fmt, fb);
            }
        };
        bool same = true;
        unsigned cases = 0;
        const unsigned n = 256 * 3;  // every value of each channel, a column's worth at a time, half of it in the band
        std::vector<uint8_t> pic(n * 3), a(n * 4), b(n * 4);
        for (unsigned pb : {2u, 3u})
            for (int fmt = 0; fmt < 5 && same; fmt++)
                for (int tone = 0; tone < 3 && same; tone++)
                    for (unsigned keep : {255u - 185u, 0u, 128u, 255u})
                        for (int pass = 0; pass < 4 && same; pass++) {
                            for (unsigned i = 0; i < n; i++) {  // pass 0-2: channel `pass` runs through every value
                                const unsigned v = i & 255, o = (i * 2654435761u) >> 8;
                                const unsigned r = pass == 0 ? v : o & 255, g = pass == 1 ? v : (o >> 8) & 255,
                                               bb = pass == 2 ? v : (o >> 16) & 255;
                                if (pb == 3) {
                                    pic[i * 3] = (uint8_t)r, pic[i * 3 + 1] = (uint8_t)g, pic[i * 3 + 2] = (uint8_t)bb;
                                } else {  // the 16-bit picture: every value of the field (the low bits of v)
                                    const unsigned px = pass == 3 ? (i * 40503u) & 0xFFFF
                                                                  : ((r & 31) << 11) | ((g & 63) << 5) | (bb & 31);
                                    pic[i * 2] = (uint8_t)px, pic[i * 2 + 1] = (uint8_t)(px >> 8);
                                }
                            }
                            const unsigned bpp = fmt == 0 ? 4 : fmt == 1 ? 3 : 2;
                            std::fill(a.begin(), a.end(), 0x5A);
                            std::fill(b.begin(), b.end(), 0x5A);
                            for (unsigned from : {0u, n / 2, n, 1u, 2u, 3u, n - 5}) {  // the band can start off a word
                                reference(pic.data(), n, pb, tone, from, keep, fmt, bpp, a.data());
                                pictureColumnToFramebuffer(pic.data(), n, pb, tone, from, keep, fmt, bpp, b.data());
                                same = same && a == b;
                                cases++;
                            }
                        }
        check(same && cases == 2 * 5 * 3 * 4 * 4 * 7, "painted picture: the same bytes as the per-pixel arithmetic");
        // the screen straight to grey: the same as through the colour copy
        bool grey = true;
        std::vector<uint8_t> fb(40 * 24 * 4), rgb(40 * 24 * 3), g1(40 * 24), g2(40 * 24);
        for (size_t i = 0; i < fb.size(); i++) fb[i] = (uint8_t)((i * 2654435761u) >> 11);
        for (int fmt = 0; fmt < 5; fmt++) {
            const unsigned bpp = fmt == 0 ? 4 : fmt == 1 ? 3 : 2;
            framebufferColumnsToRGB(fb.data(), 40, 24, fmt, bpp, rgb.data());
            greyFromRGBInto(rgb.data(), 40, 24, g1.data());
            framebufferColumnsToGrey(fb.data(), 40, 24, fmt, bpp, g2.data());
            grey = grey && g1 == g2;
        }
        check(grey, "framebuffer straight to grey: the same as through the colour copy, every format");
        // a glyph's column blended into a 16-bit screen: each channel (c * a + old * (255 - a)) / 255
        bool blended = true;
        for (int fmt = 2; fmt < 5; fmt++)
            for (unsigned i = 0; i < 256 * 40 && blended; i++) {
                const unsigned q = i * 2654435761u, c = (i + 7) * 40503u * 65537u;
                const uint8_t alpha = (uint8_t)i, col[3] = {(uint8_t)c, (uint8_t)(c >> 8), (uint8_t)(c >> 16)};
                uint8_t px[2] = {(uint8_t)(q >> 9), (uint8_t)(q >> 17)}, old[3], want[2] = {px[0], px[1]};
                framebufferToRGB(px, 1, fmt, 2, old);
                if (alpha) {
                    for (int k = 0; k < 3; k++) old[k] = (uint8_t)((col[k] * alpha + old[k] * (255 - alpha)) / 255);
                    rgbToFramebuffer(old, fmt, want);
                }
                blendColumn16(px, 2, &alpha, 1, 1, fmt, col[0], col[1], col[2]);
                blended = px[0] == want[0] && px[1] == want[1];
            }
        check(blended, "glyph pixels blended into 16-bit screens: each channel's exact mix");
        std::vector<uint32_t> from(1003), to(1003, 9);
        for (size_t i = 0; i < from.size(); i++) from[i] = (uint32_t)i * 2654435761u;
        copyWords(to.data(), from.data(), 1001 * 4);
        check(!memcmp(to.data(), from.data(), 1001 * 4) && to[1001] == 9 && to[1002] == 9, "copyWords copies what it is asked to");
    }
    {   // glyphs scaled to a size: the same pixels as the plain area average, and the font asked once a character
        struct NoiseFont : GlyphSource {
            unsigned asked = 0;
            int cellWidth() const override { return 24; }
            int cellHeight() const override { return 30; }
            bool metrics(uint32_t cp, GlyphInfo &gi) override {
                asked++;
                if (cp == 0x2603) return false;
                gi.left = (int)(cp % 3) - 1, gi.width = 1 + (int)(cp % 24), gi.advance = 25;
                return true;
            }
            bool pixels(uint32_t cp, uint8_t *out) override {
                for (unsigned i = 0; i < 24 * 30; i++) {
                    const unsigned v = (cp * 31 + i) * 2654435761u;
                    out[i] = (v >> 29) < 5 ? 0 : (uint8_t)((v >> 20 & 15) * 17);
                }
                return true;
            }
        } noise;
        TextRenderer nr(noise);
        bool same = true;
        for (uint32_t cp = 0x4E00; cp < 0x4E00 + 30 && same; cp++)
            for (int size = 9; size <= 30 && same; size++) {
                RgbCanvas got(60, 40), want(60, 40);
                nr.draw(got, 10, 2, std::string{(char)0xE4, (char)(0x80 | (cp >> 6 & 63)), (char)(0x80 | (cp & 63))}, size, Rgb(255, 255, 255));
                GlyphInfo gi;
                noise.metrics(cp, gi);
                uint8_t cell[24 * 30];
                noise.pixels(cp, cell);
                const float s = (float)size / 30, inv = 1.0f / s;
                const int w = (int)std::ceil(gi.width * s), ox = (int)std::lround(gi.left * s);
                for (int dy = 0; dy < size; dy++)
                    for (int dx = 0; dx < w; dx++) {
                        const float sy0 = dy * inv, sy1 = (dy + 1) * inv, sx0 = dx * inv, sx1 = (dx + 1) * inv;
                        float sum = 0, area = 0;
                        for (int sy = (int)sy0; sy < 30 && sy < sy1; sy++) {
                            const float wy = std::min<float>(sy + 1, sy1) - std::max<float>(sy, sy0);
                            if (wy <= 0) continue;
                            for (int sx = (int)sx0; sx < 24 && sx < sx1 && sx < gi.width; sx++) {
                                const float wx = std::min<float>(sx + 1, sx1) - std::max<float>(sx, sx0);
                                if (wx <= 0) continue;
                                sum += wx * wy * cell[sy * 24 + sx];
                                area += wx * wy;
                            }
                        }
                        if (area <= 0) continue;
                        const float a = sum / area * 1.25f;
                        const uint8_t v = a > 255 ? 255 : (uint8_t)a;
                        want.blend(10 + ox + dx, 2 + dy, Rgb(255, 255, 255), v);
                    }
                same = got.px == want.px;
            }
        check(same, "scaled glyphs: the plain area average's pixels, sizes 9-30");
        const unsigned before = noise.asked;
        for (int i = 0; i < 50; i++) nr.width("\xE4\xB8\x80\xE4\xB8\x81\xE2\x98\x83", 15 + i % 3);
        check(noise.asked - before <= 3, "a character's metrics are asked of the font once: " + std::to_string(noise.asked - before));
        check(nr.advance(0x2603, 30) == nr.advance('?', 30), "remembered too: a character the font lacks (? instead)");
    }
    if (argc < 2) {
        printf(fails ? "%d FAILED\n" : "ALL PASSED (no dictionary: view tests skipped)\n", fails);
        return fails ? 1 : 0;
    }
    FileReader dr(argv[1]);
    Dictionary dict;
    std::string err;
    if (!dict.open(&dr, err)) { printf("dictionary: %s\n", err.c_str()); return 1; }
    LookupView v(dict, tr);
    {   // the entry laid out from the dictionary's display runs (dicts/ files) or its sense lines (dict.bin)
        LookupView e(dict, tr);
        e.setText({"食べる"});
        const EntryLayout &l = e.entryLayout();
        bool chip = false, numbered = false, title = dict.title().empty(), furigana = false;
        for (int r = 0; r < l.rowCount(); r++)
            for (int k = l.row(r).first; k < l.row(r).first + l.row(r).count; k++) {
                const EntryLayout::Span &sp = l.span(k);
                const std::string t(l.text(sp), sp.len);
                chip |= sp.kind == EntryLayout::K_CHIP;
                furigana |= sp.kind == EntryLayout::K_RUBY;
                numbered |= t.rfind("1. ", 0) == 0;
                title |= t == dict.title();
            }
        check(l.rowCount() > 3 && numbered, "entry: rows laid out, the first sense numbered");
        check(title, "entry: the dictionary's name shown (dicts/ files)");
        if (dict.version() >= 3) check(chip && furigana, "entry: tag chips and furigana in a dicts/ file's entry");
        RgbCanvas top(400, 240);
        e.drawTop(top);
        bool drawn = false;
        for (int y = 60; y < 200 && !drawn; y++)
            for (int x = 10; x < 300 && !drawn; x++) drawn = top.at(x, y).r > 200;
        check(drawn, "entry: drawn below the headword");
        check(!e.scroll(-1), "entry: can't scroll above the top");
    }
    {   // frequency ranks (dict.bin built with --freq): shown, and homographs listed most common first
        SearchOutput so = scanAt(dict, "しょうか", 0);
        std::vector<uint32_t> ranks;
        for (const Result &r : so.results) {
            if (r.surface != "しょうか") break;
            Entry e;
            if (dict.entry(r.entryId, e)) ranks.push_back(e.freqRank);
        }
        bool ranked = !ranks.empty() && ranks[0] > 0;
        if (ranked) {
            bool ordered = true;
            for (size_t i = 1; i < ranks.size(); i++)
                if (ranks[i] && ranks[i] < ranks[i - 1]) ordered = false;
            check(ordered, "homographs in frequency order (しょうか: #" + std::to_string(ranks[0]) + " first)");
            v.setText({"しょうか"});
            RgbCanvas top(400, 240);
            v.drawTop(top);  // the rank is drawn on the headword line
            check(v.result() != nullptr, "ranked entry shown");
        } else {
            printf("note: this dict.bin has no frequency ranks (built without --freq)\n");
        }
    }

    const char *line = "また明日、一緒に見に行こう！今度は友達も一緒に来るよ。楽しみだね。";
    v.setText({line});
    check(v.hasResult() && !v.selectedText().empty(), "a word is selected at the start: " + v.selectedText());
    if (getenv("UI_DEBUG"))
        for (const LookupView::Row &r : v.rows()) {
            std::string t;
            for (int i = r.first; i < r.end; i++) utf8Append(t, v.cells()[i].cp);
            printf("row y=%d [%s] last x+w=%d\n", r.y, t.c_str(), v.cells()[r.end - 1].x + v.cells()[r.end - 1].w);
        }
    check(v.rows().size() == 3 && v.rows()[0].end - v.rows()[0].first == 14,
          "13 wide characters to a row, ！ hanging at the end of the first");
    {   // tap 一 -> 一緒に
        int c = cellOf(v, "一");
        check(c >= 0 && tapCell(v, c), "tapping 一 changes the selection");
        check(v.selectedText() == "一緒に" || v.selectedText() == "一緒", "the longest word from there: " + v.selectedText());
        check(v.sentence() == line, "the sentence is the block");
        std::string first = v.result() ? std::to_string(v.result()->entryId) : "";
        check(v.page(1) && v.page(-1) && v.result() && std::to_string(v.result()->entryId) == first, "L/R page and come back");
        LookupView::Button b;
        const LookupView::Cell &cl = v.cells()[c];
        check(!v.tap(cl.x + cl.w / 2, 8 + 15, b) && b == LookupView::kNone, "tapping the shown word again: nothing to redraw");
        int comma = cellOf(v, "、");
        check(!tapCell(v, comma), "punctuation can't be selected");
    }
    {   // D-pad: words
        std::string at = v.selectedText();
        check(v.moveWord(1), "right: the next word");
        std::string next = v.selectedText();
        check(next != at && next.compare(0, 3, "見") == 0, "after 一緒に comes 見…: " + next);
        check(v.moveWord(-1) && v.selectedText().compare(0, 3, "一") == 0, "left goes back: " + v.selectedText());
        while (v.moveWord(-1)) {}
        check(v.selectedText().compare(0, 3, "ま") == 0, "left stops at the first word: " + v.selectedText());
        while (v.moveWord(1)) {}
        check(v.selectedCell() >= 0 && v.cells()[v.selectedCell()].row == 2 && !v.moveWord(1),
              "right stops at the last word: " + v.selectedText());
    }
    {   // looking up ahead while idle: finite, and moving still works afterwards
        v.setText({line});
        int n = 0;
        while (v.prefetch() && n < 100) n++;
        check(n >= 2 && n < 20, "words looked up ahead: " + std::to_string(n));
        std::string before = v.selectedText();
        check(v.moveWord(1) && v.selectedText() != before && v.moveWord(-1) && v.selectedText() == before,
              "moving over prefetched words");
        while (v.moveWord(1)) {}
    }
    {   // D-pad: rows
        check(v.moveRow(-1) && v.cells()[v.selectedCell()].row == 1, "up: the row above");
        check(v.moveRow(-1) && v.cells()[v.selectedCell()].row == 0 && !v.moveRow(-1), "up on the top row: nothing");
        check(v.moveRow(1) && v.cells()[v.selectedCell()].row == 1, "down: the row below");
    }
    {   // kinsoku: no row starts with 、。！ or a small kana
        v.setText({"ああああああああああああああ。ああああああああああああ、、あああああああっあああああ"});
        bool ok = true;
        for (const LookupView::Row &r : v.rows()) {
            uint32_t cp = v.cells()[r.first].cp;
            if (cp == 0x3002 || cp == 0x3001 || cp == 0xFF01 || cp == 0x3063) ok = false;
            const LookupView::Cell &last = v.cells()[r.end - 1];
            if (last.x + last.w > 320 - 2) ok = false;  // stays on the screen
        }
        check(ok, "rows never start with punctuation, and stay on the screen");
    }
    {   // several blocks: separate rows, words move across them
        v.setText({"ジャンプもふんわりと高く上がるのだな。", "はい"});
        check(v.rows().back().block == 1 && v.rows().back().y > v.rows()[v.rows().size() - 2].y + 34,
              "a second block below, with a gap");
        while (v.moveWord(1)) {}
        check(v.sentence() == "はい", "right goes on into the next block");
        int f = cellOf(v, "ふ");
        tapCell(v, f);
        check(v.selectedText() == "ふんわり", "ふんわり: " + v.selectedText());
        // L/R: every match of the longest word, at most two of each shorter length, no lone kana
        size_t n = 0;
        std::vector<std::string> surf;
        const Result *first = v.result();
        uint32_t firstId = first ? first->entryId : 0;
        do {
            surf.push_back(v.result()->surface);
            v.page(1);
            n++;
        } while (v.result()->entryId != firstId && n < 50);
        bool lone = false, prefix = false;
        for (const std::string &s : surf) lone |= utf8Length(s) == 1;
        check(n >= 1 && n <= 16 && !lone, "matches to page through: " + std::to_string(n));
        (void)prefix;
    }
    {   // buttons and the hide toggle
        LookupView::Button b;
        v.tap(60, 220, b);
        check(b == LookupView::kSave, "Save button");
        v.tap(160, 220, b);
        check(b == LookupView::kHide, "Hide button");
        v.tap(270, 225, b);
        check(b == LookupView::kClose, "Close button");
        v.tap(160, 190, b);
        check(b == LookupView::kNone, "the hint line is no button");
    }
    {   // drawing: the selection's background, saved words, a long entry that scrolls
        v.setText({"もう何も食べられなかった。"});
        int c = cellOf(v, "食");
        tapCell(v, c);
        check(v.selectedText() == "食べられなかった", "conjugated word selected whole: " + v.selectedText());
        check(v.result() && !v.result()->reasons.empty(), "with its conjugation: " + (v.result() ? v.result()->reasons : ""));
        RgbCanvas top(400, 240), bottom(320, 240);
        v.drawTop(top);
        v.drawBottom(bottom);
        const LookupView::Cell &cl = v.cells()[c];
        Rgb bg = bottom.at(cl.x, 8 + 2);  // inside the highlight, above the glyph
        check(bg.r == 43 && bg.g == 49 && bg.b == 60, "the selected word has its background");
        check(top.at(0, 0).r == 0, "the entry band is dark");
        v.markSaved();
        v.setStatus("Saved", Rgb(123, 216, 143));
        check(v.moveWord(-1), "move on after saving");
        RgbCanvas b2(320, 240);
        v.drawBottom(b2);
        Rgb saved = b2.at(cl.x + 6, 8 + 17);
        check(saved.g > saved.r && saved.g > 150, "a saved word is green");
        tapCell(v, cellOf(v, "何"));
        int scrolled = 0;
        while (v.scroll(1) && scrolled < 500) scrolled++;
        check(scrolled < 500, "scrolling stops at the end");
        check(!v.scroll(1) && (scrolled == 0 || v.scroll(-1000)), "and back to the top");
        v.setHidden(true);
        RgbCanvas t2(400, 240);
        v.drawTop(t2, LookupView::Panel::Hidden);
        bool blank = true;
        for (uint8_t p : t2.px) blank &= p == 0;
        check(blank, "hidden: nothing drawn over the game");
        RgbCanvas t3(400, 240);
        v.drawTop(t3, LookupView::Panel::SeeThrough);
        check(t3.at(0, 0).r == 0 && t3.at(0, 0).g == 0, "see-through: no band behind the entry");
        bool text = false;
        for (uint8_t p : t3.px) text |= p > 100;
        check(text, "see-through: the entry is still drawn");
        RgbCanvas b3(320, 240);
        v.drawBottom(b3, LookupView::Panel::Hidden);
        blank = true;
        for (uint8_t p : b3.px) blank &= p == 0;
        check(blank, "a hidden touchscreen panel: nothing drawn, not even the buttons");
        v.setHidden(false);
    }
    {   // the panels swapped: the text on the top screen (400 wide), the entry and buttons below
        v.setText({"この先に宝箱があるらしいぞ。気をつけて進むんだ。"});
        v.setTextOnTop(true);
        int widest = 0;
        for (const LookupView::Cell &cl : v.cells()) widest = std::max(widest, cl.x + cl.w);
        check(widest > 320 && widest <= 400, "the text is laid out for the top screen");
        LookupView::Button b;
        check(!v.tap(60, 30, b) && b == LookupView::kNone, "a tap on the entry doesn't select text");
        v.tap(300, 215, b);
        check(b == LookupView::kClose, "the buttons are still on the touchscreen");
        check(v.moveWord(1) && v.hasResult(), "the D-pad moves through the text");
        RgbCanvas top(400, 240), bottom(320, 240);
        v.drawTop(top);
        v.drawBottom(bottom);
        check(top.at(399, 120).r == 15 && top.at(399, 120).g == 18, "the text panel fills the top screen");
        bool entry = false;
        for (int y = 10; y < 190 && !entry; y++)
            for (int x = 10; x < 310 && !entry; x++) entry = bottom.at(x, y).r > 200;
        check(entry, "the entry is drawn on the touchscreen");
        v.setTextOnTop(false);
        widest = 0;
        for (const LookupView::Cell &cl : v.cells()) widest = std::max(widest, cl.x + cl.w);
        check(widest <= 320, "and back on the touchscreen");
    }
    {   // text with nothing in the dictionary, and long text that scrolls on the touchscreen
        v.setText({"ABC"});
        RgbCanvas t(400, 240), b(320, 240);
        v.drawTop(t);
        v.drawBottom(b);
        std::string many;
        for (int i = 0; i < 12; i++) many += "今日は天気がいいですね。";
        v.setText({many});
        while (v.moveWord(1)) {}
        int sc = v.selectedCell();
        int y = v.rows()[v.cells()[sc].row].y;
        check(y > 174, "the last word is below the first screenful");
        LookupView::Button bt;
        const LookupView::Cell &last = v.cells()[sc];
        int c2 = -1;
        for (int ty = 8; ty < 182 && c2 != sc; ty += 5) c2 = v.charAt(last.x + last.w / 2, ty);
        check(c2 == sc, "the text scrolled so the selection is on screen");
        (void)bt;
    }
    {   // the game's line breaks: rows start there, and the text shrinks so the lines fit
        LookupView v(dict, tr);
        v.setText({"ドリームストーンはパジャマウンテンの\nどこかにあるらしいが…"});
        check(v.blocks()[0] == "ドリームストーンはパジャマウンテンのどこかにあるらしいが…", "line breaks out of the text");
        int d = cellOf(v, "ど");
        check(d >= 0 && v.cells()[d].row == 1 && v.cells()[d].x == 12, "the game's second line starts a row");
        check(v.rows().size() == 2 && v.textSize() < 27, "smaller text: 18 characters fit a row");
        LookupView w(dict, tr);
        w.setText({"今日は\nいい天気"});
        check(w.textSize() == 27 && w.rows().size() == 2, "short lines keep the big text");
        w.setText({"ああああああああああああああああああああ"});
        int r2 = -1;
        for (size_t i = 0; i < w.cells().size() && r2 < 0; i++) if (w.cells()[i].row == 1) r2 = (int)i;
        check(r2 > 0 && w.cells()[r2].x == 12 + w.textSize() / 2, "a game line too long for a row goes on indented");
        w.setText({"Press the\nbutton"});
        check(w.blocks()[0] == "Press the button", "English words broken across lines keep their space");
    }
    {   // the text is split into words a step at a time while the player reads: a press at any moment goes to the same words
        const std::vector<std::string> text = {"月に１万円づつ銀行に\n払い込んだ。2人は20歳です。", "この先に宝箱があるらしいぞ。３つある！"};
        auto walk = [&](int stepsBetween) {
            LookupView v(dict, tr);
            v.setText(text);
            std::string way;
            for (int dir : {1, -1})
                do {
                    for (int k = 0; k < stepsBetween && v.prefetch(); k++) {}
                    way += v.selectedText() + "|";
                } while (v.moveWord(dir));
            int guard = 0;
            while (v.prefetch() && guard++ < 1000) {}
            check(guard < 1000 && !v.prefetch(), "the idle work ends");
            return way;
        };
        const std::string all = walk(1000);
        bool same = all.size() > 100;
        for (int steps : {0, 1, 2, 3, 7}) same = same && walk(steps) == all;
        check(same, "word by word, the same words however far the text was split: " + all.substr(0, 90));
    }
    {   // known words: green wherever they are
        KnownWords kw;
        MemReader list("# words with cards\n天気\n天気\r\n  \n食べる\n");
        check(kw.openFile(&list) && kw.size() == 2 && kw.has("天気") && !kw.has("今日"), "the known words list");
        LookupView v(dict, tr);
        v.setKnown(&kw);
        v.setText({"今日はいい天気だから\nケーキを食べた"});
        int guard = 0;
        while (v.prefetch() && guard++ < 1000) {}
        check(v.cellKnown(cellOf(v, "天")) && v.cellKnown(cellOf(v, "気")) && !v.cellKnown(cellOf(v, "今")), "a known word is green");
        check(v.cellKnown(cellOf(v, "食")), "a known word conjugated (食べた: 食べる) is green");
        check(v.takeRedraw() && !v.takeRedraw(), "the screens are redrawn once for it");
        {   // only what is written: a kanji word known doesn't make kana that share its reading green
            KnownWords k2;
            MemReader l2("外\n弟子\nいらっしゃる\n幅\n");
            k2.openFile(&l2);
            LookupView f(dict, tr);
            f.setKnown(&k2);
            f.setText({"デシーズを倒した挑戦者がいらっしゃいましたのよ"});
            guard = 0;
            while (f.prefetch() && guard++ < 1000) {}
            check(!f.cellKnown(cellOf(f, "デ")) && !f.cellKnown(cellOf(f, "が")) && !f.cellKnown(cellOf(f, "の")),
                  "kana that only sound like known kanji words stay white");
            check(f.cellKnown(cellOf(f, "ら")) && f.cellKnown(cellOf(f, "ま")), "いらっしゃいました: いらっしゃる is known");
        }
        LookupView s(dict, tr);
        s.setKnown(&kw);
        s.setText({"ケーキとケーキ"});
        guard = 0;
        while (s.prefetch() && guard++ < 1000) {}
        check(!s.cellKnown(cellOf(s, "ケ", 1)), "not known before it is saved");
        tapCell(s, cellOf(s, "ケ"));
        s.markSaved();
        s.unmarkSaved();
        s.markSaved("line 1");
        check(s.savedTag() && *s.savedTag() == "line 1" && s.anySaved(), "a word saved in this lookup: its save can be undone");
        s.unmarkSaved();
        check(!s.savedTag() && !s.anySaved(), "undone: Save again");
        s.markSaved();
        check(s.cellKnown(cellOf(s, "ケ", 1)) && kw.has("ケーキ"), "saving a word turns it green elsewhere too");
        // Y: marked known by hand, and taken back
        LookupView y(dict, tr);
        KnownWords k3;
        y.setKnown(&k3);
        y.setText({"こんにちは、今日はこんにちは"});
        guard = 0;
        while (y.prefetch() && guard++ < 1000) {}
        std::vector<std::string> forms = y.selectedForms();
        check(!forms.empty() && !y.cellKnown(cellOf(y, "こ", 1)), "a word to mark: " + (forms.empty() ? std::string() : forms[0]));
        for (const std::string &f : forms) k3.add(f);
        y.refreshKnown();
        check(y.cellKnown(cellOf(y, "こ", 1)), "marked known: green everywhere");
        for (const std::string &f : forms) k3.remove(f);
        y.refreshKnown();
        check(!y.cellKnown(cellOf(y, "こ", 1)) && k3.size() == 0, "unmarked: white again");
        {   // searched where it is (known.txt on the SD card): sorted, then card words appended out of order
            const std::string text = "# words with cards\n" "いらっしゃる\n外\n天気\r\n幅\n弟子\n" "食べる\nあいつ\n";
            MemReader file(text);
            KnownWords kf;
            check(kf.openFile(&file, 8) && kf.size() == 7 && kf.fileWords() == 6 && kf.fileBlocks() > 1,
                  "known.txt searched on the card: indexed in blocks, the appended word kept aside");
            check(kf.has("天気") && kf.has("あいつ") && kf.has("いらっしゃる") && !kf.has("天") && !kf.has("今日"),
                  "known.txt searched on the card: the same answers");
            LookupView v2(dict, tr);
            v2.setKnown(&kf);
            v2.setText({"今日はいい天気だから\nケーキを食べた"});
            guard = 0;
            while (v2.prefetch() && guard++ < 1000) {}
            check(v2.cellKnown(cellOf(v2, "天")) && v2.cellKnown(cellOf(v2, "食")) && !v2.cellKnown(cellOf(v2, "今")),
                  "known words searched on the card are green");
            // the saved and marked words added at a session's first read: no read of the file for any of them
            struct Counting : Reader {
                MemReader r;
                unsigned reads = 0;
                explicit Counting(const std::string &t) : r(t) {}
                bool read(uint32_t off, void *dst, uint32_t len) override { reads++; return r.read(off, dst, len); }
                uint32_t size() override { return r.size(); }
            } counted(text);
            KnownWords ks;
            check(ks.openFile(&counted, 8), "known.txt opened");
            const unsigned opened = counted.reads;
            ks.add(std::vector<std::string>{"猫", "天気", "", "あいつ", "犬", "猫"});
            ks.add("鳥");
            ks.add("天気");
            check(counted.reads == opened, "saved words added without a read of known.txt");
            check(ks.has("猫") && ks.has("犬") && ks.has("鳥") && ks.has("天気") && ks.has("あいつ") && !ks.has("今日"),
                  "saved words are known, and the list's");
            for (const char *w : {"猫", "鳥", "天気", "あいつ"}) ks.remove(w);
            check(!ks.has("猫") && !ks.has("鳥") && ks.has("犬") && ks.has("天気") && ks.has("あいつ"),
                  "a word taken back stays known when known.txt has it");
        }
        {   // an unsorted list (or many card words appended): blocks stay small, every word still found
            std::string text;
            std::vector<std::string> words;
            for (int i = 2999; i >= 0; i--) {  // in reverse order: all but the first out of order
                words.push_back("w" + std::to_string(100000 + i));
                text += words.back() + "\n";
            }
            text += "zz1\nzz2\n";  // in order again after the run
            MemReader file(text);
            KnownWords ku;
            const bool opened = ku.openFile(&file, 256);
            check(opened && ku.fileBlocks() > text.size() / 512,
                  "an unsorted known.txt: still cut into small blocks (" + std::to_string(ku.fileBlocks()) + ")");
            bool all = ku.has("zz1") && ku.has("zz2") && !ku.has("w0") && !ku.has("zz");
            for (const std::string &w : words) all = all && ku.has(w);
            check(all, "an unsorted known.txt: every word found, nothing else");
            MemReader huge(std::string(100 * 1024, 'a') + "\n");
            KnownWords kh;
            check(!kh.openFile(&huge, 2048), "a known.txt with a 100 KB line is refused, not read into one big block");
        }
    }
    {   // display runs: plain paragraphs (dictionaries other than Jitendex) give mined.tsv its definition
        std::vector<std::string> senses;
        const std::string plain = std::string("\x01\x01\x01") + "a meaning" + "\x01\x01\x01" + "another";
        sensesFromRuns(dict, plain.data(), plain.size(), senses);
        check(senses.size() == 2 && senses[0] == "1. a meaning" && senses[1] == "2. another",
              "plain paragraphs are the senses when there are no others: " + (senses.empty() ? "" : senses[0]));
        const std::string mixed = std::string("\x01\x03\x01") + "the sense" + "\x01\x01\x01" + "a plain line";
        sensesFromRuns(dict, mixed.data(), mixed.size(), senses);
        check(senses.size() == 1 && senses[0] == "1. the sense", "with real senses, plain lines stay out (Jitendex)");
        // a broken ruby run (no end, the reading's mark last): nothing read past the runs
        const std::string ruby = std::string("\x01\x01\x01") + "x\x05" + "\xe6\xbc\xa2" + "\x06";
        char text[64];
        runsAsText(ruby.data(), ruby.size(), dict, text, sizeof(text));
        BoxFont font;
        TextRenderer rr(font);
        EntryLayout lay(rr);
        lay.reserve();
        lay.clear(12, 376);
        lay.addRuns(ruby.data(), ruby.size(), dict);
        check(std::string(text).find("x") == 0, "a ruby run cut short: no read past its end");
    }
    {   // text with no word in it: Select (another dictionary) has nothing to look up again
        LookupView v(dict, tr);
        v.setText({"「…！」"});
        v.dictionaryChanged();
        v.setDictionaryPlace(1, 2);
        check(!v.result() && v.selectedForms().empty(), "punctuation only: Select doesn't crash, nothing selected");
    }
    {   // L/R: Y and A act on the match on screen, not the first one
        LookupView v(dict, tr);
        v.setText({"今日は"});
        const std::vector<std::string> first = v.selectedForms();
        bool paged = v.page(1);
        const Result *r = v.result();
        const std::vector<std::string> other = v.selectedForms();
        check(paged && r && !first.empty() && !other.empty() && first != other &&
                  std::find(other.begin(), other.end(), r->surface) != other.end(),
              "the forms follow the match on screen: " + (other.empty() ? std::string() : other[0]));
    }
    {   // a save belongs to its match: L/R to another match can save that one; undo gives back the saved spellings
        LookupView v(dict, tr);
        v.setText({"今日は"});
        const std::vector<std::string> first = v.selectedForms();
        v.markSaved("line one");
        const bool here = v.savedTag() && *v.savedTag() == "line one";
        v.page(1);
        const bool otherFree = !v.savedTag();
        v.page(-1);
        const std::vector<std::string> *forms = v.savedForms();
        const bool same = forms && *forms == first;
        v.setDictionaryPlace(1, 2);  // as after Select: another dictionary's match at the same place
        const bool otherDict = !v.savedTag();
        v.setDictionaryPlace(0, 2);
        v.unmarkSaved();
        check(here && otherFree && same && otherDict && !v.savedTag() && !v.anySaved(),
              "saves are per match and dictionary; undo uses the spellings saved");
    }
    {   // "Known words in green" off: nothing looked for, nothing green
        KnownWords kw;
        MemReader list("天気\n");
        kw.openFile(&list);
        LookupView v(dict, tr);
        v.setKnown(&kw);
        v.setShowKnown(false);
        v.setText({"今日はいい天気だから"});
        int guard = 0;
        while (v.prefetch() && guard++ < 1000) {}
        const bool off = !v.cellKnown(cellOf(v, "天"));
        v.setShowKnown(true);
        guard = 0;
        while (v.prefetch() && guard++ < 1000) {}
        check(off && v.cellKnown(cellOf(v, "天")), "known words in green can be turned off (and on again)");
    }
    {   // another dictionary open (Select): known words wait for the first one to come back
        KnownWords kw;
        MemReader list("天気\n");
        kw.openFile(&list);
        LookupView v(dict, tr);
        v.setKnown(&kw);
        v.setText({"今日はいい天気だから\nケーキを食べた"});
        v.splitAll();
        v.setOnHomeDictionary(false);
        int guard = 0;
        while (v.prefetch() && guard++ < 1000) {}
        check(!v.cellKnown(cellOf(v, "天")), "known words aren't checked while another dictionary is open");
        v.setOnHomeDictionary(true);
        guard = 0;
        while (v.prefetch() && guard++ < 1000) {}
        check(v.cellKnown(cellOf(v, "天")), "...and are once the first one is back");
    }
    {   // hotkeys: names, and one that is part of another waits for it
        check(keyComboName(keys::ZL | keys::ZR) == "ZL + ZR" && keyComboName(0) == "Off" &&
                  keyComboName(keys::Y) == "Y", "hotkey names: " + keyComboName(keys::L | keys::R | keys::Down));
        HotkeyDispatcher d;
        d.set(0, keys::ZL | keys::ZR);
        d.set(1, keys::ZL);
        d.set(2, keys::Y);
        check(d.update(keys::Y, keys::Y, 0) == 2, "a hotkey part of no other: at once");
        check(d.update(keys::ZL, keys::ZL, 1000) == -1, "ZL (part of ZL + ZR) waits");
        check(d.update(keys::ZL | keys::ZR, keys::ZR, 1100) == 0, "then ZR: ZL + ZR");
        check(d.update(keys::ZL, keys::ZL, 2000) == -1 && d.update(0, 0, 2080) == 1, "ZL let go quickly: ZL");
        check(d.update(keys::ZL, keys::ZL, 3000) == -1 && d.update(keys::ZL, 0, 3100) == -1 &&
                  d.update(keys::ZL, 0, 3300) == 1, "ZL held: ZL after a moment");
        check(d.update(keys::ZL | keys::ZR, keys::ZL | keys::ZR, 4000) == 0, "both at once: the longer one");
        check(d.update(keys::A, keys::A, 5000) == -1, "other buttons: nothing");
        // the menu's (the fourth) beside a read that contains it, and Select for a read
        d.set(0, keys::Select | keys::R);
        d.set(1, 0);
        d.set(3, keys::Select);
        check(d.update(keys::Select, keys::Select, 6000) == -1 && d.update(0, 0, 6060) == 3, "Select let go: the menu");
        check(d.update(keys::Select, keys::Select, 7000) == -1 &&
                  d.update(keys::Select | keys::R, keys::R, 7100) == 0, "Select + R: the read, not the menu");
        d.set(0, keys::Select);
        d.set(3, keys::X);
        check(d.update(keys::Select, keys::Select, 8000) == 0 && d.update(keys::X, keys::X, 9000) == 3,
              "Select reads at once, X opens the menu");
        check((keys::Usable & keys::Select) && keyComboName(keys::Select | keys::R) == "R + Select", "Select may be used");
    }
    {   // the menu's hotkey: always one this console has buttons for
        check(menuCombo(0, true) == keys::Select && menuCombo(1u << 20, true) == keys::Select, "none saved: Select");
        check(menuCombo(keys::X | keys::L, false) == (keys::X | keys::L), "a saved one is kept");
        check(menuCombo(keys::ZL, true) == keys::ZL && menuCombo(keys::ZL, false) == keys::Select &&
                  menuCombo(keys::R | keys::ZR, false) == keys::Select, "ZL / ZR only where the console has them");
    }
    {   // the game goes on once everything has been let go for a while, not at the first look that says so
        ReleaseWait w;
        check(!w.update(false, 1000) && !w.update(true, 1010), "a button that bounces: not yet");
        check(!w.update(true, 1100) && !w.update(false, 1110) && !w.update(false, 1180), "let go: a while from then");
        check(w.update(false, 1190), "...and then the game goes on");
        ReleaseWait n;
        check(!n.update(false, 0) && n.update(false, 80), "nothing held at all");
    }
    {   // the menu screens
        MenuView m(tr);
        m.setTitle("Kotoba3DS");
        std::vector<MenuItem> items;
        for (int i = 0; i < 12; i++) {
            MenuItem it;
            it.label = "Item " + std::to_string(i);
            it.value = i % 2 ? "on" : "";
            it.help = "Help for item " + std::to_string(i);
            items.push_back(it);
        }
        m.setItems(items);
        m.setButtons({"\uE000 Choose", "\uE001 Close"});
        int b = -1;
        check(m.tap(100, MenuView::kRowTop + MenuView::kRowH + 5, b) == 1 && b == -1, "a tap on a row");
        check(m.tap(250, 220, b) == -1 && b == 1, "a tap on the second button");
        while (m.move(1)) {}
        check(m.selected() == 11 && m.scroll() > 0, "the list scrolls to the last item");
        check(m.tap(100, MenuView::kRowTop + 2, b) == m.scroll(), "taps count from the first row shown");
        RgbCanvas top(400, 240), bottom(320, 240);
        m.drawTop(top);
        m.drawBottom(bottom);
        bool help = false;
        for (int y = 50; y < 80 && !help; y++)
            for (int x = 14; x < 200 && !help; x++) help = top.at(x, y).r > 200;
        check(help, "the highlighted item's help is on the top screen");
        MenuView q(tr);
        q.setMessage("No saved words yet.");
        q.setButtons({"\uE001 Back"});
        RgbCanvas qb(320, 240);
        q.drawBottom(qb);
        check(q.selected() == -1, "a message screen has no rows");
    }
    {   // a word that starts with a number is looked up with the number in kanji (2人 as 二人)
        auto num = [](const std::string &t, size_t at, size_t wantBytes, const char *want) {
            size_t bytes = 0;
            std::string k;
            const bool ok = kanjiNumberAt(t, at, bytes, k);
            return want ? ok && bytes == wantBytes && k == want : !ok;
        };
        check(num("2人", 0, 1, "二") && num("20歳", 0, 2, "二十") && num("100円", 0, 3, "百") && num("1000", 0, 4, "千") &&
                  num("10000", 0, 5, "一万") && num("12345", 0, 5, "一万二千三百四十五") && num("0点", 0, 1, "零") &&
                  num("100000000", 0, 9, "一億") && num("２人", 0, 3, "二") && num("１０日", 0, 6, "十"),
              "numbers in kanji: 2 二, 20 二十, 100 百, 1000 千, 10000 一万, 12345, 0 零, 一億, full-width digits");
        check(num("1,000円", 0, 5, "千") && num("12,345,678", 0, 10, "千二百三十四万五千六百七十八") &&
                  num("1,00", 0, 1, "一") && num("1234,567", 0, 4, "千二百三十四"),
              "thousands commas: 1,000 千; a comma not followed by three digits ends the number");
        check(num("1.5倍", 0, 0, nullptr) && num("21日", 1, 0, nullptr) && num("1234567890123", 0, 0, nullptr) &&
                  num("人", 0, 0, nullptr),
              "not a number of its own: a decimal, the 1 of 21, more than 12 digits, no digit");
        SearchOutput so = scanWordAt(dict, "2人で行く", 0);
        check(!so.results.empty() && so.results[0].matchedKey == "二人" && so.results[0].surface == "2人" &&
                  so.query == "2人",
              "2人で行く: 二人 first, as written 2人 (" + (so.results.empty() ? std::string("none") : so.results[0].matchedKey) + ")");
        SearchOutput plain = scanWordAt(dict, "人で", 0), same = scanAt(dict, "人で", 0);
        bool sameResults = plain.results.size() == same.results.size() && plain.query == same.query;
        for (size_t i = 0; sameResults && i < plain.results.size(); i++)
            sameResults = plain.results[i].entryId == same.results[i].entryId && plain.results[i].surface == same.results[i].surface;
        check(sameResults, "no number there: scanAt's results as they were");
        LookupView n(dict, tr);
        n.setText({"2人で20歳の誕生日を祝った"});
        const EntryLayout &l = n.entryLayout();
        const std::string head = l.rowCount() ? std::string(l.text(l.span(l.row(0).first)), l.span(l.row(0).first).len) : "";
        check(n.selectedText() == "2人" && head == "二人", "the lookup opens on 2人 shown as 二人 [" + n.selectedText() + "] " + head);
        n.moveWord(1);
        check(n.selectedText() == "で", "the next word after 2人 is で, not 人 [" + n.selectedText() + "]");
        n.moveWord(1);
        check(n.selectedText() == "20歳", "20歳 as 二十歳 [" + n.selectedText() + "]");
        n.moveWord(-1);
        n.moveWord(-1);
        check(n.selectedText() == "2人", "back to 2人 in two moves [" + n.selectedText() + "]");
        LookupView m3(dict, tr);
        m3.setText({"3つある"});
        const std::vector<std::string> forms = m3.selectedForms();
        check(m3.selectedText() == "3つ" && std::find(forms.begin(), forms.end(), "三つ") != forms.end() &&
                  std::find(forms.begin(), forms.end(), "三ツ") == forms.end(),
              "3つ: known as 三つ (the kanji spellings, no katakana made of it)");
    }
    printf(fails ? "%d FAILED\n" : "ALL PASSED\n", fails);
    return fails ? 1 : 0;
}

