import sys, struct
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
p = [q for q in img.loads if q['flags'] & 1][0]
blob = img.data[p['off']:p['off']+p['filesz']]; base = p['va']
for name, disp in (("0x9C", 0x9C), ("0xA0", 0xA0), ("0xA4", 0xA4)):
    hits=[]
    for op in (0x10,0x11):
        for modrm in range(0x80,0xC0):
            if (modrm & 7)==4: continue
            pat = bytes([0xF3,0x0F,op,modrm]) + struct.pack('<I', disp)
            i=0
            while True:
                i=blob.find(pat,i)
                if i<0: break
                hits.append((base+i, op, modrm)); i+=1
    # also SIB forms modrm rm=4 with SIB base!=5: F3 0F op modrm SIB disp32
    for op in (0x10,0x11):
        for modrm in range(0x84,0xC0,8):
            for sib in (0x24,0x64,0xa4,0xe4,0x0c,0x4c,0x8c,0xcc,0x1c,0x5c,0x9c,0xdc,0x3c,0x7c,0xbc,0xfc):
                if (sib & 7)==5: continue
                pat = bytes([0xF3,0x0F,op,modrm,sib]) + struct.pack('<I', disp)
                i=0
                while True:
                    i=blob.find(pat,i)
                    if i<0: break
                    hits.append((base+i, op, modrm)); i+=1
    hits.sort()
    print(name, "float hits:", len(hits), [hex(h[0]) for h in hits[:30]])
