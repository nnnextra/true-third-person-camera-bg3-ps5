import sys, os
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
va = int(sys.argv[1], 0); span = int(sys.argv[2], 0) if len(sys.argv)>2 else 0x4000
b = img.read(va-span, span+16)
i = len(b)-16
found = 0
while i > 16 and found < 5:
    # look for >=4 consecutive 0xCC
    if b[i:i+4] == b'\xcc\xcc\xcc\xcc':
        j = i
        while j > 0 and b[j-1] == 0xCC: j -= 1
        print("CC run", hex(va-span+j), "..", hex(va-span+i), "-> next func candidate", hex(va-span+i+ (i-j) if False else va-span+ (i if b[i:i+1]==b'\xcc' else i)))
        # next instr boundary: end of CC run (first non-CC after i)
        k = i
        while k < len(b) and b[k] == 0xCC: k += 1
        print("   run length from", hex(va-span+j), "to", hex(va-span+k), "next", hex(va-span+k), "bytes", b[k:k+12].hex(' '))
        found += 1
        i = j - 16
        continue
    i -= 1
