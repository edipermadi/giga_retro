#include "tec1.h"

#include <string.h>

namespace retro {

namespace {

// How port 2 is wired to the segments a-g and the point
constexpr uint8_t kSegmentBits[Tec1::kSegments] = {0x01, 0x08, 0x20, 0x80, 0x40, 0x02, 0x04, 0x10};

constexpr uint8_t kPoint = 0x10;
constexpr uint8_t kHexFont[16] = {0xEB, 0x28, 0xCD, 0xAD, 0x2E, 0xA7, 0xE7, 0x29,
                                  0xEF, 0xAF, 0x6F, 0xE6, 0xC3, 0xEC, 0xC7, 0x47};
constexpr uint8_t kOtherNine = 0x2F; // the original monitors' has no bottom
constexpr uint32_t kShown = 100; // cycles; for less, a digit has its neighbour's segments

constexpr uint32_t kMillisecond = Tec1::kClock / 1000;
constexpr uint32_t kMinPress = 60 * kMillisecond; // a quick tap still counts
constexpr uint32_t kMinPause = 30 * kMillisecond;

} // namespace

Tec1::Tec1(const uint8_t *rom) : _rom(rom) { resetHardware(); }

void Tec1::resetHardware() {
    _cpu.reset();
    output(1, 0);
    output(2, 0);
}

// Loading a program: goes on until the monitor waits for a key.
void Tec1::reset() {
    _pressed = _shift = false;
    _next = kNone;
    resetHardware();
    pass(500);
}

void Tec1::pass(uint32_t milliseconds) {
    const uint64_t end = _cycles + uint64_t(milliseconds) * kMillisecond;
    while (_cycles < end) {
        scanKeys();
        for (int i = 0; i < 64 && _cycles < end; i++) step();
    }
    _target = _cycles;
}

void Tec1::type(uint8_t key) {
    keyDown(key);
    pass(100);
    keyUp(key);
    pass(100);
}

// Every monitor takes an address this way, and the second AD ends it.
void Tec1::setStart(uint16_t, uint16_t offset) {
    type(Address);
    for (int shift = 12; shift >= 0; shift -= 4) type(offset >> shift & 15);
    type(Address);
}

// --- Memory and ports ------------------------------------------------------

uint8_t Tec1::peek(uint32_t a) const {
    a &= 0x3FFF;
    if (a < 0x800) return _rom ? _rom[a] : a < kMonitorSize ? kMonitor[a] : 0xFF;
    if (a < 0x1000 || (expandedRam && a < 0x3800)) return _ram[a - 0x800];
    return _rom && a >= 0x3800 ? _rom[a - 0x3000] : 0xFF;
}

bool Tec1::poke(uint32_t a, uint8_t v) {
    if (a > 0xFFFF) return false;
    a &= 0x3FFF;
    if (a < 0x800 || a >= (expandedRam ? 0x3800 : 0x1000)) return false;
    _ram[a - 0x800] = v;
    return true;
}

uint8_t Tec1::input(uint16_t port) {
    switch (port & 7) {
    case 0: return uint8_t(_key | (_shift ? 0xC0 : 0xE0));
    case 3: return _pressed ? 0x00 : 0x40; // bit 7 is the cassette's, which isn't there
    default: return 0xFF;
    }
}

void Tec1::output(uint16_t port, uint8_t v) {
    switch (port & 7) {
    case 1:
        if ((v ^ _digits) & 0x3F) creditDisplay();
        _digits = v;
        _speaker.set(v & 0x80, _cycles);
        break;
    case 2:
        if (v != _segments) creditDisplay();
        _segments = v;
        break;
    default: break;
    }
}

// --- Display ---------------------------------------------------------------

void Tec1::creditDisplay() {
    const uint32_t lit = uint32_t(_cycles - _litSince);
    _litSince = _cycles;
    if (!lit || !_segments || !(_digits & 0x3F)) return;
    if (lit > kShown)
        for (int d = 0; d < kDigits; d++)
            if ((_digits & 0x3F) == 0x20 >> d) _shape[d] = _segments;
    for (int d = 0; d < kDigits; d++) {
        if (!(_digits >> (kDigits - 1 - d) & 1)) continue;
        for (int s = 0; s < kSegments; s++)
            if (_segments & kSegmentBits[s]) _onTime[d][s] += lit;
    }
}

void Tec1::readDisplay(float out[kDigits][kSegments]) {
    creditDisplay();
    const float frame = float(_cycles - _frameStart);
    for (int d = 0; d < kDigits; d++)
        for (int s = 0; s < kSegments; s++) {
            // Lit an eighth of the time, as in the monitors' scans, is full brightness.
            const float level = frame > 0 ? float(_onTime[d][s]) * 8 / frame : 0;
            out[d][s] = level > 1 ? 1 : level;
            _onTime[d][s] = 0;
        }
    _frameStart = _cycles;
}

// --- Keys ------------------------------------------------------------------

void Tec1::keyDown(uint8_t key) {
    if (key == Reset) {
        resetHardware();
    } else if (key == Shift) {
        _shift = !_shift;
    } else if (key < Shift) {
        _releasing = _pressed;
        _next = key;
        _nextReleased = false;
        scanKeys();
    }
}

void Tec1::keyUp(uint8_t key) {
    if (key == _next) _nextReleased = true;
    else if (key == _key) _releasing = _pressed;
}

void Tec1::scanKeys() {
    if (_pressed && _releasing && _cycles - _keyChanged >= kMinPress) {
        _pressed = _releasing = false;
        _shift = false;
        _keyChanged = _cycles;
    }
    if (!_pressed && _next != kNone && _cycles - _keyChanged >= kMinPause) {
        _key = _next;
        _next = kNone;
        _pressed = true;
        _releasing = _nextReleased;
        _keyChanged = _cycles;
        _cpu.nmi();
    }
}

// --- Running ---------------------------------------------------------------

void Tec1::step() {
    const bool program = !inRom();
    const uint16_t pc = _cpu.pc, sp = _cpu.sp;
    const uint32_t cycles = _cpu.step();
    _cycles += slowClock ? cycles * 2 : cycles;
    // JMON calls its own routines through jumps in RAM, which aren't a program:
    // it takes two instructions in a row.
    const bool counts = program && (_outside || !_rom);
    _outside = program;
    if (!counts) return;
    _lastProgram = _cycles;
    if (!inRom()) return;
    // Remember the registers, as they are when the program goes on.
    _last = current();
    if (_cpu.sp == uint16_t(sp - 2)) {
        _last.sp = sp;
        _last.pc = uint16_t(peek(_cpu.sp) | peek(uint16_t(_cpu.sp + 1)) << 8);
    } else {
        _last.pc = pc;
    }
}

void Tec1::run(uint32_t microseconds) {
    const uint64_t work = uint64_t(microseconds) * kClock + _partialCycle;
    _target += work / 1000000;
    _partialCycle = uint32_t(work % 1000000);
    while (_cycles < _target) {
        scanKeys();
        for (int i = 0; i < 64 && _cycles < _target; i++) step();
    }
    _speaker.advance(_cycles);
}

// --- For the panel ---------------------------------------------------------

bool Tec1::inMonitor() const {
    if (!inRom()) return false;
    // The built-in one has its own stack. The others share the program's, but
    // a program that calls them is soon back.
    if (!_rom) return _cpu.sp > StackLimit && _cpu.sp <= SystemStack;
    return !_lastProgram || _cycles - _lastProgram > kClock / 5;
}

Tec1::Registers Tec1::current() const {
    Registers g;
    for (uint8_t i = 0; i < 4; i++) {
        const uint8_t p = (i + 3) & 3; // AF comes last in the CPU
        g.main[i] = _cpu.pair(p);
        g.shadow[i] = _cpu.shadow[p];
    }
    g.ix = _cpu.ix;
    g.iy = _cpu.iy;
    g.sp = _cpu.sp;
    g.pc = _cpu.pc;
    g.i = _cpu.i;
    g.iff = _cpu.iff2;
    return g;
}

uint16_t Tec1::codeAddress() const {
    if (!inMonitor()) return registers().pc;
    if (!_rom) return uint16_t(peek(Current) | peek(Current + 1) << 8);
    // The original monitors keep it in different places, so read the display.
    uint16_t address = 0;
    for (int d = 0; d < 4; d++) {
        const uint8_t shape = _shape[d] & uint8_t(~kPoint);
        const void *digit = memchr(kHexFont, shape == kOtherNine ? kHexFont[9] : shape, sizeof kHexFont);
        if (!digit) return _last.pc;
        address = uint16_t(address << 4 | (static_cast<const uint8_t *>(digit) - kHexFont));
    }
    return address;
}

const char *Tec1::status() const {
    if (_cpu.halted) return "Halted until a key or RESET";
    if (!inMonitor()) return "Program running";
    if (_shift) return "SHIFT, for the next key";
    if (_rom) return "Monitor";
    return peek(Mode) ? "Digits set the address, then AD" : "Digits set the data, + for the next";
}

} // namespace retro
