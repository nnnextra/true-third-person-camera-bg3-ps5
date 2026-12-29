#!/usr/bin/env python3
"""v0.21 live test: R3-hold in-game menu + PS5 toast feedback + config.txt write-back.

Run after deploying dist/ttpc.elf (v0.21) and launching the game into gameplay with RP available.
Checks:
  1. startup toast probe (needs /data/ttpc/toast_test.txt before load): "toast: ... send rc=" lines
  2. hold R3 0.6 s -> "toast: send rc=0 body='Menu open...'" in ttpc.log, frame captured
  3. d-pad down/right adjust -> toast lines, log changes
  4. Circle -> "menu: settings saved to config.txt", config.txt values updated on PS5
Restores the original config.txt afterwards.
"""
import sys, time, subprocess, re
sys.path.insert(0, 'scripts')
import ps5ctl as c, rp_ready as rr

def fetch_log():
    return rr.fetch_log()

def new_lines(mark_idx):
    out = fetch_log()
    i = out.rfind(rr.MARK)
    if i < 0:
        return []
    seg = out[i:]
    return seg[mark_idx:].splitlines()

def log_len():
    out = fetch_log()
    i = out.rfind(rr.MARK)
    return len(out[i:]) if i >= 0 else 0

def cfg_get():
    return subprocess.run(["curl", "-s", "-m", "10", "ftp://%s:2121/data/ttpc/config.txt" % c.IP],
                          capture_output=True, text=True).stdout

def main():
    orig_cfg = cfg_get()
    open('/tmp/_ttpc_cfg_backup.txt', 'w').write(orig_cfg)
    print("orig close_zoom line:", [l for l in orig_cfg.splitlines() if l.startswith("close_zoom=")], flush=True)
    # startup toast probe already happened if marker existed before launch; print toast lines so far
    out = fetch_log()
    i = out.rfind(rr.MARK)
    print("toast lines at start:", [l[:130] for l in out[i:].splitlines() if l.startswith("toast:")][-4:], flush=True)

    print("ensure_input:", rr.ensure_input(), flush=True)
    time.sleep(0.5)
    n0 = log_len()

    # 1) hold R3 -> open menu
    c.rp_input(["r3"], 600)
    time.sleep(1.0)
    lines = new_lines(n0)
    print("after R3 hold:", [l[:140] for l in lines if l.startswith("toast:") or "menu:" in l][-6:], flush=True)
    print("frame:", c.rp_frame("v21_menu_open"), flush=True)

    # 2) menu navigation: down x2 (-> Far zoom), right x2 (far_zoom +1.0), down x12? just a few
    for b in ("dpad_down", "dpad_down", "dpad_right", "dpad_right"):
        c.rp_input([b], 130)
        time.sleep(0.35)
    time.sleep(0.6)
    lines2 = new_lines(n0)
    print("after dpad:", [l[:140] for l in lines2 if l.startswith("toast:")][-8:], flush=True)
    print("frame:", c.rp_frame("v21_menu_adjusted"), flush=True)

    # 3) close with circle -> saves config
    c.rp_input(["circle"], 140)
    time.sleep(0.8)
    lines3 = new_lines(n0)
    print("after circle:", [l[:140] for l in lines3 if l.startswith("toast:") or "menu:" in l][-6:], flush=True)
    cfg2 = cfg_get()
    print("close_zoom after:", [l for l in cfg2.splitlines() if l.startswith("close_zoom=")], flush=True)
    print("far_zoom after:", [l for l in cfg2.splitlines() if l.startswith("far_zoom=")], flush=True)

    # restore original config.txt
    open('/tmp/_ttpc_cfg_restore.txt', 'w').write(orig_cfg)
    subprocess.run(["curl", "-s", "-m", "10", "-T", "/tmp/_ttpc_cfg_restore.txt",
                    "ftp://%s:2121/data/ttpc/config.txt" % c.IP], timeout=30)
    print("config restored", flush=True)
    time.sleep(1.5)
    crash = subprocess.run(["curl", "-s", "-m", "8", "ftp://%s:2121/data/ttpc/crash.log" % c.IP],
                           capture_output=True, text=True).stdout
    print("crash bytes:", len(crash), "alive:", bool(c.game_proc()), flush=True)

if __name__ == "__main__":
    main()
