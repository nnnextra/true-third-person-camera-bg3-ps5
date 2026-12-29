import sys, os
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
for a in sys.argv[1:]:
    va = int(a, 0)
    b = img.read(va, 80)
    print(hex(va), repr(b[:60]) if b else None)
