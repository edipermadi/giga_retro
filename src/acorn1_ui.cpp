#include "acorn1_ui.h"

#include <stdio.h>
#include <string.h>

#include <initializer_list>

#include "emulator.h"
#include "panel.h"
#include "widgets.h"

using namespace panel;
using namespace widgets;
using retro::Acorn1;

namespace {

Acorn1 *acorn;
lv_obj_t *screen;
LedDisplay leds;
InfoPanel info;
Menu menu;
char note[64] = "";

void updateDisplay() {
    float now[Acorn1::kDigits][Acorn1::kSegments];
    acorn->readDisplay(now);
    for (int d = 0; d < Acorn1::kDigits; d++)
        for (int s = 0; s < Acorn1::kSegments; s++) leds.set(d, s, now[d][s]);
}

void updateInfo() {
    const Acorn1::Registers r = acorn->registers();
    char text[16];
    snprintf(text, sizeof text, "%04X", r.pc);
    info.setField(0, text);
    const uint8_t bytes[4] = {r.a, r.x, r.y, r.sp};
    for (int i = 0; i < 4; i++) {
        snprintf(text, sizeof text, "%02X", bytes[i]);
        info.setField(1 + i, text);
    }
    strcpy(text, "NV-BDIZC");
    for (int i = 0; i < 8; i++)
        if (i != 2 && !(r.p & 0x80 >> i)) text[i] = '.';
    info.setField(5, text);
    info.setStatus(*note ? note : acorn->status());
}

// --- Keypad ----------------------------------------------------------------

struct KeyCap {
    const char *text;
    const char *legend;
    uint8_t code;
};
// In the original's arrangement, with the reset key below
constexpr int kColumns = 6, kRows = 4;
const KeyCap kKeyCaps[kRows * kColumns] = {
    {"C", "", 0xC}, {"D", "", 0xD}, {"E", "", 0xE}, {"F", "", 0xF},
    {"M", "modify", Acorn1::Modify}, {"G", "go", Acorn1::Go},
    {"8", "", 0x8}, {"9", "", 0x9}, {"A", "", 0xA}, {"B", "", 0xB},
    {"P", "point", Acorn1::Point}, {"S", "store", Acorn1::Store},
    {"4", "", 0x4}, {"5", "", 0x5}, {"6", "", 0x6}, {"7", "", 0x7},
    {"L", "load", Acorn1::Load}, {"R", "return", Acorn1::Return},
    {"0", "", 0x0}, {"1", "", 0x1}, {"2", "", 0x2}, {"3", "", 0x3},
    {LV_SYMBOL_UP, "", Acorn1::Up}, {LV_SYMBOL_DOWN, "", Acorn1::Down},
};
const KeyCap kResetKey = {"RST", "", Acorn1::Reset};

void onKey(lv_event_t *e) {
    const uint8_t code = static_cast<const KeyCap *>(lv_event_get_user_data(e))->code;
    if (lv_event_get_code(e) == LV_EVENT_PRESSED) {
        note[0] = 0;
        acorn->keyDown(code);
    } else { // released, or the finger slid off
        acorn->keyUp(code);
    }
}

void createKey(const KeyCap &cap, int x, int y, int w, int h) {
    const uint32_t face = cap.code < 0x10 ? kKeyFace : cap.code == Acorn1::Reset ? kStopFace : kFunctionFace;
    lv_obj_t *key = makeButton(screen, x, y, w, h, face,
                               cap.code == Acorn1::Reset ? &lv_font_montserrat_18 : &lv_font_montserrat_28, cap.text);
    if (*cap.legend) {
        lv_obj_align(lv_obj_get_child(key, 0), LV_ALIGN_CENTER, 0, -8);
        lv_obj_align(makeLabel(key, 0, 0, &lv_font_montserrat_14, 0x5A5A4E, cap.legend), LV_ALIGN_BOTTOM_MID, 0, -10);
    }
    lv_obj_set_ext_click_area(key, kKeyGap / 2);
    for (lv_event_code_t code : {LV_EVENT_PRESSED, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST})
        lv_obj_add_event_cb(key, onKey, code, const_cast<KeyCap *>(&cap));
}

void createKeypad() {
    constexpr int w = (kInner - (kColumns - 1) * kKeyGap) / kColumns, h = 92;
    for (int i = 0; i < kRows * kColumns; i++)
        createKey(kKeyCaps[i], kMargin + i % kColumns * (w + kKeyGap), kKeypadTop + i / kColumns * (h + kKeyGap), w, h);
    createKey(kResetKey, kMargin, kKeypadTop + kRows * (h + kKeyGap), kInner, 56);
}

} // namespace

void acorn1_ui::create(lv_obj_t *on, Acorn1 &machine, retro::TapeLoader &loader, void (*goHome)()) {
    acorn = &machine;
    screen = on;
    createHeader(screen, "System 1", acorn->usesRom() ? "original ROM" : "built-in", goHome, menu);
    leds.create(screen, Acorn1::kDigits, true, false);
    static const Field fields[] = {{"PC", 14}, {"A", 98}, {"X", 150}, {"Y", 202}, {"SP", 254}, {"FLAGS", 314}};
    info.create(screen, fields, 6, &lv_font_unscii_16, FieldLayout::Row, "RAM for programs: $0200-$03FF");
    createKeypad();
    menu.create(screen, loader, retro::kAcorn1Programs, "G twice", nullptr, 0, setNote);

    // While another screen shows, the machine is paused and so is its panel.
    lv_timer_create([](lv_timer_t *) {
        if (lv_screen_active() == screen) updateDisplay();
    }, 33, nullptr);
    lv_timer_create([](lv_timer_t *) {
        if (lv_screen_active() == screen) updateInfo();
    }, 100, nullptr);
}

void acorn1_ui::setNote(const char *text) { snprintf(note, sizeof note, "%s", text); }
