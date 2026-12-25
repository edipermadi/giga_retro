#include "disassembler.h"

#include <stdio.h>
#include <string.h>

namespace retro {

namespace {

const char *const kConditions[] = {"NZ", "Z", "NC", "C", "PO", "PE", "P", "M"};
const char *const kAlu[] = {"ADD A,", "ADC A,", "SUB ", "SBC A,", "AND ", "XOR ", "OR ", "CP "};

struct Decoder {
    const uint16_t at;
    const uint8_t *const bytes;
    const Symbol *const symbols;
    const int symbolCount;
    char *const out;
    int length = 1;
    const char *hl = "HL"; // or IX or IY, after a prefix
    bool usedIndex = false;
    char operand[8] = "";

    template <typename... Args> bool write(const char *format, Args... args) {
        char text[32];
        const int size = snprintf(text, sizeof text, format, args...);
        if (size <= kNarrowText) memcpy(out, text, size_t(size) + 1);
        return size <= kNarrowText;
    }

    uint8_t byte() { return bytes[length++]; }
    uint16_t word() {
        const uint8_t low = byte();
        return uint16_t(low | byte() << 8);
    }
    // Text around an address, with its name if there is room for that
    bool address(const char *before, uint16_t a, const char *after = "") {
        for (int i = 0; i < symbolCount; i++)
            if (symbols[i].address == a && write("%s%s%s", before, symbols[i].name, after)) return true;
        return write("%s%04X%s", before, a, after);
    }
    void relative(const char *before) {
        const int8_t offset = int8_t(byte());
        address(before, uint16_t(at + length + offset));
    }

    const char *index() {
        usedIndex = true;
        return hl;
    }
    // (HL), or (IX+05), which takes the offset from the code
    const char *indirect() {
        if (hl[0] == 'H') return "(HL)";
        const int offset = int8_t(byte());
        snprintf(operand, sizeof operand, "(%s%c%02X)", index(), offset < 0 ? '-' : '+', unsigned(offset < 0 ? -offset : offset) & 0xFF);
        return operand;
    }
    // plain: the other operand is (IX+d), so H and L are themselves
    const char *reg(int code, bool plain = false) {
        static const char *const names[] = {"B", "C", "D", "E", "H", "L", "", "A"};
        static const char *const halves[2][2] = {{"IXH", "IXL"}, {"IYH", "IYL"}};
        if (code == 6) return indirect();
        if ((code == 4 || code == 5) && !plain && hl[0] == 'I') return halves[index()[1] == 'Y'][code - 4];
        return names[code];
    }
    const char *pair(int code, const char *last = "SP") {
        static const char *const names[] = {"BC", "DE"};
        return code < 2 ? names[code] : code == 2 ? index() : last;
    }

    bool undocumented(int bytes) {
        length = bytes;
        return write("undocumented");
    }

    bool bits() { // after CB
        static const char *const shifts[] = {"RLC", "RRC", "RL", "RR", "SLA", "SRA", "SLL", "SRL"};
        static const char *const names[] = {"", "BIT", "RES", "SET"};
        const bool indexed = hl[0] == 'I';
        const char *where = indexed ? indirect() : nullptr; // the offset is before the opcode
        const uint8_t op = byte();
        const int y = op >> 3 & 7;
        if ((indexed && (op & 7) != 6) || op >> 3 == 6) return undocumented(length);
        if (!where) where = reg(op & 7);
        return op < 0x40 ? write("%s %s", shifts[y], where) : write("%s %d,%s", names[op >> 6], y, where);
    }

    bool extended() { // after ED
        static const char *const blocks[4][4] = {
            {"LDI", "CPI", "INI", "OUTI"}, {"LDD", "CPD", "IND", "OUTD"},
            {"LDIR", "CPIR", "INIR", "OTIR"}, {"LDDR", "CPDR", "INDR", "OTDR"}};
        const uint8_t op = byte();
        const int y = op >> 3 & 7, z = op & 7;
        if (op >= 0xA0 && op < 0xC0 && z < 4) return write("%s", blocks[y - 4][z]);
        if (op < 0x40 || op >= 0x80) return undocumented(2);
        char text[8];
        switch (z) {
        case 0:
            if (y == 6) break;
            return write("IN %s,(C)", reg(y));
        case 1:
            if (y == 6) break;
            return write("OUT (C),%s", reg(y));
        case 2: return write("%s HL,%s", y & 1 ? "ADC" : "SBC", pair(y >> 1));
        case 3:
            if (y & 1) {
                snprintf(text, sizeof text, "LD %s,(", pair(y >> 1));
                return address(text, word(), ")");
            }
            snprintf(text, sizeof text, "),%s", pair(y >> 1));
            return address("LD (", word(), text);
        default: break;
        }
        switch (op) {
        case 0x44: return write("NEG");
        case 0x45: return write("RETN");
        case 0x4D: return write("RETI");
        case 0x46: return write("IM 0");
        case 0x56: return write("IM 1");
        case 0x5E: return write("IM 2");
        case 0x47: return write("LD I,A");
        case 0x4F: return write("LD R,A");
        case 0x57: return write("LD A,I");
        case 0x5F: return write("LD A,R");
        case 0x67: return write("RRD");
        case 0x6F: return write("RLD");
        default: return undocumented(2);
        }
    }

