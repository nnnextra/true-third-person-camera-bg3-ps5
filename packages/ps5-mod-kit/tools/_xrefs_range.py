import sys, os, struct
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
lo, hi = int(sys.argv[1],0), int(sys.argv[2],0)
p = [q for q in img.loads if q['flags'] & 1][0]
blob = img.data[p['off']:p['off']+p['filesz']]; base = p['va']
hits=[]
for pos in range(1, len(blob)-4):
    m = blob[pos-1]
    if (m & 0xC7) != 0x05: continue
    disp = struct.unpack_from('<i', blob, pos)[0]
    tgt = (base + pos + 4 + disp) & 0xFFFFFFFFFFFFFFFF
    if lo <= tgt < hi:
        hits.append((base+pos-1, tgt))
# also check R_X86_64_64 / RELATIVE reloc addends in range
for r_off, r_type, r_sym, r_add in img.iter_relas():
    if lo <= r_add < hi and r_type in (1, 8):
        hits.append(('reloc-slot', r_off, r_type, r_add))
print("hits:", len(hits))
for h in hits[:40]: print("  ", [hex(x) if isinstance(x,int) else x for x in h])
