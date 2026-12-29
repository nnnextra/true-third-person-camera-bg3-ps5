#!/usr/bin/env python3
"""TTPC-PS5 local settings UI (MCM-style web panel for the Mac side).

Serves a small web page on http://127.0.0.1:8765 that edits the plugin's live config:
  * all ttpc settings (camera, feel/controls, combat, debug) -> /data/ttpc/config.txt
  * preset switch -> /data/ttpc/active_preset.txt  (presets live in /data/ttpc/presets/*.json)
The plugin hot-reloads both files within ~1 s; no game restart needed.
Writes to the PS5 go through ./scripts/ps5.sh put (curl FTP), same as the rest of the tooling.
"""
import argparse
import html
import json
import os
import re
import subprocess
import sys
import threading
import time
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
IP = os.environ.get("TTC_PS5_IP", "192.168.1.87")
E = "http://127.0.0.1:19113"

GROUPS = [
    ("Close camera", [
        ("close_view", "Close view runtime (config channel)", "int", 0, 1, 1),
        ("close_zoom", "Close zoom value", "float", 0.5, 12, 0.05),
        ("close_fov", "Close FOV", "float", 20, 80, 0.5),
        ("combat_fov", "Combat FOV (close view)", "float", 20, 80, 0.5),
        ("close_horiz", "Close horizontal offset", "float", -1.5, 1.5, 0.01),
        ("close_vert", "Close vertical offset", "float", -0.5, 1.6, 0.01),
        ("close_crouch_offset", "Crouch vertical offset", "float", -0.6, 0.2, 0.01),
        ("running_fov_increase", "Running FOV increase", "float", -10, 20, 0.1),
        ("running_zoom_increase", "Running zoom increase", "float", -2, 2, 0.01),
        ("running_horiz_increase", "Running horizontal increase", "float", -1, 1, 0.01),
        ("running_vert_increase", "Running vertical increase", "float", -1, 1, 0.01),
        ("running_interp_speed", "Running interp speed", "float", 0.5, 12, 0.1),
    ]),
    ("Far / selector / combat", [
        ("far_zoom", "Far zoom value", "float", 2, 20, 0.1),
        ("far_fov", "Far FOV", "float", 30, 90, 0.5),
        ("selector_close_value", "Selector close value (combat/FTB)", "float", 1, 12, 0.1),
        ("cast_min_zoom", "Cast min zoom (selector in exploration)", "float", 1, 12, 0.1),
        ("combat_action_fov", "Combat action FOV", "float", 20, 90, 0.5),
        ("combat_action_zoom", "Combat action zoom", "float", 1, 12, 0.1),
        ("immersive_mode", "Immersive mode (combat keeps close view)", "int", 0, 1, 1),
        ("vanilla_far_camera", "Vanilla far camera (far view untouched)", "int", 0, 1, 1),
    ]),
    ("Controls / feel (clunky-controller tuning)", [
        ("controller_cam_rot_mult", "Controller camera rotation mult", "float", 0.2, 5, 0.05),
        ("controller_pitch_mult", "Controller pitch mult (triggers/stick)", "float", 0.05, 2, 0.05),
        ("pitch_deadzone", "Pitch deadzone", "float", 0, 0.6, 0.01),
        ("pitch_transition_speed", "Pitch transition speed (close/far target)", "float", 0.5, 12, 0.1),
        ("pitch_center_deg", "Close view pitch target (deg)", "float", -30, 60, 0.5),
        ("pitch_far_deg", "Far view pitch target (deg)", "float", -30, 85, 0.5),
        ("trigger_pitch", "L2/R2 triggers adjust pitch (remap from zoom)", "int", 0, 1, 1),
        ("invert_pitch", "Invert pitch", "int", 0, 1, 1),
        ("pitch_unlock", "Unlock pitch in exploration", "int", 0, 1, 1),
        ("toggle_hold_ms", "Square/Triangle hold time (ms)", "int", 50, 1000, 10),
        ("one_euro_min_cutoff", "Position lock: One-Euro min cutoff", "float", 0.2, 10, 0.1),
        ("one_euro_beta", "Position lock: One-Euro beta", "float", 0, 2, 0.05),
        ("one_euro_d_cutoff", "Position lock: One-Euro d cutoff", "float", 0.1, 10, 0.1),
        ("position_lock", "Position lock (close view follows character)", "int", 0, 1, 1),
        ("zoom_lock", "Zoom lock (close view zoom suppressed)", "int", 0, 1, 1),
        ("controller_zoom_mult", "Controller zoom mult (L3+L2/R2 far zoom)", "float", 0.1, 2, 0.05),
        ("far_zoom_rate", "Far zoom rate (L3+L2/R2)", "float", 1, 30, 0.5),
    ]),
    ("Character / extras", [
        ("char_probe", "Character probes (0 off, 1 on, 2 verbose)", "int", 0, 2, 1),
        ("persist_close_view", "Persist close view state", "int", 0, 1, 1),
        ("close_transition_s", "Close-view transition timer (s)", "float", 0, 5, 0.1),
        ("char_switch_duration", "Character switch glide (s)", "float", 0, 3, 0.05),
        ("ftb_active", "FTB active (state.json fallback)", "int", 0, 1, 1),
        ("beast_form", "Beast/wildshape form", "int", 0, 1, 1),
        ("elemental_form", "Elemental form", "int", 0, 1, 1),
        ("unstable_bounds", "Unstable bounds status", "int", 0, 1, 1),
        ("beast_zoom_push", "Beast zoom push override (-1 auto)", "float", -1, 6, 0.1),
        ("beast_vert_push", "Beast vertical push override (-1 auto)", "float", -1, 2, 0.05),
        ("planar_active", "Planar ally active", "int", 0, 1, 1),
        ("planar_zoom_push", "Planar zoom push", "float", -3, 6, 0.1),
        ("planar_vert_push", "Planar vertical push", "float", -1, 1, 0.01),
        ("planar_horiz_push", "Planar horizontal push", "float", -1, 1, 0.01),
        ("planar_elevate_on_fly", "Planar elevate on fly", "int", 0, 1, 1),
    ]),
    ("Diagnostics", [
        ("log_period", "Status log period (calls, 0=off)", "int", 0, 600, 10),
        ("action_probe", "Action/inputController probe logs", "int", 0, 2, 1),
        ("debug_speed_mps", "Debug speed override (m/s, 0 off)", "float", 0, 30, 0.5),
        ("debug_glide_interval", "Force glide every N s (0 off)", "float", 0, 10, 0.5),
        ("debug_native_player_id", "Pretend native player id (slot test, 0 off)", "int", 0, 8, 1),
        ("fps_overlay", "FPS readout (web panel / tv toast)", "int", 0, 1, 1),
        ("frame_log", "Frame pacing CSV log (/data/ttpc/frames.csv)", "int", 0, 1, 1),
    ]),
]
KNOWN_KEYS = [k for _, items in GROUPS for (k, *_r) in items]


