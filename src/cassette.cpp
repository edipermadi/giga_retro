#include "cassette.h"

namespace retro {

void Cassette::record() {
    _mode = Armed;
    _heard = 0;
}

void Cassette::play(uint64_t now) {
    _mode = Playing;
    _position = 0;
    _left = 0;
    _level = true;
    _edge = now;
}

void Cassette::add(bool isLong) {
    const uint8_t kind = isLong ? 0x80 : 0;
    if (_length && (_runs[_length - 1] & 0x80) == kind && (_runs[_length - 1] & 0x7F) < 0x7F) _runs[_length - 1]++;
    else if (_length < sizeof _runs) _runs[_length++] = kind | 1;
}

void Cassette::input(bool level, uint64_t now) {
    if ((_mode != Armed && _mode != Recording) || level == _level) return;
    const uint64_t half = now - _edge;
    _level = level;
    _edge = now;
    if (half > kLongest) {
        if (_mode == Armed) _heard = 0;
        return;
    }
    if (_mode == Armed && ++_heard == kSteady) {
        _mode = Recording;
        _length = 0;
    }
    if (_mode == Recording) add(half > (kShort + kLong) / 2);
}

bool Cassette::output(uint64_t now) {
    while (_mode == Playing) {
        if (!_left) {
            if (_position == _length) {
                _mode = Stopped;
                break;
            }
            _left = _runs[_position++];
        }
        const uint32_t half = _left & 0x80 ? kLong : kShort;
        if (now - _edge < half) break;
        _edge += half;
        _level = !_level;
        if (!(--_left & 0x7F)) _left = 0;
    }
    return _level;
}

void Cassette::update(uint64_t now) {
    if (_mode == Recording && now - _edge > kSilence) _mode = Stopped;
}

} // namespace retro
