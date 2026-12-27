// Built for speed (the plugin's C++ is otherwise built for size): the screens are painted from here.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("O2")
#endif
#include "core/bmp.hpp"

#include <cstdio>
#include <cstring>
#include <vector>


namespace kt {

static uint32_t rd32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

bool screenshotRGB565(Reader &bmp, std::string &out, std::string &error) {
    uint8_t h[54];
    if (bmp.size() < sizeof(h) || !bmp.read(0, h, sizeof(h)) || h[0] != 'B' || h[1] != 'M') {
        error = "the screenshot is not a BMP file";
        return false;
    }
    uint32_t dataOff = rd32(h + 10);
    int32_t width = (int32_t)rd32(h + 18), height = (int32_t)rd32(h + 22);
    uint16_t bpp = rd16(h + 28);
    uint32_t compression = rd32(h + 30);
    // at most 400x480 from the plugin: a damaged header must not ask for a huge row, or one whose size wraps around
    const int32_t kMaxSide = 1024;
    if (compression != 0 || (bpp != 24 && bpp != 32) || width <= 0 || width > kMaxSide || height == 0 ||
        height > kMaxSide || height < -kMaxSide) {
        error = "unsupported screenshot format";
        return false;
    }
    bool bottomUp = height > 0;
    uint32_t H = bottomUp ? (uint32_t)height : (uint32_t)(-height);
    uint32_t W = (uint32_t)width;
    uint32_t outW = W < 400 ? W : 400, outH = H < 480 ? H : 480;
    uint32_t bytesPP = bpp / 8;
    uint32_t stride = (W * bytesPP + 3) & ~3u;

    char head[40];
    snprintf(head, sizeof(head), "K3RGB565 %lu %lu\n", (unsigned long)outW, (unsigned long)outH);
    out.assign(head);
    size_t base = out.size();
    out.resize(base + (size_t)outW * outH * 2);

    std::vector<uint8_t> row(stride);
    for (uint32_t y = 0; y < outH; y++) {
        uint32_t fileRow = bottomUp ? (H - 1 - y) : y;
        if (!bmp.read(dataOff + fileRow * stride, row.data(), stride)) {
            error = "could not read the screenshot";
            return false;
        }
        char *dst = &out[base + (size_t)y * outW * 2];
        for (uint32_t x = 0; x < outW; x++) {
            const uint8_t *p = &row[x * bytesPP];  // stored as B, G, R
            uint16_t v = (uint16_t)(((p[2] >> 3) << 11) | ((p[1] >> 2) << 5) | (p[0] >> 3));
            dst[x * 2] = (char)(v & 0xFF);
            dst[x * 2 + 1] = (char)(v >> 8);
        }
    }
    return true;
}

void framebufferToRGB(const uint8_t *px, unsigned count, int format, unsigned bpp, uint8_t *rgb) {
    for (unsigned i = 0; i < count; i++, px += bpp, rgb += 3) {
        uint16_t v = (uint16_t)(px[0] | (px[1] << 8));
        switch (format) {
        case 0: rgb[0] = px[3]; rgb[1] = px[2]; rgb[2] = px[1]; break;  // RGBA8: A, B, G, R
        case 1: rgb[0] = px[2]; rgb[1] = px[1]; rgb[2] = px[0]; break;  // BGR8: B, G, R
        case 2:                                                          // RGB565
            rgb[0] = (uint8_t)((v >> 8) & 0xF8);
            rgb[1] = (uint8_t)((v >> 3) & 0xFC);
            rgb[2] = (uint8_t)((v << 3) & 0xF8);
            break;
        case 3:                                                          // RGB5A1
            rgb[0] = (uint8_t)((v >> 8) & 0xF8);
            rgb[1] = (uint8_t)((v >> 3) & 0xF8);
            rgb[2] = (uint8_t)((v << 2) & 0xF8);
            break;
        default:                                                         // RGBA4
            rgb[0] = (uint8_t)((v >> 8) & 0xF0);
            rgb[1] = (uint8_t)((v >> 4) & 0xF0);
            rgb[2] = (uint8_t)(v & 0xF0);
            break;
        }
    }
}

template <int F>
static inline void pixelToRGB(const uint8_t *px, uint8_t *o) {
    if (F == 0) { o[0] = px[3]; o[1] = px[2]; o[2] = px[1]; return; }  // RGBA8: A, B, G, R
    if (F == 1) { o[0] = px[2]; o[1] = px[1]; o[2] = px[0]; return; }  // BGR8
    uint16_t v = (uint16_t)(px[0] | (px[1] << 8));
    if (F == 2) { o[0] = (uint8_t)((v >> 8) & 0xF8); o[1] = (uint8_t)((v >> 3) & 0xFC); o[2] = (uint8_t)((v << 3) & 0xF8); }
    else if (F == 3) { o[0] = (uint8_t)((v >> 8) & 0xF8); o[1] = (uint8_t)((v >> 3) & 0xF8); o[2] = (uint8_t)((v << 2) & 0xF8); }
    else { o[0] = (uint8_t)((v >> 8) & 0xF0); o[1] = (uint8_t)((v >> 4) & 0xF0); o[2] = (uint8_t)(v & 0xF0); }
}

template <int F>
static void columnsToRGB(const uint8_t *px, unsigned w, unsigned h, unsigned bpp, uint8_t *rgb) {
    const size_t rowBytes = (size_t)w * 3;
    for (unsigned x = 0; x < w; x++) {
        const uint8_t *src = px + (size_t)x * h * bpp;
        uint8_t *dst = rgb + (size_t)(h - 1) * rowBytes + x * 3;  // the column starts at the bottom
        for (unsigned k = 0; k < h; k++, src += bpp, dst -= rowBytes) pixelToRGB<F>(src, dst);
    }
}

void framebufferColumnsToRGB(const uint8_t *px, unsigned w, unsigned h, int format, unsigned bpp, uint8_t *rgb) {
    switch (format) {
    case 0: columnsToRGB<0>(px, w, h, bpp, rgb); break;
    case 1: columnsToRGB<1>(px, w, h, bpp, rgb); break;
    case 2: columnsToRGB<2>(px, w, h, bpp, rgb); break;
    case 3: columnsToRGB<3>(px, w, h, bpp, rgb); break;
    default: columnsToRGB<4>(px, w, h, bpp, rgb); break;
    }
}

std::string bmpHeader(unsigned w, unsigned h) {
    const unsigned stride = (w * 3 + 3) & ~3u, dataSize = stride * h;
    std::string out(54, '\0');
    auto put32 = [&](size_t at, uint32_t v) { for (int i = 0; i < 4; i++) out[at + i] = (char)((v >> (8 * i)) & 0xFF); };
    out[0] = 'B';
    out[1] = 'M';
    put32(2, 54 + dataSize);
    put32(10, 54);
    put32(14, 40);
    put32(18, w);
    put32(22, h);
    out[26] = 1;
    out[28] = 24;
    put32(34, dataSize);
    return out;
}

void rgbToFramebuffer(const uint8_t *rgb, int format, uint8_t *px) {
    uint8_t r = rgb[0], g = rgb[1], b = rgb[2];
    uint16_t v;
    switch (format) {
    case 0: px[0] = 0xFF; px[1] = b; px[2] = g; px[3] = r; return;  // RGBA8: A, B, G, R
    case 1: px[0] = b; px[1] = g; px[2] = r; return;                 // BGR8
    case 2: v = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)); break;
    case 3: v = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xF8) << 3) | ((b & 0xF8) >> 2) | 1); break;
    default: v = (uint16_t)(((r & 0xF0) << 8) | ((g & 0xF0) << 4) | (b & 0xF0) | 0xF); break;
    }
    px[0] = (uint8_t)(v & 0xFF);
    px[1] = (uint8_t)(v >> 8);
}

