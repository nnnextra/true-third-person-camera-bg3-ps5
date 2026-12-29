#!/usr/bin/env python3
"""ps5ctl.py - drive BG3 on the PS5 through the local ps5upload engine (127.0.0.1:19113).

Subcommands:
  state                       UI state + BG3 process
  launch                      launch PPSA14002 via the engine (prints ok)
  wait-pid [--timeout S]      wait for a new BG3 PID in the nexHEN daemon log
  pad down cross [...]        press buttons in sequence (gap 150ms)
  hold cross [ms]             hold a button
  shot <name>                 take a screenshot through Create->Cross, fetch + decode to screenshots/<name>.jpg
  inject <path_on_console>    load an ELF plugin via nexload (scripts/load-plugin.sh)

Notes:
  - Virtual pad: POST /api/ps5/pad/press {addr, buttons, duration_ms, bind:true}; without Remote Play.
  - Screenshot: pressing "create" then "cross" saves a JXR into /user/av_contents/photo/...; the engine lists
    it (screenshots/list) and fetches it (fs/get). Decoded with JxrDecApp in the SDK Docker image.
  - Remote Play frame capture would be nicer but needs pairing (PIN under Settings > System > Remote Play).
"""
import argparse, json, os, subprocess, sys, time, urllib.request, urllib.error

E = "http://127.0.0.1:19113"
IP = os.environ.get("TTC_PS5_IP", "192.168.1.87")
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
SHOTS = os.path.join(ROOT, "screenshots")
sys.path.insert(0, HERE)


def call(path, body=None, timeout=30):
    req = urllib.request.Request(
        E + path,
        method="POST" if body is not None else "GET",
        data=json.dumps(body).encode() if body is not None else None,
        headers={"Content-Type": "application/json"},
    )
    try:
        with urllib.request.urlopen(req, timeout=timeout) as r:
            raw = r.read()
            ct = r.headers.get("Content-Type", "")
            return json.loads(raw) if "json" in ct or raw[:1] in (b"{", b"[") else raw
    except urllib.error.HTTPError as e:
        raw = e.read()
        try:
            return json.loads(raw)
        except Exception:
            return {"_http": e.code, "_raw": raw[:300].decode("utf-8", "replace")}


def game_proc():
    d = call("/api/ps5/process/list?addr=" + IP)
    for p in d.get("processes", []):
        if p.get("title_id") == "PPSA14002" or p.get("name") == "eboot.bin":
            return p
    return None


def pad(buttons, duration_ms=120, bind=True, keep_s=60):
    body = {"addr": IP, "buttons": buttons, "duration_ms": duration_ms, "bind": bind, "keep_s": keep_s}
    return call("/api/ps5/pad/press", body)


def pad_steps(buttons_list, duration_ms=120, gap_ms=180, keep_s=60):
    body = {"addr": IP, "steps": [{"buttons": b, "duration_ms": duration_ms} for b in buttons_list],
            "gap_ms": gap_ms, "bind": True, "keep_s": keep_s}
    return call("/api/ps5/pad/press", body)


def newest_shot(after_unix):
    d = call("/api/ps5/screenshots/list?addr=" + IP)
    items = [i for i in d.get("items", []) if i.get("mtime", 0) >= after_unix
             and "/thumbnails/" not in i.get("path", "") and i.get("path", "").endswith(".jxr")]
    items.sort(key=lambda x: x.get("mtime", 0))
    return items[-1] if items else None


def thumb_for(remote):
    if "/av_contents/photo/" in remote:
        return remote.replace("/av_contents/photo/", "/av_contents/thumbnails/photo/", 1) + ".jxr"
    return None


def delete_remote(remote):
    """Delete a screenshot (and its thumbnail) from the PS5 media folder."""
    r = call("/api/ps5/fs/delete", {"addr": IP, "path": remote})
    th = thumb_for(remote)
    if th:
        call("/api/ps5/fs/delete", {"addr": IP, "path": th})
    return r


def cleanup_new_since(t0, keep=None, rounds=4):
    """Delete photos (+ thumbnails) created since t0; repeats because screenshots/list can lag behind."""
    for rnd in range(rounds):
        d = call("/api/ps5/screenshots/list?addr=" + IP)
        found = False
        for i in d.get("items", []):
            p = i.get("path", "")
            if i.get("mtime", 0) >= t0 and "/av_contents/photo/" in p and p != keep:
                delete_remote(p)
                found = True
        if not found and rnd > 0:
            break
        time.sleep(1.2)


