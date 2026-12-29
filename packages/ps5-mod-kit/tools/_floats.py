import struct, sys, os
sys.path.insert(0,'/work/ttpc-ps5/tools')
from elfimg import ElfImage
img=ElfImage('/data/ps5/BG3_Camera/eboot.bin')
data=img.data
def f32(x): return struct.pack('<f', x)
def find_all(pat):
    out=[]; i=0
    while True:
        i=data.find(pat,i)
        if i<0: break
        out.append(i); i+=1
    return out
def off_to_va(off):
    for p in img.loads:
        if p['off']<=off<p['off']+p['filesz']: return p['va']+(off-p['off'])
    return None
for name,v in [('19.05',19.05),('40.71',40.71),('85.55',85.55),('32.69',32.69),('39.7',39.7),('32.73',32.73),('52.42',52.42),('55.0',55.0),('25.0',25.0),('45.0',45.0)]:
    hits=find_all(f32(v))
    print(f"{name:6s} -> {len(hits)} hits", [hex(off_to_va(h) or 0) for h in hits[:8]])
seq=b''.join(f32(v) for v in (40.71,19.05,52.42,32.73,85.55,85.55,39.7,32.69))
print("pitch sequence hits:", [hex(off_to_va(h) or 0) for h in find_all(seq)])
for label, vals in [("19.05,40.71",(19.05,40.71)),("alt pair",(32.69,39.7)),("combat pair",(32.73,52.42)),("single 19.05+?",(40.71,19.05,52.42,32.73))]:
    s=b''.join(f32(v) for v in vals)
    print(label, [hex(off_to_va(h) or 0) for h in find_all(s)])
