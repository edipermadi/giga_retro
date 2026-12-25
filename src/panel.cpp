#include "panel.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <initializer_list>

#include "emulator.h"
#include "widgets.h"

using namespace panel;
using namespace widgets;

static_assert(kInner + 2 * kMargin == kScreenWidth, "laid out for this screen");

namespace {

constexpr uint32_t kLens = 0x1A0605, kSegmentOff = 0x34100D, kSegmentOn = 0xFF3B1C;

// Labels redraw whenever they are set, so only set them on a change.
void setText(lv_obj_t *label, const char *text) {
    if (strcmp(lv_label_get_text(label), text) != 0) lv_label_set_text(label, text);
}

// The sizes of a large digit. Eight digits are drawn smaller.
constexpr float kDigitW = 44, kDigitH = 90, kThick = 9, kSlant = 0.1f;
constexpr float kDigitPitch = 68, kGroupGap = 26, kEightScale = 0.76f;

struct Point {
    float x, y;
};

// The hexagon of a segment (a-g), slanted, or an octagon for the point. The
// digit's top left is (0, 0). Returns the number of corners.
constexpr int kMaxCorners = 8;
int segmentShape(int s, Point out[kMaxCorners]) {
    const float half = kThick / 2, gap = 1.2f;
    if (s == 7) {
        const float far = half, near = half * 0.414f, x = kDigitW + 13, y = kDigitH;
        const Point corners[8] = {{far, near},   {near, far},   {-near, far},  {-far, near},
                                  {-far, -near}, {-near, -far}, {near, -far}, {far, -near}};
        for (int i = 0; i < 8; i++) out[i] = {x + corners[i].x, y + corners[i].y};
        return 8;
    }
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
    return 6;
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

} // namespace

// --- Header ----------------------------------------------------------------

void panel::createHeader(lv_obj_t *screen, const char *name, const char *remark, void (*goHome)(), Menu &menu) {
    lv_obj_t *title = makeLabel(screen, kMargin + 2, 8, &lv_font_montserrat_28, kText, name);
    lv_obj_t *l = makeLabel(screen, 0, 0, &lv_font_montserrat_14, kDim, remark);
    lv_obj_align_to(l, title, LV_ALIGN_OUT_RIGHT_BOTTOM, 14, -5);
    lv_obj_t *home = makeButton(screen, kScreenWidth - kMargin - 200, 5, 96, 38, kButtonFace, &lv_font_montserrat_18, "Home");
    lv_obj_add_event_cb(home, [](lv_event_t *e) { reinterpret_cast<void (*)()>(lv_event_get_user_data(e))(); },
                        LV_EVENT_CLICKED, reinterpret_cast<void *>(goHome));
    lv_obj_t *open = makeButton(screen, kScreenWidth - kMargin - 96, 5, 96, 38, kButtonFace, &lv_font_montserrat_18, "Menu");
    lv_obj_add_event_cb(open, [](lv_event_t *e) { static_cast<Menu *>(lv_event_get_user_data(e))->setVisible(true); },
                        LV_EVENT_CLICKED, &menu);
}

// --- LED display -----------------------------------------------------------

// Each segment is an antialiased mask, drawn once and tinted by its brightness,
// so that changing one redraws only its own few pixels.
void LedDisplay::drawMasks(float scale) {
    for (int s = 0; s < kSegments; s++) {
        Point shape[kMaxCorners];
        const int corners = segmentShape(s, shape);
        for (Point &p : shape) p = {p.x * scale, p.y * scale};
        float x1 = shape[0].x, x2 = x1, y1 = shape[0].y, y2 = y1;
        for (int i = 0; i < corners; i++) {
            const Point &p = shape[i];
            x1 = fminf(x1, p.x), x2 = fmaxf(x2, p.x);
            y1 = fminf(y1, p.y), y2 = fmaxf(y2, p.y);
        }
        const int left = int(floorf(x1)), top = int(floorf(y1));
        const int w = int(ceilf(x2)) - left, h = int(ceilf(y2)) - top;
        _offsets[s] = {left, top};
        const size_t size = size_t(w) * h;
        auto *mask = static_cast<uint8_t *>(lv_malloc(size)); // kept for good
        LV_ASSERT_MALLOC(mask);
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                int covered = 0; // of 4x4 sample points
                for (int i = 0; i < 16; i++)
                    covered += inside(shape, corners, left + x + (i % 4 + 0.5f) / 4, top + y + (i / 4 + 0.5f) / 4);
                mask[y * w + x] = uint8_t(covered * 255 / 16);
            }
        }
        lv_image_dsc_t &d = _images[s];
        d.header.magic = LV_IMAGE_HEADER_MAGIC;
        d.header.cf = LV_COLOR_FORMAT_A8;
        d.header.w = w;
        d.header.h = h;
        d.header.stride = w;
        d.data = mask;
        d.data_size = size;
    }
}

