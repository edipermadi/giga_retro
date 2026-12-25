#include "z80.h"

namespace retro {

namespace {

uint8_t parity(uint8_t v) {
    v ^= v >> 4;
    v ^= v >> 2;
    v ^= v >> 1;
    return v & 1 ? 0 : Z80::PF;
}
uint8_t sign(uint8_t v) { return (v & (Z80::SF | Z80::YF | Z80::XF)) | (v ? 0 : Z80::ZF); }

constexpr uint8_t kXY = Z80::XF | Z80::YF;

} // namespace

void Z80::reset() {
    pc = 0;
    i = refresh = im = 0;
    iff1 = iff2 = halted = _nmi = _eiDelay = false;
    setPair(AF, 0xFFFF);
    sp = 0xFFFF;
}

void Z80::setPair(uint8_t n, uint16_t v) {
    if (n == AF) {
        r[A] = v >> 8;
        r[F] = uint8_t(v);
    } else {
        r[n * 2] = v >> 8;
        r[n * 2 + 1] = uint8_t(v);
    }
}

void Z80::exchange(uint8_t n) {
    const uint16_t v = pair(n);
    setPair(n, shadow[n]);
    shadow[n] = v;
}

uint8_t Z80::opcode() {
    refresh = (refresh & 0x80) | ((refresh + 1) & 0x7F);
    return byte();
}

uint16_t Z80::word() {
    const uint8_t low = byte();
    return low | byte() << 8;
}
uint16_t Z80::readWord(uint16_t a) { return _bus.read(a) | _bus.read(uint16_t(a + 1)) << 8; }
void Z80::writeWord(uint16_t a, uint16_t v) {
    _bus.write(a, uint8_t(v));
    _bus.write(uint16_t(a + 1), v >> 8);
}

void Z80::push(uint16_t v) {
    _bus.write(--sp, v >> 8);
    _bus.write(--sp, uint8_t(v));
}
uint16_t Z80::pop() {
    const uint16_t v = readWord(sp);
    sp += 2;
    return v;
}

bool Z80::condition(uint8_t n) const {
    static const uint8_t flags[] = {ZF, CF, PF, SF};
    return bool(r[F] & flags[n >> 1]) == bool(n & 1);
}

uint16_t Z80::memory() {
    if (!_index) return pair(HL);
    _t += 8;
    return wz = uint16_t(*_index + int8_t(byte()));
}

void Z80::setHl(uint16_t v) {
    if (_index) *_index = v;
    else setPair(HL, v);
}
void Z80::setPairOrSp(uint8_t n, uint16_t v) {
    if (n == HL) setHl(v);
    else if (n == 3) sp = v;
    else setPair(n, v);
}

uint8_t Z80::get(uint8_t n) const {
    if (_index && n == H) return *_index >> 8;
    if (_index && n == L) return uint8_t(*_index);
    return r[n];
}
void Z80::set(uint8_t n, uint8_t v) {
    if (_index && n == H) *_index = uint16_t(v << 8 | (*_index & 0xFF));
    else if (_index && n == L) *_index = uint16_t((*_index & 0xFF00) | v);
    else r[n] = v;
}

void Z80::jumpRelative() {
    const int8_t d = int8_t(byte());
    pc = wz = uint16_t(pc + d);
    _t += 5;
}
void Z80::call(uint16_t to) {
    push(pc);
    pc = wz = to;
}

uint32_t Z80::step() {
    if (_nmi) {
        _nmi = _eiDelay = iff1 = halted = false;
        q = 0;
        refresh = (refresh & 0x80) | ((refresh + 1) & 0x7F);
        call(0x66);
        return 11;
    }
    if (interrupt && iff1 && !_eiDelay) {
        iff1 = iff2 = halted = false;
        q = 0;
        refresh = (refresh & 0x80) | ((refresh + 1) & 0x7F);
        const uint8_t vector = _bus.acknowledge();
        if (im == 2) {
            call(readWord(uint16_t(i << 8 | vector)));
            return 19;
        }
        call(0x38);
        return 13;
    }
    _eiDelay = false;
    if (halted) {
        refresh = (refresh & 0x80) | ((refresh + 1) & 0x7F);
        return 4;
    }
    _index = nullptr;
    _t = 4;
    uint8_t op = opcode();
    if (op == 0xDD || op == 0xFD) {
        _index = op == 0xDD ? &ix : &iy;
        op = _bus.read(pc);
        if (op == 0xDD || op == 0xFD) { // only the last of several counts
            q = 0;
            return _t;
        }
        opcode();
        _t += 4;
        if (op == 0xED) _index = nullptr;
    }
    const uint8_t before = _index ? 0 : q; // a prefix counts as an instruction here
    q = 0;
    if (op == 0x37 || op == 0x3F) q = before; // SCF and CCF look at it
    execute(op);
    return _t;
}

void Z80::execute(uint8_t op) {
    const uint8_t y = op >> 3 & 7, z = op & 7;
    switch (op >> 6) {
    case 0: block0(op); break;
    case 1: // LD
        if (op == 0x76) {
            halted = true;
        } else if (z == 6) {
            r[y] = _bus.read(memory()); // H and L stay themselves next to (IX+d)
            _t += 3;
        } else if (y == 6) {
            const uint16_t at = memory();
            _bus.write(at, r[z]);
            _t += 3;
        } else {
            set(y, get(z));
        }
        break;
    case 2:
        if (z == 6) {
            alu(y, _bus.read(memory()));
            _t += 3;
        } else {
            alu(y, get(z));
        }
        break;
    default: block3(op);
    }
}

void Z80::block0(uint8_t op) {
    const uint8_t y = op >> 3 & 7, p = y >> 1;
    switch (op & 7) {
    case 0:
        if (y == 0) break;
        if (y == 1) {
            exchangeAF();
            break;
        }
        _t += y == 2 ? 4 : 3;
        if (y == 2 ? --r[B] != 0 : y == 3 || condition(y - 4)) jumpRelative();
        else pc++;
        break;
    case 1:
        if (y & 1) {
            add16(pairOrSp(p));
            _t += 7;
        } else {
            setPairOrSp(p, word());
            _t += 6;
        }
        break;
    case 2: {
        const uint16_t at = p < 2 ? pair(p) : word();
        _t += p < 2 ? 3 : p == 2 ? 12 : 9;
        wz = at + 1;
        if (p == 2) {
            if (y & 1) setHl(readWord(at));
            else writeWord(at, hl());
        } else if (y & 1) {
            r[A] = _bus.read(at);
        } else {
            _bus.write(at, r[A]);
            wz = uint16_t(r[A] << 8 | (wz & 0xFF));
        }
        break;
    }
    case 3:
        setPairOrSp(p, uint16_t(pairOrSp(p) + (y & 1 ? -1 : 1)));
        _t += 2;
        break;
    case 4:
    case 5:
        if (y == 6) {
            const uint16_t at = memory();
            _bus.write(at, increment(_bus.read(at), op & 1));
            _t += 7;
        } else {
            set(y, increment(get(y), op & 1));
        }
        break;
    case 6:
        if (y == 6) {
            const uint16_t at = memory();
            _bus.write(at, byte());
            _t += _index ? 3 : 6; // the value is read while adding the offset
        } else {
            set(y, byte());
            _t += 3;
        }
        break;
    default:
        if (y < 4) {
            rotateA(y);
        } else if (y == 4) {
            daa();
        } else if (y == 5) {
            r[A] = ~r[A];
            setFlags((r[F] & (SF | ZF | PF | CF)) | HF | NF | (r[A] & kXY));
        } else {
            const uint8_t xy = ((q ^ r[F]) | r[A]) & kXY, kept = r[F] & (SF | ZF | PF);
            if (y == 6) setFlags(kept | xy | CF);
            else setFlags(kept | xy | (r[F] & CF ? HF : CF));
        }
    }
}

void Z80::block3(uint8_t op) {
    const uint8_t y = op >> 3 & 7, p = y >> 1;
    switch (op & 7) {
    case 0:
        _t += 1;
        if (!condition(y)) break;
        pc = wz = pop();
        _t += 6;
        break;
    case 1:
        if (!(y & 1)) {
            const uint16_t v = pop();
            if (p == HL) setHl(v);
            else setPair(p, v);
            _t += 6;
        } else if (p == 0) {
            pc = wz = pop();
            _t += 6;
        } else if (p == 1) {
            exchangeAll();
        } else if (p == 2) {
            pc = hl();
        } else {
            sp = hl();
            _t += 2;
        }
        break;
    case 2:
        wz = word();
        if (condition(y)) pc = wz;
        _t += 6;
        break;
    case 3:
        switch (y) {
        case 0:
            pc = wz = word();
            _t += 6;
            break;
        case 1: bits(); break;
        case 2: {
            const uint8_t port = byte();
            _bus.output(uint16_t(r[A] << 8 | port), r[A]);
            wz = uint16_t(r[A] << 8 | uint8_t(port + 1));
            _t += 7;
            break;
        }
        case 3: {
            const uint16_t port = uint16_t(r[A] << 8 | byte());
            r[A] = _bus.input(port);
            wz = port + 1;
            _t += 7;
            break;
        }
        case 4: {
            const uint16_t v = readWord(sp);
            writeWord(sp, hl());
            setHl(v);
            wz = v;
            _t += 15;
            break;
        }
        case 5: {
            const uint16_t v = pair(DE); // never IX or IY
            setPair(DE, pair(HL));
            setPair(HL, v);
            break;
        }
        case 6: iff1 = iff2 = false; break;
        default: iff1 = iff2 = _eiDelay = true;
        }
        break;
    case 4:
        wz = word();
        _t += 6;
        if (!condition(y)) break;
        call(wz);
        _t += 7;
        break;
    case 5:
        if (!(y & 1)) {
            push(p == HL ? hl() : pair(p));
            _t += 7;
        } else if (p == 0) {
            const uint16_t to = word();
            call(to);
            _t += 13;
        } else { // ED; the other prefixes never get here
            extended();
        }
        break;
    case 6:
        alu(y, byte());
        _t += 3;
        break;
    default:
        call(op & 0x38);
        _t += 7;
    }
}

// --- CB: rotates, shifts and single bits -----------------------------------

void Z80::bits() {
    uint16_t at = 0;
    uint8_t op;
    if (_index) { // the offset comes before the last opcode byte, which is read as data
        at = memory();
        op = byte();
    } else {
        op = opcode();
        at = pair(HL);
        _t += 4;
    }
    const uint8_t n = op >> 3 & 7, z = op & 7;
    const bool inMemory = _index || z == 6;
    uint8_t v = inMemory ? _bus.read(at) : r[z];
    if (inMemory) _t += 4;
    if (op >> 6 == 1) { // BIT
        const uint8_t bit = v & 1 << n;
        setFlags((r[F] & CF) | HF | (bit & SF) | (bit ? 0 : ZF | PF) | ((inMemory ? wz >> 8 : v) & kXY));
        return;
    }
    if (op >> 6 == 0) v = rotate(n, v);
    else if (op >> 6 == 2) v &= ~(1 << n);
    else v |= 1 << n;
    if (inMemory) {
        _bus.write(at, v);
        _t += 3;
    }
    if (z != 6) r[z] = v; // with IX or IY, a copy
}

// --- ED --------------------------------------------------------------------

void Z80::extended() {
    const uint8_t op = opcode(), y = op >> 3 & 7, p = y >> 1;
    _t += 4;
    if (op >= 0xA0 && op < 0xC0 && (op & 7) < 4) {
        repeatable(op);
        return;
    }
    if (op >> 6 != 1) return;
    switch (op & 7) {
    case 0: {
        wz = pair(BC) + 1;
        const uint8_t v = _bus.input(pair(BC));
        if (y != 6) r[y] = v;
        setFlags((r[F] & CF) | sign(v) | parity(v));
        _t += 4;
        break;
    }
    case 1:
        _bus.output(pair(BC), y == 6 ? 0 : r[y]);
        wz = pair(BC) + 1;
        _t += 4;
        break;
    case 2:
        addCarry16(pairOrSp(p), !(y & 1));
        _t += 7;
        break;
    case 3: {
        const uint16_t at = word();
        if (y & 1) setPairOrSp(p, readWord(at));
        else writeWord(at, pairOrSp(p));
        wz = at + 1;
        _t += 12;
        break;
    }
    case 4: {
        const uint8_t v = r[A];
        r[A] = 0;
        alu(2, v);
        break;
    }
    case 5:
        iff1 = iff2;
        pc = wz = pop();
        _t += 6;
        if (y == 1) _bus.returnFromInterrupt();
        break;
    case 6: im = (y & 3) < 2 ? 0 : (y & 3) - 1; break;
    default:
        if (y >= 6) break;
        if (y >= 4) { // RRD, RLD
            const uint16_t at = pair(HL);
            const uint8_t v = _bus.read(at);
            _bus.write(at, y == 4 ? uint8_t(r[A] << 4 | v >> 4) : uint8_t(v << 4 | (r[A] & 15)));
            r[A] = (r[A] & 0xF0) | (y == 4 ? v & 15 : v >> 4);
            setFlags((r[F] & CF) | sign(r[A]) | parity(r[A]));
            wz = at + 1;
            _t += 10;
            break;
        }
        _t += 1;
        if (y == 0) i = r[A];
        else if (y == 1) refresh = r[A];
        else {
            r[A] = y == 2 ? i : refresh;
            setFlags((r[F] & CF) | sign(r[A]) | (iff2 ? PF : 0));
        }
    }
}

// LDI, CPI, INI and OUTI, down or up, once or repeated
void Z80::repeatable(uint8_t op) {
    const int step = op & 8 ? -1 : 1;
    const uint16_t at = pair(HL);
    bool again = false;
    uint8_t v = 0;
    _t += 8;
    switch (op & 3) {
    case 0: {
        const uint16_t to = pair(DE);
        v = _bus.read(at);
        _bus.write(to, v);
        setPair(DE, uint16_t(to + step));
        setPair(BC, uint16_t(pair(BC) - 1));
        v += r[A];
        again = pair(BC);
        setFlags((r[F] & (SF | ZF | CF)) | (v & XF) | (v & 2 ? YF : 0) | (again ? PF : 0));
        break;
    }
    case 1: {
        v = _bus.read(at);
        uint8_t difference = r[A] - v;
        const bool half = (r[A] & 15) < (v & 15);
        setPair(BC, uint16_t(pair(BC) - 1));
        uint8_t f = (r[F] & CF) | NF | (difference & SF) | (difference ? 0 : ZF) | (half ? HF : 0);
        again = pair(BC) && difference;
        if (half) difference--;
        f |= (difference & XF) | (difference & 2 ? YF : 0) | (pair(BC) ? PF : 0);
        setFlags(f);
        wz += step;
        break;
    }
    default: {
        unsigned sum;
        if (op & 1) {
            v = _bus.read(at);
            r[B]--;
            _bus.output(pair(BC), v);
            wz = uint16_t(pair(BC) + step);
            sum = v + uint8_t(at + step);
        } else {
            v = _bus.input(pair(BC));
            wz = uint16_t(pair(BC) + step);
            r[B]--;
            _bus.write(at, v);
            sum = v + uint8_t(r[C] + step);
        }
        again = r[B];
        setFlags(sign(r[B]) | (v & 0x80 ? NF : 0) | (sum > 0xFF ? HF | CF : 0) | parity((sum & 7) ^ r[B]));
    }
    }
    setPair(HL, uint16_t(at + step));
    if (!(op & 0x10) || !again) return;
    pc -= 2;
    wz = pc + 1;
    _t += 5;
    uint8_t f = (r[F] & ~kXY) | (pc >> 8 & kXY);
    if (op & 2) { // the extra cycles pass B through the adder once more
        const uint8_t b = r[B];
        if (f & CF) {
            const bool down = f & NF;
            f ^= parity((down ? b - 1 : b + 1) & 7) ^ PF;
            f = (f & ~HF) | ((b & 15) == (down ? 0 : 15) ? HF : 0);
        } else {
            f ^= parity(b & 7) ^ PF;
        }
    }
    setFlags(f);
}

// --- Arithmetic ------------------------------------------------------------

void Z80::alu(uint8_t op, uint8_t v) {
    const uint8_t a = r[A];
    if (op >= 4 && op < 7) {
        r[A] = op == 4 ? a & v : op == 5 ? a ^ v : a | v;
        setFlags(sign(r[A]) | parity(r[A]) | (op == 4 ? HF : 0));
        return;
    }
    const bool down = op >= 2, carry = (op == 1 || op == 3) && r[F] & CF;
    const unsigned sum = down ? a - v - carry : a + v + carry;
    const uint8_t result = uint8_t(sum), carries = a ^ v ^ result;
    const uint8_t overflow = (down ? a ^ v : ~(a ^ v)) & (a ^ result) & 0x80;
    uint8_t f = sign(result) | (carries & HF) | (overflow ? PF : 0) | (down ? NF : 0) | (sum >> 8 & CF);
    if (op == 7) f = (f & ~kXY) | (v & kXY);
    else r[A] = result;
    setFlags(f);
}

uint8_t Z80::increment(uint8_t v, bool down) {
    const uint8_t result = down ? v - 1 : v + 1;
    setFlags((r[F] & CF) | sign(result) | ((v ^ result) & HF) | (v == (down ? 0x80 : 0x7F) ? PF : 0) |
             (down ? NF : 0));
    return result;
}

uint8_t Z80::rotate(uint8_t op, uint8_t v) {
    const bool carry = r[F] & CF, right = op & 1;
    const bool out = right ? v & 1 : v >> 7;
    static const uint8_t kinds[] = {0, 0, 1, 1, 2, 3, 4, 2}; // what comes in, for each instruction
    const uint8_t kind = kinds[op];
    const bool in = kind == 0 ? out : kind == 1 ? carry : kind == 3 ? v >> 7 : kind == 4;
    v = right ? uint8_t(v >> 1 | in << 7) : uint8_t(v << 1 | in);
    setFlags(sign(v) | parity(v) | (out ? CF : 0));
    return v;
}

void Z80::rotateA(uint8_t op) {
    const uint8_t kept = r[F] & (SF | ZF | PF);
    r[A] = rotate(op, r[A]);
    setFlags(kept | (r[A] & kXY) | (r[F] & CF));
}

void Z80::daa() {
    const uint8_t a = r[A], f = r[F];
    uint8_t adjust = 0, carry = f & CF;
    if (f & HF || (a & 15) > 9) adjust = 6;
    if (carry || a > 0x99) {
        adjust |= 0x60;
        carry = CF;
    }
    r[A] = f & NF ? a - adjust : a + adjust;
    setFlags(sign(r[A]) | parity(r[A]) | (f & NF) | carry | ((a ^ r[A]) & HF));
}

void Z80::add16(uint16_t v) {
    const uint16_t a = hl();
    const uint32_t sum = uint32_t(a) + v;
    wz = a + 1;
    setHl(uint16_t(sum));
    setFlags((r[F] & (SF | ZF | PF)) | (sum >> 8 & kXY) | ((a ^ v ^ sum) >> 8 & HF) | (sum >> 16 & CF));
}

void Z80::addCarry16(uint16_t v, bool down) {
    const uint16_t a = pair(HL);
    const uint32_t carry = r[F] & CF, sum = down ? a - v - carry : a + v + carry;
    const uint16_t result = uint16_t(sum);
    const uint16_t overflow = (down ? a ^ v : ~(a ^ v)) & (a ^ result) & 0x8000;
    wz = a + 1;
    setPair(HL, result);
    setFlags((result >> 8 & (SF | kXY)) | (result ? 0 : ZF) | ((a ^ v ^ sum) >> 8 & HF) | (overflow ? PF : 0) |
             (down ? NF : 0) | (sum >> 16 & CF));
}

} // namespace retro
