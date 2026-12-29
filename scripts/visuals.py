#!/usr/bin/env python3
"""Visual capture + processing helpers for ttpс-ps5 screenshots/videos.

  visuals.py rawshot <name>            take a PS5 gallery screenshot (Create -> Cross), fetch the JXR,
                                       decode via JxrDecApp, tone-map HDR10 -> SDR, save PNG + preview.
  visuals.py ingest-jxr <name> <jxr>   process an already-downloaded JXR file (place it in screenshots/raw/).
  visuals.py frame <name>              grab one Remote Play frame (720p, already tone-mapped).
  visuals.py menu <name>               grab one overlay/menu Remote Play frame (kept separate from gameplay).

Tone mapping: PS5 screenshots are 10-bit PQ / BT.2020. JxrDecApp writes a 32bpp bitfields BMP (10:10:10:2;
R = bits 20-29, G = bits 10-19, B = bits 0-9). We decode PQ -> linear nits, BT.2020 -> BT.709,
Reinhard-compress with an exposure tuned to look like the console's SDR output, then add a mild
saturation/contrast polish. The results are the source PNGs used by scripts/build_visuals.py.
"""
import os
import struct
import subprocess
import sys
import time

import numpy as np
from PIL import Image, ImageEnhance

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import ps5ctl as c

SRC = os.path.join(ROOT, "screenshots", "visuals_src")
RAW = os.path.join(ROOT, "screenshots", "raw")
os.makedirs(SRC, exist_ok=True)
os.makedirs(RAW, exist_ok=True)

EXPOSURE = 1.0 / 110.0   # tune so median lands ~ mid grey; PS5 HDR peaks ~300-1000 nits
SAT = 1.18
CONTRAST = 1.06


def pq_eotf(v):
    m1 = 0.1593017578125
    m2 = 78.84375
    c1 = 0.8359375
    c2 = 18.8515625
    c3 = 18.6875
    v = np.clip(v, 0.0, 1.0).astype(np.float32)
    vp = np.power(v, 1.0 / m2)
    num = np.maximum(vp - c1, 0.0)
    den = np.maximum(c2 - c3 * vp, 1e-6)
    return np.power(num / den, 1.0 / m1) * 10000.0


def srgb_encode(x):
    x = np.clip(x, 0.0, 1.0)
    return np.where(x <= 0.0031308, x * 12.92, 1.055 * np.power(x, 1.0 / 2.4) - 0.055)


M_2020_TO_709 = np.array([[1.6605, -0.5876, -0.0728],
                          [-0.1246, 1.1329, -0.0083],
                          [-0.0182, -0.1006, 1.1187]], dtype=np.float32)


def load_ps5_bmp(path):
    b = open(path, "rb").read()
    off = struct.unpack_from("<I", b, 10)[0]
    w, h = struct.unpack_from("<ii", b, 18)
    bpp, comp = struct.unpack_from("<HI", b, 28)
    if bpp != 32 or comp != 3:
        raise SystemExit("unexpected BMP layout %dx%d bpp=%d comp=%d" % (w, h, bpp, comp))
    px = np.frombuffer(b, dtype="<u4", count=w * h, offset=off).reshape(h, w)[::-1]  # bottom-up -> top-down
    R = ((px >> 20) & 0x3FF).astype(np.float32) / 1023.0
    G = ((px >> 10) & 0x3FF).astype(np.float32) / 1023.0
    B = (px & 0x3FF).astype(np.float32) / 1023.0
    return np.stack([R, G, B], -1)


def tonemap(rgb_pq, exposure=EXPOSURE, sat=SAT, contrast=CONTRAST):
    lin = np.nan_to_num(pq_eotf(rgb_pq), nan=0.0, posinf=0.0, neginf=0.0)
    with np.errstate(over="ignore", invalid="ignore", divide="ignore"):
        lin709 = np.clip(lin, 0.0, 2000.0) @ M_2020_TO_709.T
    lin709 = np.clip(np.nan_to_num(lin709, nan=0.0), 0.0, None)
    x = lin709 * exposure
    y = x / (1.0 + x)
    rgb = srgb_encode(y)
    im = Image.fromarray((rgb * 255.0 + 0.5).clip(0, 255).astype(np.uint8))
    im = ImageEnhance.Color(im).enhance(sat)
    im = ImageEnhance.Contrast(im).enhance(contrast)
    return im


def decode_jxr(name, jxr_path):
    """Decode a JXR from screenshots/raw/ to a 10-bit BMP via JxrDecApp (inside the SDK container) and tone-map it."""
    base = os.path.basename(jxr_path)
    if os.path.dirname(os.path.abspath(jxr_path)) != RAW:
        raise SystemExit("copy the .jxr into screenshots/raw/ first")
    bmp_abs = os.path.join(RAW, name + ".bmp")
    cmd = ("LD_LIBRARY_PATH=/work/ttpc-ps5/packages/ps5-mod-kit/tools/jxr "
           "/work/ttpc-ps5/packages/ps5-mod-kit/tools/jxr/JxrDecApp "
           "-i /work/ttpc-ps5/screenshots/raw/%s -o /work/ttpc-ps5/screenshots/raw/%s.bmp" % (base, name))
    r = subprocess.run([os.path.join(HERE, "sdk-build.sh"), "bash", "-lc", cmd],
                       capture_output=True, text=True, timeout=120)
    if not os.path.exists(bmp_abs):
        raise SystemExit("JxrDecApp failed: %s %s" % (r.stdout[-200:], r.stderr[-200:]))
    arr = load_ps5_bmp(bmp_abs)
    im = tonemap(arr)
    out_png = os.path.join(SRC, name + ".png")
    im.save(out_png)
    im.resize((1280, 720), Image.LANCZOS).save(os.path.join(SRC, name + "_preview.jpg"), quality=90)
    return out_png


def take_raw_shot(name):
    """Press Create -> Cross -> Circle on the console, download the newest gallery JXR, remove it from the gallery."""
    t0 = int(time.time()) - 1
    c.pad(["create"], 100)
    time.sleep(2.0)
    r = c.pad(["cross"], 100)
    time.sleep(0.9)
    c.pad(["circle"], 150)
    if not r.get("ok"):
        raise SystemExit("could not press Cross on the console pad")
    item = None
    for _ in range(16):
        time.sleep(0.5)
        item = c.newest_shot(t0)
        if item:
            break
    if not item:
        raise SystemExit("no screenshot appeared on the console")
    raw = c.call("/api/ps5/fs/get?addr=%s&path=%s" % (c.IP, item["path"]), timeout=60)
    jxr = os.path.join(RAW, name + ".jxr")
    open(jxr, "wb").write(raw)
    c.delete_remote(item["path"])
    print("saved", jxr, len(raw), "bytes")
    return jxr


if __name__ == "__main__":
    cmd = sys.argv[1] if len(sys.argv) > 1 else ""
    if cmd == "rawshot" and len(sys.argv) > 2:
        name = sys.argv[2]
        jxr = take_raw_shot(name)
        print("tonemapped:", decode_jxr(name, jxr))
    elif cmd == "ingest-jxr" and len(sys.argv) > 3:
        print("tonemapped:", decode_jxr(sys.argv[2], sys.argv[3]))
    elif cmd in ("frame", "menu") and len(sys.argv) > 2:
        print(c.rp_frame(sys.argv[2]))
    else:
        raise SystemExit(__doc__)
