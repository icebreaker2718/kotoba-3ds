// Tests for core/swap_version. ./test_swapver [Kotoba3DS.3gx [the same build made as the swap version]]
#include "core/swap_version.hpp"

#include <cstdio>
#include <cstring>
#include <vector>

using namespace kt::swapver;

static int g_fail = 0;
#define CHECK(c)                                                     \
    do {                                                             \
        if (!(c)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            g_fail++;                                                \
        }                                                            \
    } while (0)

static void put(std::vector<uint8_t> &v, size_t at, uint32_t x) {
    for (int i = 0; i < 4; i++) v[at + i] = (uint8_t)(x >> (8 * i));
}
static std::vector<uint8_t> plugin(const char *title = "Kotoba3DS", uint32_t flags = 0x1a3) {
    std::vector<uint8_t> v(256, 0xEE);
    memcpy(v.data(), "3GX$0002", 8);
    put(v, 24, (uint32_t)strlen(title) + 1);
    put(v, 28, 0x94);
    memcpy(&v[0x94], title, strlen(title) + 1);
    put(v, 48, flags);
    return v;
}
static std::vector<uint8_t> file(const char *path) {
    std::vector<uint8_t> v;
    if (FILE *f = fopen(path, "rb")) {
        int c;
        while ((c = fgetc(f)) != EOF) v.push_back((uint8_t)c);
        fclose(f);
    }
    return v;
}

int main(int argc, char **argv) {
    const uint32_t MB = 1024 * 1024;
    CHECK(whatToDo(false, 80 * MB, true) == Action::kSetUp);     // Ultra Moon on an Old 3DS
    CHECK(whatToDo(false, 80 * MB, false) == Action::kRefresh);  // the copy, there
    CHECK(whatToDo(false, 64 * MB, true) == Action::kNothing);   // a normal game
    CHECK(whatToDo(false, 64 * MB, false) == Action::kNothing);
    CHECK(whatToDo(true, 124 * MB, true) == Action::kNothing);   // a New 3DS, whatever the game
    CHECK(whatToDo(true, 80 * MB, true) == Action::kNothing);
    CHECK(whatToDo(false, 0, true) == Action::kNothing);

    std::vector<uint8_t> v = plugin(), before = v;
    CHECK(makeSwapVersion(v.data(), v.size()));
    CHECK(v[48] == 0x23 && v[49] == 0);
    before[48] = 0x23, before[49] = 0;
    CHECK(v == before);                               // nothing else changed
    CHECK(!makeSwapVersion(v.data(), v.size()));      // already the swap version
    CHECK(v == before);

    auto refused = [](std::vector<uint8_t> p, size_t n) {
        std::vector<uint8_t> was = p;
        return !makeSwapVersion(p.data(), n) && p == was;
    };
    CHECK(refused(plugin("OtherOne3"), 256));         // someone else's default.3gx
    CHECK(refused(plugin("Kotoba3DSx"), 256));
    CHECK(refused(plugin("Kotoba3DS", 0x123), 256));  // private memory only: not a version we make
    for (size_t n = 0; n < 0x94 + 10; n++) CHECK(refused(plugin(), n));  // cut short
    v = plugin(), v[7] = '4';
    CHECK(refused(v, 256));                           // a format not known here
    v = plugin(), put(v, 28, 0xFFFFFFF0u);
    CHECK(refused(v, 256));                           // a title outside the file

    if (argc > 1) {
        std::vector<uint8_t> real = file(argv[1]);
        CHECK(makeSwapVersion(real.data(), real.size() < 32768 ? real.size() : 32768));
        if (argc > 2) CHECK(real == file(argv[2]));
    }
    if (g_fail) return std::printf("%d failed\n", g_fail), 1;
    std::printf("test_swapver: all passed%s\n", argc > 1 ? ", the real file too" : "");
    return 0;
}
