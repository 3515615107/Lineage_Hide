#!/bin/env python3
"""
Patch TEESimulator-RS classes.dex to change the Tag 705 osVersion fallback.

The getter is obfuscated in release builds (currently z4.f.h:()I). It reads:
  1. cached TEE osVersion
  2. Build.VERSION.SDK_INT -> osVersion map
  3. a const fallback (160000 in the current release)

This tool finds the fallback `const v0, 160000` in that getter and rewrites it,
then fixes the DEX header signature and checksum.

Usage:
  python3 patch_osversion.py /data/adb/modules/tricky_store/classes.dex --value 170000 --in-place
  python3 patch_osversion.py /data/adb/modules/tricky_store/classes.dex --value 170000 --output patched.dex

Defaults:
  --class  Lz4/f;
  --method h
  --proto  ()I
  --value  170000
"""

from __future__ import annotations

import argparse
import hashlib
import struct
import sys
import zlib
from pathlib import Path

DEX_MAGIC = b"dex\n"


def u16(data: bytes, off: int) -> int:
    return struct.unpack_from("<H", data, off)[0]


def u32(data: bytes, off: int) -> int:
    return struct.unpack_from("<I", data, off)[0]


def uleb128(data: bytes, off: int) -> tuple[int, int]:
    result = 0
    shift = 0
    while True:
        if off >= len(data):
            raise ValueError("truncated uleb128")
        b = data[off]
        off += 1
        result |= (b & 0x7F) << shift
        if not (b & 0x80):
            return result, off
        shift += 7
        if shift > 35:
            raise ValueError("invalid uleb128")


class Dex:
    def __init__(self, data: bytes):
        if not data.startswith(DEX_MAGIC):
            raise ValueError("not a DEX file")
        self.data = data
        self.string_ids_size = u32(data, 0x38)
        self.string_ids_off = u32(data, 0x3C)
        self.type_ids_size = u32(data, 0x40)
        self.type_ids_off = u32(data, 0x44)
        self.proto_ids_size = u32(data, 0x48)
        self.proto_ids_off = u32(data, 0x4C)
        self.method_ids_size = u32(data, 0x58)
        self.method_ids_off = u32(data, 0x5C)
        self.class_defs_size = u32(data, 0x60)
        self.class_defs_off = u32(data, 0x64)

    def string(self, idx: int) -> str:
        if idx < 0 or idx >= self.string_ids_size:
            raise ValueError(f"string index out of range: {idx}")
        data_off = u32(self.data, self.string_ids_off + idx * 4)
        _, off = uleb128(self.data, data_off)
        end = self.data.find(b"\x00", off)
        if end < 0:
            raise ValueError("unterminated string")
        # Class/method names are ASCII; MUTF-8 non-ASCII is not needed here.
        return self.data[off:end].decode("utf-8", "replace")

    def type(self, idx: int) -> str:
        if idx < 0 or idx >= self.type_ids_size:
            raise ValueError(f"type index out of range: {idx}")
        return self.string(u32(self.data, self.type_ids_off + idx * 4))

    def proto(self, idx: int) -> str:
        if idx < 0 or idx >= self.proto_ids_size:
            raise ValueError(f"proto index out of range: {idx}")
        entry = self.proto_ids_off + idx * 12
        return_type_idx = u32(self.data, entry + 4)
        params_off = u32(self.data, entry + 8)
        params: list[str] = []
        if params_off:
            count = u32(self.data, params_off)
            for i in range(count):
                params.append(self.type(u16(self.data, params_off + 4 + i * 2)))
        return "(" + "".join(params) + ")" + self.type(return_type_idx)

    def method(self, idx: int) -> tuple[str, str, str]:
        if idx < 0 or idx >= self.method_ids_size:
            raise ValueError(f"method index out of range: {idx}")
        entry = self.method_ids_off + idx * 8
        class_idx = u16(self.data, entry)
        proto_idx = u16(self.data, entry + 2)
        name_idx = u32(self.data, entry + 4)
        return self.type(class_idx), self.string(name_idx), self.proto(proto_idx)

    def class_data(self, class_data_off: int) -> list[tuple[int, int]]:
        """Returns (method_idx, code_off) for direct and virtual methods."""
        off = class_data_off
        static_fields, off = uleb128(self.data, off)
        instance_fields, off = uleb128(self.data, off)
        direct_methods, off = uleb128(self.data, off)
        virtual_methods, off = uleb128(self.data, off)

        for _ in range(static_fields + instance_fields):
            _, off = uleb128(self.data, off)  # field_idx_diff
            _, off = uleb128(self.data, off)  # access_flags

        methods: list[tuple[int, int]] = []
        for count in (direct_methods, virtual_methods):
            method_idx = 0
            for _ in range(count):
                diff, off = uleb128(self.data, off)
                _, off = uleb128(self.data, off)  # access_flags
                code_off, off = uleb128(self.data, off)
                method_idx += diff
                methods.append((method_idx, code_off))
        return methods

    def find_method(self, class_name: str, method_name: str, proto: str) -> tuple[int, int] | None:
        for i in range(self.class_defs_size):
            entry = self.class_defs_off + i * 32
            class_idx = u32(self.data, entry)
            if self.type(class_idx) != class_name:
                continue
            class_data_off = u32(self.data, entry + 24)
            if class_data_off == 0:
                continue
            for method_idx, code_off in self.class_data(class_data_off):
                c, n, p = self.method(method_idx)
                if c == class_name and n == method_name and p == proto:
                    return method_idx, code_off
        return None

    def all_code_methods(self) -> list[tuple[int, int]]:
        out: list[tuple[int, int]] = []
        for i in range(self.class_defs_size):
            entry = self.class_defs_off + i * 32
            class_data_off = u32(self.data, entry + 24)
            if class_data_off == 0:
                continue
            for method_idx, code_off in self.class_data(class_data_off):
                if code_off:
                    out.append((method_idx, code_off))
        return out


