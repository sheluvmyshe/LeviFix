"""Run the compiled ARM64 touch detour against stand-ins for JNI and GameActivity."""

import struct
import sys
from pathlib import Path

from elftools.elf.elffile import ELFFile
from unicorn import UC_ARCH_ARM64, UC_HOOK_CODE, UC_MODE_ARM, Uc
from unicorn import arm64_const as arm


def run(library):
    cpu = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    cpu.mem_map(0, 0x50000)
    with library.open("rb") as stream:
        elf = ELFFile(stream)
        for seg in elf.iter_segments():
            if seg["p_type"] == "PT_LOAD":
                cpu.mem_write(seg["p_vaddr"], seg.data())
        symbols = list(elf.get_section_by_name(".symtab").iter_symbols())

    def addr(part):
        return next(s["st_value"] for s in symbols if part in s.name)

    def ptr(where, value):
        cpu.mem_write(where, struct.pack("<Q", value))

    def reg(i):
        return cpu.reg_read(arm.UC_ARM64_REG_X0 + i)

    jni, table, original, stack = 0x16000, 0x17000, 0x19000, 0x4E000
    ptr(jni, table)
    ptr(addr("8originalE"), original)
    cpu.mem_write(addr("8reportedE"), b"\x01")  # Suppress the once-only platform log.
    for offset in (0x720, 0xB8):  # JNI ExceptionCheck and DeleteLocalRef
        ptr(table + offset, 0x18000)
    cpu.mem_write(0x18000, bytes.fromhex("000080d2c0035fd6"))
    for name, value in (
        ("9getWindowE", 1),
        ("12getDecorViewE", 2),
        ("25requestUnbufferedDispatchE", 3),
    ):
        ptr(addr(name), value)

    calls = []

    def intercept(cpu, pc, size, _):
        if pc == integer:
            result = tool
        elif pc == obj:
            result = {1: 0x23000, 2: 0x24000}[reg(2)]
        else:
            assert (
                pc == void and reg(1) == 0x24000 and reg(2) == 3 and reg(3) == 0x21000
            )
            calls.append(True)
            result = 0
        cpu.reg_write(arm.UC_ARM64_REG_X0, result)
        cpu.reg_write(arm.UC_ARM64_REG_PC, cpu.reg_read(arm.UC_ARM64_REG_LR))

    integer, obj, void = [
        addr(n) for n in ("CallIntMethodE", "CallObjectMethodE", "CallVoidMethodE")
    ]
    for pc in (integer, obj, void):
        cpu.hook_add(UC_HOOK_CODE, intercept, begin=pc, end=pc)
    total = 0
    for action in (0, 1, 2, 3, 5, 6, 261):
        for source, tool in ((0x1002, 1), (0x1002, 2), (0x2002, 3)):
            calls.clear()
            args = (jni, 0x20000, 0x12345678, 0x21000, 2, 3, 4, source)
            for i, value in enumerate(args):
                cpu.reg_write(arm.UC_ARM64_REG_X0 + i, value)
            tail = (action, 9876543210, 9876500000, 4, 5, 6, 7, 8, 9)
            for i, value in enumerate(tail):
                ptr(stack + 8 * i, value)
            for i, value in enumerate((0x3FC00000, 0x40000000)):
                cpu.reg_write(arm.UC_ARM64_REG_S0 + i, value)
            cpu.reg_write(arm.UC_ARM64_REG_SP, stack)
            cpu.emu_start(addr("8dispatchE"), original, count=1500)
            assert cpu.reg_read(arm.UC_ARM64_REG_PC) == original
            assert tuple(reg(i) for i in range(8)) == args
            assert cpu.reg_read(arm.UC_ARM64_REG_SP) == stack
            for i, value in enumerate(tail):
                width = 8 if i in (1, 2) else 4
                assert (
                    int.from_bytes(cpu.mem_read(stack + 8 * i, width), "little")
                    == value
                )
            assert [cpu.reg_read(arm.UC_ARM64_REG_S0 + i) for i in range(2)] == [
                0x3FC00000,
                0x40000000,
            ]
            assert len(calls) == int(action == 0 and source == 0x1002 and tool == 1)
            total += 1
    print(f"{total} ARM64 dispatch cases passed")


if __name__ == "__main__":
    run(Path(sys.argv[1]))
