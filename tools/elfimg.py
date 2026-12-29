#!/usr/bin/env python3
"""Minimal PS5 SCE ELF reader (no section headers needed). Pure stdlib.

Used by the TTPC-PS5 RE tooling to map VAs, read dynamic tags, walk RELA relocations,
and decode Itanium C++ RTTI/vtables out of the PS5 eboot.
"""
import struct

PT_LOAD = 1
PT_DYNAMIC = 2
PT_TLS = 7

DT_NULL = 0
DT_NEEDED = 1
DT_PLTRELSZ = 2
DT_PLTGOT = 3
DT_HASH = 4
DT_STRTAB = 5
DT_SYMTAB = 6
DT_RELA = 7
DT_RELASZ = 8
DT_RELAENT = 9
DT_STRSZ = 10
DT_SYMENT = 11
DT_INIT = 12
DT_FINI = 13
DT_REL = 17
DT_RELSZ = 18
DT_PLTREL = 20
DT_JMPREL = 23
DT_INIT_ARRAY = 25
DT_INIT_ARRAYSZ = 27
DT_FINI_ARRAY = 26
DT_FINI_ARRAYSZ = 28
DT_GNU_HASH = 0x6FFFFEF5
DT_RELACOUNT = 0x6FFFFFF9

R_X86_64_RELATIVE = 8
R_X86_64_GLOB_DAT = 6
R_X86_64_JUMP_SLOT = 7
R_X86_64_64 = 1


class ElfImage:
    def __init__(self, path):
        self.path = path
        self.data = open(path, 'rb').read()
        e = struct.unpack_from('<16sHHIQQQIHHHHHH', self.data, 0)
        self.e_type = e[1]
        self.e_entry = e[4]
        self.e_phoff = e[5]
        self.e_phentsize = e[9]
        self.e_phnum = e[10]
        self.phdrs = []
        for i in range(self.e_phnum):
            p = struct.unpack_from('<IIQQQQQQ', self.data, self.e_phoff + i * self.e_phentsize)
            self.phdrs.append(dict(type=p[0], flags=p[1], off=p[2], va=p[3], pa=p[4], filesz=p[5], memsz=p[6], align=p[7]))
        self.loads = [p for p in self.phdrs if p['type'] == PT_LOAD]
        self.dyn_off = next((p['off'] for p in self.phdrs if p['type'] == PT_DYNAMIC), None)
        self.dyn_size = next((p['filesz'] for p in self.phdrs if p['type'] == PT_DYNAMIC), 0)
        self.tags = []
        self.tag_map = {}
        if self.dyn_off is not None:
            for i in range(self.dyn_size // 16):
                tag, val = struct.unpack_from('<qQ', self.data, self.dyn_off + i * 16)
                if tag == DT_NULL:
                    break
                self.tags.append((tag, val))
                self.tag_map.setdefault(tag, []).append(val)
        # NEAREST symbol table section boundaries (for diagnostics only)
        self.relas = None

    def tag(self, t, default=0):
        v = self.tag_map.get(t)
        return v[0] if v else default

    def va_to_off(self, va):
        for p in self.loads:
            if p['va'] <= va < p['va'] + p['filesz']:
                return p['off'] + (va - p['va'])
        return None

    def read(self, va, n):
        off = self.va_to_off(va)
        if off is None or off + n > len(self.data):
            # try zero-fill within memsz (bss)
            for p in self.loads:
                if p['va'] + p['filesz'] <= va < p['va'] + p['memsz']:
                    return b'\x00' * n
            return None
        return self.data[off:off + n]

    def u32(self, va):
        b = self.read(va, 4)
        return None if b is None else struct.unpack('<I', b)[0]

    def i32(self, va):
        b = self.read(va, 4)
        return None if b is None else struct.unpack('<i', b)[0]

    def u64(self, va):
        b = self.read(va, 8)
        return None if b is None else struct.unpack('<Q', b)[0]

    def cstr(self, va, maxlen=256):
        b = self.read(va, maxlen)
        if b is None:
            return None
        z = b.find(b'\x00')
        return b[:z if z >= 0 else maxlen].decode('ascii', 'replace')

    def iter_relas(self):
        """Yield (r_offset, r_type, r_sym, r_addend) for DT_RELA and DT_JMPREL."""
        if self.relas is not None:
            return self.relas
        out = []
        for base_tag, size_tag in ((DT_RELA, DT_RELASZ), (DT_JMPREL, DT_PLTRELSZ)):
            base = self.tag(base_tag)
            size = self.tag(size_tag)
            if not base or not size:
                continue
            off = self.va_to_off(base)
            if off is None:
                continue
            for i in range(size // 24):
                r_off, r_info, r_add = struct.unpack_from('<QQq', self.data, off + i * 24)
                out.append((r_off, r_info & 0xFFFFFFFF, r_info >> 32, r_add))
        self.relas = out
        return out
