import sys, struct
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
p = [q for q in img.loads if q['flags'] & 1][0]
blob = img.data[p['off']:p['off']+p['filesz']]; base = p['va']
targets = [int(x, 0) for x in sys.argv[1:]]
for tgt in targets:
    calls = []
    for i in range(len(blob)-5):
        if blob[i] == 0xE8:
            rel = struct.unpack_from('<i', blob, i+1)[0]
            if (base + i + 5 + rel) & 0xFFFFFFFFFFFFFFFF == tgt:
                calls.append(base+i)
    print("callers of %#x: %d %s" % (tgt, len(calls), [hex(c) for c in calls[:20]]))
