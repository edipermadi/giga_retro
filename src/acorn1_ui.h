// The System 1's front panel.
#pragma once
#include <lvgl.h>

#include "acorn1.h"
#include "tape.h"

namespace acorn1_ui {

// Builds the panel. The machine must outlive it. goHome is called by the Home button.
void create(lv_obj_t *screen, retro::Acorn1 &machine, retro::TapeLoader &loader, void (*goHome)());

// Shows a note on the status line until a key is pressed.
void setNote(const char *text);

} // namespace acorn1_ui
