#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Packs a module's ELF as an uncompressed NSO: make_nso.py INPUT.elf OUTPUT.nso

elf2nso compresses and hashes the segments. The app stamps the locale into the
finished file on the console, so this one leaves both out: the bytes stay where
the app can find them, and no hash goes stale. kaiHEN's LayeredFS hands NSOs to
Loader in the same form when it applies IPS patches to them.
"""
import struct
import sys

PT_LOAD = 1
SHT_NOTE = 7


def main(source, destination):
    with open(source, "rb") as file:
        elf = file.read()
    if elf[:6] != b"\x7fELF\x02\x01" or struct.unpack_from("<H", elf, 18)[0] != 183:
        sys.exit(f"{source}: not a little-endian AArch64 ELF")

    phoff, shoff = struct.unpack_from("<QQ", elf, 32)
    phentsize, phnum, shentsize, shnum = struct.unpack_from("<HHHH", elf, 54)
    segments = []
    for index in range(phnum):
        kind, _, offset, address, _, filesz, memsz = struct.unpack_from(
            "<IIQQQQQ", elf, phoff + index * phentsize)
        if kind == PT_LOAD:
            segments.append((offset, address, filesz, memsz))
    if len(segments) != 3 or segments[0][1] != 0 or any(s[1] & 0xFFF for s in segments):
        sys.exit(f"{source}: needs page-aligned text, rodata and data segments, text at 0")

    build_id = b""
    for index in range(shnum):
        _, kind, _, _, offset, size = struct.unpack_from("<IIQQQQ", elf, shoff + index * shentsize)
        if kind == SHT_NOTE and elf[offset + 12:offset + 16] == b"GNU\0":
            build_id = elf[offset + 16:offset + 16 + struct.unpack_from("<I", elf, offset + 4)[0]]

    header = bytearray(0x100)
    header[0:4] = b"NSO0"
    body = b"\0"  # The module's name: none, as a one-byte empty string.
    struct.pack_into("<I", header, 0x1C, 0x100)
    struct.pack_into("<I", header, 0x2C, len(body))
    for index, (offset, address, filesz, _) in enumerate(segments):
        struct.pack_into("<III", header, 0x10 + index * 0x10, 0x100 + len(body), address, filesz)
        struct.pack_into("<I", header, 0x60 + index * 4, filesz)
        body += elf[offset:offset + filesz]
    struct.pack_into("<I", header, 0x3C, segments[2][3] - segments[2][2])
    header[0x40:0x60] = build_id[:0x20].ljust(0x20, b"\0")

    with open(destination, "wb") as file:
        file.write(header + body)


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(*sys.argv[1:])
