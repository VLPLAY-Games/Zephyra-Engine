#pragma once
#include <cstdint>
#include <string>
#include <algorithm>
#include <iterator>
inline std::string content_search_fold(const std::string &text) {
    struct Mapping {
        uint32_t source, folded[3];
    };
    static constexpr Mapping table[] = {
#include "content_casefold.inc"
    };
    std::string out;
    auto append = [&](uint32_t cp) {
        if (cp < 0x80)
            out += char(cp);
        else if (cp < 0x800) {
            out += char(0xc0 | (cp >> 6));
            out += char(0x80 | (cp & 63));
        } else if (cp < 0x10000) {
            out += char(0xe0 | (cp >> 12));
            out += char(0x80 | ((cp >> 6) & 63));
            out += char(0x80 | (cp & 63));
        } else {
            out += char(0xf0 | (cp >> 18));
            out += char(0x80 | ((cp >> 12) & 63));
            out += char(0x80 | ((cp >> 6) & 63));
            out += char(0x80 | (cp & 63));
        }
    };
    for (size_t i = 0; i < text.size();) {
        unsigned char lead = text[i++];
        uint32_t cp = lead;
        int tail = lead < 0x80                    ? 0
                   : lead >= 0xc2 && lead <= 0xdf ? 1
                   : lead <= 0xef && lead >= 0xe0 ? 2
                   : lead >= 0xf0 && lead <= 0xf4 ? 3
                                                  : -1;
        size_t start = i;
        bool valid = tail >= 0 && i + std::max(0, tail) <= text.size();
        if (tail > 0)
            cp = lead & ((1u << (6 - tail)) - 1);
        for (int n = 0; valid && n < tail; ++n) {
            unsigned char b = text[i++];
            if ((b & 0xc0) != 0x80)
                valid = false;
            else
                cp = (cp << 6) | (b & 63);
        }
        if (!valid || (tail == 1 && cp < 0x80) || (tail == 2 && cp < 0x800) || (tail == 3 && cp < 0x10000) ||
            cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) {
            i = start;
            append(0xfffd);
            continue;
        }
        auto m = std::lower_bound(std::begin(table), std::end(table), cp,
                                  [](const Mapping &a, uint32_t b) { return a.source < b; });
        if (m != std::end(table) && m->source == cp) {
            for (uint32_t c : m->folded)
                if (c)
                    append(c);
        } else
            append(cp);
    }
    return out;
}

inline bool content_search_contains(const std::string &text, const std::string &query) {
    return content_search_fold(text).find(content_search_fold(query)) != std::string::npos;
}
