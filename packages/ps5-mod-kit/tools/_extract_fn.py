import sys
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
lo = int(sys.argv[1], 0); size = int(sys.argv[2], 0); out = sys.argv[3]
data = img.read(lo, size)
open(out, 'wb').write(data)
print("wrote", len(data), "bytes from", hex(lo), "to", out)
