#include "z80ctc.h"

namespace retro {

void Z80Ctc::reset() {
    for (Channel &c : _channels) c = Channel();
}

void Z80Ctc::write(uint8_t channel, uint8_t v) {
    Channel &c = _channels[channel & 3];
    if (c.control & ConstantFollows) {
        c.control &= ~ConstantFollows;
        c.constant = v;
        if (!c.running) {
            c.count = v;
            c.prescaler = 0;
            // Those that wait for a trigger never get one.
            c.running = !(c.control & (Counter | Trigger));
        }
    } else if (v & Word) {
        c.control = v;
        if (v & Reset) c.running = false;
        if (!(v & Interrupts)) c.pending = false;
    } else if ((channel & 3) == 0) {
        _vector = v & 0xF8;
    }
}

void Z80Ctc::tick(uint32_t cycles) {
    for (Channel &c : _channels) {
        if (!c.running) continue;
        const uint32_t slow = c.control & Slow ? 256 : 16;
        uint32_t steps = c.prescaler + cycles;
        c.prescaler = uint8_t(steps % slow);
        for (steps /= slow; steps; steps--) {
            if (--c.count) continue; // 0 counts as 256
            c.count = c.constant;
            if (c.control & Interrupts) c.pending = true;
        }
    }
}

bool Z80Ctc::interrupt() const {
    for (const Channel &c : _channels) {
        if (c.inService) return false; // only a channel before it may interrupt
        if (c.pending) return true;
    }
    return false;
}

uint8_t Z80Ctc::acknowledge() {
    for (int i = 0; i < 4; i++) {
        Channel &c = _channels[i];
        if (!c.pending) continue;
        c.pending = false;
        c.inService = true;
        return uint8_t(_vector | i << 1);
    }
    return 0xFF;
}

void Z80Ctc::returnFromInterrupt() {
    for (Channel &c : _channels) {
        if (!c.inService) continue;
        c.inService = false;
        return;
    }
}

} // namespace retro
