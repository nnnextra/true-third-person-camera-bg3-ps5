import sys, os
sys.path.insert(0,'/work/ttpc-ps5/tools')
from elfimg import ElfImage
img=ElfImage('/data/ps5/BG3_Camera/eboot.bin')
lo, hi = int(sys.argv[1],0), int(sys.argv[2],0)
relas=img.iter_relas()
from collections import Counter
hits=[]
for r_off, r_type, r_sym, r_add in relas:
    val = r_add
    if lo <= val < hi:
        hits.append((r_off, r_type, r_sym, val))
print("hits:", len(hits))
for h in hits[:80]:
    print(f"  slot {hex(h[0])} type {h[1]} sym {h[2]} -> {hex(h[3])}")
