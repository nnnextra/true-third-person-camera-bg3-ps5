import struct, sys, os
sys.path.insert(0,'/work/ttpc-ps5/tools')
from elfimg import ElfImage
img=ElfImage('/data/ps5/BG3_Camera/eboot.bin')
va=int(sys.argv[1],0); n=int(sys.argv[2],0)
for i in range(n):
    a=va+i*8; b=img.read(a,8)
    if b is None: break
    u=struct.unpack('<Q', b)[0]; f=struct.unpack('<2f', b)
    s = ''
    if 0x6e54000 <= u < 0x9310000:
        cs=img.cstr(u,64); s = ' -> "' + cs[:60] + '"' if cs and all(32<=ord(c)<127 for c in cs[:min(8,len(cs))]) else ' -> (data)'
    print(f"{hex(a)}: {u:#018x}  floats=({f[0]:.4g}, {f[1]:.4g}){s}")