std::string bmpFromRGB(const uint8_t *rgb, unsigned w, unsigned h) {
    const unsigned stride = (w * 3 + 3) & ~3u, dataSize = stride * h;
    std::string out(54 + (size_t)dataSize, '\0');
    auto put32 = [&](size_t at, uint32_t v) { for (int i = 0; i < 4; i++) out[at + i] = (char)((v >> (8 * i)) & 0xFF); };
    out[0] = 'B';
    out[1] = 'M';
    put32(2, 54 + dataSize);
    put32(10, 54);
    put32(14, 40);
    put32(18, w);
    put32(22, h);         // bottom-up
    out[26] = 1;          // planes
    out[28] = 24;         // bits per pixel
    put32(34, dataSize);
    for (unsigned y = 0; y < h; y++) {
        char *row = &out[54 + (size_t)(h - 1 - y) * stride];
        const uint8_t *src = rgb + (size_t)y * w * 3;
        for (unsigned x = 0; x < w; x++) {
            row[x * 3] = (char)src[x * 3 + 2];  // B, G, R
            row[x * 3 + 1] = (char)src[x * 3 + 1];
            row[x * 3 + 2] = (char)src[x * 3];
        }
    }
    return out;
}

// The pixel format and the picture's size chosen once per column, not per pixel.
template <int F, unsigned PB>
static void columnToPicture(const uint8_t *fb, unsigned n, unsigned bpp, uint8_t *pic) {
    for (unsigned i = 0; i < n; i++, fb += bpp) {
        uint8_t rgb[3];
        pixelToRGB<F>(fb, rgb);
        if (PB == 3) {
            *pic++ = rgb[0];
            *pic++ = rgb[1];
            *pic++ = rgb[2];
        } else {
            const uint16_t v = (uint16_t)(((rgb[0] & 0xF8) << 8) | ((rgb[1] & 0xFC) << 3) | (rgb[2] >> 3));
            *pic++ = (uint8_t)(v & 0xFF);
            *pic++ = (uint8_t)(v >> 8);
        }
    }
}

