// The Z80 CTC: four channels that divide the clock and interrupt. Nothing is
// connected to their trigger inputs, so counters stand still.
#pragma once
#include <stdint.h>

namespace retro {

class Z80Ctc {
public:
    void reset();
    uint8_t read(uint8_t channel) const { return _channels[channel & 3].count; }
    void write(uint8_t channel, uint8_t v);
    void tick(uint32_t cycles);

    bool interrupt() const; // requests one
    uint8_t acknowledge();  // returns the vector
    void returnFromInterrupt();

private:
    enum Control : uint8_t { Word = 1, Reset = 2, ConstantFollows = 4, Trigger = 8, Slow = 0x20, Counter = 0x40, Interrupts = 0x80 };
    struct Channel {
        uint8_t control = 0, constant = 0, count = 0, prescaler = 0;
        bool running = false, pending = false, inService = false;
    };
    Channel _channels[4];
    uint8_t _vector = 0;
};

} // namespace retro
