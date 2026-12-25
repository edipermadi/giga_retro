#include "sdk86_emulator.h"

#include "home.h"
#include "sdk86_ui.h"

Sdk86Emulator::Sdk86Emulator(const uint8_t *rom)
    : Emulator("SDK-86", "Intel, 1978. 8086 at 2.5 MHz"), machine(rom),
      _console(tape, machine.ttyIn, machine.ttyOut, "2 (GO) and .", sdk86_ui::setNote, sdk86_ui::ttyWrite) {}

void Sdk86Emulator::create(lv_obj_t *screen) { sdk86_ui::create(screen, machine, tape, home::show); }
