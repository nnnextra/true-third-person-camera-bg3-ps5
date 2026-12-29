import sys, re
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
p = [q for q in img.loads if q['flags'] & 1][0]
blob = img.data[p['off']:p['off']+p['filesz']]; base = p['va']
hits=[]
# lea r32, [r64 - 0x68] : 8D modrm(01 reg rm) 68 ; modrm 0x40-0x7F (rm!=4)
for i in range(len(blob)-30):
    if blob[i]==0x8D and 0x40 <= blob[i+1] <= 0x7F and (blob[i+1]&7)!=4 and blob[i+2]==0x68:
        win=blob[i:i+30]
        if re.search(rb'\x83[\xf8-\xff][\x06\x07]', win) or re.search(rb'\x3d[\x06\x07]\x00\x00\x00', win):
            hits.append(base+i)
# add r32, -0x68 (83 C0..C7 98) then cmp 6
for i in range(len(blob)-30):
    if blob[i]==0x83 and 0xC0 <= blob[i+1] <= 0xC7 and blob[i+2]==0x98:
        win=blob[i:i+30]
        if re.search(rb'\x83[\xf8-\xff][\x06\x07]', win):
            hits.append(base+i)
# sub r32, 0x68 already scanned; add 0x2D with imm32? skipped
print("lea/add -0x68 + cmp6/7:", len(hits), [hex(h) for h in hits[:30]])
# also cmp eax, 0x6e followed by jmp/jcc within 10 (switch on highest case)
c=[]
for i in range(len(blob)-20):
    if (blob[i]==0x83 and 0xF8 <= blob[i+1] <= 0xFF and blob[i+2]==0x6e) or (blob[i]==0x3D and blob[i+1:i+5]==b'\x6e\x00\x00\x00'):
        win = blob[i:i+22]
        if b'\xff\xe0' in win or b'\xff\x24' in win or b'\x77' in win[:8] or b'\x0f\x87' in win[:8] or b'\x76' in win[:8]:
            c.append(base+i)
print("cmp 0x6e near jcc/jmp*:", len(c), [hex(h) for h in c[:30]])
