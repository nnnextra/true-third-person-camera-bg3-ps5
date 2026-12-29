import sys, os
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
lo, hi = int(sys.argv[1],0), int(sys.argv[2],0)
b = img.read(lo, hi-lo)
i = 0
out=[]
while True:
    i = b.find(b'\x55\x48\x89\xe5', i)
    if i < 0: break
    # require previous byte is cc or 90 or end of function padding to reduce false positives
    prev = b[i-1] if i>0 else 0
    out.append((lo+i, prev))
    i += 1
for a, prev in out[-15:]:
    print(hex(a), 'prev', hex(prev), img.read(a, 12).hex(' '))
