// The TEC-1 as an entry on the homepage: machine, front panel and serial port.
#pragma once
#include "emulator.h"
#include "tec1.h"
#include "serial_console.h"
#include "tape.h"

class Tec1Emulator final : public Emulator {
public:
    // rom: see retro::Tec1
    explicit Tec1Emulator(const uint8_t *rom);

    void create(lv_obj_t *screen) override;
    void run(uint32_t microseconds) override { machine.run(microseconds); }
    void receive(char c) override { _console.receive(c); }
    size_t send(char *out, size_t max) override { return _console.send(out, max); }
    size_t sound(int16_t *out, size_t max) override { return machine.readSound(out, max); }

    retro::Tec1 machine;
    retro::TapeLoader tape{machine};

private:
    // The TEC-1 has no serial port, so this only loads programs.
    retro::TtyQueue _ttyIn, _ttyOut;
    SerialConsole _console;
};