def take_shot(name, quiet=False):
    """Press Create then Cross (with retries) to save a PS5 screenshot; fetch, decode, and DELETE it + any duplicates."""
    os.makedirs(SHOTS, exist_ok=True)
    first_t0 = int(time.time()) - 2
    for attempt in range(4):
        item = newest_shot(first_t0)
        if not item:
            r = pad(["create"], duration_ms=100)
            if r.get("ok"):
                time.sleep(2.2)
                r = pad(["cross"], duration_ms=100)
                time.sleep(0.8)
                pad(["circle"], duration_ms=150)  # CLOSE the create overlay (it stays open and eats game input!)
            if r.get("ok"):
                for _ in range(14):
                    time.sleep(0.5)
                    item = newest_shot(first_t0)
                    if item:
                        break
        if item:
            # if several new shots piled up, use the newest
            d = call("/api/ps5/screenshots/list?addr=" + IP)
            new = sorted([i for i in d.get("items", []) if i.get("mtime", 0) >= first_t0 and "/av_contents/photo/" in i.get("path", "")],
                         key=lambda x: x.get("mtime", 0))
            if new:
                item = new[-1]
            jpg = fetch_shot(name, item["path"])
            cleanup_new_since(first_t0, keep=None)  # removes duplicates created during retries
            return jpg
        time.sleep(0.8)
    cleanup_new_since(first_t0)
    print("no new screenshot appeared after 4 attempts", file=sys.stderr)
    return None


def fetch_shot(name, remote):
    os.makedirs(SHOTS, exist_ok=True)
    base = os.path.join(SHOTS, name)
    jxr = base + ".jxr"
    raw = call("/api/ps5/fs/get?addr=%s&path=%s" % (IP, remote), timeout=60)
    if not isinstance(raw, (bytes, bytearray)) or len(raw) < 1000:
        print("fs/get failed:", str(raw)[:200], file=sys.stderr)
        return None
    open(jxr, "wb").write(raw)
    delete_remote(remote)  # keep the PS5 media folder clean: remove photo + thumbnail after download
    rel_jxr = "/work/ttpc-ps5/screenshots/" + name + ".jxr"
    rel_bmp = "/work/ttpc-ps5/screenshots/" + name + ".bmp"
    cmd = [os.path.join(HERE, "sdk-build.sh"), "bash", "-lc",
           "LD_LIBRARY_PATH=/work/ttpc-ps5/packages/ps5-mod-kit/tools/jxr /work/ttpc-ps5/packages/ps5-mod-kit/tools/jxr/JxrDecApp -i %s -o %s >/dev/null 2>&1" % (rel_jxr, rel_bmp)]
    subprocess.run(cmd, capture_output=True, text=True, timeout=120)
    bmp = base + ".bmp"
    if not os.path.exists(bmp):
        print("JxrDecApp decode failed", file=sys.stderr)
        return None
    jpg = base + ".jpg"
    subprocess.run(["sips", "-s", "format", "jpeg", "-Z", "1600", bmp, "--out", jpg], capture_output=True, timeout=60)
    os.remove(bmp); os.remove(jxr)
    print("screenshot -> %s (remote %s)" % (jpg, remote))
    return jpg


def cmd_fetch(a):
    d = call("/api/ps5/screenshots/list?addr=" + IP)
    items = sorted(d.get("items", []), key=lambda x: x.get("mtime", 0))
    if not items:
        print("no screenshots")
        return 1
    jpg = fetch_shot(a.name, items[-1]["path"])
    return 0 if jpg else 1


def cmd_shot(a):
    jpg = take_shot(a.name)
    return 0 if jpg else 1


# ---------------------------------------------------------------------------------------------
# Remote Play (live frames without screenshots + RP controller input)
# ---------------------------------------------------------------------------------------------
def console_power():
    """DDP status without waking the console: {'code': 200 awake, 620 standby, ...}."""
    try:
        return call("/api/ps5/power/ddp-status?host=" + IP)
    except Exception as e:
        return {"code": -1, "error": str(e)}


def rp_session(ensure=True):
    st = call("/api/ps5/rp/session")
    if not ensure:
        return st
    if not st.get("host") or st.get("session") is None:
        # SAFETY: never start Remote Play (which can wake the PS5 / trigger HDMI-CEC input switching)
        # unless the console is already awake.
        p = console_power()
        if p.get("code") != 200:
            print("rp: console not awake (ddp code=%s) - refusing to wake/start Remote Play" % p.get("code"), file=sys.stderr)
            return {"host": None, "session": None, "playing": False, "power": p}
        call("/api/ps5/rp/start", {"host": IP, "width": 1280, "height": 720, "fps": 30, "wait_s": 40, "keep_alive_s": 600}, timeout=70)
        st = call("/api/ps5/rp/session")
    return st


