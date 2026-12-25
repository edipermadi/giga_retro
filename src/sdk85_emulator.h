// The SDK-85 as an entry on the homepage: machine, front panel and serial port.
#pragma once
#include "emulator.h"
#include "sdk85.h"
#include "serial_console.h"
#include "tape.h"

class Sdk85Emulator final : public Emulator {
public:
    Sdk85Emulator();

    void create(lv_obj_t *screen) override;
    void run(uint32_t microseconds) override { machine.run(microseconds); }
    void receive(char c) override { _console.receive(c); }
    size_t send(char *out, size_t max) override { return _console.send(out, max); }

    retro::Sdk85 machine;
    retro::TapeLoader tape{machine};

private:
    SerialConsole _console;
};