def _curl(args, timeout=10):
    return subprocess.run(["curl", "-s", "-m", str(timeout)] + args, capture_output=True, timeout=timeout + 5)


def fetch_text(path):
    r = _curl(["ftp://%s:2121/%s" % (IP, path)])
    out = r.stdout.decode("utf-8", "replace")
    return out if out else ""


def put_text(local_path, remote_path):
    r = subprocess.run([os.path.join(HERE, "ps5.sh"), "put", IP, local_path, remote_path],
                       capture_output=True, text=True)
    return r.returncode == 0


def remote_log_tail(n=40):
    out = fetch_text("data/ttpc/ttpc.log")
    return "\n".join(out.splitlines()[-n:])


def fetch_fps():
    txt = fetch_text("data/ttpc/fps.txt").strip()
    out = {"raw": txt}
    m = re.search(r"fps=([0-9.]+) ms=([0-9.]+) max=([0-9.]+) hist=([0-9,]+) pre_us=([0-9.]+) upd_us=([0-9.]+) post_us=([0-9.]+) calls=(\d+)", txt)
    if m:
        out.update({"fps": float(m.group(1)), "ms": float(m.group(2)), "max": float(m.group(3)),
                    "hist": [int(x) for x in m.group(4).split(",")],
                    "pre_us": float(m.group(5)), "upd_us": float(m.group(6)), "post_us": float(m.group(7)),
                    "calls": int(m.group(8))})
    return out


