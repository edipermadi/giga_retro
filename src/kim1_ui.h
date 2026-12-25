// The KIM-1's front panel.
#pragma once
#include <lvgl.h>

#include "kim1.h"
#include "tape.h"

namespace kim1_ui {

// Builds the panel. The machine must outlive it. goHome is called by the Home button.
void create(lv_obj_t *screen, retro::Kim1 &machine, retro::TapeLoader &loader, void (*goHome)());

// Shows a character the program printed.
void ttyWrite(char c);

// Shows a note on the status line until the program next starts.
void setNote(const char *text);

} // namespace kim1_ui
