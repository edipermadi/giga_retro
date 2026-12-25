#include "armtrainer_ui.h"

#include <stdio.h>
#include <string.h>

#include "emulator.h"
#include "panel.h"
#include "widgets.h"

using namespace panel;
using namespace widgets;
using retro::ArmTrainer;

namespace {

ArmTrainer *trainer;
lv_obj_t *screen;
LedDisplay leds;
InfoPanel info;
Menu menu;
char note[64] = "";

void updateDisplay() {
    for (int d = 0; d < ArmTrainer::kDigits; d++) {
        const uint8_t lit = trainer->digit(d);
        for (int s = 0; s < ArmTrainer::kSegments; s++) leds.set(d, s, lit >> s & 1);
    }
}

retro::CodeWindow code(retro::disassembleThumb, [](uint16_t a) { return trainer->peek(a); }, nullptr, 0,
                       retro::CodeWindow::kHalfwords);

void updateInfo() {
    char text[12];
    for (int r = 0; r < ArmTrainer::kRegisters; r++) {
        snprintf(text, sizeof text, "%08lX", static_cast<unsigned long>(trainer->registerValue(r)));
        info.setField(r, text);
    }
    for (int i = 0; i < 5; i++) text[i] = trainer->apsr() >> (31 - i) & 1 ? "NZCVQ"[i] : '-';
    text[5] = 0;
    info.setField(ArmTrainer::kRegisters, text);
    if (info.codeShown()) {
        const uint16_t at = trainer->codeAddress();
        code.follow(at, at == trainer->registerValue(15));
        info.setCode(code);
    }
    if (*note) info.setStatus(note);
    else info.setStatus(trainer->inMonitor() ? trainer->status() : "Program running");
    info.update();
}

// --- Keypad ----------------------------------------------------------------

struct KeyCap {
    const char *text;
    const char *legend; // a register, after REG
    uint8_t code;
};
constexpr int kColumns = 6, kRows = 4;
const KeyCap kKeyCaps[kRows * kColumns] = {
    {"RESET", "", ArmTrainer::Reset},
    {"STOP", "", ArmTrainer::Stop},
    {"C", "R12", 0xC}, {"D", "SP", 0xD}, {"E", "LR", 0xE}, {"F", "PC", 0xF},
    {"MEM", "", ArmTrainer::Mem},
    {"REG", "", ArmTrainer::Reg},
    {"8", "", 0x8}, {"9", "", 0x9}, {"A", "R10", 0xA}, {"B", "R11", 0xB},
    {"STEP", "", ArmTrainer::Step},
    {"GO", "", ArmTrainer::Go},
    {"4", "", 0x4}, {"5", "", 0x5}, {"6", "", 0x6}, {"7", "", 0x7},
    {"-", "", ArmTrainer::Minus},
    {"+", "", ArmTrainer::Plus},
    {"0", "", 0x0}, {"1", "", 0x1}, {"2", "", 0x2}, {"3", "", 0x3},
};

void onKey(lv_event_t *e) {
    const uint8_t code = static_cast<const KeyCap *>(lv_event_get_user_data(e))->code;
    note[0] = 0;
    if (code == ArmTrainer::Reset || code == ArmTrainer::Stop) info.showTty(false);
    if (code == ArmTrainer::Go && trainer->inMonitor()) info.showTtyOnOutput();
    trainer->press(code);
}

void createKeypad() {
    constexpr int w = (kInner - (kColumns - 1) * kKeyGap) / kColumns, h = 82;
    constexpr int top = InfoPanel::codeBottom(FieldLayout::LongTable) + kKeyGap;
    for (int i = 0; i < kRows * kColumns; i++) {
        const KeyCap &cap = kKeyCaps[i];
        const bool digit = cap.code < 0x10, wired = cap.code == ArmTrainer::Reset || cap.code == ArmTrainer::Stop;
        lv_obj_t *key = makeButton(screen, kMargin + i % kColumns * (w + kKeyGap),
                                   top + i / kColumns * (h + kKeyGap), w, h,
                                   digit ? kKeyFace : wired ? kStopFace : kFunctionFace,
                                   strlen(cap.text) == 1 ? &lv_font_montserrat_28 : &lv_font_montserrat_14, cap.text);
        if (*cap.legend) {
            lv_obj_t *legend = makeLabel(key, 0, 0, &lv_font_montserrat_14, 0x6A6A5E, cap.legend);
            lv_obj_align(legend, LV_ALIGN_BOTTOM_MID, 0, -5);
        }
        lv_obj_set_ext_click_area(key, kKeyGap / 2);
        lv_obj_add_event_cb(key, onKey, LV_EVENT_PRESSED, const_cast<KeyCap *>(&cap));
    }
}

} // namespace

void armtrainer_ui::create(lv_obj_t *on, ArmTrainer &machine, retro::TapeLoader &loader, void (*goHome)()) {
    trainer = &machine;
    screen = on;
    createHeader(screen, "ARM Trainer", "M3", goHome, menu);
    leds.create(screen, ArmTrainer::kDigits, true);
    static const Field fields[] = {{"R0", 10},  {"R1", 120},  {"R2", 230},  {"R3", 340}, {"R4", 10},  {"R5", 120},
                                   {"R6", 230}, {"R7", 340},  {"R8", 10},   {"R9", 120}, {"R10", 230}, {"R11", 340},
                                   {"R12", 10}, {"SP", 120},  {"LR", 230},  {"PC", 340}, {"", 370}};
    info.create(screen, fields, ArmTrainer::kRegisters + 1, &lv_font_montserrat_14, FieldLayout::LongTable,
                CodeStyle::Halfwords, true);
    createKeypad();
    const Switch switches[] = {{"2 MHz clock", "Instead of 1 MHz", &trainer->fastClock}};
    menu.create(screen, loader, retro::kArmTrainerPrograms, "GO", switches, 1, [](const char *text) {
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

void armtrainer_ui::ttyWrite(char c) { info.ttyWrite(c); }
void armtrainer_ui::setNote(const char *text) { snprintf(note, sizeof note, "%s", text); }
