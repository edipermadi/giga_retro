#include "sdk86.h"

#include <stdio.h>

namespace retro {
namespace {

// The monitor's RAM: the registers, in the order of Sdk86::Register
constexpr uint8_t kSaved = 0x2E;
// Where the interrupts enter the ROM, at segment FF00
constexpr uint16_t kStepEntry = 0x0664, kBreakEntry = 0x06D3;

constexpr uint8_t kPoint = 0x80;
const uint8_t kHex[16] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07,
                          0x7F, 0x6F, 0x77, 0x7C, 0x39, 0x5E, 0x79, 0x71};
const uint8_t kPrompt[4] = {0x40, 0, 0, 0};
const uint8_t kSignOn[4] = {0x40, 0, kHex[8], kHex[6]};
const uint8_t kVersion[4] = {0, 0, uint8_t(kHex[1] | kPoint), kHex[1]};
const uint8_t kRegisterEntry[4] = {0x50, 0, 0, 0};
const uint8_t kError[4] = {0x40, kHex[0xE], 0x50, 0x50};
const uint8_t kRunning[4] = {kHex[0xE], 0, 0, 0};
const uint8_t kAtBreakpoint[4] = {kHex[0xB], 0x50, 0, 0};
constexpr uint8_t kP = 0x73, kS = 0x6D, kI = 0x30, kL = 0x38;
const uint8_t kNames[Sdk86::kRegisters][2] = {
    {0, kHex[0xA]},   {0, kHex[0xB]},   {0, kHex[0xC]},   {0, kHex[0xD]}, {kS, kP},
    {kHex[0xB], kP},  {kS, kI},         {kHex[0xD], kI},  {kHex[0xC], kS}, {kHex[0xD], kS},
    {kS, kS},         {kHex[0xE], kS},  {kI, kP},         {kHex[0xF], kL},
};

} // namespace

// --- 8255 ------------------------------------------------------------------

// Nothing is connected, so inputs read high.
uint8_t I8255::read(uint8_t reg) const {
    switch (reg) {
    case 0: return _mode & 0x10 ? 0xFF : _latches[0];
    case 1: return _mode & 0x02 ? 0xFF : _latches[1];
    case 2: return (_mode & 0x08 ? 0xF0 : _latches[2] & 0xF0) | (_mode & 0x01 ? 0x0F : _latches[2] & 0x0F);
    default: return 0xFF;
    }
}

void I8255::write(uint8_t reg, uint8_t v) {
    if (reg < 3) {
        _latches[reg] = v;
    } else if (v & 0x80) {
        _mode = v;
        _latches[0] = _latches[1] = _latches[2] = 0;
    } else { // sets or clears one bit of port C
        const uint8_t bit = 1 << (v >> 1 & 7);
        _latches[2] = v & 1 ? _latches[2] | bit : _latches[2] & ~bit;
    }
}

// --- Board -----------------------------------------------------------------

Sdk86::Sdk86(const uint8_t *rom) : _rom(rom) { reset(); }

void Sdk86::reset() {
    _cpu.reset();
    _kbd = I8279();
    _ports[0].reset();
    _ports[1].reset();
    _sending = 0;
    _message[0] = 0;
    if (_rom) { // lets the monitor get ready, so that a program can be loaded
        for (int i = 0; i < 2000; i++) tick(_cpu.step());
        _target = _cycles;
    } else {
        coldStart();
    }
}

void Sdk86::press(uint8_t key) {
    if (key == Reset) return reset();
    _message[0] = 0;
    if (key == Intr) {
        if (!inMonitor()) _cpu.nmi();
    } else {
        _kbd.press(key);
    }
}

uint8_t Sdk86::peek(uint32_t a) const {
    if (a < (expandedRam ? 0x1000u : 0x800u)) return _ram[a];
    if (a >= kRomStart && a <= 0xFFFFF && _rom) return _rom[a - kRomStart];
    return 0xFF;
}

bool Sdk86::poke(uint32_t a, uint8_t value) {
    if (a >= (expandedRam ? 0x1000u : 0x800u)) return false;
    _ram[a] = value;
    return true;
}

// The 8279 and the serial port don't decode address bit 2.
uint8_t Sdk86::input(uint16_t port) {
    if (port >= 0xFFF8) return _ports[port & 1].read(port >> 1 & 3);
    switch (port & 0xFFFB) {
    case 0xFFE8: return _kbd.readData();
    case 0xFFEA: return _kbd.status();
    case 0xFFF0: return ttyIn.empty() ? 0 : ttyIn.pop();
    case 0xFFF2: return 0x80 | (_sending ? 0 : 0x05) | (ttyIn.empty() ? 0 : 0x02); // DSR, TxEMPTY, RxRDY, TxRDY
    default: return 0xFF;
    }
}

