import sys
sys.path.insert(0,'/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
names=[]
for off in img.tag_map.get(1, []):
    names.append(img.cstr(off))
print("DT_NEEDED:", names[:50], "count", len(names))
