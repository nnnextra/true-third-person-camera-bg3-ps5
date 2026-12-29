#!/usr/bin/env python3
"""Live test v0.13: far-view trigger->pitch remap cancels the game's native trigger zoom.

Expectations (close view OFF):
  * hold R2 (r2=1.0) ~700 ms -> pitch log shows r2=255 and camera pitch changes, but dz/z160 stay ~10.00
    (native trigger zoom cancelled by ttpc::ShouldCancelNativeTriggerZoom).
  * hold L3 + R2 ~800 ms -> far-view zoom works: dz/z160 drop below 10.00 (L3 held => triggers zoom).
  * release and restore close view ON (Square toggle handled by caller / set_close_view(True)).
"""
import sys, time, subprocess
sys.path.insert(0, 'scripts')
import ps5ctl as c, rp_ready as rr, nav_helper as nh


def fetch():
    return subprocess.run(["curl", "-s", "-m", "10", "ftp://%s:2121/data/ttpc/ttpc.log" % c.IP],
                          capture_output=True, text=True).stdout


def run_log():
    out = fetch()
    i = out.rfind(rr.MARK)
    return out[i:] if i >= 0 else ""


def last_status():
    ls = [l for l in run_log().splitlines() if "status #" in l]
    if not ls:
        return "(no status)"
    s = ls[-1]
    def seg(a, b):
        i = s.find(a); j = s.find(b, i)
        return s[i:j]
    return " ".join([s.split()[0], seg("flags=", " dz="), seg("dz=", " root="), seg("pitch164=", " root=")])


def last_pitch():
    ls = [l for l in run_log().splitlines() if l.startswith("pitch #")]
    return ls[-1][:170] if ls else "(no pitch line)"


def main():
    print("power:", c.console_power().get("code"))
    st = c.rp_session(False)
    if not (st.get("session") is not None and st.get("playing")):
        st = rr.restart_rp()
    print("rp session:", st.get("session"), "playing:", st.get("playing"))
    rr.ps_toggle()
    # ensure input works (toggles close view once if needed)
    ok = rr.ensure_input()
    print("ensure_input:", ok)
    time.sleep(0.8)
    print("close_view on:", rr.set_close_view(False), "(far view)")
    time.sleep(1.0)
    print("far baseline:", last_status())
    print("--- hold R2 700ms (expect pitch changes with r2=255, dz/z160 stay ~10.00)")
    c.rp_input([], 700, r2=1.0); time.sleep(0.9)
    print("after R2 :", last_status())
    print("pitch    :", last_pitch())
    print("--- hold L3 + R2 900ms (expect dz/z160 < 10.00)")
    c.rp_input(["l3"], 900, r2=1.0); time.sleep(0.9)
    print("after L3+R2:", last_status())
    print("pitch      :", last_pitch())
    # also grab a few recent 'far zoom' log lines
    fz = [l for l in run_log().splitlines() if "far zoom" in l]
    print("far zoom log tail:", fz[-2:])
    print("--- restore close view ON")
    print("close_view on:", rr.set_close_view(True))
    time.sleep(1.2)
    print("final:", last_status())
    nh.snap("v13_final")


if __name__ == "__main__":
    main()
