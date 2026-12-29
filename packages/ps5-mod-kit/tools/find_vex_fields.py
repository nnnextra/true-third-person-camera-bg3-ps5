import sys, struct
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
p = [q for q in img.loads if q['flags'] & 1][0]
blob = img.data[p['off']:p['off']+p['filesz']]; base = p['va']
def find_field(disp):
    d = struct.pack('<I', disp)
    out = []
    # VEX2: C5 [F8..FB or 78..7B] op modrm disp32
    i = 0
    while True:
        i = blob.find(d, i)
        if i < 0: break
        # check preceding bytes for VEX modrm mod=10
        ok = False
        if i >= 4 and blob[i-4] == 0xC5 and (blob[i-3] & 0xF8) in (0x78, 0xF8) and 0x80 <= blob[i-2] <= 0xBF and (blob[i-2] & 7) != 4:
            ok = True; start = i-4
        if not ok and i >= 5 and blob[i-5] == 0xC4:
            ok = True; start = i-5
        if ok:
            out.append(base + start)
        i += 1
    return out
for name, disp in (("0x9C",0x9C),("0xA0",0xA0),("0xA4",0xA4)):
    r = find_field(disp)
    print(name, len(r), [hex(x) for x in r[:30]])
