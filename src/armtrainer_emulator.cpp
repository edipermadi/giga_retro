#include "armtrainer_emulator.h"

#include "armtrainer_ui.h"
#include "home.h"

ArmTrainerEmulator::ArmTrainerEmulator()
    : Emulator("ARM Trainer", "Our own design. Cortex-M3, Thumb-2"),
      _console(tape, machine.ttyIn, machine.ttyOut, "GO", armtrainer_ui::setNote, armtrainer_ui::ttyWrite) {}

void ArmTrainerEmulator::create(lv_obj_t *screen) { armtrainer_ui::create(screen, machine, tape, home::show); }
