import sys, os, struct
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
p = [q for q in img.loads if q['flags'] & 1][0]
blob = img.data[p['off']:p['off']+p['filesz']]; base = p['va']
disp = int(sys.argv[1], 0)
pat = struct.pack('<I', disp)
i = 0; n = 0
while True:
    i = blob.find(pat, i)
    if i < 0: break
    if i >= 2 and 0x80 <= blob[i-1] <= 0xBF:
        ctx = blob[max(0,i-8):i+8]
        print(hex(base+i-1), ctx.hex(' '))
        n += 1
        if n > 40: break
    i += 1
