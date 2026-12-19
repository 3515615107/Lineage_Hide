#!/usr/bin/env python3
"""rename_symbol.py

Python port of rename_symbol.cpp.

Automatically locates a defined symbol in an ELF shared object and renames
its name bytes in place (same length, no offset/size changes), without
breaking dynamic-linker symbol lookups. Supports:
  - ELF32 and ELF64, little-endian (Android ABIs)
  - GNU hash (.gnu.hash): keeps the same bucket, updates chain hash + bloom
  - SysV hash (.hash): moves the symbol to the new bucket chain
  - .dynsym and .symtab (so file-based symbol scans also stop matching)
  - stripped libraries that have no .symtab
  - libraries with no section headers (as long as PT_DYNAMIC is intact)

Default target symbol is DuckDetector's libstagefright signature:
  _ZN7android15ANetworkSession10threadLoopEv
"""

import errno as errno_mod
import os
import sys
import time

DEFAULT_SYMBOL = b"_ZN7android15ANetworkSession10threadLoopEv"

MASK64 = 0xFFFFFFFFFFFFFFFF
MASK32 = 0xFFFFFFFF


class Rng:
    def __init__(self, seed: int):
        self.state = (seed if seed else 0x9E3779B97F4A7C15) & MASK64

    def next(self) -> int:
        x = self.state
        x ^= x >> 12
        x &= MASK64
        x ^= (x << 25) & MASK64
        x ^= x >> 27
        x &= MASK64
        self.state = x
        return (x * 0x2545F4914F6CDD1D) & MASK64


class Section:
    __slots__ = ("name", "type", "flags", "addr", "offset", "size",
                 "link", "info", "align", "entsize")

    def __init__(self):
        self.name = 0
        self.type = 0
        self.flags = 0
        self.addr = 0
        self.offset = 0
        self.size = 0
        self.link = 0
        self.info = 0
        self.align = 0
        self.entsize = 0


class Segment:
    __slots__ = ("offset", "vaddr", "filesz", "memsz")

    def __init__(self, offset=0, vaddr=0, filesz=0, memsz=0):
        self.offset = offset
        self.vaddr = vaddr
        self.filesz = filesz
        self.memsz = memsz