template <unsigned PB>
static void columnToPictureAs(const uint8_t *fb, unsigned n, int format, unsigned bpp, uint8_t *pic) {
    switch (format) {
    case 0: columnToPicture<0, PB>(fb, n, bpp, pic); break;
    case 1: columnToPicture<1, PB>(fb, n, bpp, pic); break;
    case 2: columnToPicture<2, PB>(fb, n, bpp, pic); break;
    case 3: columnToPicture<3, PB>(fb, n, bpp, pic); break;
    default: columnToPicture<4, PB>(fb, n, bpp, pic); break;
    }
}

void framebufferColumnToPicture(const uint8_t *fb, unsigned n, int format, unsigned bpp, unsigned picBytes, uint8_t *pic) {
    if (picBytes == 3) columnToPictureAs<3>(fb, n, format, bpp, pic);
    else columnToPictureAs<2>(fb, n, format, bpp, pic);
}

template <int F>
static void blendColumn16As(uint8_t *px, int step, const uint8_t *alpha, int alphaStep, unsigned n, uint8_t r,
                            uint8_t g, uint8_t b) {
    const uint32_t rb = (uint32_t)r << 16 | b;
    uint8_t c[3] = {r, g, b}, full[2];
    rgbToFramebuffer(c, F, full);
    for (unsigned i = 0; i < n; i++, px += step, alpha += alphaStep) {
        const unsigned a = *alpha;
        if (!a) continue;
        if (a == 255) {
            px[0] = full[0];
            px[1] = full[1];
            continue;
        }
        uint8_t o[3];
        pixelToRGB<F>(px, o);
        const unsigned k = 255 - a;
        // red and blue in one multiply, 16 bits each: a channel's src * a + dst * k is at most 255 * 255, and
        // (x + 1 + (x >> 8)) >> 8 (x / 255) stays below 65536 too, so neither reaches the other
        uint32_t x = rb * a + ((uint32_t)o[0] << 16 | o[2]) * k;
        x = ((x + 0x00010001u + ((x >> 8) & 0x00FF00FFu)) >> 8) & 0x00FF00FFu;
        const unsigned y = g * a + o[1] * k, nr = x >> 16, ng = (y + 1 + (y >> 8)) >> 8, nb = x & 0xFF;
        uint16_t v;
        if (F == 2) v = (uint16_t)(((nr & 0xF8) << 8) | ((ng & 0xFC) << 3) | (nb >> 3));
        else if (F == 3) v = (uint16_t)(((nr & 0xF8) << 8) | ((ng & 0xF8) << 3) | ((nb & 0xF8) >> 2) | 1);
        else v = (uint16_t)(((nr & 0xF0) << 8) | ((ng & 0xF0) << 4) | (nb & 0xF0) | 0xF);
        px[0] = (uint8_t)(v & 0xFF);
        px[1] = (uint8_t)(v >> 8);
    }
}

void blendColumn16(uint8_t *px, int step, const uint8_t *alpha, int alphaStep, unsigned n, int format, uint8_t r,
                   uint8_t g, uint8_t b) {
    switch (format) {
    case 2: blendColumn16As<2>(px, step, alpha, alphaStep, n, r, g, b); break;
    case 3: blendColumn16As<3>(px, step, alpha, alphaStep, n, r, g, b); break;
    default: blendColumn16As<4>(px, step, alpha, alphaStep, n, r, g, b); break;
    }
}

