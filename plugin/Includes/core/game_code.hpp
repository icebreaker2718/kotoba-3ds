// game_code.hpp - alpha-only diagnostics (KT_ALPHA_DIAG): the files in a game's RomFS, for copying the ones that hold code.
// The file table is walked from start to end in windows of the caller's buffer: no directories, nothing big in memory.
#pragma once
#include <cstdint>
#include <cstring>
#include <string>

namespace kt {
namespace gamecode {

inline bool holdsCode(const std::string &name) {  // a module, or the lists that go with them
    if (name.size() < 4) return false;
    std::string e = name.substr(name.size() - 4);
    for (char &c : e)
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
    return e == ".cro" || e == ".crs" || e == ".crr";
}

// read(offset, buffer, bytes) -> bool; fn(name, offset in the image, size) -> bool (false: stop).
// `buf`: at least 4 KB. Returns the files seen, or -1 when the image isn't as expected.
template <typename Read, typename Fn>
int forEachRomfsFile(Read read, uint8_t *buf, uint32_t bufSize, Fn fn) {
    uint32_t h[10];
    if (!read((uint64_t)0, h, (uint32_t)sizeof(h)) || h[0] != sizeof(h)) return -1;
    const uint32_t table = h[7], tableSize = h[8], data = h[9];
    constexpr uint32_t kFixed = 32, kLongest = 1024;
    if (tableSize > 16 * 1024 * 1024 || bufSize < kFixed + kLongest) return -1;
    uint32_t have = 0, start = 0;  // the window: table bytes start .. start + have
    int files = 0;
    for (uint32_t at = 0; at + kFixed <= tableSize;) {
        if (at < start || at + kFixed + kLongest > start + have) {
            start = at;
            have = tableSize - at < bufSize ? tableSize - at : bufSize;
            if (!read((uint64_t)table + start, buf, have)) return -1;
        }
        uint32_t f[8];
        memcpy(f, buf + (at - start), sizeof(f));
        const uint32_t nameLen = f[7];
        if (nameLen > kLongest || at + kFixed + nameLen > tableSize) return -1;
        std::string name;
        for (uint32_t i = 0; i + 1 < nameLen; i += 2) {
            const uint8_t *c = buf + (at - start) + kFixed + i;
            name += (c[1] == 0 && c[0] > 0x20 && c[0] < 0x7F && c[0] != '/') ? (char)c[0] : '_';
        }
        files++;
        if (!fn(name, (uint64_t)data + (f[2] | ((uint64_t)f[3] << 32)), f[4] | ((uint64_t)f[5] << 32))) return files;
        at += kFixed + ((nameLen + 3) & ~3u);
    }
    return files;
}

}  // namespace gamecode
}  // namespace kt
