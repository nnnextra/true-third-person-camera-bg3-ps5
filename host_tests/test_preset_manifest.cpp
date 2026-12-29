// Host test for core/preset_manifest.h: upstream-style custom preset manifest parsing
// (/data/ttpc/presets/_manifest.json JSON string array -> R3 menu preset names).
#include "../core/preset_manifest.h"
#include <cstdio>
#include <cstring>

static int fails = 0;
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); ++fails; } } while (0)

int main() {
    char out[8][TTC_PRESET_NAME_CAP];
    memset(out, 0, sizeof(out));

    // pre-filled built-ins + manifest names appended
    strcpy(out[0], "default"); strcpy(out[1], "relysia_default");
    int n = ttc_manifest_add_names("[\"custom_one\", \"custom_two\"]", out, 2, 8);
    CHECK(n == 4);
    CHECK(strcmp(out[2], "custom_one") == 0);
    CHECK(strcmp(out[3], "custom_two") == 0);

    // duplicates skipped, invalid stems (slash, backslash, dot, empty) skipped
    n = ttc_manifest_add_names("[\"custom_one\",\"a/b\",\"x.y\",\"c\\\\d\",\"\",\"custom_three\"]", out, 4, 8);
    CHECK(n == 5);
    CHECK(strcmp(out[4], "custom_three") == 0);

    // max cap respected
    n = ttc_manifest_add_names("[\"p1\",\"p2\",\"p3\",\"p4\",\"p5\"]", out, 5, 8);
    CHECK(n == 8);
    CHECK(strcmp(out[7], "p3") == 0);

    // weird whitespace / pretty-printed JSON / unicode-free names
    char o2[4][TTC_PRESET_NAME_CAP]; memset(o2, 0, sizeof(o2));
    n = ttc_manifest_add_names("[\n  \"my_preset\" ,\n  \"another-preset\"\n]", o2, 0, 4);
    CHECK(n == 2);
    CHECK(strcmp(o2[0], "my_preset") == 0);
    CHECK(strcmp(o2[1], "another-preset") == 0);

    // malformed: unterminated quote, non-array, null
    n = ttc_manifest_add_names("[\"ok_name\", \"unterminated", o2, 0, 4);
    CHECK(n == 1 && strcmp(o2[0], "ok_name") == 0);
    n = ttc_manifest_add_names("", o2, 0, 4);
    CHECK(n == 0);
    n = ttc_manifest_add_names(nullptr, o2, 0, 4);
    CHECK(n == 0);
    n = ttc_manifest_add_names("{\"name\":\"not_an_array\"}", o2, 0, 4); // quoted token is still a name (JSON object key)
    CHECK(n == 2);

    // too-long name (>47 chars) skipped
    n = ttc_manifest_add_names("[\"123456789012345678901234567890123456789012345678\"]", o2, 0, 4);
    CHECK(n == 0);

    if (fails == 0) printf("RESULT: ALL PASS (preset manifest: append, dedup, invalid stems, cap, malformed, long names)\n");
    return fails ? 1 : 0;
}
