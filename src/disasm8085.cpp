#include "disassembler.h"

#include <stdio.h>
#include <string.h>

namespace retro {

namespace {

const char kRegisters[] = "BCDEHLMA";
const char *const kConditions[] = {"NZ", "Z", "NC", "C", "PO", "PE", "P", "M"};

// The operand after the text
enum Operand : uint8_t { None, Byte, Word };

Operand low(uint8_t op, char *out, size_t size) { // 00-3F
    // The first is documented, and so are RIM and SIM.
    static const char *const column0[] = {"NOP", "DSUB", "ARHL", "RDEL", "RIM", "LDHI ", "SIM", "LDSI "};
    static const char *const column7[] = {"RLC", "RRC", "RAL", "RAR", "DAA", "CMA", "STC", "CMC"};
    static const char *const direct[] = {"SHLD ", "LHLD ", "STA ", "LDA "};
    const int y = op >> 3 & 7;
    const char *pair = y >> 1 == 3 ? "SP" : y >> 1 == 2 ? "H" : y >> 1 ? "D" : "B";
    switch (op & 7) {
    case 0: snprintf(out, size, "%s", column0[y]); return y == 5 || y == 7 ? Byte : None;
    case 1: snprintf(out, size, y & 1 ? "DAD %s" : "LXI %s,", pair); return y & 1 ? None : Word;
    case 2:
        if (y >= 4) {
            snprintf(out, size, "%s", direct[y - 4]);
            return Word;
        }
        snprintf(out, size, "%s %s", y & 1 ? "LDAX" : "STAX", pair);
        return None;
    case 3: snprintf(out, size, "%s %s", y & 1 ? "DCX" : "INX", pair); return None;
    case 4: snprintf(out, size, "INR %c", kRegisters[y]); return None;
    case 5: snprintf(out, size, "DCR %c", kRegisters[y]); return None;
    case 6: snprintf(out, size, "MVI %c,", kRegisters[y]); return Byte;
    default: snprintf(out, size, "%s", column7[y]); return None;
    }
}

Operand high(uint8_t op, char *out, size_t size) { // C0-FF
    static const char *const column1[] = {"RET", "SHLX", "PCHL", "SPHL"};
    static const char *const column3[] = {"JMP ", "RSTV", "OUT ", "IN ", "XTHL", "XCHG", "DI", "EI"};
    static const char *const column5[] = {"CALL ", "JNK ", "LHLX", "JK "};
    static const char *const pairs[] = {"B", "D", "H", "PSW"};
    static const char *const immediate[] = {"ADI ", "ACI ", "SUI ", "SBI ", "ANI ", "XRI ", "ORI ", "CPI "};
    const int y = op >> 3 & 7;
    switch (op & 7) {
    case 0: snprintf(out, size, "R%s", kConditions[y]); return None;
    case 1:
        if (y & 1) snprintf(out, size, "%s", column1[y >> 1]);
        else snprintf(out, size, "POP %s", pairs[y >> 1]);
        return None;
    case 2: snprintf(out, size, "J%s ", kConditions[y]); return Word;
    case 3: snprintf(out, size, "%s", column3[y]); return y == 0 ? Word : y == 2 || y == 3 ? Byte : None;
    case 4: snprintf(out, size, "C%s ", kConditions[y]); return Word;
    case 5:
        if (y & 1) snprintf(out, size, "%s", column5[y >> 1]);
        else snprintf(out, size, "PUSH %s", pairs[y >> 1]);
        return y & 1 && y != 5 ? Word : None;
    case 6: snprintf(out, size, "%s", immediate[y]); return Byte;
    default: snprintf(out, size, "RST %d", y); return None;
    }
}

} // namespace

int disassemble8085(uint16_t, const uint8_t *bytes, const Symbol *symbols, int symbolCount, char out[kCodeText]) {
    static const char *const alu[] = {"ADD", "ADC", "SUB", "SBB", "ANA", "XRA", "ORA", "CMP"};
    const uint8_t op = bytes[0];
    char text[12];
    Operand operand = None;
    if (op < 0x40) operand = low(op, text, sizeof text);
    else if (op == 0x76) snprintf(text, sizeof text, "HLT");
    else if (op < 0x80) snprintf(text, sizeof text, "MOV %c,%c", kRegisters[op >> 3 & 7], kRegisters[op & 7]);
    else if (op < 0xC0) snprintf(text, sizeof text, "%s %c", alu[op >> 3 & 7], kRegisters[op & 7]);
    else operand = high(op, text, sizeof text);

    if (operand == None) {
        snprintf(out, kCodeText, "%s", text);
        return 1;
    }
    if (operand == Byte) {
        snprintf(out, kCodeText, "%s%02X", text, bytes[1]);
        return 2;
    }
    const uint16_t word = uint16_t(bytes[1] | bytes[2] << 8);
    for (int i = 0; i < symbolCount; i++)
        if (symbols[i].address == word && snprintf(out, kCodeText, "%s%s", text, symbols[i].name) <= kNarrowText) return 3;
    snprintf(out, kCodeText, "%s%04X", text, word);
    return 3;
}

} // namespace retro
