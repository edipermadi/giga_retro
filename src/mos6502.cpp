#include "mos6502.h"

namespace retro {
namespace {

const uint8_t kCycles[256] = {
    // 0 1 2 3 4 5 6 7 8 9 A B C D E F
    7, 6, 2, 8, 3, 3, 5, 5, 3, 2, 2, 2, 4, 4, 6, 6, // 0
    2, 5, 2, 8, 4, 4, 6, 6, 2, 4, 2, 7, 4, 4, 7, 7, // 1
    6, 6, 2, 8, 3, 3, 5, 5, 4, 2, 2, 2, 4, 4, 6, 6, // 2
    2, 5, 2, 8, 4, 4, 6, 6, 2, 4, 2, 7, 4, 4, 7, 7, // 3
    6, 6, 2, 8, 3, 3, 5, 5, 3, 2, 2, 2, 3, 4, 6, 6, // 4
    2, 5, 2, 8, 4, 4, 6, 6, 2, 4, 2, 7, 4, 4, 7, 7, // 5
    6, 6, 2, 8, 3, 3, 5, 5, 4, 2, 2, 2, 5, 4, 6, 6, // 6
    2, 5, 2, 8, 4, 4, 6, 6, 2, 4, 2, 7, 4, 4, 7, 7, // 7
    2, 6, 2, 6, 3, 3, 3, 3, 2, 2, 2, 2, 4, 4, 4, 4, // 8
    2, 6, 2, 6, 4, 4, 4, 4, 2, 5, 2, 5, 5, 5, 5, 5, // 9
    2, 6, 2, 6, 3, 3, 3, 3, 2, 2, 2, 2, 4, 4, 4, 4, // A
    2, 5, 2, 5, 4, 4, 4, 4, 2, 4, 2, 4, 4, 4, 4, 4, // B
    2, 6, 2, 8, 3, 3, 5, 5, 2, 2, 2, 2, 4, 4, 6, 6, // C
    2, 5, 2, 8, 4, 4, 6, 6, 2, 4, 2, 7, 4, 4, 7, 7, // D
    2, 6, 2, 8, 3, 3, 5, 5, 2, 2, 2, 2, 4, 4, 6, 6, // E
    2, 5, 2, 8, 4, 4, 6, 6, 2, 4, 2, 7, 4, 4, 7, 7, // F
};

// Operand bytes of an undocumented opcode, from its addressing mode column.
uint8_t operandBytes(uint8_t op) {
    switch (op & 0x1F) {
    case 0x00: case 0x02: case 0x03: case 0x04: case 0x07:
    case 0x0B: case 0x13: case 0x14: case 0x17:
        return 1;
    case 0x0C: case 0x0F: case 0x1B: case 0x1C: case 0x1E: case 0x1F:
        return 2;
    default:
        return 0;
    }
}

} // namespace

void Mos6502::reset() {
    sp -= 3;
    p = (p | I | U) & ~D;
    pc = read16(0xFFFC);
    _nmi = false;
    jammed = false;
    cycles += 7;
}

uint16_t Mos6502::read16(uint16_t addr) {
    const uint8_t lo = _bus.read(addr);
    return lo | _bus.read(addr + 1) << 8;
}

uint16_t Mos6502::readZp16(uint8_t addr) {
    const uint8_t lo = _bus.read(addr);
    return lo | _bus.read(uint8_t(addr + 1)) << 8;
}

uint16_t Mos6502::fetch16() {
    const uint8_t lo = fetch();
    return lo | fetch() << 8;
}

void Mos6502::push16(uint16_t v) {
    push(v >> 8);
    push(uint8_t(v));
}

uint8_t Mos6502::pull() { return _bus.read(0x0100 | ++sp); }

uint16_t Mos6502::pull16() {
    const uint8_t lo = pull();
    return lo | pull() << 8;
}

void Mos6502::setZN(uint8_t v) { p = (p & ~(Z | N)) | (v ? 0 : Z) | (v & N); }

void Mos6502::interrupt(uint16_t vector, bool brk) {
    push16(pc);
    push(brk ? p | B | U : (p & ~B) | U);
    p |= I;
    pc = read16(vector);
}

uint16_t Mos6502::index(uint16_t base, uint8_t by, bool penalty) {
    const uint16_t a = base + by;
    if (penalty && (a ^ base) & 0xFF00) _extra++;
    return a;
}

uint16_t Mos6502::address(Mode m, bool penalty) {
    switch (m) {
    case Imm: return pc++;
    case Zp: return fetch();
    case Zpx: return uint8_t(fetch() + x);
    case Zpy: return uint8_t(fetch() + y);
    case Abs: return fetch16();
    case Abx: return index(fetch16(), x, penalty);
    case Aby: return index(fetch16(), y, penalty);
    case Izx: return readZp16(fetch() + x);
    case Izy: return index(readZp16(fetch()), y, penalty);
    }
    return 0;
}

void Mos6502::modify(Mode m, uint8_t (Mos6502::*f)(uint8_t)) {
    const uint16_t a = address(m, false);
    const uint8_t v = _bus.read(a);
    _bus.write(a, v); // the NMOS part writes the old value back first
    _bus.write(a, (this->*f)(v));
}

void Mos6502::branch(bool taken) {
    const int8_t offset = int8_t(fetch());
    if (!taken) return;
    const uint16_t target = pc + offset;
    _extra += (target ^ pc) & 0xFF00 ? 2 : 1;
    pc = target;
}

void Mos6502::adc(uint8_t v) {
    const unsigned c = p & C;
    const unsigned sum = a + v + c;
    if (!(p & D)) {
        setFlag(C, sum > 0xFF);
        setFlag(V, ~(a ^ v) & (a ^ sum) & 0x80);
        setZN(a = uint8_t(sum));
        return;
    }
    // NMOS decimal mode: Z comes from the binary sum, N and V from the
    // result before its high digit is corrected.
    unsigned lo = (a & 0x0F) + (v & 0x0F) + c;
    if (lo > 9) lo += 6;
    unsigned hi = (a >> 4) + (v >> 4) + (lo > 0x0F);
    setFlag(Z, uint8_t(sum) == 0);
    setFlag(N, hi & 0x08);
    setFlag(V, ~(a ^ v) & (a ^ (hi << 4)) & 0x80);
    if (hi > 9) hi += 6;
    setFlag(C, hi > 0x0F);
    a = uint8_t(hi << 4 | (lo & 0x0F));
}

void Mos6502::sbc(uint8_t v) {
    const int borrow = p & C ? 0 : 1;
    const int diff = a - v - borrow;
    int lo = (a & 0x0F) - (v & 0x0F) - borrow;
    int hi = (a >> 4) - (v >> 4);
    // On the NMOS part all flags come from the binary result.
    setFlag(C, diff >= 0);
    setFlag(V, (a ^ v) & (a ^ diff) & 0x80);
    setZN(uint8_t(diff));
    if (!(p & D)) {
        a = uint8_t(diff);
        return;
    }
    if (lo < 0) {
        lo -= 6;
        hi--;
    }
    if (hi < 0) hi -= 6;
    a = uint8_t((hi & 0x0F) << 4 | (lo & 0x0F));
}

void Mos6502::compare(uint8_t reg, uint8_t v) {
    setFlag(C, reg >= v);
    setZN(reg - v);
}

void Mos6502::bitTest(uint8_t v) {
    setFlag(Z, !(a & v));
    p = (p & 0x3F) | (v & 0xC0);
}

uint8_t Mos6502::asl(uint8_t v) {
    setFlag(C, v & 0x80);
    v <<= 1;
    setZN(v);
    return v;
}

uint8_t Mos6502::lsr(uint8_t v) {
    setFlag(C, v & 1);
    v >>= 1;
    setZN(v);
    return v;
}

uint8_t Mos6502::rol(uint8_t v) {
    const uint8_t r = uint8_t(v << 1) | (p & C);
    setFlag(C, v & 0x80);
    setZN(r);
    return r;
}

uint8_t Mos6502::ror(uint8_t v) {
    const uint8_t r = v >> 1 | (p & C) << 7;
    setFlag(C, v & 1);
    setZN(r);
    return r;
}

uint32_t Mos6502::step() {
    uint32_t used = 7;
    if (jammed) {
        used = 1;
    } else if (_nmi) {
        _nmi = false;
        interrupt(0xFFFA, false);
    } else if (irqLine && !(p & I)) {
        interrupt(0xFFFE, false);
    } else {
        _extra = 0;
        const uint8_t op = fetch();
        if ((op & 3) == 1) alu(op);
        else execute(op);
        used = kCycles[op] + _extra;
    }
    cycles += used;
    return used;
}

// ORA, AND, EOR, ADC, STA, LDA, CMP and SBC share a regular encoding.
void Mos6502::alu(uint8_t op) {
    static const Mode modes[8] = {Izx, Zp, Imm, Abs, Izy, Zpx, Aby, Abx};
    const Mode m = modes[op >> 2 & 7];
    switch (op >> 5) {
    case 0: setZN(a |= load(m)); break;
    case 1: setZN(a &= load(m)); break;
    case 2: setZN(a ^= load(m)); break;
    case 3: adc(load(m)); break;
    case 4:
        if (m == Imm) pc++; // $89 is an undocumented two-byte NOP
        else store(m, a);
        break;
    case 5: loadInto(a, m); break;
    case 6: compare(a, load(m)); break;
    case 7: sbc(load(m)); break;
    }
}

void Mos6502::execute(uint8_t op) {
    switch (op) {
    // Loads and stores
    case 0xA2: loadInto(x, Imm); break;
    case 0xA6: loadInto(x, Zp); break;
    case 0xB6: loadInto(x, Zpy); break;
    case 0xAE: loadInto(x, Abs); break;
    case 0xBE: loadInto(x, Aby); break;
    case 0xA0: loadInto(y, Imm); break;
    case 0xA4: loadInto(y, Zp); break;
    case 0xB4: loadInto(y, Zpx); break;
    case 0xAC: loadInto(y, Abs); break;
    case 0xBC: loadInto(y, Abx); break;
    case 0x86: store(Zp, x); break;
    case 0x96: store(Zpy, x); break;
    case 0x8E: store(Abs, x); break;
    case 0x84: store(Zp, y); break;
    case 0x94: store(Zpx, y); break;
    case 0x8C: store(Abs, y); break;

    // Compares
    case 0xE0: compare(x, load(Imm)); break;
    case 0xE4: compare(x, load(Zp)); break;
    case 0xEC: compare(x, load(Abs)); break;
    case 0xC0: compare(y, load(Imm)); break;
    case 0xC4: compare(y, load(Zp)); break;
    case 0xCC: compare(y, load(Abs)); break;
    case 0x24: bitTest(load(Zp)); break;
    case 0x2C: bitTest(load(Abs)); break;

    // Read-modify-write
    case 0x06: modify(Zp, &Mos6502::asl); break;
    case 0x16: modify(Zpx, &Mos6502::asl); break;
    case 0x0E: modify(Abs, &Mos6502::asl); break;
    case 0x1E: modify(Abx, &Mos6502::asl); break;
    case 0x26: modify(Zp, &Mos6502::rol); break;
    case 0x36: modify(Zpx, &Mos6502::rol); break;
    case 0x2E: modify(Abs, &Mos6502::rol); break;
    case 0x3E: modify(Abx, &Mos6502::rol); break;
    case 0x46: modify(Zp, &Mos6502::lsr); break;
    case 0x56: modify(Zpx, &Mos6502::lsr); break;
    case 0x4E: modify(Abs, &Mos6502::lsr); break;
    case 0x5E: modify(Abx, &Mos6502::lsr); break;
    case 0x66: modify(Zp, &Mos6502::ror); break;
    case 0x76: modify(Zpx, &Mos6502::ror); break;
    case 0x6E: modify(Abs, &Mos6502::ror); break;
    case 0x7E: modify(Abx, &Mos6502::ror); break;
    case 0xC6: modify(Zp, &Mos6502::dec); break;
    case 0xD6: modify(Zpx, &Mos6502::dec); break;
    case 0xCE: modify(Abs, &Mos6502::dec); break;
    case 0xDE: modify(Abx, &Mos6502::dec); break;
    case 0xE6: modify(Zp, &Mos6502::inc); break;
    case 0xF6: modify(Zpx, &Mos6502::inc); break;
    case 0xEE: modify(Abs, &Mos6502::inc); break;
    case 0xFE: modify(Abx, &Mos6502::inc); break;

    // Registers
    case 0x0A: a = asl(a); break;
    case 0x2A: a = rol(a); break;
    case 0x4A: a = lsr(a); break;
    case 0x6A: a = ror(a); break;
    case 0xAA: setZN(x = a); break;
    case 0x8A: setZN(a = x); break;
    case 0xA8: setZN(y = a); break;
    case 0x98: setZN(a = y); break;
    case 0xBA: setZN(x = sp); break;
    case 0x9A: sp = x; break;
    case 0xE8: setZN(++x); break;
    case 0xCA: setZN(--x); break;
    case 0xC8: setZN(++y); break;
    case 0x88: setZN(--y); break;

    // Stack
    case 0x48: push(a); break;
    case 0x08: push(p | B | U); break;
    case 0x68: setZN(a = pull()); break;
    case 0x28: p = (pull() & ~B) | U; break;

    // Flags
    case 0x18: setFlag(C, false); break;
    case 0x38: setFlag(C, true); break;
    case 0x58: setFlag(I, false); break;
    case 0x78: setFlag(I, true); break;
    case 0xB8: setFlag(V, false); break;
    case 0xD8: setFlag(D, false); break;
    case 0xF8: setFlag(D, true); break;

    // Branches
    case 0x10: branch(!(p & N)); break;
    case 0x30: branch(p & N); break;
    case 0x50: branch(!(p & V)); break;
    case 0x70: branch(p & V); break;
    case 0x90: branch(!(p & C)); break;
    case 0xB0: branch(p & C); break;
    case 0xD0: branch(!(p & Z)); break;
    case 0xF0: branch(p & Z); break;

    // Jumps
    case 0x4C: pc = fetch16(); break;
    case 0x6C: {
        // The pointer's high byte is read from the same page.
        const uint16_t ptr = fetch16();
        const uint8_t lo = _bus.read(ptr);
        pc = lo | _bus.read((ptr & 0xFF00) | uint8_t(ptr + 1)) << 8;
        break;
    }
    case 0x20: {
        const uint16_t target = fetch16();
        push16(pc - 1);
        pc = target;
        break;
    }
    case 0x60: rts(); break;
    case 0x40:
        p = (pull() & ~B) | U;
        pc = pull16();
        break;
    case 0x00:
        pc++;
        interrupt(0xFFFE, true);
        break;
    case 0xEA: break;

    // JAM
    case 0x02: case 0x12: case 0x22: case 0x32: case 0x42: case 0x52:
    case 0x62: case 0x72: case 0x92: case 0xB2: case 0xD2: case 0xF2:
        jammed = true;
        pc--;
        break;

    default: pc += operandBytes(op); break;
    }
}

} // namespace retro
