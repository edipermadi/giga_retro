// Loads programs sent as text: KIM-1 paper tape (;NNAAAA...CCCC) and Intel HEX.
#pragma once
#include <stdint.h>

#include "kim1.h"

namespace retro {

class TapeLoader {
public:
    enum Result { Ignored, Stored, Finished, Failed };

    explicit TapeLoader(Kim1 &machine) : _kim(machine) {}

    static bool isRecord(char first) { return first == ';' || first == ':'; }

    // Handles one line. The first record of a tape resets the machine and
    // points the monitor at its address, ready for GO.
    Result line(const char *text);
    // Loads a whole tape; true if every record was good.
    bool load(const char *text);
    // Forgets an unfinished tape, so the next record starts a new one.
    void restart() { _loading = false; }

    uint16_t start() const { return _start; }
    unsigned bytes() const { return _bytes; }
    // What was wrong with the tape so far, or null.
    const char *error() const { return _error; }

private:
    Kim1 &_kim;
    bool _loading = false;
    uint16_t _start = 0;
    unsigned _bytes = 0;
    const char *_error = nullptr;

    Result store(uint16_t addr, const uint8_t *data, unsigned count);
};

} // namespace retro
