#include "ui.h"

#include <lvgl.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <initializer_list>

#include "programs.h"

#ifndef GIGA_RETRO_LV_CONF
#error "Build with build.sh: it selects this project's LVGL settings (src/kim_lv_conf.h)."
#endif

using retro::Kim1;
using retro::Mos6502;

namespace {

constexpr uint32_t kBoard = 0x16382B, kPanel = 0x0C1712, kLens = 0x1A0605;
constexpr uint32_t kText = 0xD8E8D8, kDim = 0x86A08E, kAccent = 0xF5C66B;
constexpr uint32_t kKeyFace = 0xE9E4D4, kFunctionFace = 0xC9C09C, kStopFace = 0xD9826B, kKeyText = 0x202420;
constexpr uint32_t kSegmentOff = 0x34100D, kSegmentOn = 0xFF3B1C;

constexpr int kMargin = 12, kInner = ui::kWidth - 2 * kMargin;

Kim1 *kim;
retro::TapeLoader *tape;
char note[64] = "";

// Labels redraw whenever they are set, so only set them on a change.
void setText(lv_obj_t *label, const char *text) {
    if (strcmp(lv_label_get_text(label), text) != 0) lv_label_set_text(label, text);
}

lv_obj_t *makeBox(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color, int radius) {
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

lv_obj_t *makeLabel(lv_obj_t *parent, int x, int y, const lv_font_t *font, uint32_t color, const char *text) {
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_pos(l, x, y);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_label_set_text(l, text);
    return l;
}

// A button with a centred label, which is its first child.
lv_obj_t *makeButton(lv_obj_t *parent, int x, int y, int w, int h, uint32_t face, const lv_font_t *font,
                     const char *text) {
    lv_obj_t *b = makeBox(parent, x, y, w, h, face, 8);
    lv_obj_set_clickable(b, true);
    lv_obj_set_style_bg_color(b, lv_color_darken(lv_color_hex(face), LV_OPA_40), LV_STATE_PRESSED);
    lv_obj_t *l = makeLabel(b, 0, 0, font, kKeyText, text);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(l);
    return b;
}

// --- LED display -----------------------------------------------------------

// Each segment is an antialiased mask, drawn once at startup and tinted by its
// brightness, so that changing one redraws only its own few pixels.
constexpr float kDigitW = 44, kDigitH = 90, kThick = 9, kSlant = 0.1f;
constexpr int kDigitPitch = 68, kGroupGap = 26;

lv_image_dsc_t segmentImage[Kim1::kSegments];
lv_point_t segmentOffset[Kim1::kSegments];
lv_obj_t *segments[Kim1::kDigits][Kim1::kSegments];
float shown[Kim1::kDigits][Kim1::kSegments];

struct Point {
    float x, y;
};

// The hexagon of a segment (a-g), slanted. The digit's top left is (0, 0).
void segmentShape(int s, Point out[6]) {
    const float half = kThick / 2, gap = 1.2f;
    const bool horizontal = s == 0 || s == 3 || s == 6;
    float from, to, across;
    if (horizontal) {
        from = gap, to = kDigitW - gap;
        across = s == 0 ? 0 : s == 3 ? kDigitH : kDigitH / 2;
    } else {
        const bool upper = s == 1 || s == 5;
        from = upper ? gap : kDigitH / 2 + gap;
        to = upper ? kDigitH / 2 - gap : kDigitH - gap;
        across = s == 1 || s == 2 ? kDigitW : 0;
    }
    const Point along[6] = {{from, 0}, {from + half, -half}, {to - half, -half},
                            {to, 0},   {to - half, half},    {from + half, half}};
    for (int i = 0; i < 6; i++) {
        const float x = horizontal ? along[i].x : across + along[i].y;
        const float y = horizontal ? across + along[i].y : along[i].x;
        out[i] = {x + (kDigitH - y) * kSlant, y};
    }
}

// True if the point is inside a convex polygon.
bool inside(const Point *shape, int n, float x, float y) {
    bool left = false, right = false;
    for (int i = 0; i < n; i++) {
        const Point &a = shape[i], &b = shape[(i + 1) % n];
        const float side = (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x);
        if (side > 0) left = true;
        if (side < 0) right = true;
    }
    return !(left && right);
}

void drawSegmentMasks() {
    alignas(LV_DRAW_BUF_ALIGN) static uint8_t pixels[8192];
    size_t used = 0;
    for (int s = 0; s < Kim1::kSegments; s++) {
        Point shape[6];
        segmentShape(s, shape);
        float x1 = shape[0].x, x2 = x1, y1 = shape[0].y, y2 = y1;
        for (const Point &p : shape) {
            x1 = fminf(x1, p.x), x2 = fmaxf(x2, p.x);
            y1 = fminf(y1, p.y), y2 = fmaxf(y2, p.y);
        }
        const int left = int(floorf(x1)), top = int(floorf(y1));
        const int w = int(ceilf(x2)) - left, h = int(ceilf(y2)) - top;
        segmentOffset[s] = {left, top};
        const size_t size = size_t(w) * h;
        LV_ASSERT(used + size <= sizeof pixels);
        uint8_t *mask = &pixels[used];
        used = (used + size + LV_DRAW_BUF_ALIGN - 1) & ~size_t(LV_DRAW_BUF_ALIGN - 1);
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                int covered = 0; // of 4x4 sample points
                for (int i = 0; i < 16; i++)
                    covered += inside(shape, 6, left + x + (i % 4 + 0.5f) / 4, top + y + (i / 4 + 0.5f) / 4);
                mask[y * w + x] = uint8_t(covered * 255 / 16);
            }
        }
        lv_image_dsc_t &d = segmentImage[s];
        d.header.magic = LV_IMAGE_HEADER_MAGIC;
        d.header.cf = LV_COLOR_FORMAT_A8;
        d.header.w = w;
        d.header.h = h;
        d.header.stride = w;
        d.data = mask;
        d.data_size = size;
    }
}

