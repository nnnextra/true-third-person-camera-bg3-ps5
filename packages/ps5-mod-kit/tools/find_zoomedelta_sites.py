import sys, os, struct, re
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
p = [q for q in img.loads if q['flags'] & 1][0]
blob = img.data[p['off']:p['off']+p['filesz']]; base = p['va']

# scan for SSE scalar float ops with mod=01 disp8 target offsets 0x9C,0xA0,0xA4,0x18,0x14
# F3 0F 10/11 modrm disp8  (modrm & 0xC0)==0x40 and (modrm & 7)!=4
def scan(modrm_filter, disp):
    out = []
    for op in (0x10, 0x11):
        for modrm in range(0x40, 0x80):
            if (modrm & 7) == 4: continue
            pat = bytes([0xF3, 0x0F, op, modrm, disp])
            i = 0
            while True:
                i = blob.find(pat, i)
                if i < 0: break
                out.append((base + i, op, modrm))
                i += 1
    return out

for name, disp in (("0x9C", 0x9C), ("0xA0", 0xA0), ("0xA4", 0xA4)):
    hits = scan(None, disp)
    print("offset", name, "hits:", len(hits), [hex(h[0]) for h in hits[:25]])

# also zero stores: mov dword [reg+disp8], 0 -> C7 4x disp8 00000000 (modrm 0x40..0x47)
for name, disp in (("0xA4", 0xA4), ("0x9C", 0x9C)):
    hits=[]
    for modrm in range(0x40, 0x48):
        pat = bytes([0xC7, modrm, disp, 0,0,0,0])
        i=0
        while True:
            i=blob.find(pat,i)
            if i<0: break
            hits.append(base+i); i+=1
    print("zero-store", name, "hits:", len(hits), [hex(h) for h in hits[:25]])
