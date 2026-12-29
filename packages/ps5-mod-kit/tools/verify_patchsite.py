import sys, struct
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
b = img.read(0x38bd3ae, 32)
print("bytes @0x38bd3ae:", b.hex(' '))
print("expect           : c5 fa 10 50 14 c5 fa 10 48 18 0f b6 40 1c 48 85 db")
# search direct branches targeting 0x38bd3ae..0x38bd3bb in the whole text
p = [q for q in img.loads if q['flags'] & 1][0]
blob = img.data[p['off']:p['off']+p['filesz']]; base = p['va']
lo, hi = 0x38bd3ae, 0x38bd3bb
hits=[]
for i in range(len(blob)-5):
    op=blob[i]
    if op in (0xE8,0xE9):
        rel=struct.unpack_from('<i',blob,i+1)[0]
        t=(base+i+5+rel)&0xFFFFFFFFFFFFFFFF
        if lo <= t <= hi: hits.append((base+i, op, t))
    elif 0x70 <= op <= 0x7F or (op==0x0F and i+6 < len(blob) and 0x80 <= blob[i+1] <= 0x8F):
        if 0x70 <= op <= 0x7F:
            rel=struct.unpack_from('<b',blob,i+1)[0]; ln=2
        else:
            rel=struct.unpack_from('<i',blob,i+2)[0]; ln=6
        t=(base+i+ln+rel)&0xFFFFFFFFFFFFFFFF
        if lo <= t <= hi: hits.append((base+i, op, t))
print("branches into patch window:", [(hex(a),hex(o),hex(t)) for a,o,t in hits])
