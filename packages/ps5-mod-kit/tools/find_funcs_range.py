import sys, os
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
lo, hi = int(sys.argv[1],0), int(sys.argv[2],0)
b = img.read(lo, hi-lo+16)
i = 0; n = hi-lo
out=[]
while i < n:
    if b[i] == 0xcc:
        j = i
        while j < len(b) and b[j] == 0xcc: j += 1
        if j - i >= 3 and j < n:
            out.append(lo + j)
        i = j
    else:
        i += 1
for a in out:
    print(hex(a), img.read(a, 10).hex(' '))
