#include "serial_console.h"

#include <lvgl.h>
#include <stdio.h>

namespace {
constexpr uint32_t kTapeTimeoutMs = 3000;
}

void SerialConsole::loadRecord() {
    if (lv_tick_elaps(_lastRecord) > kTapeTimeoutMs) _loader.restart();
    _lastRecord = lv_tick_get();
    const auto result = _loader.line(_line);
    char text[72], start[12];
    if (_loader.startSegment()) snprintf(start, sizeof start, "%04X:%04X", _loader.startSegment(), _loader.start());
    else snprintf(start, sizeof start, "$%04X", _loader.start());
    switch (result) {
    case retro::TapeLoader::Stored: snprintf(text, sizeof text, "Loading %s", start); break;
    case retro::TapeLoader::Finished:
        snprintf(text, sizeof text, "%u bytes at %s, press %s", _loader.bytes(), start, _hint);
        break;
    case retro::TapeLoader::Failed: snprintf(text, sizeof text, "Load failed: %s", _loader.error()); break;
    default: return;
    }
    _note(text);
    for (const char *p = text; *p; p++) _replies.push(uint8_t(*p));
    _replies.push('\r');
    _replies.push('\n');
}

void SerialConsole::receive(char c) {
    const bool end = c == '\r' || c == '\n';
    if (_length || (_lineStart && retro::TapeLoader::isRecord(c))) {
        if (!end) {
            if (_length < sizeof _line - 1) _line[_length++] = c;
            return;
        }
        _line[_length] = 0;
        _length = 0;
        loadRecord();
    } else if (!(c == '\n' && _previous == '\r')) { // one key press for a CR LF
        _ttyIn.push(uint8_t(end ? '\r' : c));
    }
    _previous = c;
    _lineStart = end;
}

size_t SerialConsole::send(char *out, size_t max) {
    size_t n = 0;
    while (n < max && !_replies.empty()) out[n++] = char(_replies.pop());
    while (n < max && !_ttyOut.empty()) {
        out[n] = char(_ttyOut.pop());
        _print(out[n++]);
    }
    return n;
}
