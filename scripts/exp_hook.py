#!/usr/bin/env python3
"""Automated hook-isolation experiment on PS5 BG3.

Usage: exp_hook.py <hook_mask> <plugin_path_on_console> <tag>
  1. kills current BG3 (if any), writes /data/ttpc/hook_mask.txt, launches BG3 via ps5upload engine
  2. waits for the new PID, waits for the main menu
  3. injects the plugin, drives Continue -> Jupiter save -> dismiss popups
  4. screenshots + checks game survival + reports hook.log lines for the new PID
"""
import json, os, subprocess, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import ps5ctl as c


def write_remote_text(text, remote):
    tmp = "/tmp/_ps5ctl_tmp.txt"
    open(tmp, "w").write(text)
    r = subprocess.run([os.path.join(HERE, "ps5.sh"), "put", c.IP, tmp, remote], capture_output=True, text=True, timeout=30)
    return r.returncode == 0


def hook_log_for(pid):
    out = subprocess.run(["curl", "-s", "-m", "10", "ftp://%s:2121/data/ttpc/hook.log" % c.IP],
                         capture_output=True, text=True, timeout=15).stdout
    lines = out.splitlines()
    res = []
    seen = False
    for ln in lines:
        if ("start pid=%d" % pid) in ln:
            seen = True
        if seen:
            res.append(ln)
    return res


def main():
    mask, plugin, tag = sys.argv[1], sys.argv[2], sys.argv[3]
    shots = os.path.join(c.ROOT, "screenshots")
    # 1. kill existing game
    p = c.game_proc()
    if p:
        print("killing pid", p["pid"], c.call("/api/ps5/process/kill", {"addr": c.IP, "pid": p["pid"]}, timeout=20))
        for _ in range(20):
            time.sleep(1.0)
            if not c.game_proc():
                break
    old = c._daemon_last_pid()
    print("old daemon pid:", old)
    assert write_remote_text(mask, "/data/ttpc/hook_mask.txt"), "mask upload failed"
    print("mask ->", mask)
    # 2. launch
    print("launch:", c.call("/api/ps5/app/launch", {"addr": c.IP, "title_id": "PPSA14002"}, timeout=40))
    pid = None
    t0 = time.time()
    while time.time() - t0 < 40:
        cur = c._daemon_last_pid()
        gp = c.game_proc()
        if gp and cur and cur != old:
            pid = cur
            break
        time.sleep(1.5)
    if not pid:
        print("LAUNCH FAILED"); return 1
    print("new pid:", pid, "proc:", c.game_proc())
    # 3. wait for main menu
    time.sleep(46)
    jpg = c.take_shot(tag + "_menu", quiet=True)
    print("menu shot:", jpg)
    # 3b. inject plugin at the menu (before any gameplay code runs)
    r = subprocess.run([sys.executable, os.path.join(HERE, "ps5ctl.py"), "inject", plugin], capture_output=True, text=True, timeout=40)
    print("inject:", r.stdout.strip())
    time.sleep(1.0)
    for ln in hook_log_for(pid)[:10]:
        print("  [install]", ln[:200])
    # 4. pad binding + Continue
    for i in range(2):
        c.pad(["cross"], 300, keep_s=300)
        time.sleep(3.0)
    time.sleep(22)
    # dismiss popups (tampering warning + 1/3..3/3); extra crosses are harmless in gameplay (may open things? cross = select/interact, careful: 5 presses)
    for i in range(4):
        c.pad(["cross"], 300, keep_s=300)
        time.sleep(1.8)
    time.sleep(2)
    alive_after = c.game_proc()
    jpg2 = c.take_shot(tag + "_ingame", quiet=True)
    print("ingame shot:", jpg2, "alive:", bool(alive_after))
    # 5. collect hook log
    lines = hook_log_for(pid)
    print("=== hook log lines for pid %d (%d lines)" % (pid, len(lines)))
    for ln in lines[:14]:
        print("  ", ln[:330])
    if len(lines) > 14:
        print("   ...")
        for ln in lines[-3:]:
            print("  ", ln[:330])
    print("final alive:", bool(c.game_proc()), "pid:", c.game_proc())


if __name__ == "__main__":
    main()