void Sdk86::output(uint16_t port, uint8_t value) {
    if (port >= 0xFFF8) return _ports[port & 1].write(port >> 1 & 3, value);
    switch (port & 0xFFFB) {
    case 0xFFE8: _kbd.writeData(value); break;
    case 0xFFEA: _kbd.command(value); break;
    case 0xFFF0:
        ttyOut.push(value & 0x7F);
        _sending = fastClock ? 10240 : 5120; // 10 bits at 4800 baud
        break;
    default: break;
    }
}

void Sdk86::tick(uint32_t cycles) {
    _cycles += cycles;
    _sending = _sending > cycles ? _sending - cycles : 0;
}

void Sdk86::run(uint32_t microseconds) {
    const uint64_t millionths = uint64_t(microseconds) * (fastClock ? 4915200 : 2457600) + _partialCycle;
    _target += millionths / 1000000;
    _partialCycle = millionths % 1000000;
    while (_cycles < _target) {
        if (_inMonitor) {
            if (_kbd.interrupt()) {
                monitorKey(_kbd.popKey());
            } else {
                tick(uint32_t(_target - _cycles));
            }
        } else if (!_rom && _cpu.pc() >= kRomStart && !_cpu.halted && !_cpu.nmiPending()) {
            romEntry(_cpu.pc());
        } else {
            tick(_cpu.step());
        }
    }
}

uint16_t Sdk86::registerValue(uint8_t r) const {
    static const uint8_t general[] = {I8086::AX, I8086::BX, I8086::CX, I8086::DX,
                                      I8086::SP, I8086::BP, I8086::SI, I8086::DI};
    static const uint8_t segments[] = {I8086::CS, I8086::DS, I8086::SS, I8086::ES};
    if (inMonitor()) return saved(r);
    if (r <= DI) return _cpu.regs[general[r]];
    if (r <= ES) return _cpu.sregs[segments[r - CS]];
    return r == IP ? _cpu.ip : _cpu.flags();
}

void Sdk86::setStart(uint16_t segment, uint16_t offset) {
    save(CS, segment);
    save(IP, offset);
}

// --- Built-in monitor ------------------------------------------------------
// Written to do what the original does with every key.

uint16_t Sdk86::word(Address a) const {
    return peek(a.physical()) | peek(I8086::physical(a.segment, a.offset + 1)) << 8;
}

void Sdk86::setWord(uint32_t at, uint16_t v) {
    poke(at, uint8_t(v));
    poke(at + 1, v >> 8);
}

uint16_t Sdk86::saved(uint8_t r) const { return word(uint32_t(kSaved + 2 * r)); }
void Sdk86::save(uint8_t r, uint16_t v) { setWord(kSaved + 2 * r, v); }

// AX, BX, CX, DX, BP, SI and DI keep what they were.
void Sdk86::coldStart() {
    static const uint8_t cleared[] = {CS, DS, SS, ES, IP, FL};
    for (uint8_t r : cleared) save(r, 0);
    save(SP, 0x100);
    for (uint32_t vector = 1; vector <= 3; vector++) {
        setWord(4 * vector, vector == 1 ? kStepEntry : kBreakEntry);
        setWord(4 * vector + 2, 0xFF00);
    }
    _breakpointSet = false;
    _inMonitor = true;
    _state = Command;
    show(AddressField, kSignOn);
    show(DataField, kVersion);
}

// The program has got to the ROM.
void Sdk86::romEntry(uint32_t pc) {
    if (pc == kKeypadRom + kStepEntry) {
        _cpu.popFrame();
        _cpu.setFlags(_cpu.flags() & ~I8086::Trap);
        if (_command != 3) return; // not our doing: goes on
        // A stepped INT 3 has got here too. The original would step through its
        // own ROM from there; this stops as if the program had been running.
        if (_cpu.pc() == kKeypadRom + kBreakEntry) return;
        enterMonitor();
        _stepped = true;
        showStart();
    } else if (pc == kKeypadRom + kBreakEntry) {
        _cpu.popFrame();
        const bool planned = _breakpointSet;
        const uint16_t before = _cpu.ip - 1;
        if (_breakpointSet) poke(_breakpoint.physical(), _replaced);
        _breakpointSet = false;
        const bool hit = planned && _breakpoint.physical() == I8086::physical(_cpu.sregs[I8086::CS], before);
        if (hit) _cpu.ip = before;
        enterMonitor();
        finish();
        if (hit) show(DataField, kAtBreakpoint);
        snprintf(_message, sizeof _message, "%s at %04X:%04X", hit ? "Breakpoint" : "Stopped", saved(CS), saved(IP));
    } else if (pc == 0xFFFF0 || pc == kKeypadRom || pc == kKeypadRom + 0x9C) {
        coldStart();
    } else {
        enterMonitor();
        finish();
        snprintf(_message, sizeof _message, "No such ROM routine at %04X:%04X", saved(CS), saved(IP));
    }
}