void LedDisplay::create(lv_obj_t *screen, int digits, bool points, bool grouped) {
    LV_ASSERT(digits <= kMaxDigits);
    const float scale = digits > 6 ? kEightScale : 1;
    drawMasks(scale);
    lv_obj_t *lens = makeBox(screen, kMargin, 50, kInner, 134, kLens, 10);
    lv_obj_set_style_border_width(lens, 2, 0);
    lv_obj_set_style_border_color(lens, lv_color_hex(0x000000), 0);
    const int pitch = int(kDigitPitch * scale), gap = grouped ? int(kGroupGap * scale) : 0;
    const int width = (digits - 1) * pitch + gap + int((kDigitW + kDigitH * kSlant) * scale);
    const int top = 20 + int(kDigitH * (1 - scale) / 2);
    for (int d = 0; d < digits; d++) {
        const int x = (kInner - width) / 2 + d * pitch + (d >= 4 ? gap : 0);
        for (int s = 0; s < (points ? kSegments : kSegments - 1); s++) {
            lv_obj_t *o = _segments[d][s] = lv_image_create(lens);
            lv_image_set_src(o, &_images[s]);
            lv_obj_set_pos(o, x + _offsets[s].x, top + _offsets[s].y);
            lv_obj_set_style_image_recolor_opa(o, LV_OPA_COVER, 0);
            draw(d, s, 0);
        }
    }
}

void LedDisplay::draw(int d, int s, float level) {
    _shown[d][s] = level;
    lv_obj_set_style_image_recolor(
        _segments[d][s],
        lv_color_mix(lv_color_hex(kSegmentOn), lv_color_hex(kSegmentOff), uint8_t(level * 255)), 0);
}

void LedDisplay::set(int d, int s, float level) {
    const float was = _shown[d][s];
    if (level == was) return;
    if (level == 0 || was == 0 || fabsf(level - was) > 0.15f) draw(d, s, level);
}

// --- Information panel -----------------------------------------------------

