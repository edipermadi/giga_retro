#include "disassembler.h"

#include <stdio.h>
#include <string.h>

namespace retro {

namespace {

const char *const kRegisters[2][8] = {{"AL", "CL", "DL", "BL", "AH", "CH", "DH", "BH"},
                                      {"AX", "CX", "DX", "BX", "SP", "BP", "SI", "DI"}};
const char *const kSegments[] = {"ES", "CS", "SS", "DS"};
const char *const kAlu[] = {"ADD", "OR", "ADC", "SBB", "AND", "SUB", "XOR", "CMP"};

struct Decoder {
    const uint16_t at;
    const uint8_t *const bytes;
    char *const out;
    int length = 1; // so far
    int reg = 0;      // the middle field of the byte after the opcode
    char rm[24] = ""; // the operand which that byte describes
    bool memory = false;

    template <typename... Args> void write(const char *format, Args... args) {
        char text[64];
        snprintf(text, sizeof text, format, args...);
        text[kCodeText - 1] = 0; // nothing is longer
        memcpy(out, text, kCodeText);
    }

    uint8_t byte() { return bytes[length++]; }
    uint16_t word() {
        const uint8_t low = byte();
        return uint16_t(low | byte() << 8);
    }
    uint16_t extended() { return uint16_t(int8_t(byte())); }
    uint16_t relative() {
        const int8_t offset = int8_t(byte());
        return uint16_t(at + length + offset);
    }
    // A number of the operand's size
    const char *immediate(bool wide, char text[8]) {
        if (wide) snprintf(text, 8, "%04X", word());
        else snprintf(text, 8, "%02X", byte());
        return text;
    }

    // size: writes B or W before an operand in memory
    void modrm(bool wide, bool size = false) {
        static const char *const bases[] = {"BX+SI", "BX+DI", "BP+SI", "BP+DI", "SI", "DI", "BP", "BX"};
        const uint8_t m = byte();
        const int mode = m >> 6, r = m & 7;
        reg = m >> 3 & 7;
        memory = mode != 3;
        const char *prefix = !size ? "" : wide ? "W" : "B";
        if (!memory) {
            snprintf(rm, sizeof rm, "%s", kRegisters[wide][r]);
        } else if (mode == 0 && r == 6) {
            snprintf(rm, sizeof rm, "%s[%04X]", prefix, word());
        } else if (mode == 0) {
            snprintf(rm, sizeof rm, "%s[%s]", prefix, bases[r]);
        } else if (mode == 1) {
            const int offset = int8_t(byte());
            snprintf(rm, sizeof rm, "%s[%s%c%02X]", prefix, bases[r], offset < 0 ? '-' : '+',
                     uint8_t(offset < 0 ? -offset : offset));
        } else {
            snprintf(rm, sizeof rm, "%s[%s+%04X]", prefix, bases[r], word());
        }
    }

    // The byte or word operand at rm with a register, in the order of bit 1
    void withRegister(const char *name, uint8_t op) {
        modrm(op & 1);
        const char *r = kRegisters[op & 1][reg];
        if (op & 2) write("%s %s,%s", name, r, rm);
        else write("%s %s,%s", name, rm, r);
    }

    void group(uint8_t op) { // F6, F7, FE and FF
        static const char *const unary[] = {"TEST", "TEST", "NOT", "NEG", "MUL", "IMUL", "DIV", "IDIV"};
        static const char *const jumps[] = {"INC", "DEC", "CALL", "CALL FAR", "JMP", "JMP FAR", "PUSH", "PUSH"};
        const bool wide = op & 1;
        const int which = bytes[1] >> 3 & 7;
        const bool jump = op == 0xFF && which >= 2 && which <= 5; // without a size
        modrm(wide, !jump);
        char number[8];
        if (op < 0xF8) {
            if (which < 2) write("TEST %s,%s", rm, immediate(wide, number));
            else write("%s %s", unary[which], rm);
        } else if (op == 0xFE && which > 1) {
            write("undocumented");
        } else {
            write("%s %s", jumps[which], rm);
        }
    }

