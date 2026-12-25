#!/usr/bin/env python3
"""A small Z80 assembler: z80asm.py source.asm > program.hex

Knows the documented instructions, labels, ORG, EQU, DB, DW and DS, and writes
Intel HEX. Expressions are Python's, with 0FFH, 0101B, 'A' and $ besides."""
import re
import sys

R = {r: i for i, r in enumerate("B C D E H L (HL) A".split())}
PAIRS = {"BC": 0, "DE": 1, "HL": 2, "SP": 3}
STACK = {"BC": 0, "DE": 1, "HL": 2, "AF": 3}
CONDITIONS = {c: i for i, c in enumerate("NZ Z NC C PO PE P M".split())}
ALU = "ADD ADC SUB SBC AND XOR OR CP".split()
SHIFTS = "RLC RRC RL RR SLA SRA ? SRL".split()
PLAIN = {
    "NOP": [0], "RLCA": [7], "RRCA": [0x0F], "RLA": [0x17], "RRA": [0x1F], "DAA": [0x27], "CPL": [0x2F],
    "SCF": [0x37], "CCF": [0x3F], "HALT": [0x76], "RET": [0xC9], "EXX": [0xD9], "DI": [0xF3], "EI": [0xFB],
    "NEG": [0xED, 0x44], "RETN": [0xED, 0x45], "RETI": [0xED, 0x4D], "RRD": [0xED, 0x67], "RLD": [0xED, 0x6F],
    **{n + s: [0xED, 0xA0 + i + j] for i, n in enumerate(("LD", "CP", "IN", "OT"))
       for j, s in ((0, "I"), (8, "D"), (16, "IR"), (24, "DR"))},
    "OUTI": [0xED, 0xA3], "OUTD": [0xED, 0xAB],
}
FIXED = {
    "EX AF,AF'": [0x08], "EX DE,HL": [0xEB], "EX (SP),HL": [0xE3], "JP (HL)": [0xE9], "LD SP,HL": [0xF9],
    "LD (BC),A": [0x02], "LD (DE),A": [0x12], "LD A,(BC)": [0x0A], "LD A,(DE)": [0x1A],
    "LD I,A": [0xED, 0x47], "LD R,A": [0xED, 0x4F], "LD A,I": [0xED, 0x57], "LD A,R": [0xED, 0x5F],
    "IM 0": [0xED, 0x46], "IM 1": [0xED, 0x56], "IM 2": [0xED, 0x5E],
}