def rp_frame(name, max_width=1280, fmt="jpeg"):
    """Fetch the live Remote Play frame to screenshots/rp/<name>.<fmt>. No gallery writes."""
    os.makedirs(os.path.join(SHOTS, "rp"), exist_ok=True)
    st = rp_session(True)
    if not st.get("host") or st.get("session") is None:
        print("rp: no session:", str(st)[:200], file=sys.stderr)
        return None
    url = "%s/api/ps5/rp/frame?host=%s&session=%s&max_width=%d&format=%s" % (E, IP, st["session"], max_width, fmt)
    out = os.path.join(SHOTS, "rp", "%s.%s" % (name, fmt))
    r = subprocess.run(["curl", "-s", "-m", "25", url, "-o", out, "-w", "%{http_code}"], capture_output=True, text=True, timeout=40)
    code = r.stdout.strip()
    if code != "200":
        with open(out, "rb") as f:
            print("rp_frame failed http=%s %s" % (code, f.read()[:200]), file=sys.stderr)
        try: os.remove(out)
        except OSError: pass
        return None
    return out


def rp_input(buttons=None, duration_ms=120, **kw):
    st = rp_session(True)
    if not st.get("host") or st.get("session") is None:
        return {"error": "no_session"}
    body = {"host": IP, "session": st["session"], "buttons": buttons or [], "duration_ms": duration_ms}
    body.update(kw)
    return call("/api/ps5/rp/input", body, timeout=15)


def rp_release():
    st = rp_session(False)
    if st.get("host") and st.get("session") is not None:
        return call("/api/ps5/rp/input/release", {"host": IP, "session": st["session"]}, timeout=10)
    return {"ok": True}


def cmd_state(_a):
    print("ui:", json.dumps(call("/api/ps5/ui/state?addr=" + IP)))
    p = game_proc()
    print("game:", json.dumps(p))


def cmd_launch(_a):
    print(json.dumps(call("/api/ps5/app/launch", {"addr": IP, "title_id": "PPSA14002"}, timeout=40)))


def _daemon_last_pid():
    out = subprocess.run(["curl", "-s", "-m", "6", "ftp://%s:2121/data/nexHEN/logs/daemon.txt" % IP],
                         capture_output=True, timeout=10).stdout.decode("utf-8", "replace")
    pids = []
    for line in out.splitlines():
        if "Target game detected: PPSA14002 (PID " in line:
            try:
                pids.append(int(line.split("(PID ")[1].split(")")[0]))
            except Exception:
                pass
    return pids[-1] if pids else None


def cmd_wait_pid(a):
    old = a.old if a.old is not None else _daemon_last_pid()
    t0 = time.time()
    print("waiting for new BG3 PID (old=%s)" % old)
    while time.time() - t0 < a.timeout:
        p = game_proc()
        cur = _daemon_last_pid()
        if p and cur and (old is None or cur != old):
            print("new PID %s (daemon %s)" % (p["pid"], cur))
            return 0
        time.sleep(1.5)
    print("timeout")
    return 1


def cmd_pad(a):
    if len(a.buttons) == 1:
        r = pad(a.buttons, a.dur)
    else:
        r = pad_steps([b.split("+") for b in a.buttons], a.dur, a.gap)
    print(json.dumps(r))


def cmd_hold(a):
    print(json.dumps(pad([a.button], a.ms)))


def cmd_inject(a):
    r = subprocess.run([os.path.join(HERE, "load-plugin.sh"), IP, a.path], capture_output=True, text=True, timeout=40)
    print(r.stdout.strip())
    print(r.stderr.strip(), file=sys.stderr)


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("state").set_defaults(fn=cmd_state)
    sub.add_parser("launch").set_defaults(fn=cmd_launch)
    wp = sub.add_parser("wait-pid"); wp.add_argument("--old", type=int, default=None); wp.add_argument("--timeout", type=float, default=60); wp.set_defaults(fn=cmd_wait_pid)
    pp = sub.add_parser("pad"); pp.add_argument("buttons", nargs="+"); pp.add_argument("--dur", type=int, default=120); pp.add_argument("--gap", type=int, default=180); pp.set_defaults(fn=cmd_pad)
    hp = sub.add_parser("hold"); hp.add_argument("button"); hp.add_argument("ms", nargs="?", type=int, default=120); hp.set_defaults(fn=cmd_hold)
    sp = sub.add_parser("shot"); sp.add_argument("name"); sp.set_defaults(fn=cmd_shot)
    ip = sub.add_parser("inject"); ip.add_argument("path"); ip.set_defaults(fn=cmd_inject)
    fp = sub.add_parser("fetch"); fp.add_argument("name"); fp.set_defaults(fn=cmd_fetch)
    rpf = sub.add_parser("rp-frame"); rpf.add_argument("name"); rpf.set_defaults(fn=lambda a: 0 if rp_frame(a.name) else 1)
    rpi = sub.add_parser("rp-input"); rpi.add_argument("buttons", nargs="*"); rpi.add_argument("--dur", type=int, default=150); rpi.set_defaults(fn=lambda a: print(json.dumps(rp_input(a.buttons, a.dur))))
    rps = sub.add_parser("rp-session"); rps.set_defaults(fn=lambda a: print(json.dumps(rp_session(True))[:400]))
    a = ap.parse_args()
    sys.exit(a.fn(a) or 0)


if __name__ == "__main__":
    main()
