// TTPC compact ShellUI overlay - PS5 host glue implementation (strong definitions of the weak seam in main.cpp).
// Runs inside the SceShellUI process (injected payload):
//   * Mono resolver: libmonosgen-2.0.sprx exports resolved via kernel_dynlib_handle / kernel_dynlib_dlsym
//     (same API the TTPC game plugin uses for libScePad), then attaches the worker thread to the Mono root domain.
//   * Pad read: libScePad.sprx scePadGetHandle + scePadReadState for the foreground user.
//   * Capture lease: file handshake with the TTPC game plugin (v0.60+): request file -> plugin creates ack file
//     and neutralises the game's pad while the request exists. Fail-closed if no ack within 1000 ms.
// License: GPL-3.0-or-later.
#include "host_glue.h"
#include <string>
#include "pui_overlay.h"

#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <ps5/kernel.h>

extern "C" int mprotect(void*, unsigned long, int);

namespace ttpcov {

static void glue_log(const char* fmt, ...) {
    int fd = open((std::string(ttpcov::data_root()) + "/overlay.log").c_str(), O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd < 0) fd = open("/system_tmp/ttpc_overlay.log", O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd < 0) return;
    char buf[384];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n > 0) { ssize_t w = write(fd, buf, (size_t)(n < (int)sizeof(buf) ? n : (int)sizeof(buf) - 1)); (void)w; }
    close(fd);
}

static uint32_t find_module(pid_t pid, const char* const* names, int n) {
    for (int i = 0; i < n; ++i) {
        uint32_t h = 0;
        if (kernel_dynlib_handle(pid, names[i], &h) == 0 && h) return h;
    }
    return 0;
}

template <typename T>
static bool resolve_one(pid_t pid, uint32_t h, const char* name, T* out) {
    intptr_t p = kernel_dynlib_dlsym(pid, h, name);
    if (!p) return false;
    *out = (T)p;
    return true;
}

// ---------------------------------------------------------------------------------------------
// Mono resolver
// ---------------------------------------------------------------------------------------------
static bool g_mono_ready = false;
static const TtpcBootstrap* g_boot = nullptr;

} // namespace ttpcov

extern "C" void ttpcov_set_bootstrap(void* arg) {
    ttpcov::g_boot = static_cast<const ttpcov::TtpcBootstrap*>(arg);
}

namespace ttpcov {
// ps5-new-overlay parity: Sce.PlayStation.PUI checks Sce.PlayStation.Core.Runtime.Diagnostics.CheckRunningOnMainThread
// and aborts the ShellUI process when PUI is called from the injected worker thread. Patch that method to `ret`.
static void patch_main_thread_check(MonoApi* api, void* domain) {
    if (!api || !domain || !api->mono_domain_assembly_open || !api->mono_class_from_name) return;
    void* asm_core = api->mono_domain_assembly_open(domain, "/system_ex/common_ex/lib/Sce.PlayStation.Core.dll");
    if (!asm_core) asm_core = api->mono_domain_assembly_open(domain, "Sce.PlayStation.Core.dll");
    void* img = asm_core ? api->mono_assembly_get_image(asm_core) : nullptr;
    if (!img) { glue_log("host_glue: Sce.PlayStation.Core.dll not found for main-thread patch\n"); return; }
    void* cls = api->mono_class_from_name(img, "Sce.PlayStation.Core.Runtime", "Diagnostics");
    void* method = cls ? api->mono_class_get_method_from_name(cls, "CheckRunningOnMainThread", 0) : nullptr;
    void* fn = method ? api->mono_compile_method(method) : nullptr;
    if (!fn) { glue_log("host_glue: CheckRunningOnMainThread not found\n"); return; }
    unsigned long addr = (unsigned long)fn;
    unsigned long page = addr & ~0xFFFUL;
    int r = -1;
    if (g_boot && g_boot->mprotect_addr) {
        typedef int (*mp_fn)(void*, unsigned long, int);
        r = ((mp_fn)g_boot->mprotect_addr)((void*)page, 0x1000, 7);
    }
    if (r != 0) r = ::mprotect((void*)page, 0x1000, 7);
    if (r != 0) { glue_log("host_glue: mprotect failed for CheckRunningOnMainThread page (%d)\n", r); return; }
    volatile unsigned char* p = (volatile unsigned char*)addr;
    *p = 0xC3; /* ret */
    if (g_boot && g_boot->mprotect_addr) {
        typedef int (*mp_fn)(void*, unsigned long, int);
        ((mp_fn)g_boot->mprotect_addr)((void*)page, 0x1000, 5);
    } else {
        ::mprotect((void*)page, 0x1000, 5);
    }
    glue_log("host_glue: CheckRunningOnMainThread patched to ret (%#lx)\n", addr);
}
} // namespace ttpcov

