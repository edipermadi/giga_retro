#include "speaker.h"

namespace retro {

void Speaker::advance(uint64_t now) {
    now <<= 16;
    if (!_sampleEnd) _sampleEnd = _period;
    while (_sampleEnd <= now) {
        if (_level) _high += _sampleEnd - _now;
        _now = _sampleEnd;
        _sampleEnd += _period;
        const float v = float(uint32_t(_high)) / float(uint32_t(_period));
        _high = 0;
        _average += (v - _average) * kDrift; // like the capacitor before a speaker
        const size_t next = (_head + 1) % kSize;
        if (next == _tail) continue; // nobody listens
        _samples[_head] = int16_t((v - _average) * kVolume);
        _head = next;
    }
    if (_level) _high += now - _now;
    _now = now;
}

size_t Speaker::read(int16_t *out, size_t max) {
    size_t n = 0;
    for (; n < max && _tail != _head; _tail = (_tail + 1) % kSize) out[n++] = _samples[_tail];
    return n;
}

} // namespace retro
