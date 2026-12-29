#!/usr/bin/env python3
"""Relaunch BG3, inject ttpc.elf, clear start popups with virtual pad, return with fresh RP session."""
import sys, time, subprocess
sys.path.insert(0, 'scripts'); import ps5ctl as c

def relaunch_and_inject(wait_load=44, popup_crosses=9, stop_rp=True):
    if stop_rp:
        st = c.call("/api/ps5/rp/session")
        if st.get("host") and st.get("session") is not None:
            print("stop rp:", c.call("/api/ps5/rp/stop", {"host": c.IP, "session": st["session"]}, timeout=30), flush=True)
    p = c.game_proc()
    if p:
        print("kill old:", c.call("/api/ps5/process/kill", {"addr": c.IP, "pid": p["pid"]}), flush=True)
        time.sleep(4)
    old = c._daemon_last_pid()
    print("launch:", c.call("/api/ps5/app/launch", {"addr": c.IP, "title_id": "PPSA14002"}, timeout=40), flush=True)
    pid = None; t0 = time.time()
    while time.time() - t0 < 45:
        cur = c._daemon_last_pid(); gp = c.game_proc()
        if gp and cur and cur != old:
            pid = cur; break
        time.sleep(1.5)
    print("new pid:", pid, flush=True)
    time.sleep(wait_load)
    print("inject:", subprocess.run([sys.executable, 'scripts/ps5ctl.py', 'inject', '/data/nexHEN/plugins/ttpc.elf'], capture_output=True, text=True).stdout.strip().replace("\n", " | "), flush=True)
    time.sleep(1)
    c.pad(["cross"], 300, keep_s=3000); time.sleep(4.0)
    c.pad(["cross"], 300, keep_s=3000); time.sleep(6.0)
    for i in range(popup_crosses):
        c.pad(["cross"], 300, keep_s=3000); time.sleep(2.2)
    time.sleep(1.5)
    print("alive:", bool(c.game_proc()), flush=True)

def fresh_rp_session(timeout=30):
    st = c.call("/api/ps5/rp/session")
    if st.get("session") is not None and st.get("playing"):
        try: c.call("/api/ps5/rp/stop", {"host": c.IP, "session": st["session"]}, timeout=30)
        except Exception: pass
        time.sleep(10)
    t0 = time.time()
    while time.time() - t0 < timeout:
        st = c.rp_session(True)
        if st.get("session") is not None and st.get("playing"):
            time.sleep(1.0)
            return st
        time.sleep(8)
    return st

if __name__ == "__main__":
    relaunch_and_inject()
    st = fresh_rp_session()
    print("rp session:", st.get("session"), flush=True)
