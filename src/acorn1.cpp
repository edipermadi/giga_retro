#include "acorn1.h"

#include <string.h>

namespace retro {

namespace {

constexpr uint32_t kMinPress = 80000; // a quick tap still counts: two scans of the keys

} // namespace

Acorn1::Acorn1(const uint8_t *rom) : _rom(rom ? rom : kMonitor) {
    // The RAM's contents are random at first. These make breakpoints work, as the
    // manual has you do by hand.
    const uint8_t vectors[] = {2, Break & 0xFF, Break >> 8, Break & 0xFF, Break >> 8};
    memcpy(&_ram[Correction], vectors, sizeof vectors);
    resetHardware();
}

void Acorn1::resetHardware() {
    for (int port = 0; port < 2; port++) setPort(port, 0, 0);
    _tapeMode = Stopped;
    _program = false;
    _cpu.reset();
}

// Loading a program: goes on until the monitor has looked for keys.
void Acorn1::reset() {
    memset(_keys, 0, sizeof _keys);
    resetHardware();
    _last = {}; // from another program
    const uint64_t ready = _cpu.cycles + 60000;
    while (_cpu.cycles < ready) step();
    _target = _cpu.cycles;
}

void Acorn1::setStart(uint16_t, uint16_t offset) {
    poke(GoAddress, uint8_t(offset));
    poke(GoAddress + 1, offset >> 8);
}

// --- Memory and ports ------------------------------------------------------

uint8_t Acorn1::peek(uint16_t a) const {
    if (a < 0x400) return _ram[a];
    if ((a & 0xFE80) == 0x0E80) return _ioRam[a & 0x7F];
    return a >= 0xF800 ? _rom[a - 0xF800] : 0xFF;
}

bool Acorn1::poke(uint32_t a, uint8_t v) {
    if (a < 0x400) _ram[a] = v;
    else if ((a & 0xFFFFFE80) == 0x0E80) _ioRam[a & 0x7F] = v;
    else return false;
    return true;
}

void Acorn1::write(uint16_t a, uint8_t v) {
    if (isIo(a)) writeIo(a & 0x7F, v);
    else poke(a, v);
}

// 00-1F clear or set a bit of a port, and read one; 20-23 are the ports and
// their directions.
uint8_t Acorn1::readIo(uint8_t reg) {
    if (reg < 0x20) return pins(reg >> 3 & 1) >> (reg & 7) & 1 ? 0x80 : 0;
    return reg < 0x22 ? pins(reg & 1) : 0xFF;
}

void Acorn1::writeIo(uint8_t reg, uint8_t v) {
    if (reg < 0x20) {
        const int port = reg >> 3 & 1;
        const uint8_t bit = uint8_t(1 << (reg & 7));
        setPort(port, reg & 0x10 ? _latch[port] | bit : _latch[port] & ~bit, _direction[port]);
    } else if (reg < 0x22) {
        setPort(reg & 1, v, _direction[reg & 1]);
    } else if (reg < 0x24) {
        setPort(reg & 1, _latch[reg & 1], v);
    }
}

void Acorn1::setPort(int port, uint8_t latch, uint8_t direction) {
    if (latch != _latch[port] || direction != _direction[port]) creditDisplay();
    const bool wasOutput = _direction[0] & 0x40;
    _latch[port] = latch;
    _direction[port] = direction;
    // The recorder follows the monitor, which only drives this pin to store.
    const bool isOutput = _direction[0] & 0x40;
    if (isOutput && !wasOutput && inRom()) {
        _tapeMode = Recording;
        _tapeStart = _cpu.cycles;
        _tapeLength = 0;
    } else if (!isOutput && _tapeMode == Recording) {
        _tapeMode = Stopped;
    }
}

uint8_t Acorn1::pins(int port) {
    uint8_t in = 0xFF;
    if (port == 0) {
        const int column = digit();
        if (_keys[column]) in &= ~0x20;
        if (_keys[0x10 + column]) in &= ~0x10;
        if (_keys[8 + column]) in &= ~0x08;
        if (!tapeInput()) in &= ~0x80;
    }
    return uint8_t((_latch[port] & _direction[port]) | (in & ~_direction[port]));
}

// --- Display ---------------------------------------------------------------

void Acorn1::creditDisplay() {
    const uint32_t lit = uint32_t(_cpu.cycles - _litSince);
    _litSince = _cpu.cycles;
    const uint8_t segments = _latch[1] & _direction[1];
    for (int s = 0; s < kSegments; s++)
        if (segments >> s & 1) _onTime[digit()][s] += lit;
}

void Acorn1::readDisplay(float out[kDigits][kSegments]) {
    creditDisplay();
    const float frame = float(_cpu.cycles - _frameStart);
    for (int d = 0; d < kDigits; d++)
        for (int s = 0; s < kSegments; s++) {
            // The monitor's scan takes 23 ms, not much less than the time between
            // calls, so a digit is fully bright if it was lit for one turn.
            const float level = frame > 0 ? float(_onTime[d][s]) * 14 / frame : 0;
            out[d][s] = level > 1 ? 1 : level;
            _onTime[d][s] = 0;
        }
    _frameStart = _cpu.cycles;
}

// --- Keys ------------------------------------------------------------------

void Acorn1::keyDown(uint8_t key) {
    if (key == Reset) {
        resetHardware();
    } else if (key < Reset) {
        _keys[key] = true;
        _releasing[key] = false;
        _pressedAt[key] = _cpu.cycles;
    }
}

void Acorn1::keyUp(uint8_t key) {
    if (key < Reset) _releasing[key] = _keys[key];
}

void Acorn1::processReleases() {
    for (int k = 0; k < Reset; k++)
        if (_releasing[k] && _cpu.cycles - _pressedAt[k] >= kMinPress) _keys[k] = _releasing[k] = false;
}

// --- Cassette --------------------------------------------------------------

void Acorn1::runTape() {
    if (_tapeMode != Recording) return;
    while (_cpu.cycles - _tapeStart >= _tapeLength * uint64_t(kSample)) {
        if (_tapeLength == sizeof _tape * 8) {
            _tapeMode = Stopped;
            return;
        }
        const uint8_t bit = uint8_t(1 << (_tapeLength & 7));
        uint8_t &byte = _tape[_tapeLength++ >> 3];
        byte = _latch[0] & 0x40 ? byte | bit : byte & ~bit;
    }
}

bool Acorn1::tapeInput() {
    if (_tapeMode != Playing) return true;
    const uint64_t at = (_cpu.cycles - _tapeStart) / kSample;
    if (at < kLeader) return true;
    if (at - kLeader >= _tapeLength) {
        _tapeMode = Stopped;
        return true;
    }
    return _tape[(at - kLeader) >> 3] >> ((at - kLeader) & 7) & 1;
}

// --- Running ---------------------------------------------------------------

void Acorn1::step() {
    const uint16_t pc = _cpu.pc;
    const uint8_t sp = _cpu.sp;
    if (pc >= 0xF800) {
        // These entry points tell the monitor from a program that calls it.
        if (pc == Restart || pc == ResetEntry || pc == Break) {
            _program = false;
            if (_tapeMode == Missing) _tapeMode = Stopped;
        } else if (pc == GetByte && _tapeMode != Playing) {
            _tapeMode = _tapeLength ? Playing : Missing;
            _tapeStart = _cpu.cycles;
        }
        _cpu.step();
    } else {
        _program = true;
        _cpu.step();
        if (inRom()) { // remember the registers, as they are when the program goes on
            _last = current();
            const uint8_t pushed = uint8_t(sp - _cpu.sp);
            _last.sp = sp;
            _last.pc = pushed == 2 ? uint16_t(pc + 3) : pc;
            if (pushed == 3) _last.p = peek(uint16_t(0x100 | uint8_t(_cpu.sp + 1)));
        }
    }
    runTape();
}

void Acorn1::run(uint32_t microseconds) {
    _target += microseconds; // one cycle each
    while (_cpu.cycles < _target) {
        processReleases();
        for (int i = 0; i < 64 && _cpu.cycles < _target; i++) step();
    }
}

// --- For the panel ---------------------------------------------------------

uint16_t Acorn1::codeAddress() const {
    if (inMonitor()) switch (peek(Digits)) { // the prompt
        case 0xF7: return peekWord(ModifyAddress);
        case 0x80: // ready: G would start here
        case 0xF5: return peekWord(GoAddress);
        case 0xF3: return peekWord(PointAddress);
        default: break;
        }
    return registers().pc;
}

uint8_t Acorn1::codeByte(uint16_t addr) const {
    const uint8_t value = peek(addr);
    const bool stoppedHere = !value && inMonitor() && addr == _last.pc && addr == peekWord(PointAddress);
    return stoppedHere ? peek(Saved) : value;
}

const char *Acorn1::status() const {
    switch (_tapeMode) {
    case Recording: return "Storing on the cassette";
    case Playing: return "Loading from the cassette";
    case Missing: return "The cassette is empty, press RST";
    default: break;
    }
    if (_program) return "Program running";
    const bool address = !peek(Digits + 6) && !peek(Digits + 7);
    switch (peek(Digits)) { // the prompt
    case 0x80: return "Monitor: M, G, P, S or L";
    case 0xF7: return address ? "M: type an address, then M" : "M: digits set the data";
    case 0xF5: return "G: type an address, then G";
    case 0xF3: return address ? "P: type an address, then P" : "Breakpoint: 00 = set";
    case 0xF1: return "S: type the first address, then S";
    case 0x08: return address ? "S: type the last + 1, then S" : "Monitor";
    default: return "Monitor";
    }
}

} // namespace retro
