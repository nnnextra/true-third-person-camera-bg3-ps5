import sys, os, struct
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
from xrefs import scan
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
p = [q for q in img.loads if q['flags'] & 1][0]
blob = img.data[p['off']:p['off']+p['filesz']]; base = p['va']
def is_float_insn(i):
    if i >= 3 and blob[i-3] == 0xF3 and blob[i-2] == 0x0F: return True
    if i >= 3 and blob[i-3] == 0xC5 and 0xF8 <= blob[i-2] <= 0xFB: return True
    if i >= 4 and blob[i-4] == 0xC4 and blob[i-3] in (0xC1,0xE1,0x61,0x41,0xC3,0xE3,0x63,0x43,0x62,0xC2,0x42,0xE2,0x82): return True
    return False
fhits = {}
for disp in (0x160, 0x164, 0x5c, 0x70, 0x7c, 0x94, 0x98, 0x9c, 0xa0, 0xa4, 0xa8, 0xc0, 0xc4, 0xd0, 0x158, 0x15c):
    pat = struct.pack('<I', disp); i = 0
    while True:
        i = blob.find(pat, i)
        if i < 0: break
        if i >= 1 and 0x80 <= blob[i-1] <= 0xBF and is_float_insn(i-1):
            fhits.setdefault(base + i - 1, []).append(disp)
        i += 1
# restrict to strong fields
strong = {k: v for k, v in fhits.items() if any(d in (0x160, 0x164) for d in v)}
print("strong float hits (0x160/0x164):", len(strong))
sx = sorted(v for v, t in scan(img, {0x8bf0098}, max_hits=100000))
print("singleton xrefs:", len(sx))
# functions boundaries approx: for each strong hit, find nearest preceding singleton xref within 0x1000 and no other function boundary; just report distance
import bisect
out=[]
for va in sorted(strong):
    k = bisect.bisect_right(sx, va) - 1
    if k >= 0 and va - sx[k] < 0x1200:
        out.append((va, va - sx[k], strong[va]))
print("strong float hits near a singleton xref:", len(out))
for va, dist, ds in out[:60]:
    print(f"  {hex(va)} (+{hex(dist)} after xref {hex(va-dist)}) fields={[hex(d) for d in ds]}")
