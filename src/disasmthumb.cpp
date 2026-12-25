// Thumb-2 as the Cortex-M3 has it. Instructions in an IT block look the same as
// outside it, so the flags they leave alone there still have their S.
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "disassembler.h"

namespace retro {
namespace {

const char *const kRegisters[16] = {"R0", "R1", "R2",  "R3",  "R4",  "R5", "R6", "R7",
                                    "R8", "R9", "R10", "R11", "R12", "SP", "LR", "PC"};
const char *const kConditions[16] = {"EQ", "NE", "CS", "CC", "MI", "PL", "VS", "VC",
                                     "HI", "LS", "GE", "LT", "GT", "LE", "AL", ""};
const char *const kShifts[4] = {"LSL", "LSR", "ASR", "ROR"};

struct Text {
    char *const out;
    int length = 0;

    explicit Text(char *to) : out(to) { *out = 0; }
    void add(const char *format, ...) __attribute__((format(printf, 2, 3))) {
        if (_full) return;
        va_list args;
        va_start(args, format);
        length += vsnprintf(out + length, size_t(kCodeText - length), format, args);
        va_end(args);
        if (length < kCodeText) return;
        _full = true; // only long register lists: ends them after a comma
        length = kCodeText - 3;
        while (out[length - 1] != ',') length--;
        strcpy(out + length, "..");
    }

private:
    bool _full = false;
};

const char *R(uint32_t i) { return kRegisters[i & 15]; }

void list(Text &t, uint32_t registers) {
    t.add("{");
    for (uint32_t i = 0; i < 16; i++) {
        if (!(registers >> i & 1)) continue;
        uint32_t last = i;
        while (last < 12 && registers >> (last + 1) & 1) last++;
        t.add("%s%s", t.out[t.length - 1] == '{' ? "" : ",", R(i));
        if (last > i) t.add("%s%s", last > i + 1 ? "-" : ",", R(last));
        i = last;
    }
    t.add("}");
}

// ,LSL #n and the like after a register
void shift(Text &t, uint32_t type, uint32_t amount) {
    if (type == 3 && !amount) t.add(",RRX");
    else if (type || amount) t.add(",%s #%X", kShifts[type], unsigned(amount ? amount : 32));
}

bool misc16(Text &t, uint32_t at, uint32_t op) {
    const uint32_t rd = op & 7, rm = op >> 3 & 7;
    switch (op >> 8 & 15) {
    case 0: t.add("%s SP,#%X", op & 0x80 ? "SUB" : "ADD", unsigned((op & 0x7F) * 4)); return true;
    case 1: case 3: case 9: case 11:
        t.add("%s %s,%04X", op & 0x800 ? "CBNZ" : "CBZ", R(rd), unsigned(at + 4 + ((op >> 3 & 0x40) | (op >> 2 & 0x3E))));
        return true;
    case 2: {
        static const char *const names[] = {"SXTH", "SXTB", "UXTH", "UXTB"};
        t.add("%s %s,%s", names[op >> 6 & 3], R(rd), R(rm));
        return true;
    }
    case 4: case 5: case 12: case 13: {
        const bool pop = op & 0x800;
        const uint32_t registers = (op & 0xFF) | (op & 0x100) << (pop ? 7 : 6);
        if (!registers) return false;
        t.add(pop ? "POP " : "PUSH ");
        list(t, registers);
        return true;
    }
    case 6:
        if ((op & 0xFFEC) != 0xB660) return false;
        t.add("CPSI%s %s%s", op & 0x10 ? "D" : "E", op & 2 ? "I" : "", op & 1 ? "F" : "");
        return true;
    case 10: {
        static const char *const names[] = {"REV", "REV16", "", "REVSH"};
        if ((op >> 6 & 3) == 2) return false;
        t.add("%s %s,%s", names[op >> 6 & 3], R(rd), R(rm));
        return true;
    }
    case 14: t.add("BKPT %02X", unsigned(op & 0xFF)); return true;
    case 15: {
        const uint32_t condition = op >> 4 & 15, mask = op & 15;
        static const char *const hints[] = {"NOP", "YIELD", "WFE", "WFI", "SEV"};
        if (!mask) {
            if (condition < 5) t.add("%s", hints[condition]);
            else t.add("NOP %X", unsigned(condition));
            return true;
        }
        t.add("IT");
        const int others = 3 - __builtin_ctz(mask);
        for (int i = 0; i < others; i++) t.add((mask >> (3 - i) & 1) == (condition & 1) ? "T" : "E");
        t.add(" %s", kConditions[condition]);
        return true;
    }
    default: return false;
    }
}

bool narrow(Text &t, uint32_t at, uint32_t op) {
    const uint32_t rd = op & 7, rm = op >> 3 & 7, rn = op >> 6 & 7, high = op >> 8 & 7;
    const uint32_t imm5 = op >> 6 & 31, imm8 = op & 0xFF;
    switch (op >> 12) {
    case 0: case 1:
        if (op >> 11 == 3) {
            t.add("%s %s,%s,", op & 0x200 ? "SUBS" : "ADDS", R(rd), R(rm));
            if (op & 0x400) t.add("#%X", unsigned(rn));
            else t.add("%s", R(rn));
        } else if (!(op >> 6)) {
            t.add("MOVS %s,%s", R(rd), R(rm));
        } else {
            t.add("%sS %s,%s,#%X", kShifts[op >> 11], R(rd), R(rm), unsigned(imm5 ? imm5 : 32));
        }
        return true;
    case 2: case 3: {
        static const char *const names[] = {"MOVS", "CMP", "ADDS", "SUBS"};
        t.add("%s %s,#%X", names[op >> 11 & 3], R(high), unsigned(imm8));
        return true;
    }
    case 4: {
        if (op >= 0x4800) {
            t.add("LDR %s,%04X", R(high), unsigned((at + 4) & ~3u) + unsigned(imm8 * 4));
            return true;
        }
        if (op < 0x4400) {
            static const char *const names[] = {"ANDS", "EORS", "LSLS", "LSRS", "ASRS", "ADCS", "SBCS", "RORS",
                                                "TST",  "RSBS", "CMP",  "CMN",  "ORRS", "MULS", "BICS", "MVNS"};
            t.add("%s %s,%s%s", names[op >> 6 & 15], R(rd), R(rm), (op >> 6 & 15) == 9 ? ",#0" : "");
            return true;
        }
        static const char *const names[] = {"ADD", "CMP", "MOV"};
        const uint32_t from = op >> 3 & 15;
        if ((op >> 8 & 3) == 3) t.add("%s %s", op & 0x80 ? "BLX" : "BX", R(from));
        else t.add("%s %s,%s", names[op >> 8 & 3], R(rd | (op >> 4 & 8)), R(from));
        return true;
    }
    case 5: {
        static const char *const names[] = {"STR", "STRH", "STRB", "LDRSB", "LDR", "LDRH", "LDRB", "LDRSH"};
        t.add("%s %s,[%s,%s]", names[op >> 9 & 7], R(rd), R(rm), R(rn));
        return true;
    }
    case 6: case 7: case 8: case 9: {
        static const char *const names[] = {"STR", "LDR", "STRB", "LDRB", "STRH", "LDRH", "STR", "LDR"};
        const uint32_t which = (op >> 11) - 12;
        const bool stack = op >> 12 == 9;
        const uint32_t offset = stack ? imm8 * 4 : imm5 << (which < 2 ? 2 : which < 4 ? 0 : 1);
        t.add("%s %s,[%s", names[which], R(stack ? high : rd), R(stack ? 13 : rm));
        if (offset) t.add(",#%X", unsigned(offset));
        t.add("]");
        return true;
    }
    case 10:
        if (op & 0x800) t.add("ADD %s,SP,#%X", R(high), unsigned(imm8 * 4));
        else t.add("ADR %s,%04X", R(high), unsigned((at + 4) & ~3u) + unsigned(imm8 * 4));
        return true;
    case 11: return misc16(t, at, op);
    case 12:
        if (!imm8) return false;
        t.add("%s %s%s,", op & 0x800 ? "LDM" : "STM", R(high), op & 0x800 && imm8 >> high & 1 ? "" : "!");
        list(t, imm8);
        return true;
    case 13:
        if ((op >> 8 & 15) == 14) return false;
        if ((op >> 8 & 15) == 15) t.add("SVC %02X", unsigned(imm8));
        else t.add("B%s %04X", kConditions[op >> 8 & 15], unsigned(at + 4 + uint32_t(int8_t(imm8) * 2)));
        return true;
    default: t.add("B %04X", unsigned(at + 4 + uint32_t(int32_t(op << 21) >> 20))); return true;
    }
}

const char *special(uint32_t which) {
    static const char *const names[] = {"APSR", "IAPSR", "EAPSR", "XPSR", "", "IPSR", "EPSR", "IEPSR", "MSP", "PSP"};
    static const char *const masks[] = {"PRIMASK", "BASEPRI", "BASEPRI_MAX", "FAULTMASK", "CONTROL"};
    if (which < 10 && which != 4) return names[which];
    return which >= 16 && which <= 20 ? masks[which - 16] : "?";
}

// The names, or null; the operand is left to the caller.
bool process(Text &t, uint32_t op, uint32_t rd, bool &move) {
    static const char *const names[16] = {"AND", "BIC", "ORR", "ORN", "EOR", "",    "",    "",
                                          "ADD", "",    "ADC", "SBC", "",    "SUB", "RSB", ""};
    const uint32_t which = op >> 5 & 15, rn = op & 15;
    const bool s = op & 0x10;
    if (!*names[which]) return false;
    if (rd == 15) {
        const char *test = which == 0 ? "TST" : which == 4 ? "TEQ" : which == 8 ? "CMN" : which == 13 ? "CMP" : nullptr;
        if (!test || !s) return false;
        t.add("%s %s,", test, R(rn));
        return true;
    }
    move = rn == 15 && (which == 2 || which == 3);
    if (move) t.add("%s%s %s,", which == 2 ? "MOV" : "MVN", s ? "S" : "", R(rd));
    else t.add("%s%s %s,%s,", names[which], s ? "S" : "", R(rd), R(rn));
    return true;
}

bool plain(Text &t, uint32_t at, uint32_t op, uint32_t low) {
    const uint32_t rn = op & 15, rd = low >> 8 & 15, imm12 = (op & 0x400) << 1 | (low >> 4 & 0x700) | (low & 0xFF);
    const uint32_t lsb = (low >> 10 & 0x1C) | (low >> 6 & 3), width = low & 31;
    if (rd == 15) return false;
    switch (op >> 4 & 31) {
    case 0: case 10:
        if (rn == 15) t.add("ADR %s,%04X", R(rd), unsigned(((at + 4) & ~3u) + (op & 0x80 ? 0 - imm12 : imm12)));
        else t.add("%s %s,%s,#%X", op & 0x80 ? "SUBW" : "ADDW", R(rd), R(rn), unsigned(imm12));
        return true;
    case 4: case 12: t.add("%s %s,#%X", op & 0x80 ? "MOVT" : "MOVW", R(rd), unsigned(rn << 12 | imm12)); return true;
    case 16: case 18: case 24: case 26:
        if (op & 0x20 && !lsb) return false;
        t.add("%s %s,#%X,%s", op & 0x80 ? "USAT" : "SSAT", R(rd), unsigned(width + !(op & 0x80)), R(rn));
        if (lsb) shift(t, op & 0x20 ? 2 : 0, lsb);
        return true;
    case 20: case 28:
        if (lsb + width > 31) return false;
        t.add("%s %s,%s,#%X,#%X", op & 0x80 ? "UBFX" : "SBFX", R(rd), R(rn), unsigned(lsb), unsigned(width + 1));
        return true;
    case 22:
        if (width < lsb) return false;
        if (rn == 15) t.add("BFC %s,", R(rd));
        else t.add("BFI %s,%s,", R(rd), R(rn));
        t.add("#%X,#%X", unsigned(lsb), unsigned(width - lsb + 1));
        return true;
    default: return false;
    }
}

bool branches(Text &t, uint32_t at, uint32_t op, uint32_t low) {
    const uint32_t s = op >> 10 & 1, j1 = low >> 13 & 1, j2 = low >> 11 & 1;
    if (low & 0x1000) {
        const uint32_t offset = s << 24 | (~(j1 ^ s) & 1) << 23 | (~(j2 ^ s) & 1) << 22 | (op & 0x3FF) << 12 | (low & 0x7FF) << 1;
        t.add("%s %04X", low & 0x4000 ? "BL" : "B", unsigned(at + 4 + uint32_t(int32_t(offset << 7) >> 7)));
        return true;
    }
    if (low & 0x4000) return false;
    if ((op >> 7 & 7) != 7) {
        const uint32_t offset = s << 20 | j2 << 19 | j1 << 18 | (op & 0x3F) << 12 | (low & 0x7FF) << 1;
        t.add("B%s %04X", kConditions[op >> 6 & 15], unsigned(at + 4 + uint32_t(int32_t(offset << 11) >> 11)));
        return true;
    }
    switch (op >> 4 & 0x7F) {
    case 0x38: t.add("MSR %s,%s", special(low & 0xFF), R(op)); return true;
    case 0x3A: {
        static const char *const hints[] = {"NOP", "YIELD", "WFE", "WFI", "SEV"};
        if (low & 0x700) return false;
        if ((low & 0xFF) < 5) t.add("%s", hints[low & 0xFF]);
        else t.add("NOP %X", unsigned(low & 0xFF));
        return true;
    }
    case 0x3B: {
        static const char *const names[] = {"CLREX", "", "DSB", "DMB", "ISB"};
        const uint32_t which = low >> 4 & 15;
        if (which < 2 || which == 3 || which > 6) return false;
        t.add("%s", names[which == 2 ? 0 : which - 2]);
        return true;
    }
    case 0x3E: t.add("MRS %s,%s", R(low >> 8), special(low & 0xFF)); return true;
    default: return false;
    }
}

bool loadStore(Text &t, uint32_t at, uint32_t op, uint32_t low) {
    const uint32_t rn = op & 15, rt = low >> 12, size = op >> 5 & 3, imm8 = low & 0xFF;
    const bool loads = op & 0x10, sign = op & 0x100;
    static const char *const sizes[] = {"B", "H", ""};
    if (size == 3 || (sign && (!loads || size == 2)) || (rn == 15 && !loads) || (rt == 15 && !loads)) return false;
    const bool immediate = !(op & 0x80) && rn != 15 && low & 0x800;
    if (immediate && !(low & 0x500)) return false;
    if (!immediate && !(op & 0x80) && rn != 15 && low & 0x7C0) return false;
    if (rt == 15 && size < 2) {
        t.add(sign ? "PLI " : "PLD ");
    } else {
        t.add("%s%s%s%s %s,", loads ? "LDR" : "STR", sign ? "S" : "", sizes[size],
              immediate && (low & 0x700) == 0x600 ? "T" : "", R(rt));
    }
    if (rn == 15) {
        const uint32_t base = (at + 4) & ~3u, offset = low & 0xFFF;
        t.add("%04X", unsigned(op & 0x80 ? base + offset : base - offset));
    } else if (op & 0x80) {
        t.add("[%s", R(rn));
        if (low & 0xFFF) t.add(",#%X", unsigned(low & 0xFFF));
        t.add("]");
    } else if (immediate) {
        const char *sub = low & 0x200 ? "" : "-";
        if (low & 0x400) t.add("[%s,#%s%X]%s", R(rn), sub, unsigned(imm8), low & 0x100 ? "!" : "");
        else t.add("[%s],#%s%X", R(rn), sub, unsigned(imm8));
    } else {
        t.add("[%s,%s", R(rn), R(low));
        shift(t, 0, low >> 4 & 3);
        t.add("]");
    }
    return true;
}

bool dualOrExclusive(Text &t, uint32_t at, uint32_t op, uint32_t low) {
    const uint32_t rn = op & 15, rt = low >> 12, rt2 = low >> 8 & 15, offset = (low & 0xFF) * 4;
    const bool loads = op & 0x10, up = op & 0x80;
    if (op & 0x120) {
        t.add("%s %s,%s,", loads ? "LDRD" : "STRD", R(rt), R(rt2));
        const char *sub = up ? "" : "-";
        if (rn == 15) t.add("%04X", unsigned(((at + 4) & ~3u) + (up ? offset : 0 - offset)));
        else if (!(op & 0x100)) t.add("[%s],#%s%X", R(rn), sub, unsigned(offset));
        else if (!offset && up && !(op & 0x20)) t.add("[%s]", R(rn));
        else t.add("[%s,#%s%X]%s", R(rn), sub, unsigned(offset), op & 0x20 ? "!" : "");
        return true;
    }
    const uint32_t which = low >> 4 & 15;
    if (!up) {
        if (loads) t.add("LDREX %s,[%s", R(rt), R(rn));
        else t.add("STREX %s,%s,[%s", R(rt2), R(rt), R(rn));
        if (offset) t.add(",#%X", unsigned(offset));
        t.add("]");
    } else if (loads && which < 2) {
        t.add("%s [%s,%s%s]", which ? "TBH" : "TBB", R(rn), R(low), which ? ",LSL #1" : "");
    } else if (which == 4 || which == 5) {
        const char size = which == 4 ? 'B' : 'H';
        if (loads) t.add("LDREX%c %s,[%s]", size, R(rt), R(rn));
        else t.add("STREX%c %s,%s,[%s]", size, R(low), R(rt), R(rn));
    } else {
        return false;
    }
    return true;
}

bool registers(Text &t, uint32_t op, uint32_t low) {
    const uint32_t rn = op & 15, rd = low >> 8 & 15, rm = low & 15, which = op >> 4 & 15, kind = low >> 4 & 15;
    if (low >> 12 != 15) return false;
    if (which < 8 && !kind) {
        t.add("%s%s %s,%s,%s", kShifts[which >> 1], which & 1 ? "S" : "", R(rd), R(rn), R(rm));
        return true;
    }
    if (which < 6 && kind >= 8 && kind < 12 && rn == 15) {
        static const char *const names[] = {"SXTH", "UXTH", "", "", "SXTB", "UXTB"};
        if (!*names[which]) return false;
        t.add("%s %s,%s", names[which], R(rd), R(rm));
        if (kind & 3) shift(t, 3, (kind & 3) * 8);
        return true;
    }
    static const char *const names[] = {"REV", "REV16", "RBIT", "REVSH"};
    if (which == 9 && kind >= 8 && kind < 12) t.add("%s %s,%s", names[kind - 8], R(rd), R(rm));
    else if (which == 11 && kind == 8) t.add("CLZ %s,%s", R(rd), R(rm));
    else return false;
    return true;
}

bool multiply(Text &t, uint32_t op, uint32_t low) {
    const uint32_t rn = op & 15, ra = low >> 12, rd = low >> 8 & 15, rm = low & 15, which = op >> 4 & 15, kind = low >> 4 & 15;
    if (!which && kind < 2) {
        if (ra == 15 && kind) return false;
        t.add("%s %s,%s,%s", ra == 15 ? "MUL" : kind ? "MLS" : "MLA", R(rd), R(rn), R(rm));
        if (ra != 15) t.add(",%s", R(ra));
        return true;
    }
    if (kind == 15 && (which == 9 || which == 11) && ra == 15) {
        t.add("%s %s,%s,%s", which == 9 ? "SDIV" : "UDIV", R(rd), R(rn), R(rm));
        return true;
    }
    static const char *const names[] = {"SMULL", "UMULL", "SMLAL", "UMLAL"};
    if (kind || which < 8 || which & 1) return false;
    t.add("%s %s,%s,%s,%s", names[which / 2 - 4], R(ra), R(rd), R(rn), R(rm));
    return true;
}

bool wide(Text &t, uint32_t at, uint32_t op, uint32_t low) {
    const uint32_t rn = op & 15, rd = low >> 8 & 15;
    bool move = false;
    if (op >> 11 == 0x1D) {
        if (op & 0x400) return false;
        if (op & 0x200) {
            const uint32_t type = low >> 4 & 3, amount = (low >> 10 & 0x1C) | (low >> 6 & 3);
            if ((op & 0x1EF) == 0x04F && rd != 15 && (type || amount)) { // a MOV with a shift
                const char *s = op & 0x10 ? "S" : "";
                if (type == 3 && !amount) t.add("RRX%s %s,%s", s, R(rd), R(low));
                else t.add("%s%s %s,%s,#%X", kShifts[type], s, R(rd), R(low), unsigned(amount ? amount : 32));
                return true;
            }
            if (!process(t, op, rd, move)) return false;
            t.add("%s", R(low));
            shift(t, type, amount);
            return true;
        }
        if (op & 0x40) return dualOrExclusive(t, at, op, low);
        const uint32_t mode = op >> 7 & 3;
        if (mode == 0 || mode == 3 || !low) return false;
        t.add("%s%s %s%s,", op & 0x10 ? "LDM" : "STM", mode == 2 ? "DB" : "", R(rn), op & 0x20 ? "!" : "");
        list(t, low);
        return true;
    }
    if (op >> 11 == 0x1E) {
        if (low & 0x8000) return branches(t, at, op, low);
        if (op & 0x200) return plain(t, at, op, low);
        if (!process(t, op, rd, move)) return false;
        const uint32_t imm12 = (op & 0x400) << 1 | (low >> 4 & 0x700) | (low & 0xFF), byte = imm12 & 0xFF;
        const uint32_t turn = imm12 >> 7, rotated = byte | 0x80;
        const uint32_t patterns[] = {byte, byte * 0x00010001, byte * 0x01000100, byte * 0x01010101};
        t.add("#%X", unsigned(imm12 < 0x400 ? patterns[imm12 >> 8] : rotated >> turn | rotated << (32 - turn)));
        return true;
    }
    if (op & 0x400) return false;
    if (!(op & 0x200)) return loadStore(t, at, op, low);
    return op & 0x100 ? multiply(t, op, low) : registers(t, op, low);
}

} // namespace

int disassembleThumb(uint16_t at, const uint8_t *bytes, const Symbol *, int, char out[kCodeText]) {
    const uint32_t op = uint32_t(bytes[0] | bytes[1] << 8), low = uint32_t(bytes[2] | bytes[3] << 8);
    Text t(out);
    const bool isWide = op >= 0xE800;
    if (!(isWide ? wide(t, at, op, low) : narrow(t, at, op))) strcpy(out, "undefined");
    return isWide ? 4 : 2;
}

} // namespace retro
