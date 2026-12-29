import sys, struct, re
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
p = [q for q in img.loads if q['flags'] & 1][0]
blob = img.data[p['off']:p['off']+p['filesz']]; base = p['va']
TARGET = 0x39376c0
callers=[]
for i in range(len(blob)-5):
    if blob[i]==0xE8:
        rel=struct.unpack_from('<i',blob,i+1)[0]
        if (base+i+5+rel)&0xFFFFFFFFFFFFFFFF == TARGET:
            callers.append(i)
def fn_start(off):
    # scan back for cc padding followed by push rbp (55 48 89 e5) or rex push
    for k in range(off, max(0,off-0x2000), -1):
        if blob[k-1]==0xcc and (blob[k]==0x55 or blob[k]==0x41 or blob[k]==0x53 or blob[k]==0x48 or blob[k]==0x4c or blob[k]==0x56 or blob[k]==0x57):
            # require prologue-like within 12 bytes
            if blob[k:k+4]==b'\x55\x48\x89\xe5' or blob[k:k+1]==b'\x55':
                return k
            # maybe endbr + push
            if blob[k:k+4]==b'\xf3\x0f\x1e\xfa':
                return k
    return off-1
seen={}
for c in callers:
    s=fn_start(c)
    seen.setdefault(s, []).append(c)
print("distinct enclosing functions:", len(seen))
for s, sites in sorted(seen.items(), key=lambda x: x[0]):
    seg = blob[s:s+1400]
    # stop at first cc cc cc run (function end approx)
    end = seg.find(b'\xcc\xcc\xcc')
    if 0 < end < len(seg): seg = seg[:end]
    imm = [hex(v) for v in range(0x64,0x72) if re.search(bytes([0x83,0xf8,v]) if v>0x7f else b'\\x83[\\xf8-\\xff]'+bytes([v]), seg)] if False else []
    has68 = bool(re.search(rb'\x83[\xf8-\xff]\x68|\x3d\x68\x00\x00\x00', seg))
    has6e = bool(re.search(rb'\x83[\xf8-\xff]\x6e|\x3d\x6e\x00\x00\x00', seg))
    has18 = bool(re.search(rb'[\xc4\xc5].{0,4}\x18\(%?r?(?:si|bx|12|13|14|15)', seg)) or b'\x18(' in seg
    print("fn %#x size~%d sites=%s has68=%s has6e=%s" % (base+s, len(seg), [hex(base+x) for x in sites[:4]], has68, has6e))
