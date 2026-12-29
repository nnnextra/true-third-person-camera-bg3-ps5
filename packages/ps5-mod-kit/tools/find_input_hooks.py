import sys, os, struct, re
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
p = [q for q in img.loads if q['flags'] & 1][0]
blob = img.data[p['off']:p['off']+p['filesz']]; base = p['va']

# A) PS5 analogue of the Windows HandleCameraInput call-site pattern:
#    E8 rel32 ; ... ; 0F B7 /r (movzx r16) ; ... ; 66 89 /r (mov word) ; ... ; 80 3? 00 (cmp byte [r],0)
print("== A) call-site pattern candidates (movzx r16; mov word [r],r16; cmp byte [r],0)")
rx = re.compile(rb'\xe8(.{4}).{0,24}?\x0f\xb7(.).{0,24}?\x66\x89(.).{0,24}?\x80[\x38\x39\x3a\x3b\x3c\x3d\x3e\x3f]\x00', re.DOTALL)
hits = []
for m in rx.finditer(blob):
    off = m.start()
    rel = struct.unpack_from('<i', blob, off+1)[0]
    tgt = (base + off + 5 + rel) & 0xFFFFFFFFFFFFFFFF
    hits.append((base + off, tgt))
print("count:", len(hits))
for va, tgt in hits[:40]:
    print("  call-site @ %#x -> HandleCameraInput? %#x" % (va, tgt))

# B) movsx/movzx word ptr [reg+0x168] sites (HandleToggleInputMode reads nativePlayerId at unkContext+0x168)
print("== B) [reg+0x168] word accesses")
pat = bytes.fromhex('68 01 00 00')
res = []
for m in re.finditer(re.escape(pat), blob):
    o = m.start()
    # look back up to 6 bytes for 0F BF / 0F B7 / 8B etc with disp32 modrm (mod=10)
    for k in range(1, 8):
        if o - k < 0: continue
        b = blob[o-k]
        if b in (0x0f,) and k >= 2 and blob[o-k+1] in (0xbf, 0xb7, 0xaf, 0xbe):
            res.append(base + o - k); break
        if b in (0x8b, 0x89, 0xc7, 0x3b, 0x39) and (blob[o-k+1] & 0xC7) == 0x80:
            res.append(base + o - k); break
print("count:", len(res))
# show those with cmp imm 0xC0 within +-120 bytes
for va in res[:200]:
    off = va - base
    chunk = blob[max(0,off-60):off+120]
    if b'\xc0' in chunk:
        pass
# narrow: look for 'cmp r/m32, 0xC0' = 81 /7 with rm or 83 f8 c0 etc near these
cand = []
for va in res:
    off = va - base
    win = blob[off-80:off+80]
    if re.search(rb'\x81[\xf8-\xff]\xc0\x00\x00\x00', win) or re.search(rb'\x81[\x78-\x7f].\xc0\x00\x00\x00', win) or re.search(rb'\x83[\xf8-\xff]\xc0', win):
        cand.append(va)
print("with cmp 0xC0 nearby:", [hex(x) for x in cand[:40]])
