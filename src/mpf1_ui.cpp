#include "mpf1_ui.h"

#include <stdio.h>
#include <string.h>

#include <initializer_list>

#include "emulator.h"
#include "panel.h"
#include "widgets.h"

using namespace panel;
using namespace widgets;
using retro::Mpf1;

namespace {

Mpf1 *mpf;
lv_obj_t *screen;
LedDisplay leds;
InfoPanel info;
Menu menu;
char note[64] = "";

void updateDisplay() {
    float now[Mpf1::kDigits][Mpf1::kSegments];
    mpf->readDisplay(now);
    for (int d = 0; d < Mpf1::kDigits; d++)
        for (int s = 0; s < Mpf1::kSegments; s++) leds.set(d, s, now[d][s]);
}

// The monitor's routines, by the names in the manual
const retro::Symbol kSymbols[] = {
    {0x05DE, "TONE1K"}, {0x05E2, "TONE2K"}, {0x05E4, "TONE"}, {0x05F6, "RAMCHK"},
    {0x05FE, "SCAN"}, {0x0624, "SCAN1"}, {0x0678, "HEX7SG"}, {0x0689, "HEX7"},
};
retro::CodeWindow code(retro::disassembleZ80, [](uint16_t a) { return mpf->codeByte(a); }, kSymbols,
                       sizeof kSymbols / sizeof *kSymbols);

void updateCode(uint16_t pc) {
    const uint16_t at = mpf->codeAddress();
    if (!mpf->hasCode(at)) {
        info.setNoCode(at, code.name(at), "Z80");
        return;
    }
    code.follow(at, !mpf->inMonitor() || at == pc);
    info.setCode(code);
}

void updateInfo() {
    const Mpf1::Registers r = mpf->registers();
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
    info.setStatus(*note ? note : mpf->status());
    updateCode(r.pc);
}

// --- Keypad ----------------------------------------------------------------

struct KeyCap {
    const char *text;
    const char *legend; // the register after REG
    uint8_t code;
};
// The original has four long rows; these are its keys in a shape for this screen.
constexpr int kColumns = 6, kRows = 6;
const KeyCap kKeyCaps[kRows * kColumns] = {
    {"RS", "", Mpf1::Reset}, {"MONI", "", Mpf1::Moni}, {"INTR", "", Mpf1::Intr},
    {"USER\nKEY", "", Mpf1::User}, {"TAPE\nWR", "", Mpf1::TapeWrite}, {"TAPE\nRD", "", Mpf1::TapeRead},
    {"ADDR", "", Mpf1::Addr}, {"DATA", "", Mpf1::Data}, {"PC", "", Mpf1::Pc},
    {"REG", "", Mpf1::Reg}, {"INS", "", Mpf1::Insert}, {"DEL", "", Mpf1::Delete},
    {"SBR", "", Mpf1::SetBreak}, {"CBR", "", Mpf1::ClearBreak},
    {"C", "SZ.H", 0xC}, {"D", ".PNC", 0xD}, {"E", "SZ.H'", 0xE}, {"F", ".PNC'", 0xF},
    {"MOVE", "", Mpf1::Move}, {"RELA", "", Mpf1::Rela},
    {"8", "IX", 0x8}, {"9", "IY", 0x9}, {"A", "SP", 0xA}, {"B", "I.IF", 0xB},
    {"STEP", "", Mpf1::Step}, {"GO", "", Mpf1::Go},
    {"4", "AF'", 0x4}, {"5", "BC'", 0x5}, {"6", "DE'", 0x6}, {"7", "HL'", 0x7},
    {"-", "", Mpf1::Minus}, {"+", "", Mpf1::Plus},
    {"0", "AF", 0x0}, {"1", "BC", 0x1}, {"2", "DE", 0x2}, {"3", "HL", 0x3},
};

void onKey(lv_event_t *e) {
    const uint8_t code = static_cast<const KeyCap *>(lv_event_get_user_data(e))->code;
    if (lv_event_get_code(e) == LV_EVENT_PRESSED) {
        note[0] = 0;
        mpf->keyDown(code);
    } else { // released, or the finger slid off
        mpf->keyUp(code);
    }
}

void createKeypad() {
    constexpr int w = (kInner - (kColumns - 1) * kKeyGap) / kColumns, h = 55;
    constexpr int top = InfoPanel::codeBottom(FieldLayout::Table) + kKeyGap;
    for (int i = 0; i < kRows * kColumns; i++) {
        const KeyCap &cap = kKeyCaps[i];
        const uint32_t face = cap.code < 0x10 ? kKeyFace : cap.code >= Mpf1::Intr ? kStopFace : kFunctionFace;
        lv_obj_t *key = makeButton(screen, kMargin + i % kColumns * (w + kKeyGap),
                                   top + i / kColumns * (h + kKeyGap), w, h, face,
                                   strlen(cap.text) == 1 ? &lv_font_montserrat_28 : &lv_font_montserrat_14, cap.text);
        if (*cap.legend) {
            lv_obj_align(lv_obj_get_child(key, 0), LV_ALIGN_CENTER, 0, -8);
            lv_obj_t *legend = makeLabel(key, 0, 0, &lv_font_montserrat_14, 0x6A6A5E, cap.legend);
            lv_obj_align(legend, LV_ALIGN_BOTTOM_MID, 0, -2);
        }
        lv_obj_set_ext_click_area(key, kKeyGap / 2);
        for (lv_event_code_t code : {LV_EVENT_PRESSED, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST})
            lv_obj_add_event_cb(key, onKey, code, const_cast<KeyCap *>(&cap));
    }
}

} // namespace

void mpf1_ui::create(lv_obj_t *on, Mpf1 &machine, retro::TapeLoader &loader, void (*goHome)()) {
    mpf = &machine;
    screen = on;
    createHeader(screen, "MPF-1", mpf->usesRom() ? "original ROM" : "built-in monitor", goHome, menu);
    leds.create(screen, Mpf1::kDigits, true);
    static const Field fields[] = {{"AF", 14}, {"BC", 102}, {"DE", 190}, {"HL", 278}, {"IX", 366},
                                   {"AF'", 14}, {"BC'", 102}, {"DE'", 190}, {"HL'", 278}, {"IY", 366},
                                   {"PC", 14}, {"SP", 102}, {"I", 190}, {"INT", 278}};
    info.create(screen, fields, 14, &lv_font_montserrat_14, FieldLayout::Table, CodeStyle::Narrow, false);
    createKeypad();
    const Switch switches[] = {{"Extra 2K RAM", "$2000-$27FF", &mpf->expandedRam}};
    menu.create(screen, loader, retro::kMpf1Programs, "PC and GO", switches, 1, setNote);

    // While another screen shows, the machine is paused and so is its panel.
    lv_timer_create([](lv_timer_t *) {
        if (lv_screen_active() == screen) updateDisplay();
    }, 33, nullptr);
    lv_timer_create([](lv_timer_t *) {
        if (lv_screen_active() == screen) updateInfo();
    }, 100, nullptr);
}

void mpf1_ui::setNote(const char *text) { snprintf(note, sizeof note, "%s", text); }
