import sys, re, struct
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
p = [q for q in img.loads if q['flags'] & 1][0]
blob = img.data[p['off']:p['off']+p['filesz']]; base = p['va']
n = len(blob)

def show(tag, hits, limit=12):
    print("%s: %d hits" % (tag, len(hits)))
    for h in hits[:limit]:
        seg = blob[h-6:h+24]
        print("  @%#x  %s" % (base+h, seg.hex(' ')))

# 1) movzx r32, word [r..]; mov word [r..], r16; cmp byte [r..], 0
pat = re.compile(rb'\x0f\xb7[\x00-\x3f][\x66\x44\x45]?\x89[\x00-\x3f][\x80\x41][\x38-\x3f]\x00')
hits=[m.start() for m in pat.finditer(blob)]
show("movzx/mov/cmp (HandleCameraInput callsite tail)", hits)
for h in hits[:12]:
    # find preceding call within 20 bytes
    for k in range(h-1, max(0,h-24), -1):
        if blob[k]==0xE8:
            rel=struct.unpack_from('<i',blob,k+1)[0]
            print("    call @%#x -> %#x" % (base+k, (base+k+5+rel)&0xFFFFFFFFFFFFFFFF)); break

# 2) movzx eax, word [rax]; test al, al  (HandleToggleInputMode callsite tail)
pat2 = re.compile(rb'\x0f\xb7[\x00-\x07]\x84\xc0')
hits2=[m.start() for m in pat2.finditer(blob)]
print("movzx/test (toggle tail):", len(hits2))
for h in hits2[:12]:
    ok=False
    for k in range(h-1, max(0,h-16), -1):
        if blob[k]==0xE8:
            rel=struct.unpack_from('<i',blob,k+1)[0]
            print("  call @%#x -> %#x | %s" % (base+k, (base+k+5+rel)&0xFFFFFFFFFFFFFFFF, blob[k:k+24].hex(' ')))
            ok=True; break
    if not ok:
        print("  tail @%#x no call before: %s" % (base+h, blob[h-8:h+16].hex(' ')))

# 3) cmp byte [reg+0x254], 0 after a call (AfterUpdateCameraZoom)
pat3 = re.compile(rb'\x80[\xb8-\xbf]\x54\x02\x00\x00\x00')
hits3=[m.start() for m in pat3.finditer(blob)]
print("cmp byte [reg+0x254],0 (AfterUpdateCameraZoom tail):", len(hits3))
for h in hits3[:12]:
    for k in range(h-1, max(0,h-16), -1):
        if blob[k]==0xE8:
            rel=struct.unpack_from('<i',blob,k+1)[0]
            print("  call @%#x -> %#x | %s" % (base+k, (base+k+5+rel)&0xFFFFFFFFFFFFFFFF, blob[k:k+24].hex(' '))); break

# 4) 48 8B CF E8 ?? ?? ?? ?? E9 (SetDefaultZoom callsite prefix)
pat4 = re.compile(rb'\x48\x8b\xcf\xe8....\xe9')
hits4=[m.start() for m in pat4.finditer(blob)]
print("48 8b cf e8..e9 (SetDefaultZoom prefix):", len(hits4), [hex(base+h) for h in hits4[:10]])

# 5) 48 8b 46 70 4c 8d 45 90 (UpdateCameraPitch)
pat5 = re.compile(rb'\x48\x8b\x46\x70\x4c\x8d\x45\x90')
hits5=[m.start() for m in pat5.finditer(blob)]
print("48 8b 46 70 4c 8d 45 90 (UpdateCameraPitch):", len(hits5), [hex(base+h) for h in hits5[:10]])
