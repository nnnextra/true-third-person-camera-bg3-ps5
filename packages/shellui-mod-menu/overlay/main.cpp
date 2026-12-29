// TTPC compact ShellUI overlay - payload entry (reference implementation).
// Runs on the ShellUI worker thread (injected into SceShellUI by a 14.42-capable host such as
// nexHEN 1.50 / OnionHEN fw14.42 fork).  Fail-closed: requires the host glue below; without a
// Mono resolver and a verified pad-capture lease the overlay never opens.
// License: GPL-3.0-or-later.
#include "overlay_model.h"
#include "pui_overlay.h"
#include "host_glue.h"

#include <fcntl.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <string>

// ---- host integration seam (weak: provide strong definitions in the ShellUI injector / HEN plugin) ----
extern "C" {
__attribute__((weak)) bool ttpcov_host_resolve_mono(ttpcov::MonoApi* api) { (void)api; return false; }
__attribute__((weak)) bool ttpcov_host_pad_read(ttpcov::PadState* out) { (void)out; return false; }
__attribute__((weak)) bool ttpcov_host_pad_capture_acquire(void) { return false; }
__attribute__((weak)) void ttpcov_host_pad_capture_release(void) {}
__attribute__((weak)) long long ttpcov_host_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
}
}

using namespace ttpcov;

static std::string data_file(const char* name) {
    return std::string(ttpcov::data_root()) + "/" + name;
}

static void ov_log(const char* fmt, ...) {
    int fd = open(data_file("overlay.log").c_str(), O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd < 0) fd = open("/system_tmp/ttpc_overlay.log", O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd < 0) return;
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n > 0) { ssize_t w = write(fd, buf, (size_t)(n < (int)sizeof(buf) ? n : (int)sizeof(buf) - 1)); (void)w; }
    close(fd);
}