    void low(uint8_t op) { // 00-3F
        const int y = op >> 3 & 7, p = y >> 1;
        char text[8];
        switch (op & 7) {
        case 0:
            if (y == 0) write("NOP");
            else if (y == 1) write("EX AF,AF'");
            else if (y == 2) relative("DJNZ ");
            else if (y == 3) relative("JR ");
            else {
                snprintf(text, sizeof text, "JR %s,", kConditions[y - 4]);
                relative(text);
            }
            break;
        case 1:
            if (y & 1) {
                const char *to = index();
                write("ADD %s,%s", to, pair(p));
            } else {
                snprintf(text, sizeof text, "LD %s,", pair(p));
                address(text, word());
            }
            break;
        case 2:
            if (y < 4) {
                write(y & 1 ? "LD A,(%s)" : "LD (%s),A", pair(p));
            } else if (y == 4) {
                snprintf(text, sizeof text, "),%s", index());
                address("LD (", word(), text);
            } else if (y == 5) {
                snprintf(text, sizeof text, "LD %s,(", index());
                address(text, word(), ")");
            } else if (y == 6) {
                address("LD (", word(), "),A");
            } else {
                address("LD A,(", word(), ")");
            }
            break;
        case 3: write("%s %s", y & 1 ? "DEC" : "INC", pair(p)); break;
        case 4: write("INC %s", reg(y)); break;
        case 5: write("DEC %s", reg(y)); break;
        case 6: {
            const char *to = reg(y); // its offset comes before the number
            write("LD %s,%02X", to, byte());
            break;
        }
        default: {
            static const char *const names[] = {"RLCA", "RRCA", "RLA", "RRA", "DAA", "CPL", "SCF", "CCF"};
            write("%s", names[y]);
        }
        }
    }

    void high(uint8_t op) { // C0-FF
        const int y = op >> 3 & 7, p = y >> 1;
        char text[10];
        switch (op & 7) {
        case 0: write("RET %s", kConditions[y]); break;
        case 1:
            if (!(y & 1)) write("POP %s", pair(p, "AF"));
            else if (p == 0) write("RET");
            else if (p == 1) write("EXX");
            else if (p == 2) write("JP (%s)", index());
            else write("LD SP,%s", index());
            break;
        case 2:
            snprintf(text, sizeof text, "JP %s,", kConditions[y]);
            address(text, word());
            break;
        case 3:
            if (y == 0) address("JP ", word());
            else if (y == 1) bits();
            else if (y == 2) write("OUT (%02X),A", byte());
            else if (y == 3) write("IN A,(%02X)", byte());
            else if (y == 4) write("EX (SP),%s", index());
            else write("%s", y == 5 ? "EX DE,HL" : y == 6 ? "DI" : "EI");
            break;
        case 4:
            snprintf(text, sizeof text, "CALL %s,", kConditions[y]);
            address(text, word());
            break;
        case 5:
            if (y & 1) address("CALL ", word()); // the others are prefixes
            else write("PUSH %s", pair(p, "AF"));
            break;
        case 6: write("%s%02X", kAlu[y], byte()); break;
        default: write("RST %02X", y * 8);
        }
    }

    void decode() {
        uint8_t op = bytes[0];
        if (op == 0xDD || op == 0xFD) {
            hl = op == 0xDD ? "IX" : "IY";
            op = byte();
            if (op == 0xDD || op == 0xFD || op == 0xED) {
                undocumented(1); // the next instruction counts
                return;
            }
        }
        if (op == 0xED) {
            extended();
        } else if (op < 0x40) {
            low(op);
        } else if (op == 0x76) {
            write("HALT");
        } else if (op < 0x80) {
            const int to = op >> 3 & 7, from = op & 7;
            const bool plain = to == 6 || from == 6;
            const char *target = reg(to, plain);
            write("LD %s,%s", target, reg(from, plain));
        } else if (op < 0xC0) {
            write("%s%s", kAlu[op >> 3 & 7], reg(op & 7));
        } else {
            high(op);
        }
        // A prefix that the instruction ignores
        if (hl[0] == 'I' && !usedIndex) undocumented(1);
    }
};

} // namespace

int disassembleZ80(uint16_t at, const uint8_t *bytes, const Symbol *symbols, int symbolCount, char out[kCodeText]) {
    Decoder d{at, bytes, symbols, symbolCount, out};
    out[0] = 0;
    d.decode();
    return d.length;
}

} // namespace retro
