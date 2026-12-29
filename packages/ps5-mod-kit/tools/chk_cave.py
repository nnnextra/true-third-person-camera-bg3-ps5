import struct
d=open('/work/ttpc-ps5/dist/ttpc.elf','rb').read()
pat=bytes.fromhex("c5fa105014c5fa104818")
i=d.find(pat)
# cave VA = .text vaddr(0) + (i - 0x4000)
va = i - 0x4000
print("cave file off %#x va %#x" % (i, va))
code = d[i:i+0xa0]
print(code[:0x80].hex(' '))
# resolve rip-relative disp32 operands by pattern: find 0x80 0x3d, 0xc5 0xfa 0x10 0x05, 0xc5 0xf2 0x59 0x0d, 0xc5 0xf2 0x58 0x0d, 0xff 0x25
def scan(prefix):
    out=[]
    j=0
    while True:
        j=code.find(prefix, j)
        if j<0: break
        nxt=j+len(prefix)+4
        rel=struct.unpack_from('<i',code,nxt-4)[0]
        out.append((va+j, va+nxt+rel)); j+=1
    return out
for nm,pre in (('cmpb/cmp',bytes.fromhex('803d')),('vmovss',bytes.fromhex('c5fa1005')),('vmulss',bytes.fromhex('c5f2590d')),('vaddss',bytes.fromhex('c5f2580d')),('jmp',bytes.fromhex('ff25'))):
    print(nm, [(hex(a),hex(t)) for a,t in scan(pre)])
