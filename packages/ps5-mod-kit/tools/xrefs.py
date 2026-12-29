#!/usr/bin/env python3
"""Heuristic RIP-relative xref scanner for x86-64 PS5 ELF images.

Finds instructions whose RIP-relative memory operand resolves to one of the given target VAs.
(No full disassembler needed: checks ModRM mod=00 rm=101 / SIB base=101 patterns.)

Usage: xrefs.py <elf> <target_va> [target_va ...]
"""
import struct
import sys
import os

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from elfimg import ElfImage


def text_segments(img):
    for p in img.loads:
        if p['flags'] & 1:  # executable
            yield p


def scan(img, targets, max_hits=200):
    hits = []
    for p in text_segments(img):
        blob = img.data[p['off']:p['off'] + p['filesz']]
        base = p['va']
        n = len(blob)
        for pos in range(1, n - 4):
            # instruction ends after disp32 at pos+4; operand byte before disp
            m = blob[pos - 1]
            if (m & 0xC7) != 0x05:
                continue
            disp = struct.unpack_from('<i', blob, pos)[0]
            end_va = base + pos + 4
            tgt = (end_va + disp) & 0xFFFFFFFFFFFFFFFF
            if tgt in targets:
                hits.append((base + pos - 1, tgt))
                if len(hits) >= max_hits:
                    return hits
    return hits


def main():
    img = ElfImage(sys.argv[1])
    targets = {int(a, 0) for a in sys.argv[2:]}
    hits = scan(img, targets)
    for va, tgt in hits:
        print(f"xref at {hex(va)} -> {hex(tgt)}   bytes: {img.read(va, 10).hex(' ')}")


if __name__ == '__main__':
    main()
