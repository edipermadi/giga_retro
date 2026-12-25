#include "armtrainer.h"

#include <stdio.h>
#include <string.h>

namespace retro {
namespace {

constexpr uint8_t kPoint = 0x80;
const uint8_t kHex[16] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07,
                          0x7F, 0x6F, 0x77, 0x7C, 0x39, 0x5E, 0x79, 0x71};
constexpr uint32_t kPorts = 0x40000000, kPortsSize = 0x18, kNothing = 0xFFFFFFFF;
constexpr uint32_t kReturn = 0xFFFFFFFE; // where BX LR ends up in the main program

const char *registerName(int r) {
    static const char *const names[] = {"R0", "R1", "R2",  "R3",  "R4",  "R5", "R6", "R7",
                                        "R8", "R9", "R10", "R11", "R12", "SP", "LR", "PC"};
    return names[r];
}

} // namespace

ArmTrainer::ArmTrainer() { reset(); }

void ArmTrainer::reset() {
    _running = _stepping = false;
    while (!_keys.empty()) _keys.pop();
    _speakerOn = false;
    _speaker.set(true, _now);
    _cpu.reset();
    prepare(kStart);
    showAddress(kStart);
}

void ArmTrainer::prepare(uint32_t start) {
    _cpu.it = 0;
    _cpu.r[13] = kRamSize;
    _cpu.r[14] = kReturn | 1;
    _cpu.r[15] = _start = start & ~1u;
}

bool ArmTrainer::poke(uint32_t addr, uint8_t value) {
    if (addr >= kRamSize) return false;
    _ram[addr] = value;
    return true;
}

void ArmTrainer::setStart(uint16_t segment, uint16_t offset) {
    const uint32_t start = (uint32_t(segment) << 4) + offset;
    prepare(start);
    showAddress(start);
}

// --- Memory and ports ------------------------------------------------------

bool ArmTrainer::read(uint32_t addr, int size, uint32_t &value) {
    value = 0;
    if (addr <= kRamSize - uint32_t(size)) {
        for (int i = 0; i < size; i++) value |= uint32_t(_ram[addr + uint32_t(i)]) << (8 * i);
        return true;
    }
    const uint32_t reg = addr - kPorts;
    if (reg < 8 && reg + uint32_t(size) <= 8) {
        for (int i = 0; i < size; i++) value |= uint32_t(_display[reg + uint32_t(i)]) << (8 * i);
        return true;
    }
    if (reg >= kPortsSize || reg & 3) return false;
    if (!readPort(reg, value)) return false;
    if (size < 4) value &= size == 2 ? 0xFFFF : 0xFF;
    return true;
}

bool ArmTrainer::readPort(uint32_t reg, uint32_t &value) {
    switch (reg) {
    case 0x08: value = _keys.empty() ? kNothing : _keys.pop(); break;
    case 0x0C: value = ttyIn.empty() ? kNothing : ttyIn.pop(); break;
    case 0x10: value = _speakerOn; break;
    default: value = uint32_t(_now / (kClock / 1000000));
    }
    return true;
}

bool ArmTrainer::write(uint32_t addr, int size, uint32_t value) {
    if (addr <= kRamSize - uint32_t(size)) {
        for (int i = 0; i < size; i++) _ram[addr + uint32_t(i)] = uint8_t(value >> (8 * i));
        return true;
    }
    const uint32_t reg = addr - kPorts;
    if (reg < 8 && reg + uint32_t(size) <= 8) {
        for (int i = 0; i < size; i++) _display[reg + uint32_t(i)] = uint8_t(value >> (8 * i));
        _drawn = true;
        return true;
    }
    if (reg == 0x0C) {
        send(uint8_t(value));
        return true;
    }
    if (reg == 0x10) {
        _speakerOn = value & 1;
        _speaker.set(!_speakerOn, _now);
        return true;
    }
    return false;
}

// The processor waits while it goes out, at 9600 baud.
void ArmTrainer::send(uint8_t c) {
    ttyOut.push(c & 0x7F);
    _now += kClock / 960;
}

// --- Running ---------------------------------------------------------------

void ArmTrainer::run(uint32_t microseconds) {
    _target += uint64_t(microseconds) * (kClock / 1000000);
    while (_running && _now < _target) execute();
    if (!_running && _now < _target) _now = _target;
    _speaker.advance(_now < _target ? _now : _target); // a wait can be longer
}

void ArmTrainer::resume(bool step) {
    _status[0] = 0;
    _target = _now;
    _running = true;
    _stepping = step;
    _drawn = false;
    _cpu.r[15] &= ~1u;
    if (peek(_cpu.r[15] + 1) == 0xBE && _cpu.r[15] != _start) _cpu.r[15] += 2; // goes on after a breakpoint
    if (step) return execute();
    memset(_display, 0, sizeof _display);
}