extern "C" bool ttpcov_host_resolve_mono(ttpcov::MonoApi* api) {
    using namespace ttpcov;
    if (!api) return false;
    if (g_mono_ready) return true;
    if (g_boot && g_boot->mono_get_root_domain && g_boot->mono_class_from_name && g_boot->mono_runtime_invoke && g_boot->mono_thread_attach) {
        api->mono_get_root_domain = (void* (*)())g_boot->mono_get_root_domain;
        api->mono_domain_assembly_open = (void* (*)(void*, const char*))g_boot->mono_domain_assembly_open;
        api->mono_assembly_get_image = (void* (*)(void*))g_boot->mono_assembly_get_image;
        api->mono_class_from_name = (void* (*)(void*, const char*, const char*))g_boot->mono_class_from_name;
        api->mono_class_get_method_from_name = (void* (*)(void*, const char*, int))g_boot->mono_class_get_method_from_name;
        api->mono_class_get_property_from_name = (void* (*)(void*, const char*))g_boot->mono_class_get_property_from_name;
        api->mono_property_get_get_method = (void* (*)(void*))g_boot->mono_property_get_get_method;
        api->mono_property_get_set_method = (void* (*)(void*))g_boot->mono_property_get_set_method;
        api->mono_compile_method = (void* (*)(void*))g_boot->mono_compile_method;
        api->mono_runtime_invoke = (void* (*)(void*, void*, void**, void**))g_boot->mono_runtime_invoke;
        api->mono_runtime_object_init = (void (*)(void*))g_boot->mono_runtime_object_init;
        api->mono_object_new = (void* (*)(void*, void*))g_boot->mono_object_new;
        api->mono_object_unbox = (void* (*)(void*))g_boot->mono_object_unbox;
        api->mono_string_new = (void* (*)(void*, const char*))g_boot->mono_string_new;
        api->mono_thread_attach = (void* (*)(void*))g_boot->mono_thread_attach;
        void* domain = api->mono_get_root_domain();
        if (!domain) { glue_log("host_glue: bootstrap Mono root domain is null\n"); return false; }
        api->mono_thread_attach(domain);
        g_mono_ready = true;
        glue_log("host_glue: Mono resolved from bootstrap (handle=%u domain=%p)\n", g_boot->libmono_handle, domain);
        patch_main_thread_check(api, domain);
        return true;
    }
    const pid_t pid = getpid();
    static const char* mono_names[] = {"libmonosgen-2.0.sprx", "libmonosgen-2.0.prx", "libmonosgen-2.0.elf", "libmonosgen-2.0"};
    uint32_t h = find_module(pid, mono_names, 4);
    if (!h) { glue_log("host_glue: libmonosgen-2.0.sprx not found\n"); return false; }
    bool ok = true;
    ok &= resolve_one(pid, h, "mono_get_root_domain", &api->mono_get_root_domain);
    ok &= resolve_one(pid, h, "mono_domain_assembly_open", &api->mono_domain_assembly_open);
    ok &= resolve_one(pid, h, "mono_assembly_get_image", &api->mono_assembly_get_image);
    ok &= resolve_one(pid, h, "mono_class_from_name", &api->mono_class_from_name);
    ok &= resolve_one(pid, h, "mono_class_get_method_from_name", &api->mono_class_get_method_from_name);
    ok &= resolve_one(pid, h, "mono_class_get_property_from_name", &api->mono_class_get_property_from_name);
    ok &= resolve_one(pid, h, "mono_property_get_get_method", &api->mono_property_get_get_method);
    ok &= resolve_one(pid, h, "mono_property_get_set_method", &api->mono_property_get_set_method);
    ok &= resolve_one(pid, h, "mono_compile_method", &api->mono_compile_method);
    ok &= resolve_one(pid, h, "mono_runtime_invoke", &api->mono_runtime_invoke);
    ok &= resolve_one(pid, h, "mono_runtime_object_init", &api->mono_runtime_object_init);
    ok &= resolve_one(pid, h, "mono_object_new", &api->mono_object_new);
    ok &= resolve_one(pid, h, "mono_object_unbox", &api->mono_object_unbox);
    ok &= resolve_one(pid, h, "mono_string_new", &api->mono_string_new);
    ok &= resolve_one(pid, h, "mono_thread_attach", &api->mono_thread_attach);
    if (!ok) {
        glue_log("host_glue: Mono symbols incomplete (root=%p class=%p invoke=%p attach=%p)\n",
                 (void*)api->mono_get_root_domain, (void*)api->mono_class_from_name,
                 (void*)api->mono_runtime_invoke, (void*)api->mono_thread_attach);
        return false;
    }
    void* domain = api->mono_get_root_domain ? api->mono_get_root_domain() : nullptr;
    if (!domain) { glue_log("host_glue: mono root domain is null\n"); return false; }
    api->mono_thread_attach(domain);
    g_mono_ready = true;
    glue_log("host_glue: Mono resolved (libmonosgen-2.0 handle=%u, domain=%p)\n", (unsigned)h, domain);
    patch_main_thread_check(api, domain);
    return true;
}

