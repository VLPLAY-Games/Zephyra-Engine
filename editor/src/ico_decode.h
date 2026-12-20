#pragma once
#include <cstdint>
#include <vector>
#include <stdexcept>
#include <string>
// Directory parsing and uncompressed Windows DIB icons. PNG payloads use the image decoder.
struct IconFrame {
    int width, height;
    size_t offset, bytes;
};
inline uint32_t ico_u32(const std::vector<unsigned char> &b, size_t p) {
    if (p > b.size() || b.size() - p < 4)
        throw std::runtime_error("Truncated ICO");
    return uint32_t(b[p]) | uint32_t(b[p + 1]) << 8 | uint32_t(b[p + 2]) << 16 | uint32_t(b[p + 3]) << 24;
}
inline unsigned ico_u16(const std::vector<unsigned char> &b, size_t p) {
    if (p > b.size() || b.size() - p < 2)
        throw std::runtime_error("Truncated ICO");
    return b[p] | unsigned(b[p + 1]) << 8;
}
inline std::vector<IconFrame> ico_frames(const std::vector<unsigned char> &b) {
    if (ico_u16(b, 0) != 0 || ico_u16(b, 2) != 1)
        throw std::runtime_error("Not a Windows ICO file");
    unsigned n = ico_u16(b, 4);
    if (!n || n > 256 || b.size() < 6 + n * 16)
        throw std::runtime_error("Invalid ICO directory");
    std::vector<IconFrame> out;
    for (unsigned i = 0; i < n; ++i) {
        size_t p = 6 + i * 16, offset = ico_u32(b, p + 12), bytes = ico_u32(b, p + 8);
        if (offset < 6 + n * 16 || offset > b.size() || bytes > b.size() - offset || bytes < 8)
            throw std::runtime_error("Invalid ICO frame range");
        out.push_back({b[p] ? b[p] : 256, b[p + 1] ? b[p + 1] : 256, offset, bytes});
    }
    return out;
}
inline std::vector<unsigned char> ico_dib(const std::vector<unsigned char> &data, const IconFrame &f) {
    std::vector<unsigned char> b(data.begin() + f.offset, data.begin() + f.offset + f.bytes);
    unsigned header = ico_u32(b, 0), w = ico_u32(b, 4), h = ico_u32(b, 8), bits = ico_u16(b, 14);
    if (header < 40 || header > b.size() || w != unsigned(f.width) || h != unsigned(f.height * 2) ||
        ico_u16(b, 12) != 1 || ico_u32(b, 16) != 0 || (bits != 1 && bits != 4 && bits != 8 && bits != 24 && bits != 32))
        throw std::runtime_error("Unsupported ICO DIB (requires BI_RGB, 1/4/8/24/32 bit)");
    unsigned colors = bits <= 8 ? (ico_u32(b, 32) ? ico_u32(b, 32) : 1u << bits) : 0;
    if (colors > (bits <= 8 ? (1u << bits) : 0))
        throw std::runtime_error("Invalid ICO palette");
    size_t off = header + colors * 4, stride = ((w * bits + 31) / 32) * 4, maskstride = ((w + 31) / 32) * 4;
    if (off > b.size() || stride * f.height > b.size() - off)
        throw std::runtime_error("Truncated ICO pixels");
    size_t mask = off + stride * f.height;
    bool hasmask = mask <= b.size() && maskstride * f.height <= b.size() - mask;
    if (bits != 32 && !hasmask)
        throw std::runtime_error("Missing ICO transparency mask");
    std::vector<unsigned char> out(w * f.height * 4);
    bool anyalpha = false;
    for (int y = 0; y < f.height; ++y)
        for (unsigned x = 0; x < w; ++x) {
            size_t row = off + (f.height - 1 - y) * stride, p = (y * w + x) * 4;
            if (bits >= 24) {
                size_t s = row + x * (bits / 8);
                out[p] = b[s + 2];
                out[p + 1] = b[s + 1];
                out[p + 2] = b[s];
                out[p + 3] = bits == 32 ? b[s + 3] : 255;
                if (out[p + 3] && bits == 32)
                    anyalpha = true;
            } else {
                unsigned shift = 8 - bits - (x * bits) % 8,
                         index = (b[row + x * bits / 8] >> shift) & ((1u << bits) - 1);
                if (index >= colors)
                    throw std::runtime_error("ICO palette index out of bounds");
                size_t s = header + index * 4;
                out[p] = b[s + 2];
                out[p + 1] = b[s + 1];
                out[p + 2] = b[s];
                out[p + 3] = 255;
            }
        }
    for (int y = 0; y < f.height; ++y)
        for (unsigned x = 0; x < w; ++x) {
            size_t p = (y * w + x) * 4;
            if (bits == 32 && !anyalpha)
                out[p + 3] = 255;
            if (hasmask && (b[mask + (f.height - 1 - y) * maskstride + x / 8] & (128 >> (x % 8))))
                out[p + 3] = 0;
        }
    return out;
}
