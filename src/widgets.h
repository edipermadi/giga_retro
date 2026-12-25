// Building blocks and colours shared by the screens.
#pragma once
#include <lvgl.h>

#ifndef GIGA_RETRO_LV_CONF
#error "Build with build.sh: it selects this project's LVGL settings (src/kim_lv_conf.h)."
#endif

namespace widgets {

constexpr uint32_t kBoard = 0x16382B, kPanel = 0x0C1712;
constexpr uint32_t kText = 0xD8E8D8, kDim = 0x86A08E, kAccent = 0xF5C66B;
constexpr uint32_t kButtonFace = 0xC9C09C, kButtonText = 0x202420;

void setupScreen(lv_obj_t *screen);
lv_obj_t *makeBox(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color, int radius);
lv_obj_t *makeLabel(lv_obj_t *parent, int x, int y, const lv_font_t *font, uint32_t color, const char *text);
// A box that darkens while pressed.
lv_obj_t *makePressable(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color);
// A button with a centred label, which is its first child.
lv_obj_t *makeButton(lv_obj_t *parent, int x, int y, int w, int h, uint32_t face, const lv_font_t *font,
                     const char *text);

} // namespace widgets
