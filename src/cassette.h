// A cassette with one recording: a square wave whose half-periods are either
// short (2 kHz) or long (1 kHz), as the MPF-1 writes them. Times are clock
// cycles of the machine.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace retro {

class Cassette {
public:
    // The recording starts once a steady signal arrives, replacing the old one,
    // and ends when it stops.
    void record();
    void play(uint64_t now);
    void stop() { _mode = Stopped; }

    void input(bool level, uint64_t now); // while recording
    bool output(uint64_t now);            // while playing

    void update(uint64_t now); // notices the end of a recording
    bool recording() const { return _mode == Recording; }
    bool playing() const { return _mode == Playing; }
    bool empty() const { return !_length; }

private:
    enum Mode : uint8_t { Stopped, Armed, Recording, Playing };
    static constexpr uint32_t kShort = 447, kLong = 889, kLongest = 3000, kSilence = 20000;
    static constexpr int kSteady = 400; // half-periods

    // Runs of equal half-periods: the length, plus 80H for long ones. A full
    // 2K of memory takes 41K, two runs for each bit.
    uint8_t _runs[44 * 1024];
    size_t _length = 0, _position = 0;
    uint8_t _left = 0; // of the run that is playing
    int _heard = 0;
    Mode _mode = Stopped;
    bool _level = true;
    uint64_t _edge = 0;

    void add(bool isLong);
};

} // namespace retro