// ---------------------------------------------------------------------------------------------
// libScePad
// ---------------------------------------------------------------------------------------------
namespace ttpcov {
struct PadStateRaw {
    uint32_t buttons;
    uint8_t lx, ly, rx, ry;
    uint8_t l2, r2;
    uint8_t pad[2];
    uint8_t rest[240];
};
typedef int (*pad_init_fn)(void);
typedef int (*pad_gethandle_fn)(int user_id, int type, int index);
typedef int (*pad_readstate_fn)(int handle, void* data);
static pad_readstate_fn g_readstate = nullptr;
static int g_pad_handle = -1;
static int g_pad_init_state = 0; // 0 = not tried, 1 = ok, -1 = failed

static bool pad_setup(void) {
    if (g_pad_init_state != 0) return g_pad_init_state > 0;
    g_pad_init_state = -1;
    pad_gethandle_fn p_gethandle = nullptr;
    pad_init_fn p_init = nullptr;
    const pid_t pid = getpid();
    if (g_boot && g_boot->scePadReadState && g_boot->scePadGetHandle) {
        g_readstate = (pad_readstate_fn)g_boot->scePadReadState;
        p_gethandle = (pad_gethandle_fn)g_boot->scePadGetHandle;
        p_init = (pad_init_fn)g_boot->scePadInit;
        glue_log("host_glue: libScePad symbols from bootstrap handle=%u read=%p handle=%p init=%p\n",
                 g_boot->libpad_handle, (void*)g_boot->scePadReadState, (void*)g_boot->scePadGetHandle, (void*)g_boot->scePadInit);
        if (p_init) (void)p_init();
        const int users[4] = {0x1A5B96D7, 0, 1, 0x10000000};
        for (int u = 0; u < 4 && g_pad_handle < 0; ++u) {
            for (int idx = 0; idx < 2; ++idx) {
                int hh = p_gethandle(users[u], 0, idx);
                if (hh >= 0) { g_pad_handle = hh; break; }
            }
        }
        if (g_pad_handle >= 0) { g_pad_init_state = 1; glue_log("host_glue: pad handle=%d\n", g_pad_handle); return true; }
        if (g_boot->scePadOpen) {
            typedef int (*pad_open_fn)(int, int, int, void*);
            pad_open_fn p_open = (pad_open_fn)g_boot->scePadOpen;
            const int uids[4] = {0x1A5B96D7, 0, 1, 0x10000000};
            for (int u = 0; u < 4 && g_pad_handle < 0; ++u) {
                int hh = p_open(uids[u], 0, 0, nullptr);
                glue_log("host_glue: scePadOpen(user=%#x)=%d\n", (unsigned)uids[u], hh);
                if (hh >= 0) g_pad_handle = hh;
            }
            if (g_pad_handle >= 0) { g_pad_init_state = 1; glue_log("host_glue: pad handle=%d (opened)\n", g_pad_handle); return true; }
        }
        glue_log("host_glue: no pad handle via bootstrap pad pointers\n");
    }
    if (g_boot && g_boot->dlsym_addr && g_boot->libpad_handle) {
        typedef int (*dlsym_fn)(uint32_t, const char*, void**);
        dlsym_fn dlsym = (dlsym_fn)g_boot->dlsym_addr;
        void* p_read = nullptr; void* p_handle = nullptr; void* p_init_v = nullptr;
        if (dlsym(g_boot->libpad_handle, "scePadReadState", &p_read) == 0 && p_read &&
            dlsym(g_boot->libpad_handle, "scePadGetHandle", &p_handle) == 0 && p_handle) {
            g_readstate = (pad_readstate_fn)p_read;
            p_gethandle = (pad_gethandle_fn)p_handle;
            if (dlsym(g_boot->libpad_handle, "scePadInit", &p_init_v) == 0 && p_init_v) p_init = (pad_init_fn)p_init_v;
            glue_log("host_glue: libScePad symbols resolved from bootstrap handle=%u read=%p handle=%p init=%p\n",
                     g_boot->libpad_handle, p_read, p_handle, p_init_v);
            if (p_init) (void)p_init();
            const int users[4] = {0x1A5B96D7, 0, 1, 0x10000000};
            for (int u = 0; u < 4 && g_pad_handle < 0; ++u) {
                for (int idx = 0; idx < 2; ++idx) {
                    int hh = p_gethandle(users[u], 0, idx);
                    if (hh >= 0) { g_pad_handle = hh; break; }
                }
            }
            if (g_pad_handle >= 0) { g_pad_init_state = 1; glue_log("host_glue: pad handle=%d\n", g_pad_handle); return true; }
            glue_log("host_glue: no pad handle via bootstrap\n");
        } else {
            glue_log("host_glue: bootstrap scePad dlsym failed (handle=%u)\n", g_boot->libpad_handle);
        }
    }
    static const char* pad_names[] = {"libScePad.sprx", "libScePad.prx", "libScePad.elf", "libScePad"};
    uint32_t h = find_module(pid, pad_names, 4);
    if (!h) { glue_log("host_glue: libScePad not found\n"); return false; }
    if (!resolve_one(pid, h, "scePadReadState", &g_readstate) || !resolve_one(pid, h, "scePadGetHandle", &p_gethandle)) {
        glue_log("host_glue: scePad symbols missing\n");
        return false;
    }
    resolve_one(pid, h, "scePadInit", &p_init);
    if (p_init) (void)p_init();
    const int users[4] = {0x1A5B96D7, 0, 1, 0x10000000};
    for (int u = 0; u < 4 && g_pad_handle < 0; ++u) {
        for (int idx = 0; idx < 2; ++idx) {
            int hh = p_gethandle(users[u], 0, idx);
            if (hh >= 0) { g_pad_handle = hh; break; }
        }
    }
    if (g_pad_handle < 0) { glue_log("host_glue: no pad handle\n"); return false; }
    g_pad_init_state = 1;
    glue_log("host_glue: pad handle=%d\n", g_pad_handle);
    return true;
}
} // namespace ttpcov

