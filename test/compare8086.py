#!/usr/bin/env python3
"""Compares the 8086 disassembler (see test_disasm8086.cpp) with objdump, for what
objdump knows: later processors use some of the 8086's undocumented opcodes."""
import os
import re
import subprocess
import sys
import tempfile

NAMES = {"XLATB": "XLAT", "REPZ": "REPE", "REPNZ": "REPNE", "FWAIT": "WAIT", "SAL": "SHL", "JP": "JPE", "JNP": "JPO"}


def known(code):
    op, reg = code[0], code[1] >> 3 & 7
    if 0x60 <= op < 0x70 or op in (0x0F, 0x82, 0xC0, 0xC1, 0xC8, 0xC9, 0xD6, 0xF1) or 0xD8 <= op < 0xE0:
        return False
    if op in (0xF0, 0xF2, 0xF3, 0x26, 0x2E, 0x36, 0x3E, 0x9B): # prefixes, on their own here
        return False
    if op in (0x8C, 0x8E) and (reg > 3 or op == 0x8E and reg == 1):
        return False
    if op in (0x8F, 0xC6, 0xC7) and reg or op in (0xF6, 0xF7) and reg == 1:
        return False
    if 0xD0 <= op < 0xD4 and reg == 6 or op == 0xFF and reg == 7 or op == 0xFE and reg > 1:
        return False
    # These need an operand in memory.
    return not (code[1] >= 0xC0 and (op in (0x8D, 0xC4, 0xC5) or op == 0xFF and reg in (3, 5)))


def split(text):
    text = re.sub(r"\s+", " ", re.sub(r"[;#].*", "", text).strip().upper())
    name, _, rest = text.replace("INT3", "INT 0X3").partition(" ")
    return NAMES.get(name, name), rest


def ours(text):
    name, rest = split(text)
    rest = re.sub(r"\b[BW]\[", "[", rest) # the size is compared separately
    return f"{name} " + re.sub(r"\b([0-9A-F]{4}|[0-9A-F]{2})\b", lambda m: str(int(m[0], 16)), rest)


def objdumps(text):
    name, rest = split(text)
    if name in ("MOVS", "CMPS", "STOS", "LODS", "SCAS"):
        return f"{name}{'B' if 'BYTE' in rest else 'W'} "
    if name == "XLAT" or name in ("AAM", "AAD") and rest == "0XA":
        rest = ""
    rest = re.sub(r"\bDS:(0X[0-9A-F]+)", r"[\1]", rest)
    rest = re.sub(r"\b(BYTE|WORD) PTR ", "", rest).replace("DWORD PTR ", "" if name in ("LES", "LDS") else "FAR ")
    return f"{name} " + re.sub(r"\b0X[0-9A-F]+", lambda m: str(int(m[0], 16)), rest)


lines = [l.rstrip("\n").split(" ", 2) for l in open(sys.argv[1])]
wrong = compared = 0
for start in range(0, len(lines), 0x2000): # 64K of code each
    part = lines[start:start + 0x2000]
    memory = bytearray(b"\x90" * 0x10000)
    for at, code, _ in part:
        if known(bytes.fromhex(code) + b"\x90"): # the others could run on into the next
            memory[int(at, 16):int(at, 16) + len(code) // 2] = bytes.fromhex(code)
    with tempfile.NamedTemporaryFile(delete=False) as f:
        f.write(memory)
    out = subprocess.run(["objdump", "-D", "-z", "-b", "binary", "-m", "i8086", "-M", "intel", "--insn-width=8", f.name],
                         capture_output=True, text=True, check=True).stdout
    os.unlink(f.name)
    theirs = {}
    for l in out.splitlines():
        if m := re.match(r"\s*([0-9a-f]+):\t([0-9a-f ]+?)\s*\t(.*)", l):
            theirs[int(m[1], 16)] = m[2].replace(" ", "").upper(), m[3]
    for at, code, text in part:
        raw = bytes.fromhex(code) + b"\x90"
        if not known(raw):
            continue
        compared += 1
        bytes_, other = theirs.get(int(at, 16), ("", "nothing"))
        if bytes_ != code or ours(text) != objdumps(other):
            wrong += 1
            if wrong <= 9999:
                print(f"{at} {code} {text!r} {ours(text)!r}, objdump: {bytes_} {other!r} {objdumps(other)!r}")
        # The size that is left out above must be right, too.
        size = re.search(r"([BW])\[", text)
        their = re.search(r"\b(BYTE|WORD) PTR", other)
        if size and (not their or their[1][0] != size[1]):
            wrong += 1
            print(f"{at} {code} {text!r} has the wrong size, objdump: {other!r}")
print(f"disasm8086: {compared} instructions agree with objdump" if not wrong else f"disasm8086: FAILED, {wrong} differ")
sys.exit(wrong != 0)
