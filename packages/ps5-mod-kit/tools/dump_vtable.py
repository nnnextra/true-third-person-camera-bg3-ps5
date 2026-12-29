import sys, os, struct
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
rel = {}
for r_off, r_type, r_sym, r_add in img.iter_relas():
    if r_type == 8: rel[r_off] = r_add
    elif r_type in (1, 6, 7): rel[r_off] = ('imp', r_type, r_sym, r_add)
va = int(sys.argv[1], 0); n = int(sys.argv[2], 0) if len(sys.argv) > 2 else 24
for i in range(n):
    a = va + i*8
    r = rel.get(a)
    if isinstance(r, int):
        print(f"[{i:3d}] {hex(a)}: {hex(r)}  (reloc)")
    elif r is not None:
        print(f"[{i:3d}] {hex(a)}: IMPORT {r}")
    else:
        v = img.u64(a)
        print(f"[{i:3d}] {hex(a)}: {hex(v) if v is not None else None}  (raw)")
