import sys, struct, re
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
p = [q for q in img.loads if q['flags'] & 1][0]
blob = img.data[p['off']:p['off']+p['filesz']]; base = p['va']
# find sub r32, 0x68  (83 /5 ib) then cmp r32, 6/7 within 24 bytes
hits=[]
for i in range(len(blob)-30):
    b0=blob[i]
    if b0==0x83 and 0xE8 <= blob[i+1] <= 0xEF and blob[i+2]==0x68:
        win=blob[i:i+28]
        if re.search(rb'\x83[\xf8-\xff][\x06\x07]', win) or b'\x3d\x06\x00\x00\x00' in win or b'\x3d\x07\x00\x00\x00' in win:
            hits.append(base+i)
    if b0==0x2d and blob[i+1:i+5]==b'\x68\x00\x00\x00':
        win=blob[i:i+28]
        if re.search(rb'\x3d[\x06\x07]\x00\x00\x00', win):
            hits.append(base+i)
print("sub 0x68 + cmp 6/7 hits:", len(hits), [hex(h) for h in hits[:40]])
# find cmp r32, 0x6e followed nearby by cmp/switch 0xc0? or 'cmp reg, 0x68' style
hits2=[]
for i in range(len(blob)-8):
    if blob[i]==0x83 and 0xF8 <= blob[i+1] <= 0xFF and blob[i+2] in (0x68,0x6e,0xc0):
        hits2.append((base+i, blob[i+2]))
print("cmp reg, imm(68/6e/c0) count:", len(hits2), [hex(h[0]) for h in hits2[:40]])
