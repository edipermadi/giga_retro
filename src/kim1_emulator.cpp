#include "kim1_emulator.h"

#include "home.h"
#include "kim1_ui.h"

Kim1Emulator::Kim1Emulator(const uint8_t *rom)
    : Emulator("KIM-1", "MOS Technology, 1976. 6502 at 1 MHz"), machine(rom),
      _console(tape, machine.ttyIn, machine.ttyOut, "GO", kim1_ui::setNote, kim1_ui::ttyWrite) {}

void Kim1Emulator::create(lv_obj_t *screen) { kim1_ui::create(screen, machine, tape, home::show); }
