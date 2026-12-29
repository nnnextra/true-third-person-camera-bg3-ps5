import sys, struct
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
p = [q for q in img.loads if q['flags'] & 1][0]
blob = img.data[p['off']:p['off']+p['filesz']]; base = p['va']
def sites(v):
    pat = struct.pack('<I', v); out=[]; i=0
    while True:
        i = blob.find(pat, i)
        if i < 0: break
        out.append(base+i); i += 1
    return out
s9c = sites(0x9C); sa4 = sites(0xA4); sa0 = sites(0xA0); s18 = sites(0x18)
buckets = {}
for x in s9c: buckets.setdefault(x//0x800*0x800, [0,0,0])[0]+=1
for x in sa4: buckets.setdefault(x//0x800*0x800, [0,0,0])[1]+=1
for x in sa0: buckets.setdefault(x//0x800*0x800, [0,0,0])[2]+=1
cands = [(k,v) for k,v in buckets.items() if v[0]>0 and v[1]>0]
print("buckets with 9C & A4:", len(cands))
for k,v in sorted(cands, key=lambda kv:-(kv[1][0]+kv[1][1]))[:20]:
    print(hex(k), v)
# narrower: pairs within 0x300 bytes
tight=[]
for a in s9c:
    for b in sa4:
        if abs(a-b) <= 0x300:
            tight.append((min(a,b)//0x400*0x400, a, b))
seen=set(); 
for k,a,b in tight:
    if k in seen: continue
    seen.add(k); print("tight:", hex(k), "9C@",hex(a), "A4@",hex(b))
