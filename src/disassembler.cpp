#include "disassembler.h"

#include <stdio.h>

namespace retro {

const char *CodeWindow::name(uint16_t address) const {
    for (int i = 0; i < _symbolCount; i++)
        if (_symbols[i].address == address) return _symbols[i].name;
    return "";
}

int CodeWindow::decode(uint16_t at, char *out) {
    uint8_t bytes[kCodeBytes];
    for (int i = 0; i < kCodeBytes; i++) bytes[i] = _read(uint16_t(at + i));
    char text[kCodeText], hex[2 * kCodeBytes + 1] = "";
    const int length = _disassemble(at, bytes, _symbols, _symbolCount, text);
    if (_byteColumns == kHalfwords)
        snprintf(hex, sizeof hex, length == 4 ? "%02X%02X %02X%02X" : "%02X%02X", bytes[1], bytes[0], bytes[3], bytes[2]);
    // Up to three bytes with spaces between them; four need the room.
    else for (int i = 0, n = 0; i < length; i++)
        n += snprintf(hex + n, sizeof hex - size_t(n), i && length < 4 && _byteColumns == 8 ? " %02X" : "%02X", bytes[i]);
    snprintf(out, sizeof _lines[0], "%04X %-*.*s %s", at, _byteColumns, _byteColumns, hex, text);
    return length;
}

void CodeWindow::follow(uint16_t at, bool exact) {
    for (int attempt = 0; attempt < 3; attempt++) {
        uint16_t line = _top, second = _top;
        _current = -1;
        for (int i = 0; i < kLines; i++) {
            const int length = decode(line, _lines[i]);
            const uint16_t offset = uint16_t(at - line);
            if (exact ? !offset : offset < length) _current = i;
            line = uint16_t(line + length);
            if (!i) second = line;
        }
        if (_current >= 0 && _current < kLines - 1) return;
        _top = _current < 0 ? at : second; // not here, or on the last line
    }
}

} // namespace retro
