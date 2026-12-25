#include "disassembler.h"

#include <stdio.h>
#include <string.h>

namespace retro {

namespace {

// For each opcode its name, and its addressing mode: . none, A the accumulator,
// # immediate, z x y zero page, a X Y absolute, i indirect, ( and ) indexed
// indirect, r relative, ? undocumented.
const char kNames[] =
    "BRKORA---------ORAASL---PHPORAASL------ORAASL---"
    "BPLORA---------ORAASL---CLCORA---------ORAASL---"
    "JSRAND------BITANDROL---PLPANDROL---BITANDROL---"
    "BMIAND---------ANDROL---SECAND---------ANDROL---"
    "RTIEOR---------EORLSR---PHAEORLSR---JMPEORLSR---"
    "BVCEOR---------EORLSR---CLIEOR---------EORLSR---"
    "RTSADC---------ADCROR---PLAADCROR---JMPADCROR---"
    "BVSADC---------ADCROR---SEIADC---------ADCROR---"
    "---STA------STYSTASTX---DEY---TXA---STYSTASTX---"
    "BCCSTA------STYSTASTX---TYASTATXS------STA------"
    "LDYLDALDX---LDYLDALDX---TAYLDATAX---LDYLDALDX---"
    "BCSLDA------LDYLDALDX---CLVLDATSX---LDYLDALDX---"
    "CPYCMP------CPYCMPDEC---INYCMPDEX---CPYCMPDEC---"
    "BNECMP---------CMPDEC---CLDCMP---------CMPDEC---"
    "CPXSBC------CPXSBCINC---INXSBCNOP---CPXSBCINC---"
    "BEQSBC---------SBCINC---SEDSBC---------SBCINC---";
const char kModes[] =
    ".(???zz?.#A??aa?r)???xx?.Y???XX?a(??zzz?.#A?aaa?r)???xx?.Y???XX?"
    ".(???zz?.#A?aaa?r)???xx?.Y???XX?.(???zz?.#A?iaa?r)???xx?.Y???XX?"
    "?(??zzz?.?.?aaa?r)??xxy?.Y.??X??#(#?zzz?.#.?aaa?r)??xxy?.Y.?XXY?"
    "#(??zzz?.#.?aaa?r)???xx?.Y???XX?#(??zzz?.#.?aaa?r)???xx?.Y???XX?";

static_assert(sizeof kNames == 3 * 256 + 1 && sizeof kModes == 256 + 1, "one entry for each opcode");

} // namespace

int disassemble6502(uint16_t at, const uint8_t *bytes, const Symbol *symbols, int symbolCount,
                    char out[kCodeText]) {
    const uint8_t op = bytes[0];
    const char mode = kModes[op];
    if (mode == '?') {
        snprintf(out, kCodeText, ".BYTE $%02X", op);
        return 1;
    }
    char name[4] = {};
    memcpy(name, &kNames[op * 3], 3);
    if (mode == '.' || mode == 'A') {
        snprintf(out, kCodeText, mode == 'A' ? "%s A" : "%s", name);
        return 1;
    }
    if (mode == '#') {
        snprintf(out, kCodeText, "%s #$%02X", name, bytes[1]);
        return 2;
    }

    const bool word = strchr("aXYi", mode);
    const uint16_t target = word          ? uint16_t(bytes[1] | bytes[2] << 8)
                            : mode == 'r' ? uint16_t(at + 2 + int8_t(bytes[1]))
                                          : bytes[1];
    const char *before = "", *after = "";
    switch (mode) {
    case 'x': case 'X': after = ",X"; break;
    case 'y': case 'Y': after = ",Y"; break;
    case 'i': before = "(", after = ")"; break;
    case '(': before = "(", after = ",X)"; break;
    case ')': before = "(", after = "),Y"; break;
    default: break;
    }
    int length = kNarrowText + 1;
    for (int i = 0; i < symbolCount; i++)
        if (symbols[i].address == target)
            length = snprintf(out, kCodeText, "%s %s%s%s", name, before, symbols[i].name, after);
    if (length > kNarrowText) snprintf(out, kCodeText, word || mode == 'r' ? "%s %s$%04X%s" : "%s %s$%02X%s", name, before, target, after);
    return word ? 3 : 2;
}

} // namespace retro
