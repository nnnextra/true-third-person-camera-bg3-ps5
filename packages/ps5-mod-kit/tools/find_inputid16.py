import sys, os
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
p = [q for q in img.loads if q['flags'] & 1][0]
blob = img.data[p['off']:p['off']+p['filesz']]; base = p['va']
T = {0x68,0x69,0x6b,0x6c,0x6d,0x6e}
hits=[]
n=len(blob)
for i in range(n-8):
    if blob[i]!=0x66: continue
    j=i+1
    if blob[j] in (0x41,0x44,0x45): j+=1
    op=blob[j]; m=blob[j+1]
    if op==0x83 and 0xF8<=m<=0xFF and blob[j+2] in T:
        hits.append((base+i, blob[j+2]))
    elif op==0x81 and 0xF8<=m<=0xFF and blob[j+3]==0 and blob[j+2] in T:
        hits.append((base+i, blob[j+2]))
    elif op==0x3D and blob[j+2]==0 and blob[j+1] in T:
        hits.append((base+i, blob[j+1]))
print("hits:", len(hits))
clusters=[]
for k in range(len(hits)):
    vals=set(v for a,v in hits[k:k+60] if a-hits[k][0]<400)
    if len(vals)>=4: clusters.append((hits[k][0], vals))
last=-10**9
for a,vals in clusters:
    if a-last<400: continue
    last=a
    print("cluster", hex(a), sorted(hex(v) for v in vals))
