// Speed/regression harness for the lookup screens: what opening a lookup and moving through it costs in SD card
// reads (on the console each read is ~3-4 ms: the reads, not the CPU, are most of a lookup's time), and everything the
// screens show, so a change made only for speed can be checked to show exactly the same.
//   bench_lookup dict.ktd known.txt texts.txt [file.ktm ...]
// texts.txt: one lookup per line, its blocks separated by TAB, a game line break inside a block written '|' (bench_cli's
// spotter output, one line per screen). Per lookup it prints the reads of: opening it (setText and the first drawing),
// the idle work after (prefetch: the neighbours looked up, the text split, known words checked), and each Circle Pad
// move to the next word to the end of the text; then a trace of what each state shows (the selection, the entry's
// rows and spans, the known-word marks, a hash of both screens' pixels). KT_TRACE=0 leaves the trace out,
// KT_READLOG=file logs every read ("R file offset length", phases OPEN / IDLE / MOVE), KT_DICTS=n .ktd files for the
// "1/n" (default 2), KT_ORDER=old gives the view its files after the text (as before 2026-12-14). The totals, and
// the font lookups (metrics() calls), go to stderr. Built as bench_cli: -O2, no sanitizers, all of core/ + vocr/.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "core/dict.hpp"
#include "core/entry_layout.hpp"
#include "core/kana.hpp"
#include "core/known_words.hpp"
#include "core/lookup_view.hpp"
#include "core/meta_dict.hpp"
#include "core/ui_text.hpp"

using namespace kt;

struct CountingReader : Reader {
    FILE *f = nullptr;
    uint32_t sz = 0;
    unsigned long reads = 0, bytes = 0;
    int id = 0;
    static FILE *log;  // KT_READLOG=file: every read, "file offset length"
    bool open(const char *p) {
        f = fopen(p, "rb");
        if (f) { fseek(f, 0, SEEK_END); sz = ftell(f); }
        return f != nullptr;
    }
    ~CountingReader() { if (f) fclose(f); }
    bool read(uint32_t o, void *d, uint32_t n) override {
        reads++;
        bytes += n;
        if (log) fprintf(log, "R %d %u %u\n", id, o, n);
        return f && !fseek(f, o, SEEK_SET) && fread(d, 1, n, f) == n;
    }
    uint32_t size() override { return sz; }
};

// 24x30 cells like the 3DS font (as test_ui's), with glyphs that differ per character so the pixel hash sees them.
// metrics() calls are counted: on the console each is a search of the system font's character map (libctru's
// fontGlyphIndexFromCodePoint walks its map sections, a linear scan in a scan section)
static unsigned long g_metricsCalls = 0, g_metricsCallsKanji = 0;
struct BoxFont : GlyphSource {
    int cellWidth() const override { return 24; }
    int cellHeight() const override { return 30; }
    bool metrics(uint32_t cp, GlyphInfo &gi) override {
        g_metricsCalls++;
        g_metricsCallsKanji += cp >= 0x3400 && cp <= 0x9FFF;
        bool wide = cp >= 0x2E80;
        gi.left = 1;
        gi.width = wide ? 22 : 10;
        gi.advance = (cp >= 0xE000 && cp < 0xF000) ? 25 : (wide ? 24 : 12);
        return true;
    }
    bool pixels(uint32_t cp, uint8_t *out) override {
        GlyphInfo gi;
        metrics(cp, gi);
        memset(out, 0, 24 * 30);
        for (int y = 4; y < 26; y++)
            for (int x = 0; x < gi.width; x++) out[y * 24 + x] = (uint8_t)(((cp * 2654435761u) >> ((x + y) & 15)) | 0x40);
        return true;
    }
};

struct RgbCanvas : Canvas {
    std::vector<uint8_t> px;
    RgbCanvas(int w, int h) { width = w; height = h; px.assign((size_t)w * h * 3, 0); }
    void fill(int x, int y, int w, int h, Rgb c) override {
        for (int yy = std::max(0, y); yy < std::min(height, y + h); yy++)
            for (int xx = std::max(0, x); xx < std::min(width, x + w); xx++) {
                uint8_t *p = &px[((size_t)yy * width + xx) * 3];
                p[0] = c.r, p[1] = c.g, p[2] = c.b;
            }
    }
    void blend(int x, int y, Rgb c, uint8_t a) override {
        if (x < 0 || y < 0 || x >= width || y >= height) return;
        uint8_t *p = &px[((size_t)y * width + x) * 3];
        p[0] = (uint8_t)((c.r * a + p[0] * (255 - a)) / 255);
        p[1] = (uint8_t)((c.g * a + p[1] * (255 - a)) / 255);
        p[2] = (uint8_t)((c.b * a + p[2] * (255 - a)) / 255);
    }
    uint64_t hash() const {
        uint64_t h = 1469598103934665603ull;
        for (uint8_t b : px) h = (h ^ b) * 1099511628211ull;
        return h;
    }
};

