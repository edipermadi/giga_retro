#!/usr/bin/env python3
"""Assembles what the Z80 disassembler wrote (see test_disasmz80.cpp) with
programs/z80asm.py, and compares the bytes. Instructions that the assembler
doesn't know must be undocumented ones."""
import re
import sys

sys.path.insert(0, sys.argv[2])
from z80asm import Assembler

same = undocumented = 0
for line in open(sys.argv[1]):
    code, text = line.rstrip("\n").split(" ", 1)
    if text == "undocumented" or re.search(r"I[XY][HL]", text):
        undocumented += 1
        continue
    if code[:4] in ("ED63", "ED6B"): # like 22 and 2A, which the assembler prefers
        code = {"ED63": "22", "ED6B": "2A"}[code[:4]] + code[4:]
    # Numbers have two or four digits, except the bits' and IM's.
    source = re.sub(r"(?<![0-9A-Z'])(\d[0-9A-F]{3}|\d[0-9A-F])(?![0-9A-Z])", r"\1H", text)
    a = Assembler()
    for a.final in False, True:
        memory = a.run([" ORG 1800H", " " + source])
    if bytes(memory[k] for k in sorted(memory)).hex().upper() != code:
        sys.exit(f"{code} {text} assembles differently")
    same += 1
print(f"disasmz80: {same} instructions assemble to the same bytes, {undocumented} are undocumented")
