"""Compares a listing from test_disasmthumb with objdump's idea of the same bytes."""
import re
import struct
import subprocess
import sys
import tempfile

AT = 0x1000  # where the listing's instructions are
# In the place of what the Cortex-M3 leaves unpredictable
ARMV8 = {"bxns", "blxns", "tt", "ttt", "tta", "ttat", "clrm", "sevl"}
SPECIAL = {"cpsr_f": "apsr", "cpsr": "apsr", "apsr_nzcvq": "apsr"}


def reserved(code, text, raw):
    """Forms that mean nothing on the Cortex-M3, and that both make something of."""
    if raw.startswith("undefined") or "UNPREDICTABLE" in raw or "UNDEFINED" in raw or raw.split("\t")[0] in ARMV8:
        return True
    if len(code) == 4:
        return False
    op, low = int(code[:4], 16), int(code[4:], 16)
    if op >> 4 in (0xFA9, 0xFAB) and op & 15 != low & 15:  # REV and CLZ name their operand twice
        return True
    if text.startswith(("PLD", "PLI")) and raw.startswith(("pldw", "ldrsh")):
        return True
    if re.match(r"ldrs?[bh]?t\t.*\[pc", raw) or re.match(r"(add|sub)\.w\t.*, pc, #", raw):
        return True
    if re.match(r"(strex|ldrex[bh])\t.*\[pc", raw):
        return True
    return text.startswith(("MSR", "MRS")) and ("?" in text or "unknown" in raw)


def canonical(text):
    text = text.lower().strip()
    name, _, rest = text.partition(" ")
    name = re.sub(r"\.[nw]$", "", name)
    return name + " " + re.sub(r"\s", "", rest)


def ours(text):
    if text.startswith("NOP "):
        return "nop %d" % int(text[4:], 16)
    text = re.sub(r"#(-?)([0-9A-F]+)", lambda m: "#" + m[1] + str(int(m[2], 16)), text)
    text = re.sub(r"(?<=[ ,])([0-9A-F]{4,8})$", lambda m: "@%x" % int(m[1], 16), text)
    return canonical(text)


def ranges(text):  # objdump lists every register
    def expand(m):
        out = []
        for part in m[1].split(","):
            first, _, last = part.partition("-")
            if last:
                out += ["r%d" % i for i in range(int(first[1:]), int(last[1:]) + 1)]
            else:
                out.append(first)
        return "{" + ",".join(out) + "}"
    return re.sub(r"\{([^}]*)\}", expand, text)


def objdumps(text, slot):
    text = text.replace("\t", " ").split("@")[0].split(";")[0]
    text = re.sub(r"<[^>]*>", "", text)
    text = re.sub(r"\bsl\b", "r10", text)
    text = re.sub(r"\bfp\b", "r11", text)
    text = re.sub(r"\bip\b", "r12", text)
    if text.startswith(("svc", "bkpt")):
        return "%s %02x" % (text[:4].strip(), int(text.split()[1], 0))
    text = re.sub(r"0x([0-9a-f]+)", lambda m: "@%x" % ((int(m[1], 16) - slot + AT) & 0xFFFFFFFF), text)
    text = canonical(text)
    def literal(m):
        return "@%x" % ((AT + 4 + int(m[1] or 0)) & 0xFFFFFFFF)
    text = re.sub(r"\[pc(?:,#(-?\d+))?\]!?$", literal, text)
    text = re.sub(r"\[pc\],#(-?\d+)$", literal, text)  # writes back to PC, which means nothing
    text = re.sub(r",#0\]$", "]", text)
    m = re.match(r"(add|sub)w? (\w+),pc,#(\d+)$", text)
    if m:
        text = "adr %s,@%x" % (m[2], AT + 4 + int(m[3]) * (1 if m[1] == "add" else -1))
    m = re.match(r"mov(s?) (\w+,\w+),(lsl|lsr|asr|ror|rrx)(#\d+)?$", text)
    if m:
        text = m[3] + m[1] + " " + m[2] + ("," + m[4] if m[4] else "")
    return text


def same(a, b):
    a, b = ranges(a), ranges(b)
    if a == b:
        return True
    def loose(t):
        name, _, rest = t.partition(" ")
        name = {"ldmia": "ldm", "stmia": "stm", "bhs": "bcs", "blo": "bcc"}.get(name, name)
        if name == "stmdb" and rest.startswith("sp!,"): name, rest = "push", rest[4:]
        if name == "ldm" and rest.startswith("sp!,"): name, rest = "pop", rest[4:]
        if name.startswith("neg"): name, rest = "rsb" + name[3:], rest + ",#0"
        if name == "nop" and rest: rest = rest.strip("{}")
        if name == "nop" and not rest: name, rest = "mov", "r8,r8"
        if name == "str" and rest.endswith("[sp,#-4]!"): name, rest = "push", "{" + rest.split(",")[0] + "}"
        if name == "ldr" and rest.endswith("[sp],#4"): name, rest = "pop", "{" + rest.split(",")[0] + "}"
        rest = re.sub(r"(\[\w+)(,#-?0)?\]!?", r"\1]", rest)
        rest = re.sub(r"#(-?\d+)", lambda m: "#%d" % (int(m[1]) & 0xFFFFFFFF), rest)
        for k, v in SPECIAL.items():
            rest = re.sub(r"\b%s\b" % k, v, rest)
        parts = rest.split(",")
        # ADD R0,R0,R1 and ADD R0,R1 are the same, as are SP's
        if len(parts) >= 3 and parts[0] == parts[1] and "[" not in rest and "{" not in rest:
            parts = parts[1:]
        if name in ("muls",) and parts[0] == parts[-1]:
            parts = parts[:-1]
        return name, parts
    return loose(a) == loose(b)


lines = [line.rstrip("\n").split(" ", 1) for line in open(sys.argv[1])]
memory, slots = bytearray(), []
for code, _ in lines:
    slots.append(len(memory))
    memory += b"".join(struct.pack("<H", int(code[i:i + 4], 16)) for i in range(0, len(code), 4))
    if len(code) == 4:
        memory += b"\x00\xbf" * (5 if code.startswith("BF") else 1)
with tempfile.NamedTemporaryFile() as f:
    f.write(memory)
    f.flush()
    out = subprocess.run(["arm-none-eabi-objdump", "-D", "-z", "-b", "binary", "-marm", "-Mforce-thumb", f.name],
                         capture_output=True, text=True, check=True).stdout
theirs = {}
for line in out.splitlines():
    m = re.match(r"\s*([0-9a-f]+):\t[0-9a-f ]+\t(.*)", line)
    if m:
        theirs[int(m[1], 16)] = m[2]
bad = skipped = 0
kinds = {}
for (code, text), slot in zip(lines, slots):
    raw = theirs.get(slot, "nothing")
    if reserved(code, text, raw):
        skipped += 1
    elif not same(ours(text), objdumps(raw, slot)):
        bad += 1
        kind = text.split(" ")[0], raw.split("\t")[0]
        kinds[kind] = kinds.get(kind, 0) + 1
        if kinds[kind] <= 1 and len(kinds) <= 70:
            print(code, repr(text), "objdump:", repr(raw), objdumps(raw, slot))
if bad:
    sys.exit("disasmthumb: FAILED, %d differ" % bad)
print("disasmthumb: %d instructions agree with objdump, %d are reserved" % (len(lines) - skipped, skipped))
