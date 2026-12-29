import sys, struct, re
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
p = [q for q in img.loads if q['flags'] & 1][0]
blob = img.data[p['off']:p['off']+p['filesz']]; base = p['va']
n=len(blob)
found=[]
for i in range(n-40):
    if blob[i] in (0x48,0x4C) and blob[i+1]==0x8D and (blob[i+2] & 0xC7)==0x05:
        disp=struct.unpack_from('<i',blob,i+3)[0]
        tgt=(base+i+7+disp)&0xFFFFFFFFFFFFFFFF
        win_after=blob[i+7:i+40]
        if not re.search(rb'\x48\x63', win_after):
            continue
        b=img.read(tgt, 4*16)
        if not b or len(b) < 64: continue
        ents=struct.unpack('<16i', b)
        tm=[(tgt + 4*k + ents[k]) & 0xFFFFFFFFFFFFFFFF for k in range(16)]
        if not (all(base <= t < base+0x6e52f3c for t in tm[:4]) and max(tm[:4])-min(tm[:4]) < 0x1000):
            continue
        before = blob[max(0,i-40):i]
        # range check: cmp reg, imm in 0x67..0x71 or sub/add/lea with 0x68/0x6e
        if re.search(rb'\x83[\xf8-\xff][\x67-\x71]', before) or re.search(rb'\x3d[\x67-\x71]\x00\x00\x00', before) or re.search(rb'\x2d[\x68\x69\x6e]\x00\x00\x00', before) or re.search(rb'\x83[\xe8-\xef][\x68\x69\x6e]', before) or re.search(rb'\x8d[\x40-\x7f][\x68\x69\x6e]', before):
            around = blob[max(0,i-12):i+24]
            found.append((base+i, tgt, around.hex(' ')))
print("candidates:", len(found))
for a,t,ctx in found[:30]:
    print("lea @ %#x table=%#x ctx: %s" % (a,t,ctx))
