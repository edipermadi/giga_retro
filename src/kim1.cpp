#include "kim1.h"

#include <stdio.h>
#include <string.h>

namespace retro {
namespace {

// A key counts as held for at least this long, so that the monitor's debounce
// sees even the shortest tap.
constexpr uint32_t kMinKeyHold = 60000;

const uint8_t kHexFont[16] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07,
                              0x7F, 0x6F, 0x77, 0x7C, 0x39, 0x5E, 0x79, 0x71};

// 6530-002 registers
constexpr uint16_t SAD = 0x1740, PADD = 0x1741, SBD = 0x1742;

// Monitor ROM addresses the built-in monitor knows. The two stubs are the
// indirect jumps the hardware vectors point to.
enum : uint16_t {
    SAVE = 0x1C00, NMI_STUB = 0x1C1C, IRQ_STUB = 0x1C1F, RESET = 0x1C22, START = 0x1C4F,
    PRTPNT = 0x1E1E, CRLF = 0x1E2F, PRTBYT = 0x1E3B, GETCH = 0x1E5A, OUTSP = 0x1E9E,
    OUTCH = 0x1EA0, AK = 0x1EFE, SCAND = 0x1F19, SCANDS = 0x1F1F, KEYIN = 0x1F40,
    CONVD = 0x1F48, CONVD_SEGMENTS = 0x1F4E, INCPT = 0x1F63, GETKEY = 0x1F6A, TABLE = 0x1FE7,
};

// The port A line of a key. The lowest code in each row is on PA6.
uint8_t keyLine(int key) { return 1 << (6 - key % 7); }

} // namespace

Kim1::Kim1(const uint8_t *rom) : _rom(rom != nullptr) {
    if (rom) memcpy(&_mem[0x1800], rom, kRomSize);
    else installStubs();
    // Point ST and BRK at the monitor. On the real board every user had to
    // key this in after power-on.
    _mem[0x17FB] = _mem[0x17FF] = SAVE >> 8;
    setPoint(0x0200);
    reset();
}

void Kim1::reset() {
    _message[0] = 0;
    _cpu.reset();
    _inMonitor = true;
    _dataMode = false;
    // Reset turns the ports into inputs, which blanks the display.
    creditDisplay();
    _riot002.padd = _riot002.pbdd = _riot003.padd = _riot003.pbdd = 0;
    _litDigit = -1;
    if (!_rom) romRoutine(RESET);
}

// --- Bus -------------------------------------------------------------------

bool Kim1::isRam(uint16_t a) const {
    return a < 0x0400 || (a >= 0x1780 && a < 0x1800) || (expandedRam && a < 0x1400);
}

uint8_t Kim1::read(uint16_t addr) {
    const uint16_t a = addr & 0x1FFF;
    if (a >= 0x1800 || isRam(a)) return _mem[a];
    if (a >= 0x1740) return _riot002.read(a, keypadPins(), 0xFF);
    if (a >= 0x1700) return _riot003.read(a, 0xFF, 0xFF);
    return a >> 8; // nothing there: the last byte on the bus
}

void Kim1::write(uint16_t addr, uint8_t value) {
    const uint16_t a = addr & 0x1FFF;
    if (isRam(a)) {
        _mem[a] = value;
    } else if (a >= 0x1740 && a < 0x1780) {
        creditDisplay();
        _riot002.write(a, value);
        const int digit = decoder() - 4;
        _litDigit = digit >= 0 && digit < kDigits ? digit : -1;
        _litSegments = _riot002.pa & _riot002.padd & 0x7F;
    } else if (a >= 0x1700 && a < 0x1740) {
        _riot003.write(a, value);
    }
}

bool Kim1::poke(uint32_t addr, uint8_t value) {
    const uint16_t a = addr & 0x1FFF;
    if (addr > 0xFFFF || !isRam(a)) return false;
    _mem[a] = value;
    return true;
}

void Kim1::setPoint(uint16_t a) {
    _mem[POINTL] = uint8_t(a);
    _mem[POINTH] = a >> 8;
}

void Kim1::tick(uint32_t cycles) {
    _riot002.tick(cycles);
    _riot003.tick(cycles);
    _cpu.irqLine = _riot003.irq(); // only this timer is wired to IRQ
}

// --- Keypad ----------------------------------------------------------------

uint8_t Kim1::keypadPins() const {
    // Idle lines are high. PA0 high on row 3 selects the keypad, not the
    // teletype, and PA7 is the idle teletype input.
    uint8_t pins = 0xFF;
    const int row = decoder();
    if (row > 2) return pins;
    for (int key = row * 7; key < row * 7 + 7; key++)
        if (_keys[key]) pins &= ~keyLine(key);
    return pins;
}

void Kim1::keyDown(uint8_t key) {
    if (key >= kKeys) return;
    const bool wasDown = _keys[key] && !_releasing[key];
    _keys[key] = true;
    _releasing[key] = false;
    if (wasDown) return;
    _pressedAt[key] = _cpu.cycles;
    if (!_rom && _inMonitor) monitorKey(key);
}

