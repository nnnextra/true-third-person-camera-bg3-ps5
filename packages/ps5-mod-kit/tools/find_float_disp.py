import sys, os, struct
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
p = [q for q in img.loads if q['flags'] & 1][0]
blob = img.data[p['off']:p['off']+p['filesz']]; base = p['va']
def is_float_insn(i):
    # i = index of ModRM byte; check preceding bytes for scalar float SSE/AVX opcodes
    if i >= 3 and blob[i-3] == 0xF3 and blob[i-2] == 0x0F: return True
    if i >= 3 and blob[i-3] == 0xC5 and 0xF8 <= blob[i-2] <= 0xFB: return True
    if i >= 4 and blob[i-4] == 0xC4 and blob[i-3] in (0xC1, 0xE1, 0x61, 0x41, 0xC3, 0xE3, 0x63, 0x43): return True
    if i >= 4 and blob[i-4] == 0xC4 and blob[i-3] in (0x62, 0xC2, 0x42, 0xE2, 0x82): return True
    return False
hits = {}
for disp in (0x160, 0x164, 0x158, 0x15c, 0x168, 0x16c, 0x5c, 0x70, 0x74, 0x78, 0x7c, 0x80, 0x84, 0x88, 0x94, 0x98, 0x9c, 0xa0, 0xa4, 0xa8, 0xc0, 0xc4, 0xd0, 0x18, 0x1c, 0x20, 0x24, 0x3c, 0x40, 0x44, 0x48, 0x54, 0x58):
    pat = struct.pack('<I', disp)
    i = 0
    while True:
        i = blob.find(pat, i)
        if i < 0: break
        if i >= 1 and 0x80 <= blob[i-1] <= 0xBF and is_float_insn(i-1):
            hits.setdefault(base + i - 1, []).append(disp)
        i += 1
pos = sorted(hits)
print("float-disp hits:", len(pos))
# cluster: find windows of 0x300 containing both 0x160 and 0x164 and >= 4 distinct fields
res = []
j = 0
for k in range(len(pos)):
    seen = {}
    m = k
    while m < len(pos) and pos[m] - pos[k] <= 0x300:
        for d in hits[pos[m]]: seen.setdefault(d, []).append(pos[m])
        m += 1
    if 0x160 in seen and 0x164 in seen and len(seen) >= 4:
        res.append((pos[k], seen))
last = -10**9
for a, seen in res:
    if a - last < 0x300: continue
    last = a
    print(f"cluster near {hex(a)}: " + ", ".join(f"{hex(d)}x{len(v)}" for d, v in sorted(seen.items())))
    for d in (0x160, 0x164, 0x5c, 0x70, 0x7c, 0x94, 0x98, 0x9c, 0xa0, 0xa4, 0xa8, 0xc0, 0xc4, 0xd0):
        if d in seen: print(f"    {hex(d)}: " + " ".join(hex(x) for x in seen[d][:5]))
