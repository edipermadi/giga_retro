// The homepage, where an emulator is chosen.
#pragma once
#include "emulator.h"

namespace home {

// Builds the homepage on the active screen.
void create(Emulator *const *emulators, int count);

// Goes back to the homepage. The emulator pauses and keeps its state.
void show();

// The open emulator, or null on the homepage.
Emulator *current();

} // namespace home
