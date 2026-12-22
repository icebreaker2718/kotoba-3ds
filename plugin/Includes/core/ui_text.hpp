// ui_text.hpp - anti-aliased text at any size from a bitmap font (on the 3DS: the system font's
// glyph sheets, 4-bit alpha, ~24 px), drawn onto any surface. Platform independent so the
// screens can be rendered on a PC for tests and previews exactly as the console draws them.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace kt {

struct Rgb {
    uint8_t r = 0, g = 0, b = 0;
    constexpr Rgb() = default;
    constexpr Rgb(uint8_t r_, uint8_t g_, uint8_t b_) : r(r_), g(g_), b(b_) {}
};

struct GlyphInfo {
    int left = 0;     // blank columns before the glyph's pixels
    int width = 0;    // columns of pixels
    int advance = 0;  // pen movement
};

// A bitmap font at its native size.
class GlyphSource {
public:
    virtual ~GlyphSource() {}
    virtual int cellWidth() const = 0;
    virtual int cellHeight() const = 0;
    // Metrics of cp; false if the font has no glyph for it.
    virtual bool metrics(uint32_t cp, GlyphInfo &info) = 0;
    // Alpha (0-255) of cp's cell into out (cellWidth x cellHeight bytes, row-major).
    virtual bool pixels(uint32_t cp, uint8_t *out) = 0;
};

// Something to draw on: a screen's framebuffer, or a picture in the tests.
class Canvas {
public:
    virtual ~Canvas() {}
    int width = 0, height = 0;
    virtual void fill(int x, int y, int w, int h, Rgb c) = 0;  // clipped by the implementation
    virtual void blend(int x, int y, Rgb c, uint8_t alpha) = 0;  // 255 = c, 0 = unchanged
    // Darkens a rectangle (alpha 255 = black).
    virtual void shade(int x, int y, int w, int h, uint8_t alpha) {
        for (int yy = y; yy < y + h; yy++)
            for (int xx = x; xx < x + w; xx++) blend(xx, yy, Rgb(0, 0, 0), alpha);
    }
    // blend() of a w x h block of alphas (row-major) at (x, y), clipped: a glyph. A canvas can do
    // it faster than pixel by pixel; the result must be blend()'s.
    virtual void blendBlock(int x, int y, int w, int h, const uint8_t *alpha, Rgb c) {
        for (int dy = 0; dy < h; dy++) {
            const int py = y + dy;
            if (py < 0 || py >= height) continue;
            const uint8_t *row = alpha + (size_t)dy * w;
            for (int dx = 0; dx < w; dx++)
                if (row[dx] && x + dx >= 0 && x + dx < width) blend(x + dx, py, c, row[dx]);
        }
    }
};

class TextRenderer {
public:
    explicit TextRenderer(GlyphSource &font) : font_(font) {}
    ~TextRenderer();
    TextRenderer(const TextRenderer &) = delete;
    TextRenderer &operator=(const TextRenderer &) = delete;
    GlyphSource &font() { return font_; }
    // Allocates the glyph cache now (else at the first glyph): the plugin does it before the OCR
    // model, so the cache's block sits at the bottom of the free memory. False if not even a
    // small one fits (glyphs are then not drawn).
    bool reserve();

    // `size` is the line's height in pixels (the font's cell scaled to it).
    int advance(uint32_t cp, int size);
    int width(const std::string &text, int size);
    // Draws text with its cell's top at y. Returns the x after the last character.
    int draw(Canvas &c, int x, int y, const std::string &text, int size, Rgb color);
    int draw(Canvas &c, int x, int y, const char *text, size_t len, int size, Rgb color);  // no copy made
    int drawChar(Canvas &c, int x, int y, uint32_t cp, int size, Rgb color);
    // Splits text into lines no wider than maxWidth (at spaces in English, anywhere in Japanese).
    std::vector<std::string> wrap(const std::string &text, int size, int maxWidth);

private:
    GlyphSource &font_;
    std::vector<uint8_t> cell_;
    std::vector<float> wx_, wy_;  // scaled(): how much of each source column / row a pixel covers
    std::vector<uint16_t> atx_, aty_;  // and where each pixel's begin in them
    // The characters' metrics, remembered: on the console each font_.metrics() of a kanji walks the system font's
    // character map entry by entry (~0.1 ms on an Old 3DS, several hundred times a redraw). A direct-mapped table
    // (a character has one place), so a clash only means asking the font again.
    struct Metric {
        uint32_t cp : 24, found : 8;
        int8_t left;
        uint8_t width, advance;
    };
    static const unsigned kMetrics = 1024;  // a power of 2 (8 KB)
    static const uint32_t kNoCp = 0xFFFFFFu;  // no character: an empty place
    Metric *metrics_ = nullptr;  // malloc'd at the first use, or in reserve(); without it the font is asked each time
    bool metricsTried_ = false;
    bool reserveMetrics();
    bool metrics(uint32_t cp, GlyphInfo &gi);  // font_.metrics(), remembered
    // Scaled glyphs, kept while the renderer lives (the plugin keeps it from one lookup to the
    // next): their pixels in one block, an open-addressing table over them, both allocated once,
    // so the cache never splits up the free memory. Full: emptied, and filled again.
    struct Slot {
        uint32_t key = 0;  // cp << 8 | size; 0 = empty
        int16_t advance = 0, ox = 0;
        uint16_t w = 0, h = 0;
        uint32_t off = 0;  // the pixels in slab_
    };
    struct Scaled {
        int advance = 0, ox = 0, w = 0, h = 0;
        const uint8_t *alpha = nullptr;  // w x h
    };
    static const unsigned kSlots = 1024;  // a power of 2
    Slot *slots_ = nullptr;  // malloc'd: running short of memory must not abort the plugin
    uint8_t *slab_ = nullptr;
    size_t slabBytes_ = 0;
    size_t slabUsed_ = 0;
    unsigned count_ = 0;
    Scaled found_;
    uint32_t fallback(uint32_t cp, GlyphInfo *gi = nullptr, bool *found = nullptr);
    const Scaled *scaled(uint32_t cp, int size);  // valid until the next call
};

}  // namespace kt
