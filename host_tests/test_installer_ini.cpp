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
    printf(failures ? "FAILED (%d)\n" : "ALL PASSED\n", failures);
    return failures ? 1 : 0;
}
