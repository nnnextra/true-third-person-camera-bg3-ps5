import sys, struct, re
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
p = [q for q in img.loads if q['flags'] & 1][0]
blob = img.data[p['off']:p['off']+p['filesz']]; base = p['va']

def calls():
    out=[]
    for i in range(len(blob)-5):
        if blob[i]==0xE8:
            rel=struct.unpack_from('<i',blob,i+1)[0]
            tgt=(base+i+5+rel)&0xFFFFFFFFFFFFFFFF
            if base <= tgt < base+len(blob):
                out.append((base+i, tgt))
    return out

# 1) HandleToggleInputMode call-site: call; ... movzx r16,[r]; test al,al (84 c0) within 24 bytes
print("== ToggleInputMode call-site candidates")
for va,tgt in calls():
    o=va-base
    win=blob[o+5:o+30]
    if b'\x84\xc0' in win and (b'\x0f\xb7' in win):
        print("  call @ %#x -> %#x : %s" % (va,tgt,blob[o+5:o+22].hex(' ')))

# 2) HandleCameraInput call-site: call; ... movzx r16 + mov word (66 89) + cmp byte (80 3?) within 60 bytes
print("== CameraInput call-site candidates")
cnt=0
for va,tgt in calls():
    o=va-base
    win=blob[o+5:o+70]
    if (b'\x0f\xb7' in win) and (b'\x66\x89' in win) and re.search(rb'\x80[\x38-\x3f]\x00', win):
        print("  call @ %#x -> %#x : %s" % (va,tgt,win[:30].hex(' ')))
        cnt+=1
print("count:", cnt)