MENU_ITEM_NAMES = [
    "Close view", "Close zoom", "Far zoom", "Close FOV", "Combat FOV",
    "Horiz offset", "Vert offset", "Position lock", "Zoom lock", "Pitch unlock",
    "Invert pitch", "Horiz flip", "Pitch center", "Pitch far", "Pitch sensitivity",
    "Yaw sensitivity", "Preset", "FPS overlay",
]
MENU_CFG_KEYS = [
    ("close_view", "bool"), ("close_zoom", "num"), ("far_zoom", "num"), ("close_fov", "num"),
    ("combat_fov", "num"), ("close_horiz", "num"), ("close_vert", "num"), ("position_lock", "bool"),
    ("zoom_lock", "bool"), ("pitch_unlock", "bool"), ("invert_pitch", "bool"), ("horiz_flip", "bool"),
    ("pitch_center_deg", "num"), ("pitch_far_deg", "num"), ("controller_pitch_mult", "num"),
    ("controller_cam_rot_mult", "num"), ("__preset__", "str"), ("fps_overlay", "bool"),
]


def parse_menu():
    """Mirror the controller fallback menu state.
    v0.26+: plugin writes /data/ttpc/menu.txt directly. v0.25: reconstruct from ttpc.log menu lines."""
    mtxt = fetch_text("data/ttpc/menu.txt")
    if "active=" in mtxt:
        d = {}
        for line in mtxt.splitlines():
            if "=" in line:
                k, v = line.split("=", 1)
                d[k.strip()] = v.strip()
        items = []
        for part in d.get("items", "").split("|"):
            if "=" in part:
                nm, val = part.rsplit("=", 1)
                items.append({"name": nm, "value": val})
        sel = int(d.get("sel", "0") or 0)
        return {"active": d.get("active", "0") == "1", "sel": sel, "count": int(d.get("count", len(items)) or len(items)),
                "item": d.get("item", ""), "value": d.get("value", ""), "items": items, "source": "menu.txt"}
    log = fetch_text("data/ttpc/ttpc.log")
    i = log.rfind("=== TTPC-PS5 v")
    seg = log[i:] if i >= 0 else log
    active = False
    sel = 0
    count = len(MENU_ITEM_NAMES)
    item = ""
    value = ""
    for line in seg.splitlines():
        if "menu: open" in line:
            active = True
            sel = 0
        elif "menu: close" in line or "menu: settings saved" in line:
            active = False
        elif "toast[kernel]:" in line and "TTPC menu " in line:
            m = re.search(r"msg='TTPC (.*?) - TTPC menu (\d+)/(\d+)", line)
            if m:
                body = m.group(1)
                if ": " in body:
                    lab, val = body.rsplit(": ", 1)
                else:
                    lab, val = body, ""
                if lab != "Menu open" and lab != "Menu closed":
                    active = True
                    item = lab
                    value = val
                    sel = int(m.group(2)) - 1
                    count = int(m.group(3))
    cfg, _ = fetch_config()
    preset = fetch_text("data/ttpc/active_preset.txt").strip() or "default"
    items = []
    for idx, (nm, (key, typ)) in enumerate(zip(MENU_ITEM_NAMES[:count], MENU_CFG_KEYS)):
        if typ == "bool":
            v = "ON" if cfg.get(key, "0") not in ("", "0", "0.0") else "OFF"
        elif typ == "str":
            v = preset
        else:
            v = cfg.get(key, "")
        if idx == sel and item:
            v = value
        items.append({"name": nm, "value": v})
    return {"active": active, "sel": sel, "count": count, "item": item or (MENU_ITEM_NAMES[sel] if sel < len(MENU_ITEM_NAMES) else ""),
            "value": value, "items": items}