void Sdk86::enterMonitor() {
    uint16_t now[kRegisters];
    for (uint8_t r = 0; r < kRegisters; r++) now[r] = registerValue(r);
    for (uint8_t r = 0; r < kRegisters; r++) save(r, now[r]);
    _inMonitor = true;
}

void Sdk86::resume(bool trap) {
    static const uint8_t general[] = {AX, CX, DX, BX, SP, BP, SI, DI}; // in the 8086's order
    static const uint8_t segments[] = {ES, CS, SS, DS};
    save(FL, trap ? saved(FL) | I8086::Trap : saved(FL) & ~I8086::Trap);
    for (int i = 0; i < 8; i++) _cpu.regs[i] = saved(general[i]);
    for (int i = 0; i < 4; i++) _cpu.sregs[i] = saved(segments[i]);
    _cpu.ip = saved(IP);
    _cpu.setFlags(saved(FL));
    _cpu.halted = false;
    _inMonitor = false;
    if (trap) tick(_cpu.step()); // so that an interrupt doesn't come first
}

// Points light from the right.
void Sdk86::show(Field f, const uint8_t *characters, uint8_t points) {
    uint8_t *out = &_kbd.display[f == AddressField ? 4 : 0]; // the rightmost digit comes first
    for (int i = 0; i < 4; i++) out[i] = characters[3 - i] | (i < points ? kPoint : 0);
}

void Sdk86::blank(Field f, uint8_t points) {
    static const uint8_t dark[4] = {};
    show(f, dark, points);
}

void Sdk86::showWord(Field f, uint16_t v, uint8_t points, bool blankZeros) {
    uint8_t c[4];
    for (int i = 0; i < 4; i++) {
        const uint8_t digit = v >> (12 - 4 * i) & 0x0F;
        blankZeros = blankZeros && digit == 0 && i < 3;
        c[i] = blankZeros ? 0 : kHex[digit];
    }
    show(f, c, points);
}

void Sdk86::showByte(uint8_t v, uint8_t points) {
    const uint8_t c[4] = {0, 0, kHex[v >> 4], kHex[v & 0x0F]};
    show(DataField, c, points);
}

// --- Entering values

void Sdk86::startExpression(Field f, bool byte, uint8_t points, bool blankZeros) {
    _expression = {Expression::Operand, f, byte, blankZeros, true, points, 0, 0};
    _entering = true;
}

void Sdk86::showExpression(uint16_t v) {
    if (_expression.byte) showByte(uint8_t(v), _expression.points);
    else showWord(_expression.field, v, _expression.points, _expression.blankZeros);
}

Sdk86::Outcome Sdk86::expressionKey(uint8_t key) {
    Expression &e = _expression;
    if (e.step == Expression::Operand) {
        if (key == Reg) {
            show(e.field, kRegisterEntry, e.points);
            e.step = Expression::RegisterName;
            return More;
        }
        if (key > 0x0F) return Bad;
        e.value = 0;
        e.step = Expression::Digits;
    }
    if (e.step == Expression::RegisterName) {
        if (key >= kRegisters) return Bad;
        e.value = saved(key);
        e.step = Expression::AfterRegister;
        showExpression(e.value);
        return More;
    }
    if (e.step == Expression::Digits && key <= 0x0F) {
        e.value = uint16_t(e.value << 4 | key);
        showExpression(e.value);
        return More;
    }
    e.total = e.addition ? e.total + e.value : e.total - e.value;
    showExpression(e.total);
    if (key == Comma || key == Period || key == Colon) return Done;
    if (key != Plus && key != Minus) return Bad;
    e.addition = key == Plus;
    e.step = Expression::Operand;
    return More;
}

// [segment:]offset
Sdk86::Outcome Sdk86::addressKey(uint8_t key, uint16_t segment) {
    const Outcome outcome = expressionKey(key);
    if (outcome != Done) return outcome;
    if (key == Colon) {
        if (_hasSegment) return Bad;
        _hasSegment = true;
        _address.segment = _expression.total;
        startExpression(AddressField, false, _expression.points, true);
        return More;
    }
    if (!_hasSegment) _address.segment = segment;
    _address.offset = _expression.total;
    return Done;
}

