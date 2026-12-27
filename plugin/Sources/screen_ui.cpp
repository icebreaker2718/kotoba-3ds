// Built for speed (the plugin's C++ is otherwise built for size): every redraw of the lookup
// screens runs through here.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("O2")
#endif
#include "screen_ui.hpp"

#include <3ds.h>

#include <algorithm>
#include <cstring>

#include "core/bmp.hpp"

namespace CTRPluginFramework {

// ---------------------------------------------------------------------------
// System font (CTRPF has mapped the shared font; libctru's font functions read it)
// ---------------------------------------------------------------------------
SystemFont::SystemFont() {
    TGLP_s *tglp = fontGetGlyphInfo(nullptr);
    if (!tglp || !tglp->sheetData) return;
    if (tglp->sheetFmt != GPU_A4 && tglp->sheetFmt != GPU_A8) return;
    cellW_ = tglp->cellWidth;
    cellH_ = tglp->cellHeight;
    fmt_ = tglp->sheetFmt;
    sheetW_ = tglp->sheetWidth;
    sheetH_ = tglp->sheetHeight;
    perRow_ = tglp->nRows;
    perSheet_ = tglp->nRows * tglp->nLines;
    ok_ = cellW_ > 0 && cellH_ > 0 && perRow_ > 0 && perSheet_ > 0 && (sheetW_ & 7) == 0;
}

int SystemFont::glyphIndex(uint32_t cp) {
    FINF_s *finf = fontGetInfo(nullptr);
    int idx = fontGlyphIndexFromCodePoint(nullptr, cp);
    if (idx < 0 || idx == 0xFFFF) return -1;
    if (finf && idx == finf->alterCharIndex && cp != '?') return -1;  // the font's "missing" glyph
    return idx;
}

bool SystemFont::metrics(uint32_t cp, kt::GlyphInfo &info) {
    if (!ok_) return false;
    int idx = glyphIndex(cp);
    if (idx < 0) return false;
    charWidthInfo_s *cwi = fontGetCharWidthInfo(nullptr, idx);
    if (!cwi) return false;
    info.left = cwi->left;
    info.width = cwi->glyphWidth;
    info.advance = cwi->charWidth;
    return true;
}

bool SystemFont::pixels(uint32_t cp, uint8_t *out) {
    if (!ok_) return false;
    int idx = glyphIndex(cp);
    if (idx < 0) return false;
    const u8 *sheet = (const u8 *)fontGetGlyphSheetTex(nullptr, idx / perSheet_);
    if (!sheet) return false;
    int inSheet = idx % perSheet_;
    // glyph cells are laid out in rows with a 1-pixel border; the sheet is 8x8 tiles, each in
    // Morton (Z) order
    int x0 = (inSheet % perRow_) * (cellW_ + 1) + 1, y0 = (inSheet / perRow_) * (cellH_ + 1) + 1;
    static const uint8_t kMorton[8] = {0, 1, 4, 5, 16, 17, 20, 21};  // a tile's column; its row: twice that
    const int w = std::min(cellW_, sheetW_ - x0);  // the cell's columns inside the sheet
    memset(out, 0, (size_t)cellW_ * cellH_);
    for (int y = 0; y < cellH_ && y0 + y < sheetH_; y++, out += cellW_) {
        const int py = y0 + y, row = (py >> 3) * (sheetW_ >> 3) * 64 + 2 * kMorton[py & 7];
        for (int x = 0; x < w; x++) {
            const int px = x0 + x, pos = row + (px >> 3) * 64 + kMorton[px & 7];
            if (fmt_ == GPU_A4) out[x] = (uint8_t)(((sheet[pos >> 1] >> ((pos & 1) * 4)) & 0xF) * 0x11);
            else out[x] = sheet[pos];
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// Screen
// ---------------------------------------------------------------------------
// The framebuffer is stored column by column, bottom to top: pixel (x, y) is at
// base + (x * column + 239 - y) * bpp, `column` = Stride / bpp pixels (240 plus any gap).
// x / 255 for x in [0, 255 * 255], without a division (the ARM11 has no divide instruction, and
// at -Os gcc calls a library routine for each): checked for every x.
static inline unsigned Div255(unsigned x) { return (x + 1 + (x >> 8)) >> 8; }

ScreenCanvas::ScreenCanvas(const Screen &s)
    : base_((u8 *)s.LeftFramebuffer), fmt_((int)s.Format), bpp_(s.BytesPerPixel),
      column_(s.BytesPerPixel ? s.Stride / s.BytesPerPixel : 240) {
    width = s.IsTop ? 400 : 320;
    height = 240;
}

void ScreenCanvas::fill(int x, int y, int w, int h, kt::Rgb c) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > width) w = width - x;
    if (y + h > height) h = height - y;
    if (w <= 0 || h <= 0) return;
    uint8_t rgb[3] = {c.r, c.g, c.b}, px[4];
    kt::rgbToFramebuffer(rgb, fmt_, px);
    if (bpp_ == 4 && !((uintptr_t)base_ & 3)) {  // RGBA8: a word per pixel
        const u32 v = (u32)px[0] | (u32)px[1] << 8 | (u32)px[2] << 16 | (u32)px[3] << 24;
        for (int xx = x; xx < x + w; xx++) {
            u32 *q = (u32 *)(void *)at(xx, y + h - 1);
            for (int k = 0; k < h; k++) q[k] = v;
        }
        return;
    }
    if (bpp_ == 2 && !((uintptr_t)base_ & 1)) {  // 16-bit formats: a halfword per pixel (the same bytes, low first)
        const u16 v = (u16)(px[0] | px[1] << 8);
        for (int xx = x; xx < x + w; xx++) {
            u16 *q = (u16 *)(void *)at(xx, y + h - 1);
            int k = 0;
            if ((uintptr_t)q & 2) q[k++] = v;
            const u32 two = (u32)v << 16 | v;  // then two pixels a word, eight at a time
            for (; k + 8 <= h; k += 8) {
                u32 *d = (u32 *)(void *)(q + k);
                d[0] = two, d[1] = two, d[2] = two, d[3] = two;
            }
            for (; k < h; k++) q[k] = v;
        }
        return;
    }
    if (bpp_ == 3) {  // BGR8: four pixels in three words
        const u32 b = px[0], g = px[1], r = px[2];
        const u32 w0 = b | g << 8 | r << 16 | b << 24, w1 = g | r << 8 | b << 16 | g << 24, w2 = r | b << 8 | g << 16 | r << 24;
        for (int xx = x; xx < x + w; xx++) {
            u8 *p = at(xx, y + h - 1);
            int k = 0;
            for (; k < h && ((uintptr_t)p & 3); k++, p += 3) p[0] = px[0], p[1] = px[1], p[2] = px[2];
            u32 *d = (u32 *)(void *)p;
            for (; k + 8 <= h; k += 8, d += 6) d[0] = w0, d[1] = w1, d[2] = w2, d[3] = w0, d[4] = w1, d[5] = w2;
            for (p = (u8 *)d; k < h; k++, p += 3) p[0] = px[0], p[1] = px[1], p[2] = px[2];
        }
        return;
    }
    for (int xx = x; xx < x + w; xx++) {
        u8 *p = at(xx, y + h - 1);  // the column runs upwards in memory
        for (int k = 0; k < h; k++, p += bpp_)
            for (unsigned b = 0; b < bpp_; b++) p[b] = px[b];
    }
}

void ScreenCanvas::blend(int x, int y, kt::Rgb c, uint8_t a) {
    if (x < 0 || y < 0 || x >= width || y >= height || !a) return;
    u8 *p = at(x, y);
    if (a == 255) {
        uint8_t rgb[3] = {c.r, c.g, c.b};
        kt::rgbToFramebuffer(rgb, fmt_, p);
        return;
    }
    uint8_t rgb[3];
    kt::framebufferToRGB(p, 1, fmt_, bpp_, rgb);
    rgb[0] = (uint8_t)Div255(c.r * a + rgb[0] * (255u - a));
    rgb[1] = (uint8_t)Div255(c.g * a + rgb[1] * (255u - a));
    rgb[2] = (uint8_t)Div255(c.b * a + rgb[2] * (255u - a));
    kt::rgbToFramebuffer(rgb, fmt_, p);
}

// blend() of a glyph, a column at a time (one column of the framebuffer is one run of memory,
// bottom to top): no call per pixel, and 8-bit formats read and written in place, a 32-bit pixel
// as one word.
void ScreenCanvas::blendBlock(int x, int y, int w, int h, const uint8_t *alpha, kt::Rgb c) {
    int x0 = x < 0 ? -x : 0, y0 = y < 0 ? -y : 0;
    int x1 = x + w > width ? width - x : w, y1 = y + h > height ? height - y : h;
    if (x0 >= x1 || y0 >= y1) return;
    if (bpp_ == 2 && fmt_ >= 2) {  // 16-bit formats: a column at a time, the format chosen once
        for (int dx = x0; dx < x1; dx++)
            kt::blendColumn16(at(x + dx, y + y0), -2, alpha + (size_t)y0 * w + dx, w, (unsigned)(y1 - y0), fmt_, c.r,
                              c.g, c.b);
        return;
    }
    if (bpp_ < 3) {  // anything else of 16 bits: as blend()
        kt::Canvas::blendBlock(x, y, w, h, alpha, c);
        return;
    }
    uint8_t full[4];
    {
        uint8_t rgb[3] = {c.r, c.g, c.b};
        kt::rgbToFramebuffer(rgb, fmt_, full);
    }
    const unsigned R = bpp_ - 1, G = bpp_ - 2, B = bpp_ - 3;  // RGBA8: A B G R, BGR8: B G R
    const bool words = bpp_ == 4 && !((uintptr_t)base_ & 3);   // RGBA8 pixels start word-aligned
    if (bpp_ == 3) {  // BGR8: red and blue in one multiply, as blendColumn16
        const u32 rb = (u32)c.r << 16 | c.b, cg = c.g;
        for (int dx = x0; dx < x1; dx++) {
            u8 *p = at(x + dx, y + y0);
            const uint8_t *a = alpha + (size_t)y0 * w + dx;
            for (int dy = y0; dy < y1; dy++, p -= 3, a += w) {
                const unsigned v = *a;
                if (!v) continue;
                if (v == 255) { p[0] = full[0], p[1] = full[1], p[2] = full[2]; continue; }
                const unsigned k = 255 - v;
                u32 q = rb * v + ((u32)p[2] << 16 | p[0]) * k;
                q = ((q + 0x00010001u + ((q >> 8) & 0x00FF00FFu)) >> 8) & 0x00FF00FFu;
                const unsigned g = Div255(cg * v + p[1] * k);
                p[0] = (u8)q, p[1] = (u8)g, p[2] = (u8)(q >> 16);
            }
        }
        return;
    }
    for (int dx = x0; dx < x1; dx++) {
        u8 *p = at(x + dx, y + y0);
        const uint8_t *a = alpha + (size_t)y0 * w + dx;
        for (int dy = y0; dy < y1; dy++, p -= bpp_, a += w) {
            const unsigned v = *a;
            if (!v) continue;
            if (v == 255) {
                for (unsigned b = 0; b < bpp_; b++) p[b] = full[b];
                continue;
            }
            const unsigned k = 255 - v;
            if (bpp_ == 4 && words) {
                const u32 old = *(const u32 *)(const void *)p;
                const u32 nr = Div255(c.r * v + (old >> 24) * k), ng = Div255(c.g * v + ((old >> 16) & 0xFF) * k),
                          nb = Div255(c.b * v + ((old >> 8) & 0xFF) * k);
                *(u32 *)(void *)p = (nr << 24) | (ng << 16) | (nb << 8) | full[0];
            } else {
                p[R] = (u8)Div255(c.r * v + p[R] * k);
                p[G] = (u8)Div255(c.g * v + p[G] * k);
                p[B] = (u8)Div255(c.b * v + p[B] * k);
            }
        }
    }
}

void ScreenCanvas::shade(int x, int y, int w, int h, uint8_t a) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > width) w = width - x;
    if (y + h > height) h = height - y;
    if (w <= 0 || h <= 0) return;
    const unsigned keep = 255 - a;
    const bool words = bpp_ == 4 && fmt_ == 0 && !((uintptr_t)base_ & 3);
    for (int xx = x; xx < x + w; xx++) {
        u8 *p = at(xx, y + h - 1);
        if (words) {  // RGBA8 a word at a time: the same bytes, one read and one write per pixel
            u32 *q = (u32 *)(void *)p;
            for (int k = 0; k < h; k++, q++) {  // B and R side by side in 16-bit lanes (255 * 255 fits)
                const u32 v = *q;
                const u32 br = ((((v >> 8) & 0x00FF00FFu) * keep) >> 8) & 0x00FF00FFu;
                const u32 g = ((((v >> 16) & 0xFFu) * keep) >> 8);
                *q = (br << 8) | (g << 16) | (v & 0xFFu);
            }
            continue;
        }
        for (int k = 0; k < h; k++, p += bpp_) {
            if (bpp_ >= 3) {  // 8 bits a channel (RGBA8 keeps its alpha byte)
                for (unsigned b = (fmt_ == 0 ? 1 : 0); b < bpp_; b++) p[b] = (u8)((p[b] * keep) >> 8);
            } else {
                uint8_t rgb[3];
                kt::framebufferToRGB(p, 1, fmt_, bpp_, rgb);
                for (int q = 0; q < 3; q++) rgb[q] = (uint8_t)((rgb[q] * keep) >> 8);
                kt::rgbToFramebuffer(rgb, fmt_, p);
            }
        }
    }
}

}  // namespace CTRPluginFramework
