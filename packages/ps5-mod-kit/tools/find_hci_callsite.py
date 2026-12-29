import sys, struct, re
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
p = [q for q in img.loads if q['flags'] & 1][0]
blob = img.data[p['off']:p['off']+p['filesz']]; base = p['va']
n=len(blob)
cands=[]
# find '66 89' followed within 14 bytes by '80 3x 00' or '41 80 3x 00'
for i in range(n-24):
    if blob[i]==0x66 and blob[i+1]==0x89:
        seg = blob[i:i+20]
        m = re.search(rb'(?:\x41)?\x80[\x38-\x3f]\x00', seg)
        if m and m.start() <= 16:
            # find preceding call E8 within 40 bytes
            for k in range(i-1, max(0,i-40), -1):
                if blob[k]==0xE8:
                    rel=struct.unpack_from('<i',blob,k+1)[0]
                    tgt=(base+k+5+rel)&0xFFFFFFFFFFFFFFFF
                    if base <= tgt < base+0x6e52f3c:
                        cands.append((base+k, tgt, blob[k:k+40].hex(' ')))
                    break
print("candidates:", len(cands))
for a,t,c in cands[:60]:
    print("call @ %#x -> %#x | %s" % (a,t,c))