def last_reload_line():
    log = fetch_text("data/ttpc/ttpc.log")
    ls = [l for l in log.splitlines() if "settings reloaded" in l]
    return ls[-1] if ls else ""


def fetch_config():
    txt = fetch_text("data/ttpc/config.txt")
    cfg = {}
    for line in txt.splitlines():
        line = line.strip()
        if not line or line.startswith("#") or "=" not in line:
            continue
        k, v = line.split("=", 1)
        cfg[k.strip()] = v.strip()
    return cfg, txt


def list_presets():
    txt = fetch_text("data/ttpc/presets/")
    names = []
    for line in txt.splitlines():
        m = re.search(r"\s(\S+\.json)\s*$", line)
        if m:
            names.append(m.group(1)[:-5])
    return sorted(names)


def write_config(values):
    cfg, _ = fetch_config()
    for k, v in values.items():
        if k not in KNOWN_KEYS:
            continue
        typ = next(t for _, items in GROUPS for (kk, _l, t, *_r) in items if kk == k)
        try:
            if typ == "int":
                cfg[k] = str(int(float(v)))
            else:
                cfg[k] = ("%g" % float(v))
        except Exception:
            continue
    lines = ["%s=%s" % (k, cfg[k]) for k in KNOWN_KEYS if k in cfg]
    tmp = "/tmp/_ttpc_ui_config.txt"
    with open(tmp, "w") as f:
        f.write("\n".join(lines) + "\n")
    ok = put_text(tmp, "/data/ttpc/config.txt")
    time.sleep(1.3)
    return {"ok": ok, "config": cfg, "reload": last_reload_line()}


def write_preset(name):
    name = re.sub(r"[^A-Za-z0-9_ -]", "", name or "").strip()
    if not name:
        return {"ok": False, "error": "bad name"}
    tmp = "/tmp/_ttpc_ui_preset.txt"
    with open(tmp, "w") as f:
        f.write(name + "\n")
    ok = put_text(tmp, "/data/ttpc/active_preset.txt")
    time.sleep(1.4)
    return {"ok": ok, "preset": name, "reload": last_reload_line()}

# ---- MCM settings.json channel (same declarative rows as the ShellUI overlay, packages/shellui-mod-menu/overlay/rows.json) ----
MCM_ROWS_PATH = os.path.join(ROOT, "packages", "shellui-mod-menu", "overlay", "rows.json")


def mcm_spec():
    try:
        with open(MCM_ROWS_PATH) as f:
            return json.load(f)
    except Exception:
        return {"rows": []}


def mcm_rows():
    return mcm_spec().get("rows", [])


def fetch_settings():
    txt = fetch_text("data/ttpc/settings.json").strip()
    if not txt:
        return {}
    try:
        d = json.loads(txt)
        return d if isinstance(d, dict) else {}
    except Exception:
        return {}


def mcm_state():
    st = fetch_settings()
    vals = {}
    for r in mcm_rows():
        k = r.get("key")
        if not k:
            continue
        vals[k] = st.get(k, r.get("default"))
    return {"settings": st, "values": vals, "rows": mcm_rows(),
            "presets": list_presets(), "active_preset": fetch_text("data/ttpc/active_preset.txt").strip(),
            "reload": last_reload_line()}


def write_settings_file(st):
    tmp = "/tmp/_ttpc_ui_settings.json"
    with open(tmp, "w") as f:
        json.dump(st, f, indent=1)
    ok = put_text(tmp, "/data/ttpc/settings.json")
    time.sleep(1.3)
    return ok


