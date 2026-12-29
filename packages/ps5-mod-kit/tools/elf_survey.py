#!/usr/bin/env python3
"""Survey a PS5 SCE ELF (no section headers): segments, dynamic tags, relocation stats, keyword strings.

Usage: python3 tools/elf_survey.py <elf> [keyword ...]
Run inside the SDK container:
  ttpc-ps5/scripts/sdk-build.sh python3 tools/elf_survey.py /data/ps5/BG3_Camera/eboot.bin
"""
import re
import sys
import os

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from elfimg import ElfImage, DT_RELA, DT_RELASZ, DT_RELACOUNT, DT_JMPREL, DT_PLTRELSZ, DT_INIT, DT_FINI, DT_INIT_ARRAY, DT_INIT_ARRAYSZ, DT_SYMTAB, DT_STRTAB, DT_STRSZ, DT_HASH, DT_GNU_HASH, DT_RELAENT, DT_PLTGOT, DT_REL, DT_RELSZ


def main():
    path = sys.argv[1]
    keywords = sys.argv[2:]
    img = ElfImage(path)

    print(f"== {path} ({len(img.data)} bytes) type={hex(img.e_type)} entry={hex(img.e_entry)} phnum={img.e_phnum}")
    print("== program headers")
    for p in img.phdrs:
        print(f"  type={hex(p['type']):>12s} off={hex(p['off']):>10s} va={hex(p['va']):>10s} "
              f"filesz={hex(p['filesz']):>10s} memsz={hex(p['memsz']):>10s} flags={p['flags']} align={hex(p['align'])}")

    print("== dynamic tags of interest")
    for name, t in (('REL', DT_REL), ('RELSZ', DT_RELSZ), ('RELA', DT_RELA), ('RELASZ', DT_RELASZ), ('RELAENT', DT_RELAENT),
                    ('RELACOUNT', DT_RELACOUNT), ('JMPREL', DT_JMPREL), ('PLTRELSZ', DT_PLTRELSZ), ('PLTGOT', DT_PLTGOT),
                    ('INIT', DT_INIT), ('FINI', DT_FINI), ('INIT_ARRAY', DT_INIT_ARRAY), ('INIT_ARRAYSZ', DT_INIT_ARRAYSZ),
                    ('SYMTAB', DT_SYMTAB), ('STRTAB', DT_STRTAB), ('STRSZ', DT_STRSZ), ('HASH', DT_HASH), ('GNU_HASH', DT_GNU_HASH)):
        if t in img.tag_map:
            print(f"  {name:12s} {hex(img.tag(t))}")
    print(f"  NEEDED count: {len(img.tag_map.get(1, []))}")

    relas = img.iter_relas()
    from collections import Counter
    c = Counter(r[1] for r in relas)
    print(f"== relocations: {len(relas)} total, by type: {dict(c)}")
    rel_count = sum(1 for r in relas if r[1] == 8)
    print(f"   RELATIVE: {rel_count}")

    if not keywords:
        return

    pat = re.compile(rb'[\x20-\x7e]{4,}')
    for p in img.loads:
        if p['flags'] & 1 or not (p['flags'] & 4):
            continue
        blob = img.data[p['off']:p['off'] + p['filesz']]
        base = p['va']
        hits = 0
        for m in pat.finditer(blob):
            txt = m.group(0)
            if any(k.encode() in txt for k in keywords):
                hits += 1
                if hits <= 300:
                    print(f"  {hex(base + m.start()):>10s}  {txt[:200].decode('ascii', 'replace')}")
        print(f"== segment va={hex(base)} flags={p['flags']}: {hits} keyword strings")


if __name__ == '__main__':
    main()
