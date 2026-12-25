#include "i8086.h"

namespace retro {

void I8086::reset() {
    sregs[ES] = sregs[SS] = sregs[DS] = 0;
    sregs[CS] = 0xFFFF;
    ip = 0;
    _flags = kFlagsFixed;
    halted = _nmi = _inhibit = false;
}

// --- Registers and memory --------------------------------------------------

void I8086::setReg8(uint8_t r, uint8_t v) {
    if (r < 4) regs[r] = (regs[r] & 0xFF00) | v;
    else regs[r - 4] = (regs[r - 4] & 0x00FF) | v << 8;
}

void I8086::setReg(uint8_t r, bool word, uint16_t v) {
    if (word) regs[r] = v;
    else setReg8(r, uint8_t(v));
}

// The offset wraps around within the segment.
uint16_t I8086::load(uint8_t segment, uint16_t offset, bool word) {
    const uint8_t lo = _bus.read(physical(sregs[segment], offset));
    return word ? lo | _bus.read(physical(sregs[segment], offset + 1)) << 8 : lo;
}

void I8086::store(uint8_t segment, uint16_t offset, bool word, uint16_t v) {
    _bus.write(physical(sregs[segment], offset), uint8_t(v));
    if (word) _bus.write(physical(sregs[segment], offset + 1), v >> 8);
}

uint16_t I8086::fetch(bool word) {
    const uint16_t v = load(CS, ip, word);
    ip += word ? 2 : 1;
    return v;
}

void I8086::push(uint16_t v) {
    regs[SP] -= 2;
    store(SS, regs[SP], true, v);
}

// PUSH SP stores the already decremented value.
void I8086::pushRegister(uint8_t r) { push(r == SP ? uint16_t(regs[SP] - 2) : regs[r]); }

uint16_t I8086::pop() {
    const uint16_t v = load(SS, regs[SP], true);
    regs[SP] += 2;
    return v;
}

I8086::Operand I8086::operand() {
    const uint8_t b = uint8_t(fetch(false));
    const uint8_t mode = b >> 6;
    Operand o = {uint8_t(b >> 3 & 7), uint8_t(b & 7), mode != 3, DS, 0, 0};
    if (!o.memory) return o;
    switch (o.rm) {
    case 0: o.offset = regs[BX] + regs[SI], o.cycles = 7; break;
    case 1: o.offset = regs[BX] + regs[DI], o.cycles = 8; break;
    case 2: o.offset = regs[BP] + regs[SI], o.segment = SS, o.cycles = 8; break;
    case 3: o.offset = regs[BP] + regs[DI], o.segment = SS, o.cycles = 7; break;
    case 4: o.offset = regs[SI], o.cycles = 5; break;
    case 5: o.offset = regs[DI], o.cycles = 5; break;
    case 6:
        if (mode == 0) o.offset = fetch(true), o.cycles = 6;
        else o.offset = regs[BP], o.segment = SS, o.cycles = 5;
        break;
    default: o.offset = regs[BX], o.cycles = 5; break;
    }
    if (mode == 1) o.offset += fetchSigned();
    if (mode == 2) o.offset += fetch(true);
    if (mode != 0) o.cycles += 4;
    if (_override != kNoOverride) {
        o.segment = _override;
        o.cycles += 2;
    }
    return o;
}

void I8086::set(const Operand &o, bool word, uint16_t v) {
    if (o.memory) store(o.segment, o.offset, word, v);
    else setReg(o.rm, word, v);
}

// --- Arithmetic ------------------------------------------------------------

void I8086::setSZP(uint16_t v, bool word) {
    if (!word) v &= 0xFF;
    setFlag(Zero, v == 0);
    setFlag(Sign, v & (word ? 0x8000 : 0x80));
    uint8_t p = uint8_t(v);
    p ^= p >> 4;
    p ^= p >> 2;
    p ^= p >> 1;
    setFlag(Parity, !(p & 1));
}

// ADD OR ADC SBB AND SUB XOR CMP
uint16_t I8086::alu(uint8_t op, uint16_t left, uint16_t right, bool word) {
    const uint32_t mask = word ? 0xFFFF : 0xFF, sign = word ? 0x8000 : 0x80;
    const uint32_t a = left & mask, b = right & mask;
    uint32_t r;
    switch (op) {
    case 0: case 2:
        r = a + b + (op == 2 && flag(Carry));
        setFlag(Carry, r > mask);
        setFlag(Overflow, (r ^ a) & (r ^ b) & sign);
        setFlag(Aux, (a ^ b ^ r) & 0x10);
        break;
    case 3: case 5: case 7: {
        const uint32_t borrow = op == 3 && flag(Carry);
        r = a - b - borrow;
        setFlag(Carry, a < b + borrow);
        setFlag(Overflow, (a ^ b) & (a ^ r) & sign);
        setFlag(Aux, (a ^ b ^ r) & 0x10);
        break;
    }
    default:
        r = op == 1 ? a | b : op == 4 ? a & b : a ^ b;
        _flags &= ~(Carry | Overflow | Aux);
    }
    setSZP(uint16_t(r), word);
    return uint16_t(r & mask);
}

uint16_t I8086::increment(uint16_t v, bool down, bool word) {
    const bool carry = flag(Carry);
    const uint16_t r = alu(down ? 5 : 0, v, 1, word);
    setFlag(Carry, carry);
    return r;
}

// ROL ROR RCL RCR SHL SHR SETMO SAR. The 8086 doesn't limit the count.
uint16_t I8086::shift(uint8_t op, uint16_t v, uint8_t count, bool word) {
    if (count == 0) return v;
    const uint16_t mask = word ? 0xFFFF : 0xFF, msb = word ? 0x8000 : 0x80;
    v &= mask;
    bool carry = flag(Carry), overflow = false;
    while (count--) {
        const bool in = carry;
        if (op == 6) {
            v = mask;
            carry = overflow = false;
        } else if (op & 1) { // right
            carry = v & 1;
            const uint16_t top = v & msb;
            v >>= 1;
            if (op == 1 ? carry : op == 3 ? in : op == 7 && top) v |= msb;
            overflow = op == 5 ? top : op == 7 ? false : bool(v & msb) != bool(v & msb >> 1);
        } else { // left
            carry = v & msb;
            v = (v << 1 | (op == 0 ? carry : op == 2 && in)) & mask;
            overflow = bool(v & msb) != carry;
        }
    }
    setFlag(Carry, carry);
    setFlag(Overflow, overflow);
    if (op >= 4) {
        setSZP(v, word);
        setFlag(Aux, false);
    }
    return v;
}

void I8086::decimalAdjust(bool subtract) { // DAA, DAS
    const uint8_t al = reg8(AX);
    const bool low = (al & 0x0F) > 9 || flag(Aux);
    const bool high = al > (flag(Aux) ? 0x9F : 0x99) || flag(Carry);
    const uint8_t fix = (low ? 0x06 : 0) + (high ? 0x60 : 0);
    const uint8_t r = subtract ? al - fix : al + fix;
    setFlag(Aux, low);
    setFlag(Carry, high);
    setReg8(AX, r);
    setSZP(r, false);
}

void I8086::asciiAdjust(bool subtract) { // AAA, AAS
    uint8_t al = reg8(AX);
    const bool adjust = (al & 0x0F) > 9 || flag(Aux);
    if (adjust) {
        al = subtract ? al - 6 : al + 6;
        setReg8(4, subtract ? reg8(4) - 1 : reg8(4) + 1);
    }
    setFlag(Aux, adjust);
    setFlag(Carry, adjust);
    setReg8(AX, al & 0x0F);
    setSZP(al & 0x0F, false);
}

void I8086::multiply(uint16_t v, bool isSigned, bool word) {
    bool high; // whether the upper half matters
    if (word) {
        const uint32_t r = isSigned ? uint32_t(int32_t(int16_t(regs[AX])) * int16_t(v)) : uint32_t(regs[AX]) * v;
        regs[AX] = uint16_t(r);
        regs[DX] = r >> 16;
        high = isSigned ? int32_t(r) != int16_t(r) : r > 0xFFFF;
    } else {
        const uint16_t r = isSigned ? uint16_t(int8_t(regs[AX]) * int8_t(v)) : uint16_t(reg8(AX) * uint8_t(v));
        regs[AX] = r;
        high = isSigned ? int16_t(r) != int8_t(r) : r > 0xFF;
    }
    setFlag(Carry, high);
    setFlag(Overflow, high);
}

// Returns false on a divide error.
bool I8086::divide(uint16_t v, bool isSigned, bool word) {
    int64_t n, d;
    if (word) {
        const uint32_t whole = uint32_t(regs[DX]) << 16 | regs[AX];
        n = isSigned ? int64_t(int32_t(whole)) : int64_t(whole);
        d = isSigned ? int64_t(int16_t(v)) : int64_t(v);
    } else {
        n = isSigned ? int64_t(int16_t(regs[AX])) : int64_t(regs[AX]);
        d = isSigned ? int64_t(int8_t(v)) : int64_t(uint8_t(v));
    }
    if (d == 0) return false;
    int64_t quotient = n / d;
    const int64_t remainder = n % d;
    if (isSigned && _repeat != None) quotient = -quotient; // a quirk of the 8086
    const int64_t limit = isSigned ? (word ? 0x7FFF : 0x7F) : (word ? 0xFFFF : 0xFF);
    if (quotient > limit || quotient < -limit) return false;
    setReg(AX, word, uint16_t(quotient));
    if (word) regs[DX] = uint16_t(remainder);
    else setReg8(4, uint8_t(remainder));
    return true;
}

bool I8086::condition(uint8_t n) const {
    bool r;
    switch (n >> 1 & 7) {
    case 0: r = flag(Overflow); break;
    case 1: r = flag(Carry); break;
    case 2: r = flag(Zero); break;
    case 3: r = flag(Carry) || flag(Zero); break;
    case 4: r = flag(Sign); break;
    case 5: r = flag(Parity); break;
    case 6: r = flag(Sign) != flag(Overflow); break;
    default: r = flag(Zero) || flag(Sign) != flag(Overflow); break;
    }
    return r != bool(n & 1);
}

// --- Interrupts ------------------------------------------------------------

void I8086::interrupt(uint8_t n) {
    push(_flags);
    _flags &= ~(IntEnable | Trap);
    push(sregs[CS]);
    push(ip);
    const uint32_t v = n * 4;
    const uint8_t b[4] = {_bus.read(v), _bus.read(v + 1), _bus.read(v + 2), _bus.read(v + 3)};
    ip = b[0] | b[1] << 8;
    sregs[CS] = b[2] | b[3] << 8;
    halted = false;
}

void I8086::popFrame() {
    ip = pop();
    sregs[CS] = pop();
    setFlags(pop());
}

uint32_t I8086::step() {
    if (_nmi && !_inhibit) {
        _nmi = false;
        interrupt(2);
        return 50;
    }
    if (halted) return 4;
    const bool trap = flag(Trap) && !_inhibit;
    _inhibit = false;
    _override = kNoOverride;
    _repeat = None;
    uint32_t cycles = 0;
    uint8_t op;
    for (;; cycles += 2) { // prefixes
        op = uint8_t(fetch(false));
        if ((op & 0xE7) == 0x26) _override = op >> 3 & 3;
        else if (op == 0xF2) _repeat = WhileNotEqual;
        else if (op == 0xF3) _repeat = WhileEqual;
        else if (op != 0xF0 && op != 0xF1) break; // LOCK
        if (cycles > 0x20000) return cycles; // a whole segment of prefixes
    }
    cycles += execute(op);
    if (trap && !_inhibit) {
        interrupt(1);
        cycles += 50;
    }
    return cycles;
}

// --- Instructions ----------------------------------------------------------

uint32_t I8086::execute(uint8_t op) {
    const bool word = op & 1;
    if (op < 0x40 && (op & 7) < 6) { // the arithmetic instructions
        const uint8_t kind = op >> 3;
        if (op & 4) {
            const uint16_t r = alu(kind, reg(AX, word), fetch(word), word);
            if (kind != 7) setReg(AX, word, r);
            return 4;
        }
        const Operand o = operand();
        const uint16_t v = get(o, word);
        if (op & 2) {
            const uint16_t r = alu(kind, reg(o.reg, word), v, word);
            if (kind != 7) setReg(o.reg, word, r);
            return cost(o, 3, 9);
        }
        const uint16_t r = alu(kind, v, reg(o.reg, word), word);
        if (kind != 7) set(o, word, r);
        return cost(o, 3, kind == 7 ? 9 : 16);
    }

    switch (op) {
    case 0x06: case 0x0E: case 0x16: case 0x1E: push(sregs[op >> 3]); return 10;
    case 0x07: case 0x0F: case 0x17: case 0x1F:
        sregs[op >> 3] = pop();
        _inhibit = true;
        return 8;
    case 0x27: case 0x2F: decimalAdjust(op == 0x2F); return 4;
    case 0x37: case 0x3F: asciiAdjust(op == 0x3F); return 8;
    case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: case 0x45: case 0x46: case 0x47:
    case 0x48: case 0x49: case 0x4A: case 0x4B: case 0x4C: case 0x4D: case 0x4E: case 0x4F:
        regs[op & 7] = increment(regs[op & 7], op & 8, true);
        return 2;
    case 0x50: case 0x51: case 0x52: case 0x53: case 0x54: case 0x55: case 0x56: case 0x57:
        pushRegister(op & 7);
        return 11;
    case 0x58: case 0x59: case 0x5A: case 0x5B: case 0x5C: case 0x5D: case 0x5E: case 0x5F: {
        const uint16_t v = pop();
        regs[op & 7] = v;
        return 8;
    }
    case 0x60: case 0x61: case 0x62: case 0x63: case 0x64: case 0x65: case 0x66: case 0x67:
    case 0x68: case 0x69: case 0x6A: case 0x6B: case 0x6C: case 0x6D: case 0x6E: case 0x6F:
    case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: case 0x76: case 0x77:
    case 0x78: case 0x79: case 0x7A: case 0x7B: case 0x7C: case 0x7D: case 0x7E: case 0x7F: {
        const uint16_t to = fetchSigned();
        if (!condition(op & 0x0F)) return 4;
        ip += to;
        return 16;
    }
    case 0x80: case 0x81: case 0x82: case 0x83: {
        const Operand o = operand();
        const uint16_t v = get(o, word);
        const uint16_t immediate = op == 0x83 ? fetchSigned() : fetch(word);
        const uint16_t r = alu(o.reg, v, immediate, word);
        if (o.reg != 7) set(o, word, r);
        return cost(o, 4, o.reg == 7 ? 10 : 17);
    }
    case 0x84: case 0x85: { // TEST
        const Operand o = operand();
        alu(4, get(o, word), reg(o.reg, word), word);
        return cost(o, 3, 9);
    }
    case 0x86: case 0x87: { // XCHG
        const Operand o = operand();
        const uint16_t v = get(o, word);
        set(o, word, reg(o.reg, word));
        setReg(o.reg, word, v);
        return cost(o, 4, 17);
    }
    case 0x88: case 0x89: {
        const Operand o = operand();
        set(o, word, reg(o.reg, word));
        return cost(o, 2, 9);
    }
    case 0x8A: case 0x8B: {
        const Operand o = operand();
        setReg(o.reg, word, get(o, word));
        return cost(o, 2, 8);
    }
    case 0x8C: {
        const Operand o = operand();
        set(o, true, sregs[o.reg & 3]);
        return cost(o, 2, 9);
    }
    case 0x8D: { // LEA
        const Operand o = operand();
        if (o.memory) regs[o.reg] = o.offset;
        return 2 + o.cycles;
    }
    case 0x8E: {
        const Operand o = operand();
        sregs[o.reg & 3] = get(o, true);
        _inhibit = true;
        return cost(o, 2, 8);
    }
    case 0x8F: {
        const Operand o = operand();
        set(o, true, pop());
        return cost(o, 8, 17);
    }
    case 0x90: case 0x91: case 0x92: case 0x93: case 0x94: case 0x95: case 0x96: case 0x97: {
        const uint16_t v = regs[AX];
        regs[AX] = regs[op & 7];
        regs[op & 7] = v;
        return 3;
    }
    case 0x98: regs[AX] = uint16_t(int8_t(regs[AX])); return 2;     // CBW
    case 0x99: regs[DX] = regs[AX] & 0x8000 ? 0xFFFF : 0; return 5; // CWD
    case 0x9A: {
        const uint16_t offset = fetch(true), segment = fetch(true);
        push(sregs[CS]);
        push(ip);
        sregs[CS] = segment;
        ip = offset;
        return 28;
    }
    case 0x9B: return 4; // WAIT: the TEST pin is active on the SDK-86
    case 0x9C: push(_flags); return 10;
    case 0x9D: setFlags(pop()); return 8;
    case 0x9E: setFlags((_flags & 0xFF00) | reg8(4)); return 4; // SAHF
    case 0x9F: setReg8(4, uint8_t(_flags)); return 4;           // LAHF
    case 0xA0: case 0xA1: setReg(AX, word, load(dataSegment(), fetch(true), word)); return 10;
    case 0xA2: case 0xA3: store(dataSegment(), fetch(true), word, regs[AX]); return 10;
    case 0xA4: case 0xA5: case 0xA6: case 0xA7: case 0xAA: case 0xAB: case 0xAC: case 0xAD: case 0xAE: case 0xAF:
        return stringOperation(op);
    case 0xA8: case 0xA9: alu(4, reg(AX, word), fetch(word), word); return 4;
    case 0xB0: case 0xB1: case 0xB2: case 0xB3: case 0xB4: case 0xB5: case 0xB6: case 0xB7:
        setReg8(op & 7, uint8_t(fetch(false)));
        return 4;
    case 0xB8: case 0xB9: case 0xBA: case 0xBB: case 0xBC: case 0xBD: case 0xBE: case 0xBF:
        regs[op & 7] = fetch(true);
        return 4;
    case 0xC0: case 0xC2: {
        const uint16_t n = fetch(true);
        ip = pop();
        regs[SP] += n;
        return 20;
    }
    case 0xC1: case 0xC3: ip = pop(); return 16;
    case 0xC4: case 0xC5: { // LES, LDS
        const Operand o = operand();
        if (o.memory) {
            const uint16_t offset = load(o.segment, o.offset, true);
            const uint16_t segment = load(o.segment, o.offset + 2, true);
            regs[o.reg] = offset;
            sregs[op == 0xC4 ? ES : DS] = segment;
        }
        return 16 + o.cycles;
    }
    case 0xC6: case 0xC7: {
        const Operand o = operand();
        set(o, word, fetch(word));
        return cost(o, 4, 10);
    }
    case 0xC8: case 0xCA: {
        const uint16_t n = fetch(true);
        ip = pop();
        sregs[CS] = pop();
        regs[SP] += n;
        return 25;
    }
    case 0xC9: case 0xCB:
        ip = pop();
        sregs[CS] = pop();
        return 26;
    case 0xCC: interrupt(3); return 52;
    case 0xCD: interrupt(uint8_t(fetch(false))); return 51;
    case 0xCE:
        if (!flag(Overflow)) return 4;
        interrupt(4);
        return 53;
    case 0xCF: popFrame(); return 24;
    case 0xD0: case 0xD1: case 0xD2: case 0xD3: {
        const Operand o = operand();
        const uint16_t v = get(o, word);
        const uint8_t count = op & 2 ? reg8(CX) : 1;
        const uint16_t r = shift(o.reg, v, count, word);
        if (count) set(o, word, r);
        return op & 2 ? cost(o, 8, 20) + 4 * count : cost(o, 2, 15);
    }
    case 0xD4: { // AAM
        const uint8_t n = uint8_t(fetch(false)), al = reg8(AX);
        if (n == 0) {
            interrupt(0);
            return 83;
        }
        regs[AX] = al / n << 8 | al % n;
        setSZP(al % n, false);
        return 83;
    }
    case 0xD5: { // AAD
        const uint8_t n = uint8_t(fetch(false));
        regs[AX] = alu(0, reg8(AX), uint8_t(reg8(4) * n), false);
        return 60;
    }
    case 0xD6: setReg8(AX, flag(Carry) ? 0xFF : 0); return 4; // SALC
    case 0xD7: setReg8(AX, uint8_t(load(dataSegment(), regs[BX] + reg8(AX), false))); return 11;
    case 0xD8: case 0xD9: case 0xDA: case 0xDB: case 0xDC: case 0xDD: case 0xDE: case 0xDF: {
        const Operand o = operand(); // ESC, without a coprocessor
        return cost(o, 2, 8);
    }
    case 0xE0: case 0xE1: case 0xE2: case 0xE3: {
        const uint16_t to = fetchSigned();
        bool taken;
        if (op == 0xE3) taken = regs[CX] == 0;
        else taken = --regs[CX] != 0 && (op == 0xE2 || flag(Zero) == (op == 0xE1));
        if (!taken) return 5;
        ip += to;
        return 17;
    }
    case 0xE4: case 0xE5: case 0xEC: case 0xED: {
        const uint16_t port = op & 8 ? regs[DX] : fetch(false);
        const uint8_t lo = _bus.input(port);
        if (word) regs[AX] = lo | _bus.input(port + 1) << 8;
        else setReg8(AX, lo);
        return 10;
    }
    case 0xE6: case 0xE7: case 0xEE: case 0xEF: {
        const uint16_t port = op & 8 ? regs[DX] : fetch(false);
        _bus.output(port, uint8_t(regs[AX]));
        if (word) _bus.output(port + 1, regs[AX] >> 8);
        return 10;
    }
    case 0xE8: {
        const uint16_t to = fetch(true);
        push(ip);
        ip += to;
        return 19;
    }
    case 0xE9: {
        const uint16_t to = fetch(true);
        ip += to;
        return 15;
    }
    case 0xEA: {
        const uint16_t offset = fetch(true);
        sregs[CS] = fetch(true);
        ip = offset;
        return 15;
    }
    case 0xEB: {
        const uint16_t to = fetchSigned();
        ip += to;
        return 15;
    }
    case 0xF4: halted = true; return 2;
    case 0xF5: _flags ^= Carry; return 2;
    case 0xF6: case 0xF7: return group3(word);
    case 0xF8: case 0xF9: setFlag(Carry, word); return 2;
    case 0xFA: case 0xFB: setFlag(IntEnable, word); return 2;
    case 0xFC: case 0xFD: setFlag(Direction, word); return 2;
    default: return group45(word); // FE, FF; step() handles the prefixes
    }
}

uint32_t I8086::stringOperation(uint8_t op) {
    const bool word = op & 1;
    const uint16_t delta = (word ? 2 : 1) * (flag(Direction) ? -1 : 1);
    const uint8_t from = dataSegment();
    const uint8_t kind = op & 0xFE;
    const bool compares = kind == 0xA6 || kind == 0xAE;
    uint32_t cycles = _repeat != None ? 9 : 0;
    while (_repeat == None || regs[CX] != 0) {
        switch (kind) {
        case 0xA4: store(ES, regs[DI], word, load(from, regs[SI], word)), cycles += 17; break; // MOVS
        case 0xA6: {                                                                         // CMPS
            const uint16_t a = load(from, regs[SI], word);
            alu(7, a, load(ES, regs[DI], word), word);
            cycles += 22;
            break;
        }
        case 0xAA: store(ES, regs[DI], word, regs[AX]), cycles += 10; break;           // STOS
        case 0xAC: setReg(AX, word, load(from, regs[SI], word)), cycles += 12; break; // LODS
        default: alu(7, reg(AX, word), load(ES, regs[DI], word), word), cycles += 15; // SCAS
        }
        if (kind == 0xA4 || kind == 0xA6 || kind == 0xAC) regs[SI] += delta;
        if (kind != 0xAC) regs[DI] += delta;
        if (_repeat == None) break;
        regs[CX]--;
        if (compares && flag(Zero) != (_repeat == WhileEqual)) break;
    }
    return cycles;
}

uint32_t I8086::group3(bool word) {
    const Operand o = operand();
    const uint16_t v = get(o, word);
    switch (o.reg) {
    case 0: case 1: alu(4, v, fetch(word), word); return cost(o, 5, 11); // TEST
    case 2: set(o, word, ~v); return cost(o, 3, 16);
    case 3: set(o, word, alu(5, 0, v, word)); return cost(o, 3, 16);
    case 4: case 5: {
        multiply(v, o.reg == 5, word);
        const uint32_t base = o.reg == 5 ? (word ? 140 : 90) : (word ? 126 : 74);
        return cost(o, base, base + 6);
    }
    default: {
        if (!divide(v, o.reg == 7, word)) interrupt(0);
        const uint32_t base = o.reg == 7 ? (word ? 174 : 106) : (word ? 153 : 85);
        return cost(o, base, base + 6);
    }
    }
}

uint32_t I8086::group45(bool word) {
    const Operand o = operand();
    if (o.reg < 2) {
        set(o, word, increment(get(o, word), o.reg == 1, word));
        return cost(o, 3, 15);
    }
    if (!word) return 2; // undefined
    switch (o.reg) {
    case 2: {
        const uint16_t to = get(o, true);
        push(ip);
        ip = to;
        return cost(o, 16, 21);
    }
    case 3: case 5: {
        if (!o.memory) return 2;
        const uint16_t offset = load(o.segment, o.offset, true);
        const uint16_t segment = load(o.segment, o.offset + 2, true);
        if (o.reg == 3) {
            push(sregs[CS]);
            push(ip);
        }
        sregs[CS] = segment;
        ip = offset;
        return (o.reg == 3 ? 37 : 24) + o.cycles;
    }
    case 4: ip = get(o, true); return cost(o, 11, 18);
    default:
        if (o.memory) push(get(o, true));
        else pushRegister(o.rm);
        return cost(o, 11, 16);
    }
}

} // namespace retro
