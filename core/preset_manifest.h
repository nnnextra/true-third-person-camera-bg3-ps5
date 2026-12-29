// TTPC-PS5 shared helper: parse the upstream-style custom preset manifest
// (/data/ttpc/presets/_manifest.json: a JSON string array of preset file stems, e.g. ["custom_one","custom_two"]).
// Header-only / C-compatible so both the PS5 plugin and host tests can include it.
#ifndef TTC_PRESET_MANIFEST_H
#define TTC_PRESET_MANIFEST_H

#include <stddef.h>
#include <string.h>

#define TTC_PRESET_NAME_CAP 48

// Append names from a JSON string array to out[count..], skipping invalid stems (containing '/', '\\' or '.')
// and duplicates. Returns the new count (never above max_count).
static inline int ttc_manifest_add_names(const char *json, char out[][TTC_PRESET_NAME_CAP], int count, int max_count)
{
    if (!json || !out || max_count <= 0) return count < 0 ? 0 : count;
    const char *p = json;
    while ((p = strchr(p, '"')) != NULL && count < max_count) {
        const char *e = strchr(p + 1, '"');
        if (!e) break;
        const size_t len = (size_t)(e - (p + 1));
        if (len > 0 && len < TTC_PRESET_NAME_CAP) {
            int skip = 0;
            for (size_t i = 0; i < len; ++i) {
                const char c = p[1 + i];
                if (c == '/' || c == '\\' || c == '.') { skip = 1; break; }
            }
            if (!skip) {
                char nm[TTC_PRESET_NAME_CAP];
                memcpy(nm, p + 1, len);
                nm[len] = 0;
                int dup = 0;
                for (int k = 0; k < count; ++k) {
                    if (strcmp(out[k], nm) == 0) { dup = 1; break; }
                }
                if (!dup) {
                    memcpy(out[count], nm, len + 1);
                    ++count;
                }
            }
        }
        p = e + 1;
    }
    return count;
}

#endif
