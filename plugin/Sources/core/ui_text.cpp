// Built for speed (the plugin's C++ is otherwise built for size): the lookup screens' drawing.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("O2")
#endif
#include "core/ui_text.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "core/kana.hpp"
#include "core/wrap.hpp"

namespace kt {

bool TextRenderer::reserveMetrics() {
    if (!metricsTried_) {
        metricsTried_ = true;
        metrics_ = (Metric *)malloc(kMetrics * sizeof(Metric));
        if (metrics_)
            for (unsigned i = 0; i < kMetrics; i++) metrics_[i].cp = kNoCp;
    }
    return metrics_ != nullptr;
}

bool TextRenderer::metrics(uint32_t cp, GlyphInfo &gi) {
    if ((!metrics_ && !reserveMetrics()) || cp >= kNoCp) return font_.metrics(cp, gi);
    Metric &m = metrics_[(cp * 2654435761u) >> 22];  // 10 bits: kMetrics
    if (m.cp != cp) {
        GlyphInfo g;
        const bool found = font_.metrics(cp, g);
        if (found && (g.left != (int8_t)g.left || g.width != (uint8_t)g.width || g.advance != (uint8_t)g.advance)) {
            gi = g;  // more than the system font's fields hold: not remembered
            return true;
        }
        m.cp = cp;
        m.found = found;
        m.left = (int8_t)g.left;
        m.width = (uint8_t)g.width;
        m.advance = (uint8_t)g.advance;
    }
    if (!m.found) return false;
    gi.left = m.left;
    gi.width = m.width;
    gi.advance = m.advance;
    return true;
}

// The character drawn for cp, and (found set) its metrics when the font has it: on the console each metrics() is a
// search of the system font's character map, so the one that found the character is the answer too.
uint32_t TextRenderer::fallback(uint32_t cp, GlyphInfo *gi, bool *found) {
    GlyphInfo local;
    GlyphInfo &g = gi ? *gi : local;
    bool ok = true;
    uint32_t to = '?';
    if (metrics(cp, g)) to = cp;
    else if (cp == 0xFF5E && metrics(0x301C, g)) to = 0x301C;  // ～ -> 〜
    else if (cp >= 0xFF01 && cp <= 0xFF5E && metrics(cp - 0xFEE0, g)) to = cp - 0xFEE0;  // full-width ASCII
    else ok = false;  // '?': not asked yet
    if (found) *found = ok;
    return to;
}

int TextRenderer::advance(uint32_t cp, int size) {
    GlyphInfo gi;
    bool found = false;
    const uint32_t to = fallback(cp, &gi, &found);
    if (!found && !metrics(to, gi)) return 0;  // the stand-in '?' (metrics() of the character found: the same)
    return (int)std::lround(gi.advance * (float)size / font_.cellHeight());
}

int TextRenderer::width(const std::string &text, int size) {
    int w = 0;
    for (size_t i = 0; i < text.size();) w += advance(utf8Next(text, i), size);
    return w;
}

TextRenderer::~TextRenderer() {
    free(slots_);
    free(slab_);
    free(metrics_);
}

bool TextRenderer::reserve() {
    if (slab_) return true;
    reserveMetrics();
    if (!slots_) slots_ = (Slot *)malloc(kSlots * sizeof(Slot));
    if (!slots_) return false;
    std::fill(slots_, slots_ + kSlots, Slot());
    for (size_t bytes : {(size_t)96 * 1024, (size_t)48 * 1024, (size_t)16 * 1024})  // as much as fits
        if ((slab_ = (uint8_t *)malloc(bytes)) != nullptr) {
            slabBytes_ = bytes;
            break;
        }
    slabUsed_ = 0;
    count_ = 0;
    return slab_ != nullptr;
}

// The glyph scaled to `size` (made once, then kept: the same characters are drawn on every redraw).
const TextRenderer::Scaled *TextRenderer::scaled(uint32_t cp, int size) {
    if (size <= 0 || size > 255) return nullptr;
    const uint32_t key = (cp << 8) | (uint32_t)size;
    if (!slab_ && !reserve()) return nullptr;
    unsigned at = (key * 2654435761u) >> 22;  // 10 bits: kSlots
    while (slots_[at].key && slots_[at].key != key) at = (at + 1) & (kSlots - 1);
    if (slots_[at].key == key) {
        const Slot &sl = slots_[at];
        found_.advance = sl.advance;
        found_.ox = sl.ox;
        found_.w = sl.w;
        found_.h = sl.h;
        found_.alpha = slab_ + sl.off;
        return &found_;
    }
    GlyphInfo gi;
    if (!metrics(cp, gi)) return nullptr;
    const int cw = font_.cellWidth(), ch = font_.cellHeight();
    const float s = (float)size / ch;  // destination pixels per source pixel
    Slot g;
    g.key = key;
    g.advance = (int16_t)std::lround(gi.advance * s);
    g.ox = (int16_t)std::lround(gi.left * s);
    int w = (gi.width > 0 && cp != ' ' && cp != 0x3000) ? (int)std::ceil(gi.width * s) : 0;
    g.h = (uint16_t)size;
    const size_t bytes = (size_t)(w > 0 ? w : 0) * size;
    if (bytes > slabBytes_) w = 0;
    if (slabUsed_ + bytes > slabBytes_ || count_ + 1 > kSlots * 3 / 4) {  // full: start over
        std::fill(slots_, slots_ + kSlots, Slot());
        slabUsed_ = 0;
        count_ = 0;
        at = (key * 2654435761u) >> 22;
    }
    cell_.resize((size_t)cw * ch);
    uint8_t *alpha = slab_ + slabUsed_;
    if (w > 0 && font_.pixels(cp, cell_.data())) {
        // area-weighted resampling: each destination pixel averages the source area it covers;
        // the cell holds the glyph's pixels from column 0. The shares of the source columns and rows are worked out
        // once (they repeat for every pixel of a column / row), and empty source pixels, most of a glyph, add
        // nothing: the same sums in the same order.
        std::fill(alpha, alpha + (size_t)w * size, 0);
        const float inv = 1.0f / s;
        auto shares = [inv](int n, int cells, int limit, std::vector<float> &share, std::vector<uint16_t> &at) {
            share.clear();  // per pixel d: [first cell, cells) in at, their shares in share
            at.clear();
            for (int d = 0; d < n; d++) {
                const float a0 = d * inv, a1 = (d + 1) * inv;
                int from = -1, count = 0;
                const size_t begin = share.size();
                for (int c = (int)a0; c < cells && c < a1 && c < limit; c++) {
                    const float v = std::min<float>(c + 1, a1) - std::max<float>(c, a0);
                    if (v <= 0) continue;  // only ever the first or the last cell
                    if (from < 0) from = c;
                    share.push_back(v);
                    count++;
                }
                at.push_back((uint16_t)(from < 0 ? 0 : from));
                at.push_back((uint16_t)count);
                at.push_back((uint16_t)begin);
            }
        };
        shares(w, cw, gi.width, wx_, atx_);
        shares(size, ch, ch, wy_, aty_);
        static float value[256];  // a cell's alpha as a float
        if (value[255] == 0)
            for (int i = 0; i < 256; i++) value[i] = (float)i;
        for (int dy = 0; dy < size; dy++) {
            const unsigned sy0 = aty_[dy * 3], rows = aty_[dy * 3 + 1];
            const float *wy = wy_.data() + aty_[dy * 3 + 2];
            for (int dx = 0; dx < w; dx++) {
                const unsigned sx0 = atx_[dx * 3], cols = atx_[dx * 3 + 1];
                const float *wx = wx_.data() + atx_[dx * 3 + 2];
                const uint8_t *cell = cell_.data() + (size_t)sy0 * cw + sx0;
                unsigned any = 0;
                for (unsigned r = 0; r < rows; r++, cell += cw)
                    for (unsigned c = 0; c < cols; c++) any |= cell[c];
                if (!any) continue;  // the pixel stays 0
                float sum = 0, area = 0;
                cell = cell_.data() + (size_t)sy0 * cw + sx0;
                for (unsigned r = 0; r < rows; r++, cell += cw)
                    for (unsigned c = 0; c < cols; c++) {
                        const float v = wx[c] * wy[r];
                        area += v;
                        if (cell[c]) sum += v * value[cell[c]];
                    }
                if (area <= 0) continue;
                float a = sum / area * 1.25f;  // a slight boost: thin strokes stay solid when shrunk
                alpha[(size_t)dy * w + dx] = a > 255 ? 255 : (uint8_t)a;
            }
        }
    } else {
        w = 0;
    }
    g.w = (uint16_t)w;
    g.off = (uint32_t)slabUsed_;
    slabUsed_ += (size_t)w * size;
    while (slots_[at].key) at = (at + 1) & (kSlots - 1);
    slots_[at] = g;
    count_++;
    found_.advance = g.advance;
    found_.ox = g.ox;
    found_.w = g.w;
    found_.h = g.h;
    found_.alpha = alpha;
    return &found_;
}

int TextRenderer::drawChar(Canvas &c, int x, int y, uint32_t cp, int size, Rgb color) {
    const Scaled *g = scaled(fallback(cp), size);
    if (!g) return x;
    if (g->w > 0) c.blendBlock(x + g->ox, y, g->w, g->h, g->alpha, color);
    return x + g->advance;
}

int TextRenderer::draw(Canvas &c, int x, int y, const std::string &text, int size, Rgb color) {
    return draw(c, x, y, text.data(), text.size(), size, color);
}

int TextRenderer::draw(Canvas &c, int x, int y, const char *text, size_t len, int size, Rgb color) {
    for (size_t i = 0; i < len;) x = drawChar(c, x, y, utf8Next(text, len, i), size, color);
    return x;
}

static TextRenderer *g_wrapRenderer = nullptr;  // wrapText takes a plain function
static int g_wrapSize = 0;
static float wrapWidth(const std::string &s) { return (float)g_wrapRenderer->width(s, g_wrapSize); }

std::vector<std::string> TextRenderer::wrap(const std::string &text, int size, int maxWidth) {
    g_wrapRenderer = this;
    g_wrapSize = size;
    return wrapText(text, (float)maxWidth, wrapWidth);
}

}  // namespace kt