class Assembler:
    def __init__(self):
        self.symbols, self.at, self.final = {}, 0, False

    def value(self, text):
        text = re.sub(r"'(.)'", lambda m: str(ord(m[1])), text)
        text = re.sub(r"\b(\d[0-9A-F]*)H\b", r"0x\1", text, flags=re.I)
        text = re.sub(r"\b([01]+)B\b", r"0b\1", text, flags=re.I).replace("$", str(self.at))
        try:
            return int(eval(text, {"__builtins__": {}}, self.symbols))
        except NameError:
            if self.final:
                raise
            return self.at

    def byte(self, text):
        v = self.value(text)
        if self.final and not -128 <= v <= 255:
            raise ValueError(f"{text} is not a byte")
        return [v & 255]

    def word(self, text):
        v = self.value(text) & 0xFFFF
        return [v & 255, v >> 8]

    def relative(self, text):
        d = self.value(text) - self.at - 2
        if self.final and not -128 <= d <= 127:
            raise ValueError(f"{text} is too far away")
        return [d & 255]

    def encode(self, op, args):
        whole = f"{op} {','.join(args)}"
        if not args and op in PLAIN:
            return PLAIN[op]
        if whole in FIXED:
            return FIXED[whole]
        # IX and IY work as HL does, after a prefix and with an offset.
        for name, prefix in ("IX", 0xDD), ("IY", 0xFD):
            if any(re.search(rf"\b{name}\b", a) for a in args):
                offset, plain = [], []
                for a in args:
                    m = re.fullmatch(rf"\({name}(.*)\)", a)
                    if m and op != "JP":
                        offset = self.byte(m[1] or "0")
                    plain.append("(HL)" if m else re.sub(rf"\b{name}\b", "HL", a))
                code = self.encode(op, plain)
                if code[0] == 0xCB:
                    return [prefix, 0xCB, *offset, code[1]]
                return [prefix, code[0], *offset, *code[1:]]
        a, b = (args + ["", ""])[:2]
        inside = lambda s: s[1:-1] if s.startswith("(") and s.endswith(")") else None
        if op == "LD":
            if a in R and b in R:
                return [0x40 | R[a] << 3 | R[b]]
            if a == "A" and inside(b):
                return [0x3A, *self.word(b)]
            if b == "A" and inside(a):
                return [0x32, *self.word(a)]
            if a in PAIRS and inside(b):
                return ([0x2A] if a == "HL" else [0xED, 0x4B | PAIRS[a] << 4]) + self.word(b)
            if b in PAIRS and inside(a):
                return ([0x22] if b == "HL" else [0xED, 0x43 | PAIRS[b] << 4]) + self.word(a)
            if a in R:
                return [0x06 | R[a] << 3, *self.byte(b)]
            if a in PAIRS:
                return [0x01 | PAIRS[a] << 4, *self.word(b)]
        if op in ("ADD", "ADC", "SBC") and a == "HL":
            code = {"ADD": [0x09], "ADC": [0xED, 0x4A], "SBC": [0xED, 0x42]}[op]
            return code[:-1] + [code[-1] | PAIRS[b] << 4]
        if op in ALU:
            source = b or a
            return [0x80 | ALU.index(op) << 3 | R[source]] if source in R else [0xC6 | ALU.index(op) << 3, *self.byte(source)]
        if op in ("INC", "DEC"):
            down = op == "DEC"
            return [0x03 | down << 3 | PAIRS[a] << 4] if a in PAIRS else [0x04 | down | R[a] << 3]
        if op in ("PUSH", "POP"):
            return [(0xC5 if op == "PUSH" else 0xC1) | STACK[a] << 4]
        if op in ("JP", "CALL"):
            base, always = (0xC2, 0xC3) if op == "JP" else (0xC4, 0xCD)
            return [base | CONDITIONS[a] << 3, *self.word(b)] if b else [always, *self.word(a)]
        if op == "JR":
            return [0x20 | CONDITIONS[a] << 3, *self.relative(b)] if b else [0x18, *self.relative(a)]
        if op == "DJNZ":
            return [0x10, *self.relative(a)]
        if op == "RET":
            return [0xC0 | CONDITIONS[a] << 3]
        if op == "RST":
            return [0xC7 | self.value(a)]
        if op == "IN":
            return [0xED, 0x40 | R[a] << 3] if b == "(C)" else [0xDB, *self.byte(b)]
        if op == "OUT":
            return [0xED, 0x41 | R[b] << 3] if a == "(C)" else [0xD3, *self.byte(a)]
        if op in SHIFTS:
            return [0xCB, SHIFTS.index(op) << 3 | R[a]]
        if op in ("BIT", "RES", "SET"):
            return [0xCB, (("BIT", "RES", "SET").index(op) + 1) << 6 | self.value(a) << 3 | R[b]]
        raise ValueError(f"unknown instruction {whole}")

    def run(self, lines):
        memory = {}
        self.at = 0
        for number, line in enumerate(lines, 1):
            line = re.sub(r";(?=(?:[^']*'[^']*')*[^']*$).*", "", line).rstrip()
            m = re.match(r"(?:(\w+):?)?(?:\s+(\S+)\s*(.*))?$", line)
            label, op, rest = m.groups()
            op = (op or "").upper()
            args = [a.strip() for a in re.split(r",(?![^(]*\))(?=(?:[^']*'[^']*')*[^']*$)", rest or "") if a.strip()]
            try:
                if op == "EQU":
                    self.symbols[label] = self.value(args[0])
                    continue
                if op == "ORG":
                    self.at = self.value(args[0])
                if label:
                    self.symbols[label] = self.at
                if op in ("", "ORG", "END"):
                    continue
                if op == "DS":
                    self.at += self.value(args[0])
                    continue
                if op == "DB":
                    code = [b for a in args for b in self.byte(a)]
                elif op == "DW":
                    code = [b for a in args for b in self.word(a)]
                else:
                    names = "|".join([*R, *PAIRS, "AF'", "AF", "IX", "IY", "I", *CONDITIONS]).replace("(", r"\(").replace(")", r"\)")
                    args = [a.upper() if re.fullmatch(rf"(?i){names}|\(\w\w?([+-].*)?\)", a) else a for a in args]
                    code = self.encode(op, args)
            except Exception as e:
                sys.exit(f"line {number}: {e!r}: {line}")
            for b in code:
                memory[self.at] = b
                self.at += 1
        return memory


def main():
    lines = open(sys.argv[1]).read().splitlines()
    assembler = Assembler()
    assembler.run(lines)
    assembler.final = True
    memory = assembler.run(lines)
    at = sorted(memory)
    while at:
        n = 1
        while n < min(16, len(at)) and at[n] == at[0] + n:
            n += 1
        record = [n, at[0] >> 8, at[0] & 255, 0, *(memory[a] for a in at[:n])]
        print(":" + bytes(record + [-sum(record) & 255]).hex().upper())
        at = at[n:]
    print(":00000001FF")


if __name__ == "__main__":
    main()
