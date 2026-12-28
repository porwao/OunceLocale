#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Runs the real game module in an emulated game process.

test_module.py TEST_CORE MODULE.nso FIXTURES_FOLDER

Loads NSOs as Loader does and links them as the game's rtld does (after
Thog/oss-rtld), runs the module's initializer, then calls into the stand-in game
and checks which locale it sees.
"""
import itertools
import os
import struct
import subprocess
import sys
import tempfile

from unicorn import UC_ARCH_ARM64, UC_HOOK_INTR, UC_MODE_ARM, UC_PROT_EXEC, UC_PROT_READ, UC_PROT_WRITE, Uc
from unicorn.arm64_const import (UC_ARM64_REG_PC, UC_ARM64_REG_SP, UC_ARM64_REG_X0, UC_ARM64_REG_X1,
                                 UC_ARM64_REG_X2, UC_ARM64_REG_X16, UC_ARM64_REG_X30)

PAGE = 0x1000
RETURN = 0x10000000    # Calls return here.
LAZY = 0x10001000      # rtld's lazy binding: a `svc 0x7f` that the test resolves.
STACK = 0x20000000
READ, WRITE, EXECUTE = 1, 2, 4
R = UC_PROT_READ
ABS64, GLOB_DAT, JUMP_SLOT, RELATIVE = 257, 1025, 1026, 1027


def align(value):
    return (value + PAGE - 1) & ~(PAGE - 1)


class Module:
    def __init__(self, process, path, base):
        data = open(path, "rb").read()
        assert data[:4] == b"NSO0" and struct.unpack_from("<I", data, 0xC)[0] == 0
        self.uc, self.base, self.name = process.uc, base, os.path.basename(path)
        bss = struct.unpack_from("<I", data, 0x3C)[0]
        for index, permission in enumerate((READ | EXECUTE, READ, READ | WRITE)):
            offset, address, size = struct.unpack_from("<III", data, 0x10 + index * 0x10)
            total = align(size + (bss if index == 2 else 0))
            assert address % PAGE == 0
            self.uc.mem_map(base + address, total, R | UC_PROT_WRITE | UC_PROT_EXEC)
            self.uc.mem_write(base + address, data[offset:offset + size])
            process.regions.append([base + address, total, 3 if index != 2 else 4, permission])
            self.end = base + address + total
        header = base + self.u32(base + 4)
        self.has_header = bytes(self.uc.mem_read(header, 4)) == b"MOD0"
        self.dynamic = {}
        if self.has_header:
            address = header + struct.unpack("<i", self.uc.mem_read(header + 4, 4))[0]
            while self.u64(address):
                self.dynamic[self.u64(address)] = self.u64(address + 8)
                address += 16
            self.symbols = self.read_symbols()

    def u32(self, address):
        return struct.unpack("<I", self.uc.mem_read(address, 4))[0]

    def u64(self, address):
        return struct.unpack("<Q", self.uc.mem_read(address, 8))[0]

    def read_symbols(self):
        # The symbol table ends where the string table starts.
        table, strings = self.dynamic[6] + self.base, self.dynamic[5] + self.base
        out = []
        for address in range(table, strings - 23, 24):
            name, info, _, section, value, _ = struct.unpack("<IBBHQQ", self.uc.mem_read(address, 24))
            raw = bytes(self.uc.mem_read(strings + name, 128)).split(b"\0")[0].decode()
            out.append((raw, info >> 4, section, value))
        return out

    def lookup(self, name):
        for symbol, bind, section, value in self.symbols:
            if symbol == name and bind and section:
                return self.base + value
        return 0

    def relocations(self):
        for table, size in ((7, 8), (23, 2)):
            for index in range(self.dynamic.get(size, 0) // 24):
                yield struct.unpack("<QQq", self.uc.mem_read(self.base + self.dynamic[table] + index * 24, 24))


class Process:
    def __init__(self, paths, lazy, gap=0, before_init=None):
        self.uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
        self.uc.mem_map(RETURN, 0x2000)
        self.uc.mem_write(LAZY, struct.pack("<I", 0xD4000001 | 0x7F << 5))
        self.uc.mem_map(STACK - 0x10000, 0x10000)
        self.uc.hook_add(UC_HOOK_INTR, self.interrupt)
        self.regions, self.modules, self.queries = [], [], 0
        base = 0x7100000000
        for path in paths:
            self.modules.append(Module(self, path, base))
            base = self.modules[-1].end + gap
        self.linked = [m for m in self.modules if m.has_header]
        for module in self.linked:
            for offset, info, addend in module.relocations():
                self.relocate(module, module.base + offset, info & 0xFFFFFFFF, info >> 32, addend, lazy)
        if before_init:
            before_init(self)
        self.before = {m.name: bytes(self.uc.mem_read(m.base, m.end - m.base)) for m in self.modules}
        for module in self.linked:
            if 12 in module.dynamic:
                self.call(module.base + module.dynamic[12])

    def resolve(self, name):
        # rtld puts each module at the front of its list: the last one wins.
        return next(filter(None, (m.lookup(name) for m in reversed(self.linked))), 0)

    def relocate(self, module, slot, kind, symbol, addend, lazy):
        if kind == RELATIVE:
            value = module.base + addend
        elif kind == JUMP_SLOT and lazy:
            value = LAZY
        else:
            assert kind in (ABS64, GLOB_DAT, JUMP_SLOT), kind
            value = self.resolve(module.symbols[symbol][0])
            assert value, module.symbols[symbol][0]
            value += addend
        self.uc.mem_write(slot, struct.pack("<Q", value))

    def interrupt(self, uc, exception, _):
        assert exception == 2, f"exception {exception} at {uc.reg_read(UC_ARM64_REG_PC):#x}"
        instruction = struct.unpack("<I", uc.mem_read(uc.reg_read(UC_ARM64_REG_PC) - 4, 4))[0]
        number = instruction >> 5 & 0xFFFF
        if number == 0x7F:  # The PLT leaves the slot's address in x16.
            slot = uc.reg_read(UC_ARM64_REG_X16)
            module = next(m for m in self.modules if m.base <= slot < m.end)
            symbol = next(i >> 32 for o, i, _ in module.relocations()
                          if module.base + o == slot and i & 0xFFFFFFFF == JUMP_SLOT)
            target = self.resolve(module.symbols[symbol][0])
            uc.mem_write(slot, struct.pack("<Q", target))
            uc.reg_write(UC_ARM64_REG_PC, target)
            return
        assert number == 6, f"unexpected svc {number:#x}"
        self.queries += 1
        address = uc.reg_read(UC_ARM64_REG_X2)
        start = 0
        for base, size, kind, permission in sorted(self.regions) + [[1 << 39, (1 << 64) - (1 << 39), 0x10, 0]]:
            if address < base:
                found = (start, base - start, 0, 0)
                break
            if address < base + size:
                found = (base, size, kind, permission)
                break
            start = base + size
        info = struct.pack("<QQIIIIII", found[0], found[1], found[2], 0, found[3], 0, 0, 0)
        uc.mem_write(uc.reg_read(UC_ARM64_REG_X0), info)
        uc.reg_write(UC_ARM64_REG_X0, 0)
        uc.reg_write(UC_ARM64_REG_X1, 0)

    def call(self, address):
        self.uc.reg_write(UC_ARM64_REG_SP, STACK - 0x100)
        self.uc.reg_write(UC_ARM64_REG_X30, RETURN)
        self.uc.emu_start(address, RETURN, timeout=20_000_000)
        assert self.uc.reg_read(UC_ARM64_REG_PC) == RETURN, "did not return"
        return self.uc.reg_read(UC_ARM64_REG_X0)

    def ask(self, function):
        game = next(m for m in self.modules if m.name.startswith("game"))
        return self.call(game.lookup(function))

    def locale(self):
        code = lambda f: struct.pack("<Q", self.ask(f)).rstrip(b"\0").decode()
        number = lambda f: self.ask(f) & 0xFFFFFFFF
        return (code("gameDesired"), code("gameDesiredByPointer"), code("gameLanguage"),
                number("gameRegion"), number("gameSystemRegion"), number("gameOther"))


def main(test_core, template, fixtures):
    scratch = tempfile.mkdtemp(prefix="locale-module-")
    fixture = lambda name: os.path.join(fixtures, name + ".nso")
    count = 0

    def stamp(language, desired, region):
        path = os.path.join(scratch, f"module-{language}-{desired}-{region}.nso")
        subprocess.run([test_core, template, path, language, desired, str(region)], check=True)
        return path

    # Every kind of override, in every way that a game can be linked.
    for (language, desired, region), game, lazy, gap in itertools.product(
            [("", "", -1), ("fr", "fr", -1), ("", "", 2), ("es-419", "es", 1), ("pl", "", -1), ("zh-Hans", "zh-Hans", 5)],
            ["game", "game_gnu"], [False, True], [0, 0x5000]):
        process = Process([fixture(game), stamp(language, desired, region), fixture("sdk")], lazy, gap)
        want_region = region if region >= 0 else 0
        want = (desired or "ja", desired or "ja", language or "ja", want_region, want_region, 77)
        got = process.locale()
        assert got == want, f"{game} lazy={lazy} {language}/{desired}/{region}: {got}, not {want}"
        count += 1
    # Without an override the module does nothing, not even look around.
    process = Process([fixture("game"), stamp("", "", -1), fixture("sdk")], False)
    assert process.queries == 0

    module = stamp("fr", "fr", 2)

    # Only the slots of the four functions change, in the whole process.
    process = Process([fixture("game"), module, fixture("sdk")], False)
    for loaded in process.modules:
        now = bytes(process.uc.mem_read(loaded.base, loaded.end - loaded.base))
        words = {i & ~7 for i in range(len(now)) if now[i] != process.before[loaded.name][i]}
        assert len(words) == (5 if loaded.name == "game.nso" else 0), (loaded.name, words)

    # A read-only import table is left alone instead of faulting.
    def protect(process):
        for region in process.regions:
            if process.modules[0].base <= region[0] < process.modules[0].end and region[3] & WRITE:
                region[3] = READ
    process = Process([fixture("game"), module, fixture("sdk")], False, before_init=protect)
    assert process.locale() == ("ja", "ja", "ja", 0, 0, 77)

    # So is code without a MOD0, or with a header that points nowhere.
    for offset in (0, 0x7FFFFFF0, 3):
        broken = os.path.join(scratch, "broken.nso")
        data = bytearray(open(fixture("sdk"), "rb").read())
        struct.pack_into("<I", data, struct.unpack_from("<I", data, 0x10)[0] + 4, 0)
        open(broken, "wb").write(data)
        def corrupt(process, offset=offset):
            process.uc.mem_write(process.modules[1].base + 4, struct.pack("<I", offset))
        process = Process([fixture("game"), broken, module, fixture("sdk")], False, 0x5000, before_init=corrupt)
        assert process.locale() == ("fr", "fr", "fr", 2, 2, 77)

    print(f"module: {count} link and locale combinations passed, and the safety checks")


if __name__ == "__main__":
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    main(*sys.argv[1:])
