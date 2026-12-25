// The MPF-1's front panel.
#pragma once
#include <lvgl.h>

#include "mpf1.h"
#include "tape.h"

namespace mpf1_ui {

// Builds the panel. The machine must outlive it. goHome is called by the Home button.
void create(lv_obj_t *screen, retro::Mpf1 &machine, retro::TapeLoader &loader, void (*goHome)());

// Shows a note on the status line until a key is pressed.
void setNote(const char *text);

} // namespace mpf1_ui
