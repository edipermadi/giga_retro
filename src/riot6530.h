// MOS 6530 RRIOT: two 8-bit I/O ports and an interval timer. Its RAM and mask
// ROM are mapped by the machine.
#pragma once
#include <stdint.h>

namespace retro {

class Riot6530 {
public:
    uint8_t pa = 0, padd = 0, pb = 0, pbdd = 0;

    // Pin levels: outputs drive them, inputs take the external level.
    uint8_t paPins(uint8_t in) const { return (pa & padd) | (in & ~padd); }
    uint8_t pbPins(uint8_t in) const { return (pb & pbdd) | (in & ~pbdd); }

    uint8_t read(uint16_t offset, uint8_t paIn, uint8_t pbIn) {
        switch (offset & 7) {
        case 0: return paPins(paIn);
        case 1: return padd;
        case 2: return pbPins(pbIn);
        case 3: return pbdd;
        case 4: case 6: // the timer; A3 enables its interrupt
            _irqEnable = offset & 8;
            _flag = false;
            return _count;
        default: return _flag ? 0x80 : 0x00;
        }
    }

    void write(uint16_t offset, uint8_t value) {
        static const uint16_t dividers[4] = {1, 8, 64, 1024};
        switch (offset & 7) {
        case 0: pa = value; break;
        case 1: padd = value; break;
        case 2: pb = value; break;
        case 3: pbdd = value; break;
        default:
            _divider = dividers[offset & 3];
            _irqEnable = offset & 8;
            _count = value;
            _prescale = 0;
            _flag = false;
        }
    }

    void tick(uint32_t cycles) {
        _prescale += cycles;
        while (_prescale >= _divider) {
            _prescale -= _divider;
            if (_count-- == 0) { // underflow: flag it, then count every cycle
                _flag = true;
                _divider = 1;
            }
        }
    }

    bool irq() const { return _flag && _irqEnable; }

private:
    uint8_t _count = 0xFF;
    uint32_t _divider = 1024, _prescale = 0;
    bool _flag = false, _irqEnable = false;
};

} // namespace retro
