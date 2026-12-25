// Loads programs sent as text: KIM-1 paper tape (;NNAAAA...CCCC) and Intel HEX.
#pragma once
#include <stdint.h>

namespace retro {

// A machine that programs can be loaded into.
class LoadTarget {
public:
    virtual void reset() = 0;
    // Stores into RAM; returns false if there is none at the address.
    virtual bool poke(uint32_t addr, uint8_t value) = 0;
    // Makes GO run the program at this address. Only the 8086 has segments.
    virtual void setStart(uint16_t segment, uint16_t offset) = 0;

protected:
    ~LoadTarget() = default;
};

class TapeLoader {
public:
    enum Result { Ignored, Stored, Finished, Failed };

    explicit TapeLoader(LoadTarget &machine) : _machine(machine) {}

    static bool isRecord(char first) { return first == ';' || first == ':'; }

    // Handles one line. The first record of a tape resets the machine and
    // sets the start address, ready for GO.
    Result line(const char *text);
    // Loads a whole tape; true if every record was good.
    bool load(const char *text);
    // Forgets an unfinished tape, so the next record starts a new one.
    void restart() { _loading = false; }

    uint16_t startSegment() const { return _startSegment; }
    uint16_t start() const { return _start; }
    unsigned bytes() const { return _bytes; }
    // What was wrong with the tape so far, or null.
    const char *error() const { return _error; }

private:
    LoadTarget &_machine;
    bool _loading = false;
    uint16_t _segment = 0; // of the records, from the last segment record
    uint16_t _startSegment = 0, _start = 0;
    unsigned _bytes = 0;
    const char *_error = nullptr;

    void setStart(uint16_t segment, uint16_t offset);
    Result store(uint16_t addr, const uint8_t *data, unsigned count);
};

} // namespace retro