class ElfImage:
    def __init__(self, data: bytearray):
        self.data = data
        self.is64 = False
        self.sym_size = 0
        self.shdr_size = 0
        self.phdr_size = 0
        self.word_size = 0

        # Section headers (may be absent).
        self.sections = []
        self.has_sections = False

        # Program headers / PT_LOAD.
        self.loads = []
        self.has_dynamic = False
        self.dynamic_off = 0
        self.dynamic_size = 0

        # Dynamic table resolved file locations.
        self.has_dynsym = False
        self.dynsym_off = 0
        self.dynsym_count = 0
        self.dynsym_entsize = 0
        self.has_dynstr = False
        self.dynstr_off = 0
        self.dynstr_size = 0

        self.has_gnu_hash = False
        self.gnu_hash_off = 0
        self.gnu_nbuckets = 0
        self.gnu_symoffset = 0
        self.gnu_bloom_size = 0
        self.gnu_bloom_shift = 0
        self.gnu_bloom_off = 0
        self.gnu_buckets_off = 0
        self.gnu_chain_off = 0

        self.has_sysv_hash = False
        self.sysv_hash_off = 0
        self.sysv_nbuckets = 0
        self.sysv_nchain = 0
        self.sysv_buckets_off = 0
        self.sysv_chains_off = 0

        self.parse()

    def in_range(self, off: int, length: int) -> bool:
        return 0 <= off <= len(self.data) and 0 <= length <= len(self.data) - off

    def u16(self, off: int) -> int:
        if not self.in_range(off, 2):
            raise RuntimeError("ELF truncated (u16)")
        return self.data[off] | (self.data[off + 1] << 8)

    def u32(self, off: int) -> int:
        if not self.in_range(off, 4):
            raise RuntimeError("ELF truncated (u32)")
        return (self.data[off] |
                (self.data[off + 1] << 8) |
                (self.data[off + 2] << 16) |
                (self.data[off + 3] << 24))

    def u64(self, off: int) -> int:
        lo = self.u32(off)
        hi = self.u32(off + 4)
        return lo | (hi << 32)

    def w32(self, off: int, v: int) -> None:
        if not self.in_range(off, 4):
            raise RuntimeError("ELF truncated (w32)")
        self.data[off] = v & 0xFF
        self.data[off + 1] = (v >> 8) & 0xFF
        self.data[off + 2] = (v >> 16) & 0xFF
        self.data[off + 3] = (v >> 24) & 0xFF

    def w64(self, off: int, v: int) -> None:
        self.w32(off, v & 0xFFFFFFFF)
        self.w32(off + 4, (v >> 32) & 0xFFFFFFFF)

    def read_word(self, off: int) -> int:
        if self.is64:
            return self.u64(off)
        return self.u32(off)

    def write_word(self, off: int, v: int) -> None:
        if self.is64:
            self.w64(off, v)
        else:
            self.w32(off, v & 0xFFFFFFFF)

    def vaddr_to_offset(self, va: int, length: int = 1) -> int:
        for seg in self.loads:
            if (va >= seg.vaddr and length <= seg.filesz and
                    (va - seg.vaddr) <= seg.filesz - length):
                off = seg.offset + (va - seg.vaddr)
                if (off <= len(self.data) and
                        length <= len(self.data) - int(off)):
                    return off
        return -1

    def parse(self) -> None:
        data = self.data
        if (len(data) < 16 or data[0] != 0x7F or data[1] != ord('E') or
                data[2] != ord('L') or data[3] != ord('F')):
            raise RuntimeError("not an ELF file")
        if data[4] != 1 and data[4] != 2:
            raise RuntimeError("unsupported ELF class")
        if data[5] != 1:
            raise RuntimeError("only little-endian ELF is supported")
        self.is64 = data[4] == 2
        self.sym_size = 24 if self.is64 else 16
        self.shdr_size = 64 if self.is64 else 40
        self.phdr_size = 56 if self.is64 else 32
        self.word_size = 8 if self.is64 else 4

        if len(data) < (64 if self.is64 else 52):
            raise RuntimeError("ELF header truncated")

        if self.is64:
            phoff = self.u64(0x20)
            phentsize = self.u16(0x36)
            phnum = self.u16(0x38)
            shoff = self.u64(0x28)
            shentsize = self.u16(0x3A)
            shnum = self.u16(0x3C)
        else:
            phoff = self.u32(0x1C)
            phentsize = self.u16(0x2A)
            phnum = self.u16(0x2C)
            shoff = self.u32(0x20)
            shentsize = self.u16(0x2E)
            shnum = self.u16(0x30)

        # Program headers.
        if phnum > 0:
            if phentsize < self.phdr_size:
                raise RuntimeError("bad e_phentsize")
            if phoff > len(data) or phnum > (len(data) - phoff) // phentsize:
                raise RuntimeError("program headers out of bounds")
            for i in range(phnum):
                p = phoff + i * phentsize
                ptype = self.u32(p)
                if self.is64:
                    offset = self.u64(p + 8)
                    vaddr = self.u64(p + 16)
                    filesz = self.u64(p + 32)
                    memsz = self.u64(p + 40)
                else:
                    offset = self.u32(p + 4)
                    vaddr = self.u32(p + 8)
                    filesz = self.u32(p + 16)
                    memsz = self.u32(p + 20)
                if ptype == 1:
                    self.loads.append(Segment(offset, vaddr, filesz, memsz))
                if ptype == 2:
                    self.has_dynamic = True
                    self.dynamic_off = offset
                    self.dynamic_size = filesz

        # Section headers.
        if shoff != 0 and shnum != 0:
            if shentsize < self.shdr_size:
                raise RuntimeError("bad e_shentsize")
            if shoff > len(data) or shnum > (len(data) - shoff) // shentsize:
                raise RuntimeError("section headers out of bounds")
            self.sections = []
            for i in range(shnum):
                p = shoff + i * shentsize
                s = Section()
                s.name = self.u32(p)
                s.type = self.u32(p + 4)
                if self.is64:
                    s.flags = self.u64(p + 8)
                    s.addr = self.u64(p + 16)
                    s.offset = self.u64(p + 24)
                    s.size = self.u64(p + 32)
                    s.link = self.u32(p + 40)
                    s.info = self.u32(p + 44)
                    s.align = self.u64(p + 48)
                    s.entsize = self.u64(p + 56)
                else:
                    s.flags = self.u32(p + 8)
                    s.addr = self.u32(p + 12)
                    s.offset = self.u32(p + 16)
                    s.size = self.u32(p + 20)
                    s.link = self.u32(p + 24)
                    s.info = self.u32(p + 28)
                    s.align = self.u32(p + 32)
                    s.entsize = self.u32(p + 36)
                self.sections.append(s)
            self.has_sections = True

        # Dynamic section.
        dt_hash = 0
        dt_strtab = 0
        dt_symtab = 0
        dt_strsz = 0
        dt_syment = 0
        dt_gnu_hash = 0
        if (self.has_dynamic and self.dynamic_off <= len(data) and
                self.dynamic_size <= len(data) - self.dynamic_off):
            ent = 16 if self.is64 else 8
            p = self.dynamic_off
            end = self.dynamic_off + self.dynamic_size
            while p + ent <= end:
                if self.is64:
                    tag = self.u64(p)
                    val = self.u64(p + 8)
                else:
                    tag = self.u32(p)
                    val = self.u32(p + 4)
                if tag == 0:
                    break
                if tag == 4:
                    dt_hash = val
                elif tag == 5:
                    dt_strtab = val
                elif tag == 6:
                    dt_symtab = val
                elif tag == 10:
                    dt_strsz = val
                elif tag == 11:
                    dt_syment = val
                elif tag == 0x6FFFFEF5:
                    dt_gnu_hash = val
                p += ent

        # Locate dynsym / dynstr from dynamic tags or section headers.
        dynsym_sec = -1
        dynstr_sec = -1
        for i, sec in enumerate(self.sections):
            if sec.type == 11 and dynsym_sec == -1:
                dynsym_sec = i
            if sec.type == 3 and dynstr_sec == -1:
                dynstr_sec = i
        if dynsym_sec != -1 and self.sections[dynsym_sec].link < len(self.sections):
            dynstr_sec = self.sections[dynsym_sec].link

        if dt_symtab != 0:
            off = self.vaddr_to_offset(dt_symtab)
            if off == -1:
                raise RuntimeError("DT_SYMTAB not in PT_LOAD")
            self.has_dynsym = True
            self.dynsym_off = off
        elif dynsym_sec != -1:
            self.has_dynsym = True
            self.dynsym_off = self.sections[dynsym_sec].offset

        if dt_strtab != 0:
            off = self.vaddr_to_offset(dt_strtab)
            if off == -1:
                raise RuntimeError("DT_STRTAB not in PT_LOAD")
            self.has_dynstr = True
            self.dynstr_off = off
            if dt_strsz != 0:
                self.dynstr_size = dt_strsz
            elif dynstr_sec != -1:
                self.dynstr_size = self.sections[dynstr_sec].size
        elif dynstr_sec != -1:
            self.has_dynstr = True
            self.dynstr_off = self.sections[dynstr_sec].offset
            self.dynstr_size = self.sections[dynstr_sec].size

        if self.has_dynsym:
            if dt_syment != 0:
                self.dynsym_entsize = dt_syment
            elif dynsym_sec != -1:
                self.dynsym_entsize = self.sections[dynsym_sec].entsize
            else:
                self.dynsym_entsize = self.sym_size
            if self.dynsym_entsize != self.sym_size:
                raise RuntimeError("unexpected ELF symbol entry size")
        if self.has_dynstr:
            if (self.dynstr_off > len(data) or
                    self.dynstr_size > len(data) - self.dynstr_off):
                raise RuntimeError("dynamic string table out of bounds")

        # Hash tables.
        if dt_gnu_hash != 0:
            off = self.vaddr_to_offset(dt_gnu_hash, 16)
            if off == -1:
                raise RuntimeError("DT_GNU_HASH not in PT_LOAD")
            self.has_gnu_hash = True
            self.gnu_hash_off = off
        else:
            for s in self.sections:
                if s.type == 0x6FFFFFF6 and s.size >= 16:  # SHT_GNU_HASH
                    self.has_gnu_hash = True
                    self.gnu_hash_off = s.offset
                    break
        if dt_hash != 0:
            off = self.vaddr_to_offset(dt_hash, 8)
            if off == -1:
                raise RuntimeError("DT_HASH not in PT_LOAD")
            self.has_sysv_hash = True
            self.sysv_hash_off = off
        else:
            for s in self.sections:
                if s.type == 5 and s.size >= 8:  # SHT_HASH
                    self.has_sysv_hash = True
                    self.sysv_hash_off = s.offset
                    break

        if self.has_sysv_hash:
            if not self.in_range(self.sysv_hash_off, 8):
                raise RuntimeError("SYSV hash header out of bounds")
            self.sysv_nbuckets = self.u32(self.sysv_hash_off)
            self.sysv_nchain = self.u32(self.sysv_hash_off + 4)
            if self.sysv_nbuckets == 0 or self.sysv_nchain == 0:
                self.has_sysv_hash = False
            else:
                need = (8 + self.sysv_nbuckets * 4 + self.sysv_nchain * 4)
                if need > len(data) - self.sysv_hash_off:
                    raise RuntimeError("SYSV hash table out of bounds")
                self.sysv_buckets_off = self.sysv_hash_off + 8
                self.sysv_chains_off = self.sysv_buckets_off + self.sysv_nbuckets * 4

        if self.has_gnu_hash:
            if not self.in_range(self.gnu_hash_off, 16):
                raise RuntimeError("GNU hash header out of bounds")
            self.gnu_nbuckets = self.u32(self.gnu_hash_off)
            self.gnu_symoffset = self.u32(self.gnu_hash_off + 4)
            self.gnu_bloom_size = self.u32(self.gnu_hash_off + 8)
            self.gnu_bloom_shift = self.u32(self.gnu_hash_off + 12)
            if self.gnu_nbuckets == 0 or self.gnu_bloom_size == 0 or self.word_size == 0:
                raise RuntimeError("invalid GNU hash header")
            bloom_bytes = self.gnu_bloom_size * self.word_size
            buckets_bytes = self.gnu_nbuckets * 4
            off = self.gnu_hash_off + 16
            if bloom_bytes > len(data) - off:
                raise RuntimeError("GNU hash bloom out of bounds")
            self.gnu_bloom_off = off
            off += bloom_bytes
            if buckets_bytes > len(data) - off:
                raise RuntimeError("GNU hash buckets out of bounds")
            self.gnu_buckets_off = off
            off += buckets_bytes
            self.gnu_chain_off = off

        # Determine dynsym count.
        count_set = False
        if self.has_dynsym and dynsym_sec != -1:
            s = self.sections[dynsym_sec]
            if s.entsize == self.sym_size and s.size > 0 and s.size % self.sym_size == 0:
                self.dynsym_count = s.size // self.sym_size
                count_set = True
        if not count_set and self.has_sysv_hash:
            self.dynsym_count = self.sysv_nchain
            count_set = True
        if not count_set and self.has_gnu_hash:
            # Derive dynsym count from GNU hash bucket chains.
            max_index = (self.gnu_symoffset - 1) if self.gnu_symoffset > 0 else 0
            max_chain_entries = 0
            if self.gnu_chain_off <= len(data):
                max_chain_entries = (len(data) - self.gnu_chain_off) // 4
            for b in range(self.gnu_nbuckets):
                n = self.u32(self.gnu_buckets_off + b * 4)
                if n < self.gnu_symoffset:
                    continue
                steps = 0
                while (n >= self.gnu_symoffset and
                       (n - self.gnu_symoffset) < max_chain_entries and
                       steps <= max_chain_entries):
                    if n > max_index:
                        max_index = n
                    ch = self.u32(self.gnu_chain_off + (n - self.gnu_symoffset) * 4)
                    if ch & 1:
                        break
                    n += 1
                    steps += 1
            self.dynsym_count = max_index + 1
            count_set = True
        if self.has_dynsym:
            if not count_set or self.dynsym_count == 0:
                raise RuntimeError("unable to determine dynamic symbol count")
            if (self.dynsym_off > len(data) or
                    self.dynsym_count > (len(data) - self.dynsym_off) // self.sym_size):
                raise RuntimeError("dynamic symbol table out of bounds")
            if self.has_gnu_hash and self.dynsym_count > self.gnu_symoffset:
                chain_entries = self.dynsym_count - self.gnu_symoffset
                if chain_entries > (len(data) - self.gnu_chain_off) // 4:
                    raise RuntimeError("GNU hash chain out of bounds")

    def symbol_name_at(self, str_off: int, str_size: int, name_off: int,
                       target: bytes) -> bool:
        if name_off >= str_size:
            return False
        abs_off = str_off + name_off
        if abs_off >= len(self.data):
            return False
        avail = len(self.data) - abs_off
        limit = str_size - name_off
        if avail > limit:
            avail = limit
        nul = self.data.find(b"\x00", abs_off, abs_off + avail)
        if nul < 0:
            return False
        length = nul - abs_off
        return length == len(target) and self.data[abs_off:nul] == target

    def cstr_exists(self, str_off: int, str_size: int, s: bytes) -> bool:
        if not s or str_off > len(self.data) or str_size > len(self.data) - str_off:
            return False
        base = str_off
        end = str_off + str_size
        pos = 0
        first = s[:1]
        while pos < str_size:
            hit = self.data.find(first, base + pos, end)
            if hit < 0:
                return False
            at = hit - base
            if (at + len(s) + 1 <= str_size and
                    self.data[base + at:base + at + len(s)] == s and
                    self.data[base + at + len(s)] == 0 and
                    (at == 0 or self.data[base + at - 1] == 0)):
                return True
            pos = at + 1
        return False


def gnu_hash(s: bytes) -> int:
    h = 5381
    for c in s:
        h = (h * 33 + c) & MASK32
    return h


def elf_hash(s: bytes) -> int:
    h = 0
    for c in s:
        h = ((h << 4) + c) & MASK32
        g = h & 0xF0000000
        if g:
            h ^= g >> 24
        h &= ~g & MASK32
    return h


def make_seed(symbol: bytes) -> int:
    seed = (0x9E3779B97F4A7C15 ^ gnu_hash(symbol) ^
            ((len(symbol) & MASK64) << 32)) & MASK64

    try:
        fd = os.open("/dev/urandom", os.O_RDONLY | os.O_CLOEXEC)
    except OSError:
        fd = -1
    if fd >= 0:
        try:
            buf = bytearray()
            while len(buf) < 8:
                try:
                    chunk = os.read(fd, 8 - len(buf))
                except InterruptedError:
                    continue
                if not chunk:
                    break
                buf.extend(chunk)
            if len(buf) == 8:
                seed ^= int.from_bytes(buf, "little")
        finally:
            os.close(fd)

    now_ns = time.time_ns()
    seed ^= (now_ns // 1_000_000_000) & MASK64
    seed ^= ((now_ns % 1_000_000_000) << 20) & MASK64
    seed ^= os.getpid() & MASK64
    return seed & MASK64


def make_random_name(rng: Rng, length: int) -> bytes:
    alphabet = b"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"
    out = bytearray(length)
    for i in range(length):
        out[i] = alphabet[rng.next() % len(alphabet)]
    return bytes(out)


def read_dynsym_entry(elf: ElfImage, entry_off: int):
    """Read an ELF symbol's name offset, section index, and value."""
    st_name = elf.u32(entry_off)
    if elf.is64:
        st_shndx = elf.u16(entry_off + 6)
        st_value = elf.u64(entry_off + 8)
    else:
        st_value = elf.u32(entry_off + 4)
        st_shndx = elf.u16(entry_off + 14)
    return st_name, st_shndx, st_value


def update_gnu_hash_for_symbol(elf: ElfImage, sym_index: int,
                               old_name: bytes, old_hash: int,
                               new_name: bytes, new_hash: int) -> None:
    old_bucket = old_hash % elf.gnu_nbuckets
    new_bucket = new_hash % elf.gnu_nbuckets
    if old_bucket != new_bucket:
        raise RuntimeError("internal error: GNU hash bucket mismatch")
    if sym_index < elf.gnu_symoffset:
        # Symbol is below the GNU hash range: it is not discoverable via GNU hash.
        return
    chain_index = sym_index - elf.gnu_symoffset
    if chain_index >= (len(elf.data) - elf.gnu_chain_off) // 4:
        raise RuntimeError("GNU hash chain index out of bounds")
    chain_pos = elf.gnu_chain_off + chain_index * 4
    old_chain = elf.u32(chain_pos)
    if (old_chain & ~1 & MASK32) != (old_hash & ~1 & MASK32):
        raise RuntimeError("GNU hash chain entry does not match the symbol name")

    # Validate bloom filter formula with the old hash.
    bits = elf.word_size * 8

    def bloom_parts(h: int):
        wi = ((h // bits) % elf.gnu_bloom_size)
        b1 = h % bits
        b2 = (h >> elf.gnu_bloom_shift) % bits
        mask = (1 << b1) | (1 << b2)
        return wi, mask

    old_wi, old_mask = bloom_parts(old_hash)
    new_wi, new_mask = bloom_parts(new_hash)
    old_bloom_pos = elf.gnu_bloom_off + old_wi * elf.word_size
    if not elf.in_range(old_bloom_pos, elf.word_size):
        raise RuntimeError("GNU hash bloom entry out of bounds")
    old_word = elf.read_word(old_bloom_pos)
    if (old_word & old_mask) != old_mask:
        raise RuntimeError("GNU hash bloom filter does not match the old symbol")

    # Update chain entry: new hash, preserving the end-of-chain bit.
    new_chain = (new_hash & ~1 & MASK32) | (old_chain & 1)
    elf.w32(chain_pos, new_chain)

    # OR the new name's bloom bits into the bloom word.
    new_bloom_pos = elf.gnu_bloom_off + new_wi * elf.word_size
    if not elf.in_range(new_bloom_pos, elf.word_size):
        raise RuntimeError("GNU hash bloom entry out of bounds")
    new_word = elf.read_word(new_bloom_pos)
    new_word |= new_mask
    elf.write_word(new_bloom_pos, new_word)
    del old_name, new_name


def update_sysv_hash_for_symbol(elf: ElfImage, sym_index: int,
                                old_name: bytes, new_name: bytes) -> None:
    if not elf.has_sysv_hash:
        return
    if sym_index >= elf.sysv_nchain:
        raise RuntimeError("symbol index outside SYSV hash chain table")
    old_bucket = elf_hash(old_name) % elf.sysv_nbuckets
    bucket_pos = elf.sysv_buckets_off + old_bucket * 4
    head = elf.u32(bucket_pos)
    own_next = elf.u32(elf.sysv_chains_off + sym_index * 4)
    removed = False
    if head == sym_index:
        elf.w32(bucket_pos, own_next)
        removed = True
    elif head != 0:
        prev = head
        for _ in range(elf.sysv_nchain + 1):
            if prev == 0 or prev >= elf.sysv_nchain:
                break
            nxt = elf.u32(elf.sysv_chains_off + prev * 4)
            if nxt == sym_index:
                elf.w32(elf.sysv_chains_off + prev * 4, own_next)
                removed = True
                break
            prev = nxt
    if not removed:
        if elf.has_gnu_hash:
            return  # GNU hash is the primary lookup table.
        raise RuntimeError("symbol not found in SYSV hash chain")
    new_bucket = elf_hash(new_name) % elf.sysv_nbuckets
    new_bucket_pos = elf.sysv_buckets_off + new_bucket * 4
    new_head = elf.u32(new_bucket_pos)
    elf.w32(elf.sysv_chains_off + sym_index * 4, new_head)
    elf.w32(new_bucket_pos, sym_index)


class PatchStats:
    def __init__(self):
        self.dynsym_patched = 0
        self.symtab_patched = 0
        self.dynsym_section_patched = 0
        self.renamed = []


def pick_new_name(elf: ElfImage, rng: Rng, old_name: bytes,
                  old_gnu_hash: int) -> bytes:
    need_gnu_bucket = elf.has_gnu_hash
    gnu_bucket = (old_gnu_hash % elf.gnu_nbuckets) if need_gnu_bucket else 0
    max_tries = 50_000_000
    for _ in range(max_tries):
        cand = make_random_name(rng, len(old_name))
        if cand == old_name:
            continue
        if need_gnu_bucket:
            h = gnu_hash(cand)
            if h % elf.gnu_nbuckets != gnu_bucket:
                continue
            if (h & ~1 & MASK32) == (old_gnu_hash & ~1 & MASK32):
                continue
        if elf.has_dynstr and elf.cstr_exists(elf.dynstr_off, elf.dynstr_size, cand):
            continue
        return cand
    raise RuntimeError("failed to generate a suitable replacement symbol name")


def patch_dynsym(elf: ElfImage, target: bytes, rng: Rng, stats: PatchStats,
                 renamed_by_index: dict) -> None:
    if not elf.has_dynsym or not elf.has_dynstr:
        return
    if not elf.has_gnu_hash and not elf.has_sysv_hash:
        # If a symbol is defined and potentially referenced by relocations,
        # renaming without updating a hash table would break symbol resolution.
        # Check first whether there is any matching symbol; if not, no-op.
        any_match = False
        for i in range(elf.dynsym_count):
            st_name, st_shndx, st_value = read_dynsym_entry(
                elf, elf.dynsym_off + i * elf.sym_size)
            if (st_shndx != 0 and st_value != 0 and
                    elf.symbol_name_at(elf.dynstr_off, elf.dynstr_size,
                                       st_name, target)):
                any_match = True
                break
        if any_match:
            raise RuntimeError("no GNU or SYSV hash table found; refusing unsafe rename")
        return

    old_gnu_hash = gnu_hash(target) if elf.has_gnu_hash else 0
    for i in range(elf.dynsym_count):
        entry_off = elf.dynsym_off + i * elf.sym_size
        st_name, st_shndx, st_value = read_dynsym_entry(elf, entry_off)
        if st_shndx == 0 or st_value == 0:
            continue  # detector ignores undefined/zero symbols
        if not elf.symbol_name_at(elf.dynstr_off, elf.dynstr_size, st_name, target):
            continue

        new_name = pick_new_name(elf, rng, target, old_gnu_hash)
        new_gnu_hash = gnu_hash(new_name) if elf.has_gnu_hash else 0

        # Update hash tables before writing the name bytes.
        if elf.has_gnu_hash:
            update_gnu_hash_for_symbol(elf, i, target, old_gnu_hash,
                                       new_name, new_gnu_hash)
        if elf.has_sysv_hash:
            update_sysv_hash_for_symbol(elf, i, target, new_name)

        name_pos = elf.dynstr_off + st_name
        if (not elf.in_range(name_pos, len(target)) or
                elf.data[name_pos:name_pos + len(target)] != target):
            raise RuntimeError("dynamic symbol name changed unexpectedly")
        elf.data[name_pos:name_pos + len(new_name)] = new_name
        renamed_by_index[i] = new_name
        stats.renamed.append(target + b" -> " + new_name)
        stats.dynsym_patched += 1


def patch_section_symbol_tables(elf: ElfImage, target: bytes, rng: Rng,
                                stats: PatchStats,
                                renamed_by_index: dict) -> None:
    if not elf.has_sections:
        return
    fallback_name = b""
    for sec in elf.sections:
        if sec.type != 2 and sec.type != 11:  # SHT_SYMTAB / SHT_DYNSYM
            continue
        if (sec.entsize != elf.sym_size or sec.size == 0 or
                sec.size % elf.sym_size != 0):
            continue
        if sec.offset > len(elf.data) or sec.size > len(elf.data) - sec.offset:
            continue
        if sec.link >= len(elf.sections):
            continue
        strsec = elf.sections[sec.link]
        if (strsec.offset > len(elf.data) or
                strsec.size > len(elf.data) - strsec.offset):
            continue
        count = sec.size // elf.sym_size
        for i in range(count):
            entry_off = sec.offset + i * elf.sym_size
            st_name, st_shndx, st_value = read_dynsym_entry(elf, entry_off)
            if st_shndx == 0 or st_value == 0:
                continue
            if not elf.symbol_name_at(strsec.offset, strsec.size, st_name, target):
                continue
            rep = None
            renamed = renamed_by_index.get(i)
            if (sec.type == 11 and renamed is not None and
                    len(renamed) == len(target)):
                rep = renamed
            else:
                if not fallback_name:
                    fallback_name = make_random_name(rng, len(target))
                    while fallback_name == target:
                        fallback_name = make_random_name(rng, len(target))
                rep = fallback_name
            pos = strsec.offset + st_name
            if (not elf.in_range(pos, len(rep)) or
                    elf.data[pos:pos + len(target)] != target):
                continue
            elf.data[pos:pos + len(rep)] = rep
            if sec.type == 2:
                stats.symtab_patched += 1
            else:
                stats.dynsym_section_patched += 1


def ensure_parent_dirs(path: str) -> None:
    slash = path.rfind("/")
    if slash <= 0:
        return
    directory = path[:slash]
    for i in range(1, len(directory) + 1):
        if i == len(directory) or directory[i] == "/":
            part = directory[:i]
            if not part:
                continue
            try:
                os.mkdir(part, 0o755)
            except FileExistsError:
                pass
            except OSError as e:
                raise RuntimeError(f"mkdir failed for {part}: {e.strerror}")


def read_file(path: str):
    try:
        fd = os.open(path, os.O_RDONLY | os.O_CLOEXEC)
    except OSError as e:
        raise RuntimeError(f"open {path} failed: {e.strerror}")
    try:
        try:
            st_out = os.fstat(fd)
        except OSError as e:
            raise RuntimeError(f"fstat {path} failed: {e.strerror}")
        if st_out.st_size <= 0:
            raise RuntimeError(f"empty input file: {path}")
        data = bytearray(st_out.st_size)
        done = 0
        while done < len(data):
            try:
                chunk = os.read(fd, len(data) - done)
            except InterruptedError:
                continue
            except OSError as e:
                raise RuntimeError(f"read {path} failed: {e.strerror}")
            if not chunk:
                break
            data[done:done + len(chunk)] = chunk
            done += len(chunk)
    finally:
        os.close(fd)
    if done != len(data):
        del data[done:]
        if not data:
            raise RuntimeError(f"short read: {path}")
    return data, st_out


_LIBC_XATTR = None


def _libc_xattr():
    global _LIBC_XATTR
    if _LIBC_XATTR is None:
        import ctypes
        libc = ctypes.CDLL(None, use_errno=True)
        libc.listxattr.argtypes = [ctypes.c_char_p, ctypes.c_void_p, ctypes.c_size_t]
        libc.listxattr.restype = ctypes.c_ssize_t
        libc.getxattr.argtypes = [ctypes.c_char_p, ctypes.c_char_p,
                                  ctypes.c_void_p, ctypes.c_size_t]
        libc.getxattr.restype = ctypes.c_ssize_t
        libc.setxattr.argtypes = [ctypes.c_char_p, ctypes.c_char_p,
                                  ctypes.c_void_p, ctypes.c_size_t, ctypes.c_int]
        libc.setxattr.restype = ctypes.c_int
        _LIBC_XATTR = libc
    return _LIBC_XATTR


def copy_xattrs(src: str, dst: str) -> int:
    if hasattr(os, "listxattr"):
        try:
            names = os.listxattr(src, follow_symlinks=False)
        except OSError:
            return 0
    else:
        # Python on Android may be built without os.listxattr; use libc.
        import ctypes
        libc = _libc_xattr()
        try:
            list_len = libc.listxattr(os.fsencode(src), None, 0)
            if list_len <= 0:
                return 0
            buf = ctypes.create_string_buffer(list_len)
            got = libc.listxattr(os.fsencode(src), buf, list_len)
            if got <= 0:
                return 0
            raw = buf.raw[:got]
        except OSError:
            return 0
        names = []
        pos = 0
        while pos < len(raw):
            end = raw.find(b"\x00", pos)
            if end < 0:
                break
            if end > pos:
                names.append(raw[pos:end])
            pos = end + 1

    if not names:
        return 0
    copied = 0
    use_os = hasattr(os, "listxattr")
    for name in names:
        if not name:
            continue
        if use_os:
            try:
                value = os.getxattr(src, name, follow_symlinks=False)
            except OSError:
                continue
            try:
                os.setxattr(dst, name, value, follow_symlinks=False)
                copied += 1
            except OSError:
                # Best-effort: filesystem / SELinux policy may reject some xattrs.
                pass
        else:
            import ctypes
            libc = _libc_xattr()
            try:
                val_len = libc.getxattr(os.fsencode(src), name, None, 0)
            except OSError:
                continue
            if val_len < 0:
                continue
            if val_len > 0:
                vbuf = ctypes.create_string_buffer(val_len)
                r = libc.getxattr(os.fsencode(src), name, vbuf, val_len)
                if r != val_len:
                    continue
                vptr = vbuf
            else:
                vptr = None
            if libc.setxattr(os.fsencode(dst), name, vptr, val_len, 0) == 0:
                copied += 1
            # Best-effort: filesystem / SELinux policy may reject some xattrs.
    return copied


def write_file_atomic(path: str, data, input_path: str, in_st) -> int:
    ensure_parent_dirs(path)
    mode = in_st.st_mode & 0o7777
    if mode == 0:
        mode = 0o644
    tmp = f"{path}.tmp.{os.getpid()}"
    try:
        fd = os.open(tmp, os.O_WRONLY | os.O_CREAT | os.O_TRUNC | os.O_CLOEXEC, mode)
    except OSError as e:
        raise RuntimeError(f"create {tmp} failed: {e.strerror}")

    def cleanup():
        try:
            os.close(fd)
        except OSError:
            pass
        try:
            os.unlink(tmp)
        except OSError:
            pass

    done = 0
    try:
        while done < len(data):
            try:
                n = os.write(fd, data[done:])
            except InterruptedError:
                continue
            except OSError as e:
                cleanup()
                raise RuntimeError(f"write {tmp} failed: {e.strerror}")
            done += n
        # Ownership: may fail with EPERM when not running as root; keep going.
        try:
            os.fchown(fd, in_st.st_uid, in_st.st_gid)
        except OSError:
            pass
        # Apply mode after chown because chown can clear setuid/setgid bits.
        try:
            os.fchmod(fd, mode)
        except OSError as e:
            cleanup()
            raise RuntimeError(f"chmod {tmp} failed: {e.strerror}")

        # Copy extended attributes (including SELinux context where permitted).
        xattrs = copy_xattrs(input_path, tmp)

        # Preserve atime/mtime from input (ctime cannot be set by user space).
        try:
            os.utime(fd, ns=(in_st.st_atime_ns, in_st.st_mtime_ns))
        except OSError:
            pass
        try:
            os.close(fd)
        except OSError as e:
            try:
                os.unlink(tmp)
            except OSError:
                pass
            raise RuntimeError(f"close {tmp} failed: {e.strerror}")
    except Exception:
        raise
    try:
        os.rename(tmp, path)
    except OSError as e:
        try:
            os.unlink(tmp)
        except OSError:
            pass
        raise RuntimeError(f"rename to {path} failed: {e.strerror}")
    return xattrs


def print_usage(prog: str) -> None:
    sys.stderr.write(
        f"Usage: {prog} <input.so> -o <output.so> [options]\n"
        "  -o, --output <file>   output ELF path (required)\n"
        "  --symbol <name>       symbol to rename "
        f"(default: {DEFAULT_SYMBOL.decode()})\n"
        "  --skip-unchanged      do not write an output if the target is absent\n"
        "  -q, --quiet           suppress normal output\n"
        "  -h, --help            show this help\n"
    )


def main(argv) -> int:
    input_path = ""
    output = ""
    symbol = DEFAULT_SYMBOL
    quiet = False
    skip_unchanged = False

    i = 1
    argc = len(argv)
    while i < argc:
        arg = argv[i]
        if arg == "-o" or arg == "--output":
            if i + 1 >= argc:
                print_usage(argv[0])
                return 2
            i += 1
            output = argv[i]
        elif arg.startswith("--output="):
            output = arg[9:]
        elif arg == "--symbol":
            if i + 1 >= argc:
                print_usage(argv[0])
                return 2
            i += 1
            symbol = os.fsencode(argv[i])
        elif arg.startswith("--symbol="):
            symbol = os.fsencode(arg[9:])
        elif arg == "--skip-unchanged":
            skip_unchanged = True
        elif arg == "-q" or arg == "--quiet":
            quiet = True
        elif arg == "-h" or arg == "--help":
            print_usage(argv[0])
            return 0
        elif arg and arg[0] == "-":
            sys.stderr.write(f"rename_symbol: unknown option: {arg}\n")
            print_usage(argv[0])
            return 2
        elif not input_path:
            input_path = arg
        else:
            sys.stderr.write("rename_symbol: multiple input files specified\n")
            print_usage(argv[0])
            return 2
        i += 1

    if not input_path or not output:
        print_usage(argv[0])
        return 2
    if not symbol:
        sys.stderr.write("rename_symbol: empty symbol name\n")
        return 2

    try:
        bytes_data, in_st = read_file(input_path)
        elf = ElfImage(bytes_data)
        rng = Rng(make_seed(symbol))

        stats = PatchStats()
        renamed_by_index = {}
        patch_dynsym(elf, symbol, rng, stats, renamed_by_index)
        patch_section_symbol_tables(elf, symbol, rng, stats, renamed_by_index)
        unchanged = (stats.dynsym_patched == 0 and stats.symtab_patched == 0 and
                     stats.dynsym_section_patched == 0)
        if unchanged and skip_unchanged:
            if not quiet:
                sys.stderr.write(
                    f"rename_symbol: target symbol not found in {input_path}; "
                    "no output written\n"
                )
            return 0

        xattr_count = write_file_atomic(output, elf.data, input_path, in_st)

        if not quiet:
            mode = in_st.st_mode & 0o7777
            if unchanged:
                sys.stderr.write(
                    "rename_symbol: target symbol not found; wrote unchanged copy to "
                    f"{output} (mode={mode:04o} uid={in_st.st_uid} "
                    f"gid={in_st.st_gid} xattrs={xattr_count})\n"
                )
            else:
                sys.stderr.write(
                    f"rename_symbol: wrote {output} (ELF{64 if elf.is64 else 32}, "
                    f"dynsym={stats.dynsym_patched}, symtab={stats.symtab_patched}, "
                    f"dynsym-section={stats.dynsym_section_patched}, "
                    f"mode={mode:04o} uid={in_st.st_uid} gid={in_st.st_gid} "
                    f"xattrs={xattr_count})\n"
                )
                if stats.renamed:
                    sys.stderr.write(
                        "rename_symbol: "
                        f"{stats.renamed[0].decode('utf-8', 'replace')}\n"
                    )
        return 0
    except Exception as e:
        sys.stderr.write(f"rename_symbol: error: {e}\n")
        return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
