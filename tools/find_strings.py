#!/usr/bin/env python3
"""Dump printable strings from a VA range of an ELF image.
Usage: find_strings.py <elf> <va_start> <va_end> [regex] [max]
"""
import re, sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from elfimg import ElfImage
img = ElfImage(sys.argv[1])
start, end = int(sys.argv[2], 0), int(sys.argv[3], 0)
rx = re.compile(sys.argv[4]) if len(sys.argv) > 4 else None
mx = int(sys.argv[5]) if len(sys.argv) > 5 else 500
pat = re.compile(rb'[\x20-\x7e]{4,}')
n = 0
for p in img.loads:
    lo, hi = max(start, p['va']), min(end, p['va'] + p['filesz'])
    if lo >= hi: continue
    blob = img.data[p['off'] + (lo - p['va']): p['off'] + (hi - p['va'])]
    for m in pat.finditer(blob):
        s = m.group(0).decode('ascii', 'replace')
        if rx and not rx.search(s): continue
        print(f"{hex(lo + m.start())}\t{s}")
        n += 1
        if n >= mx: sys.exit(0)