def write_mcm(values):
    st = fetch_settings()
    bykey = {r.get("key"): r for r in mcm_rows() if r.get("key")}
    for k, v in (values or {}).items():
        r = bykey.get(k)
        if not r:
            continue
        if r.get("type") == "toggle":
            if isinstance(v, bool):
                st[k] = v
            else:
                try:
                    st[k] = int(float(v)) != 0
                except Exception:
                    pass
        else:
            try:
                fv = float(v)
                mn = float(r.get("min", -1e9)); mx = float(r.get("max", 1e9)); step = float(r.get("step", 0.05))
                if step > 0:
                    fv = mn + round((fv - mn) / step) * step
                fv = max(mn, min(mx, fv))
                if r.get("type") == "int":
                    fv = int(round(fv))
                st[k] = fv
            except Exception:
                pass
    ok = write_settings_file(st)
    tmp2 = "/tmp/_ttpc_ui_ap.txt"
    with open(tmp2, "w") as f:
        f.write("default")
    put_text(tmp2, "/data/ttpc/active_preset.txt")  # label reset: settings.json is the live source now
    time.sleep(1.2)
    return {"ok": ok, "settings": st, "reload": last_reload_line()}


def apply_mcm_preset(name):
    name = re.sub(r"[^A-Za-z0-9_ -]", "", name or "").strip()
    if not name or name == "default":
        return {"ok": False, "error": "bad preset"}
    raw = fetch_text("data/ttpc/presets/%s.json" % name)
    try:
        pr = json.loads(raw).get("preset", {})
    except Exception:
        pr = {}
    if not pr:
        return {"ok": False, "error": "preset unreadable"}
    st = fetch_settings()
    st.update(pr)
    ok = write_settings_file(st)
    tmp = "/tmp/_ttpc_ui_ap.txt"
    with open(tmp, "w") as f:
        f.write(name)
    put_text(tmp, "/data/ttpc/active_preset.txt")
    time.sleep(1.2)
    return {"ok": ok, "preset": name, "settings": st, "reload": last_reload_line()}


