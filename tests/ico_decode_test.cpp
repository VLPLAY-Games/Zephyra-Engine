#include "ico_decode.h"
#include "content_search.h"
#include <cstdlib>
#undef assert
#define assert(x)                                                                                                      \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x);                                                            \
            std::exit(1);                                                                                              \
        }                                                                                                              \
    } while (0)
#include <cstdio>
static void put(std::vector<unsigned char> &b, size_t p, uint32_t v, int n = 4) {
    for (int i = 0; i < n; ++i)
        b[p + i] = (v >> (8 * i)) & 255;
}
static std::vector<unsigned char> icon(int bits) {
    unsigned colors = bits <= 8 ? 1u << bits : 0, stride = bits == 32 ? 8 : bits == 24 ? 8 : 4;
    std::vector<unsigned char> b(22 + 40 + colors * 4 + stride + 4);
    put(b, 2, 1, 2);
    put(b, 4, 1, 2);
    b[6] = 2;
    b[7] = 1;
    put(b, 14, b.size() - 22);
    put(b, 18, 22);
    put(b, 22, 40);
    put(b, 26, 2);
    put(b, 30, 2);
    put(b, 34, 1, 2);
    put(b, 36, bits, 2);
    size_t off = 62 + colors * 4;
    if (colors) {
        b[62 + 2] = 255;
        b[66] = 255;
        b[off] = bits == 1 ? 0x40 : bits == 4 ? 0x01 : 0;
        b[off + (bits == 8 ? 1 : 0)] = bits == 8 ? 1 : b[off];
    } else {
        b[off + 2] = 255;
        b[off + bits / 8] = 255;
        if (bits == 32) {
            b[off + 3] = 128;
            b[off + 7] = 255;
        }
    }
    b[off + stride] = 128;
    return b;
}
int main() {
    assert(content_search_fold("ТЕКСТУРА Straße Σς İ") == "текстура strasse σσ i\xcc\x87");
    assert(content_search_fold(std::string("\xff\xc0", 2)) == "\xef\xbf\xbd\xef\xbf\xbd");
    for (int bits : {1, 4, 8, 24, 32}) {
        auto b = icon(bits);
        auto frames = ico_frames(b);
        assert(frames.size() == 1);
        auto p = ico_dib(b, frames[0]);
        assert(p.size() == 8);
        assert(p[0] == 255 && p[1] == 0 && p[2] == 0 && p[3] == 0);
        assert(p[4] == 0 && p[5] == 0 && p[6] == 255 && p[7] == 255);
        b.resize(10);
        bool rejected = false;
        try {
            ico_frames(b);
        } catch (const std::runtime_error &) {
            rejected = true;
        }
        assert(rejected);
    }
    auto b = icon(32);
    put(b, 38, 3);
    bool rejected = false;
    try {
        ico_dib(b, ico_frames(b)[0]);
    } catch (const std::runtime_error &) {
        rejected = true;
    }
    assert(rejected);
    b = icon(24);
    auto f = ico_frames(b)[0];
    f.bytes -= 4;
    rejected = false;
    try {
        ico_dib(b, f);
    } catch (const std::runtime_error &) {
        rejected = true;
    }
    assert(rejected);
    puts("ICO: 1/4/8/24/32 bit colors, transparency, bounds and compression checks passed");
}
