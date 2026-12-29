import sys, os, struct
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
from xrefs import scan
from collections import defaultdict

img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
SINGLETON_SLOT = 0x8bf0098
hits = scan(img, {SINGLETON_SLOT}, max_hits=100000)
print("total xrefs to singleton slot:", len(hits))
# group into functions by 0x400 gap
groups = []
for va, tgt in hits:
    if groups and va - groups[-1][-1][0] < 0x300:
        groups[-1].append((va, tgt))
    else:
        groups.append([(va, tgt)])
print("groups:", len(groups))
want = {0x834, 0x9c8, 0xb5c, 0xcf0, 0x13ca, 0x160, 0x164, 0x84}
p = [q for q in img.loads if q['flags'] & 1][0]
for g in groups:
    lo = max(p['va'], g[0][0] - 0x120); hi = min(p['va'] + p['filesz'], g[-1][0] + 0x160)
    blob = img.read(lo, hi - lo)
    found = defaultdict(list)
    for disp in (0x834, 0x9c8, 0xb5c, 0xcf0, 0x13ca, 0x1332, 0x79c, 0x930, 0xc58):
        pat = struct.pack('<I', disp)
        i = 0
        while True:
            i = blob.find(pat, i)
            if i < 0: break
            found[disp].append(lo + i)
            i += 1
    desc = ", ".join(f"{hex(d)}x{len(v)}" for d, v in sorted(found.items()))
    flag = "  <<<" if (0x834 in found or 0x9c8 in found or 0xcf0 in found or 0x13ca in found) else ""
    print(f"[{len(g):2d} xrefs] {hex(g[0][0])}..{hex(g[-1][0])}: {desc}{flag}")
