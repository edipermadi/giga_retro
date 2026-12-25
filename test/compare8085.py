#!/usr/bin/env python3
"""Compares the 8085 disassembler with the Z80's (see test_disasm8085.cpp), by
translating Zilog's names to Intel's. The Z80 runs all of the 8080's code."""
import re
import sys

ALU = {"ADD A": ("ADD", "ADI"), "ADC A": ("ADC", "ACI"), "SUB": ("SUB", "SUI"), "SBC A": ("SBB", "SBI"),
       "AND": ("ANA", "ANI"), "XOR": ("XRA", "XRI"), "OR": ("ORA", "ORI"), "CP": ("CMP", "CPI")}
SAME = {"NOP": "NOP", "RLCA": "RLC", "RRCA": "RRC", "RLA": "RAL", "RRA": "RAR", "DAA": "DAA", "CPL": "CMA",
        "SCF": "STC", "CCF": "CMC", "HALT": "HLT", "RET": "RET", "DI": "DI", "EI": "EI", "EX DE,HL": "XCHG",
        "EX (SP),HL": "XTHL", "JP (HL)": "PCHL", "LD SP,HL": "SPHL"}
PAIR = {"BC": "B", "DE": "D", "HL": "H", "SP": "SP", "AF": "PSW"}
R = r"([BCDEHLA]|\(HL\))"
# Where the 8085 differs from the Z80, from Intel's manual and Dehnhardt and
# Sorensen's article about the undocumented ones
OWN = {0x08: "DSUB", 0x10: "ARHL", 0x18: "RDEL", 0x20: "RIM", 0x28: "LDHI 34", 0x30: "SIM", 0x38: "LDSI 34",
       0xCB: "RSTV", 0xD9: "SHLX", 0xDD: "JNK 1234", 0xED: "LHLX", 0xFD: "JK 1234"}


def intel(z):
    reg = lambda r: "M" if r == "(HL)" else r
    if z in SAME:
        return SAME[z]
    if m := re.fullmatch(rf"LD {R},{R}", z):
        return f"MOV {reg(m[1])},{reg(m[2])}"
    if m := re.fullmatch(rf"LD {R},(\d\d)", z):
        return f"MVI {reg(m[1])},{m[2]}"
    if m := re.fullmatch(r"LD (BC|DE|HL|SP),(\d{4})", z):
        return f"LXI {PAIR[m[1]]},{m[2]}"
    if m := re.fullmatch(r"LD \((BC|DE)\),A", z):
        return f"STAX {PAIR[m[1]]}"
    if m := re.fullmatch(r"LD A,\((BC|DE)\)", z):
        return f"LDAX {PAIR[m[1]]}"
    if m := re.fullmatch(r"LD \((\d{4})\),(A|HL)", z):
        return f"{'STA' if m[2] == 'A' else 'SHLD'} {m[1]}"
    if m := re.fullmatch(r"LD (A|HL),\((\d{4})\)", z):
        return f"{'LDA' if m[1] == 'A' else 'LHLD'} {m[2]}"
    if m := re.fullmatch(r"ADD HL,(\w\w)", z):
        return f"DAD {PAIR[m[1]]}"
    if m := re.fullmatch(r"(INC|DEC) (BC|DE|HL|SP)", z):
        return f"{'INX' if m[1] == 'INC' else 'DCX'} {PAIR[m[2]]}"
    if m := re.fullmatch(rf"(INC|DEC) {R}", z):
        return f"{'INR' if m[1] == 'INC' else 'DCR'} {reg(m[2])}"
    if m := re.fullmatch(r"(PUSH|POP) (\w\w)", z):
        return f"{m[1]} {PAIR[m[2]]}"
    if m := re.fullmatch(r"(JP|CALL) (?:(\w+),)?(\d{4})", z):
        letter = m[1][0]
        return f"{letter}{m[2]} {m[3]}" if m[2] else f"{'JMP' if letter == 'J' else 'CALL'} {m[3]}"
    if m := re.fullmatch(r"RET (\w+)", z):
        return f"R{m[1]}"
    if m := re.fullmatch(r"RST (\w\w)", z):
        return f"RST {int(m[1], 16) // 8}"
    if m := re.fullmatch(r"OUT \((\d\d)\),A", z):
        return f"OUT {m[1]}"
    if m := re.fullmatch(r"IN A,\((\d\d)\)", z):
        return f"IN {m[1]}"
    if m := re.fullmatch(rf"(.*?)[ ,](?:{R}|(\d\d))", z):
        return f"{ALU[m[1]][0]} {reg(m[2])}" if m[2] else f"{ALU[m[1]][1]} {m[3]}"
    raise ValueError(z)


wrong = 0
for ours, zilog in zip(open(sys.argv[1]), open(sys.argv[2])):
    op, text = int(ours[:2], 16), ours[3:].rstrip("\n")
    expected = OWN.get(op) or intel(zilog[3:].rstrip("\n"))
    if text != expected:
        wrong += 1
        print(f"{op:02X} is {text}, not {expected}")
print("disasm8085: 256 opcodes agree with the Z80's" if not wrong else "disasm8085: FAILED")
sys.exit(wrong != 0)
