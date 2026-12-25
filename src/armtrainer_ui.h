// The ARM trainer's front panel.
#pragma once
#include <lvgl.h>

#include "armtrainer.h"
#include "tape.h"

namespace armtrainer_ui {

// Builds the panel. The machine must outlive it. goHome is called by the Home button.
void create(lv_obj_t *screen, retro::ArmTrainer &machine, retro::TapeLoader &loader, void (*goHome)());

// Shows a character the program printed.
void ttyWrite(char c);

// Shows a note on the status line until the next key.
void setNote(const char *text);

} // namespace armtrainer_ui
