// The SDK-85's front panel.
#pragma once
#include <lvgl.h>

#include "sdk85.h"
#include "tape.h"

namespace sdk85_ui {

// Builds the panel. The machine must outlive it. goHome is called by the Home button.
void create(lv_obj_t *screen, retro::Sdk85 &machine, retro::TapeLoader &loader, void (*goHome)());

// Shows a character the program printed.
void ttyWrite(char c);

// Shows a note on the status line until the program next starts.
void setNote(const char *text);

} // namespace sdk85_ui
