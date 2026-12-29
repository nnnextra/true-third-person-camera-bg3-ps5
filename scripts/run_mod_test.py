#!/usr/bin/env python3
"""Live end-to-end test of TTPC-PS5 v0.3: button toggles via libScePad.

  kill BG3 -> launch -> inject ttpc.elf at title screen -> Continue (Jupiter) -> dismiss popups
  -> shot mod_base
  -> hold Square 400ms  (close-view ON)   -> shot mod_close_btn
  -> hold Triangle 400ms (horizontal flip) -> shot mod_flip_btn
  -> hold Square 400ms  (close-view OFF)  -> shot mod_off_btn
"""
import os, subprocess, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import ps5ctl as c

DEFAULTS = {
    "close_view": "0", "close_zoom": "2.5", "far_zoom": "10.0", "close_fov": "40.0", "combat_fov": "35.0",
    "close_horiz": "0.50", "close_vert": "0.74", "position_lock": "1",
    "one_euro_min_cutoff": "2.0", "one_euro_beta": "0.4", "one_euro_d_cutoff": "1.0", "log_period": "300",
    "pad_probe_seconds": "0", "pad_probe_user": "0x1A5B96D7", "pad_verbose": "0",
    "toggle_button": "0x8000", "flip_button": "0x1000", "toggle_hold_ms": "250",
    "pitch_unlock": "1", "invert_pitch": "0", "controller_cam_rot_mult": "2.0", "controller_pitch_mult": "0.5",
    "pitch_min_deg": "-85", "pitch_max_deg": "85", "pitch_center_deg": "8", "pitch_far_deg": "40",
    "pitch_transition_speed": "4", "pitch_deadzone": "0.15", "trigger_pitch": "1", "zoom_lock": "1",
    "running_fov_increase": "5.0", "running_zoom_increase": "-0.1", "running_horiz_increase": "0.0",
    "running_vert_increase": "0.0", "running_interp_speed": "4.0", "debug_speed_mps": "0.0",
    "char_probe": "1",
}


def set_config(**kw):
    d = dict(DEFAULTS); d.update({k: str(v) for k, v in kw.items()})
    text = "# TTPC-PS5 config (reloaded ~1s)\n" + "\n".join("%s=%s" % (k, v) for k, v in d.items()) + "\n"
    tmp = "/tmp/_ttpc_config.txt"
    open(tmp, "w").write(text)
    r = subprocess.run([os.path.join(HERE, "ps5.sh"), "put", c.IP, tmp, "/data/ttpc/config.txt"], capture_output=True, text=True, timeout=30)
    return r.returncode == 0



def put_text(text, remote):
    tmp = "/tmp/_ttpc_put.txt"
    open(tmp, "w").write(text)
    r = subprocess.run([os.path.join(HERE, "ps5.sh"), "put", c.IP, tmp, remote], capture_output=True, text=True, timeout=30)
    return r.returncode == 0


PRESET_WIDE = """{
  "global_settings": { "general": { "InvertPitch": false } },
  "close_camera_settings": {
    "close_camera": {
      "ZoomToggleCloseValue": 4.2,
      "ZoomToggleCloseFOV": 52.0,
      "ZoomToggleCloseHorizontalOffset": 0.25,
      "ZoomToggleCloseVerticalOffset": 0.55,
      "ZoomToggleCrouchVerticalOffset": -0.2
    },
    "close_camera_advanced": {
      "ZoomToggleRunningFOVIncrease": 8.0,
      "ZoomToggleRunningZoomIncrease": -0.2
    }
  }
}
"""

def log_lines():
    out = subprocess.run(["curl", "-s", "-m", "10", "ftp://%s:2121/data/ttpc/ttpc.log" % c.IP], capture_output=True, text=True, timeout=15).stdout
    return out.splitlines()


def show_new(before_count, max_lines=14):
    lines = log_lines()[before_count:]
    for l in lines[-max_lines:]:
        print("   LOG:", l[:300])
    return lines


