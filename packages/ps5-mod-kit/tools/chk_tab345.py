import sys, struct
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
tab = 0x833ae50
raw = img.read(tab, 4*0x70)
ents = struct.unpack('<%di' % 0x70, raw)
for i in (0, 1, 0x50, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x5b, 0x5c, 0x5d, 0x6f):
    t = (tab + 4*i + ents[i]) & 0xFFFFFFFFFFFFFFFF
    print("i=%d aid=%#x raw=%d tgt=%#x" % (i, i+0x11, ents[i], t))