void picturePixelRGB(const uint8_t *pic, unsigned picBytes, uint8_t *rgb) {
    if (picBytes == 3) {
        rgb[0] = pic[0];
        rgb[1] = pic[1];
        rgb[2] = pic[2];
        return;
    }
    const unsigned v = pic[0] | (pic[1] << 8), r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31;
    rgb[0] = (uint8_t)((r << 3) | (r >> 2));
    rgb[1] = (uint8_t)((g << 2) | (g >> 4));
    rgb[2] = (uint8_t)((b << 3) | (b >> 2));
}

// One picture column onto the framebuffer. Each of a painted pixel's channels depends on that channel alone (its
// value, the tone, whether the row is in the darker band), so the channels go through tables made once for the
// picture's size, the tone, the band's shade and the screen's format: the same pixels as picturePixelRGB, the tone,
// the shade and rgbToFramebuffer one after another (checked against them for every value, tests/test_ui), with a
// table load per channel instead of their arithmetic (~39 -> ~12 ARM11 instructions a pixel for a 16-bit picture).
namespace {
struct PaintTables {
    bool valid = false;
    unsigned picBytes = 0, keep = 0;
    int tone = -1, format = -1;
    // [in the band][channel r, g, b][the channel's value as the picture holds it (8 bits, or the 5/6-bit field)]:
    // 16-bit formats: the channel's bits in place, ORed together; 8-bit formats: the byte
    // (a word each: the ARM11 loads one at base + 4 * index in one instruction)
    uint32_t t[2][3][256];
};
PaintTables g_paint;  // the screens are painted from one thread (the plugin's)

// the channel's value after the tone and (in the band) the shade, as paintColumn did it
inline unsigned toned(unsigned v, int tone, bool band, unsigned keep) {
    if (tone == 1) v = (v >> 3) + (v >> 4);  // ~19%
    else if (tone == 2) v >>= 1;              // 50%
    if (band) v = (v * keep) >> 8;
    return v;
}

const PaintTables &paintTables(unsigned picBytes, int tone, unsigned keep, int format) {
    PaintTables &p = g_paint;
    if (p.valid && p.picBytes == picBytes && p.tone == tone && p.keep == keep && p.format == format) return p;
    for (int band = 0; band < 2; band++)
        for (int c = 0; c < 3; c++)
            for (unsigned i = 0; i < 256; i++) {
                unsigned v = i;  // the 8-bit channel this table entry stands for
                if (picBytes == 2) {
                    const unsigned bits = c == 1 ? 6 : 5;
                    if (i >= (1u << bits)) { p.t[band][c][i] = 0; continue; }
                    v = bits == 6 ? (i << 2) | (i >> 4) : (i << 3) | (i >> 2);
                }
                v = toned(v, tone, band != 0, keep);
                uint16_t o;
                if (format == 0 || format == 1) o = (uint16_t)v;
                else if (format == 2) o = (uint16_t)(c == 0 ? (v & 0xF8) << 8 : c == 1 ? (v & 0xFC) << 3 : v >> 3);
                else if (format == 3) o = (uint16_t)(c == 0 ? (v & 0xF8) << 8 : c == 1 ? (v & 0xF8) << 3 : (v & 0xF8) >> 2);
                else o = (uint16_t)(c == 0 ? (v & 0xF0) << 8 : c == 1 ? (v & 0xF0) << 4 : v & 0xF0);
                p.t[band][c][i] = o;
            }
    p.picBytes = picBytes;
    p.tone = tone;
    p.keep = keep;
    p.format = format;
    p.valid = true;
    return p;
}

template <unsigned PB, int F>
inline void paintPixel(const uint8_t *pic, const uint32_t *tr, const uint32_t *tg, const uint32_t *tb, uint8_t *fb) {
    unsigned r, g, b;
    if (PB == 3) {
        r = pic[0], g = pic[1], b = pic[2];
    } else {
        const unsigned v = pic[0] | (pic[1] << 8);
        r = v >> 11, g = (v >> 5) & 63, b = v & 31;
    }
    if (F == 0) {  // RGBA8: A, B, G, R
        fb[0] = 0xFF;
        fb[1] = (uint8_t)tb[b];
        fb[2] = (uint8_t)tg[g];
        fb[3] = (uint8_t)tr[r];
    } else if (F == 1) {  // BGR8
        fb[0] = (uint8_t)tb[b];
        fb[1] = (uint8_t)tg[g];
        fb[2] = (uint8_t)tr[r];
    } else {
        const uint16_t v = (uint16_t)(tr[r] | tg[g] | tb[b] | (F == 3 ? 1 : F == 4 ? 0xF : 0));
        memcpy(fb, &v, 2);  // little-endian: the low byte first, as before
    }
}

template <unsigned PB, int F>
void paintRun(const uint8_t *__restrict pic, unsigned n, const uint32_t *__restrict tr, const uint32_t *__restrict tg,
              const uint32_t *__restrict tb, unsigned bpp, uint8_t *__restrict fb) {
    if (F >= 2 && bpp == 2) {
        // 16-bit screens: from the first pixel (at most 3 on) that starts a word in both, 4 pixels a round, a word of
        // the picture and two pixels of the screen at a time (little-endian: a word's bytes and halfwords come in
        // memory's order)
        for (; n && (((uintptr_t)pic | (uintptr_t)fb) & 3); n--, pic += PB, fb += 2) paintPixel<PB, F>(pic, tr, tg, tb, fb);
        const uint32_t low = F == 3 ? 0x00010001u : F == 4 ? 0x000F000Fu : 0;
        for (; n >= 4; n -= 4, pic += 4 * PB, fb += 8) {
            const uint32_t *w = (const uint32_t *)(const void *)pic;  // (-fno-strict-aliasing)
            __builtin_prefetch(pic + 72);  // (no L2 cache on an Old 3DS: each line comes from main memory)
            uint32_t a, b;
            if (PB == 3) {
                const uint32_t w0 = w[0], w1 = w[1], w2 = w[2];
                a = tr[w0 & 0xFF] | tg[(w0 >> 8) & 0xFF] | tb[(w0 >> 16) & 0xFF];
                a |= (tr[w0 >> 24] | tg[w1 & 0xFF] | tb[(w1 >> 8) & 0xFF]) << 16;
                b = tr[(w1 >> 16) & 0xFF] | tg[w1 >> 24] | tb[w2 & 0xFF];
                b |= (tr[(w2 >> 8) & 0xFF] | tg[(w2 >> 16) & 0xFF] | tb[w2 >> 24]) << 16;
            } else {
                const uint32_t w0 = w[0], w1 = w[1];
                a = tr[(w0 >> 11) & 31] | tg[(w0 >> 5) & 63] | tb[w0 & 31];
                a |= (tr[w0 >> 27] | tg[(w0 >> 21) & 63] | tb[(w0 >> 16) & 31]) << 16;
                b = tr[(w1 >> 11) & 31] | tg[(w1 >> 5) & 63] | tb[w1 & 31];
                b |= (tr[w1 >> 27] | tg[(w1 >> 21) & 63] | tb[(w1 >> 16) & 31]) << 16;
            }
            uint32_t *o = (uint32_t *)(void *)fb;
            o[0] = a | low;
            o[1] = b | low;
        }
    }
    if (F == 1 && bpp == 3) {
        // 24-bit screens the same way: 4 pixels a round, three words of the screen (B G R B | G R B G | R B G R)
        for (; n && (((uintptr_t)pic | (uintptr_t)fb) & 3); n--, pic += PB, fb += 3) paintPixel<PB, F>(pic, tr, tg, tb, fb);
        for (; n >= 4; n -= 4, pic += 4 * PB, fb += 12) {
            const uint32_t *w = (const uint32_t *)(const void *)pic;
            __builtin_prefetch(pic + 72);
            const uint32_t w0 = w[0], w1 = w[1];
            uint32_t *o = (uint32_t *)(void *)fb;
            if (PB == 3) {
                const uint32_t w2 = w[2];
                o[0] = tb[(w0 >> 16) & 0xFF] | tg[(w0 >> 8) & 0xFF] << 8 | tr[w0 & 0xFF] << 16 | tb[(w1 >> 8) & 0xFF] << 24;
                o[1] = tg[w1 & 0xFF] | tr[w0 >> 24] << 8 | tb[w2 & 0xFF] << 16 | tg[w1 >> 24] << 24;
                o[2] = tr[(w1 >> 16) & 0xFF] | tb[w2 >> 24] << 8 | tg[(w2 >> 16) & 0xFF] << 16 | tr[(w2 >> 8) & 0xFF] << 24;
            } else {
                o[0] = tb[w0 & 31] | tg[(w0 >> 5) & 63] << 8 | tr[(w0 >> 11) & 31] << 16 | tb[(w0 >> 16) & 31] << 24;
                o[1] = tg[(w0 >> 21) & 63] | tr[w0 >> 27] << 8 | tb[w1 & 31] << 16 | tg[(w1 >> 5) & 63] << 24;
                o[2] = tr[(w1 >> 11) & 31] | tb[(w1 >> 16) & 31] << 8 | tg[(w1 >> 21) & 63] << 16 | tr[w1 >> 27] << 24;
            }
        }
    }
    for (; n; n--, pic += PB, fb += bpp) paintPixel<PB, F>(pic, tr, tg, tb, fb);
}

template <unsigned PB>
void paintColumnAs(const uint8_t *pic, unsigned n, const PaintTables &p, unsigned shadeFrom, int format, unsigned bpp,
                   uint8_t *fb) {
    const unsigned plain = shadeFrom < n ? shadeFrom : n;  // rows before the band, then the band's
    auto run = [&](unsigned from, unsigned to, int band) {
        if (from >= to) return;
        const uint8_t *src = pic + (size_t)from * PB;
        uint8_t *dst = fb + (size_t)from * bpp;
        const uint32_t *tr = p.t[band][0], *tg = p.t[band][1], *tb = p.t[band][2];
        switch (format) {
        case 0: paintRun<PB, 0>(src, to - from, tr, tg, tb, bpp, dst); break;
        case 1: paintRun<PB, 1>(src, to - from, tr, tg, tb, bpp, dst); break;
        case 2: paintRun<PB, 2>(src, to - from, tr, tg, tb, bpp, dst); break;
        case 3: paintRun<PB, 3>(src, to - from, tr, tg, tb, bpp, dst); break;
        default: paintRun<PB, 4>(src, to - from, tr, tg, tb, bpp, dst); break;
        }
    };
    run(0, plain, 0);
    run(plain, n, 1);
}
}  // namespace