extern "C" bool ttpcov_host_pad_read(ttpcov::PadState* out) {
    using namespace ttpcov;
    if (!out || !pad_setup()) return false;
    PadStateRaw raw;
    memset(&raw, 0, sizeof(raw));
    if (g_readstate(g_pad_handle, &raw) != 0) return false;
    out->buttons = raw.buttons;
    out->lx = raw.lx; out->ly = raw.ly; out->rx = raw.rx; out->ry = raw.ry;
    out->l2 = raw.l2; out->r2 = raw.r2;
    return true;
}

// ---------------------------------------------------------------------------------------------
// Capture lease via files with the TTPC game plugin (v0.60+)
// ---------------------------------------------------------------------------------------------
static void write_marker(const char* path) {
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd >= 0) { ssize_t w = write(fd, "1\n", 2); (void)w; close(fd); }
}

extern "C" bool ttpcov_host_pad_capture_acquire(void) {
    using namespace ttpcov;
    unlink(capture_ack_path());
    write_marker(capture_request_path());
    for (int i = 0; i < 200; ++i) { /* up to 1000 ms; game plugin polls every 8 UpdateCamera calls (~133 ms) */
        if (access(capture_ack_path(), F_OK) == 0) {
            glue_log("host_glue: capture lease acquired (plugin ack)\n");
            return true;
        }
        struct timespec ts = {0, 5 * 1000 * 1000};
        nanosleep(&ts, nullptr);
    }
    unlink(capture_request_path());
    unlink(capture_ack_path());
    glue_log("host_glue: capture lease refused (no plugin ack)\n");
    return false;
}

extern "C" void ttpcov_host_pad_capture_release(void) {
    using namespace ttpcov;
    unlink(capture_request_path());
    unlink(capture_ack_path());
}

extern "C" long long ttpcov_host_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
}

// The pinned SDK's crt1.o (linked only for kernel_dynlib_handle/dlsym) references a libc-style main from its
// own unused __crt_start; our _start in main.cpp is the ELF entry. Provide a trivial main to satisfy the link.
extern "C" int main(void) { return 0; }
