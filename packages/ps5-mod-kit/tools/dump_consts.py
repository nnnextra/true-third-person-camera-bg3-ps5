import sys, struct
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
for a in (0x8026db0, 0x8026714, 0x8026e44, 0x8026f08, 0x8026c34, 0x8026bf0, 0x8027250, 0x8026960, 0x8027530):
    b = img.read(a, 4)
    print("%#x: %s  f32=%.6f  u32=%#x" % (a, b.hex(), struct.unpack('<f', b)[0], struct.unpack('<I', b)[0]))
b = img.read(0x829b010, 16)
print("0x829b010 table:", b.hex(), struct.unpack('<4f', b))
b = img.read(0x8bf0128, 8)
print("0x8bf0128 bytes:", b.hex())