void pictureColumnToFramebuffer(const uint8_t *pic, unsigned n, unsigned picBytes, int tone, unsigned shadeFrom,
                                unsigned keep, int format, unsigned bpp, uint8_t *fb) {
    const unsigned pb = picBytes == 3 ? 3 : 2, f = format >= 0 && format <= 4 ? (unsigned)format : 4;
    const PaintTables &p = paintTables(pb, tone, keep, (int)f);
    if (pb == 3) paintColumnAs<3>(pic, n, p, shadeFrom, (int)f, bpp, fb);
    else paintColumnAs<2>(pic, n, p, shadeFrom, (int)f, bpp, fb);
}

void copyWords(void *to, const void *from, size_t bytes) {
    typedef struct { uint32_t v[8]; } __attribute__((may_alias)) Line;  // a cache line: LDM / STM
    Line *d = (Line *)to;
    const Line *s = (const Line *)from;
    for (size_t n = bytes / sizeof(Line); n; n--) {
        __builtin_prefetch((const uint8_t *)s + 96);
        *d++ = *s++;
    }
    memcpy(d, s, bytes % sizeof(Line));
}

// A framebuffer's columns (as framebufferColumnsToRGB) straight to grey rows: the same bytes as
// framebufferColumnsToRGB then greyFromRGBInto, without the colour copy in between (the text spotter and a reading
// area need only the grey picture).
template <int F>
static void columnsToGrey(const uint8_t *px, unsigned w, unsigned h, unsigned bpp, uint8_t *grey) {
    for (unsigned x = 0; x < w; x++) {
        const uint8_t *src = px + (size_t)x * h * bpp;
        uint8_t *dst = grey + (size_t)(h - 1) * w + x;  // the column starts at the bottom
        for (unsigned k = 0; k < h; k++, src += bpp, dst -= w) {
            uint8_t o[3];
            pixelToRGB<F>(src, o);
            *dst = (uint8_t)((77u * o[0] + 150u * o[1] + 29u * o[2]) >> 8);
        }
    }
}