namespace {
// PS5 ScePadData button bits
constexpr unsigned kBtnL3 = 0x0002, kBtnR3 = 0x0004;
constexpr unsigned kBtnUp = 0x0010, kBtnRight = 0x0020, kBtnDown = 0x0040, kBtnLeft = 0x0080;
constexpr unsigned kBtnL1 = 0x0400, kBtnR1 = 0x0800;
constexpr unsigned kBtnCircle = 0x2000, kBtnCross = 0x4000, kBtnSquare = 0x8000;

struct RepeatKey {
    bool was_down = false;
    long long next_repeat = 0;
};

// returns true on press edge or auto-repeat tick
bool repeat_event(RepeatKey& k, bool down, long long now, const Timing& t) {
    if (down && !k.was_down) {
        k.was_down = true;
        k.next_repeat = now + t.repeat_delay_ms;
        return true;
    }
    if (!down) { k.was_down = false; return false; }
    if (now >= k.next_repeat) {
        k.next_repeat = now + (t.repeat_every_ms > 0 ? t.repeat_every_ms : 90);
        return true;
    }
    return false;
}

int read_small_file(const char* path, char* buf, int cap) {
    int fd = open(path, O_RDONLY);
    if (fd < 0) return -1;
    int n = (int)read(fd, buf, (size_t)(cap - 1));
    close(fd);
    if (n < 0) n = 0;
    buf[n] = 0;
    return n;
}

// Minimal flat-JSON number/bool lookup ("Key": 1.23 / "Key": true) for settings.json & camera_state.json.
bool json_find_value(const char* js, const char* key, const char** out) {
    if (!js || !key) return false;
    char pat[96];
    std::snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char* p = strstr(js, pat);
    if (!p) return false;
    p += strlen(pat);
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
    if (*p != ':') return false;
    ++p;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
    *out = p;
    return true;
}
double json_num_or(const char* js, const char* key, double def) {
    const char* p = nullptr;
    if (!json_find_value(js, key, &p)) return def;
    char* end = nullptr;
    double v = strtod(p, &end);
    return end != p ? v : def;
}
bool json_bool_or(const char* js, const char* key, bool def) {
    const char* p = nullptr;
    if (!json_find_value(js, key, &p)) return def;
    if (strncmp(p, "true", 4) == 0) return true;
    if (strncmp(p, "false", 5) == 0) return false;
    return atof(p) != 0.0;
}

int read_camera_close_view(void) {
    char b[256];
    if (read_small_file(data_file("camera_state.txt").c_str(), b, sizeof(b)) > 0) {
        const char* p = strstr(b, "close_view=");
        if (p) return atoi(p + 11) ? 1 : 0;
    }
    if (read_small_file(data_file("camera_state.json").c_str(), b, sizeof(b)) > 0)
        return json_bool_or(b, "CloseViewMode", false) ? 1 : 0;
    return 0;
}

bool settings_bool_or(const OverlayModel& m, const char* key, bool def) {
    const SettingsMap& sm = m.settings();
    auto it = sm.find(key);
    if (it == sm.end()) return def;
    if (it->second.kind == SettingVal::Kind::Bool) return it->second.b;
    if (it->second.kind == SettingVal::Kind::Num) return it->second.num != 0.0;
    return def;
}

void build_camera_status(StatusPopup* sp) {
    char js[4096];
    if (read_small_file(data_file("settings.json").c_str(), js, sizeof(js)) <= 0) js[0] = 0;
    const int close = read_camera_close_view();
    const double close_zoom = json_num_or(js, "ZoomToggleCloseValue", 2.5);
    const double close_fov = json_num_or(js, "ZoomToggleCloseFOV", 40.0);
    const double close_horiz = json_num_or(js, "ZoomToggleCloseHorizontalOffset", 0.5);
    const double run_zoom = json_num_or(js, "ZoomToggleRunningZoomIncrease", -0.1);
    const double run_fov = json_num_or(js, "ZoomToggleRunningFOVIncrease", 5.0);
    const double far_zoom = json_num_or(js, "ZoomToggleFarValue", 10.0);
    const double far_fov = json_num_or(js, "ZoomToggleFarFOV", 55.0);
    char t[64], l1[160], l2[160];
    if (close) {
        std::snprintf(t, sizeof(t), "CLOSE VIEW: ON");
        std::snprintf(l1, sizeof(l1), "Zoom %.2f   FOV %.1f   Horiz %.2f", close_zoom, close_fov, close_horiz);
        if (fabs(run_zoom) < 0.001 && fabs(run_fov) < 0.05)
            std::snprintf(l2, sizeof(l2), "Running: no zoom / FOV change");
        else
            std::snprintf(l2, sizeof(l2), "Running: Zoom %+.2f   FOV %+.1f", run_zoom, run_fov);
    } else {
        std::snprintf(t, sizeof(t), "CLOSE VIEW: OFF (FAR VIEW)");
        std::snprintf(l1, sizeof(l1), "Far Zoom %.2f   Far FOV %.1f", far_zoom, far_fov);
        std::snprintf(l2, sizeof(l2), "Square: toggle close view");
    }
    sp->title = t;
    sp->line1 = l1;
    sp->line2 = l2;
}
} // namespace

