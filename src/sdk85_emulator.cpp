#include "sdk85_emulator.h"

#include "home.h"
#include "sdk85_ui.h"

Sdk85Emulator::Sdk85Emulator()
    : Emulator("SDK-85", "Intel, 1977. 8085 at 3 MHz"),
      _console(tape, machine.ttyIn, machine.ttyOut, "GO, EXEC", sdk85_ui::setNote, sdk85_ui::ttyWrite) {}

void Sdk85Emulator::create(lv_obj_t *screen) { sdk85_ui::create(screen, machine, tape, home::show); }
