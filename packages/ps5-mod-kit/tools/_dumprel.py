import struct, sys, os
sys.path.insert(0,'/work/ttpc-ps5/tools')
from elfimg import ElfImage
img=ElfImage('/data/ps5/BG3_Camera/eboot.bin')
base=int(sys.argv[1],0); start=int(sys.argv[2],0); n=int(sys.argv[3],0)
for i in range(n):
    va=start+i*4
    b=img.read(va,4)
    f=struct.unpack('<f', b)[0]; u=struct.unpack('<I', b)[0]
    rel = va-base
    tag = f"+{rel:#05x}" if rel>=0 else f"{rel:#x}"
    print(f"{tag:>8s} @ {va:#x}: {f:14.6g}  ({u:#010x})")
