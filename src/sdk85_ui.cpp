#include "sdk85_ui.h"

#include <stdio.h>
#include <string.h>

#include "emulator.h"
#include "panel.h"
#include "widgets.h"

using namespace panel;
using namespace widgets;
using retro::I8085;
using retro::Sdk85;

namespace {

Sdk85 *sdk;
lv_obj_t *screen, *sodLight;
LedDisplay leds;
InfoPanel info;
Menu menu;
char note[64] = "";

void updateDisplay() {
    for (int d = 0; d < Sdk85::kDigits; d++) {
        const uint8_t lit = sdk->digit(d);
        for (int s = 0; s < Sdk85::kSegments; s++) leds.set(d, s, lit >> s & 1);
    }
    static bool shown = false;
    if (sdk->sod() == shown) return;
    shown = sdk->sod();
    lv_obj_set_style_bg_color(sodLight, lv_color_hex(shown ? 0xFF3B1C : 0x34100D), 0);
}

// The monitor's routines, by the names in the manual
const retro::Symbol kSymbols[] = {
    {0x01D7, "CLEAR"}, {0x026C, "HXDSP"}, {0x02B7, "OUTPT"}, {0x02E7, "RDKBD"}, {0x0363, "UPDAD"},
    {0x036E, "UPDDT"}, {0x0384, "DSPTB"}, {0x05EB, "CROUT"}, {0x05F1, "DELAY"}, {0x06C7, "NMOUT"},
    {0x07FA, "CO"}, {0x07FD, "CI"},
};
retro::CodeWindow code(retro::disassemble8085, [](uint16_t a) { return sdk->peek(a); }, kSymbols,
                       sizeof kSymbols / sizeof *kSymbols);

void updateCode(uint16_t pc) {
    if (!info.codeShown()) return;
    const uint16_t at = sdk->codeAddress();
    if (!Sdk85::hasCode(at)) {
        info.setNoCode(at, code.name(at), "8085");
        return;
    }
    code.follow(at, !sdk->inMonitor() || at == pc);
    info.setCode(code);
}

void updateInfo() {
    const Sdk85::Registers r = sdk->registers();
    char text[16];
    const uint16_t words[] = {r.pc, r.bc, r.de, r.hl, r.sp};
    static const int fieldOf[] = {0, 2, 3, 4, 5};
    for (int i = 0; i < 5; i++) {
        snprintf(text, sizeof text, "%04X", words[i]);
        info.setField(fieldOf[i], text);
    }
    snprintf(text, sizeof text, "%02X", r.a);
    info.setField(1, text);
    static const struct {
        uint8_t flag;
        char name;
    } flags[] = {{I8085::S, 'S'}, {I8085::Z, 'Z'}, {I8085::AC, 'A'}, {I8085::P, 'P'}, {I8085::CY, 'C'}};
    int n = 0;
    for (const auto &f : flags)
        if (r.flags & f.flag) text[n++] = f.name;
    text[n] = 0;
    info.setField(6, n ? text : "-");
    updateCode(r.pc);

    if (*sdk->message()) info.setStatus(sdk->message());
    else if (*note) info.setStatus(note);
    else if (sdk->inMonitor()) info.setStatus(sdk->prompt());
    else info.setStatus(sdk->halted() ? "Halted, waiting for an interrupt" : "Program running");
    info.update();
}

// --- Keypad ----------------------------------------------------------------

struct KeyCap {
    const char *text;
    const char *legend; // the register it picks after EXAM REG
    uint8_t code;
};
// In the SDK-85's own arrangement
constexpr int kColumns = 6, kRows = 4;
const KeyCap kKeyCaps[kRows * kColumns] = {
    {"RESET", "", Sdk85::Reset},
    {"VECT\nINTR", "", Sdk85::VectIntr},
    {"C", "", 0xC}, {"D", "", 0xD}, {"E", "", 0xE}, {"F", "", 0xF},
    {"SINGLE\nSTEP", "", Sdk85::SingleStep},
    {"GO", "", Sdk85::Go},
    {"8", "H", 0x8}, {"9", "L", 0x9}, {"A", "", 0xA}, {"B", "", 0xB},
    {"SUBST\nMEM", "", Sdk85::SubstMem},
    {"EXAM\nREG", "", Sdk85::ExamReg},
    {"4", "SPH", 0x4}, {"5", "SPL", 0x5}, {"6", "PCH", 0x6}, {"7", "PCL", 0x7},
    {"NEXT\n,", "", Sdk85::Next},
    {"EXEC\n.", "", Sdk85::Exec},
    {"0", "", 0x0}, {"1", "", 0x1}, {"2", "", 0x2}, {"3", "I", 0x3},
};

void onKey(lv_event_t *e) {
    const uint8_t code = static_cast<const KeyCap *>(lv_event_get_user_data(e))->code;
    note[0] = 0;
    if (code == Sdk85::Reset) info.showTty(false);
    if (code == Sdk85::Exec) info.showTtyOnOutput();
    sdk->press(code);
}

void createKeypad() {
    constexpr int w = (kInner - (kColumns - 1) * kKeyGap) / kColumns, h = 89;
    constexpr int top = InfoPanel::codeBottom(FieldLayout::Row) + kKeyGap;
    for (int i = 0; i < kRows * kColumns; i++) {
        const KeyCap &cap = kKeyCaps[i];
        const bool digit = cap.code < 0x10, wired = cap.code == Sdk85::Reset || cap.code == Sdk85::VectIntr;
        lv_obj_t *key = makeButton(screen, kMargin + i % kColumns * (w + kKeyGap),
                                   top + i / kColumns * (h + kKeyGap), w, h,
                                   digit ? kKeyFace : wired ? kStopFace : kFunctionFace,
                                   digit ? &lv_font_montserrat_28 : &lv_font_montserrat_14, cap.text);
        if (*cap.legend) {
            lv_obj_t *legend = makeLabel(key, 0, 0, &lv_font_montserrat_14, 0x6A6A5E, cap.legend);
            lv_obj_align(legend, LV_ALIGN_BOTTOM_MID, 0, -6);
        }
        lv_obj_set_ext_click_area(key, kKeyGap / 2);
        lv_obj_add_event_cb(key, onKey, LV_EVENT_PRESSED, const_cast<KeyCap *>(&cap));
    }
}

} // namespace

void sdk85_ui::create(lv_obj_t *on, Sdk85 &machine, retro::TapeLoader &loader, void (*goHome)()) {
    sdk = &machine;
    screen = on;
    createHeader(screen, "SDK-85", "SOD", goHome, menu);
    sodLight = makeBox(screen, 176, 19, 12, 12, 0x34100D, LV_RADIUS_CIRCLE);
    leds.create(screen, Sdk85::kDigits, true);
    static const Field fields[] = {{"PC", 14},  {"A", 78},   {"BC", 116},   {"DE", 178},
                                   {"HL", 240}, {"SP", 302}, {"FLAGS", 370}};
    info.create(screen, fields, 7, &lv_font_montserrat_18, FieldLayout::Row, CodeStyle::Narrow, true);
    createKeypad();
    const Switch switches[] = {{"Extra 256 bytes RAM", "$2800-$28FF", &sdk->expandedRam},
                               {"SID input", "Read by the RIM instruction", &sdk->sid}};
    menu.create(screen, loader, retro::kSdk85Programs, "GO, EXEC", switches, 2, [](const char *text) {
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

void sdk85_ui::ttyWrite(char c) { info.ttyWrite(c); }
void sdk85_ui::setNote(const char *text) { snprintf(note, sizeof note, "%s", text); }
