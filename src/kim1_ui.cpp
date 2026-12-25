#include "kim1_ui.h"

#include <stdio.h>
#include <string.h>

#include <initializer_list>

#include "disassembler.h"
#include "emulator.h"
#include "panel.h"
#include "widgets.h"

using namespace panel;
using namespace widgets;
using retro::Kim1;

namespace {

Kim1 *kim;
lv_obj_t *screen;
LedDisplay leds;
InfoPanel info;
Menu menu;
char note[64] = "";

void updateDisplay() {
    float now[Kim1::kDigits][Kim1::kSegments];
    kim->readDisplay(now);
    for (int d = 0; d < Kim1::kDigits; d++)
        for (int s = 0; s < Kim1::kSegments; s++) leds.set(d, s, now[d][s]);
}

// The monitor's routines and variables, the display's ports, and the vectors
const retro::Symbol kSymbols[] = {
    {0x1C00, "SAVE"}, {0x1C22, "RESET"}, {0x1C4F, "START"}, {0x1E1E, "PRTPNT"}, {0x1E2F, "CRLF"},
    {0x1E3B, "PRTBYT"}, {0x1E5A, "GETCH"}, {0x1E9E, "OUTSP"}, {0x1EA0, "OUTCH"}, {0x1EFE, "AK"},
    {0x1F19, "SCAND"}, {0x1F1F, "SCANDS"}, {0x1F40, "KEYIN"}, {0x1F6A, "GETKEY"}, {0x00EF, "PCL"},
    {0x00F0, "PCH"}, {0x00F1, "PREG"}, {0x00F2, "SPUSER"}, {0x00F3, "ACC"}, {0x00F4, "YREG"},
    {0x00F5, "XREG"}, {0x00F9, "INH"}, {0x00FA, "POINTL"}, {0x00FB, "POINTH"}, {0x1740, "SAD"},
    {0x1741, "PADD"}, {0x1742, "SBD"}, {0x1743, "PBDD"}, {0x17FA, "NMIV"}, {0x17FC, "RSTV"}, {0x17FE, "IRQV"},
};
retro::CodeWindow code(retro::disassemble6502, [](uint16_t a) { return kim->peek(a); }, kSymbols, sizeof kSymbols / sizeof *kSymbols);

// Follows the monitor's address, or the program while it runs.
void updateCode(const Kim1::Registers &r) {
    if (!info.codeShown()) return;
    static uint16_t at = 0;
    if (kim->inMonitor()) at = kim->point();
    else if ((r.pc & 0x1FFF) < 0x1800) at = r.pc; // in a ROM routine, stay with its caller
    if (!kim->usesRom() && (at & 0x1FFF) >= 0x1800 && !kim->peek(at)) {
        // The built-in monitor's routines are not 6502 code: only name them.
        info.setNoCode(at, code.name(at & 0x1FFF), "6502");
    } else {
        code.follow(at, !kim->inMonitor() || at == r.pc);
        info.setCode(code);
    }
}

void updateInfo() {
    const Kim1::Registers r = kim->registers();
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
    updateCode(r);

    if (*kim->message()) info.setStatus(kim->message());
    else if (*note) info.setStatus(note);
    else if (!kim->inMonitor()) info.setStatus("Program running");
    else if (kim->usesRom()) info.setStatus("Monitor");
    else info.setStatus(kim->dataMode() ? "Monitor: keys set the data" : "Monitor: keys set the address");
    info.update();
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
    if (cap.code == Kim1::Go) info.showTtyOnOutput();
    if (cap.code == StopKey || cap.code == ResetKey) info.showTty(false);
    if (cap.code == StopKey) kim->stop();
    else if (cap.code == ResetKey) kim->reset();
    else kim->keyDown(cap.code);
}

void createKeypad() {
    constexpr int w = (kInner - 3 * kKeyGap) / 4, h = 57;
    constexpr int top = InfoPanel::codeBottom(FieldLayout::Row) + kKeyGap;
    for (int i = 0; i < 24; i++) {
        const KeyCap &cap = kKeyCaps[i];
        const uint32_t face = cap.code < 0x10                               ? kKeyFace
                              : cap.code == StopKey || cap.code == ResetKey ? kStopFace
                              : cap.code == SstSwitch                       ? kDim
                                                                            : kFunctionFace;
        lv_obj_t *key = makeButton(screen, kMargin + i % 4 * (w + kKeyGap), top + i / 4 * (h + kKeyGap), w, h,
                                   face, cap.code == SstSwitch ? &lv_font_montserrat_18 : &lv_font_montserrat_28,
                                   cap.text);
        // Fills the gaps, so that no tap falls between two keys.
        lv_obj_set_ext_click_area(key, kKeyGap / 2);
        for (lv_event_code_t code : {LV_EVENT_PRESSED, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST})
            lv_obj_add_event_cb(key, onKey, code, const_cast<KeyCap *>(&cap));
    }
}

} // namespace

void kim1_ui::create(lv_obj_t *on, Kim1 &machine, retro::TapeLoader &loader, void (*goHome)()) {
    kim = &machine;
    screen = on;
    createHeader(screen, "KIM-1", kim->usesRom() ? "original ROM" : "built-in monitor", goHome, menu);
    leds.create(screen, Kim1::kDigits, false);
    static const Field fields[] = {{"PC", 14}, {"A", 98}, {"X", 150}, {"Y", 202}, {"SP", 254}, {"FLAGS", 314}};
    info.create(screen, fields, 6, &lv_font_unscii_16, FieldLayout::Row, CodeStyle::Narrow, true);
    createKeypad();
    const Switch switches[] = {{"Extra 4K RAM", "$0400-$13FF", &kim->expandedRam}};
    menu.create(screen, loader, retro::kKim1Programs, "GO", switches, 1, [](const char *text) {
        setNote(text);
        info.showTty(false);
    });

    // While another screen shows, the machine is paused and so is its panel.
    lv_timer_create([](lv_timer_t *) {
        if (lv_screen_active() == screen) updateDisplay();
    }, 33, nullptr);
    lv_timer_create([](lv_timer_t *) {
        if (lv_screen_active() == screen) updateInfo();
    }, 100, nullptr);
}

void kim1_ui::ttyWrite(char c) { info.ttyWrite(c); }
void kim1_ui::setNote(const char *text) { snprintf(note, sizeof note, "%s", text); }