void Sdk86::askAddress(State s, uint8_t points) {
    blank(AddressField, points);
    _state = s;
    _hasSegment = false;
    startExpression(AddressField, false, points, true);
}

void Sdk86::askPort(State s) {
    blank(AddressField, 1);
    _state = s;
    startExpression(AddressField, false, 1, true);
}

// --- Commands

void Sdk86::monitorKey(uint8_t key) {
    if (_state == Command ? commandKey(key) : stateKey(key)) return;
    show(AddressField, kError);
    blank(DataField);
    _state = Command;
}

void Sdk86::finish() {
    show(AddressField, kPrompt);
    blank(DataField);
    _state = Command;
}

bool Sdk86::commandKey(uint8_t key) {
    blank(AddressField);
    blank(DataField);
    _command = key;
    _stepped = false;
    switch (key) {
    case 0: case 7: askAddress(FirstAddress, 1); return true;
    case 1:
        blank(AddressField, 1);
        _state = SelectRegister;
        return true;
    case 2: case 3: showStart(); return true;
    case 4: case 8: askPort(InputPort); return true;
    case 5: case 9: askPort(OutputPort); return true;
    case 6: askAddress(MoveStart, 3); return true;
    default: return false;
    }
}

bool Sdk86::stateKey(uint8_t key) {
    Outcome outcome;
    switch (_state) {
    case MemoryData: return memoryKey(key);
    case SelectRegister:
        if (key >= kRegisters) return false;
        _register = key;
        _state = RegisterData;
        showRegister();
        return true;
    case RegisterData: return registerKey(key);
    case StartAddress: return startKey(key);
    case InputData:
        if (key == Period) finish();
        else if (key == Comma) showInput();
        else return false;
        return true;
    case OutputData: return outputKey(key);

    case InputPort: case OutputPort: case MoveEnd: outcome = expressionKey(key); break;
    case Breakpoint: case MoveTo: outcome = addressKey(key, _source.segment); break;
    default: outcome = addressKey(key, saved(CS)); break;
    }
    if (outcome != Done) return outcome == More;

    // The value is complete; these two end their commands.
    if (_state == Breakpoint || _state == MoveTo) {
        if (key != Period) return false;
        if (_state == Breakpoint) return setBreakpoint();
        if (!move()) return false;
        finish();
        return true;
    }
    if (key != Comma) return false;
    switch (_state) {
    case FirstAddress:
        _state = MemoryData;
        showMemory();
        return true;
    case InputPort: case OutputPort:
        _port = _expression.total;
        showWord(AddressField, _port, 0, true);
        if (_state == InputPort) {
            _state = InputData;
            showInput();
        } else {
            _state = OutputData;
            blank(DataField, 1);
            startExpression(DataField, !wide(), 1, false);
        }
        return true;
    case MoveStart:
        _source = _address;
        blank(AddressField, 2);
        _state = MoveEnd;
        startExpression(AddressField, false, 2, true);
        return true;
    default: // MoveEnd
        _end = _expression.total;
        if (_end < _source.offset) return false;
        askAddress(MoveTo, 1);
        return true;
    }
}

void Sdk86::showMemory() {
    showWord(AddressField, _address.offset, 0, true);
    if (wide()) showWord(DataField, word(_address), 1, false);
    else showByte(peek(_address.physical()), 1);
    _entering = false;
}

bool Sdk86::memoryKey(uint8_t key) {
    if (_entering || (key != Comma && key != Period)) {
        if (!_entering) startExpression(DataField, !wide(), 1, false);
        const Outcome outcome = expressionKey(key);
        if (outcome != Done) return outcome == More;
        if (key == Colon) return false;
        const uint16_t v = _expression.total;
        poke(_address.physical(), uint8_t(v));
        if (wide()) poke(I8086::physical(_address.segment, _address.offset + 1), v >> 8);
        if (wide() ? word(_address) != v : peek(_address.physical()) != uint8_t(v)) return false;
    }
    if (key == Period) {
        finish();
    } else {
        _address.offset += wide() ? 2 : 1;
        showMemory();
    }
    return true;
}

void Sdk86::showRegister() {
    const uint8_t name[4] = {0, 0, kNames[_register][0], kNames[_register][1]};
    show(AddressField, name);
    showWord(DataField, saved(_register), 1, false);
    _entering = false;
}