void setBrightness(int d, int s, float level) {
    shown[d][s] = level;
    lv_obj_set_style_image_recolor(
        segments[d][s],
        lv_color_mix(lv_color_hex(kSegmentOn), lv_color_hex(kSegmentOff), uint8_t(level * 255)), 0);
}

void createDisplay(lv_obj_t *screen) {
    drawSegmentMasks();
    lv_obj_t *lens = makeBox(screen, kMargin, 50, kInner, 134, kLens, 10);
    lv_obj_set_style_border_width(lens, 2, 0);
    lv_obj_set_style_border_color(lens, lv_color_hex(0x000000), 0);
    const int width = 5 * kDigitPitch + kGroupGap + int(kDigitW + kDigitH * kSlant);
    for (int d = 0; d < Kim1::kDigits; d++) {
        const int x = (kInner - width) / 2 + d * kDigitPitch + (d >= 4 ? kGroupGap : 0);
        for (int s = 0; s < Kim1::kSegments; s++) {
            lv_obj_t *o = segments[d][s] = lv_image_create(lens);
            lv_image_set_src(o, &segmentImage[s]);
            lv_obj_set_pos(o, x + segmentOffset[s].x, 20 + segmentOffset[s].y);
            lv_obj_set_style_image_recolor_opa(o, LV_OPA_COVER, 0);
            setBrightness(d, s, 0);
        }
    }
}

void updateDisplay() {
    float now[Kim1::kDigits][Kim1::kSegments];
    kim->readDisplay(now);
    for (int d = 0; d < Kim1::kDigits; d++) {
        for (int s = 0; s < Kim1::kSegments; s++) {
            // A program's scan and this update aren't in step, which makes the
            // measured brightness waver a little. Only follow real changes.
            const float was = shown[d][s], is = now[d][s];
            if (is == was) continue;
            if (is == 0 || was == 0 || fabsf(is - was) > 0.15f) setBrightness(d, s, is);
        }
    }
}

// --- Registers, status and teletype ----------------------------------------

constexpr int kTtyRows = 5, kTtyColumns = 27;

