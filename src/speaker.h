// Turns a one-bit speaker output into sound samples.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace retro {

class Speaker {
public:
    static constexpr uint32_t kSampleRate = 32000;

    explicit Speaker(uint32_t clock) : _period((uint64_t(clock) << 16) / kSampleRate) {}

    void set(bool level, uint64_t now) {
        if (level == _level) return;
        advance(now);
        _level = level;
    }
    void advance(uint64_t now); // up to this clock cycle
    size_t read(int16_t *out, size_t max);

private:
    static constexpr size_t kSize = 4096; // an eighth of a second
    static constexpr float kVolume = 6000, kDrift = 0.003f;

    const uint64_t _period; // clock cycles in a sample, with 16 fraction bits
    uint64_t _now = 0, _sampleEnd = 0;
    uint64_t _high = 0; // how much of the current sample the output was high
    bool _level = true;
    float _average = 1;
    int16_t _samples[kSize];
    size_t _head = 0, _tail = 0;
};

} // namespace retro