// The 16-bit formats: 77 r + 150 g + 29 b is a sum over the pixel's bits, so its two bytes' shares come from tables
// (made once per format) and add up to the same number.
template <int F>
static void columnsToGrey16(const uint8_t *px, unsigned w, unsigned h, uint8_t *grey) {
    static uint32_t share[2][256];
    static bool made = false;
    if (!made) {
        for (int high = 0; high < 2; high++)
            for (unsigned i = 0; i < 256; i++) {
                const uint8_t b[2] = {(uint8_t)(high ? 0 : i), (uint8_t)(high ? i : 0)};
                uint8_t o[3];
                pixelToRGB<F>(b, o);
                share[high][i] = 77u * o[0] + 150u * o[1] + 29u * o[2];
            }
        made = true;
    }
    for (unsigned x = 0; x < w; x++) {
        const uint8_t *src = px + (size_t)x * h * 2;
        uint8_t *dst = grey + (size_t)(h - 1) * w + x;  // the column starts at the bottom
        for (unsigned k = 0; k < h; k++, src += 2, dst -= w) *dst = (uint8_t)((share[0][src[0]] + share[1][src[1]]) >> 8);
    }
}

void framebufferColumnsToGrey(const uint8_t *px, unsigned w, unsigned h, int format, unsigned bpp, uint8_t *grey) {
    switch (format) {
    case 0: columnsToGrey<0>(px, w, h, bpp, grey); break;
    case 1: columnsToGrey<1>(px, w, h, bpp, grey); break;
    case 2: columnsToGrey16<2>(px, w, h, grey); break;
    case 3: columnsToGrey16<3>(px, w, h, grey); break;
    default: columnsToGrey16<4>(px, w, h, grey); break;
    }
}