lv_obj_t *registerView, *ttyView;
lv_obj_t *registerLabels[6], *statusLabel, *ttyLabel;
char ttyText[kTtyRows][kTtyColumns + 1];
int ttyColumn = 0;
bool ttyChanged = false, showTtyOnOutput = true;

void showTty(bool on) {
    lv_obj_set_hidden(registerView, on);
    lv_obj_set_hidden(ttyView, !on);
}

void createInfo(lv_obj_t *screen) {
    lv_obj_t *panel = makeBox(screen, kMargin, 194, kInner, 114, kPanel, 8);
    lv_obj_set_clickable(panel, true);
    lv_obj_add_event_cb(panel, [](lv_event_t *) { showTty(!lv_obj_is_hidden(registerView)); },
                        LV_EVENT_CLICKED, nullptr);

    registerView = makeBox(panel, 0, 0, kInner, 114, kPanel, 8);
    ttyView = makeBox(panel, 0, 0, kInner, 114, kPanel, 8);
    lv_obj_set_clickable(registerView, false);
    lv_obj_set_clickable(ttyView, false);

    static const struct {
        const char *name;
        int x;
    } columns[6] = {{"PC", 14}, {"A", 98}, {"X", 150}, {"Y", 202}, {"SP", 254}, {"FLAGS", 314}};
    for (int i = 0; i < 6; i++) {
        makeLabel(registerView, columns[i].x, 8, &lv_font_montserrat_14, kDim, columns[i].name);
        registerLabels[i] = makeLabel(registerView, columns[i].x, 28, &lv_font_unscii_16, kText, "");
    }
    statusLabel = makeLabel(registerView, 14, 56, &lv_font_montserrat_18, kAccent, "");
    lv_obj_set_width(statusLabel, kInner - 28);
    lv_label_set_long_mode(statusLabel, LV_LABEL_LONG_DOT);
    makeLabel(registerView, 14, 90, &lv_font_montserrat_14, kDim, "Tap here for the teletype");
    ttyLabel = makeLabel(ttyView, 12, 10, &lv_font_unscii_16, kText, "");
    lv_obj_set_style_text_line_space(ttyLabel, 3, 0);
    showTty(false);
}

void updateInfo() {
    const Kim1::Registers r = kim->registers();
    char text[80];
    snprintf(text, sizeof text, "%04X", r.pc);
    setText(registerLabels[0], text);
    const uint8_t bytes[4] = {r.a, r.x, r.y, r.sp};
    for (int i = 0; i < 4; i++) {
        snprintf(text, sizeof text, "%02X", bytes[i]);
        setText(registerLabels[1 + i], text);
    }
    strcpy(text, "NV-BDIZC");
    for (int i = 0; i < 8; i++)
        if (i != 2 && !(r.p & 0x80 >> i)) text[i] = '.';
    setText(registerLabels[5], text);

    if (*kim->message()) setText(statusLabel, kim->message());
    else if (*note) setText(statusLabel, note);
    else if (!kim->inMonitor()) setText(statusLabel, "Program running");
    else if (kim->usesRom()) setText(statusLabel, "Monitor");
    else setText(statusLabel, kim->dataMode() ? "Monitor: keys set the data" : "Monitor: keys set the address");
}

void ttyNewLine() {
    memmove(ttyText[0], ttyText[1], sizeof ttyText - sizeof ttyText[0]);
    ttyText[kTtyRows - 1][0] = 0;
    ttyColumn = 0;
}

void updateTty() {
    if (!ttyChanged) return;
    ttyChanged = false;
    char all[sizeof ttyText + kTtyRows] = "";
    for (int i = 0; i < kTtyRows; i++) {
        strcat(all, ttyText[i]);
        if (i < kTtyRows - 1) strcat(all, "\n");
    }
    lv_label_set_text(ttyLabel, all);
}

// --- Keypad ----------------------------------------------------------------

enum : uint8_t { StopKey = 0x80, ResetKey, SstSwitch };