    void decode() {
        const uint8_t op = bytes[0];
        const bool wide = op & 1;
        const char *const accumulator = kRegisters[wide][0];
        char number[8];
        if (op < 0x40) {
            static const char *const adjust[] = {"DAA", "DAS", "AAA", "AAS"};
            const int y = op >> 3;
            switch (op & 7) {
            case 4: case 5: write("%s %s,%s", kAlu[y], accumulator, immediate(wide, number)); break;
            case 6:
                if (y < 4) write("PUSH %s", kSegments[y]);
                else write("%s:", kSegments[y - 4]); // a prefix, on a line of its own
                break;
            case 7:
                if (y < 4) write("POP %s", kSegments[y]);
                else write("%s", adjust[y - 4]);
                break;
            default: withRegister(kAlu[y], op);
            }
            return;
        }
        if (op < 0x60) {
            static const char *const names[] = {"INC", "DEC", "PUSH", "POP"};
            return write("%s %s", names[op >> 3 & 3], kRegisters[1][op & 7]);
        }
        if (op < 0x80) { // 60-6F do the same as 70-7F
            static const char *const conditions[] = {"O", "NO", "B", "AE", "E", "NE", "BE", "A",
                                                     "S", "NS", "PE", "PO", "L", "GE", "LE", "G"};
            return write("J%s %04X", conditions[op & 15], relative());
        }
        switch (op) {
        case 0x80: case 0x81: case 0x82: case 0x83:
            modrm(wide, true);
            if (op == 0x83) snprintf(number, sizeof number, "%04X", extended());
            else immediate(wide, number);
            return write("%s %s,%s", kAlu[reg], rm, number);
        case 0x84: case 0x85: return withRegister("TEST", op);
        case 0x86: case 0x87: return withRegister("XCHG", op & 1);
        case 0x88: case 0x89: case 0x8A: case 0x8B: return withRegister("MOV", op);
        case 0x8C: modrm(true); return write("MOV %s,%s", rm, kSegments[reg & 3]);
        case 0x8E: modrm(true); return write("MOV %s,%s", kSegments[reg & 3], rm);
        case 0x8D: modrm(true); return write("LEA %s,%s", kRegisters[1][reg], rm);
        case 0x8F: modrm(true, true); return write("POP %s", rm);
        case 0x90: return write("NOP");
        case 0x9A: case 0xEA: {
            const uint16_t offset = word();
            return write("%s %04X:%04X", op == 0x9A ? "CALL" : "JMP", word(), offset);
        }
        case 0xA0: case 0xA1: return write("MOV %s,[%04X]", accumulator, word());
        case 0xA2: case 0xA3: return write("MOV [%04X],%s", word(), accumulator);
        case 0xA8: case 0xA9: return write("TEST %s,%s", accumulator, immediate(wide, number));
        case 0xC0: case 0xC2: return write("RET %04X", word());
        case 0xC1: case 0xC3: return write("RET");
        case 0xC8: case 0xCA: return write("RETF %04X", word());
        case 0xC9: case 0xCB: return write("RETF");
        case 0xC4: modrm(true); return write("LES %s,%s", kRegisters[1][reg], rm);
        case 0xC5: modrm(true); return write("LDS %s,%s", kRegisters[1][reg], rm);
        case 0xC6: case 0xC7: modrm(wide, true); return write("MOV %s,%s", rm, immediate(wide, number));
        case 0xCC: return write("INT 3");
        case 0xCD: return write("INT %02X", byte());
        case 0xD4: case 0xD5: {
            const uint8_t base = byte();
            const char *name = op == 0xD4 ? "AAM" : "AAD";
            return base == 10 ? write("%s", name) : write("%s %02X", name, base);
        }
        case 0xE8: case 0xE9: {
            const uint16_t offset = word();
            return write("%s %04X", op == 0xE8 ? "CALL" : "JMP", uint16_t(at + 3 + offset));
        }
        case 0xEB: return write("JMP %04X", relative());
        case 0xE4: case 0xE5: return write("IN %s,%02X", accumulator, byte());
        case 0xE6: case 0xE7: return write("OUT %02X,%s", byte(), accumulator);
        case 0xEC: case 0xED: return write("IN %s,DX", accumulator);
        case 0xEE: case 0xEF: return write("OUT DX,%s", accumulator);
        case 0xF6: case 0xF7: case 0xFE: case 0xFF: return group(op);
        default: break;
        }
        if (op < 0x98) return write("XCHG %s,AX", kRegisters[1][op & 7]);
        if (op >= 0xB0 && op < 0xC0) {
            const bool w = op & 8;
            return write("MOV %s,%s", kRegisters[w][op & 7], immediate(w, number));
        }
        if (op >= 0xD0 && op < 0xD4) {
            static const char *const shifts[] = {"ROL", "ROR", "RCL", "RCR", "SHL", "SHR", "SETMO", "SAR"};
            modrm(wide, true);
            return write("%s %s,%s", shifts[reg], rm, op & 2 ? "CL" : "1");
        }
        if (op >= 0xD8 && op < 0xE0) { // for the 8087, which isn't there
            modrm(true);
            return write("ESC %02X,%s", (op & 7) << 3 | reg, rm);
        }
        if (op >= 0xE0 && op < 0xE4) {
            static const char *const loops[] = {"LOOPNE", "LOOPE", "LOOP", "JCXZ"};
            return write("%s %04X", loops[op & 3], relative());
        }
        static const struct {
            uint8_t op;
            const char *name;
        } plain[] = {
            {0x98, "CBW"},   {0x99, "CWD"},   {0x9B, "WAIT"},  {0x9C, "PUSHF"}, {0x9D, "POPF"},  {0x9E, "SAHF"},
            {0x9F, "LAHF"},  {0xA4, "MOVSB"}, {0xA5, "MOVSW"}, {0xA6, "CMPSB"}, {0xA7, "CMPSW"}, {0xAA, "STOSB"},
            {0xAB, "STOSW"}, {0xAC, "LODSB"}, {0xAD, "LODSW"}, {0xAE, "SCASB"}, {0xAF, "SCASW"}, {0xCE, "INTO"},
            {0xCF, "IRET"},  {0xD6, "SALC"},  {0xD7, "XLAT"},  {0xF0, "LOCK"},  {0xF1, "LOCK"},  {0xF2, "REPNE"},
            {0xF3, "REPE"},  {0xF4, "HLT"},   {0xF5, "CMC"},   {0xF8, "CLC"},   {0xF9, "STC"},   {0xFA, "CLI"},
            {0xFB, "STI"},   {0xFC, "CLD"},   {0xFD, "STD"},
        };
        for (const auto &p : plain)
            if (p.op == op) return write("%s", p.name);
    }
};

} // namespace

int disassemble8086(uint16_t at, const uint8_t *bytes, const Symbol *, int, char out[kCodeText]) {
    Decoder d{at, bytes, out};
    out[0] = 0;
    d.decode();
    return d.length;
}

} // namespace retro
