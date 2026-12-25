#include "sdk85.h"

#include <stdio.h>
#include <string.h>

namespace retro {
namespace {

using Cpu = I8085;

constexpr uint16_t kRomEnd = 0x0800;
constexpr uint16_t kUserStack = 0x20C8, kUserStart = 0x2000;

// The monitor's RAM, as offsets into page $20 (table 5-2 of the manual)
enum : uint8_t {
    VECTORS = 0xC8, // jumps for RST 5, 6, 6.5, 7 and 7.5, three bytes each
    ESAV = 0xE9, DSAV, CSAV, BSAV, FSAV, ASAV, LSAV, HSAV, ISAV, PSAV,
    SSAV = 0xF4, CURAD = 0xF6, CURDT = 0xF8, OBUFF = 0xF9, IBUFF = 0xFE,
};
constexpr uint8_t kNoKey = 0x80; // in IBUFF

// Documented routines, and a few more entry points from the listing
enum : uint16_t {
    CLEAR = 0x01D7, HXDSP = 0x026C, OUTPT = 0x02B7, RDKBD = 0x02E7,
    UPDAD_CURRENT = 0x035F, UPDAD = 0x0363, UPDDT_CURRENT = 0x036B, UPDDT = 0x036E,
    DSPTB = 0x0384, CROUT = 0x05EB, DELAY = 0x05F1, NMOUT = 0x06C7, CO = 0x07FA, CI = 0x07FD,
};

// Characters OUTPT can show: 0-F, then these
enum : uint8_t { CharH = 0x10, CharL, CharP, CharI, CharR, Blank };

// The segments of each character. A display bit drives, from the highest down,
// segments d c b a point g f e, and 0 lights it: these get complemented.
const uint8_t kCharacters[] = {0xF3, 0x60, 0xB5, 0xF4, 0x66, 0xD6, 0xD7, 0x70, 0xF7, 0x76, 0x77,
                               0xC7, 0x93, 0xE5, 0x97, 0x17, 0x67, 0x83, 0x37, 0x60, 0x05, 0x00};
constexpr uint8_t kPoint = 0x08, kDash = 0x04;

// EXAM REG shows the registers in this order.
const struct {
    uint8_t key, at, name[4];
} kRegisters[] = {
    {0xA, ASAV, {Blank, Blank, Blank, 0xA}},       {0xB, BSAV, {Blank, Blank, Blank, 0xB}},
    {0xC, CSAV, {Blank, Blank, Blank, 0xC}},       {0xD, DSAV, {Blank, Blank, Blank, 0xD}},
    {0xE, ESAV, {Blank, Blank, Blank, 0xE}},       {0xF, FSAV, {Blank, Blank, Blank, 0xF}},
    {0x3, ISAV, {Blank, Blank, Blank, CharI}},     {0x8, HSAV, {Blank, Blank, Blank, CharH}},
    {0x9, LSAV, {Blank, Blank, Blank, CharL}},     {0x4, SSAV + 1, {Blank, 5, CharP, CharH}},
    {0x5, SSAV, {Blank, 5, CharP, CharL}},         {0x6, PSAV + 1, {Blank, CharP, 0xC, CharH}},
    {0x7, PSAV, {Blank, CharP, 0xC, CharL}},
};
constexpr uint8_t kRegisterCount = sizeof kRegisters / sizeof *kRegisters;

} // namespace

// --- 8279 ------------------------------------------------------------------

void I8279::clearDisplay(uint8_t v) { memset(display, v, sizeof display); }

void I8279::press(uint8_t code) {
    if (_count < sizeof _fifo) _fifo[_count++] = code;
    else _overrun = true;
}

uint8_t I8279::popKey() {
    if (!_count) return 0;
    const uint8_t code = _fifo[0];
    memmove(_fifo, _fifo + 1, --_count);
    return code;
}

uint8_t I8279::readData() {
    if (!_readDisplay) return popKey();
    const uint8_t v = display[_address];
    if (_increment) _address = (_address + 1) & 0x0F;
    return v;
}

void I8279::writeData(uint8_t v) {
    display[_address] = v;
    if (_increment) _address = (_address + 1) & 0x0F;
}

void I8279::command(uint8_t v) {
    switch (v >> 5) {
    case 2: _readDisplay = false; break; // read the keys
    case 3: // read the display
    case 4: // write the display
        _readDisplay = v >> 5 == 3;
        _increment = v & 0x10;
        _address = v & 0x0F;
        break;
    case 6: // clear
        if (v & 0x11) clearDisplay((v & 0x0C) == 0x0C ? 0xFF : (v & 0x0C) == 0x08 ? 0x20 : 0x00);
        if (v & 0x03) {
            _count = 0;
            _overrun = false;
        }
        break;
    default: break; // modes and clock: nothing to emulate
    }
}

// --- 8155 ------------------------------------------------------------------

uint8_t I8155::read(uint8_t reg) {
    switch (reg) {
    case 0: {
        const uint8_t v = _terminalCount << 6; // reading clears it
        _terminalCount = false;
        return v;
    }
    case 1: case 2: case 3: return _ports[reg - 1];
    case 4: return uint8_t(_left);
    case 5: return (_left >> 8 & 0x3F) | _mode << 6;
    default: return 0xFF;
    }
}

void I8155::write(uint8_t reg, uint8_t v) {
    switch (reg) {
    case 0:
        if (v >> 6 == 1) _running = false;
        if (v >> 6 == 3) {
            _running = true;
            _left = _length < 2 ? 2 : _length;
        }
        break;
    case 1: case 2: case 3: _ports[reg - 1] = v; break;
    case 4: _length = (_length & 0x3F00) | v; break;
    case 5:
        _length = (_length & 0x00FF) | (v & 0x3F) << 8;
        _mode = v >> 6;
        break;
    default: break;
    }
}

bool I8155::tick(uint32_t clocks) {
    if (!_running) return false;
    _left -= int32_t(clocks);
    if (_left > 0) return false;
    _terminalCount = true;
    if (_mode & 1) { // these modes reload
        const int32_t length = _length < 2 ? 2 : _length;
        _left = length - (-_left) % length;
    } else {
        _running = false;
        _left = 0;
    }
    return true;
}

// --- Board -----------------------------------------------------------------

Sdk85::Sdk85() {
    memcpy(&_rom[DSPTB], kCharacters, sizeof kCharacters); // programs may read it
    // An interrupt that a program doesn't handle returns to the monitor (RST 1).
    for (int i = 0; i < 5; i++) _ram[0][VECTORS + 3 * i] = 0xCF;
    reset();
}

void Sdk85::reset() {
    _cpu.reset();
    _kbd = I8279();
    _io[0].write(0, 0x40); // stops the timers
    _io[1].write(0, 0x40);
    coldStart();
}

void Sdk85::press(uint8_t key) {
    if (key == Reset) reset();
    else if (key == VectIntr) _cpu.rst75 = true;
    else if (_inMonitor) monitorKey(key);
    else if (key < Reset) _kbd.press(key);
    _cpu.rst55 = _kbd.interrupt();
}

uint8_t Sdk85::digit(int n) const {
    static const uint8_t bitOf[kSegments] = {4, 5, 6, 7, 0, 1, 2, 3}; // a-g, point
    uint8_t lit = 0;
    for (int s = 0; s < kSegments; s++)
        if (!(_kbd.display[n] >> bitOf[s] & 1)) lit |= 1 << s;
    return lit;
}

uint8_t Sdk85::peek(uint16_t a) const {
    if (a < kRomEnd) return _rom[a];
    if (a >= 0x2000 && a < 0x2800) return _ram[0][a & 0xFF];
    if (a >= 0x2800 && a < 0x3000 && expandedRam) return _ram[1][a & 0xFF];
    return 0xFF;
}

bool Sdk85::poke(uint16_t a, uint8_t value) {
    if (a >= 0x2000 && a < 0x2800) _ram[0][a & 0xFF] = value;
    else if (a >= 0x2800 && a < 0x3000 && expandedRam) _ram[1][a & 0xFF] = value;
    else return false;
    return true;
}

uint8_t Sdk85::read(uint16_t a) {
    if (a < 0x1800 || a >= 0x2000) return peek(a);
    if (a & 0x100) return _kbd.status();
    const uint8_t v = _kbd.readData();
    _cpu.rst55 = _kbd.interrupt();
    return v;
}

void Sdk85::write(uint16_t a, uint8_t value) {
    if (a < 0x1800 || a >= 0x2000) {
        poke(a, value);
    } else if (a & 0x100) {
        _kbd.command(value);
        _cpu.rst55 = _kbd.interrupt();
    } else {
        _kbd.writeData(value);
    }
}

uint8_t Sdk85::input(uint8_t port) {
    if (port < 4) return _romPorts[port];
    if (port >= 0x20 && port < 0x28) return _io[0].read(port & 7);
    if (port >= 0x28 && port < 0x30 && expandedRam) return _io[1].read(port & 7);
    return 0xFF;
}

void Sdk85::output(uint8_t port, uint8_t value) {
    if (port < 4) _romPorts[port] = value;
    else if (port >= 0x20 && port < 0x28) _io[0].write(port & 7, value);
    else if (port >= 0x28 && port < 0x30 && expandedRam) _io[1].write(port & 7, value);
}

void Sdk85::tick(uint32_t cycles) {
    _cycles += cycles;
    _io[1].tick(cycles);
    if (_io[0].tick(cycles) && !_inMonitor) _cpu.trap = true; // wired to TIMER OUT
}

void Sdk85::run(uint32_t microseconds) {
    const uint64_t thousandths = uint64_t(microseconds) * 3072 + _partialCycle;
    _target += thousandths / 1000;
    _partialCycle = thousandths % 1000;
    _cpu.sid = sid;
    while (_cycles < _target) {
        if (_inMonitor) {
            tick(uint32_t(_target - _cycles));
            break;
        }
        if (_cpu.pc >= kRomEnd && _stepping) { // the step is over
            _stepping = false;
            saveRegisters();
            _inMonitor = true;
            start(StepAddress, AddressField);
        } else if (_cpu.pc < kRomEnd && !_cpu.halted && !_cpu.interruptPending()) {
            romRoutine();
        } else {
            tick(_cpu.step());
        }
    }
}

Sdk85::Registers Sdk85::registers() const {
    if (_inMonitor)
        return {saved(PSAV), uint16_t(_ram[0][BSAV] << 8 | _ram[0][CSAV]),
                uint16_t(_ram[0][DSAV] << 8 | _ram[0][ESAV]), uint16_t(_ram[0][HSAV] << 8 | _ram[0][LSAV]),
                saved(SSAV), _ram[0][ASAV], _ram[0][FSAV]};
    return {_cpu.pc, _cpu.pair(Cpu::BC), _cpu.pair(Cpu::DE), _cpu.pair(Cpu::HL), _cpu.sp, _cpu.r[Cpu::A], _cpu.flags};
}

// --- Built-in monitor ------------------------------------------------------

void Sdk85::save(uint8_t at, uint16_t v) {
    _ram[0][at] = uint8_t(v);
    _ram[0][at + 1] = v >> 8;
}

void Sdk85::saveRegisters() {
    save(ESAV, _cpu.pair(Cpu::DE));
    save(CSAV, _cpu.pair(Cpu::BC));
    save(LSAV, _cpu.pair(Cpu::HL));
    _ram[0][FSAV] = _cpu.flags;
    _ram[0][ASAV] = _cpu.r[Cpu::A];
    _ram[0][ISAV] = _cpu.rim() & 0x0F;
    save(PSAV, _cpu.pc);
    save(SSAV, _cpu.sp);
}

void Sdk85::restoreRegisters() {
    _cpu.setPair(Cpu::DE, saved(ESAV));
    _cpu.setPair(Cpu::BC, saved(CSAV));
    _cpu.setPair(Cpu::HL, saved(LSAV));
    _cpu.flags = _ram[0][FSAV];
    _cpu.r[Cpu::A] = _ram[0][ASAV];
    _cpu.interruptsEnabled = _ram[0][ISAV] & 0x08;
    _cpu.mask = _ram[0][ISAV] & 0x07;
    _cpu.pc = saved(PSAV);
    _cpu.sp = saved(SSAV);
    _cpu.halted = _cpu.rst75 = _cpu.trap = false;
}

// The real monitor leaves the registers undefined after a reset. Here they are
// ready to run a program at $2000.
void Sdk85::coldStart() {
    memset(_cpu.r, 0, sizeof _cpu.r);
    _cpu.flags = 0;
    _cpu.pc = kUserStart;
    _cpu.sp = kUserStack;
    _message[0] = 0;
    signOn();
}

void Sdk85::signOn() {
    static const uint8_t address[] = {Blank, Blank, 8, 0}, data[] = {8, 5};
    saveRegisters();
    _ram[0][IBUFF] = kNoKey;
    _stepping = false;
    _inMonitor = true;
    _state = Command;
    show(AddressField, address, false);
    show(DataField, data, false);
    _kbd.display[0] = uint8_t(~kDash);
}

void Sdk85::setStart(uint16_t addr) { save(PSAV, addr); }

void Sdk85::show(Field f, const uint8_t *characters, bool point) {
    uint8_t *out = &_kbd.display[f == AddressField ? 0 : 4];
    const int count = f == AddressField ? 4 : 2;
    for (int i = 0; i < count; i++)
        out[i] = uint8_t(~(kCharacters[characters[i]] | (point && i == count - 1 ? kPoint : 0)));
}

void Sdk85::showHex(Field f, uint16_t v, bool point) {
    const uint8_t digits[4] = {uint8_t(v >> 12), uint8_t(v >> 8 & 15), uint8_t(v >> 4 & 15), uint8_t(v & 15)};
    show(f, f == AddressField ? digits : digits + 2, point);
}

// Ends a command: a dash, after "Err" if it failed.
void Sdk85::waitForCommand(bool error) {
    static const uint8_t blank[] = {Blank, Blank, Blank, Blank}, err[] = {Blank, 0xE, CharR, CharR};
    _state = Command;
    show(AddressField, error ? err : blank, false);
    show(DataField, blank, false);
    _kbd.display[0] = uint8_t(~kDash);
}

void Sdk85::start(State s, Field f) {
    static const uint8_t blank[] = {Blank, Blank, Blank, Blank};
    _state = s;
    _value = 0;
    _typed = false;
    if (s == GoAddress || s == StepAddress) {
        showPc();
    } else if (s == SubstData) {
        showSubst();
    } else if (s == ExamData) {
        showRegister();
    } else {
        show(f, blank, true);
        show(DataField, blank, false);
    }
}

void Sdk85::showPc() {
    showHex(AddressField, saved(PSAV), true);
    showHex(DataField, peek(saved(PSAV)), false);
}

void Sdk85::showSubst() {
    showHex(AddressField, saved(CURAD), false);
    showHex(DataField, peek(saved(CURAD)), true);
}

void Sdk85::showRegister() {
    show(AddressField, kRegisters[_register].name, false);
    showHex(DataField, _ram[0][kRegisters[_register].at], true);
}

void Sdk85::showEntry(Field f) {
    static const uint8_t blank[] = {Blank, Blank};
    showHex(f, _value, true);
    if (f == AddressField) show(DataField, blank, false);
}

void Sdk85::monitorKey(uint8_t key) {
    const bool inData = _state == SubstData || _state == ExamData;
    if (_state == Command) {
        switch (key) {
        case Go: start(GoAddress, AddressField); break;
        case SubstMem: start(SubstAddress, AddressField); break;
        case ExamReg: start(ExamSelect, AddressField); break;
        case SingleStep: start(StepAddress, AddressField); break;
        default: waitForCommand(true);
        }
        return;
    }
    if (_state == ExamSelect) {
        for (_register = 0; _register < kRegisterCount; _register++)
            if (kRegisters[_register].key == key) return start(ExamData, DataField);
        return waitForCommand(true);
    }
    if (key < 0x10) {
        _value = uint16_t(_value << 4 | key);
        _typed = true;
        return showEntry(inData ? DataField : AddressField);
    }
    if (key != Next && key != Exec) return waitForCommand(true);

    switch (_state) {
    case SubstAddress:
        if (!_typed) return waitForCommand(true);
        if (key == Exec) return waitForCommand();
        save(CURAD, _value);
        start(SubstData, DataField);
        break;
    case SubstData:
        if (_typed && (!poke(saved(CURAD), uint8_t(_value)))) return waitForCommand(true);
        save(CURAD, saved(CURAD) + 1);
        if (key == Exec) return waitForCommand();
        start(SubstData, DataField);
        break;
    case ExamData:
        if (_typed) _ram[0][kRegisters[_register].at] = uint8_t(_value);
        if (key == Exec || ++_register == kRegisterCount) return waitForCommand();
        start(ExamData, DataField);
        break;
    case GoAddress: {
        static const uint8_t running[] = {0xE, Blank, Blank, Blank}, blank[] = {Blank, Blank};
        if (key != Exec) return waitForCommand(true);
        if (_typed) save(PSAV, _value);
        _message[0] = 0;
        show(AddressField, running, false);
        show(DataField, blank, false);
        restoreRegisters();
        _inMonitor = false;
        break;
    }
    case StepAddress:
        if (_typed) save(PSAV, _value);
        if (key == Exec) return waitForCommand();
        step();
        break;
    default: break;
    }
}

// Runs one instruction. If it calls a ROM routine, run() finishes that too.
void Sdk85::step() {
    _message[0] = 0;
    restoreRegisters();
    _inMonitor = false;
    _stepping = true;
    tick(_cpu.step());
}

const char *Sdk85::prompt() const {
    switch (_state) {
    case SubstAddress: return "Substitute memory: address, NEXT";
    case SubstData: return "Substitute memory: byte, NEXT";
    case ExamSelect: return "Examine: pick a register key";
    case ExamData: return "Examine: new value, NEXT";
    case GoAddress: return "Go: press EXEC to run";
    case StepAddress: return "Single step: NEXT steps, EXEC ends";
    default: return "Monitor: ready for a command";
    }
}

// --- ROM routines ----------------------------------------------------------

void Sdk85::returnFromRoutine(uint32_t cycles) {
    _cpu.pc = _cpu.pop();
    tick(cycles + 10);
}

void Sdk85::print(uint8_t c) {
    ttyOut.push(c & 0x7F);
    tick(3000); // much faster than 110 baud, but never faster than the queue empties
}

void Sdk85::stopAt(const char *what, uint16_t at) {
    snprintf(_message, sizeof _message, "%s at $%04X", what, at);
    signOn();
}

// HXDSP: the digits of a word, one per byte, in the output buffer
void Sdk85::expandHex(uint16_t v) {
    for (int i = 0; i < 4; i++) _ram[0][OBUFF + i] = v >> (12 - 4 * i) & 0x0F;
    _cpu.setPair(Cpu::HL, 0x2000 | OBUFF);
}

// OUTPT: characters at HL to the field chosen by A, with a point if B is 1.
// It uses up the registers in the way the listing shows.
void Sdk85::outputCharacters() {
    const Field f = _cpu.r[Cpu::A] & 1 ? DataField : AddressField;
    const int count = f == DataField ? 2 : 4;
    const uint16_t from = _cpu.pair(Cpu::HL);
    uint8_t characters[4];
    for (int i = 0; i < count; i++) {
        const uint8_t c = peek(from + i);
        characters[i] = c < sizeof kCharacters ? c : uint8_t(Blank);
    }
    _cpu.r[Cpu::B]--;
    show(f, characters, _cpu.r[Cpu::B] == 0);
    _cpu.r[Cpu::C] = 0;
    _cpu.setPair(Cpu::DE, DSPTB + characters[count - 1]);
    _cpu.setPair(Cpu::HL, from + count);
}

void Sdk85::romRoutine() {
    const uint16_t pc = _cpu.pc;
    uint8_t &a = _cpu.r[Cpu::A];
    switch (pc) {
    case 0x0000: coldStart(); break; // RST 0
    case 0x0008:                     // RST 1
        _cpu.pc = _cpu.pop();
        stopAt("RST 1", _cpu.pc - 1);
        break;
    case 0x0024: // TRAP, which the monitor uses to single step
        _cpu.pc = _cpu.pop();
        snprintf(_message, sizeof _message, "Timer interrupt (TRAP) at $%04X", _cpu.pc);
        _io[0].write(0, 0x40);
        _stepping = true; // stops as if this had been a step
        break;

    // These continue in RAM.
    case 0x0028: _cpu.pc = 0x2000 | VECTORS; tick(10); break;        // RST 5
    case 0x0030: _cpu.pc = 0x2000 | (VECTORS + 3); tick(10); break;  // RST 6
    case 0x0034: _cpu.pc = 0x2000 | (VECTORS + 6); tick(10); break;  // RST 6.5
    case 0x0038: _cpu.pc = 0x2000 | (VECTORS + 9); tick(10); break;  // RST 7
    case 0x003C: _cpu.pc = 0x2000 | (VECTORS + 12); tick(10); break; // RST 7.5

    case 0x002C: // RST 5.5: a key
        _ram[0][IBUFF] = _kbd.popKey() & 0x3F;
        _cpu.rst55 = _kbd.interrupt();
        returnFromRoutine(100);
        break;
    case RDKBD:
        // The real routine only gets keys through RST 5.5. This one also works
        // if the program forgot to unmask it.
        if (_ram[0][IBUFF] & kNoKey) {
            if (!_kbd.interrupt()) {
                _cpu.interruptsEnabled = true;
                tick(1000);
                break;
            }
            _ram[0][IBUFF] = _kbd.popKey() & 0x3F;
            _cpu.rst55 = _kbd.interrupt();
        }
        a = _ram[0][IBUFF];
        _ram[0][IBUFF] = kNoKey;
        _cpu.setPair(Cpu::HL, 0x2000 | IBUFF);
        _cpu.interruptsEnabled = false;
        returnFromRoutine(60);
        break;

    case HXDSP:
        expandHex(_cpu.pair(Cpu::DE));
        returnFromRoutine(200);
        break;
    case OUTPT:
        outputCharacters();
        returnFromRoutine(600);
        break;
    case UPDAD_CURRENT: _cpu.setPair(Cpu::DE, saved(CURAD)); // fall through
    case UPDAD:
        expandHex(_cpu.pair(Cpu::DE));
        a = AddressField;
        outputCharacters();
        returnFromRoutine(800);
        break;
    case UPDDT_CURRENT: a = _ram[0][CURDT]; // fall through
    case UPDDT:
        expandHex(uint16_t(a << 8));
        a = DataField;
        outputCharacters();
        returnFromRoutine(600);
        break;
    case CLEAR: {
        static const uint8_t blank[] = {Blank, Blank, Blank, Blank};
        show(AddressField, blank, _cpu.r[Cpu::B] == 1);
        show(DataField, blank, false);
        returnFromRoutine(1200);
        break;
    }

    case DELAY: { // 24 T-states a count; in slices, so that interrupts work
        const uint16_t left = _cpu.pair(Cpu::DE);
        const uint16_t now = left == 0 || left > 64 ? 64 : left;
        _cpu.setPair(Cpu::DE, left - now);
        tick(24 * now);
        if (left != now) break;
        a = 0;
        _cpu.flags = Cpu::Z | Cpu::P;
        returnFromRoutine(0);
        break;
    }

    case CO:
        print(_cpu.r[Cpu::C]);
        returnFromRoutine(0);
        break;
    case CROUT:
        print('\r');
        print('\n');
        returnFromRoutine(0);
        break;
    case NMOUT: {
        static const char digits[] = "0123456789ABCDEF";
        print(digits[a >> 4]);
        print(digits[a & 0x0F]);
        returnFromRoutine(0);
        break;
    }
    case CI:
        if (ttyIn.empty()) {
            tick(1000);
            break;
        }
        a = ttyIn.pop() & 0x7F;
        returnFromRoutine(100);
        break;

    default: stopAt("No such ROM routine", pc);
    }
}

} // namespace retro