FILE *CountingReader::log = nullptr;
static std::vector<CountingReader *> g_files;
static unsigned long totalReads() {
    unsigned long n = 0;
    for (CountingReader *r : g_files) n += r->reads;
    return n;
}
static std::vector<CountingReader *> g_metaFiles;
static unsigned long metaReadsNow() {
    unsigned long n = 0;
    for (CountingReader *r : g_metaFiles) n += r->reads;
    return n;
}
static bool g_trace = true;
static int g_dicts = 2;
static bool g_oldOrder = false;

static void trace(LookupView &v, const char *what) {
    if (!g_trace) return;
    RgbCanvas top(400, 240), bottom(320, 240);
    v.drawTop(top);
    v.drawBottom(bottom);
    printf("  %s sel=[%s] results=%s top=%016llx bottom=%016llx\n", what, v.selectedText().c_str(),
           v.hasResult() ? v.query().c_str() : "-", (unsigned long long)top.hash(), (unsigned long long)bottom.hash());
    const EntryLayout &l = v.entryLayout();
    for (int r = 0; r < l.rowCount(); r++) {
        const EntryLayout::Row &row = l.row(r);
        printf("    row h%d:", row.height);
        for (int k = row.first; k < row.first + row.count; k++) {
            const EntryLayout::Span &s = l.span(k);
            printf(" [%d,%d s%d c%d d%d k%d %.*s]", s.x, s.y, s.size, s.color, s.deco, s.kind, (int)s.len, l.text(s));
        }
        printf("\n");
    }
    std::string known;
    for (size_t i = 0; i < v.cells().size(); i++) known += v.cellKnown((int)i) ? '1' : '0';
    printf("    known %s\n", known.c_str());
}