// ---------------------------------------------------------------------------
// QOI
// ---------------------------------------------------------------------------
QoiEncoder::QoiEncoder(unsigned w, unsigned h, Sink sink, void *user, uint8_t *buf, size_t cap)
    : sink_(sink), user_(user), buf_(buf), cap_(cap) {
    const uint8_t head[14] = {'q', 'o', 'i', 'f', (uint8_t)(w >> 24), (uint8_t)(w >> 16), (uint8_t)(w >> 8), (uint8_t)w,
                              (uint8_t)(h >> 24), (uint8_t)(h >> 16), (uint8_t)(h >> 8), (uint8_t)h, 3, 0};
    for (uint8_t b : head) put(b);
}

void QoiEncoder::flush() {
    if (n_ && ok_) ok_ = sink_(buf_, n_, user_);
    n_ = 0;
}

void QoiEncoder::push(uint8_t r, uint8_t g, uint8_t b) {
    const uint32_t px = ((uint32_t)r << 24) | ((uint32_t)g << 16) | ((uint32_t)b << 8) | 0xFF;
    if (px == prev_) {
        if (++run_ == 62) { put(0xC0 | 61); run_ = 0; }
        return;
    }
    if (run_) { put((uint8_t)(0xC0 | (run_ - 1))); run_ = 0; }
    const unsigned idx = (r * 3 + g * 5 + b * 7 + 255 * 11) % 64;
    if (index_[idx] == px) {
        put((uint8_t)idx);
    } else {
        index_[idx] = px;
        const int dr = (int)r - (int)(prev_ >> 24), dg = (int)g - (int)((prev_ >> 16) & 0xFF),
                  db = (int)b - (int)((prev_ >> 8) & 0xFF);
        const int dr_dg = dr - dg, db_dg = db - dg;
        if (dr >= -2 && dr <= 1 && dg >= -2 && dg <= 1 && db >= -2 && db <= 1) {
            put((uint8_t)(0x40 | ((dr + 2) << 4) | ((dg + 2) << 2) | (db + 2)));
        } else if (dg >= -32 && dg <= 31 && dr_dg >= -8 && dr_dg <= 7 && db_dg >= -8 && db_dg <= 7) {
            put((uint8_t)(0x80 | (dg + 32)));
            put((uint8_t)(((dr_dg + 8) << 4) | (db_dg + 8)));
        } else {
            put(0xFE);
            put(r);
            put(g);
            put(b);
        }
    }
    prev_ = px;
}

bool QoiEncoder::finish() {
    if (run_) { put((uint8_t)(0xC0 | (run_ - 1))); run_ = 0; }
    for (int i = 0; i < 7; i++) put(0);
    put(1);
    flush();
    return ok_;
}

}  // namespace kt