def main():
    p = c.game_proc()
    if p:
        print("killing", p["pid"], c.call("/api/ps5/process/kill", {"addr": c.IP, "pid": p["pid"]}, timeout=15))
        for _ in range(20):
            time.sleep(1)
            if not c.game_proc(): break
    old = c._daemon_last_pid()
    set_config()
    print("launch:", c.call("/api/ps5/app/launch", {"addr": c.IP, "title_id": "PPSA14002"}, timeout=40))
    pid = None; t0 = time.time()
    while time.time() - t0 < 40:
        cur = c._daemon_last_pid(); gp = c.game_proc()
        if gp and cur and cur != old:
            pid = cur; break
        time.sleep(1.5)
    print("new pid:", pid)
    if not pid: return 1
    time.sleep(46)
    print("menu shot:", c.take_shot("mod_menu"))
    r = subprocess.run([sys.executable, os.path.join(HERE, "ps5ctl.py"), "inject", "/data/nexHEN/plugins/ttpc.elf"], capture_output=True, text=True, timeout=40)
    print("inject:", r.stdout.strip().replace("\n", " | "))
    time.sleep(1.0)
    # title -> menu ; Continue -> loading ; popups
    c.pad(["cross"], 300, keep_s=1200); time.sleep(4.0)
    c.pad(["cross"], 300, keep_s=1200); time.sleep(6.0)
    # press Cross every 2.5 s for ~38 s: accepts the tampering warning + the 3 party-limit popups as they appear
    for i in range(15):
        c.pad(["cross"], 300, keep_s=1500); time.sleep(2.5)
    time.sleep(1.5)
    print("base shot:", c.take_shot("mod_base"))
    print("alive after base:", bool(c.game_proc()))
    n0 = len(log_lines())
    for l in log_lines()[-6:]: print("   LOG:", l[:300])

    def step(label, shot, sleep_s=1.8):
        nonlocal n0
        time.sleep(sleep_s)
        new = show_new(n0)
        n0 += len(new)
        print("%s shot: %r" % (label, c.take_shot(shot)))
        print("alive:", bool(c.game_proc()))
        time.sleep(0.5)
        n0 = len(log_lines())

    r = c.pad(["square"], 420, keep_s=1200)
    print("press square ->", r.get("ok"), "bound:", r.get("bound"))
    step("close ON (Square)", "mod_close_btn")

    # v0.5: L2/R2 triggers become pitch in exploration while close view is ON (zoom locked at 2.50)
    r = c.call("/api/ps5/pad/press", {"addr": c.IP, "buttons": [], "r2": 1.0, "duration_ms": 500, "bind": True, "keep_s": 1200})
    print("r2 hold ->", r.get("ok"))
    step("R2 trigger (pitch down)", "mod_trigger_r2", 1.0)

    r = c.call("/api/ps5/pad/press", {"addr": c.IP, "buttons": [], "l2": 1.0, "duration_ms": 700, "bind": True, "keep_s": 1200})
    print("l2 hold ->", r.get("ok"))
    step("L2 trigger (pitch up)", "mod_trigger_l2", 1.0)

    r = c.call("/api/ps5/pad/press", {"addr": c.IP, "buttons": [], "right": [0.0, 0.35], "duration_ms": 500, "bind": True, "keep_s": 1200})
    print("right stick down 0.35 ->", r.get("ok"))
    step("right stick pitch", "mod_pitch_stick", 1.0)

    r = c.pad(["triangle"], 420, keep_s=1200)
    print("press triangle ->", r.get("ok"), "bound:", r.get("bound"))
    step("flip (Triangle)", "mod_flip_btn", 1.4)

    # v0.7: upstream MCM-schema preset (active_preset.txt -> presets/wide_angle.json)
    print("put preset:", put_text(PRESET_WIDE, "/data/ttpc/presets/wide_angle.json"))
    print("active preset -> wide_angle:", put_text("wide_angle\n", "/data/ttpc/active_preset.txt"))
    step("preset wide_angle (zoom 4.2, fov 52, horiz 0.25, vert 0.55)", "mod_preset_wide", 2.6)
    print("active preset -> default:", put_text("default\n", "/data/ttpc/active_preset.txt"))
    step("preset default", "mod_preset_default", 2.6)

    # v0.6: running speed ramp (diagnostic debug_speed_mps=10 overrides measured root speed)
    print("set debug_speed_mps=10 (close_view=1):", set_config(close_view=1, debug_speed_mps=10))
    step("running ramp 10 m/s", "mod_run", 2.8)
    print("set debug_speed_mps=0 (close_view=1):", set_config(close_view=1, debug_speed_mps=0))
    step("running ramp released", "mod_run_off", 2.8)

    r = c.pad(["square"], 420, keep_s=1200)
    print("press square ->", r.get("ok"), "bound:", r.get("bound"))
    step("close OFF (Square)", "mod_off_btn", 2.0)

    d = c.call("/api/ps5/screenshots/list?addr=" + c.IP)
    print("photos in gallery:", len([i for i in d.get("items", []) if "/photo/" in i["path"] and "/thumbnails/" not in i["path"]]))


if __name__ == "__main__":
    main()