PAGE = """<!doctype html><html><head><meta charset="utf-8"><title>TTPC-PS5 settings</title>
<style>
body{font-family:-apple-system,Helvetica,Arial,sans-serif;background:#14161a;color:#e6e6e6;margin:0;padding:18px 24px 80px}
h1{font-size:20px;margin:0 0 4px} .sub{color:#98a2b3;font-size:12px;margin-bottom:14px}
fieldset{border:1px solid #2c313a;border-radius:10px;margin:0 0 14px;padding:10px 14px 12px}
legend{font-weight:600;color:#9fd0ff;padding:0 6px}
.row{display:flex;align-items:center;gap:10px;padding:3px 0}
.row label{flex:1;font-size:13px}
.row input[type=number]{width:88px;background:#0d0f12;color:#e6e6e6;border:1px solid #333a45;border-radius:6px;padding:3px 6px}
.row input[type=checkbox]{width:18px;height:18px}
.bar{position:fixed;left:0;right:0;bottom:0;background:#1b1f26;border-top:1px solid #2c313a;padding:10px 24px;display:flex;gap:14px;align-items:center}
button{background:#2563eb;color:#fff;border:0;border-radius:8px;padding:8px 14px;font-weight:600;cursor:pointer}
button.sec{background:#333a45}
#msg{font-size:12px;color:#9be29b;white-space:pre-wrap;flex:1}
select{background:#0d0f12;color:#e6e6e6;border:1px solid #333a45;border-radius:6px;padding:6px}
</style></head><body>
<h1>True Third-Person Camera — PS5 live settings</h1>
<div class="sub">Writes /data/ttpc/config.txt &amp; active_preset.txt on the PS5 through FTP. Plugin reloads within ~1 s (hot reload). Presets = /data/ttpc/presets/&lt;name&gt;.json (MCM schema).</div>
<div id="fpsbar" style="margin:10px 0;padding:10px 14px;background:#0f1623;border:1px solid #1e2a3d;border-radius:8px;font-family:ui-monospace,Menlo,monospace;font-size:14px;color:#dde3ef">
  <span style="font-size:22px;font-weight:700;color:#22c55e" id="fpsval">--</span>
  <span id="fpsdetail" style="color:#8a98b0;margin-left:12px">waiting for /data/ttpc/fps.txt (plugin v0.23+, enter gameplay)…</span>
</div>
<div id="menubar" style="margin:10px 0;padding:10px 14px;background:#17110a;border:1px solid #3d2a12;border-radius:8px;font-family:ui-monospace,Menlo,monospace;font-size:13px;color:#f3e2c4">
  <div style="display:flex;align-items:center;gap:14px;flex-wrap:wrap">
    <span style="font-weight:700;color:#f59e0b">FALLBACK MENU</span>
    <span id="menustate" style="color:#a8998a">reading…</span>
    <span id="menubig" style="font-size:17px;font-weight:700;color:#fde68a"></span>
    <span style="color:#7c7062;font-size:11px">hold L3 + D-pad Up 0.6s = open/close · D-pad up/down = select · left/right = adjust · Circle = close</span>
  </div>
  <div id="menulist" style="display:grid;grid-template-columns:repeat(3,minmax(220px,1fr));gap:2px 18px;margin-top:8px"></div>
</div>
<script>
async function pollFps(){
  try {
    const r = await fetch('/api/fps'); const d = await r.json();
    if (d.fps !== undefined) {
      document.getElementById('fpsval').textContent = d.fps.toFixed(1) + ' fps';
      const h = d.hist || [];
      document.getElementById('fpsdetail').textContent =
        'mean ' + d.ms.toFixed(2) + ' ms | max ' + d.max.toFixed(1) + ' ms | hist <14:' + (h[0]||0) + ' <19:' + (h[1]||0) +
        ' <25:' + (h[2]||0) + ' <34:' + (h[3]||0) + ' >=34:' + (h[4]||0) +
        ' | plugin cost us: pre ' + d.pre_us.toFixed(0) + ' / upd ' + d.upd_us.toFixed(0) + ' / post ' + d.post_us.toFixed(0);
    } else {
      document.getElementById('fpsdetail').textContent = 'no fps.txt yet (' + (d.raw || 'empty') + ')';
    }
  } catch(e) { document.getElementById('fpsdetail').textContent = 'fps poll error: ' + e; }
}
pollFps(); setInterval(pollFps, 1000);
async function pollMenu(){
  try {
    const r = await fetch('/api/menu'); const d = await r.json();
    const st = document.getElementById('menustate');
    const big = document.getElementById('menubig');
    const list = document.getElementById('menulist');
    if (d.active) {
      st.textContent = 'OPEN  item ' + (d.sel + 1) + '/' + d.count;
      st.style.color = '#f59e0b';
      big.textContent = (d.item || '') + ': ' + (d.value || '');
    } else {
      st.textContent = 'closed';
      st.style.color = '#a8998a';
      big.textContent = '';
    }
    list.innerHTML = (d.items || []).map((it, i) =>
      '<div style="padding:1px 6px;border-radius:4px;' + (d.active && i === d.sel ? 'background:#f59e0b;color:#17110a;font-weight:700' : 'color:#d6c7ae') + '">' +
      (i + 1) + '. ' + it.name + ' = ' + it.value + '</div>').join('');
  } catch(e) { document.getElementById('menustate').textContent = 'menu poll error: ' + e; }
}
pollMenu(); setInterval(pollMenu, 500);
</script>
<form id="f">__GROUPS__</form>
<div class="bar">
  <button id="save">Apply (config.txt)</button>
  <button class="sec" id="reload" type="button">Reload from PS5</button>
  <select id="preset">__PRESETS__</select>
  <button class="sec" id="usepreset" type="button">Switch preset</button>
  <span id="msg"></span>
</div>
<script>
async function post(url, body){
  const r = await fetch(url, {method:'POST', headers:{'Content-Type':'application/json'}, body: JSON.stringify(body||{})});
  return await r.json();
}
function show(res){ document.getElementById('msg').textContent = res.error ? ('error: '+res.error) : (res.ok ? ('ok  |  '+(res.reload||'(no reload log yet)')) : 'upload failed'); }
document.getElementById('save').onclick = async (e) => {
  e.preventDefault();
  const vals = {};
  for (const el of document.querySelectorAll('[data-key]')) {
    vals[el.dataset.key] = (el.type === 'checkbox') ? (el.checked ? 1 : 0) : el.value;
  }
  show(await post('/api/save', {values: vals}));
};
document.getElementById('reload').onclick = async () => {
  document.getElementById('msg').textContent = 'loading...';
  const r = await fetch('/api/state'); const d = await r.json();
  for (const el of document.querySelectorAll('[data-key]')) {
    if (!(el.dataset.key in d.config)) continue;
    if (el.type === 'checkbox') el.checked = (parseInt(d.config[el.dataset.key]) !== 0);
    else el.value = d.config[el.dataset.key];
  }
  const sel = document.getElementById('preset');
  for (const o of sel.options) if (o.value === (d.active_preset||'').trim()) sel.value = o.value;
  document.getElementById('msg').textContent = 'loaded from PS5';
};
document.getElementById('usepreset').onclick = async () => {
  show(await post('/api/preset', {name: document.getElementById('preset').value}));
};
document.getElementById('mcmsave').onclick = async () => {
  const vals = {};
  for (const el of document.querySelectorAll('[data-mcmkey]')) {
    vals[el.dataset.mcmkey] = (el.type === 'checkbox') ? (el.checked ? 1 : 0) : el.value;
  }
  const r = await post('/api/mcm_save', {values: vals});
  document.getElementById('mcmmsg').textContent = r.error ? ('error: ' + r.error) : (r.ok ? ('ok | ' + (r.reload || '(no reload log yet)')) : 'upload failed');
};
document.getElementById('mcmpresetapply').onclick = async () => {
  const r = await post('/api/mcm_preset', {name: document.getElementById('mcmpreset').value});
  document.getElementById('mcmmsg').textContent = r.error ? ('error: ' + r.error) : (r.ok ? ('ok | ' + (r.reload || '(no reload log yet)')) : 'upload failed');
  if (r.settings) {
    for (const el of document.querySelectorAll('[data-mcmkey]')) {
      if (!(el.dataset.mcmkey in r.settings)) continue;
      if (el.type === 'checkbox') el.checked = !!r.settings[el.dataset.mcmkey];
      else el.value = r.settings[el.dataset.mcmkey];
    }
  }
};
</script></body></html>"""


