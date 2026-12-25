#include "tec1_ui.h"

#include <stdio.h>
#include <string.h>

#include <initializer_list>

#include "emulator.h"
#include "panel.h"
#include "widgets.h"

using namespace panel;
using namespace widgets;
using retro::Tec1;

namespace {

Tec1 *tec;
lv_obj_t *screen;
LedDisplay leds;
InfoPanel info;
Menu menu;
char note[64] = "";

void updateDisplay() {
    float now[Tec1::kDigits][Tec1::kSegments];
    tec->readDisplay(now);
    for (int d = 0; d < Tec1::kDigits; d++)
        for (int s = 0; s < Tec1::kSegments; s++) leds.set(d, s, now[d][s]);
}

retro::CodeWindow code(retro::disassembleZ80, [](uint16_t a) { return tec->peek(a); }, nullptr, 0);

void updateInfo() {
    const Tec1::Registers r = tec->registers();
    const uint16_t values[] = {r.main[0], r.main[1], r.main[2], r.main[3], r.ix, r.shadow[0], r.shadow[1],
                               r.shadow[2], r.shadow[3], r.iy, r.pc, r.sp};
    char text[8];
    int i = 0;
    for (uint16_t v : values) {
        snprintf(text, sizeof text, "%04X", v);
        info.setField(i++, text);
    }
    snprintf(text, sizeof text, "%02X", r.i);
    info.setField(i++, text);
    info.setField(i, r.iff ? "on" : "off");
    info.setStatus(*note ? note : tec->status());
    const uint16_t at = tec->codeAddress();
    code.follow(at, !tec->inMonitor() || at == r.pc);
    info.setCode(code);
}

// --- Keypad ----------------------------------------------------------------

lv_obj_t *shiftKey;

void onKey(lv_event_t *e) {
    const uint8_t code = uint8_t(uintptr_t(lv_event_get_user_data(e)));
    if (lv_event_get_code(e) == LV_EVENT_PRESSED) {
        note[0] = 0;
        tec->keyDown(code);
    } else { // released, or the finger slid off
        tec->keyUp(code);
    }
}

// legend: with SHIFT, in the built-in monitor
lv_obj_t *createKey(int x, int y, int w, int h, uint8_t code, const char *text, const char *legend = "") {
    const uint32_t face = code < 0x10 ? kKeyFace : code == Tec1::Reset ? kStopFace : kFunctionFace;
    lv_obj_t *key = makeButton(screen, x, y, w, h, face,
                               strlen(text) == 1 ? &lv_font_montserrat_28 : &lv_font_montserrat_14, text);
    if (*legend && !tec->usesRom())
        lv_obj_align(makeLabel(key, 0, 0, &lv_font_montserrat_14, 0x6A6A5E, legend), LV_ALIGN_BOTTOM_MID, 0, -10);
    lv_obj_set_ext_click_area(key, kKeyGap / 2);
    for (lv_event_code_t event : {LV_EVENT_PRESSED, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST})
        lv_obj_add_event_cb(key, onKey, event, reinterpret_cast<void *>(uintptr_t(code)));
    return key;
}

// The digits as on the original, and the other keys to the left of them
void createKeypad() {
    constexpr int kColumns = 6, w = (kInner - (kColumns - 1) * kKeyGap) / kColumns, h = 87;
    constexpr int top = InfoPanel::codeBottom(FieldLayout::Table) + kKeyGap;
    constexpr int tall = (4 * h + kKeyGap) / 3; // three rows beside the digits' four
    static const char *const digits[] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "A", "B", "C", "D", "E", "F"};
    for (uint8_t d = 0; d < 16; d++)
        createKey(kMargin + (2 + d % 4) * (w + kKeyGap), top + (3 - d / 4) * (h + kKeyGap), w, h, d, digits[d]);
    const auto place = [&](int row, int column, uint8_t code, const char *text, const char *legend = "") {
        return createKey(kMargin + column * (w + kKeyGap), top + row * (tall + kKeyGap), w, tall, code, text, legend);
    };
    place(0, 0, Tec1::Reset, "RESET");
    shiftKey = place(0, 1, Tec1::Shift, "SHIFT");
    place(1, 0, Tec1::Address, "AD");
    place(1, 1, Tec1::Go, "GO");
    place(2, 0, Tec1::Minus, "-", "DEL");
    place(2, 1, Tec1::Plus, "+", "INS");
}

void updateShift() {
    static bool shown = false;
    if (tec->shifted() == shown) return;
    shown = tec->shifted();
    lv_obj_set_style_bg_color(shiftKey, lv_color_hex(shown ? kAccent : kFunctionFace), 0);
}

} // namespace

void tec1_ui::create(lv_obj_t *on, Tec1 &machine, retro::TapeLoader &loader, void (*goHome)()) {
    tec = &machine;
    screen = on;
    createHeader(screen, "TEC-1", tec->usesRom() ? "original ROM" : "built-in monitor", goHome, menu);
    leds.create(screen, Tec1::kDigits, true);
    static const Field fields[] = {{"AF", 14}, {"BC", 102}, {"DE", 190}, {"HL", 278}, {"IX", 366},
                                   {"AF'", 14}, {"BC'", 102}, {"DE'", 190}, {"HL'", 278}, {"IY", 366},
                                   {"PC", 14}, {"SP", 102}, {"I", 190}, {"INT", 278}};
    info.create(screen, fields, 14, &lv_font_montserrat_14, FieldLayout::Table, CodeStyle::Narrow, false);
    createKeypad();
    const Switch switches[] = {{"Extra 10K RAM", "$1000-$37FF", &tec->expandedRam},
                               {"Slow clock", "0.9 MHz, not 1.8", &tec->slowClock}};
    menu.create(screen, loader, retro::kTec1Programs, "GO", switches, 2, setNote);

    // While another screen shows, the machine is paused and so is its panel.
    lv_timer_create([](lv_timer_t *) {
        if (lv_screen_active() == screen) {
            updateDisplay();
            updateShift();
        }
    }, 33, nullptr);
    lv_timer_create([](lv_timer_t *) {
        if (lv_screen_active() == screen) updateInfo();
    }, 100, nullptr);
}

void tec1_ui::setNote(const char *text) { snprintf(note, sizeof note, "%s", text); }