struct KeyCap {
    const char *text;
    uint8_t code;
};
// In the KIM-1's own arrangement
const KeyCap kKeyCaps[] = {
    {"GO", Kim1::Go}, {"ST", StopKey},  {"RS", ResetKey}, {"SST\nOFF", SstSwitch},
    {"AD", Kim1::AD}, {"DA", Kim1::DA}, {"PC", Kim1::Pc}, {"+", Kim1::Plus},
    {"C", 0xC},       {"D", 0xD},       {"E", 0xE},       {"F", 0xF},
    {"8", 0x8},       {"9", 0x9},       {"A", 0xA},       {"B", 0xB},
    {"4", 0x4},       {"5", 0x5},       {"6", 0x6},       {"7", 0x7},
    {"0", 0x0},       {"1", 0x1},       {"2", 0x2},       {"3", 0x3},
};

void onKey(lv_event_t *e) {
    const KeyCap &cap = *static_cast<const KeyCap *>(lv_event_get_user_data(e));
    if (lv_event_get_code(e) != LV_EVENT_PRESSED) { // released, or the finger slid off
        if (cap.code < Kim1::kKeys) kim->keyUp(cap.code);
        return;
    }
    if (cap.code == SstSwitch) {
        kim->sst = !kim->sst;
        lv_obj_t *key = lv_event_get_target_obj(e);
        lv_obj_set_style_bg_color(key, lv_color_hex(kim->sst ? kAccent : kDim), 0);
        lv_label_set_text(lv_obj_get_child(key, 0), kim->sst ? "SST\nON" : "SST\nOFF");
        return;
    }
    note[0] = 0;
    if (cap.code == Kim1::Go) showTtyOnOutput = true;
    if (cap.code == StopKey || cap.code == ResetKey) showTty(false);
    if (cap.code == StopKey) kim->stop();
    else if (cap.code == ResetKey) kim->reset();
    else kim->keyDown(cap.code);
}

void createKeypad(lv_obj_t *screen) {
    constexpr int gap = 8, w = (kInner - 3 * gap) / 4, h = 70, top = 318;
    for (int i = 0; i < 24; i++) {
        const KeyCap &cap = kKeyCaps[i];
        const uint32_t face = cap.code < 0x10                                   ? kKeyFace
                              : cap.code == StopKey || cap.code == ResetKey ? kStopFace
                              : cap.code == SstSwitch                       ? kDim
                                                                            : kFunctionFace;
        lv_obj_t *key = makeButton(screen, kMargin + i % 4 * (w + gap), top + i / 4 * (h + gap), w, h, face,
                                   cap.code == SstSwitch ? &lv_font_montserrat_18 : &lv_font_montserrat_28, cap.text);
        // Fills the gaps, so that no tap falls between two keys.
        lv_obj_set_ext_click_area(key, gap / 2);
        for (lv_event_code_t code : {LV_EVENT_PRESSED, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST})
            lv_obj_add_event_cb(key, onKey, code, const_cast<KeyCap *>(&cap));
    }
}

// --- Menu ------------------------------------------------------------------

lv_obj_t *menu;

void setMenuVisible(bool on) { lv_obj_set_hidden(menu, !on); }

void onProgram(lv_event_t *e) {
    const auto &program = *static_cast<const retro::Program *>(lv_event_get_user_data(e));
    char text[sizeof note];
    if (tape->load(program.tape)) snprintf(text, sizeof text, "%s loaded, press GO", program.name);
    else snprintf(text, sizeof text, "%s: %s", program.name, tape->error());
    ui::setNote(text);
    showTty(false);
    setMenuVisible(false);
}

