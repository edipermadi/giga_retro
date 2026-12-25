// The parts that the emulators' front panels share, on a 480x800 screen: LED
// digits, an information panel with a teletype, and a menu.
#pragma once
#include <lvgl.h>
#include <stdint.h>

#include "disassembler.h"
#include "programs.h"
#include "tape.h"

namespace panel {

constexpr int kMargin = 12, kInner = 480 - 2 * kMargin;
constexpr int kKeyGap = 8;
constexpr uint32_t kKeyFace = 0xE9E4D4, kFunctionFace = 0xC9C09C, kStopFace = 0xD9826B;

// The machine's name, a remark, and the Home and Menu buttons.
class Menu;
void createHeader(lv_obj_t *screen, const char *name, const char *remark, void (*goHome)(), Menu &menu);

// Six or eight seven-segment digits, with a space after the first four.
class LedDisplay {
public:
    static constexpr int kMaxDigits = 8, kSegments = 8; // a-g and the point

    void create(lv_obj_t *screen, int digits, bool points, bool grouped = true);
    // Brightness from 0 to 1. Small changes are ignored, because a program's
    // scan and the screen updates aren't in step.
    void set(int digit, int segment, float level);

private:
    lv_obj_t *_segments[kMaxDigits][kSegments] = {};
    float _shown[kMaxDigits][kSegments] = {};
    lv_image_dsc_t _images[kSegments] = {};
    lv_point_t _offsets[kSegments] = {};

    void drawMasks(float scale);
    void draw(int digit, int segment, float level);
};

struct Field {
    const char *name;
    int x;
};

// Fields either have their names above, in one row, or to the left, in rows of
// five or, for 32-bit registers, four, with one more next to the status line.
enum class FieldLayout : uint8_t { Row, Table, LongTable };

// The 8086's and the ARM's code needs a narrower font, in columns.
enum class CodeStyle : uint8_t { Narrow, Wide, Halfwords };

// Registers and a status line, and below them a disassembly, which takes turns
// with the teletype if there is one.
class InfoPanel {
public:
    static constexpr int kMaxFields = 17, kTableColumns = 5, kLongColumns = 4, kLongRows = 4;

    // Where the panels end
    static constexpr int codeBottom(FieldLayout layout) {
        return layout == FieldLayout::LongTable ? 427 : layout == FieldLayout::Table ? 408 : 400;
    }

    void create(lv_obj_t *screen, const Field *fields, int count, const lv_font_t *valueFont, FieldLayout layout,
                CodeStyle style, bool teletype);
    void setField(int i, const char *text);
    void setStatus(const char *text);

    static constexpr int kCodeLines = retro::CodeWindow::kLines;
    bool codeShown() const { return !_ttyShown; }
    void setCode(const retro::CodeWindow &code); // with the current line marked
    // Instead, where a built-in monitor has no code to show
    void setNoCode(uint16_t at, const char *name, const char *cpu);

    void ttyWrite(char c); // shows up at the next update()
    void update();
    void showTty(bool on);
    // Switches to the teletype when a program next prints something.
    void showTtyOnOutput() { _switchOnOutput = true; }

private:
    static constexpr int kRows = 5, kColumns = 27;

    lv_obj_t *_code, *_tty;
    static constexpr int kCodeColumns = 4; // the mark, address, bytes and text
    lv_obj_t *_codeLines[kCodeLines] = {}, *_codeColumns[kCodeLines][kCodeColumns] = {};
    lv_obj_t *_values[kMaxFields], *_status, *_ttyLabel;
    char _text[kRows][kColumns + 1] = {};
    int _column = 0;
    bool _changed = false, _switchOnOutput = true, _ttyShown = false;

    void newLine();
    void setCodeLine(int i, const char *text, bool current);
};

struct Switch {
    const char *name;
    const char *detail;
    bool *value;
};

// Loads example programs and sets switches. Create it last, to cover the rest.
class Menu {
public:
    // done is called with what to tell the user after loading a program; hint
    // says how to run it.
    void create(lv_obj_t *screen, retro::TapeLoader &loader, const retro::ProgramList &programs, const char *hint,
                const Switch *switches, int switchCount, void (*done)(const char *note));
    void setVisible(bool on) { lv_obj_set_hidden(_shade, !on); }

private:
    lv_obj_t *_shade;
    retro::TapeLoader *_loader;
    const char *_hint;
    void (*_done)(const char *);

    void load(const retro::Program &program);
};

} // namespace panel
