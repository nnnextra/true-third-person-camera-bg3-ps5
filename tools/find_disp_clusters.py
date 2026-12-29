#!/usr/bin/env python3
"""Find code clusters containing several CameraObject/CameraDefinition field displacements.

Scans .text for the raw disp32 values (little-endian) and reports addresses where
multiple target displacements occur within a sliding window.
Usage: find_disp_clusters.py <elf> <window=160> <disp1,disp2,...>
"""
import struct, sys, os
from collections import defaultdict
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from elfimg import ElfImage

img = ElfImage(sys.argv[1])
win = int(sys.argv[2]) if len(sys.argv) > 2 else 160
disps = [int(x, 0) for x in (sys.argv[3] if len(sys.argv) > 3 else "0x160,0x164,0xa8,0xc0,0x70,0x7c,0x94,0x98,0x9c,0xa0,0xa4,0xd0").split(',')]
use_xmm = ('--xmm' in sys.argv)

text = [p for p in img.loads if p['flags'] & 1][0]
blob = img.data[text['off']:text['off'] + text['filesz']]
base = text['va']
hits = defaultdict(list)
for d in disps:
    pat = struct.pack('<I', d)
    i = 0
    while True:
        i = blob.find(pat, i)
        if i < 0: break
        # preceding ModRM byte should be a memory operand with mod=10 (disp32): 0x80..0xBF
        if i >= 1 and 0x80 <= blob[i-1] <= 0xBF:
            hits[d].append(base + i - 1)
        i += 1
allpos = sorted((p, d) for d, ps in hits.items() for p in ps)
print("total disp hits:", len(allpos), {hex(d): len(v) for d, v in hits.items()})
# cluster
res = []
j = 0
for i in range(len(allpos)):
    # extend window
    seen = {}
    k = i
    while k < len(allpos) and allpos[k][0] - allpos[i][0] <= win:
        seen.setdefault(allpos[k][1], []).append(allpos[k][0])
        k += 1
    if len(seen) >= 4 and (0x160 in seen and 0x164 in seen):
        res.append((allpos[i][0], seen))
# dedupe overlapping windows
last = -10**9
for start, seen in res:
    if start - last < win:
        continue
    last = start
    print(f"\ncluster @ {hex(start)}: " + ", ".join(f"{hex(d)}x{len(v)}" for d, v in sorted(seen.items())))
    for d, v in sorted(seen.items()):
        print(f"   {hex(d)}: " + " ".join(hex(x) for x in v[:6]))
