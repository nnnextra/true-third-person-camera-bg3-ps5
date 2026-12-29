import sys, os, struct
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
p = [q for q in img.loads if q['flags'] & 1][0]
blob = img.data[p['off']:p['off']+p['filesz']]; base = p['va']
targets = {0x68, 0x69, 0x6b, 0x6c, 0x6d, 0x6e, 0xc0}
hits = []
i = 0
n = len(blob)
# imm32 compares: 3D imm32 (cmp eax); 81 F8..FF imm32 (cmp r/m, imm32); 81 7? disp8 imm32
# imm8 compares: 83 F8..FF imm8; 83 7? disp8 imm8; also 3C imm8 (cmp al)
def add(pos, val, kind):
    if val in targets: hits.append((base + pos, val, kind))
for i in range(n - 6):
    b = blob[i]
    if b == 0x3D:
        v = struct.unpack_from('<I', blob, i+1)[0]
        if v < 0x200: add(i, v, 'cmp eax,imm32')
    elif b == 0x3C:
        v = blob[i+1]; add(i, v, 'cmp al,imm8')
    elif b == 0x81:
        m = blob[i+1]
        if 0xF8 <= m <= 0xFF:
            v = struct.unpack_from('<I', blob, i+2)[0]
            if v < 0x200: add(i, v, 'cmp r32,imm32')
        elif (m & 0xC0) == 0x40:  # mod01 rm!=100 disp8
            v = struct.unpack_from('<I', blob, i+3)[0]
            if v < 0x200: add(i, v, 'cmp [r+d8],imm32')
    elif b == 0x83:
        m = blob[i+1]
        if (m & 0xF8) == 0xF8:
            add(i, blob[i+2], 'cmp r32,imm8')
        elif (m & 0xC0) == 0x40 and (m & 7) != 4:
            add(i, blob[i+3], 'cmp [r+d8],imm8')
hits.sort()
print("total hits:", len(hits))
# cluster in 400-byte windows with >= 4 distinct target values
j = 0
clusters = []
for i in range(len(hits)):
    seen = {}
    k = i
    while k < len(hits) and hits[k][0] - hits[i][0] <= 400:
        seen.setdefault(hits[k][1], []).append(hits[k][0]); k += 1
    score = sum(1 for v in (0x68,0x69,0x6b,0x6c,0x6d,0x6e,0xc0) if v in seen)
    if score >= 5:
        clusters.append((hits[i][0], seen))
# dedupe
last = -10**9
for start, seen in clusters:
    if start - last < 400: continue
    last = start
    print(f"\ncluster @ {hex(start)} vals: " + ", ".join(f"{hex(v)}:{len(ps)}" for v, ps in sorted(seen.items())))
