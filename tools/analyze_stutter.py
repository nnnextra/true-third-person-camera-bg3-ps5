#!/usr/bin/env python3
"""Analyze per-frame character-on-screen stability from ttcp.log status lines.
Usage: analyze_stutter.py <logfile> [min_status] [max_status]
Computes camera-space offset of character anchor (droot - root) along rot (depth) and perpendicular
(screen-space lateral drift), speed of droot, and high-frequency jitter stats."""
import sys, re, math

def main():
    path = sys.argv[1] if len(sys.argv) > 1 else 'logs/cur.log'
    lo = int(sys.argv[2]) if len(sys.argv) > 2 else 0
    hi = int(sys.argv[3]) if len(sys.argv) > 3 else 10**12
    rows = []
    for l in open(path, errors='replace'):
        if 'status #' not in l: continue
        n = int(re.search(r'status #(\d+)', l).group(1))
        if n < lo or n > hi: continue
        def grp(name):
            m = re.search(name + r'=\(([^)]+)\)', l)
            return [float(v) for v in m.group(1).split(',')] if m else None
        root, droot, rot = grp('root'), grp('droot'), grp('rot')
        if not (root and droot and rot): continue
        z = float(re.search(r'z160=([0-9.-]+)', l).group(1))
        rows.append((n, root, droot, rot, z))
    print("rows:", len(rows), "range", rows[0][0] if rows else None, rows[-1][0] if rows else None)
    prev = None
    speeds, gaps, lat_jumps, dep_jumps = [], [], [], []
    line = []
    for (n, root, droot, rot, z) in rows:
        # camera-space offset of the anchor relative to the camera pivot
        off = [droot[i] - root[i] for i in range(3)]
        depth = sum(off[i] * rot[i] for i in range(3))
        lat = [off[i] - depth * rot[i] for i in range(3)]
        # lateral vector magnitude + its change frame to frame
        if prev:
            pn, proot, pdroot, prot, pz, pdepth, plat = prev
            dn = n - pn
            if dn > 0:
                dchar = [droot[i] - pdroot[i] for i in range(3)]
                charstep = math.sqrt(sum(x * x for x in dchar))
                dlat = [lat[i] - plat[i] for i in range(3)]
                latstep = math.sqrt(sum(x * x for x in dlat))
                speeds.append(charstep)
                lat_jumps.append(latstep)
                dep_jumps.append(abs(depth - pdepth))
                line.append((n, charstep, latstep, depth, pdepth))
        prev = (n, root, droot, rot, z, depth, lat)
    if not speeds:
        print("no consecutive frames"); return
    def stats(name, arr):
        a = sorted(arr)
        print("%-14s mean=%.4f p50=%.4f p90=%.4f p99=%.4f max=%.4f" % (name, sum(a)/len(a), a[len(a)//2], a[int(len(a)*0.9)], a[int(len(a)*0.99)], a[-1]))
    stats("char_step(m)", speeds)
    stats("lat_jump(m)", lat_jumps)
    stats("depth_jump(m)", dep_jumps)
    # print a compact timeline (every ~10 rows)
    print("timeline: n, char_step, lateral_jump, depth, depth_jump")
    step = max(1, len(line) // 40)
    for k in range(0, len(line), step):
        n, cs, ls, dep, pdep = line[k]
        print("  #%d char_step=%.4f lat_jump=%.5f depth=%.3f depth_jump=%.4f" % (n, cs, ls, dep, abs(dep - pdep)))

if __name__ == '__main__':
    main()
