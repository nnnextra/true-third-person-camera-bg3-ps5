#!/usr/bin/env python3
"""Minimap quest-marker steering autopilot for live RP navigation (Nautiloid)."""
import sys, time, math, subprocess
sys.path.insert(0, 'scripts')
import nav_helper as nh
from PIL import Image

CX, CY, R = 1155, 130, 112
MARK = "=== TTPC-PS5 v0.12 start"

def _clusters(path):
    im = Image.open(path).convert("RGB"); px = im.load()
    pts = []
    for y in range(CY - R, CY + R):
        for x in range(CX - R, CX + R):
            dx, dy = x - CX, y - CY
            if dx * dx + dy * dy > R * R: continue
            r, g, b = px[x, y]
            if r > 200 and g > 180 and b < 250 and (g - b) >= 10 and (r - b) >= 12:
                pts.append((x, y))
    pset = set(pts); seen = set(); comps = []
    for p in pts:
        if p in seen: continue
        stack = [p]; seen.add(p); comp = []
        while stack:
            x, y = stack.pop(); comp.append((x, y))
            for dx in (-2, -1, 0, 1, 2):
                for dy in (-2, -1, 0, 1, 2):
                    q = (x + dx, y + dy)
                    if q in pset and q not in seen:
                        seen.add(q); stack.append(q)
        if len(comp) >= 4:
            ax = sum(q[0] for q in comp) / len(comp); ay = sum(q[1] for q in comp) / len(comp)
            dx, dy = ax - CX, ay - CY
            comps.append((len(comp), round(math.degrees(math.atan2(dx, -dy)), 1), round(math.hypot(dx, dy), 1)))
    return comps

def detect(path):
    """Quest marker direction on the minimap: the in-map diamond when close (large cluster) or the
    gold ring-edge indicator (small cluster at radius ~80-100) when the objective is out of range."""
    cs = _clusters(path)
    if not cs: return None
    big = [c for c in cs if c[0] >= 25 and c[2] < 78]
    if big:
        big.sort(reverse=True); c = big[0]
        return (c[1], c[2])
    edge = [c for c in cs if 80 <= c[2] <= 94 and c[0] >= 6]
    if edge:
        edge.sort(reverse=True); c = edge[0]
        return (c[1], c[2])
    return None

def pos():
    s = nh.coord()
    try:
        v = s[s.find("(")+1:s.find(")")].split(",")
        return (float(v[0]), float(v[2]))
    except Exception:
        return (0.0, 0.0)

def read_log_since(marker):
    out = subprocess.run(["curl", "-s", "-m", "10", "ftp://%s:2121/data/ttpc/ttpc.log" % nh.c.IP], capture_output=True, text=True).stdout
    i = out.rfind(marker)
    return out[i:] if i >= 0 else ""

def steer_and_walk(steps=10, name="nav_auto", forward_ms=1000, tol=12.0):
    for step in range(steps):
        p = nh.snap("%s_%d" % (name, step))
        if not p:
            print(step, "no frame"); break
        d = detect(p)
        if not d:
            print(step, "no marker detected in", p); break
        a, r = d
        before = pos()
        if abs(a) > tol:
            ms = int(max(110, min(650, abs(a) / 115.0 * 1000)))
            dirx = 1.0 if a > 0 else -1.0
            nh.move(right=[dirx, 0.0], ms=ms, wait=0.35)
            print(step, "turn a=%.1f r=%.1f dir=%+.0f ms=%d" % (a, r, dirx, ms), flush=True)
        else:
            nh.move(left=[0.0, -1.0], ms=forward_ms, wait=0.45)
            after = pos()
            dist = math.hypot(after[0] - before[0], after[1] - before[1])
            print(step, "walk a=%.1f r=%.1f moved=%.2f -> (%.2f,%.2f)" % (a, r, dist, after[0], after[1]), flush=True)
    return nh.snap(name + "_last")

if __name__ == "__main__":
    steer_and_walk(int(sys.argv[1]) if len(sys.argv) > 1 else 10)
