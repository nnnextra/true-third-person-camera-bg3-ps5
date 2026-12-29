import sys, os
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
va = int(sys.argv[1], 0)
# scan backwards for long run of 0xCC / 0x90 padding
b = img.read(va-0x400, 0x400)
i = len(b)-1
while i > 0:
    if b[i-1] == 0xCC:
        # start of CC run
        j = i-1
        while j > 0 and b[j-1] == 0xCC: j -= 1
        if i-1-j >= 3 and (i-j) >= 4:
            print("padding run ends at", hex(va-0x400+i), "len", i-1-j+1, "-> next func starts", hex(va-0x400+i))
            break
    i -= 1
