// bmp_rgb.hpp - a .bmp screenshot's top screen as RGB, for the tests and the command-line readers
// (the plugin itself reads the paused screen straight from memory).
#pragma once
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#include "core/dict.hpp"  // kt::Reader

// The top screen (up to 400x240) as R, G, B bytes, malloc'd (free() it). nullptr on failure.
static inline uint8_t *topScreenRGB888(kt::Reader &bmp, unsigned &w, unsigned &h, std::string &error) {
    auto rd32 = [](const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); };
    uint8_t head[54];
    if (bmp.size() < sizeof(head) || !bmp.read(0, head, sizeof(head)) || head[0] != 'B' || head[1] != 'M') {
        error = "the screenshot is not a BMP file";
        return nullptr;
    }
    const uint32_t dataOff = rd32(head + 10);
    const int32_t width = (int32_t)rd32(head + 18), height = (int32_t)rd32(head + 22);
    const unsigned bpp = head[28] | (head[29] << 8);
    if (rd32(head + 30) != 0 || (bpp != 24 && bpp != 32) || width <= 0 || height == 0) {
        error = "unsupported screenshot format";
        return nullptr;
    }
    const bool bottomUp = height > 0;
    const uint32_t W = (uint32_t)width, H = bottomUp ? (uint32_t)height : (uint32_t)(-height);
    const uint32_t bytesPP = bpp / 8, stride = (W * bytesPP + 3) & ~3u;
    w = W < 400 ? W : 400;
    h = H < 240 ? H : 240;
    uint8_t *rgb = (uint8_t *)malloc((size_t)w * h * 3);
    std::vector<uint8_t> row(stride);
    for (uint32_t y = 0; y < h; y++) {
        if (!bmp.read(dataOff + (bottomUp ? H - 1 - y : y) * stride, row.data(), stride)) {
            free(rgb);
            error = "could not read the screenshot";
            return nullptr;
        }
        for (uint32_t x = 0; x < w; x++) {
            const uint8_t *p = &row[x * bytesPP];  // B, G, R
            uint8_t *dst = rgb + ((size_t)y * w + x) * 3;
            dst[0] = p[2];
            dst[1] = p[1];
            dst[2] = p[0];
        }
    }
    return rgb;
}
