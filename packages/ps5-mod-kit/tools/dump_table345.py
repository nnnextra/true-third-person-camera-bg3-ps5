import sys, struct
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
tab = 0x833ae50
b = img.read(tab, 4*0x70)
ents = struct.unpack('<%di' % 0x70, b)
for i in range(0x70):
    aid = i + 0x11   # add 0xffffffef => sub 0x11
    tgt = (tab + 4*i + ents[i]) & 0xFFFFFFFFFFFFFFFF
    if 0x60 <= aid <= 0x74 or aid in (0x10, 0x11, 0x40, 0x68):
        print("idx %d action_id %#x -> %#x" % (i, aid, tgt))
