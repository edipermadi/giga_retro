// Disassemblers, and a window on a program that follows an address.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace retro {

struct Symbol {
    uint16_t address;
    const char *name;
};

// Writes the instruction at this address as text, and returns its length. All but
// the 8086's and Thumb's have at most four bytes and 13 characters: names that make the text
// longer are left out.
constexpr int kCodeText = 32, kNarrowText = 13, kCodeBytes = 6;
using Disassembler = int(uint16_t at, const uint8_t *bytes, const Symbol *symbols, int symbolCount,
                         char out[kCodeText]);
Disassembler disassemble6502; // LDA ($10),Y; undocumented opcodes become .BYTE
Disassembler disassembleZ80;  // LD (IX+05),42; all numbers are hexadecimal
Disassembler disassemble8085; // MVI A,42
Disassembler disassemble8086; // MOV W[BX+SI+05],1234, with B or W for bytes or words; prefixes are separate
Disassembler disassembleThumb; // LDR R0,[R1,#4]; the Cortex-M3's Thumb-2, all numbers are hexadecimal

class CodeWindow {
public:
    static constexpr int kLines = 5;
    using Read = uint8_t (*)(uint16_t address);

    static constexpr int kHalfwords = 9;
    // byteColumns: how many characters the bytes get, 12 for the 8086, or
    // kHalfwords to show those, for Thumb
    CodeWindow(Disassembler *disassemble, Read read, const Symbol *symbols, int symbolCount, int byteColumns = 8)
        : _disassemble(disassemble), _read(read), _symbols(symbols), _symbolCount(symbolCount),
          _byteColumns(byteColumns) {}

    // Disassembles the window again. It stays where it is as long as the address
    // is in it, with an instruction after that one, and otherwise starts there.
    // exact: an instruction starts at the address; else it may be an operand.
    void follow(uint16_t at, bool exact);

    // For example "0200 A9 42    LDA #$42"
    const char *line(int i) const { return _lines[i]; }
    int textColumn() const { return 5 + _byteColumns + 1; } // where the instruction starts in it
    int current() const { return _current; }
    const char *name(uint16_t address) const; // or ""

private:
    Disassembler *const _disassemble;
    const Read _read;
    const Symbol *const _symbols;
    const int _symbolCount, _byteColumns;
    uint16_t _top = 0;
    int _current = 0;
    char _lines[kLines][5 + 2 * kCodeBytes + 1 + kCodeText] = {};

    int decode(uint16_t at, char *out); // returns the length
};

} // namespace retro
