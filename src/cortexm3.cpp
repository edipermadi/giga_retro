#include "cortexm3.h"

namespace retro {
namespace {

int32_t extend(uint32_t value, int bits) { return int32_t(value << (32 - bits)) >> (32 - bits); }
int count(uint32_t list) { return __builtin_popcount(list); }

} // namespace

void CortexM3::reset() {
    for (int i = 0; i < 13; i++) r[i] = 0;
    r[14] = 0xFFFFFFFF;
    setApsr(0);
    it = 0;
    event = None;
    _exclusive = false;
    _processSp = 0;
    _primask = _basepri = _faultmask = _control = 0;
}

void CortexM3::setApsr(uint32_t value) {
    n = value >> 31;
    z = value >> 30 & 1;
    c = value >> 29 & 1;
    v = value >> 28 & 1;
    q = value >> 27 & 1;
}

bool CortexM3::condition(int code) const {
    bool yes = true;
    switch (code >> 1) {
    case 0: yes = z; break;
    case 1: yes = c; break;
    case 2: yes = n; break;
    case 3: yes = v; break;
    case 4: yes = c && !z; break;
    case 5: yes = n == v; break;
    case 6: yes = n == v && !z; break;
    default: return true;
    }
    return yes != bool(code & 1);
}

void CortexM3::set(int i, uint32_t value) {
    if (i == 15) jump(value);
    else r[i] = i == 13 ? value & ~3u : value;
}

void CortexM3::exchange(uint32_t to) {
    if (to & 1) jump(to);
    else fail(NotThumb, to);
}

uint32_t CortexM3::add(uint32_t a, uint32_t b, bool carry, bool setFlags) {
    const uint64_t sum = uint64_t(a) + b + carry;
    const uint32_t result = uint32_t(sum);
    if (setFlags) {
        flags(result);
        c = sum >> 32;
        v = ((a ^ result) & (b ^ result)) >> 31;
    }
    return result;
}

uint32_t CortexM3::shift(uint32_t x, Shift type, uint32_t n, bool &carry) {
    if (type == RRX) {
        const uint32_t result = uint32_t(carry) << 31 | x >> 1;
        carry = x & 1;
        return result;
    }
    if (!n) return x;
    switch (type) {
    case LSL:
        carry = n <= 32 && (x >> (32 - n) & 1);
        return n < 32 ? x << n : 0;
    case LSR:
        carry = n <= 32 && (x >> (n - 1) & 1);
        return n < 32 ? x >> n : 0;
    case ASR:
        if (n > 32) n = 32;
        carry = n == 32 ? x >> 31 : x >> (n - 1) & 1;
        return n == 32 ? uint32_t(int32_t(x) >> 31) : uint32_t(int32_t(x) >> n);
    default:
        n &= 31;
        if (n) x = x >> n | x << (32 - n);
        carry = x >> 31;
        return x;
    }
}

// The amounts 0 mean something else, except for LSL.
uint32_t CortexM3::shiftImmediate(uint32_t x, int type, int n, bool &carry) {
    if (!n && type == ROR) return shift(x, RRX, 1, carry);
    return shift(x, Shift(type), n || type == LSL ? uint32_t(n) : 32, carry);
}

// --- Memory ----------------------------------------------------------------

bool CortexM3::load(uint32_t addr, int size, uint32_t &value) {
    _cycles++;
    if (_bus.read(addr, size, value)) return true;
    fail(NoMemory, addr);
    return false;
}

bool CortexM3::store(uint32_t addr, int size, uint32_t value) {
    _cycles++;
    if (_bus.write(addr, size, value)) return true;
    fail(NoMemory, addr);
    return false;
}

void CortexM3::loadTo(int rt, uint32_t addr, int size, bool sign) {
    uint32_t value;
    if (!load(addr, size, value)) return;
    if (sign) value = uint32_t(extend(value, size * 8));
    if (rt == 15) exchange(value);
    else set(rt, value);
}

void CortexM3::loadMany(int rn, uint32_t start, uint32_t list, bool writeBack, uint32_t end) {
    if (start & 3) return fail(Unaligned, start);
    uint32_t values[16];
    for (int i = 0; i < 16; i++)
        if (list >> i & 1) {
            if (!load(start, 4, values[i])) return;
            start += 4;
        }
    if (list >> 15 && !(values[15] & 1)) return fail(NotThumb, values[15]);
    if (writeBack && !(list >> rn & 1)) set(rn, end);
    for (int i = 0; i < 16; i++)
        if (list >> i & 1) set(i, values[i]);
}

void CortexM3::storeMany(int rn, uint32_t start, uint32_t list, bool writeBack, uint32_t end) {
    if (start & 3) return fail(Unaligned, start);
    for (int i = 0; i < 16; i++)
        if (list >> i & 1) {
            if (!store(start, 4, r[i])) return;
            start += 4;
        }
    if (writeBack) set(rn, end);
}

// --- 16-bit instructions ---------------------------------------------------

uint32_t CortexM3::step() {
    event = None;
    _at = r[15];
    _cycles = 1;
    uint32_t op, low = 0;
    if (!_bus.read(_at, 2, op)) {
        fail(NoMemory, _at);
        return _cycles;
    }
    const bool wide = op >= 0xE800;
    if (wide && !_bus.read(_at + 2, 2, low)) {
        fail(NoMemory, _at + 2);
        return _cycles;
    }
    _next = _at + (wide ? 4 : 2);

    const uint8_t block = it;
    const bool starts = (op & 0xFF00) == 0xBF00 && op & 15; // IT
    if (!(block & 15) || condition(block >> 4) || (op & 0xFF00) == 0xBE00) {
        if (wide) step32(op, low);
        else step16(op);
        if (event >= Breakpoint) return _cycles;
    }
    if (!starts) it = block & 7 ? uint8_t((block & 0xE0) | (block << 1 & 0x1F)) : 0;
    r[15] = _next;
    return _cycles;
}

void CortexM3::step16(uint32_t op) {
    const bool s = !(it & 15); // inside an IT block the flags stay
    const int rd = op & 7, rm = op >> 3 & 7, high = op >> 8 & 7;
    const uint32_t imm5 = op >> 6 & 31, imm8 = op & 0xFF;
    switch (op >> 12) {
    case 0: case 1: {
        if (op >> 11 != 3) { // LSL, LSR, ASR
            bool carry = c;
            const uint32_t result = shiftImmediate(r[rm], op >> 11 & 3, int(imm5), carry);
            r[rd] = result;
            if (s) flags(result), c = carry;
            break;
        }
        const uint32_t b = op >> 10 & 1 ? op >> 6 & 7 : r[op >> 6 & 7];
        r[rd] = op >> 9 & 1 ? add(r[rm], ~b, true, s) : add(r[rm], b, false, s);
        break;
    }
    case 2: case 3:
        switch (op >> 11 & 3) {
        case 0:
            r[high] = imm8;
            if (s) flags(imm8);
            break;
        case 1: add(r[high], ~imm8, true, true); break;
        case 2: r[high] = add(r[high], imm8, false, s); break;
        default: r[high] = add(r[high], ~imm8, true, s);
        }
        break;
    case 4: {
        if (op >= 0x4800) {
            loadTo(high, (reg(15) & ~3u) + imm8 * 4, 4, false);
            break;
        }
        if (op < 0x4400) {
            process16(op >> 6 & 15, rd, rm);
            break;
        }
        const int to = rd | (op >> 4 & 8), from = op >> 3 & 15;
        switch (op >> 8 & 3) {
        case 0: set(to, reg(to) + reg(from)); break;
        case 1: add(reg(to), ~reg(from), true, true); break;
        case 2: set(to, reg(from)); break;
        default: {
            const uint32_t target = reg(from);
            if (op & 0x80) r[14] = _next | 1;
            exchange(target);
        }
        }
        break;
    }
    case 5: {
        static const uint8_t sizes[] = {4, 2, 1, 1, 4, 2, 1, 2};
        const int which = op >> 9 & 7;
        const uint32_t addr = r[rm] + r[op >> 6 & 7];
        if (which < 3) store(addr, sizes[which], r[rd]);
        else loadTo(rd, addr, sizes[which], which == 3 || which == 7);
        break;
    }
    case 6: case 7: case 8: {
        const int size = op >> 12 == 6 ? 4 : op >> 12 == 7 ? 1 : 2;
        const uint32_t addr = r[rm] + imm5 * uint32_t(size);
        if (op & 0x800) loadTo(rd, addr, size, false);
        else store(addr, size, r[rd]);
        break;
    }
    case 9:
        if (op & 0x800) loadTo(high, r[13] + imm8 * 4, 4, false);
        else store(r[13] + imm8 * 4, 4, r[high]);
        break;
    case 10: r[high] = (op & 0x800 ? r[13] : reg(15) & ~3u) + imm8 * 4; break;
    case 11: misc16(op); break;
    case 12: {
        const uint32_t start = r[high], end = start + 4u * uint32_t(count(imm8));
        if (!imm8) fail(Undefined);
        else if (op & 0x800) loadMany(high, start, imm8, true, end);
        else storeMany(high, start, imm8, true, end);
        break;
    }
    case 13:
        if (high == 7 && op & 0x800) fail(Service, imm8); // 1111, and 1110 is undefined
        else if (high == 6 && op & 0x800) fail(Undefined);
        else if (condition(op >> 8 & 15)) jump(reg(15) + uint32_t(extend(imm8, 8) * 2));
        break;
    default: jump(reg(15) + uint32_t(extend(op & 0x7FF, 11) * 2));
    }
}

void CortexM3::process16(int op, int rd, int rm) {
    const bool s = !(it & 15);
    const uint32_t a = r[rd], b = r[rm];
    uint32_t result;
    bool carry = c;
    switch (op) {
    case 0: result = a & b; break;
    case 1: result = a ^ b; break;
    case 2: result = shift(a, LSL, b & 0xFF, carry); break;
    case 3: result = shift(a, LSR, b & 0xFF, carry); break;
    case 4: result = shift(a, ASR, b & 0xFF, carry); break;
    case 5: r[rd] = add(a, b, c, s); return;
    case 6: r[rd] = add(a, ~b, c, s); return;
    case 7: result = shift(a, ROR, b & 0xFF, carry); break;
    case 8: flags(a & b); return;
    case 9: r[rd] = add(~b, 0, true, s); return;
    case 10: add(a, ~b, true, true); return;
    case 11: add(a, b, false, true); return;
    case 12: result = a | b; break;
    case 13: result = a * b; break;
    case 14: result = a & ~b; break;
    default: result = ~b;
    }
    r[rd] = result;
    if (s) flags(result), c = carry;
}

void CortexM3::misc16(uint32_t op) {
    const int rd = op & 7, rm = op >> 3 & 7;
    const uint32_t offset = (op & 0x7F) * 4;
    switch (op >> 8 & 15) {
    case 0: set(13, op & 0x80 ? r[13] - offset : r[13] + offset); break;
    case 1: case 3: case 9: case 11: // CBZ, CBNZ
        if (!r[rd] != bool(op & 0x800)) jump(reg(15) + ((op >> 3 & 0x40) | (op >> 2 & 0x3E)));
        break;
    case 2:
        switch (op >> 6 & 3) {
        case 0: r[rd] = uint32_t(int16_t(r[rm])); break;
        case 1: r[rd] = uint32_t(int8_t(r[rm])); break;
        case 2: r[rd] = uint16_t(r[rm]); break;
        default: r[rd] = uint8_t(r[rm]);
        }
        break;
    case 4: case 5: { // PUSH
        const uint32_t list = (op & 0xFF) | (op & 0x100) << 6, start = r[13] - 4u * uint32_t(count(list));
        if (list) storeMany(13, start, list, true, start);
        else fail(Undefined);
        break;
    }
    case 12: case 13: { // POP
        const uint32_t list = (op & 0xFF) | (op & 0x100) << 7;
        if (list) loadMany(13, r[13], list, true, r[13] + 4u * uint32_t(count(list)));
        else fail(Undefined);
        break;
    }
    case 6:
        if ((op & 0xFFEC) != 0xB660) return fail(Undefined);
        if (op & 2) _primask = op >> 4 & 1; // CPSIE, CPSID
        if (op & 1) _faultmask = op >> 4 & 1;
        break;
    case 10: {
        const uint32_t x = r[rm], swapped = __builtin_bswap32(x);
        switch (op >> 6 & 3) {
        case 0: r[rd] = swapped; break;
        case 1: r[rd] = swapped >> 16 | swapped << 16; break;
        case 3: r[rd] = uint32_t(int16_t(swapped >> 16)); break;
        default: fail(Undefined);
        }
        break;
    }
    case 14: fail(Breakpoint, op & 0xFF); break;
    case 15:
        if (op & 15) it = uint8_t(op);
        else if (op == 0xBF20 || op == 0xBF30) fail(Sleep); // the others are NOP, YIELD and SEV
        break;
    default: fail(Undefined);
    }
}

// --- 32-bit instructions ---------------------------------------------------

void CortexM3::step32(uint32_t op, uint32_t low) {
    const int rn = op & 15, rd = low >> 8 & 15;
    if (op >> 11 == 0x1D) {
        if (op & 0x400) return fail(Undefined); // coprocessors
        if (op & 0x200) { // data processing with a shifted register
            bool carry = c;
            const uint32_t operand =
                shiftImmediate(reg(low & 15), low >> 4 & 3, int((low >> 10 & 0x1C) | (low >> 6 & 3)), carry);
            return process(op >> 5 & 15, op >> 4 & 1, rn, rd, operand, carry);
        }
        if (op & 0x40) return dualOrExclusive(op, low);
        const int mode = op >> 7 & 3;
        if (mode == 0 || mode == 3 || !low) return fail(Undefined);
        const uint32_t size = 4u * uint32_t(count(low)), base = r[rn];
        const uint32_t start = mode == 1 ? base : base - size, end = mode == 1 ? base + size : start;
        if (op & 0x10) loadMany(rn, start, low, op & 0x20, end);
        else storeMany(rn, start, low, op & 0x20, end);
        return;
    }
    if (op >> 11 == 0x1E) {
        if (low & 0x8000) return branches(op, low);
        if (op & 0x200) return plainImmediate(op, low);
        // A byte in one of four patterns, or rotated
        const uint32_t imm12 = (op & 0x400) << 1 | (low >> 4 & 0x700) | (low & 0xFF), byte = imm12 & 0xFF;
        uint32_t operand = byte;
        bool carry = c;
        switch (imm12 >> 8) {
        case 0: break;
        case 1: operand = byte * 0x00010001; break;
        case 2: operand = byte * 0x01000100; break;
        case 3: operand = byte * 0x01010101; break;
        default: operand = shift(byte | 0x80, ROR, imm12 >> 7, carry);
        }
        return process(op >> 5 & 15, op >> 4 & 1, rn, rd, operand, carry);
    }
    if (op & 0x400) return fail(Undefined); // coprocessors
    if (!(op & 0x200)) return loadStore(op, low);
    if (op & 0x100) return multiply(op, low);
    registers(op, low);
}

void CortexM3::process(int op, bool s, int rn, int rd, uint32_t b, bool carry) {
    const uint32_t a = reg(rn);
    const bool test = rd == 15; // TST, TEQ, CMN and CMP
    uint32_t result;
    if (test && !(s && (op == 0 || op == 4 || op == 8 || op == 13))) return fail(Undefined);
    switch (op) {
    case 0: result = a & b; break;
    case 1: result = a & ~b; break;
    case 2: result = rn == 15 ? b : a | b; break;   // MOV
    case 3: result = rn == 15 ? ~b : a | ~b; break; // MVN
    case 4: result = a ^ b; break;
    case 8: result = add(a, b, false, s); break;
    case 10: result = add(a, b, c, s); break;
    case 11: result = add(a, ~b, c, s); break;
    case 13: result = add(a, ~b, true, s); break;
    case 14: result = add(~a, b, true, s); break;
    default: return fail(Undefined);
    }
    if (s && op < 8) flags(result), c = carry;
    if (!test) set(rd, result);
}

void CortexM3::plainImmediate(uint32_t op, uint32_t low) {
    const int rn = op & 15, rd = low >> 8 & 15;
    const uint32_t imm12 = (op & 0x400) << 1 | (low >> 4 & 0x700) | (low & 0xFF);
    const int lsb = int((low >> 10 & 0x1C) | (low >> 6 & 3)), width = int(low & 31);
    const uint32_t base = rn == 15 ? reg(15) & ~3u : r[rn];
    if (rd == 15) return fail(Undefined);
    switch (op >> 4 & 31) {
    case 0: set(rd, base + imm12); break;
    case 10: set(rd, base - imm12); break;
    case 4: set(rd, uint32_t(rn) << 12 | imm12); break;
    case 12: set(rd, uint32_t(rn) << 28 | imm12 << 16 | (r[rd] & 0xFFFF)); break;
    case 16: case 18: case 24: case 26: { // SSAT, USAT
        const bool isSigned = !(op & 0x80);
        if (op & 0x20 && !lsb) return fail(Undefined); // SSAT16, USAT16
        bool carry;
        const int32_t value = int32_t(shiftImmediate(r[rn], op & 0x20 ? ASR : LSL, lsb, carry));
        const int64_t most = (int64_t(1) << width) - 1;
        const int64_t least = isSigned ? -(int64_t(1) << width) : 0;
        const int64_t result = value > most ? most : value < least ? least : value;
        if (result != value) q = true;
        set(rd, uint32_t(result));
        break;
    }
    case 20: case 28: { // SBFX, UBFX
        if (lsb + width > 31) return fail(Undefined);
        const uint32_t field = r[rn] >> lsb;
        set(rd, op & 0x80 ? field & (0xFFFFFFFF >> (31 - width)) : uint32_t(extend(field, width + 1)));
        break;
    }
    case 22: { // BFI, BFC
        if (width < lsb) return fail(Undefined);
        const uint32_t mask = 0xFFFFFFFF >> (31 - (width - lsb)) << lsb;
        set(rd, (r[rd] & ~mask) | (rn == 15 ? 0 : r[rn] << lsb & mask));
        break;
    }
    default: fail(Undefined);
    }
}

void CortexM3::branches(uint32_t op, uint32_t low) {
    const uint32_t s = op >> 10 & 1, j1 = low >> 13 & 1, j2 = low >> 11 & 1;
    if (low & 0x1000) { // B and BL, with 24 bits
        const uint32_t offset = s << 24 | (~(j1 ^ s) & 1) << 23 | (~(j2 ^ s) & 1) << 22 | (op & 0x3FF) << 12 | (low & 0x7FF) << 1;
        if (low & 0x4000) r[14] = _next | 1;
        jump(reg(15) + uint32_t(extend(offset, 25)));
        return;
    }
    if (low & 0x4000) return fail(Undefined); // BLX to ARM code
    if ((op >> 7 & 7) != 7) {
        const uint32_t offset = s << 20 | j2 << 19 | j1 << 18 | (op & 0x3F) << 12 | (low & 0x7FF) << 1;
        if (condition(op >> 6 & 15)) jump(reg(15) + uint32_t(extend(offset, 21)));
        return;
    }
    switch (op >> 4 & 0x7F) {
    case 0x38: setSpecial(low & 0xFF, r[op & 15]); break;
    case 0x3A:
        if (low & 0x700) fail(Undefined);
        else if ((low & 0xFF) == 2 || (low & 0xFF) == 3) fail(Sleep);
        break;
    case 0x3B:
        switch (low >> 4 & 15) {
        case 2: _exclusive = false; break;
        case 4: case 5: case 6: break; // DSB, DMB, ISB
        default: fail(Undefined);
        }
        break;
    case 0x3E: set(low >> 8 & 15, special(low & 0xFF)); break;
    default: fail(Undefined);
    }
}

uint32_t CortexM3::special(int which) const {
    switch (which) {
    case 0: case 1: case 2: case 3: return apsr();
    case 8: return r[13];
    case 9: return _processSp;
    case 16: return _primask;
    case 17: case 18: return _basepri;
    case 19: return _faultmask;
    case 20: return _control;
    default: return 0;
    }
}

void CortexM3::setSpecial(int which, uint32_t value) {
    switch (which) {
    case 0: case 1: case 2: case 3: setApsr(value); break;
    case 8: r[13] = value & ~3u; break;
    case 9: _processSp = value & ~3u; break;
    case 16: _primask = value & 1; break;
    case 17: _basepri = uint8_t(value); break;
    case 18:
        if (value & 0xFF && (!_basepri || (value & 0xFF) < _basepri)) _basepri = uint8_t(value);
        break;
    case 19: _faultmask = value & 1; break;
    case 20: _control = value & 3; break;
    default: break;
    }
}

void CortexM3::loadStore(uint32_t op, uint32_t low) {
    const int rn = op & 15, rt = low >> 12;
    const int size = 1 << (op >> 5 & 3);
    const bool loads = op & 0x10, sign = op & 0x100;
    if (size == 8 || (sign && (!loads || size == 4)) || (rn == 15 && !loads)) return fail(Undefined);
    uint32_t addr = r[rn], after = 0;
    bool writeBack = false;
    if (rn == 15) {
        const uint32_t base = reg(15) & ~3u, offset = low & 0xFFF;
        addr = op & 0x80 ? base + offset : base - offset;
    } else if (op & 0x80) {
        addr += low & 0xFFF;
    } else if (low & 0x800) {
        const bool before = low & 0x400;
        writeBack = low & 0x100;
        if (!before && !writeBack) return fail(Undefined);
        after = low & 0x200 ? addr + (low & 0xFF) : addr - (low & 0xFF);
        if (before) addr = after;
    } else if (low & 0x7C0) {
        return fail(Undefined);
    } else {
        addr += r[low & 15] << (low >> 4 & 3);
    }
    if (loads && rt == 15 && size < 4) return; // PLD and other hints
    if (loads) {
        uint32_t value;
        if (!load(addr, size, value)) return;
        if (rt == 15 && !(value & 1)) return fail(NotThumb, value);
        if (writeBack) set(rn, after);
        if (rt == 15) exchange(value);
        else set(rt, sign ? uint32_t(extend(value, size * 8)) : value);
    } else {
        if (rt == 15) return fail(Undefined);
        if (store(addr, size, r[rt]) && writeBack) set(rn, after);
    }
}

void CortexM3::dualOrExclusive(uint32_t op, uint32_t low) {
    const int rn = op & 15, rt = low >> 12, rt2 = low >> 8 & 15;
    const bool before = op & 0x100, up = op & 0x80, writeBack = op & 0x20, loads = op & 0x10;
    const uint32_t offset = (low & 0xFF) * 4;
    if (before || writeBack) { // LDRD, STRD
        const uint32_t base = rn == 15 ? reg(15) & ~3u : r[rn], after = up ? base + offset : base - offset;
        const uint32_t addr = before ? after : base;
        if (addr & 3) return fail(Unaligned, addr);
        if (loads) {
            uint32_t first, second;
            if (!load(addr, 4, first) || !load(addr + 4, 4, second)) return;
            if (writeBack) set(rn, after);
            set(rt, first);
            set(rt2, second);
        } else if (store(addr, 4, r[rt]) && store(addr + 4, 4, r[rt2]) && writeBack) {
            set(rn, after);
        }
        return;
    }
    const int which = low >> 4 & 15;
    int size = 4;
    uint32_t addr = r[rn];
    if (!up) {
        addr += offset;
    } else if (loads && which < 2) { // TBB, TBH
        uint32_t halfwords;
        addr = reg(rn) + (r[low & 15] << which);
        if (load(addr, 1 << which, halfwords)) jump(reg(15) + halfwords * 2);
        return;
    } else if (which == 4 || which == 5) {
        size = which == 4 ? 1 : 2;
    } else {
        return fail(Undefined);
    }
    if (addr & uint32_t(size - 1)) return fail(Unaligned, addr);
    if (loads) {
        loadTo(rt, addr, size, false);
        _exclusive = true;
    } else {
        if (_exclusive && !store(addr, size, r[rt])) return;
        set(up ? int(low & 15) : rt2, !_exclusive); // 0 if it did
        _exclusive = false;
    }
}

void CortexM3::registers(uint32_t op, uint32_t low) {
    const int rn = op & 15, rd = low >> 8 & 15, rm = low & 15;
    const int which = op >> 4 & 15, kind = low >> 4 & 15;
    if (low >> 12 != 15) return fail(Undefined);
    if (which < 8 && kind == 0) {
        bool carry = c;
        const uint32_t result = shift(r[rn], Shift(which >> 1), r[rm] & 0xFF, carry);
        if (which & 1) flags(result), c = carry;
        return set(rd, result);
    }
    if (which < 6 && kind >= 8 && kind < 12 && rn == 15) {
        const int turn = (kind & 3) * 8;
        const uint32_t x = turn ? r[rm] >> turn | r[rm] << (32 - turn) : r[rm];
        switch (which) {
        case 0: return set(rd, uint32_t(int16_t(x)));
        case 1: return set(rd, uint16_t(x));
        case 4: return set(rd, uint32_t(int8_t(x)));
        case 5: return set(rd, uint8_t(x));
        default: return fail(Undefined);
        }
    }
    const uint32_t x = r[rm], swapped = __builtin_bswap32(x);
    if (which == 9 && kind == 8) return set(rd, swapped);
    if (which == 9 && kind == 9) return set(rd, swapped >> 16 | swapped << 16);
    if (which == 9 && kind == 11) return set(rd, uint32_t(int16_t(swapped >> 16)));
    if (which == 9 && kind == 10) {
        uint32_t reversed = 0;
        for (int i = 0; i < 32; i++) reversed |= (x >> i & 1) << (31 - i);
        return set(rd, reversed);
    }
    if (which == 11 && kind == 8) return set(rd, x ? uint32_t(__builtin_clz(x)) : 32);
    fail(Undefined);
}

void CortexM3::multiply(uint32_t op, uint32_t low) {
    const int ra = low >> 12, rd = low >> 8 & 15, kind = low >> 4 & 15, which = op >> 4 & 15;
    const uint32_t a = r[op & 15], b = r[low & 15];
    if (which == 0 && kind < 2) { // MUL, MLA, MLS
        if (ra == 15 && kind) return fail(Undefined);
        const uint32_t sum = ra == 15 ? 0 : r[ra];
        _cycles += ra != 15;
        return set(rd, kind ? sum - a * b : sum + a * b);
    }
    if (kind == 15 && (which == 9 || which == 11)) { // SDIV, UDIV; by zero gives zero
        if (ra != 15) return fail(Undefined);
        _cycles += 5;
        if (!b) return set(rd, 0);
        if (which == 11) return set(rd, a / b);
        return set(rd, a == 0x80000000 && b == 0xFFFFFFFF ? a : uint32_t(int32_t(a) / int32_t(b)));
    }
    if (kind) return fail(Undefined);
    const uint64_t before = uint64_t(r[rd]) << 32 | r[ra];
    const uint64_t isSigned = uint64_t(int64_t(int32_t(a)) * int32_t(b)), isUnsigned = uint64_t(a) * b;
    uint64_t result;
    switch (which) {
    case 8: result = isSigned; break;
    case 10: result = isUnsigned; break;
    case 12: result = before + isSigned; break;
    case 14: result = before + isUnsigned; break;
    default: return fail(Undefined);
    }
    _cycles += 3;
    set(ra, uint32_t(result));
    set(rd, uint32_t(result >> 32));
}

} // namespace retro
