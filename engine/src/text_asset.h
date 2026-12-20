/* Shared checks for the deliberately unescaped quoted fields in text assets. */
#ifndef ZEPHYRA_TEXT_ASSET_H
#define ZEPHYRA_TEXT_ASSET_H
#include <stdbool.h>
#include <stddef.h>
static bool z_asset_quotes_valid(const char *line, size_t first_limit, size_t other_limit) {
    bool inside = false;
    size_t length = 0, field = 0;
    for (const char *p = line; *p; p++) {
        if (*p == '"') {
            if (inside)
                field++;
            inside = !inside;
            length = 0;
        } else if (inside && ++length > (field ? other_limit : first_limit))
            return false;
    }
    return !inside;
}
#endif
