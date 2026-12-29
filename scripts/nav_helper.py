#!/usr/bin/env python3
"""Helpers for live RP navigation: move/capture frame + minimap crop + coordinate readout."""
import sys, time, subprocess
sys.path.insert(0, 'scripts')
import ps5ctl as c
from PIL import Image

def snap(name, crop_map=True):
    p = c.rp_frame(name)
    if not p: return None
    if crop_map:
        im = Image.open(p)
        crop = im.crop((1030, 0, 1280, 290)).resize((750, 870), Image.LANCZOS)
        crop.save(p.replace('.jpeg', '_map.png'))
    return p

def move(left=None, right=None, ms=600, l2=None, r2=None, buttons=None, wait=0.5):
    kw = {}
    if left is not None: kw['left'] = left
    if right is not None: kw['right'] = right
    if l2 is not None: kw['l2'] = l2
    if r2 is not None: kw['r2'] = r2
    r = c.rp_input(buttons or [], ms, **kw)
    time.sleep(wait)
    return r

def coord():
    out = subprocess.run(["curl","-s","-m","10","ftp://%s:2121/data/ttpc/ttpc.log" % c.IP],capture_output=True,text=True).stdout
    i = out.rfind("=== TTPC-PS5 v0.12 start")
    if i < 0: i = out.rfind("=== TTPC-PS5 v0.11 start")
    ls = [l for l in out[i:].splitlines() if "status #" in l]
    if not ls: return "no status"
    s = ls[-1]
    a = s.find("root=("); b = s.find(") droot", a)
    return s[a:b+1]
