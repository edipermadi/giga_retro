// The SDK-86 as an entry on the homepage: machine, front panel and serial port.
#pragma once
#include "emulator.h"
#include "sdk86.h"
#include "serial_console.h"
#include "tape.h"

class Sdk86Emulator final : public Emulator {
public:
    // rom: see retro::Sdk86
    explicit Sdk86Emulator(const uint8_t *rom);

    void create(lv_obj_t *screen) override;
    void run(uint32_t microseconds) override { machine.run(microseconds); }
    void receive(char c) override { _console.receive(c); }
    size_t send(char *out, size_t max) override { return _console.send(out, max); }

    retro::Sdk86 machine;
    retro::TapeLoader tape{machine};

private:
    SerialConsole _console;
};
