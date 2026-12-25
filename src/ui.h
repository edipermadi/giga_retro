// The KIM-1's front panel on a 480x800 LVGL display.
#pragma once
#include "kim1.h"
#include "tape.h"

namespace ui {

constexpr int kWidth = 480, kHeight = 800;

// Builds the panel on the default display. The machine must outlive it.
void create(retro::Kim1 &machine, retro::TapeLoader &loader);

// Shows a character the program printed.
void ttyWrite(char c);

// Shows a note on the status line until the program next starts.
void setNote(const char *text);

} // namespace ui