void createMenu(lv_obj_t *screen) {
    // Covers the screen, so that the keys below can't be pressed.
    menu = makeBox(screen, 0, 0, ui::kWidth, ui::kHeight, 0x000000, 0);
    lv_obj_set_style_bg_opa(menu, LV_OPA_50, 0);
    lv_obj_set_clickable(menu, true);
    lv_obj_add_event_cb(menu, [](lv_event_t *) { setMenuVisible(false); }, LV_EVENT_CLICKED, nullptr);

    const int rowH = 58, gap = 10, w = 400, pad = 20;
    const int h = 60 + retro::kProgramCount * (rowH + gap) + 80 + rowH + pad;
    lv_obj_t *box = makeBox(menu, (ui::kWidth - w) / 2, (ui::kHeight - h) / 2, w, h, kPanel, 12);
    lv_obj_set_clickable(box, true); // taps on it don't close the menu
    makeLabel(box, pad, 20, &lv_font_montserrat_18, kDim, "Load an example program");
    int y = 60;
    for (int i = 0; i < retro::kProgramCount; i++, y += rowH + gap) {
        lv_obj_t *b = makeButton(box, pad, y, w - 2 * pad, rowH, kFunctionFace, &lv_font_montserrat_18,
                                 retro::kPrograms[i].name);
        lv_obj_add_event_cb(b, onProgram, LV_EVENT_CLICKED, const_cast<retro::Program *>(&retro::kPrograms[i]));
    }

    makeLabel(box, pad, y + 14, &lv_font_montserrat_18, kText, "Extra 4K RAM");
    makeLabel(box, pad, y + 38, &lv_font_montserrat_14, kDim, "$0400-$13FF");
    lv_obj_t *ram = lv_switch_create(box);
    lv_obj_set_size(ram, 76, 40);
    lv_obj_set_pos(ram, w - pad - 76, y + 16);
    lv_obj_set_state(ram, LV_STATE_CHECKED, kim->expandedRam);
    lv_obj_add_event_cb(ram,
                        [](lv_event_t *e) {
                            kim->expandedRam = lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED);
                        },
                        LV_EVENT_VALUE_CHANGED, nullptr);

    lv_obj_t *close = makeButton(box, pad, h - pad - rowH, w - 2 * pad, rowH, kKeyFace, &lv_font_montserrat_18, "Close");
    lv_obj_add_event_cb(close, [](lv_event_t *) { setMenuVisible(false); }, LV_EVENT_CLICKED, nullptr);
    setMenuVisible(false);
}

} // namespace

void ui::create(Kim1 &machine, retro::TapeLoader &loader) {
    kim = &machine;
    tape = &loader;
    lv_obj_t *screen = lv_screen_active();
    lv_obj_set_style_bg_color(screen, lv_color_hex(kBoard), 0);
    lv_obj_set_scrollable(screen, false);

    makeLabel(screen, kMargin + 2, 8, &lv_font_montserrat_28, kText, "KIM-1");
    makeLabel(screen, 122, 17, &lv_font_montserrat_14, kDim,
              kim->usesRom() ? "original monitor ROM" : "built-in monitor");
    lv_obj_t *open = makeButton(screen, ui::kWidth - kMargin - 96, 5, 96, 38, kFunctionFace, &lv_font_montserrat_18, "Menu");
    lv_obj_add_event_cb(open, [](lv_event_t *) { setMenuVisible(true); }, LV_EVENT_CLICKED, nullptr);

    createDisplay(screen);
    createInfo(screen);
    createKeypad(screen);
    createMenu(screen);

    lv_timer_create([](lv_timer_t *) { updateDisplay(); }, 33, nullptr);
    lv_timer_create([](lv_timer_t *) {
        updateInfo();
        updateTty();
    }, 100, nullptr);
}

void ui::ttyWrite(char c) {
    if (showTtyOnOutput) {
        showTtyOnOutput = false;
        showTty(true);
    }
    ttyChanged = true;
    if (c == '\r') {
        ttyColumn = 0;
    } else if (c == '\n') {
        ttyNewLine();
    } else if (c >= ' ' && c < 0x7F) {
        if (ttyColumn == kTtyColumns) ttyNewLine();
        char *line = ttyText[kTtyRows - 1];
        if (!line[ttyColumn]) line[ttyColumn + 1] = 0;
        line[ttyColumn++] = c;
    }
}

void ui::setNote(const char *text) { snprintf(note, sizeof note, "%s", text); }
