#!/usr/bin/env python3
"""Robust Remote Play readiness + input test helpers for TTPC-PS5 live testing.

Lessons learned (2026-12-28):
  * An RP session started while the game is still loading / showing a tutorial popup can
    stream frames but not deliver controller input to the game. Restarting the session
    (stop, wait > 7 s, start) usually fixes it.
  * Even a "good" session can end up with the console ignoring the RP pad (frames fine, PS
    button does show the control centre). Tapping PS twice (open + close the control centre)
    re-attaches the RP controller to the foreground game.
  * Always verify with an observable effect before running a test: square hold 450+ ms should
    log `button toggle` (it also flips close view; toggle back with a second press).
"""
import subprocess
import sys
import time

sys.path.insert(0, 'scripts')
import ps5ctl as c

MARK = "=== TTPC-PS5 v1.06 start"


def fetch_log():
    return subprocess.run(["curl", "-s", "-m", "10", "ftp://%s:2121/data/ttpc/ttpc.log" % c.IP],
                          capture_output=True, text=True).stdout


def current_run_log():
    out = fetch_log()
    i = out.rfind(MARK)
    return out[i:] if i >= 0 else ""


def count_toggles():
    return current_run_log().count("button toggle")


def count_close_on():
    return current_run_log().count("close-view ON")


def wait_log(pred, timeout=6.0, interval=0.4):
    t0 = time.time()
    while time.time() - t0 < timeout:
        if pred(current_run_log()):
            return True
        time.sleep(interval)
    return False


def ps_toggle():
    c.rp_input(["ps"], 220)
    time.sleep(1.4)
    c.rp_input(["ps"], 220)
    time.sleep(1.4)


def restart_rp():
    # SAFETY: only ever (re)start Remote Play when the console is already awake (never wake it / switch TV input)
    pw = c.console_power()
    if pw.get("code") != 200:
        print("rp_ready: console not awake (ddp code=%s) - not restarting Remote Play" % pw.get("code"), flush=True)
        return {"host": None, "session": None, "playing": False, "power": pw}
    st = c.rp_session(False)
    if st.get("host") and st.get("session") is not None:
        try:
            c.call("/api/ps5/rp/stop", {"host": c.IP, "session": st["session"]}, timeout=30)
        except Exception:
            pass
    time.sleep(12)
    for _ in range(5):
        st = c.rp_session(False)
        if st.get("host") and st.get("session") is not None and st.get("playing"):
            return st
        r = c.call("/api/ps5/rp/start",
                   {"host": c.IP, "width": 1280, "height": 720, "fps": 30, "wait_s": 40, "keep_alive_s": 600},
                   timeout=70)
        if r.get("ok") or r.get("playing"):
            time.sleep(2.0)
            st = c.rp_session(False)
            if st.get("session") is not None:
                return st
        time.sleep(8)
    return c.rp_session(False)


def ensure_input(square_hold_ms=500, max_rounds=3):
    """Make sure RP input reaches the plugin; leaves close_view toggled once per test press
    (caller should account for the flips) - returns True when a toggle was observed."""
    for attempt in range(max_rounds):
        st = c.rp_session(False)
        if not (st.get("host") and st.get("session") is not None and st.get("playing")):
            st = restart_rp()
        before = count_toggles()
        c.rp_frame("rp_ready_probe")  # keep the stream warm
        r = c.rp_input(["square"], square_hold_ms)
        ok = wait_log(lambda s: s.count("button toggle") > before, timeout=3.0)
        if ok:
            return True
        # try PS open/close to re-attach the controller
        ps_toggle()
        before = count_toggles()
        c.rp_input(["square"], square_hold_ms)
        ok = wait_log(lambda s: s.count("button toggle") > before, timeout=3.0)
        if ok:
            return True
        # restart the session and retry
        restart_rp()
        time.sleep(1.5)
    return False


def close_view_is_on():
    log = current_run_log()
    on = log.rfind("close-view ON")
    off = log.rfind("close-view OFF")
    return on > off


def set_close_view(want, max_wait=3.0):
    """Toggle close view with Square via RP input until it matches `want`."""
    for _ in range(4):
        if close_view_is_on() == bool(want):
            return True
        before = count_toggles()
        c.rp_input(["square"], 500)
        if not wait_log(lambda s: s.count("button toggle") > before, timeout=max_wait):
            return False
        time.sleep(0.6)
    return close_view_is_on() == bool(want)


if __name__ == "__main__":
    print("input ok:", ensure_input())
    print("close view on:", close_view_is_on())