int main(int argc, char **argv) {
    if (argc < 4) {
        fprintf(stderr, "usage: bench_lookup dict.ktd known.txt texts.txt [file.ktm ...]\n");
        return 2;
    }
    g_trace = !getenv("KT_TRACE") || atoi(getenv("KT_TRACE"));
    if (getenv("KT_DICTS")) g_dicts = atoi(getenv("KT_DICTS"));
    g_oldOrder = getenv("KT_ORDER") && !strcmp(getenv("KT_ORDER"), "old");
    CountingReader dictFile, knownFile;
    if (!dictFile.open(argv[1]) || !knownFile.open(argv[2])) { fprintf(stderr, "can't open the files\n"); return 2; }
    g_files.push_back(&dictFile);
    g_files.push_back(&knownFile);
    std::string e;
    Dictionary dict;
    if (!dict.open(&dictFile, e)) { fprintf(stderr, "dictionary: %s\n", e.c_str()); return 3; }
    KnownWords known;
    if (!known.openFile(&knownFile)) { fprintf(stderr, "known.txt couldn't be opened\n"); return 3; }
    MetaSet meta;
    std::vector<CountingReader *> metaFiles;
    for (int a = 4; a < argc; a++) {
        CountingReader *r = new CountingReader();
        if (!r->open(argv[a]) || !meta.add(r, e)) { fprintf(stderr, "%s: %s\n", argv[a], e.c_str()); return 3; }
        g_files.push_back(r);
        metaFiles.push_back(r);
        g_metaFiles.push_back(r);
    }
    for (CountingReader *r : g_files) r->reads = r->bytes = 0;  // the session's opening isn't a lookup's
    for (size_t i = 0; i < g_files.size(); i++) g_files[i]->id = (int)i;  // 0 the dictionary, 1 known.txt, 2.. the .ktm
    if (getenv("KT_READLOG")) CountingReader::log = fopen(getenv("KT_READLOG"), "w");
    auto mark = [](const char *what) { if (CountingReader::log) fprintf(CountingReader::log, "%s\n", what); };
    BoxFont font;
    TextRenderer tr(font);
    FILE *tf = fopen(argv[3], "rb");
    if (!tf) return 2;
    char line[65536];
    unsigned long openFont = 0, openFontK = 0, moveFont = 0, moveFontK = 0, moveMeta = 0, lookups = 0, openReads = 0, idleReads = 0, moveReads = 0, moves = 0, metaReads = 0;
    double openUs = 0, moveUs = 0;
    std::vector<unsigned long> openHist;
    while (fgets(line, sizeof line, tf)) {
        std::string s = line;
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
        if (s.empty()) continue;
        std::vector<std::string> blocks;
        for (size_t p = 0;;) {
            size_t t = s.find('\t', p);
            std::string b = s.substr(p, t == std::string::npos ? std::string::npos : t - p);
            for (char &c : b) if (c == '|') c = '\n';
            blocks.push_back(b);
            if (t == std::string::npos) break;
            p = t + 1;
        }
        lookups++;
        printf("lookup %lu: %s\n", lookups, s.c_str());
        // as the plugin: a new view per lookup (OpenLookup / DropView), the dictionary and the files kept open
        LookupView *v = new LookupView(dict, tr);
        v->setKnown(&known);
        v->setShowKnown(true);
        mark("OPEN");
        unsigned long m0 = 0;
        for (CountingReader *r : metaFiles) m0 += r->reads;
        unsigned long r0 = totalReads();
        const unsigned long f0 = g_metricsCalls, k0 = g_metricsCallsKanji;
        auto t0 = std::chrono::steady_clock::now();
        // OpenLookup, then RunLookupView's first lines (the dictionary's place: KT_DICTS .ktd files, default 2);
        // KT_ORDER=old: the place and the files given after the text (before 2026-12-14: the entry laid out 3 times)
        if (!g_oldOrder) {
            v->setDictionaryPlace(0, g_dicts);
            v->setMeta(&meta);
        }
        v->setText(blocks);
        v->setDictionaryPlace(0, g_dicts);
        v->setMeta(&meta);
        {
            RgbCanvas top(400, 240), bottom(320, 240);  // the first drawing
            v->drawTop(top);
            v->drawBottom(bottom);
        }
        openUs += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
        const unsigned long ro = totalReads() - r0;
        openReads += ro;
        openHist.push_back(ro);
        unsigned long m1 = 0;
        for (CountingReader *r : metaFiles) m1 += r->reads;
        metaReads += m1 - m0;
        printf("  open: %lu reads (meta %lu), %lu font lookups (%lu kanji)\n", ro, m1 - m0, g_metricsCalls - f0,
               g_metricsCallsKanji - k0);
        openFont += g_metricsCalls - f0;
        openFontK += g_metricsCallsKanji - k0;
        trace(*v, "open");
        mark("IDLE");
        r0 = totalReads();
        unsigned steps = 0;
        while (v->prefetch() && steps < 100000) steps++;
        idleReads += totalReads() - r0;
        printf("  idle: %lu reads, %u steps\n", totalReads() - r0, steps);
        trace(*v, "idle");
        for (unsigned k = 0; k < 200; k++) {
            mark("MOVE");
            r0 = totalReads();
            const unsigned long mm0 = metaReadsNow(), mf0 = g_metricsCalls, mk0 = g_metricsCallsKanji;
            auto t1 = std::chrono::steady_clock::now();
            const bool moved = v->moveWord(1);
            if (moved) {
                RgbCanvas top(400, 240), bottom(320, 240);
                v->drawTop(top);
                v->drawBottom(bottom);
            }
            moveUs += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t1).count();
            if (!moved) break;
            moves++;
            moveReads += totalReads() - r0;
            moveMeta += metaReadsNow() - mm0;
            printf("  move %u: %lu reads (meta %lu), %lu font lookups (%lu kanji)\n", k + 1, totalReads() - r0,
                   metaReadsNow() - mm0, g_metricsCalls - mf0, g_metricsCallsKanji - mk0);
            moveFont += g_metricsCalls - mf0;
            moveFontK += g_metricsCallsKanji - mk0;
            trace(*v, "move");
            // idle again between presses, as the player reads
            mark("IDLE");
            r0 = totalReads();
            while (v->prefetch() && steps < 100000) steps++;
            idleReads += totalReads() - r0;
        }
        delete v;
    }
    fclose(tf);
    std::sort(openHist.begin(), openHist.end());
    fprintf(stderr,
            "%lu lookups: open %.1f reads avg (median %lu, p90 %lu; meta %.1f), %.0f us CPU avg; idle %.1f reads avg; "
            "%lu moves: %.2f reads avg (meta %.2f), %.0f us CPU avg\n",
            lookups, lookups ? (double)openReads / lookups : 0, openHist.empty() ? 0 : openHist[openHist.size() / 2],
            openHist.empty() ? 0 : openHist[openHist.size() * 9 / 10], lookups ? (double)metaReads / lookups : 0,
            lookups ? openUs / lookups : 0, lookups ? (double)idleReads / lookups : 0, moves,
            moves ? (double)moveReads / moves : 0, moves ? (double)moveMeta / moves : 0, moves ? moveUs / moves : 0);
    fprintf(stderr, "font lookups: open %.0f avg (%.0f kanji), move %.0f avg (%.0f kanji)\n",
            lookups ? (double)openFont / lookups : 0, lookups ? (double)openFontK / lookups : 0,
            moves ? (double)moveFont / moves : 0, moves ? (double)moveFontK / moves : 0);
    return 0;
}
