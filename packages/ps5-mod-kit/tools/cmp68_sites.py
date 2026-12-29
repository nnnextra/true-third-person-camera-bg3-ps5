import sys, struct, re
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
p = [q for q in img.loads if q['flags'] & 1][0]
blob = img.data[p['off']:p['off']+p['filesz']]; base = p['va']
ids = {0x68,0x69,0x6b,0x6c,0x6d,0x6e,0xc0}
sites=[]
# find any compare-ish immediates with target ids:
# 83 /7 ib (modrm F8-FF) ; 81 /7 imm32 ; 3D imm32 ; 3C ib
for i in range(len(blob)-8):
    b=blob[i]
    v=None; kind=None
    if b==0x83 and 0xF8 <= blob[i+1] <= 0xFF:
        v=blob[i+2]; kind='cmp r32,imm8'
    elif b==0x81 and 0xF8 <= blob[i+1] <= 0xFF:
        v=struct.unpack_from('<I',blob,i+2)[0]; kind='cmp r32,imm32'
    elif b==0x3D:
        v=struct.unpack_from('<I',blob,i+1)[0]; kind='cmp eax,imm32'
    if v in ids:
        sites.append((base+i, v, kind))
print("sites:", len(sites))
# cluster distance 0x60
i=0
while i < len(sites):
    grp=[sites[i]]; j=i+1
    while j < len(sites) and sites[j][0]-sites[i][0] <= 0x80:
        grp.append(sites[j]); j+=1
    vals={g[1] for g in grp}
    if len(vals) >= 2:
        print("cluster @ %#x:" % grp[0][0], [(hex(g[0]),hex(g[1]),g[2]) for g in grp])
    i=j
# print all single sites in camera/input regions 0x3800000-0x3a00000
print("== sites in 0x3800000..0x3a00000:")
for va,v,k in sites:
    if 0x3800000 <= va < 0x3a00000:
        print("  ", hex(va), hex(v), k)