void InfoPanel::create(lv_obj_t *screen, const Field *fields, int count, const lv_font_t *valueFont,
                       FieldLayout layout, CodeStyle style, bool teletype) {
    LV_ASSERT(count <= kMaxFields);
    constexpr int top = 194, codeHeight = 114;
    const int codeTop = codeBottom(layout) - codeHeight;
    lv_obj_t *registers = makeBox(screen, kMargin, top, kInner, codeTop - 8 - top, kPanel, 8);
    const bool table = layout != FieldLayout::Row, isLong = layout == FieldLayout::LongTable;
    const int columns = isLong ? kLongColumns : kTableColumns;
    for (int i = 0; i < count; i++) {
        const int x = fields[i].x, y = 8 + (table ? i / columns * 19 : 0) + (isLong && i >= kLongColumns * kLongRows ? 5 : 0);
        makeLabel(registers, x, y, &lv_font_montserrat_14, kDim, fields[i].name);
        _values[i] = makeLabel(registers, x + (table ? 30 : 0), y + (table ? 0 : 20), valueFont, kText, "");
    }
    _status = makeLabel(registers, 14, isLong ? 86 : table ? 67 : 56, &lv_font_montserrat_18, kAccent, "");
    lv_obj_set_width(_status, kInner - 28 - (count > kLongColumns * kLongRows ? 60 : 0));
    lv_label_set_long_mode(_status, LV_LABEL_LONG_DOT);

    _code = makeBox(screen, kMargin, codeTop, kInner, codeHeight, kPanel, 8);
    for (int i = 0; i < kCodeLines; i++) {
        const int y = 10 + i * 19;
        if (style == CodeStyle::Narrow) {
            _codeLines[i] = makeLabel(_code, 6, y, &lv_font_unscii_16, kText, "");
            continue;
        }
        const int columns[kCodeColumns] = {8, 24, 74, style == CodeStyle::Wide ? 206 : 164};
        for (int c = 0; c < kCodeColumns; c++)
            _codeColumns[i][c] = makeLabel(_code, columns[c], y, &lv_font_montserrat_14, kText, "");
    }
    _tty = makeBox(screen, kMargin, codeTop, kInner, codeHeight, kPanel, 8);
    _ttyLabel = makeLabel(_tty, 12, 10, &lv_font_unscii_16, kText, "");
    lv_obj_set_style_text_line_space(_ttyLabel, 3, 0);
    for (lv_obj_t *box : {_code, _tty}) {
        lv_obj_set_clickable(box, teletype);
        lv_obj_add_event_cb(box,
                            [](lv_event_t *e) {
                                auto *self = static_cast<InfoPanel *>(lv_event_get_user_data(e));
                                self->showTty(!self->_ttyShown);
                            },
                            LV_EVENT_CLICKED, this);
    }
    showTty(false);
}

void InfoPanel::setField(int i, const char *text) { setText(_values[i], text); }
void InfoPanel::setStatus(const char *text) { setText(_status, text); }

void InfoPanel::showTty(bool on) {
    _ttyShown = on;
    lv_obj_set_hidden(_code, on);
    lv_obj_set_hidden(_tty, !on);
}

static void setMarked(lv_obj_t *label, const char *text, bool marked) {
    setText(label, text);
    const lv_color_t color = lv_color_hex(marked ? kAccent : kText);
    if (!lv_color_eq(lv_obj_get_style_text_color(label, LV_PART_MAIN), color))
        lv_obj_set_style_text_color(label, color, 0);
}

void InfoPanel::setCode(const retro::CodeWindow &code) {
    for (int i = 0; i < kCodeLines; i++) {
        const bool current = i == code.current();
        if (_codeColumns[i][0]) {
            const char *line = code.line(i);
            char address[5] = "", bytes[2 * retro::kCodeBytes + 1] = "";
            snprintf(address, sizeof address, "%.4s", line);
            snprintf(bytes, sizeof bytes, "%.*s", code.textColumn() - 6, line + 5);
            const char *const columns[kCodeColumns] = {current ? ">" : "", address, bytes, line + code.textColumn()};
            for (int c = 0; c < kCodeColumns; c++) setMarked(_codeColumns[i][c], columns[c], current);
            continue;
        }
        char text[32];
        snprintf(text, sizeof text, "%c%.30s", current ? '>' : ' ', code.line(i));
        setCodeLine(i, text, current);
    }
}

void InfoPanel::setNoCode(uint16_t at, const char *name, const char *cpu) {
    char text[32];
    snprintf(text, sizeof text, ">%04X %s", at, name);
    setCodeLine(0, text, true);
    setCodeLine(1, " In the built-in monitor,", false);
    snprintf(text, sizeof text, " which has no %s code", cpu);
    setCodeLine(2, text, false);
    for (int i = 3; i < kCodeLines; i++) setCodeLine(i, "", false);
}

void InfoPanel::setCodeLine(int i, const char *text, bool current) { setMarked(_codeLines[i], text, current); }

void InfoPanel::newLine() {
    memmove(_text[0], _text[1], sizeof _text - sizeof _text[0]);
    _text[kRows - 1][0] = 0;
    _column = 0;
}

void InfoPanel::ttyWrite(char c) {
    if (_switchOnOutput) {
        _switchOnOutput = false;
        showTty(true);
    }
    _changed = true;
    if (c == '\r') {
        _column = 0;
    } else if (c == '\n') {
        newLine();
    } else if (c >= ' ' && c < 0x7F) {
        if (_column == kColumns) newLine();
        char *line = _text[kRows - 1];
        if (!line[_column]) line[_column + 1] = 0;
        line[_column++] = c;
    }
}

