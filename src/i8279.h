// Intel 8279 keyboard and display controller.
#pragma once
#include <stdint.h>

namespace retro {

class I8279 {
public:
    uint8_t display[16];

    I8279() { clearDisplay(0); }
    void press(uint8_t code);
    bool interrupt() const { return _count > 0; }
    uint8_t popKey();
    uint8_t readData();
    void writeData(uint8_t v);
    uint8_t status() const { return (_count & 7) | (_count == 8) << 3 | _overrun << 5; }
    void command(uint8_t v);

private:
    uint8_t _fifo[8], _count = 0, _address = 0;
    bool _increment = false, _readDisplay = false, _overrun = false;

    void clearDisplay(uint8_t v);
};

} // namespace retro