void ArmTrainer::execute() {
    const uint32_t at = _cpu.r[15];
    const uint8_t it = _cpu.it;
    _now += _cpu.step() * (fastClock ? 1 : 2);
    switch (_cpu.event) {
    case CortexM3::None: break;
    case CortexM3::Service:
        if (_cpu.number > 5) {
            _cpu.r[15] = at;
            _cpu.it = it;
            return stop("There is no SVC %02X", _cpu.number);
        }
        if (!service(_cpu.number)) { // again, until there is a key
            _cpu.r[15] = at;
            _cpu.it = it;
            _now += kClock / 1000;
            return;
        }
        if (!_running) return;
        break;
    case CortexM3::Sleep: _now += kClock / 1000 - _now % (kClock / 1000); break;
    case CortexM3::Breakpoint: return stop("Breakpoint at %04X", at);
    case CortexM3::Undefined: return stop("Undefined instruction at %04X", at);
    case CortexM3::NoMemory: return stop("There is nothing at %08X", _cpu.number);
    case CortexM3::Unaligned: return stop("Not a multiple of 4: %08X", _cpu.number);
    case CortexM3::NotThumb: return stop("Jump to an even address, %04X", _cpu.number);
    }
    if (_cpu.r[15] == kReturn) return end();
    if (_stepping) stop("Next is %04X, STEP or GO", _cpu.r[15]);
}

bool ArmTrainer::service(uint32_t number) {
    uint32_t &r0 = _cpu.r[0];
    switch (number) {
    case 0: end(); break;
    case 1:
        showHex(0, kDigits, r0, false);
        _drawn = true;
        break;
    case 2:
        if (_keys.empty()) return false;
        r0 = _keys.pop();
        break;
    case 3: send(uint8_t(r0)); break;
    case 4: r0 = ttyIn.empty() ? kNothing : ttyIn.pop(); break;
    default:
        if (!_stepping) _now += uint64_t(r0) * (kClock / 1000);
    }
    return true;
}

void ArmTrainer::stop(const char *format, uint32_t value) {
    _running = _stepping = false;
    if (_target < _now) _target = _now;
    showAddress(_cpu.r[15]);
    snprintf(_status, sizeof _status, format, unsigned(value));
}

// Leaves what the program showed on the display, until the next key.
void ArmTrainer::end() {
    const bool drawn = _drawn;
    uint8_t shown[kDigits];
    memcpy(shown, _display, sizeof shown);
    prepare(_start);
    stop("Program ended, GO runs it again", 0);
    if (!drawn) return;
    memcpy(_display, shown, sizeof shown);
    _view = Program;
}

// --- Monitor ---------------------------------------------------------------

uint16_t ArmTrainer::codeAddress() const {
    return !_running && (_view == Address || _view == Data) ? _address & ~1 : uint16_t(_cpu.r[15]);
}

void ArmTrainer::press(uint8_t key) {
    if (key == Reset) {
        reset();
    } else if (key == Stop) {
        if (!_running) return;
        if (_now > _target) _now = _target; // no need to wait on
        stop("Stopped at %04X", _cpu.r[15]);
    } else if (_running) {
        _keys.push(key);
    } else {
        monitorKey(key);
    }
}

void ArmTrainer::monitorKey(uint8_t key) {
    if (key == Go || key == Step) {
        // An address that was just typed is where to start.
        if (_view == Address && _address != _cpu.r[15]) prepare(_address);
        return resume(key == Step);
    }
    if (_view == Program) showAddress(_cpu.r[15]);
    switch (key) {
    case Mem: _view = Address; break;
    case Reg: _view = WhichRegister; break;
    case Plus: case Minus: {
        const int by = key == Plus ? 1 : -1;
        if (_view == Address) {
            _address &= ~1;
            _view = Data;
        } else if (_view == Data) {
            _address = uint16_t(_address + 2 * by);
        } else if (_view == Register) {
            _register = uint8_t((_register + by) & 15);
        }
        break;
    }
    default:
        switch (_view) {
        case Address: _address = uint16_t(_address << 4 | key); break;
        case Data: {
            const uint32_t value = uint32_t(peek(_address) | peek(_address + 1u) << 8) << 4 | key;
            poke(_address, uint8_t(value));
            poke(_address + 1u, uint8_t(value >> 8));
            break;
        }
        case WhichRegister:
            _register = key;
            _view = Register;
            break;
        default: {
            uint32_t &r = _cpu.r[_register];
            r = r << 4 | key;
        }
        }
    }
    show();
}

void ArmTrainer::showAddress(uint32_t at) {
    _address = uint16_t(at);
    _view = Address;
    show();
}

// The points mark what the digits change.
void ArmTrainer::show() {
    if (_view == Address || _view == Data) {
        const uint32_t at = _address & ~1u;
        showHex(0, 4, _address, _view == Address);
        showHex(4, 4, uint32_t(peek(at) | peek(at + 1) << 8), _view == Data);
        snprintf(_status, sizeof _status, "%s",
                 _view == Address ? "Digits set the address, + the data" : "Digits set the data, + the next");
    } else if (_view == WhichRegister) {
        static const uint8_t reg[kDigits] = {0x50, 0, 0, 0, 0, 0, 0, 0};
        memcpy(_display, reg, sizeof reg);
        snprintf(_status, sizeof _status, "Which register? 0-F; D SP, E LR, F PC");
    } else {
        showHex(0, kDigits, _cpu.r[_register], true);
        snprintf(_status, sizeof _status, "%s: digits set it, + the next", registerName(_register));
    }
}

void ArmTrainer::showHex(int first, int count, uint32_t value, bool points) {
    for (int i = count - 1; i >= 0; i--, value >>= 4)
        _display[first + i] = kHex[value & 15] | (points ? kPoint : 0);
}

} // namespace retro
