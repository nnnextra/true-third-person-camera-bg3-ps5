#!/usr/bin/env python3
"""Byte-pattern scanner for PS5 ELF (hex with ?? wildcards), regex-based.

Usage: patfind.py <elf> <pattern> [pattern ...]
Prints VA of every match in executable segments + surrounding bytes.
"""
import re, sys, os, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from elfimg import ElfImage

def pat_to_regex(pat):
    toks = pat.split()
    out = bytearray()
    for t in toks:
        if t in ('??', '?'):
            out += b'.'
        elif '?' in t:
            # nibble wildcards: build char class-ish via regex
            hi = t[0]; lo = t[1]
            out += ('[\\x%02x-\\x%02x]' % (int(hi + '0', 16), int(hi + 'f', 16))).encode() if hi != '?' else b'.'
            if lo != '?':
                # combine both: rebuild as two-char regex
                out = out[:-len(('[\\x%02x-\\x%02x]' % (int(hi + '0', 16), int(hi + 'f', 16))).encode())] if hi != '?' else out[:-1]
                cand = [b for b in range(256) if ('%02x' % b)[0] == hi.lower() or hi == '?']
                cand = [b for b in cand if ('%02x' % b)[1] == lo.lower() or lo == '?']
                out += b'(?:' + b'|'.join(b'\\x%02x' % b for b in cand) + b')'
        else:
            out += b'\\x' + t.encode()
    return re.compile(bytes(out), re.DOTALL)

def main():
    img = ElfImage(sys.argv[1])
    for pat in sys.argv[2:]:
        rx = pat_to_regex(pat)
        print(f"PATTERN {pat}")
        total = 0
        for p in img.loads:
            if not (p['flags'] & 1):
                continue
            blob = img.data[p['off']:p['off'] + p['filesz']]
            base = p['va']
            for m in rx.finditer(blob):
                va = base + m.start()
                print(f"  match @ {va:#x}  bytes: {img.read(va, len(pat.split()) + 8).hex(' ')}")
                total += 1
                if total > 40:
                    print("  ... (more)")
                    break
            if total > 40:
                break
        if total == 0:
            print("  (no match)")

if __name__ == '__main__':
    main()