void Kim1::keyUp(uint8_t key) {
    if (key < kKeys && _keys[key]) _releasing[key] = true;
}

void Kim1::processReleases() {
    for (int i = 0; i < kKeys; i++)
        if (_releasing[i] && _cpu.cycles - _pressedAt[i] >= kMinKeyHold) _keys[i] = _releasing[i] = false;
}

// --- Display ---------------------------------------------------------------

void Kim1::addOnTime(int digit, uint8_t segments, uint32_t cycles) {
    for (int s = 0; s < kSegments; s++)
        if (segments >> s & 1) _onTime[digit][s] += cycles;
}

// Credits the digit being driven with the time since the last change.
void Kim1::creditDisplay() {
    if (_litDigit >= 0) addOnTime(_litDigit, _litSegments, uint32_t(_cpu.cycles - _litSince));
    _litSince = _cpu.cycles;
}

void Kim1::readDisplay(float out[kDigits][kSegments]) {
    creditDisplay();
    const float span = float(_cpu.cycles - _frameStart);
    _frameStart = _cpu.cycles;
    for (int d = 0; d < kDigits; d++) {
        for (int s = 0; s < kSegments; s++) {
            // Lit a sixth of the time, as in a normal scan, is full brightness.
            float duty = span > 0 ? _onTime[d][s] * float(kDigits) / span : 0;
            if (duty > 1) duty = 1;
            out[d][s] = duty < 0.05f ? 0 : 0.35f + 0.65f * duty;
            _onTime[d][s] = 0;
        }
    }
    if (_rom || !_inMonitor) return;
    // The built-in monitor doesn't scan; it shows the address and its byte.
    const uint32_t shown = uint32_t(point()) << 8 | peek(point());
    for (int d = 0; d < kDigits; d++) {
        const uint8_t segments = kHexFont[shown >> (20 - 4 * d) & 0x0F];
        for (int s = 0; s < kSegments; s++) out[d][s] = segments >> s & 1;
    }
}

// --- Running ---------------------------------------------------------------

void Kim1::run(uint32_t cycles) {
    _target += cycles;
    // reset() and long monitor routines can run ahead; never fall behind.
    while (_cpu.cycles < _target) {
        processReleases();
        const uint16_t pc = _cpu.pc & 0x1FFF;
        if (_cpu.jammed) {
            snprintf(_message, sizeof _message, "CPU jammed at $%04X, press RS", _cpu.pc);
            _cpu.cycles = _target;
            break;
        }
        if (!_rom) {
            if (_inMonitor) { // idle: just let time pass
                _cpu.clearNmi();
                const uint64_t left = _target - _cpu.cycles;
                spend(left < 1000 ? uint32_t(left) : 1000);
                continue;
            }
            if (pc >= 0x1800 && pc != NMI_STUB && pc != IRQ_STUB && !_cpu.interruptPending()) {
                romRoutine(pc);
                continue;
            }
        } else if (pc < 0x1800) {
            _inMonitor = false;
        } else if (pc == SAVE || pc == START) {
            _inMonitor = true;
        }
        const bool interrupt = _cpu.interruptPending();
        tick(_cpu.step());
        // The SST switch pulls NMI for any fetch outside the 6530-002's ROM.
        if (sst && pc < 0x1C00 && !interrupt) _cpu.nmi();
    }
    processReleases();
}

Kim1::Registers Kim1::registers() const {
    if (!_inMonitor) return {_cpu.pc, _cpu.a, _cpu.x, _cpu.y, _cpu.sp, _cpu.p};
    return {uint16_t(_mem[PCL] | _mem[PCH] << 8), _mem[ACC], _mem[XREG], _mem[YREG], _mem[SPUSER], _mem[PREG]};
}

// --- Built-in monitor ------------------------------------------------------

// What programs can see of the ROM: the vectors, the jumps behind them and
// the segment table, which some programs read directly.
void Kim1::installStubs() {
    static const uint8_t jumps[] = {0x6C, 0xFA, 0x17, 0x6C, 0xFE, 0x17};
    static const uint8_t vectors[] = {0x1C, 0x1C, 0x22, 0x1C, 0x1F, 0x1C};
    memcpy(&_mem[NMI_STUB], jumps, sizeof jumps);
    memcpy(&_mem[0x1FFA], vectors, sizeof vectors);
    for (int i = 0; i < 16; i++) _mem[TABLE + i] = kHexFont[i] | 0x80;
}

void Kim1::enterMonitor() {
    creditDisplay();
    _litDigit = -1;
    _inMonitor = true;
    _dataMode = false;
}

void Kim1::monitorKey(uint8_t key) {
    const uint16_t at = point();
    switch (key) {
    case AD: _dataMode = false; break;
    case DA: _dataMode = true; break;
    case Plus: setPoint(at + 1); break;
    case Pc: setPoint(_mem[PCL] | _mem[PCH] << 8); break;
    case Go: go(); break;
    default:
        if (_dataMode) write(at, uint8_t(peek(at) << 4 | key));
        else setPoint(uint16_t(at << 4 | key));
    }
}

