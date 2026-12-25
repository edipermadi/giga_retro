#include "mpf1_emulator.h"

#include "home.h"
#include "mpf1_ui.h"

Mpf1Emulator::Mpf1Emulator(const uint8_t *rom)
    : Emulator("MPF-1", "Multitech, 1981. Z80 at 1.8 MHz"), machine(rom),
      _console(tape, _ttyIn, _ttyOut, "PC and GO", mpf1_ui::setNote, [](char) {}) {}

void Mpf1Emulator::create(lv_obj_t *screen) { mpf1_ui::create(screen, machine, tape, home::show); }
