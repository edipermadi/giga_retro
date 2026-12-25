#include "i8085.h"

namespace retro {
namespace {

// Taken conditional jumps add 3, calls 9 and returns 6.
const uint8_t kStates[256] = {
 4, 10, 7, 6, 4, 4, 7, 4, 10, 10, 7, 6, 4, 4, 7, 4,
 7, 10, 7, 6, 4, 4, 7, 4, 10, 10, 7, 6, 4, 4, 7, 4,
 4, 10, 16, 6, 4, 4, 7, 4, 10, 10, 16, 6, 4, 4, 7, 4,
 4, 10, 13, 6, 10, 10, 10, 4, 10, 10, 13, 6, 4, 4, 7, 4,
 4, 4, 4, 4, 4, 4, 7, 4, 4, 4, 4, 4, 4, 4, 7, 4,
 4, 4, 4, 4, 4, 4, 7, 4, 4, 4, 4, 4, 4, 4, 7, 4,
 4, 4, 4, 4, 4, 4, 7, 4, 4, 4, 4, 4, 4, 4, 7, 4,
 7, 7, 7, 7, 7, 7, 5, 7, 4, 4, 4, 4, 4, 4, 7, 4,
 4, 4, 4, 4, 4, 4, 7, 4, 4, 4, 4, 4, 4, 4, 7, 4,
 4, 4, 4, 4, 4, 4, 7, 4, 4, 4, 4, 4, 4, 4, 7, 4,
 4, 4, 4, 4, 4, 4, 7, 4, 4, 4, 4, 4, 4, 4, 7, 4,
 4, 4, 4, 4, 4, 4, 7, 4, 4, 4, 4, 4, 4, 4, 7, 4,
 6, 10, 7, 10, 9, 12, 7, 12, 6, 10, 7, 6, 9, 18, 7, 12,
 6, 10, 7, 10, 9, 12, 7, 12, 6, 10, 7, 10, 9, 7, 7, 12,
 6, 10, 7, 16, 9, 12, 7, 12, 6, 6, 7, 4, 9, 10, 7, 12,
 6, 10, 7, 4, 9, 12, 7, 12, 6, 6, 7, 4, 9, 7, 7, 12,
};

bool evenParity(uint8_t v) {
    v ^= v >> 4;
    v ^= v >> 2;
    v ^= v >> 1;
    return !(v & 1);
}

} // namespace

void I8085::reset() {
    pc = 0;
    interruptsEnabled = false;
    mask = M55 | M65 | M75;
    halted = trap = rst75 = sod = _eiDelay = false;
}

void I8085::setPair(uint8_t n, uint16_t v) {
    if (n == SP) {
        sp = v;
        return;
    }
    r[n * 2] = v >> 8;
    r[n * 2 + 1] = uint8_t(v);
}

void I8085::set(uint8_t n, uint8_t v) {
    if (n == M) _bus.write(pair(HL), v);
    else r[n] = v;
}

uint16_t I8085::readWord(uint16_t a) {
    const uint8_t lo = _bus.read(a);
    return lo | _bus.read(a + 1) << 8;
}

void I8085::writeWord(uint16_t a, uint16_t v) {
    _bus.write(a, uint8_t(v));
    _bus.write(a + 1, v >> 8);
}

uint16_t I8085::word() {
    const uint16_t v = readWord(pc);
    pc += 2;
    return v;
}

void I8085::push(uint16_t v) {
    _bus.write(--sp, v >> 8);
    _bus.write(--sp, uint8_t(v));
}

uint16_t I8085::pop() {
    const uint16_t v = readWord(sp);
    sp += 2;
    return v;
}

bool I8085::condition(uint8_t n) const {
    static const uint8_t tested[4] = {Z, CY, P, S};
    return bool(flags & tested[n >> 1]) == bool(n & 1);
}

void I8085::setSZP(uint8_t v) {
    setFlag(S, v & 0x80);
    setFlag(Z, v == 0);
    setFlag(P, evenParity(v));
}

// V is the signed overflow; K follows S xor V after arithmetic.
void I8085::setOverflow(bool v) {
    setFlag(V, v);
    setFlag(K, bool(flags & S) != v);
}

uint8_t I8085::add(uint8_t v, bool carry) {
    const unsigned sum = r[A] + v + carry;
    const uint8_t result = uint8_t(sum);
    setFlag(CY, sum > 0xFF);
    setFlag(AC, (r[A] ^ v ^ result) & 0x10);
    setSZP(result);
    setOverflow((r[A] ^ result) & (v ^ result) & 0x80);
    return result;
}

// Adds the complement; CY is then the inverted carry.
uint8_t I8085::subtract(uint8_t v, bool borrow) {
    const uint8_t result = add(~v, !borrow);
    flags ^= CY;
    return result;
}

// ADD ADC SUB SBB ANA XRA ORA CMP
void I8085::alu(uint8_t op, uint8_t v) {
    uint8_t &a = r[A];
    switch (op) {
    case 0: a = add(v, false); break;
    case 1: a = add(v, flags & CY); break;
    case 2: a = subtract(v, false); break;
    case 3: a = subtract(v, flags & CY); break;
    case 7: subtract(v, false); break;
    default:
        a = op == 4 ? a & v : op == 5 ? a ^ v : a | v;
        setFlag(AC, op == 4); // on the 8085, AND always sets it
        setFlag(CY, false);
        setSZP(a);
        setOverflow(false);
    }
}

void I8085::daa() {
    const uint8_t lo = r[A] & 0x0F, hi = r[A] >> 4;
    uint8_t fix = 0;
    bool carry = flags & CY;
    if (flags & AC || lo > 9) fix = 0x06;
    if (carry || hi > 9 || (hi == 9 && lo > 9)) {
        fix |= 0x60;
        carry = true;
    }
    r[A] = add(fix, false);
    setFlag(CY, carry);
}

uint8_t I8085::rim() const {
    return sid << 7 | rst75 << 6 | rst65 << 5 | rst55 << 4 | interruptsEnabled << 3 | mask;
}

void I8085::sim() {
    if (r[A] & 0x08) mask = r[A] & 0x07;
    if (r[A] & 0x10) rst75 = false;
    if (r[A] & 0x40) sod = r[A] & 0x80;
}

void I8085::dsub() {
    const uint16_t hl = pair(HL), bc = pair(BC), result = hl - bc;
    setFlag(CY, hl < bc);
    setFlag(S, result & 0x8000);
    setFlag(Z, result == 0);
    setFlag(P, evenParity(uint8_t(result)));
    setFlag(AC, (hl ^ bc ^ result) & 0x1000);
    setOverflow((hl ^ bc) & (hl ^ result) & 0x8000);
    setPair(HL, result);
}

uint8_t I8085::pendingVector() const {
    if (trap) return 0x24;
    if (!interruptsEnabled || _eiDelay) return 0;
    if (rst75 && !(mask & M75)) return 0x3C;
    if (rst65 && !(mask & M65)) return 0x34;
    if (rst55 && !(mask & M55)) return 0x2C;
    return 0;
}

uint32_t I8085::step() {
    if (const uint8_t vector = pendingVector()) {
        if (vector == 0x24) trap = false;
        if (vector == 0x3C) rst75 = false;
        interruptsEnabled = halted = false;
        call(vector);
        return 12;
    }
    _eiDelay = false;
    if (halted) return 4;

    const uint8_t op = byte();
    const uint8_t dst = op >> 3 & 7, src = op & 7, rp = op >> 4 & 3;
    uint32_t states = kStates[op];
    uint8_t &a = r[A];

    if (op == 0x76) {
        halted = true;
        return states;
    }
    if (op >= 0x40 && op < 0x80) { // MOV
        set(dst, get(src));
        return states;
    }
    if (op >= 0x80 && op < 0xC0) {
        alu(dst, get(src));
        return states;
    }

    switch (op) {
    case 0x00: break;
    case 0x20: a = rim(); break;
    case 0x30: sim(); break;

    // Undocumented
    case 0x08: dsub(); break;
    case 0x10: // ARHL: shift HL right, keeping the sign
        setFlag(CY, r[L] & 1);
        setPair(HL, uint16_t(int16_t(pair(HL)) >> 1));
        break;
    case 0x18: { // RDEL: rotate DE left through carry
        const uint16_t de = pair(DE), result = uint16_t(de << 1) | (flags & CY);
        setFlag(CY, de & 0x8000);
        setFlag(V, (de ^ result) & 0x8000);
        setPair(DE, result);
        break;
    }
    case 0x28: setPair(DE, pair(HL) + byte()); break; // LDHI
    case 0x38: setPair(DE, sp + byte()); break;       // LDSI
    case 0xCB:                                        // RSTV
        if (flags & V) {
            call(0x40);
            states += 6;
        }
        break;
    case 0xD9: writeWord(pair(DE), pair(HL)); break; // SHLX
    case 0xED: setPair(HL, readWord(pair(DE))); break; // LHLX
    case 0xDD: case 0xFD: { // JNK, JK
        const uint16_t to = word();
        if (bool(flags & K) == (op == 0xFD)) {
            pc = to;
            states += 3;
        }
        break;
    }

    // Loads, stores and 16-bit arithmetic
    case 0x01: case 0x11: case 0x21: case 0x31: setPair(rp, word()); break;
    case 0x02: case 0x12: _bus.write(pair(rp), a); break;
    case 0x0A: case 0x1A: a = _bus.read(pair(rp)); break;
    case 0x22: writeWord(word(), pair(HL)); break;
    case 0x2A: setPair(HL, readWord(word())); break;
    case 0x32: _bus.write(word(), a); break;
    case 0x3A: a = _bus.read(word()); break;
    case 0x09: case 0x19: case 0x29: case 0x39: {
        const uint32_t sum = uint32_t(pair(HL)) + pair(rp);
        setFlag(CY, sum > 0xFFFF);
        setPair(HL, uint16_t(sum));
        break;
    }
    case 0x03: case 0x13: case 0x23: case 0x33: {
        const uint16_t v = pair(rp) + 1;
        setFlag(K, v == 0);
        setPair(rp, v);
        break;
    }
    case 0x0B: case 0x1B: case 0x2B: case 0x3B: {
        const uint16_t v = pair(rp) - 1;
        setFlag(K, v == 0xFFFF);
        setPair(rp, v);
        break;
    }

    // INR, DCR, MVI
    case 0x04: case 0x0C: case 0x14: case 0x1C: case 0x24: case 0x2C: case 0x34: case 0x3C: {
        const uint8_t v = get(dst) + 1;
        setFlag(AC, (v & 0x0F) == 0);
        setSZP(v);
        setOverflow(v == 0x80);
        set(dst, v);
        break;
    }
    case 0x05: case 0x0D: case 0x15: case 0x1D: case 0x25: case 0x2D: case 0x35: case 0x3D: {
        const uint8_t v = get(dst) - 1;
        setFlag(AC, (v & 0x0F) != 0x0F);
        setSZP(v);
        setOverflow(v == 0x7F);
        set(dst, v);
        break;
    }
    case 0x06: case 0x0E: case 0x16: case 0x1E: case 0x26: case 0x2E: case 0x36: case 0x3E:
        set(dst, byte());
        break;

    // Accumulator and carry
    case 0x07: // RLC
        setFlag(CY, a & 0x80);
        a = uint8_t(a << 1) | a >> 7;
        break;
    case 0x0F: // RRC
        setFlag(CY, a & 1);
        a = a >> 1 | uint8_t(a << 7);
        break;
    case 0x17: { // RAL
        const uint8_t carry = flags & CY;
        setFlag(CY, a & 0x80);
        a = uint8_t(a << 1) | carry;
        break;
    }
    case 0x1F: { // RAR
        const uint8_t carry = flags & CY;
        setFlag(CY, a & 1);
        a = a >> 1 | uint8_t(carry << 7);
        break;
    }
    case 0x27: daa(); break;
    case 0x2F: a = ~a; break;
    case 0x37: setFlag(CY, true); break;
    case 0x3F: flags ^= CY; break;

    // Jumps, calls and returns
    case 0xC3: pc = word(); break;
    case 0xCD: {
        const uint16_t to = word();
        call(to);
        break;
    }
    case 0xC9: pc = pop(); break;
    case 0xE9: pc = pair(HL); break;
    case 0xC2: case 0xCA: case 0xD2: case 0xDA: case 0xE2: case 0xEA: case 0xF2: case 0xFA: {
        const uint16_t to = word();
        if (condition(dst)) {
            pc = to;
            states += 3;
        }
        break;
    }
    case 0xC4: case 0xCC: case 0xD4: case 0xDC: case 0xE4: case 0xEC: case 0xF4: case 0xFC: {
        const uint16_t to = word();
        if (condition(dst)) {
            call(to);
            states += 9;
        }
        break;
    }
    case 0xC0: case 0xC8: case 0xD0: case 0xD8: case 0xE0: case 0xE8: case 0xF0: case 0xF8:
        if (condition(dst)) {
            pc = pop();
            states += 6;
        }
        break;
    case 0xC7: case 0xCF: case 0xD7: case 0xDF: case 0xE7: case 0xEF: case 0xF7: case 0xFF:
        call(dst * 8);
        break;

    // Stack
    case 0xC5: case 0xD5: case 0xE5: push(pair(rp)); break;
    case 0xC1: case 0xD1: case 0xE1: setPair(rp, pop()); break;
    case 0xF5: push(uint16_t(a << 8 | flags)); break;
    case 0xF1: {
        const uint16_t v = pop();
        flags = v & (S | Z | K | AC | P | V | CY);
        a = v >> 8;
        break;
    }
    case 0xE3: {
        const uint16_t v = readWord(sp);
        writeWord(sp, pair(HL));
        setPair(HL, v);
        break;
    }
    case 0xF9: sp = pair(HL); break;
    case 0xEB: {
        const uint16_t v = pair(DE);
        setPair(DE, pair(HL));
        setPair(HL, v);
        break;
    }

    // Input, output and interrupts
    case 0xD3: _bus.output(byte(), a); break;
    case 0xDB: a = _bus.input(byte()); break;
    case 0xF3: interruptsEnabled = false; break;
    case 0xFB: interruptsEnabled = _eiDelay = true; break;

    default: alu(dst, byte()); break; // ADI ACI SUI SBI ANI XRI ORI CPI
    }
    return states;
}

} // namespace retro
