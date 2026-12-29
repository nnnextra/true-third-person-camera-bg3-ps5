import sys, os, struct
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
targets = {int(a,0) for a in sys.argv[1:]}
for p in img.loads:
    if not (p['flags'] & 1): continue
    blob = img.data[p['off']:p['off']+p['filesz']]; base = p['va']
    for i in range(len(blob)-5):
        if blob[i] == 0xE8:
            rel = struct.unpack_from('<i', blob, i+1)[0]
            tgt = (base + i + 5 + rel) & 0xFFFFFFFFFFFFFFFF
            if tgt in targets:
                print(f"call at {hex(base+i)} -> {hex(tgt)}")
