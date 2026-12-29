import sys, struct
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
def dump(tab, base_id, n):
    raw = img.read(tab, 4*n)
    ents = struct.unpack('<%di' % n, raw)
    for i in range(n):
        t = (tab + ents[i]) & 0xFFFFFFFFFFFFFFFF
        print("  id %#x (%d) -> %#x" % (base_id + i, base_id + i, t))
print("table A 0x833d638 ids 0x63..0x66"); dump(0x833d638, 0x63, 4)
print("table B 0x833d648 ids 0x61..0x6e"); dump(0x833d648, 0x61, 14)
