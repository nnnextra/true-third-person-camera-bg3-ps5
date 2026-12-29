import sys, struct
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
p = [q for q in img.loads if q['flags'] & 1][0]
blob = img.data[p['off']:p['off']+p['filesz']]; base = p['va']
d = struct.pack('<I', 0x168)
res=[]
for i in range(len(blob)-10):
    if blob[i]==0x0f and blob[i+1] in (0xbf,0xb7,0xaf,0x8b,0x89,0x3b,0x39,0xc7):
        modrm=blob[i+2]
        if 0x80 <= modrm < 0xc0 and (modrm & 7)!=4:
            if blob[i+3:i+7]==d:
                res.append((base+i, blob[i:i+8].hex(' ')))
        elif (modrm & 0xc7)==0x80 and (modrm & 7)==4:
            sib=blob[i+3]
            if (sib & 7)!=5 and blob[i+4:i+8]==d:
                res.append((base+i, blob[i:i+9].hex(' ')))
print("sites:", len(res))
for va,b in res[:60]: print(" ", hex(va), b)
