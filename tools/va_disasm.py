#!/usr/bin/env python3
"""Disassemble a VA range of a sectionless PS5 ELF via llvm-objdump-18 (binary slice + --adjust-vma).

Usage: va_disasm.py <elf> <va> [bytes=64]
"""
import os
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from elfimg import ElfImage

img = ElfImage(sys.argv[1])
va = int(sys.argv[2], 0)
n = int(sys.argv[3], 0) if len(sys.argv) > 3 else 64
blob = img.read(va, n)
if blob is None:
    sys.exit(f"unmapped va {hex(va)}")
with tempfile.NamedTemporaryFile(suffix='.bin', delete=False) as f:
    f.write(blob)
    tmp = f.name
try:
    out = subprocess.run(['objdump', '-D', '-b', 'binary', '-m', 'i386:x86-64', '--adjust-vma', hex(va), tmp],
                         capture_output=True, text=True).stdout
    for line in out.splitlines():
        s = line.strip()
        if not s or s.startswith('0:') or s.startswith('Disassembly') or '/tmp/' in s or 'file format' in s or s.startswith('Disassembly of section'):
            continue
        print(line)
finally:
    os.unlink(tmp)
