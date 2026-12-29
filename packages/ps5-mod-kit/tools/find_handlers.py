import sys, struct
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
p = [q for q in img.loads if q['flags'] & 1][0]
blob = img.data[p['off']:p['off']+p['filesz']]; base = p['va']
callers=[]
for i in range(len(blob)-5):
    if blob[i] == 0xE8:
        rel = struct.unpack_from('<i', blob, i+1)[0]
        if (base + i + 5 + rel) & 0xFFFFFFFFFFFFFFFF == 0x39376c0:
            callers.append(i)
print("callers of 39376c0:", len(callers))
res={}
for c in callers:
    # look ahead up to 48 bytes for another E8 call
    for k in range(c+5, min(len(blob)-5, c+56)):
        if blob[k]==0xE8:
            rel=struct.unpack_from('<i',blob,k+1)[0]
            tgt=(base+k+5+rel)&0xFFFFFFFFFFFFFFFF
            if base <= tgt < base+len(blob) and tgt not in (0x39376c0,):
                res.setdefault(tgt, []).append(base+k)
for t, sites in sorted(res.items(), key=lambda x:-len(x[1])):
    # inspect callee first 200 bytes for immediates 0x68..0x6e or c0/c1
    off = t - base
    seg = blob[off:off+260] if 0 <= off < len(blob) else b''
    imms=[hex(v) for v in range(0x68,0x6f) if bytes([v]) in seg]
    flag = "68-6e" if len(imms)>=3 else ""
    print("%#x  sites=%d %s imm68-6e=%s" % (t, len(sites), flag, imms))