bool Sdk86::registerKey(uint8_t key) {
    if (_entering || (key != Comma && key != Period)) {
        if (!_entering) startExpression(DataField, false, 1, false);
        const Outcome outcome = expressionKey(key);
        if (outcome != Done) return outcome == More;
        if (key == Colon) return false;
        save(_register, _expression.total);
    }
    if (key == Period || ++_register == kRegisters) finish();
    else showRegister();
    return true;
}

// GO and ST begin with the instruction that would run next.
void Sdk86::showStart() {
    _state = StartAddress;
    _address = {saved(CS), saved(IP)};
    showWord(AddressField, _address.offset, 1, true);
    showByte(peek(_address.physical()), 0);
    _entering = false;
}

bool Sdk86::startKey(uint8_t key) {
    if (_entering || (key != Comma && key != Period)) {
        if (!_entering) {
            askAddress(StartAddress, 1);
            blank(DataField);
        }
        const Outcome outcome = addressKey(key, saved(CS));
        if (outcome != Done) return outcome == More;
    }
    if (_command == 3) { // ST
        if (key == Period) {
            if (_stepped) finish();
            return _stepped; // the original wants at least one step
        }
        save(CS, _address.segment);
        save(IP, _address.offset);
        resume(true);
    } else if (key == Period) {
        go(_address);
    } else {
        _source = _address;
        askAddress(Breakpoint, 1);
        blank(DataField);
    }
    return true;
}

bool Sdk86::setBreakpoint() {
    _breakpoint = _address;
    _replaced = peek(_breakpoint.physical());
    poke(_breakpoint.physical(), 0xCC);
    if (peek(_breakpoint.physical()) != 0xCC) return false;
    _breakpointSet = true;
    go(_source);
    return true;
}

void Sdk86::go(Address from) {
    show(AddressField, kRunning);
    blank(DataField);
    _state = Command;
    save(CS, from.segment);
    save(IP, from.offset);
    resume(false);
}

void Sdk86::showInput() {
    const uint8_t lo = input(_port);
    if (wide()) showWord(DataField, lo | input(_port + 1) << 8, 0, false);
    else showByte(lo, 0);
}

bool Sdk86::outputKey(uint8_t key) {
    if (!_entering) {
        if (key == Period) {
            finish();
            return true;
        }
        startExpression(DataField, !wide(), 1, false);
    }
    const Outcome outcome = expressionKey(key);
    if (outcome != Done) return outcome == More;
    if (key == Colon) return false;
    output(_port, uint8_t(_expression.total));
    if (wide()) output(_port + 1, _expression.total >> 8);
    if (key == Period) {
        finish();
    } else {
        blank(DataField, 1);
        _entering = false;
    }
    return true;
}

// One byte at a time, so a block moved up by one byte fills the memory.
bool Sdk86::move() {
    Address to = _address;
    for (Address from = _source;; from.offset++, to.offset++) {
        const uint8_t v = peek(from.physical());
        poke(to.physical(), v);
        if (peek(to.physical()) != peek(from.physical())) return false;
        if (from.offset == _end) return true;
    }
}

Sdk86::Address Sdk86::codeAddress() const {
    if (_inMonitor && _state == MemoryData) return _address;
    return {registerValue(CS), registerValue(IP)};
}

uint8_t Sdk86::codeByte(uint32_t addr) const {
    addr &= 0xFFFFF;
    return _breakpointSet && addr == _breakpoint.physical() ? _replaced : peek(addr);
}

const char *Sdk86::prompt() const {
    if (_rom) return "Monitor";
    static const char *const commands[] = {
        "EB: examine bytes", "ER: examine registers", "GO: run", "ST: single step",
        "IB: input a byte", "OB: output a byte", "MV: move memory", "EW: examine words",
        "IW: input a word", "OW: output a word"};
    switch (_state) {
    case Command: return "Monitor: ready for a command";
    case SelectRegister: return "ER: press a register key";
    case FirstAddress: return wide() ? "EW: address ," : "EB: address ,";
    case MemoryData: return wide() ? "EW: new word, or , for the next" : "EB: new byte, or , for the next";
    case RegisterData: return "ER: new value, or , for the next";
    case StartAddress: return _command == 3 ? "ST: , runs an instruction" : "GO: . runs, , sets a breakpoint";
    case Breakpoint: return "GO: breakpoint address .";
    case MoveStart: return "MV: first address ,";
    case MoveEnd: return "MV: last address ,";
    case MoveTo: return "MV: new address .";
    default: return commands[_command < 10 ? _command : 0];
    }
}

} // namespace retro