def render_page():
    cfg, _ = fetch_config()
    parts = []
    for gname, items in GROUPS:
        rows = []
        for (key, label, typ, lo, hi, step) in items:
            val = cfg.get(key, "")
            if typ == "int" and hi - lo == 1:
                chk = " checked" if val not in ("", "0") and val != "0.0" else ""
                rows.append('<div class="row"><label>%s <small style="color:#667">(%s)</small></label>'
                            '<input type="checkbox" data-key="%s"%s></div>' % (html.escape(label), key, key, chk))
            else:
                rows.append('<div class="row"><label>%s <small style="color:#667">(%s)</small></label>'
                            '<input type="number" data-key="%s" step="%s" min="%s" max="%s" value="%s"></div>'
                            % (html.escape(label), key, key, step, lo, hi, html.escape(val)))
        parts.append('<fieldset><legend>%s</legend>%s</fieldset>' % (html.escape(gname), "".join(rows)))
    # MCM settings.json channel (same rows as the ShellUI overlay)
    st = fetch_settings()
    mrows = []
    for r in mcm_rows():
        typ = r.get("type")
        if typ == "preset":
            continue
        k = r.get("key", "")
        val = st.get(k, r.get("default"))
        if typ == "toggle":
            chk = " checked" if bool(val) else ""
            mrows.append('<div class="row"><label>%s <small style="color:#667">(%s)</small></label>'
                         '<input type="checkbox" data-mcmkey="%s"%s></div>' % (html.escape(r.get("label", k)), html.escape(k), html.escape(k), chk))
        else:
            mrows.append('<div class="row"><label>%s <small style="color:#667">(%s)</small></label>'
                         '<input type="number" data-mcmkey="%s" step="%s" min="%s" max="%s" value="%s"></div>'
                         % (html.escape(r.get("label", k)), html.escape(k), html.escape(k), r.get("step", 0.05), r.get("min", ""), r.get("max", ""), html.escape(str(val))))
    mcm_html = ('<fieldset><legend>MCM settings.json (overlay rows, same keys as PC MCM)</legend>%s</fieldset>'
                '<div style="margin:0 0 18px;padding:10px 14px;background:#101820;border:1px solid #22303f;border-radius:8px;display:flex;gap:12px;align-items:center;flex-wrap:wrap">'
                '<button id="mcmsave" type="button">Apply (settings.json)</button>'
                '<select id="mcmpreset">__MCMPRESETS__</select>'
                '<button class="sec" id="mcmpresetapply" type="button">Apply preset (MCM)</button>'
                '<span id="mcmmsg" style="font-size:12px;color:#9be29b"></span></div>' % "".join(mrows))
    presets = ["default"] + list_presets()
    active = fetch_text("data/ttpc/active_preset.txt").strip() or "default"
    opts = "".join('<option value="%s"%s>%s</option>' % (html.escape(p), " selected" if p == active else "", html.escape(p))
                   for p in presets)
    mopts = "".join('<option value="%s">%s</option>' % (html.escape(p), html.escape(p)) for p in list_presets())
    mcm_html = mcm_html.replace("__MCMPRESETS__", mopts)
    return PAGE.replace("__GROUPS__", mcm_html + "".join(parts)).replace("__PRESETS__", opts)


