#include "sdk86_ui.h"

#include <stdio.h>
#include <string.h>

#include "emulator.h"
#include "panel.h"
#include "widgets.h"

using namespace panel;
using namespace widgets;
using retro::Sdk86;

namespace {

Sdk86 *sdk;
lv_obj_t *screen;
LedDisplay leds;
InfoPanel info;
Menu menu;
char note[64] = "";

void updateDisplay() {
    for (int d = 0; d < Sdk86::kDigits; d++) {
        const uint8_t lit = sdk->digit(d);
        for (int s = 0; s < Sdk86::kSegments; s++) leds.set(d, s, lit >> s & 1);
    }
}

uint16_t codeSegment;
retro::CodeWindow code(retro::disassemble8086,
                       [](uint16_t a) { return sdk->codeByte(Sdk86::Address{codeSegment, a}.physical()); }, nullptr, 0,
                       2 * retro::kCodeBytes);

void updateCode() {
    if (!info.codeShown()) return;
    const Sdk86::Address at = sdk->codeAddress();
    codeSegment = at.segment;
    code.follow(at.offset, at.offset == sdk->registerValue(Sdk86::IP));
    info.setCode(code);
}

void updateInfo() {
    char text[8];
    for (uint8_t r = 0; r < Sdk86::kRegisters; r++) {
        snprintf(text, sizeof text, "%04X", sdk->registerValue(r));
        info.setField(r, text);
    }
    updateCode();
    if (*sdk->message()) info.setStatus(sdk->message());
    else if (*note) info.setStatus(note);
    else if (sdk->inMonitor()) info.setStatus(sdk->prompt());
    else info.setStatus(sdk->halted() ? "Halted, INTR returns to the monitor" : "Program running");
    info.update();
}

// --- Keypad ----------------------------------------------------------------

struct KeyCap {
    const char *text;
    const char *legend; // a command, and a register after ER or REG
    uint8_t code;
};
// In the SDK-86's own arrangement
constexpr int kColumns = 6, kRows = 4;
const KeyCap kKeyCaps[kRows * kColumns] = {
    {"SYSTM\nRESET", "", Sdk86::Reset},
    {"INTR", "", Sdk86::Intr},
    {"C", "/IP", 0xC}, {"D", "/FL", 0xD}, {"E", "", 0xE}, {"F", "", 0xF},
    {"+", "", Sdk86::Plus},
    {"-", "", Sdk86::Minus},
    {"8", "IW/CS", 0x8}, {"9", "OW/DS", 0x9}, {"A", "/SS", 0xA}, {"B", "/ES", 0xB},
    {":", "", Sdk86::Colon},
    {"REG", "", Sdk86::Reg},
    {"4", "IB/SP", 0x4}, {"5", "OB/BP", 0x5}, {"6", "MV/SI", 0x6}, {"7", "EW/DI", 0x7},
    {",", "", Sdk86::Comma},
    {".", "", Sdk86::Period},
    {"0", "EB/AX", 0x0}, {"1", "ER/BX", 0x1}, {"2", "GO/CX", 0x2}, {"3", "ST/DX", 0x3},
};

void onKey(lv_event_t *e) {
    const uint8_t code = static_cast<const KeyCap *>(lv_event_get_user_data(e))->code;
    note[0] = 0;
    if (code == Sdk86::Reset || code == Sdk86::Intr) info.showTty(false);
    if (code == Sdk86::Period) info.showTtyOnOutput();
    sdk->press(code);
}

void createKeypad() {
    constexpr int w = (kInner - (kColumns - 1) * kKeyGap) / kColumns, h = 87;
    constexpr int top = InfoPanel::codeBottom(FieldLayout::Table) + kKeyGap;
    for (int i = 0; i < kRows * kColumns; i++) {
        const KeyCap &cap = kKeyCaps[i];
        const bool digit = cap.code < 0x10, wired = cap.code == Sdk86::Reset || cap.code == Sdk86::Intr;
        lv_obj_t *key = makeButton(screen, kMargin + i % kColumns * (w + kKeyGap),
                                   top + i / kColumns * (h + kKeyGap), w, h,
                                   digit ? kKeyFace : wired ? kStopFace : kFunctionFace,
                                   strlen(cap.text) == 1 ? &lv_font_montserrat_28 : &lv_font_montserrat_14, cap.text);
        if (*cap.legend) {
            lv_obj_t *legend = makeLabel(key, 0, 0, &lv_font_montserrat_14, 0x6A6A5E, cap.legend);
            lv_obj_align(legend, LV_ALIGN_BOTTOM_MID, 0, -6);
        }
        lv_obj_set_ext_click_area(key, kKeyGap / 2);
        lv_obj_add_event_cb(key, onKey, LV_EVENT_PRESSED, const_cast<KeyCap *>(&cap));
    }
}

} // namespace

void sdk86_ui::create(lv_obj_t *on, Sdk86 &machine, retro::TapeLoader &loader, void (*goHome)()) {
    sdk = &machine;
    screen = on;
    createHeader(screen, "SDK-86", sdk->usesRom() ? "original ROM" : "built-in monitor", goHome, menu);
    leds.create(screen, Sdk86::kDigits, true);
    static const Field fields[] = {{"AX", 14}, {"BX", 102}, {"CX", 190}, {"DX", 278}, {"SP", 366},
                                   {"BP", 14}, {"SI", 102}, {"DI", 190}, {"CS", 278}, {"DS", 366},
                                   {"SS", 14}, {"ES", 102}, {"IP", 190}, {"FL", 278}};
    info.create(screen, fields, Sdk86::kRegisters, &lv_font_montserrat_14, FieldLayout::Table, CodeStyle::Wide, true);
    createKeypad();
    const Switch switches[] = {{"Extra 2K RAM", "$0800-$0FFF", &sdk->expandedRam},
                               {"5 MHz clock", "Instead of 2.5 MHz", &sdk->fastClock}};
    menu.create(screen, loader, retro::kSdk86Programs, "2 (GO) and .", switches, 2, [](const char *text) {
        setNote(text);
        info.showTty(false);
    });

    lv_timer_create([](lv_timer_t *) {
        if (lv_screen_active() == screen) updateDisplay();
    }, 33, nullptr);
    lv_timer_create([](lv_timer_t *) {
        if (lv_screen_active() == screen) updateInfo();
    }, 100, nullptr);
}

void sdk86_ui::ttyWrite(char c) { info.ttyWrite(c); }
void sdk86_ui::setNote(const char *text) { snprintf(note, sizeof note, "%s", text); }
