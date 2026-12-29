import struct, sys, os
sys.path.insert(0,'/work/ttpc-ps5/tools')
from elfimg import ElfImage
img=ElfImage('/data/ps5/BG3_Camera/eboot.bin')
def dump(va, n):
    print(f"--- floats @ {hex(va)} ({n})")
    for i in range(0, n, 4):
        vals = struct.unpack('<4f', img.read(va + i*4, 16))
        iv = struct.unpack('<4I', img.read(va + i*4, 16))
        print(f"  {hex(va+i*4)}: " + "  ".join(f"{v:12.5g}({x:#010x})" for v,x in zip(vals,iv)))
for a in sys.argv[1:]:
    va=int(a,0); dump(va, 16)
