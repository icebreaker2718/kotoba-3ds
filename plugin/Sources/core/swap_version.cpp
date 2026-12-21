#include "core/swap_version.hpp"

#include <cstring>

namespace kt {
namespace swapver {

Action whatToDo(bool new3DS, uint32_t appMemAlloc, bool privateMemory) {
    if (new3DS || appMemAlloc <= 0x4000000) return Action::kNothing;
    return privateMemory ? Action::kSetUp : Action::kRefresh;
}

static uint32_t le32(const uint8_t *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

bool makeSwapVersion(uint8_t *chunk, size_t n) {
    // the .3gx header (Luma's 3gx.h; the same up to here in formats 2 and 3). CI checks the flags' place and bits.
    constexpr size_t kTitleLen = 24, kTitleAt = 28, kFlags = 48, kHeader = 52;
    constexpr uint32_t kSwapNotNeeded = 1u << 7, kPrivateMemory = 1u << 8;
    static const char kTitle[] = "Kotoba3DS";  // with its end, as in the file
    if (n < kHeader) return false;
    if (memcmp(chunk, "3GX$0002", 8) != 0 && memcmp(chunk, "3GX$0003", 8) != 0) return false;
    const uint32_t len = le32(chunk + kTitleLen), at = le32(chunk + kTitleAt);
    if (len != sizeof(kTitle) || at > n || n - at < len || memcmp(chunk + at, kTitle, len) != 0) return false;
    uint32_t flags = le32(chunk + kFlags);
    if ((flags & (kSwapNotNeeded | kPrivateMemory)) != (kSwapNotNeeded | kPrivateMemory)) return false;
    flags &= ~(kSwapNotNeeded | kPrivateMemory);
    for (int i = 0; i < 4; i++) chunk[kFlags + i] = (uint8_t)(flags >> (8 * i));
    return true;
}

}  // namespace swapver
}  // namespace kt
