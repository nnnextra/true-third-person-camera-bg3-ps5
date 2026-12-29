import sys, struct
sys.path.insert(0,'/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
dynstr_va = img.tag(5); dynsym_va = img.tag(6)
print("dynstr", hex(dynstr_va), "dynsym", hex(dynsym_va))
blob = img.read(dynstr_va, 0x20000) or b''
names = [s.decode('latin1') for s in blob.split(b'\0') if s]
hits = [n for n in names if ('Pad' in n or 'pad' in n or 'Controller' in n or 'Hid' in n or 'Input' in n)][:120]
print(len(names), "names;", len(hits), "hits")
for h in hits: print(" ", h)
