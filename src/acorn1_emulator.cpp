#include "acorn1_emulator.h"

#include "home.h"
#include "acorn1_ui.h"

Acorn1Emulator::Acorn1Emulator(const uint8_t *rom)
    : Emulator("System 1", "Acorn, 1979. 6502 at 1 MHz"), machine(rom),
      _console(tape, _ttyIn, _ttyOut, "G twice", acorn1_ui::setNote, [](char) {}) {}

void Acorn1Emulator::create(lv_obj_t *screen) { acorn1_ui::create(screen, machine, tape, home::show); }