class Handler(BaseHTTPRequestHandler):
    def log_message(self, fmt, *args):
        sys.stderr.write("[ui] " + (fmt % args) + "\n")

    def _send(self, code, body, ctype="application/json"):
        data = body.encode() if isinstance(body, str) else body
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        if self.path == "/" or self.path.startswith("/index"):
            self._send(200, render_page(), "text/html; charset=utf-8")
        elif self.path == "/api/state":
            cfg, _ = fetch_config()
            self._send(200, json.dumps({"config": cfg, "presets": list_presets(),
                                        "active_preset": fetch_text("data/ttpc/active_preset.txt").strip(),
                                        "reload": last_reload_line()}))
        elif self.path == "/api/log":
            self._send(200, remote_log_tail(80), "text/plain; charset=utf-8")
        elif self.path == "/api/fps":
            self._send(200, json.dumps(fetch_fps()))
        elif self.path == "/api/menu":
            self._send(200, json.dumps(parse_menu()))
        elif self.path == "/api/mcm_state":
            self._send(200, json.dumps(mcm_state()))
        else:
            self._send(404, json.dumps({"error": "not found"}))

    def do_POST(self):
        try:
            n = int(self.headers.get("Content-Length", "0"))
            body = json.loads(self.rfile.read(n).decode() if n else "{}")
        except Exception:
            body = {}
        if self.path == "/api/save":
            self._send(200, json.dumps(write_config(body.get("values", {}))))
        elif self.path == "/api/preset":
            self._send(200, json.dumps(write_preset(body.get("name", "default"))))
        elif self.path == "/api/mcm_save":
            self._send(200, json.dumps(write_mcm(body.get("values", {}))))
        elif self.path == "/api/mcm_preset":
            self._send(200, json.dumps(apply_mcm_preset(body.get("name", ""))))
        else:
            self._send(404, json.dumps({"error": "not found"}))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=8765)
    ap.add_argument("--no-serve", action="store_true")
    a = ap.parse_args()
    if a.no_serve:
        print(json.dumps({"presets": list_presets(), "reload": last_reload_line()}))
        return
    srv = ThreadingHTTPServer(("127.0.0.1", a.port), Handler)
    print("TTPC settings UI: http://127.0.0.1:%d" % a.port, flush=True)
    srv.serve_forever()


if __name__ == "__main__":
    main()
