// The ARM trainer as an entry on the homepage: machine, front panel and serial port.
#pragma once
#include "armtrainer.h"
#include "emulator.h"
#include "serial_console.h"
#include "tape.h"

class ArmTrainerEmulator final : public Emulator {
public:
    ArmTrainerEmulator();

    void create(lv_obj_t *screen) override;
    void run(uint32_t microseconds) override { machine.run(microseconds); }
    void receive(char c) override { _console.receive(c); }
    size_t send(char *out, size_t max) override { return _console.send(out, max); }
    size_t sound(int16_t *out, size_t max) override { return machine.readSound(out, max); }

    retro::ArmTrainer machine;
    retro::TapeLoader tape{machine};

private:
    SerialConsole _console;
};
