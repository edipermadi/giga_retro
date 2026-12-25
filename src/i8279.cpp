#include "i8279.h"

#include <string.h>

namespace retro {

void I8279::clearDisplay(uint8_t v) { memset(display, v, sizeof display); }

void I8279::press(uint8_t code) {
    if (_count < sizeof _fifo) _fifo[_count++] = code;
    else _overrun = true;
}

uint8_t I8279::popKey() {
    if (!_count) return 0;
    const uint8_t code = _fifo[0];
    memmove(_fifo, _fifo + 1, --_count);
    return code;
}

uint8_t I8279::readData() {
    if (!_readDisplay) return popKey();
    const uint8_t v = display[_address];
    if (_increment) _address = (_address + 1) & 0x0F;
    return v;
}

void I8279::writeData(uint8_t v) {
    display[_address] = v;
    if (_increment) _address = (_address + 1) & 0x0F;
}

void I8279::command(uint8_t v) {
    switch (v >> 5) {
    case 2: _readDisplay = false; break; // read the keys
    case 3: // read the display
    case 4: // write the display
        _readDisplay = v >> 5 == 3;
        _increment = v & 0x10;
        _address = v & 0x0F;
        break;
    case 6: // clear
        if (v & 0x11) clearDisplay((v & 0x0C) == 0x0C ? 0xFF : (v & 0x0C) == 0x08 ? 0x20 : 0x00);
        if (v & 0x03) {
            _count = 0;
            _overrun = false;
        }
        break;
    default: break; // modes and clock: nothing to emulate
    }
}

} // namespace retro
