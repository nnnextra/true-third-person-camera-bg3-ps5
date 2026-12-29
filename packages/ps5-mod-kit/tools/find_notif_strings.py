import sys, re
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
d = img.data
for off in (136440927, 137548816):
    seg = d[off-160:off+160]
    print("=== file off %#x" % off)
    print(''.join(chr(c) if 32<=c<127 else '.' for c in seg))
    # find VA(s) mapped from this file offset
    for l in img.loads:
        if l['off'] <= off < l['off']+l['filesz']:
            print("  VA=%#x load=%s" % (l['va'] + (off - l['off']), {k:hex(v) if isinstance(v,int) else v for k,v in l.items()}))
