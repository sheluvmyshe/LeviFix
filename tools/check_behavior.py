"""Exercise the hotbar decision and compiled camera detour using an ARM64 CPU emulator."""

import itertools
import struct
import sys
from pathlib import Path

from elftools.elf.elffile import ELFFile
from unicorn import UC_ARCH_ARM64, UC_MODE_ARM, Uc
from unicorn import arm64_const as arm


def hotbar(game):
    start = 0xB2ED000
    with game.open("rb") as f:
        elf = ELFFile(f)
        f.seek(next(elf.address_offsets(start)))
        page = f.read(4096)
    count = 0
    for patched, policy, changed, height in itertools.product(
        (False, True), range(3), range(2), (0.0, 0.3, 0.6, 1.0)
    ):
        cpu = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
        cpu.mem_map(start, 0x1000)
        cpu.mem_write(start, page)
        cpu.mem_map(0x10000, 0x1000)
        cpu.reg_write(arm.UC_ARM64_REG_X19, 0x10000)
        cpu.mem_write(0x10180, struct.pack("<f", height))
        cpu.reg_write(arm.UC_ARM64_REG_W0, policy)
        cpu.reg_write(arm.UC_ARM64_REG_W23, changed)
        if patched:
            cpu.mem_write(start + 0x224, bytes.fromhex("1600172a"))
            cpu.mem_write(start + 0x37C, bytes.fromhex("49000037"))
        cpu.emu_start(start + 0x20C, start + 0x214, count=2)
        if cpu.reg_read(arm.UC_ARM64_REG_PC) == start + 0x238:
            cpu.emu_start(start + 0x238, start + 0x23C)
        else:
            cpu.emu_start(start + 0x224, start + 0x228)
        cpu.reg_write(arm.UC_ARM64_REG_W23, 0)  # Independent offhand decision.
        cpu.emu_start(start + 0x2D0, start + 0x37C)
        cpu.emu_start(start + 0x37C, start + 0x384, count=1)
        if cpu.reg_read(arm.UC_ARM64_REG_PC) == start + 0x380:
            cpu.emu_start(start + 0x380, start + 0x384, count=1)
        copied = cpu.reg_read(arm.UC_ARM64_REG_PC) == start + 0x384
        destination = 0.0 if policy == 2 and not (changed and patched) else 1.0
        new_height = height + max(-0.4, min(0.4, destination - height))
        expected = (
            policy == 1
            or (patched and changed and policy == 2)
            or new_height <= 0.100001
        )
        assert copied == bool(expected), (patched, policy, changed, height)
        count += 1
    return count


def camera(library):
    with library.open("rb") as f:
        elf = ELFFile(f)
        symbols = list(elf.get_section_by_name(".symtab").iter_symbols())

        def address(fragment):
            return next(s["st_value"] for s in symbols if fragment in s.name)

        cpu = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
        cpu.mem_map(0, 0x10000)
        for seg in elf.iter_segments():
            if seg["p_type"] == "PT_LOAD":
                cpu.mem_write(seg["p_vaddr"], seg.data())
        cpu.mem_map(0x10000, 0x20000)
        log, original, player, component, rot, pos = (
            0x11000,
            0x12000,
            0x13000,
            0x14000,
            0x15000,
            0x16000,
        )
        cpu.mem_write(log, bytes.fromhex("c0035fd6"))
        syms = elf.get_section_by_name(".dynsym")
        for r in elf.get_section_by_name(".rela.plt").iter_relocations():
            if syms.get_symbol(r["r_info_sym"]).name == "__android_log_print":
                cpu.mem_write(r["r_offset"], struct.pack("<Q", log))
        cpu.mem_write(address("originalE"), struct.pack("<Q", original))
        cpu.mem_write(address("localVtableE"), struct.pack("<Q", 0x9999))
        cpu.mem_write(component, struct.pack("<ff", 30, -160))
        cpu.mem_write(rot, struct.pack("<ff", -5, 85))
        count = 0
        for local, present, mode, cause, source in itertools.product(
            range(2), range(2), (0, 1, 2, 3), (0, 1, 2), (4194391, 87, 0)
        ):
            cpu.mem_write(player, struct.pack("<Q", 0x9999 if local else 0x8888))
            cpu.mem_write(
                player + 0x218, struct.pack("<Q", component if present else 0)
            )
            args = (player, mode, pos, rot, cause, source)
            for i, v in enumerate(args):
                cpu.reg_write(getattr(arm, "UC_ARM64_REG_X" + str(i)), v)
            cpu.reg_write(arm.UC_ARM64_REG_S0, 0x42480000)
            cpu.reg_write(arm.UC_ARM64_REG_SP, 0x2F000)
            cpu.reg_write(arm.UC_ARM64_REG_LR, 0x17000)
            cpu.emu_start(address("6handleE"), original, count=512)
            assert cpu.reg_read(arm.UC_ARM64_REG_PC) == original
            for i in (0, 1, 2, 4, 5):
                assert cpu.reg_read(getattr(arm, "UC_ARM64_REG_X" + str(i))) == args[i]
            assert cpu.reg_read(arm.UC_ARM64_REG_S0) == 0x42480000
            result = cpu.mem_read(cpu.reg_read(arm.UC_ARM64_REG_X3), 8)
            keep = local and present and mode == 2 and cause == 1 and source == 4194391
            assert result == cpu.mem_read(component if keep else rot, 8)
            count += 1
    return count


if __name__ == "__main__":
    print("Hotbar instruction cases:", hotbar(Path(sys.argv[1])))
    print("Compiled camera detour cases:", camera(Path(sys.argv[2])))
