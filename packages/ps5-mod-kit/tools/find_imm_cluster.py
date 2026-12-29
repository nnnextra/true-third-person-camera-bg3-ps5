import sys, os, struct
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
p = [q for q in img.loads if q['flags'] & 1][0]
blob = img.data[p['off']:p['off']+p['filesz']]; base = p['va']
vals = [0x68,0x69,0x6b,0x6c,0x6d,0x6e,0xc0]
hits = []
for v in vals:
    for w in (4, 2):
        pat = struct.pack('<I', v)[:w] if w == 4 else struct.pack('<H', v)
        i = 0
        while True:
            i = blob.find(pat, i)
            if i < 0: break
            hits.append((base + i, v, w))
            i += 1
hits.sort()
print("raw hits:", len(hits))
res = []
for i in range(len(hits)):
    seen4 = {}
    for a, v, w in hits[i:i+80]:
        if a - hits[i][0] > 220: break
        if w == 4: seen4.setdefault(v, 0); seen4[v] += 1
    if len(seen4) >= 4:
        res.append((hits[i][0], seen4))
last = -10**9
for a, seen in res:
    if a - last < 220: continue
    last = a
    print("cluster", hex(a), {hex(k): v for k, v in seen.items()})
