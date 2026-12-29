/* nexHEN plugins.ini autoload insertion (host-testable, no PS5 dependencies). */
#include "autoload_ini.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>

typedef struct {
    char *buf;
    size_t len, cap;
    int oom;
} sbuf;

static void sb_append(sbuf *b, const char *s, size_t n)
{
    if (b->oom) return;
    if (b->len + n + 1 > b->cap) {
        size_t ncap = b->cap ? b->cap * 2 : 1024;
        while (ncap < b->len + n + 1) ncap *= 2;
        char *nb = realloc(b->buf, ncap);
        if (!nb) { b->oom = 1; return; }
        b->buf = nb;
        b->cap = ncap;
    }
    memcpy(b->buf + b->len, s, n);
    b->len += n;
    b->buf[b->len] = 0;
}

static int section_is(const char *s, size_t n, const char *name)
{
    size_t nl = strlen(name);
    return n == nl + 2 && s[0] == '[' && s[n - 1] == ']' && strncasecmp(s + 1, name, nl) == 0;
}

char *ttpc_ini_add_autoload(const char *in, size_t in_len,
                            const char *plugin_path, const char *autoload_line,
                            size_t *out_len, int *changed)
{
    const char *p = in ? in : "";
    const size_t bare_len = strlen(plugin_path);
    const size_t auto_len = strlen(autoload_line);
    *out_len = 0;
    *changed = 0;

    /* pass 1: already autoloaded under [PPSA14002] or [DEFAULT]? */
    int in_target = 0, in_default = 0, already = 0;
    for (size_t pos = 0; pos < in_len; ) {
        size_t start = pos;
        while (pos < in_len && p[pos] != '\n') pos++;
        size_t end = pos;
        if (pos < in_len && p[pos] == '\n') pos++;
        size_t te = end;
        while (te > start && (p[te - 1] == '\r' || p[te - 1] == ' ' || p[te - 1] == '\t')) te--;
        size_t ts = start;
        while (ts < te && (p[ts] == ' ' || p[ts] == '\t')) ts++;
        if (ts < te && p[ts] == '[' && p[te - 1] == ']') {
            in_target = section_is(p + ts, te - ts, "PPSA14002");
            in_default = section_is(p + ts, te - ts, "DEFAULT");
            continue;
        }
        if ((in_target || in_default) && te - ts == auto_len && strncmp(p + ts, autoload_line, auto_len) == 0)
            already = 1;
    }
    if (already) {
        char *copy = malloc(in_len + 1);
        if (!copy) return NULL;
        memcpy(copy, p, in_len);
        copy[in_len] = 0;
        *out_len = in_len;
        *changed = 0;
        return copy;
    }

    /* pass 2: copy lines; put autoload_line at the end of [PPSA14002], replacing a bare plugin line */
    sbuf out = {0};
    int section_found = 0, in_sec = 0, inserted = 0;
    for (size_t pos = 0; pos < in_len; ) {
        size_t start = pos;
        while (pos < in_len && p[pos] != '\n') pos++;
        size_t end = pos;
        if (pos < in_len && p[pos] == '\n') pos++;
        size_t te = end;
        while (te > start && (p[te - 1] == '\r' || p[te - 1] == ' ' || p[te - 1] == '\t')) te--;
        size_t ts = start;
        while (ts < te && (p[ts] == ' ' || p[ts] == '\t')) ts++;

        if (in_sec && !inserted && ts == te) {
            /* blank line ends the entries of [PPSA14002]: add autoload before it */
            if (out.len > 0 && out.buf[out.len - 1] != '\n') sb_append(&out, "\n", 1);
            sb_append(&out, autoload_line, auto_len);
            sb_append(&out, "\n", 1);
            inserted = 1;
        }
        if (ts < te && p[ts] == '[' && p[te - 1] == ']') {
            int is_target = section_is(p + ts, te - ts, "PPSA14002");
            if (in_sec && !inserted) {
                if (out.len > 0 && out.buf[out.len - 1] != '\n') sb_append(&out, "\n", 1);
                sb_append(&out, autoload_line, auto_len);
                sb_append(&out, "\n", 1);
                inserted = 1;
            }
            in_sec = is_target;
            if (is_target) section_found = 1;
            sb_append(&out, p + start, pos - start);
            if (is_target && pos == end) sb_append(&out, "\n", 1);
            continue;
        }

        if (in_sec && !inserted && te - ts == bare_len && strncmp(p + ts, plugin_path, bare_len) == 0) {
            /* bare plugin path under [PPSA14002]: upgrade it to ?autoload in place */
            if (out.len > 0 && out.buf[out.len - 1] != '\n') sb_append(&out, "\n", 1);
            sb_append(&out, autoload_line, auto_len);
            if (pos > end || end == in_len) sb_append(&out, "\n", 1);
            inserted = 1;
            continue;
        }
        sb_append(&out, p + start, pos - start);
    }
    if (in_sec && !inserted) {
        if (out.len > 0 && out.buf[out.len - 1] != '\n') sb_append(&out, "\n", 1);
        sb_append(&out, autoload_line, auto_len);
        sb_append(&out, "\n", 1);
        inserted = 1;
    }
    if (!section_found) {
        if (out.len > 0 && out.buf[out.len - 1] != '\n') sb_append(&out, "\n", 1);
        if (out.len > 0) sb_append(&out, "\n", 1);
        sb_append(&out, "[PPSA14002]\n", 12);
        sb_append(&out, autoload_line, auto_len);
        sb_append(&out, "\n", 1);
        inserted = 1;
    }
    if (out.oom || !out.buf) { free(out.buf); return NULL; }
    *out_len = out.len;
    *changed = 1;
    return out.buf;
}

/* ---------------- plugins.ini: remove stale ELF autoload line ---------------- */