void InfoPanel::update() {
    if (!_changed) return;
    _changed = false;
    char all[sizeof _text + kRows] = "";
    for (int i = 0; i < kRows; i++) {
        strcat(all, _text[i]);
        if (i < kRows - 1) strcat(all, "\n");
    }
    lv_label_set_text(_ttyLabel, all);
}

// --- Menu ------------------------------------------------------------------

void Menu::load(const retro::Program &program) {
    char note[64];
    if (_loader->load(program.tape)) snprintf(note, sizeof note, "%s loaded, press %s", program.name, _hint);
    else snprintf(note, sizeof note, "%s: %s", program.name, _loader->error());
    setVisible(false);
    _done(note);
}

void Menu::create(lv_obj_t *screen, retro::TapeLoader &loader, const retro::ProgramList &programs, const char *hint,
                  const Switch *switches, int switchCount, void (*done)(const char *note)) {
    _loader = &loader;
    _hint = hint;
    _done = done;
    const auto close = [](lv_event_t *e) { static_cast<Menu *>(lv_event_get_user_data(e))->setVisible(false); };

    // Covers the screen, so that the keys below can't be pressed.
    _shade = makeBox(screen, 0, 0, kScreenWidth, kScreenHeight, 0x000000, 0);
    lv_obj_set_style_bg_opa(_shade, LV_OPA_50, 0);
    lv_obj_set_clickable(_shade, true);
    lv_obj_add_event_cb(_shade, close, LV_EVENT_CLICKED, this);

    constexpr int rowH = 58, gap = 10, switchH = 70, w = 400, pad = 20;
    const int h = 60 + programs.count * (rowH + gap) + switchCount * switchH + gap + rowH + pad;
    lv_obj_t *box = makeBox(_shade, (kScreenWidth - w) / 2, (kScreenHeight - h) / 2, w, h, kPanel, 12);
    lv_obj_set_clickable(box, true); // taps on it don't close the menu
    makeLabel(box, pad, 20, &lv_font_montserrat_18, kDim, "Load an example program");
    int y = 60;
    for (int i = 0; i < programs.count; i++, y += rowH + gap) {
        const retro::Program *program = &programs.items[i];
        lv_obj_t *b = makeButton(box, pad, y, w - 2 * pad, rowH, kButtonFace, &lv_font_montserrat_18, program->name);
        lv_obj_set_user_data(b, const_cast<retro::Program *>(program));
        lv_obj_add_event_cb(b,
                            [](lv_event_t *e) {
                                static_cast<Menu *>(lv_event_get_user_data(e))
                                    ->load(*static_cast<const retro::Program *>(
                                        lv_obj_get_user_data(lv_event_get_target_obj(e))));
                            },
                            LV_EVENT_CLICKED, this);
    }
    for (int i = 0; i < switchCount; i++, y += switchH) {
        makeLabel(box, pad, y + 14, &lv_font_montserrat_18, kText, switches[i].name);
        makeLabel(box, pad, y + 38, &lv_font_montserrat_14, kDim, switches[i].detail);
        lv_obj_t *o = lv_switch_create(box);
        lv_obj_set_size(o, 76, 40);
        lv_obj_set_pos(o, w - pad - 76, y + 16);
        lv_obj_set_state(o, LV_STATE_CHECKED, *switches[i].value);
        lv_obj_add_event_cb(o,
                            [](lv_event_t *e) {
                                *static_cast<bool *>(lv_event_get_user_data(e)) =
                                    lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED);
                            },
                            LV_EVENT_VALUE_CHANGED, switches[i].value);
    }
    lv_obj_t *b = makeButton(box, pad, h - pad - rowH, w - 2 * pad, rowH, kKeyFace, &lv_font_montserrat_18, "Close");
    lv_obj_add_event_cb(b, close, LV_EVENT_CLICKED, this);
    setVisible(false);
}
