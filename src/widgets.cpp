#include "widgets.h"

void widgets::setupScreen(lv_obj_t *screen) {
    lv_obj_set_style_bg_color(screen, lv_color_hex(kBoard), 0);
    lv_obj_set_scrollable(screen, false);
}

lv_obj_t *widgets::makeBox(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color, int radius) {
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_scrollable(o, false);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, radius, 0);
    return o;
}

lv_obj_t *widgets::makeLabel(lv_obj_t *parent, int x, int y, const lv_font_t *font, uint32_t color, const char *text) {
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_pos(l, x, y);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_label_set_text(l, text);
    return l;
}

lv_obj_t *widgets::makePressable(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color) {
    lv_obj_t *b = makeBox(parent, x, y, w, h, color, 8);
    lv_obj_set_clickable(b, true);
    lv_obj_set_style_bg_color(b, lv_color_darken(lv_color_hex(color), LV_OPA_40), LV_STATE_PRESSED);
    return b;
}

lv_obj_t *widgets::makeButton(lv_obj_t *parent, int x, int y, int w, int h, uint32_t face, const lv_font_t *font,
                              const char *text) {
    lv_obj_t *b = makePressable(parent, x, y, w, h, face);
    lv_obj_t *l = makeLabel(b, 0, 0, font, kButtonText, text);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(l);
    return b;
}