extern "C" int ttpc_overlay_payload_main(void) {
    ov_log("ttpc_overlay: payload start\n");
    MonoApi api;
    if (!ttpcov_host_resolve_mono(&api)) {
        ov_log("ttpc_overlay: fail-closed - no Mono resolver from host glue\n");
        return 1;
    }
    PuiOverlay pui;
    if (!pui.init(&api)) {
        ov_log("ttpc_overlay: fail-closed - PUI/Mono classes unavailable\n");
        return 1;
    }
    ov_log("ttpc_overlay: PUI init ok\n");
    OverlayModel model;
    std::string err;
    ConfigPaths cp;
    {
        const std::string root = ttpcov::data_root();
        cp.rows = root + "/overlay/rows.json";
        cp.settings = root + "/settings.json";
        cp.active_preset = root + "/active_preset.txt";
        cp.presets_dir = root + "/presets";
        cp.overlay_state = root + "/overlay_state.json";
    }
    if (!model.init(cp, &err)) {
        ov_log("ttpc_overlay: model init failed: %s\n", err.c_str());
        return 1;
    }
    ov_log("ttpc_overlay: model rows=%zu presets=%zu (%s)\n", model.rows().size(), model.presets().size(), model.paths().settings.c_str());

    int ready_fd = open("/system_tmp/ttpc_overlay_ready", O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (ready_fd >= 0) close(ready_fd);
    unlink("/system_tmp/ttpc_overlay_unload"); /* v1.04: clear a stale unload request from a previous session */

    bool captured = false;
    bool combo_latched = false;
    bool attached_once = false;
    RepeatKey rp_up, rp_down, rp_left, rp_right;
    unsigned prev_buttons = 0;
    long long combo_start = 0;
    bool combo_active = false;
    // Square-hold camera status popup (read-only; does not touch the pad capture lease)
    bool sq_active = false, sq_latched = false;
    long long sq_start = 0;
    bool status_pending = false;
    long long status_pending_at = 0, status_show_at = 0, status_until = 0;
    StatusPopup status;
    int status_logs = 0;

    for (;;) {
        const long long now = ttpcov_host_now_ms();
        {   /* v1.04: heartbeat the ready marker (~400 ms) so the game plugin can tell a live overlay from a dead
             * one and drop a stale capture lease / pad-neutralisation instead of staying stuck. */
            static long long last_hb = 0;
            if (now - last_hb >= 400) {
                last_hb = now;
                /* write content (not just O_TRUNC) so the mtime really advances on every filesystem */
                int hb = open("/system_tmp/ttpc_overlay_ready", O_WRONLY | O_CREAT | O_TRUNC, 0666);
                if (hb >= 0) { ssize_t w = write(hb, "1\n", 2); (void)w; close(hb); }
            }
        }
        if (access("/system_tmp/ttpc_overlay_unload", F_OK) == 0) {
            ov_log("ttpc_overlay: unload requested\n");
            unlink("/system_tmp/ttpc_overlay_unload"); /* v1.04: consume the request so a re-inject starts cleanly */
            break;
        }
        if (!pui.ensure_attached()) {
            if (attached_once) {
                ov_log("ttpc_overlay: Game scene gone - detaching\n");
                pui.detach();
                if (model.is_open()) model.close();
                if (captured) { ttpcov_host_pad_capture_release(); captured = false; }
                attached_once = false;
            } else {
                static long long last_wait_log = 0;
                if (now - last_wait_log >= 3000) {
                    last_wait_log = now;
                    ov_log("ttpc_overlay: waiting for Game scene (%s)\n", pui.last_error());
                }
            }
            usleep(100 * 1000);
            continue;
        }
        if (!attached_once) ov_log("ttpc_overlay: Game scene attached\n");
        attached_once = true;

        PadState pad;
        if (!ttpcov_host_pad_read(&pad)) { usleep(16 * 1000); continue; }
        const unsigned b = pad.buttons;
        const unsigned pressed = b & ~prev_buttons;
        prev_buttons = b;
        const Timing& tm = model.timing();

        // L3+R3 hold open/close
        const bool combo_down = (b & (kBtnL3 | kBtnR3)) == (kBtnL3 | kBtnR3);
        if (combo_down) {
            if (!combo_active) { combo_active = true; combo_start = now; combo_latched = false; }
            if (!combo_latched && now - combo_start >= tm.combo_hold_ms) {
                combo_latched = true;
                if (!model.is_open()) {
                    if (ttpcov_host_pad_capture_acquire()) {
                        captured = true;
                        model.open(now);
                        ov_log("ttpc_overlay: open (capture acquired)\n");
                    } else {
                        ov_log("ttpc_overlay: open refused - pad capture lease unavailable (fail-closed)\n");
                    }
                } else {
                    model.close();
                    if (captured) { ttpcov_host_pad_capture_release(); captured = false; }
                    ov_log("ttpc_overlay: close (combo)\n");
                }
            }
        } else {
            combo_active = false;
            combo_latched = false;
        }

        // Square hold >= 250 ms (same hold threshold as the plugin close-view toggle): after a short
        // settle delay read camera_state.txt + settings.json and show a camera status popup for ~2.8 s.
        if (!model.is_open() && !combo_down) {
            const bool sq_down = (b & kBtnSquare) != 0;
            if (sq_down) {
                if (!sq_active) { sq_active = true; sq_start = now; sq_latched = false; }
                if (!sq_latched && now - sq_start >= 250) {
                    sq_latched = true;
                    /* v1.05: view-mode change popup is optional, default off (StatusPopup toggle in the menu) */
                    if (settings_bool_or(model, "StatusPopup", false)) {
                        status_pending = true;
                        status_pending_at = now + 140; // let the plugin apply the toggle + save camera_state.txt
                    }
                }
            } else {
                sq_active = false;
                sq_latched = false;
            }
        } else {
            sq_active = false;
            sq_latched = false;
            status_pending = false;
            status_until = 0;
            status.visible = false;
        }
        if (status_pending && now >= status_pending_at) {
            status_pending = false;
            build_camera_status(&status);
            status_show_at = now;
            status_until = now + 2800;
            status.visible = true;
            status.alpha = 1.f;
            if (status_logs < 12) {
                ++status_logs;
                ov_log("status popup: %s | %s | %s\n", status.title.c_str(), status.line1.c_str(), status.line2.c_str());
            }
        }
        if (status_until > 0 && now >= status_until) {
            status_until = 0;
            status.visible = false;
        }
        if (status.visible) {
            const long long el = now - status_show_at;
            const long long rem = status_until - now;
            float a = 1.f;
            if (el >= 0 && el < 160) a = (float)el / 160.f;
            if (rem >= 0 && rem < 350) { const float o = (float)rem / 350.f; if (o < a) a = o; }
            status.alpha = a < 0.f ? 0.f : (a > 1.f ? 1.f : a);
        }

        if (model.is_open()) {
            // ignore navigation until the opening combo is released
            const bool combo_released_after_open = !combo_down || (model.is_open() && !combo_latched && combo_active == false);
            if (combo_released_after_open) {
                const bool up = (b & kBtnUp) != 0, down = (b & kBtnDown) != 0, left = (b & kBtnLeft) != 0, right = (b & kBtnRight) != 0;
                if (repeat_event(rp_up, up, now, tm)) model.updown(-1, now);
                if (repeat_event(rp_down, down, now, tm)) model.updown(+1, now);
                if (repeat_event(rp_left, left, now, tm)) model.dpad(-1, now);
                if (repeat_event(rp_right, right, now, tm)) model.dpad(+1, now);
                if (pressed & kBtnL1) model.tab(-1, now);
                if (pressed & kBtnR1) model.tab(+1, now);
                if (pressed & kBtnCross) model.cross(now);
                if (pressed & kBtnCircle) {
                    if (model.circle(now)) {
                        if (captured) { ttpcov_host_pad_capture_release(); captured = false; }
                        ov_log("ttpc_overlay: close (circle)\n");
                    }
                }
            }
            model.tick(now);
            const Visual v = model.visual(now);
            pui.render(v, tm, model.layout(), now);
            StatusPopup none;
            pui.render_status(none, model.layout());
            if (!model.is_open() && captured) { ttpcov_host_pad_capture_release(); captured = false; }
            // ~60 Hz UI loop
            usleep(16 * 1000);
        } else {
            // closed: status popup (if active) + light poll for combo / scene (30 Hz)
            pui.render_status(status, model.layout());
            usleep(33 * 1000);
        }
    }

    if (model.is_open()) model.close();
    pui.detach();
    if (captured) ttpcov_host_pad_capture_release();
    unlink("/system_tmp/ttpc_overlay_unload");
    unlink("/system_tmp/ttpc_overlay_ready");
    ov_log("ttpc_overlay: exit\n");
    return 0;
}

// PS5 ELF entry point (the ShellUI injector starts a thread at _start with the bootstrap args pointer).
extern "C" void _start(void* arg) { ttpcov_set_bootstrap(arg); (void)ttpc_overlay_payload_main(); }