def find_const_160000(data: bytes, code_off: int) -> int | None:
    """Return the instruction file offset of const v0, 160000, or None."""
    if code_off <= 0 or code_off + 16 > len(data):
        return None
    insns_size = u32(data, code_off + 12)
    insns_off = code_off + 16
    if insns_off + insns_size * 2 > len(data):
        return None

    candidates: list[int] = []
    for i in range(insns_size):
        unit = u16(data, insns_off + i * 2)
        # const (31i), A=0 -> 0x0014; literal follows as two code units
        if unit == 0x0014:
            if i + 2 >= insns_size:
                break
            literal = u32(data, insns_off + (i + 1) * 2)
            if literal == 160000:
                candidates.append(insns_off + i * 2)
    return candidates[-1] if candidates else None


def raw_const_offsets(data: bytes, value: int) -> list[int]:
    pattern = b"\x14\x00" + struct.pack("<I", value)
    out: list[int] = []
    start = 0
    while True:
        pos = data.find(pattern, start)
        if pos < 0:
            break
        out.append(pos)
        start = pos + 1
    return out


def fix_header(data: bytearray) -> None:
    data[12:32] = hashlib.sha1(bytes(data[32:])).digest()
    data[8:12] = struct.pack("<I", zlib.adler32(bytes(data[12:])) & 0xFFFFFFFF)


def main() -> int:
    parser = argparse.ArgumentParser(description="Patch TEESimulator-RS osVersion fallback")
    parser.add_argument("dex", type=Path, help="input classes.dex")
    parser.add_argument("--value", type=lambda x: int(x, 0), default=170000,
                        help="new Tag 705 osVersion value (default 170000)")
    parser.add_argument("--class", dest="class_name", default="Lz4/f;",
                        help="obfuscated class descriptor (default Lz4/f;)")
    parser.add_argument("--method", default="h", help="method name (default h)")
    parser.add_argument("--proto", default="()I", help="method prototype (default ()I)")
    parser.add_argument("--output", type=Path, help="output file (default: next to input)")
    parser.add_argument("--in-place", action="store_true", help="write back to input, keep .orig backup")
    args = parser.parse_args()

    if not (0 <= args.value <= 0xFFFFFFFF):
        parser.error("--value must be a 32-bit unsigned integer")

    source = args.dex
    if not source.is_file():
        print(f"error: no such file: {source}", file=sys.stderr)
        return 1
    data = bytearray(source.read_bytes())
    try:
        dex = Dex(data)
    except Exception as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1

    # Already patched?
    already = raw_const_offsets(bytes(data), args.value)
    if already and not find_const_160000(data, 0):
        # A quick global check is enough to report; the exact method check follows.
        pass

    target_off: int | None = None
    found = dex.find_method(args.class_name, args.method, args.proto)
    if found is not None:
        method_idx, code_off = found
        target_off = find_const_160000(data, code_off)
        if target_off is None:
            # Maybe already patched in the exact method.
            for off in raw_const_offsets(bytes(data), args.value):
                if code_off <= off < code_off + 16 + u32(data, code_off + 12) * 2:
                    print(f"already patched: {args.class_name}->{args.method}{args.proto} = {args.value}")
                    return 0
    else:
        # The obfuscated name changed. Fall back to a unique raw pattern.
        raw = raw_const_offsets(bytes(data), 160000)
        if len(raw) != 1:
            print(
                f"error: method {args.class_name}->{args.method}{args.proto} not found; "
                f"raw const 160000 candidates: {len(raw)} at {[hex(x) for x in raw[:10]]}",
                file=sys.stderr,
            )
            return 2
        target_off = raw[0]
        print("warning: exact method not found, using unique raw const 160000 pattern")

    if target_off is None:
        print(
            f"error: no const 160000 fallback in {args.class_name}->{args.method}{args.proto}; "
            "maybe already patched or a different version",
            file=sys.stderr,
        )
        return 2

    old_value = u32(data, target_off + 2)
    struct.pack_into("<I", data, target_off + 2, args.value)
    fix_header(data)

    out = source if args.in_place else (args.output or source.with_name(source.stem + ".osver" + source.suffix))
    if args.in_place:
        backup = source.with_name(source.name + ".orig")
        if not backup.exists():
            backup.write_bytes(source.read_bytes())
        out = source
    out.write_bytes(data)

    print(f"patched: {source} -> {out}")
    print(f"  method: {args.class_name}->{args.method}{args.proto}")
    print(f"  const offset: {target_off:#x}")
    print(f"  value: {old_value} -> {args.value}")
    print(f"  sha256: {hashlib.sha256(data).hexdigest()}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