char *ttpc_ini_remove_autoload(const char *in, size_t in_len,
                               const char *autoload_line,
                               size_t *out_len, int *changed)
{
    const char *p = in ? in : "";
    const size_t auto_len = strlen(autoload_line);
    sbuf out = {0};
    int in_target = 0, removed = 0;
    for (size_t pos = 0; pos < in_len; ) {
        size_t start = pos;
        while (pos < in_len && p[pos] != '\n') pos++;
        size_t end = pos;
        if (pos < in_len && p[pos] == '\n') pos++;
        size_t te = end;
        while (te > start && (p[te - 1] == '\r' || p[te - 1] == ' ' || p[te - 1] == '\t')) te--;
        size_t ts = start;
        while (ts < te && (p[ts] == ' ' || p[ts] == '\t')) ts++;
        if (ts < te && p[ts] == '[' && p[te - 1] == ']') {
            in_target = section_is(p + ts, te - ts, "PPSA14002");
        } else if (in_target && te - ts == auto_len && strncmp(p + ts, autoload_line, auto_len) == 0) {
            removed = 1;
            continue;
        }
        sb_append(&out, p + start, pos - start);
    }
    if (out.oom || (!out.buf && in_len)) { free(out.buf); return NULL; }
    if (!removed) {
        free(out.buf);
        char *copy = malloc(in_len + 1);
        if (!copy) return NULL;
        memcpy(copy, p, in_len);
        copy[in_len] = 0;
        *out_len = in_len;
        *changed = 0;
        return copy;
    }
    if (!out.buf) { out.buf = malloc(1); if (!out.buf) return NULL; out.buf[0] = 0; }
    *out_len = out.len;
    *changed = 1;
    return out.buf;
}

/* ---------------- payloads.ini: add payload?autoload ---------------- */

static int option_has_autoload(const char *opt, size_t len)
{
    size_t i = 0;
    while (i < len) {
        size_t j = i;
        while (j < len && opt[j] != '&' && opt[j] != ';') j++;
        size_t a = i, b = j;
        while (a < b && (opt[a] == ' ' || opt[a] == '\t')) a++;
        while (b > a && (opt[b - 1] == ' ' || opt[b - 1] == '\t' || opt[b - 1] == '\r')) b--;
        size_t eq = a;
        while (eq < b && opt[eq] != '=') eq++;
        size_t nl = eq - a;
        if (nl == 8 && strncasecmp(opt + a, "autoload", 8) == 0) {
            if (eq == b) return 1;
            size_t v = eq + 1, ve = b;
            while (v < ve && opt[v] == ' ') v++;
            while (ve > v && opt[ve - 1] == ' ') ve--;
            size_t vl = ve - v;
            if (vl == 0 ||
                (vl == 1 && (opt[v] == '1' || opt[v] == 'y' || opt[v] == 'Y')) ||
                (vl == 4 && strncasecmp(opt + v, "true", 4) == 0) ||
                (vl == 3 && strncasecmp(opt + v, "yes", 3) == 0) ||
                (vl == 2 && strncasecmp(opt + v, "on", 2) == 0) ||
                (vl == 6 && strncasecmp(opt + v, "enable", 6) == 0) ||
                (vl == 7 && strncasecmp(opt + v, "enabled", 7) == 0)) return 1;
        }
        i = j + 1;
    }
    return 0;
}

char *ttpc_payloads_ini_add_autoload(const char *in, size_t in_len,
                                     const char *payload_name,
                                     size_t *out_len, int *changed)
{
    const char *p = in ? in : "";
    const size_t name_len = strlen(payload_name);
    sbuf out = {0};
    int already = 0, placed = 0;
    for (size_t pos = 0; pos < in_len; ) {
        size_t start = pos;
        while (pos < in_len && p[pos] != '\n') pos++;
        size_t end = pos;
        if (pos < in_len && p[pos] == '\n') pos++;
        size_t te = end;
        while (te > start && (p[te - 1] == '\r' || p[te - 1] == ' ' || p[te - 1] == '\t')) te--;
        size_t ts = start;
        while (ts < te && (p[ts] == ' ' || p[ts] == '\t')) ts++;
        if (ts < te && p[ts] != ';' && p[ts] != '#') {
            size_t base_end = ts;
            while (base_end < te && p[base_end] != '?') base_end++;
            while (base_end > ts && (p[base_end - 1] == ' ' || p[base_end - 1] == '\t')) base_end--;
            if (base_end - ts == name_len && strncmp(p + ts, payload_name, name_len) == 0) {
                if (base_end < te && option_has_autoload(p + base_end + 1, te - base_end - 1)) {
                    already = 1;
                    sb_append(&out, p + start, pos - start);
                    continue;
                }
                if (!placed) {
                    if (out.len > 0 && out.buf[out.len - 1] != '\n') sb_append(&out, "\n", 1);
                    sb_append(&out, payload_name, name_len);
                    sb_append(&out, "?autoload\n", 10);
                    placed = 1;
                }
                continue;
            }
        }
        sb_append(&out, p + start, pos - start);
    }
    if (already) {
        free(out.buf);
        char *copy = malloc(in_len + 1);
        if (!copy) return NULL;
        memcpy(copy, p, in_len);
        copy[in_len] = 0;
        *out_len = in_len;
        *changed = 0;
        return copy;
    }
    if (!placed) {
        if (out.len > 0 && out.buf[out.len - 1] != '\n') sb_append(&out, "\n", 1);
        sb_append(&out, payload_name, name_len);
        sb_append(&out, "?autoload\n", 10);
    }
    if (out.oom || !out.buf) { free(out.buf); return NULL; }
    *out_len = out.len;
    *changed = 1;
    return out.buf;
}
