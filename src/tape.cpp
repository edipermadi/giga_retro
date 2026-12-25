#include "tape.h"

#include <string.h>

namespace retro {
namespace {

int hexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

} // namespace

TapeLoader::Result TapeLoader::store(uint16_t addr, const uint8_t *data, unsigned count) {
    if (_bytes == 0) {
        _start = addr;
        _machine.reset();
    }
    for (unsigned i = 0; i < count; i++) {
        if (_machine.poke(addr + i, data[i])) _bytes++;
        else _error = "no RAM at some addresses";
    }
    _machine.setStart(_start);
    return _error ? Failed : Stored;
}

TapeLoader::Result TapeLoader::line(const char *text) {
    if (!isRecord(*text)) return Ignored;
    if (!_loading) {
        _loading = true;
        _bytes = 0;
        _error = nullptr;
    }

    const bool intel = *text++ == ':';
    uint8_t rec[260]; // count, address, type, up to 255 data bytes, checksum
    unsigned n = 0;
    int hi, lo;
    while (n < sizeof rec && (hi = hexDigit(text[0])) >= 0 && (lo = hexDigit(text[1])) >= 0) {
        rec[n++] = uint8_t(hi << 4 | lo);
        text += 2;
    }

    // Both formats start with the count and address and end with a checksum.
    const unsigned header = intel ? 4 : 3, check = intel ? 1 : 2;
    if (!intel && n >= 1 && rec[0] == 0) { // the last record holds only a record count
        _loading = false;
        return _error ? Failed : Finished;
    }
    if (n < header + check || n < header + rec[0] + check) {
        _error = "a record is too short";
        return Failed;
    }
    const unsigned end = header + rec[0];
    unsigned sum = 0;
    for (unsigned i = 0; i < end; i++) sum += rec[i];
    if (intel ? uint8_t(sum + rec[end]) != 0 : uint16_t(sum) != (rec[end] << 8 | rec[end + 1])) {
        _error = "a checksum is wrong";
        return Failed;
    }
    if (intel && rec[3] == 1) {
        _loading = false;
        return _error ? Failed : Finished;
    }
    if (intel && rec[3] == 3 && rec[0] == 4 && _bytes) { // the start address
        _start = uint16_t(rec[6] << 8 | rec[7]);
        _machine.setStart(_start);
    }
    if (intel && rec[3] != 0) return Ignored;
    return store(uint16_t(rec[1] << 8 | rec[2]), rec + header, rec[0]);
}

bool TapeLoader::load(const char *text) {
    restart();
    while (text) {
        line(text);
        text = strchr(text, '\n');
        if (text) text++;
    }
    _loading = false;
    return _bytes && !_error;
}

} // namespace retro
