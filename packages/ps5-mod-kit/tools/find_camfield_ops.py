import sys, struct
sys.path.insert(0, '/work/ttpc-ps5/tools')
from elfimg import ElfImage
img = ElfImage('/data/ps5/BG3_Camera/eboot.bin')
p = [q for q in img.loads if q['flags'] & 1][0]
blob = img.data[p['off']:p['off']+p['filesz']]; base = p['va']
fields = {0x9C:'9C', 0xA0:'A0', 0xA4:'A4', 0xAC:'AC', 0xA8:'A8'}
res = {k: [] for k in fields}
for k, d in ((k, struct.pack('<I', k)) for k in fields):
    i = 0
    while True:
        i = blob.find(d, i)
        if i < 0: break
        # VEX2 instruction: C5 [..] op modrm(80-BF, rm!=4) disp32
        if i >= 4 and blob[i-4] == 0xC5:
            modrm = blob[i-1]; op = blob[i-2]
            if 0x80 <= modrm <= 0xBF and (modrm & 7) != 4:
                res[k].append((base + i - 4, op))
        # VEX3 instruction: C4 [..] [..] op modrm disp32
        if i >= 5 and blob[i-5] == 0xC4:
            modrm = blob[i-1]; op = blob[i-2]
            if 0x80 <= modrm <= 0xBF and (modrm & 7) != 4:
                res[k].append((base + i - 5, op))
        # legacy SSE: F3 0F op modrm disp32
        if i >= 5 and blob[i-5] == 0xF3 and blob[i-4] == 0x0F:
            modrm = blob[i-1]
            if 0x80 <= modrm <= 0xBF and (modrm & 7) != 4:
                res[k].append((base + i - 5, blob[i-2]))
        i += 1
for k in fields:
    print(hex(k), len(res[k]), [(hex(a), hex(op)) for a,op in res[k][:25]])
# tight clusters: 9C/A0/A4/AC within 0x200
allpts = sorted([(a, fields[k], op) for k in fields for a, op in res[k]])
out=[]
for i in range(len(allpts)):
    fs = {allpts[i][1]}
    j = i+1
    while j < len(allpts) and allpts[j][0] - allpts[i][0] <= 0x180:
        fs.add(allpts[j][1]); j += 1
    if {'9C','AC'} <= fs or {'A4','AC'} <= fs or {'9C','A0','A4'} <= fs or len(fs) >= 4:
        out.append((allpts[i][0], fs))
last=-1
for a, fs in out:
    if a - last < 0x180: continue
    last=a
    print("cluster @ %#x fields=%s" % (a, sorted(fs)))
