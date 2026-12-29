#include "../ps5/ttpc_install/autoload_ini.h"
#include <cstdio>
#include <cstring>
#include <string>

static int failures = 0;
static const char *PLUGIN = "/data/nexHEN/plugins/ttpc.elf";
static const char *LINE = "/data/nexHEN/plugins/ttpc.elf?autoload";

static void check(const char *name, const std::string &in, const std::string &want, int want_changed) {
    size_t out_len = 0; int changed = -1;
    char *out = ttpc_ini_add_autoload(in.data(), in.size(), PLUGIN, LINE, &out_len, &changed);
    std::string got = out ? std::string(out, out_len) : std::string("<NULL>");
    if (!out || got != want || changed != want_changed) {
        printf("FAIL %s (changed=%d want %d)\n--- got ---\n%s\n--- want ---\n%s\n", name, changed, want_changed, got.c_str(), want.c_str());
        failures++;
    } else {
        printf("ok   %s\n", name);
    }
    free(out);
}

int main() {
    const std::string HDR = "; Plugin rules. The Plugins page of the toolbox edits this file\n; and rewrites it, so only this comment block is kept.\n;\n; [DEFAULT]                   every title\n; [CUSA00001]                 one title; repeat the header for several\n; /path/plugin.prx            may be loaded by hand into those titles\n; /path/plugin.prx?autoload   loads by itself when one of those titles starts\n\n[PPSA14002]\n";
    const std::string HDR_NONL = "; header\n\n[PPSA14002]";
    check("empty", "", std::string("[PPSA14002]\n") + LINE + "\n", 1);
    check("header only", HDR, HDR + LINE + "\n", 1);
    check("header no trailing newline", HDR_NONL, HDR_NONL + "\n" + LINE + "\n", 1);
    std::string existing = HDR + LINE + "\n";
    check("already present", existing, existing, 0);
    std::string already_with_other = HDR + "/data/redirect.prx\n" + LINE + "\n/data/other.elf\n";
    check("already present with others", already_with_other, already_with_other, 0);
    std::string bare = HDR + "/data/redirect.prx\n" + PLUGIN + "\n/data/other.elf\n";
    check("upgrade bare in target", bare, HDR + "/data/redirect.prx\n" + LINE + "\n/data/other.elf\n", 1);
    std::string bare_nonl = HDR + PLUGIN;
    check("upgrade bare at EOF no newline", bare_nonl, HDR + LINE + "\n", 1);
    std::string followed = std::string("[DEFAULT]\n/data/foo.prx\n\n[PPSA14002]\n/data/bar.prx\n\n[CUSA00001]\n/data/baz.prx\n");
    check("insert at end of target section", followed, std::string("[DEFAULT]\n/data/foo.prx\n\n[PPSA14002]\n/data/bar.prx\n") + LINE + "\n\n[CUSA00001]\n/data/baz.prx\n", 1);
    std::string def_auto = std::string("[DEFAULT]\n") + LINE + "\n\n[PPSA14002]\n";
    check("default autoload already covers", def_auto, def_auto, 0);
    std::string other_only = std::string("[CUSA00001]\n/data/foo.prx\n");
    check("no target section", other_only, other_only + "\n[PPSA14002]\n" + LINE + "\n", 1);
    std::string crlf = std::string("[PPSA14002]\r\n/data/foo.prx\r\n");
    check("CRLF target section", crlf, std::string("[PPSA14002]\r\n/data/foo.prx\r\n") + LINE + "\n", 1);
    std::string def_bare = std::string("[DEFAULT]\n") + PLUGIN + "\n[PPSA14002]\n";
    check("default bare still adds title rule", def_bare, def_bare + LINE + "\n", 1);
    // --- remove stale plugin autoload lines under [PPSA14002] ---
    {
        const std::string rem_present = HDR + LINE + "\n/data/other.elf\n";
        const std::string rem_present_want = HDR + "/data/other.elf\n";
        const std::string rem_bare = HDR + PLUGIN + "\n";
        const std::string rem_other = std::string("[DEFAULT]\n") + LINE + "\n[PPSA14002]\n";
        struct Case { const char *name; std::string in; const char *want; int want_changed; } cases[] = {
            {"remove absent", HDR, nullptr, 0},
            {"remove present", rem_present, rem_present_want.c_str(), 1},
            {"remove keeps bare", rem_bare, nullptr, 0},
            {"remove before next section", "[PPSA14002]\n/data/a.elf\n/data/nexHEN/plugins/ttpc.elf?autoload\n[DEFAULT]\n/data/b.elf\n", "[PPSA14002]\n/data/a.elf\n[DEFAULT]\n/data/b.elf\n", 1},
            {"remove other section untouched", rem_other, nullptr, 0},
        };
        for (auto &c : cases) {
            std::string in = c.in;
            std::string want = c.want ? c.want : in;
            size_t out_len = 0; int changed = -1;
            char *out = ttpc_ini_remove_autoload(in.data(), in.size(), LINE, &out_len, &changed);
            std::string got = out ? std::string(out, out_len) : std::string("<NULL>");
            if (!out || got != want || changed != c.want_changed) {
                printf("FAIL %s (changed=%d want %d)\n--- got ---\n%s\n--- want ---\n%s\n", c.name, changed, c.want_changed, got.c_str(), want.c_str());
                failures++;
            } else printf("ok   %s\n", c.name);
            free(out);
        }
    }
    // --- payloads.ini ---
    {
        struct Case { const char *name, *in, *want; int want_changed; } cases[] = {
            {"payloads empty", "", "ttpc_watch.elf?autoload\n", 1},
            {"payloads append with header", "; Load at Startup order\nftpsrv.elf?autoload\n", "; Load at Startup order\nftpsrv.elf?autoload\nttpc_watch.elf?autoload\n", 1},
            {"payloads no trailing newline", "ftpsrv.elf?autoload", "ftpsrv.elf?autoload\nttpc_watch.elf?autoload\n", 1},
            {"payloads upgrade bare", "ftpsrv.elf?autoload\nttpc_watch.elf\nother.elf\n", "ftpsrv.elf?autoload\nttpc_watch.elf?autoload\nother.elf\n", 1},
            {"payloads already autoload", "ftpsrv.elf?autoload\nttpc_watch.elf?autoload\n", "ftpsrv.elf?autoload\nttpc_watch.elf?autoload\n", 0},
            {"payloads already enabled option", "ttpc_watch.elf?autoload=true\n", "ttpc_watch.elf?autoload=true\n", 0},
            {"payloads other option gets autoload", "ttpc_watch.elf?foo&autoload=1\n", "ttpc_watch.elf?foo&autoload=1\n", 0},
            {"payloads disabled autoload replaced", "ttpc_watch.elf?autoload=0\n", "ttpc_watch.elf?autoload\n", 1},
            {"payloads commented line ignored", ";ttpc_watch.elf?autoload\n", ";ttpc_watch.elf?autoload\nttpc_watch.elf?autoload\n", 1},
        };
        for (auto &c : cases) {
            std::string in = c.in;
            size_t out_len = 0; int changed = -1;
            char *out = ttpc_payloads_ini_add_autoload(in.data(), in.size(), "ttpc_watch.elf", &out_len, &changed);
            std::string got = out ? std::string(out, out_len) : std::string("<NULL>");
            if (!out || got != c.want || changed != c.want_changed) {
                printf("FAIL %s (changed=%d want %d)\n--- got ---\n%s\n--- want ---\n%s\n", c.name, changed, c.want_changed, got.c_str(), c.want);
                failures++;
            } else printf("ok   %s\n", c.name);
            free(out);
        }
    }
    printf(failures ? "FAILED (%d)\n" : "ALL PASSED\n", failures);
    return failures ? 1 : 0;
}
