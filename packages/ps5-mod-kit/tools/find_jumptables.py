import sys, struct, re
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
p = [q for q in img.loads if q['flags'] & 1][0]
blob = img.data[p['off']:p['off']+p['filesz']]; base = p['va']
print("scanning lea rip-rel with nearby 0x6e/0x68 range check + movslq table load...")
hits=[]
i=0
n=len(blob)
for i in range(n-40):
    if blob[i] in (0x48,0x4C) and blob[i+1]==0x8D and (blob[i+2] & 0xC7)==0x05:
        disp=struct.unpack_from('<i',blob,i+3)[0]
        tgt=(base+i+7+disp)&0xFFFFFFFFFFFFFFFF
        win_before=blob[max(0,i-16):i]
        win_after=blob[i+7:i+40]
        has6e = re.search(rb'\x83[\xf8-\xff]\x6e', win_before) or re.search(rb'\x3d\x6e\x00\x00\x00', win_before)
        has68 = re.search(rb'\x83[\xf8-\xff]\x68', win_before) or b'\x2d\x68\x00\x00\x00' in win_before or b'\x8d' in win_before and b'\x68' in win_before
        if has6e and re.search(rb'\x48\x63', win_after):
            hits.append((base+i, tgt))
print("hits:", len(hits), [(hex(a),hex(t)) for a,t in hits[:20]])
# also looser: movslq table load within 24 bytes after lea + any 0x68..0x6e imm compare within 24 before
hits2=[]
for i in range(n-40):
    if blob[i] in (0x48,0x4C) and blob[i+1]==0x8D and (blob[i+2] & 0xC7)==0x05:
        disp=struct.unpack_from('<i',blob,i+3)[0]
        tgt=(base+i+7+disp)&0xFFFFFFFFFFFFFFFF
        win_after=blob[i+7:i+36]
        if re.search(rb'\x48\x63[\x04\x0c\x14\x1c\x24\x2c\x34\x3c]', win_after):
            # check target in mapped data and first 4 entries resolve into text
            b=img.read(tgt,32)
            if b:
                ents=struct.unpack('<8i', b[:32])
                tm=[(tgt + 4*k + ents[k]) & 0xFFFFFFFFFFFFFFFF for k in range(8)]
                if all(base <= t < base+0x6e52f3c for t in tm[:4]) and max(tm[:4])-min(tm[:4]) < 0x2000:
                    hits2.append((base+i, tgt, [hex(t) for t in tm[:8]]))
print("loose jumptable+movslq hits:", len(hits2))
for a,t,tm in hits2[:40]:
    print("  lea @ %#x table=%#x -> %s" % (a,t,",".join(tm[:4])))
