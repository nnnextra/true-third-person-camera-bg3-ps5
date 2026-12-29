import sys, os
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
va = int(sys.argv[1], 0); span = 0x2000
b = img.read(va-span, span+8)
for i in range(len(b)-5, 4, -1):
    if b[i:i+4] == b'\xcc\xcc\xcc\xcc' or (b[i-1] == 0xcc and b[i] != 0xcc and (i>=2 and b[i-2]==0xcc)):
        # ensure start after run
        k = i
        while k < len(b) and b[k] == 0xcc: k += 1
        print("prev func starts at", hex(va-span+k), "bytes", b[k:k+8].hex(' '))
        break