void Kim1::go() {
    _message[0] = 0;
    _cpu.pc = point();
    _cpu.sp = _mem[SPUSER];
    _cpu.a = _mem[ACC];
    _cpu.x = _mem[XREG];
    _cpu.y = _mem[YREG];
    _cpu.p = (_mem[PREG] & ~Mos6502::B) | Mos6502::U;
    _inMonitor = false;
}

void Kim1::spend(uint32_t cycles) {
    _cpu.cycles += cycles;
    tick(cycles);
}

void Kim1::returnWith(uint8_t a, uint32_t cycles) {
    _cpu.setZN(_cpu.a = a);
    _cpu.rts();
    spend(cycles);
}

void Kim1::print(char c) {
    ttyOut.push(uint8_t(c));
    spend(1000);
}

void Kim1::printHex(uint8_t v) {
    static const char digits[] = "0123456789ABCDEF";
    print(digits[v >> 4]);
    print(digits[v & 0x0F]);
}

// Lights the six digits once. The real scan takes about 4 ms.
void Kim1::scanDisplay() {
    const uint8_t bytes[3] = {_mem[POINTH], _mem[POINTL], _mem[INH]};
    for (int d = 0; d < kDigits; d++)
        addOnTime(d, kHexFont[bytes[d / 2] >> (d % 2 ? 0 : 4) & 0x0F], 640);
    spend(3940);
}

// Lights the digit X selects, as CONVD does, and moves X on to the next one.
void Kim1::showDigit(uint8_t segments) {
    write(SAD, 0);
    write(SBD, _cpu.x);
    write(SAD, segments);
    _cpu.x += 2;
    _cpu.y = _mem[TEMP];
    returnWith(segments, 660);
}

// The lines of all pressed keys, or 0. Like the ROM, this turns the digits off.
uint8_t Kim1::anyKey() {
    write(PADD, 0);
    write(SBD, 0x07);
    uint8_t lines = 0;
    for (int i = 0; i < kKeys; i++)
        if (_keys[i]) lines |= keyLine(i);
    return lines;
}

uint8_t Kim1::currentKey() const {
    for (uint8_t i = 0; i < kKeys; i++)
        if (_keys[i]) return i;
    return NoKey;
}

void Kim1::romRoutine(uint16_t pc) {
    switch (pc) {
    case SAVE: // entered through NMI or IRQ, with P and PC on the stack
        _mem[ACC] = _cpu.a;
        _mem[PREG] = _cpu.pull();
        _mem[PCL] = _mem[POINTL] = _cpu.pull();
        _mem[PCH] = _mem[POINTH] = _cpu.pull();
        _mem[YREG] = _cpu.y;
        _mem[XREG] = _cpu.x;
        _mem[SPUSER] = _cpu.sp;
        enterMonitor();
        break;
    case RESET:
        _riot002.padd = 0x00;
        _riot002.pbdd = 0x3F;
        _riot002.pb = 0x07;
        _cpu.sp = _mem[SPUSER] = 0xFF;
        enterMonitor();
        break;
    case START: enterMonitor(); break;
    case SCAND: _mem[INH] = peek(point()); // fall through
    case SCANDS:
        scanDisplay();
        returnWith(anyKey(), 60);
        break;
    case AK:
    case KEYIN: returnWith(anyKey(), 60); break;
    case GETKEY:
        anyKey();
        returnWith(currentKey(), 200);
        break;
    case CONVD:
        _mem[TEMP] = _cpu.y;
        showDigit(_mem[TABLE + (_cpu.a & 0x0F)]);
        break;
    case CONVD_SEGMENTS: showDigit(_cpu.a); break;
    case INCPT:
        setPoint(point() + 1);
        _cpu.rts();
        spend(16);
        break;
    case OUTSP: _cpu.a = ' '; // fall through
    case OUTCH:
        print(_cpu.a & 0x7F);
        _cpu.y = 0xFF;
        _cpu.rts();
        break;
    case CRLF:
        print('\r');
        print('\n');
        _cpu.rts();
        break;
    case PRTPNT:
        printHex(_mem[POINTH]);
        printHex(_mem[POINTL]);
        _cpu.rts();
        break;
    case PRTBYT:
        printHex(_cpu.a);
        _cpu.rts();
        break;
    case GETCH:
        if (ttyIn.empty()) { // keep waiting
            spend(1000);
            break;
        }
        _cpu.a = ttyIn.pop() & 0x7F;
        _cpu.y = 0xFF;
        print(_cpu.a); // the real routine echoes too
        returnWith(_cpu.a, 0);
        break;
    default:
        snprintf(_message, sizeof _message, "$%04X needs the original monitor ROM", _cpu.pc);
        _mem[PCL] = uint8_t(_cpu.pc);
        _mem[PCH] = _cpu.pc >> 8;
        setPoint(_cpu.pc);
        enterMonitor();
    }
}

} // namespace retro
