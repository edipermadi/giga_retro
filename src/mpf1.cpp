#include "mpf1.h"

#include <string.h>

namespace retro {

namespace {

// How the 8255's port B is wired to the segments a-g and the point
constexpr uint8_t kSegmentBits[Mpf1::kSegments] = {0x08, 0x10, 0x20, 0x80, 0x01, 0x04, 0x02, 0x40};

// Where a key code sits in the matrix: the column (0 = the rightmost digit) and
// the row, which is a bit of port A.
struct Place {
    uint8_t column, row;
};
constexpr Place kPlaces[32] = {
    {3, 0}, {2, 0}, {1, 0}, {0, 0}, {3, 1}, {2, 1}, {1, 1}, {0, 1},
    {3, 2}, {2, 2}, {1, 2}, {0, 2}, {3, 3}, {2, 3}, {1, 3}, {0, 3},
    {5, 3}, {5, 1}, {3, 4}, {2, 4}, {5, 2}, {5, 0}, {5, 4}, {4, 4},
    {4, 1}, {4, 3}, {4, 0}, {4, 2}, {5, 5}, {4, 5}, {3, 5}, {2, 5},
};

constexpr uint32_t kMinPress = Mpf1::kClock / 1000 * 60; // a quick tap still counts
constexpr unsigned kFetchesToNmi = 5;

} // namespace

Mpf1::Mpf1(const uint8_t *rom) : _rom(rom) { resetHardware(); }

void Mpf1::resetHardware() {
    _cpu.reset();
    _ctc.reset();
    _cassette.stop();
    for (int i = 0; i < 2; i++) {
        _pioData[i] = 0;
        _pioMode[i] = 1;
        _pioInputs[i] = 0xFF;
        _pioMaskNext[i] = _pioInputsNext[i] = false;
    }
    setSegments(0);
    setControl(0xC0);
}

// Loading a program: goes on until the monitor waits for a key.
void Mpf1::reset() {
    resetHardware();
    const uint64_t limit = _cycles + kClock * 2ull;
    while (_cycles < limit && !(inMonitor() && peek(PowerUp) == 0xA5 && _segments)) step();
    // It has to see for 40 ms that no key is down.
    const uint64_t ready = _cycles + kClock / 1000 * 60;
    while (_cycles < ready) step();
    _target = _cycles;
}

// --- Memory and ports ------------------------------------------------------

uint8_t Mpf1::peek(uint32_t a) const {
    a &= 0xFFFF;
    if (a < kRomSize) return _rom ? _rom[a] : tableByte(uint16_t(a));
    if (a >= 0x1800 && a < 0x2000) return _ram[a - 0x1800];
    if (expandedRam && a >= 0x2000 && a < 0x2800) return _extra[a - 0x2000];
    return 0xFF;
}

bool Mpf1::isRam(uint16_t a) const { return (a >= 0x1800 && a < 0x2000) || (expandedRam && a >= 0x2000 && a < 0x2800); }

bool Mpf1::poke(uint32_t a, uint8_t v) {
    if (a > 0xFFFF || !isRam(uint16_t(a))) return false;
    (a < 0x2000 ? _ram[a - 0x1800] : _extra[a - 0x2000]) = v;
    return true;
}

uint8_t Mpf1::keyRows() const {
    uint8_t v = 0x3F;
    for (int k = 0; k < 32; k++)
        if (_keys[k] && !(_control & 1 << kPlaces[k].column)) v &= ~(1 << kPlaces[k].row);
    return v;
}

uint8_t Mpf1::input(uint16_t port) {
    const uint8_t reg = port & 3;
    switch (port & 0xC0) {
    case 0x00:
        if (reg == 0) {
            // The columns are active high for the display, and low for the keys.
            const bool tape = _cassette.playing() ? _cassette.output(_cycles) : true;
            return uint8_t(keyRows() | (_keys[User] ? 0 : 0x40) | (tape ? 0x80 : 0));
        }
        return reg == 1 ? _segments : reg == 2 ? _control : 0xFF;
    case 0x40: return _ctc.read(reg);
    case 0x80:
        if (reg > 1 || _pioMode[reg] == 1 || _pioMode[reg] == 2) return 0xFF;
        return _pioMode[reg] == 0 ? _pioData[reg] : _pioData[reg] | _pioInputs[reg];
    default: return 0xFF;
    }
}

void Mpf1::output(uint16_t port, uint8_t v) {
    const uint8_t reg = port & 3;
    switch (port & 0xC0) {
    case 0x00:
        if (reg == 1) {
            setSegments(v);
        } else if (reg == 2) {
            setControl(v);
        } else if (reg == 3) {
            if (v & 0x80) { // a new mode clears the outputs
                setSegments(0);
                setControl(0);
            } else {
                const uint8_t bit = uint8_t(1 << (v >> 1 & 7));
                setControl(v & 1 ? _control | bit : _control & ~bit);
            }
        }
        break;
    case 0x40: _ctc.write(reg, v); break;
    case 0x80: writePio(reg, v); break;
    default: break;
    }
}

void Mpf1::setSegments(uint8_t v) {
    if (v == _segments) return;
    creditDisplay();
    _segments = v;
}

void Mpf1::setControl(uint8_t v) {
    if ((v ^ _control) & 0x3F) creditDisplay();
    _control = v;
    _speaker.set(v & 0x80, _cycles);
    _cassette.input(v & 0x80, _cycles);
    if (v & 0x40) _fetches = 0;
}

// Its pins only lead to the expansion connector, so they read as high.
void Mpf1::writePio(uint8_t reg, uint8_t v) {
    const uint8_t port = reg & 1;
    if (reg < 2) {
        _pioData[port] = v;
    } else if (_pioInputsNext[port]) {
        _pioInputs[port] = v;
        _pioInputsNext[port] = false;
    } else if (_pioMaskNext[port]) {
        _pioMaskNext[port] = false;
    } else if ((v & 15) == 15) {
        _pioMode[port] = v >> 6;
        _pioInputsNext[port] = _pioMode[port] == 3;
    } else if ((v & 15) == 7) {
        _pioMaskNext[port] = v & 0x10;
    }
}

// --- Display ---------------------------------------------------------------

void Mpf1::creditDisplay() {
    const uint32_t lit = uint32_t(_cycles - _litSince);
    _litSince = _cycles;
    if (!lit || !_segments || !(_control & 0x3F)) return;
    for (int d = 0; d < kDigits; d++) {
        if (!(_control >> (kDigits - 1 - d) & 1)) continue;
        for (int s = 0; s < kSegments; s++)
            if (_segments & kSegmentBits[s]) _onTime[d][s] += lit;
    }
}

void Mpf1::readDisplay(float out[kDigits][kSegments]) {
    creditDisplay();
    const float frame = float(_cycles - _frameStart);
    for (int d = 0; d < kDigits; d++)
        for (int s = 0; s < kSegments; s++) {
            // Lit a seventh of the time, as in the monitor's scan, is full brightness.
            const float level = frame > 0 ? float(_onTime[d][s]) * 7 / frame : 0;
            out[d][s] = level > 1 ? 1 : level;
            _onTime[d][s] = 0;
        }
    _frameStart = _cycles;
}

// --- Keys ------------------------------------------------------------------

void Mpf1::keyDown(uint8_t key) {
    if (key >= kKeys) return;
    if (key == Reset) {
        resetHardware();
        return;
    }
    if (key == Moni) _cpu.nmi();
    if (key == Go && inMonitor()) { // the cassette recorder follows the monitor
        if (peek(State) == Writing) _cassette.record();
        else if (peek(State) == Reading) _cassette.play(_cycles);
    }
    _keys[key] = true;
    _releasing[key] = false;
    _pressedAt[key] = _cycles;
}

void Mpf1::keyUp(uint8_t key) {
    if (key < kKeys) _releasing[key] = _keys[key];
}

void Mpf1::processReleases() {
    for (int k = 0; k < kKeys; k++)
        if (_releasing[k] && _cycles - _pressedAt[k] >= kMinPress) _keys[k] = _releasing[k] = false;
}

// --- Running ---------------------------------------------------------------

void Mpf1::tick(uint32_t cycles) {
    _cycles += cycles;
    _ctc.tick(cycles);
}

void Mpf1::step() {
    _cpu.interrupt = _keys[Intr] || _ctc.interrupt();
    const bool counting = !(_control & 0x40);
    const uint8_t before = _cpu.refresh;
    const uint16_t pc = _cpu.pc, sp = _cpu.sp;
    uint32_t cycles = 0;
    if (!_rom && _cpu.pc < 0x800 && !_cpu.halted && !_cpu.interruptPending()) cycles = monitorStep();
    const bool own = cycles;
    if (!own) cycles = _cpu.step();
    if (pc >= kRomSize && _cpu.pc < kRomSize) _caller = _cpu.sp == uint16_t(sp - 2) ? word(_cpu.sp) : pc;
    // A counter interrupts at the fifth opcode fetch, to single-step programs.
    if (counting && !(_control & 0x40)) {
        const unsigned was = _fetches;
        _fetches += own ? 1 : (_cpu.refresh - before) & 0x7F;
        if (was < kFetchesToNmi && _fetches >= kFetchesToNmi) _cpu.nmi();
    }
    tick(cycles);
}

void Mpf1::run(uint32_t microseconds) {
    const uint64_t work = uint64_t(microseconds) * kClock + _partialCycle;
    _target += work / 1000000;
    _partialCycle = uint32_t(work % 1000000);
    while (_cycles < _target) {
        processReleases();
        for (int i = 0; i < 64 && _cycles < _target; i++) step();
    }
    _speaker.advance(_cycles);
    _cassette.update(_cycles);
}

// --- For the panel ---------------------------------------------------------

Mpf1::Registers Mpf1::registers() const {
    Registers g;
    if (inMonitor()) {
        for (int i = 0; i < 4; i++) {
            g.main[i] = word(uint16_t(UserAf + i * 2));
            g.shadow[i] = word(uint16_t(ShadowAf + i * 2));
        }
        g.ix = word(UserIx);
        g.iy = word(UserIy);
        g.sp = word(UserSp);
        g.pc = word(UserPc);
        g.i = peek(UserI);
        g.iff = peek(UserIff) & 1;
        return g;
    }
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

uint16_t Mpf1::codeAddress() const {
    if (!inMonitor()) return _cpu.pc < kRomSize ? _caller : _cpu.pc;
    const uint8_t state = peek(State);
    return word(state == EnterAddress || state == EnterData ? Current : UserPc);
}

uint8_t Mpf1::codeByte(uint16_t addr) const {
    const uint8_t value = peek(addr);
    // While the program runs, the monitor keeps RST 28H there.
    return value == 0xEF && !inMonitor() && addr == word(BreakAddress) ? peek(BreakByte) : value;
}

const char *Mpf1::status() const {
    if (_cpu.halted) return "Halted, MONI returns to the monitor";
    if (_cassette.recording()) return "Recording on the cassette";
    if (_cassette.playing()) return "Playing the cassette";
    if (!inMonitor()) return "Program running";
    if (peek(PowerUp) != 0xA5) return "Starting";
    switch (peek(State)) {
    case EnterAddress: return "Digits set the address";
    case EnterData: return "Digits set the data, + for the next";
    case SelectRegister: return "REG: choose a register";
    case Moving: return "MOVE: start, end, destination, GO";
    case Relating: return "RELA: jump's address, target, GO";
    case Writing: return "TAPE WR: name, start, end, GO";
    case Reading: return _cassette.empty() ? "TAPE RD: the cassette is empty" : "TAPE RD: name, GO";
    case ShowRegister: return "Register: DATA to change it";
    case EnterRegister: return "Digits set the register, + for the next";
    default: return "Monitor: PC, ADDR, REG...";
    }
}

} // namespace retro
