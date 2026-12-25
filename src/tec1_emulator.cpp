#include "tec1_emulator.h"

#include "home.h"
#include "tec1_ui.h"

Tec1Emulator::Tec1Emulator(const uint8_t *rom)
    : Emulator("TEC-1", "Talking Electronics, 1983. Z80"), machine(rom),
      _console(tape, _ttyIn, _ttyOut, "GO", tec1_ui::setNote, [](char) {}) {}

void Tec1Emulator::create(lv_obj_t *screen) { tec1_ui::create(screen, machine, tape, home::show); }
