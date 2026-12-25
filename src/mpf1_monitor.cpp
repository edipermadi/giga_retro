// The MPF-1's built-in monitor. See the declarations in mpf1.h.
#include "mpf1.h"

namespace retro {

namespace {

constexpr uint8_t kPitch1K = 65, kPitch2K = 31, kBeep = 0x55, kPowerUp = 0xA5;
constexpr uint16_t kSyncPeriods = 4000, kLeadPeriods = 1000;
constexpr uint8_t kPoint = 0x40, kDash = 0x02;

// Segment patterns, as port B takes them
constexpr uint8_t kFont[16] = {0xBD, 0x30, 0x9B, 0xBA, 0x36, 0xAE, 0xAF, 0x38,
                               0xBF, 0xBE, 0x3F, 0xA7, 0x8D, 0xB3, 0x8F, 0x0F};
constexpr uint8_t kS = 0xAE, kE = 0x8F, kD = 0xB3, kF = 0x0F, kA = 0x3F, kB = 0xA7, kC = 0x8D, kH = 0x37, kL = 0x85,
                  kI = 0x30, kX = 0x07, kY = 0xB6, kP = 0x1F, kR = 0x03, kG = 0xBE, kU = 0xA1;

// Messages, from the right
constexpr uint8_t kBanner[6] = {0x30, kDash, kDash, kF, kP, kU}; // uPF--1
constexpr uint8_t kErr[6] = {0, 0, kR, kR, kE, kDash};
constexpr uint8_t kSysSp[6] = {kP, kS, kDash, kS, kY, kS};
constexpr uint8_t kErrSp[7] = {kP, kS, kDash, kR, kR, kE, 0};
constexpr uint8_t kReg[6] = {0, 0, kDash, kG, kE, kR};

// For MOVE, RELA, TAPE WR and TAPE RD: start, end, destination, file name. A 0
// ends each list, also before the first, where it belongs to the text above.
constexpr uint8_t kParameterNames[16] = {kS, kE, kD, 0, kS, kD, 0, 0, kF, kS, kE, 0, kF, 0, 0, 0};

constexpr uint8_t kRegisterNames[32] = {
    kF, kA, kC, kB, kE, kD, kL, kH,
    kF | kPoint, kA, kC | kPoint, kB, kE | kPoint, kD, kL | kPoint, kH, // the second set
    kX, kI, kY, kI, kP, kS, kF, kI,
    kH, kF, kL, kF, kH | kPoint, kF, kL | kPoint, kF, // the halves of F and F'
};

// By place in the matrix: six rows for each column, from the right
constexpr uint8_t kKeyCodes[36] = {
    0x03, 0x07, 0x0B, 0x0F, 0x20, 0x21, 0x02, 0x06, 0x0A, 0x0E, 0x22, 0x23, 0x01, 0x05, 0x09, 0x0D, 0x13, 0x1F,
    0x00, 0x04, 0x08, 0x0C, 0x12, 0x1E, 0x1A, 0x18, 0x1B, 0x19, 0x17, 0x1D, 0x15, 0x11, 0x14, 0x10, 0x16, 0x1C,
};

template <size_t N> bool lookUp(const uint8_t (&table)[N], uint16_t base, uint16_t a, uint8_t &v) {
    if (a < base || a >= base + N) return false;
    v = table[a - base];
    return true;
}

} // namespace

// What programs find in the ROM: the tables. The rest reads as FF, so a jump
// into it ends as RST 38H does.
uint8_t Mpf1::tableByte(uint16_t a) {
    uint8_t v = 0xFF;
    if (a >= Blank && a < ErrorText) return 0; // goes on into the next text
    lookUp(kFont, HexFont, a, v) || lookUp(kKeyCodes, KeyCodes, a, v) || lookUp(kBanner, Banner, a, v) ||
        lookUp(kErr, ErrorText, a, v) || lookUp(kSysSp, SysSpText, a, v) || lookUp(kErrSp, ErrSpText, a, v) ||
        lookUp(kParameterNames, ParameterNames, a, v) || lookUp(kReg, RegText, a, v) ||
        lookUp(kRegisterNames, RegisterNames, a, v);
    return v;
}

// --- Subroutines and the main loop -----------------------------------------

void Mpf1::callThen(uint16_t routine, uint16_t next) {
    _cpu.push(next);
    _cpu.pc = routine;
}

uint32_t Mpf1::leave(uint32_t cycles) {
    _cpu.pc = _cpu.pop();
    return cycles;
}

uint32_t Mpf1::monitorStep() {
    uint8_t *const r = _cpu.r;
    switch (_cpu.pc) {
    case Start:
        output(3, 0x90);
        output(2, 0xC0);
        _cpu.sp = SystemStack;
        if (peek(PowerUp) == kPowerUp) {
            coldStart();
            return 3500;
        }
        _cpu.ix = Blank; // the banner moves in from the right
        r[Z80::B] = 16;
        r[Z80::C] = 7;
        callThen(ScanOnce, IntroStep);
        return 3500;
    case IntroStep:
        if (--r[Z80::B] == 0) {
            r[Z80::B] = 16;
            _cpu.ix--;
            if (--r[Z80::C] == 0) {
                poke(PowerUp, kPowerUp);
                poke(BeepOn, kBeep);
                poke(BeepPitch, 0x44);
                setWord(BeepLength, 0x2F);
                setWord(Rst38, NmiEntry);
                setWord(BreakAddress, 0xFFFF);
                coldStart();
                return 300;
            }
        }
        callThen(ScanOnce, IntroStep);
        return 40;

    case BreakTrap: // runs the instruction that the breakpoint replaced, then stops
        poke(SavedA, r[Z80::A]);
        setWord(SavedHl, _cpu.pair(Z80::HL));
        setWord(_cpu.sp, uint16_t(word(_cpu.sp) - 1));
        poke(word(BreakAddress), peek(BreakByte));
        setControl(0x80);
        _fetches = 4;
        return leave(200);
    case Interrupted: { // goes on where the program wants
        const uint16_t to = word(Rst38);
        setWord(uint16_t(_cpu.sp - 2), to);
        _cpu.pc = to;
        return 56;
    }
    case SoftBreak:
    case NmiEntry: saveProgram(_cpu.pop()); return 700;

    case MainLoop:
        _cpu.sp = SystemStack;
        callThen(Scan, KeyFound);
        return 39;
    case KeyFound:
        _cpu.push(_cpu.pair(Z80::AF));
        _cpu.pc = KeyBeeped;
        r[Z80::C] = peek(BeepPitch);
        _cpu.setPair(Z80::HL, word(BeepLength));
        if (peek(BeepOn) == kBeep) callThen(Tone, KeyBeeped);
        return 90;
    case KeyBeeped:
        _cpu.setPair(Z80::AF, _cpu.pop());
        _cpu.pc = MainLoop;
        monitorKey(r[Z80::A]);
        return 1500;

    case Tone1K:
    case Tone2K: r[Z80::C] = _cpu.pc == Tone1K ? kPitch1K : kPitch2K; // fall through
    case Tone:                                                       // HL periods of 2*(44+13*C) cycles
        _cpu.setPair(Z80::HL, uint16_t(_cpu.pair(Z80::HL) * 2));
        _cpu.setPair(Z80::DE, 1);
        r[Z80::A] = 0xFF;
        _cpu.pc = ToneStep;
        return 35;
    case ToneStep: {
        output(2, r[Z80::A]);
        r[Z80::A] ^= 0x80;
        r[Z80::B] = 0;
        const uint16_t left = uint16_t(_cpu.pair(Z80::HL) - 1);
        const uint32_t cycles = 44 + 13 * (r[Z80::C] ? r[Z80::C] : 256);
        _cpu.setPair(Z80::HL, left);
        r[Z80::F] = left ? Z80::NF : Z80::NF | Z80::ZF;
        return left ? cycles : leave(cycles);
    }

    case RamCheck: { // zero if there is RAM at HL
        const uint16_t a = _cpu.pair(Z80::HL);
        r[Z80::A] = isRam(a) ? peek(a) : uint8_t(~peek(a));
        r[Z80::F] = isRam(a) ? Z80::NF | Z80::ZF : Z80::NF;
        return leave(60);
    }

    case Scan: // waits until all keys are up and then for one, showing the six digits at IX
        _cpu.push(_cpu.ix);
        if (peek(Test) & 0x80) _cpu.ix = Blank; // after a mistake
        r[Z80::B] = 4;
        callThen(ScanOnce, ScanReleased);
        return 60;
    case ScanReleased:
        if (!(r[Z80::F] & Z80::CF)) {
            r[Z80::B] = 4;
        } else if (--r[Z80::B] == 0) {
            poke(Test, peek(Test) & 0x7F);
            _cpu.ix = _cpu.pop();
            callThen(ScanOnce, ScanPressed);
            return 60;
        }
        callThen(ScanOnce, ScanReleased);
        return 40;
    case ScanPressed:
        if (r[Z80::F] & Z80::CF) {
            callThen(ScanOnce, ScanPressed);
            return 29;
        }
        r[Z80::A] = peek(uint16_t(KeyCodes + r[Z80::A]));
        return leave(40);

    case ScanOnce: // shows the digits for 10 ms; A = the place of a key, or carry
        r[Z80::F] |= Z80::CF;
        _cpu.exchangeAF();
        _cpu.exchangeAll();
        r[Z80::C] = 0;
        r[Z80::E] = 0xC1;
        r[Z80::H] = 6;
        _cpu.pc = Column;
        return 30;
    case Column:
        output(2, r[Z80::E]);
        output(1, peek(_cpu.ix));
        _cpu.pc = ColumnKeys;
        return 2650;
    case ColumnKeys: {
        output(1, 0);
        output(2, uint8_t(~r[Z80::E] | 0xC0));
        const uint8_t rows = input(0);
        for (int i = 0; i < 6; i++, r[Z80::C]++)
            if (!(rows >> i & 1)) _cpu.shadow[Z80::AF] = uint16_t(r[Z80::C] << 8 | (_cpu.shadow[Z80::AF] & 0xFE));
        _cpu.ix++;
        r[Z80::E] = uint8_t((r[Z80::E] & 0x3F) << 1 | 0xC0);
        if (--r[Z80::H]) {
            _cpu.pc = Column;
            return 313;
        }
        _cpu.ix -= 6;
        _cpu.exchangeAll();
        _cpu.exchangeAF();
        return leave(313);
    }

    case ShowWord: // DE in the address digits
        putHex(Display + 2, r[Z80::E]);
        putHex(Display + 4, r[Z80::D]);
        _cpu.setPair(Z80::HL, Display + 6);
        r[Z80::A] = font(r[Z80::D] >> 4);
        return leave(500);
    case ShowByte: // A in the data digits
        _cpu.setPair(Z80::HL, Display);
        _cpu.pc = HexPair;
        return 27;
    case ShowByteAt:
    case HexPair: { // A as two digits at HL
        const uint16_t a = _cpu.pair(Z80::HL);
        putHex(a, r[Z80::A]);
        _cpu.setPair(Z80::HL, uint16_t(a + 2));
        r[Z80::A] = font(r[Z80::A] >> 4);
        return leave(240);
    }
    case HexDigit: r[Z80::A] = font(r[Z80::A]); return leave(73);

    case RamTest:
    case RomTest: _cpu.pc = Start; return 90000;

    case TapeWriteStep: return tapeWriteStep();
    case TapeReadStep: return tapeReadStep();
    default: return 0;
    }
}

void Mpf1::coldStart() {
    setWord(UserPc, 0x1800);
    setWord(UserIff, 0);
    setWord(UserSp, UserStack);
    poke(Test, 0);
    showMessage(Banner);
}

// Back to the main loop with a fixed text
void Mpf1::showMessage(uint16_t text) {
    _cpu.ix = text;
    poke(State, Message);
    poke(word(BreakAddress), peek(BreakByte));
    _cpu.pc = MainLoop;
}

// --- In and out of programs ------------------------------------------------

void Mpf1::saveProgram(uint16_t pc) {
    poke(SavedA, _cpu.r[Z80::A]);
    setWord(SavedHl, _cpu.pair(Z80::HL));
    output(3, 0x90);
    output(2, 0xC0);
    setWord(Current, pc);
    setWord(UserPc, pc);
    const uint16_t sp = _cpu.sp;
    setWord(UserSp, sp);
    for (uint8_t i = 0; i < 4; i++) {
        const uint8_t p = (i + 3) & 3; // AF BC DE HL
        setWord(uint16_t(UserAf + i * 2), _cpu.pair(p));
        setWord(uint16_t(ShadowAf + i * 2), _cpu.shadow[p]);
    }
    setWord(UserIx, _cpu.ix);
    setWord(UserIy, _cpu.iy);
    poke(UserI, _cpu.i);
    poke(UserIff, _cpu.iff2);
    _cpu.sp = SystemStack;

    if (!isRam(uint16_t(sp - 1)) || !isRam(uint16_t(sp - 2))) {
        showMessage(ErrSpText);
    } else if (sp > UserStack) {
        showMessage(SysSpText);
    } else {
        _cpu.ix = Display;
        poke(word(BreakAddress), peek(BreakByte));
        showMemory(EnterData);
        _cpu.pc = MainLoop;
    }
}

void Mpf1::resumeProgram(uint16_t pc, bool singleStep) {
    const bool enabled = peek(UserIff) & 1;
    poke(Temporary, singleStep ? 0x80 : 0xFF);
    setWord(Temporary + 1, enabled ? 0xC9FB : 0xC9F3); // the original ends with EI or DI, and RET
    for (uint8_t i = 0; i < 4; i++) {
        const uint8_t p = (i + 3) & 3;
        _cpu.setPair(p, word(uint16_t(UserAf + i * 2)));
        _cpu.shadow[p] = word(uint16_t(ShadowAf + i * 2));
    }
    _cpu.ix = word(UserIx);
    _cpu.iy = word(UserIy);
    _cpu.i = peek(UserI);
    _cpu.sp = word(UserSp);
    _cpu.push(pc);
    _cpu.pc = _cpu.pop();
    _cpu.iff1 = _cpu.iff2 = enabled;
    setControl(singleStep ? 0x80 : 0xFF);
    if (singleStep) _fetches = 4;
}

// --- Keys ------------------------------------------------------------------

void Mpf1::monitorKey(uint8_t key) {
    if (key < 16) digitKey(key);
    else commandKey(key);
}

// Shifts a digit in. The first one after a command replaces the old value.
void Mpf1::enterDigit(uint16_t a, int bytes, uint8_t digit) {
    if (peek(Test)) {
        for (int i = 0; i < bytes; i++) poke(uint16_t(a + i), 0);
        poke(Test, 0);
    }
    for (int i = 0; i < bytes; i++) {
        const uint8_t v = peek(uint16_t(a + i));
        poke(uint16_t(a + i), uint8_t(v << 4 | digit));
        digit = v >> 4;
    }
}

void Mpf1::digitKey(uint8_t digit) {
    const uint8_t state = peek(State);
    switch (state) {
    case EnterAddress:
        enterDigit(Current, 2, digit);
        showMemory(EnterAddress);
        break;
    case EnterData:
        if (!isRam(word(Current))) {
            refuse();
            break;
        }
        enterDigit(word(Current), 1, digit);
        showMemory(EnterData);
        break;
    case SelectRegister:
    case ShowRegister:
        _cpu.ix = Display;
        poke(Item, uint8_t(digit * 2));
        showRegister(ShowRegister);
        break;
    case EnterRegister:
        enterDigit(uint16_t(UserAf + peek(Item)), 1, digit);
        showRegister(EnterRegister);
        break;
    case Moving:
    case Relating:
    case Writing:
    case Reading:
        enterDigit(uint16_t(Parameters + peek(Item) * 2), 2, digit);
        showParameter();
        break;
    default: refuse();
    }
}

void Mpf1::commandKey(uint8_t key) {
    poke(Test, peek(Test) | 1);
    const uint8_t state = peek(State);
    const uint16_t at = word(Current);
    const bool memory = state == EnterAddress || state == EnterData;
    if (key < Pc) {
        // These act on what is shown.
        switch (key) {
        case Plus: nextItem(1); return;
        case Minus: nextItem(-1); return;
        case Go: go(); return;
        case Data:
            if (memory) showMemory(EnterData);
            else if (state >= ShowRegister) showRegister(EnterRegister);
            else refuse();
            return;
        default: break;
        }
        if (!memory) {
            refuse();
        } else if (key == Step) {
            resumeProgram(at, true);
        } else if (key == SetBreak) {
            if (!isRam(at)) {
                refuse();
                return;
            }
            setWord(BreakAddress, at);
            showMemory(EnterData);
        } else {
            shift(key == Insert);
        }
        return;
    }

    // These start something new.
    _cpu.ix = Display;
    poke(State, key - Pc);
    poke(Item, 0);
    switch (key) {
    case Pc:
        setWord(Current, word(UserPc));
        showMemory(EnterData);
        break;
    case Addr: showMemory(EnterAddress); break;
    case ClearBreak:
        setWord(BreakAddress, 0xFFFF);
        setWord(Current, 0xFFFF);
        showMemory(EnterData);
        break;
    case Reg:
        _cpu.ix = RegText;
        convertFlags();
        break;
    default:
        if (key == Move || key == Rela) setWord(Parameters, at);
        showParameter();
    }
}

// + and -
void Mpf1::nextItem(int step) {
    const uint8_t state = peek(State);
    const uint8_t item = peek(Item);
    switch (state) {
    case EnterAddress:
    case EnterData:
        setWord(Current, uint16_t(word(Current) + step));
        showMemory(EnterData);
        break;
    case Moving:
    case Relating:
    case Writing:
    case Reading:
        poke(Item, uint8_t(item + step));
        if (parameterName()) {
            showParameter();
        } else {
            poke(Item, item);
            refuse();
        }
        break;
    case ShowRegister:
    case EnterRegister: {
        const uint8_t next = uint8_t(item + step);
        poke(Item, next < 32 ? next : step > 0 ? 0 : 31);
        showRegister(EnterRegister);
        break;
    }
    default: refuse();
    }
}

void Mpf1::go() {
    uint16_t at, length;
    switch (peek(State)) {
    case EnterAddress:
    case EnterData:
        poke(word(BreakAddress), 0xEF); // RST 28H
        resumeProgram(word(Current), false);
        break;
    case Moving:
        if (!moveBlock()) showMessage(ErrorText);
        break;
    case Relating: relate(); break;
    case Writing:
        if (!block(at, length)) {
            showMessage(ErrorText);
            break;
        }
        poke(Checksum, sum(at, length));
        _job = TapeJob();
        _job.phase = TapePhase::Lead;
        _cpu.pc = TapeWriteStep;
        break;
    case Reading:
        setWord(Temporary, word(Parameters));
        _job = TapeJob();
        seekLead();
        _cpu.pc = TapeReadStep;
        break;
    default: refuse();
    }
}

// --- Showing things --------------------------------------------------------

void Mpf1::putHex(uint16_t a, uint8_t v) {
    poke(a, font(v));
    poke(uint16_t(a + 1), font(v >> 4));
}

void Mpf1::addPoints(uint16_t a, int count) {
    for (int i = 0; i < count; i++) poke(uint16_t(a + i), peek(uint16_t(a + i)) | kPoint);
}

// An address and its byte. The points show what the digit keys change, or all
// of them a breakpoint.
void Mpf1::showMemory(MonitorState s) {
    const uint16_t at = word(Current), breakpoint = word(BreakAddress);
    poke(State, s);
    putHex(Display + 2, uint8_t(at));
    putHex(Display + 4, at >> 8);
    putHex(Display, peek(at));
    poke(BreakByte, peek(breakpoint));
    if (at == breakpoint) addPoints(Display, 6);
    else if (s == EnterAddress) addPoints(Display + 2, 4);
    else addPoints(Display, 2);
}

uint8_t Mpf1::parameterName() const {
    return peek(uint16_t(ParameterNames + (peek(State) - Moving) * 4 + int8_t(peek(Item))));
}

void Mpf1::showParameter() {
    const uint16_t v = word(uint16_t(Parameters + peek(Item) * 2));
    putHex(Display + 2, uint8_t(v));
    putHex(Display + 4, v >> 8);
    addPoints(Display + 2, 4);
    poke(Display, parameterName());
    poke(Display + 1, kDash);
}

void Mpf1::showRegister(MonitorState s) {
    const uint8_t item = peek(Item), pair = item & ~1;
    poke(State, s);
    setWord(Display, word(uint16_t(RegisterNames + pair)));
    const uint16_t v = word(uint16_t(UserAf + pair));
    setWord(Current, v);
    putHex(Display + 2, uint8_t(v));
    putHex(Display + 4, v >> 8);
    if (s != EnterRegister) return;
    addPoints(item & 1 ? Display + 4 : Display + 2, 2);
    convertFlags();
}

// Keeps F and F' the same as their flags, which show as a digit each.
void Mpf1::convertFlags() {
    const uint8_t pair = peek(Item) >> 1;
    if (pair != 11) poke(UserIff, peek(UserIff) & 1);
    for (int half = 0; half < 4; half++) {
        const uint16_t flags = half < 2 ? UserAf : ShadowAf, digits = uint16_t(FlagBits + half * 2);
        const int shift = half & 1 ? 0 : 4;
        const uint8_t f = peek(flags);
        if (pair < 12) {
            uint16_t v = 0;
            for (int bit = 0; bit < 4; bit++) v |= uint16_t((f >> (shift + bit) & 1) << bit * 4);
            setWord(digits, v);
        } else {
            const uint16_t v = word(digits);
            uint8_t bits = 0;
            for (int bit = 0; bit < 4; bit++) bits |= uint8_t((v >> bit * 4 & 1) << (shift + bit));
            poke(flags, uint8_t((f & ~(15 << shift)) | bits));
        }
    }
}

// --- Blocks of memory ------------------------------------------------------

void Mpf1::finish(uint16_t at) {
    setWord(Current, at);
    showMemory(EnterData);
}

bool Mpf1::moveBlock() {
    uint16_t from = word(Parameters), to = word(Parameters + 4);
    const uint16_t end = word(Parameters + 2);
    if (end < from) return false;
    const uint32_t length = end - from + 1u;
    if (from >= to) {
        for (uint32_t i = 0; i < length; i++) poke(to++, peek(from++));
        finish(uint16_t(to - 1));
    } else {
        for (uint32_t i = length; i--;) poke(uint16_t(to + i), peek(uint16_t(from + i)));
        finish(to);
    }
    return true;
}

// INS and DEL move the rest of the program, up to 1DFF or 27FF.
void Mpf1::shift(bool insert) {
    const uint16_t at = word(Current), next = uint16_t(at + 1), changed = insert ? next : at;
    if (insert) setWord(Parameters, at);
    setWord(Parameters + 4, changed);
    if (!isRam(changed) || (changed >= 0x1E00 && changed < 0x2000)) {
        refuse();
        return;
    }
    const uint16_t end = changed < 0x2000 ? 0x1E00 : 0x2800;
    setWord(Parameters + 2, insert ? uint16_t(end - 2) : end);
    setWord(Parameters, insert ? at : next);
    if (!moveBlock()) {
        showMessage(ErrorText);
        return;
    }
    poke(word(Current), 0);
    finish(changed);
}

// Fills in the offset of a relative jump.
void Mpf1::relate() {
    const uint16_t next = uint16_t(word(Parameters) + 2);
    const int16_t offset = int16_t(word(Parameters + 2) - next);
    if (offset < -128 || offset > 127) {
        showMessage(ErrorText);
        return;
    }
    poke(uint16_t(next - 1), uint8_t(offset));
    finish(uint16_t(next - 1));
}

// --- Cassette --------------------------------------------------------------

bool Mpf1::block(uint16_t &at, uint16_t &length) const {
    at = word(Parameters + 2);
    const uint16_t end = word(Parameters + 4);
    length = uint16_t(end - at + 1);
    return end >= at;
}

uint8_t Mpf1::sum(uint16_t at, uint16_t length) const {
    uint8_t v = 0;
    do v += peek(at++);
    while (--length);
    return v;
}

void Mpf1::startBlock(TapePhase phase, uint16_t at, uint16_t length) {
    _job.phase = phase;
    _job.at = at;
    _job.left = length;
    _job.bit = 0;
    _job.slow = false;
    _job.balance = 0;
}

void Mpf1::writeTone(uint8_t pitch, uint16_t periods) {
    _cpu.r[Z80::C] = pitch;
    _cpu.setPair(Z80::HL, periods);
    callThen(Tone, TapeWriteStep);
}

// Runs after each tone. A 0 is 8 fast periods and 2 slow ones, a 1 is 4 and 4.
uint32_t Mpf1::tapeWriteStep() {
    uint16_t at, length;
    if (_job.phase == TapePhase::Lead) {
        startBlock(TapePhase::Header, Parameters, 7); // name, start, end and checksum
        writeTone(kPitch1K, kSyncPeriods);
        return 60;
    }
    if (_job.phase == TapePhase::Tail) {
        finish(word(Parameters + 4));
        _cpu.pc = MainLoop;
        return 500;
    }
    if (!_job.left) { // a long tone follows the block
        if (_job.phase == TapePhase::Header && block(at, length)) startBlock(TapePhase::Body, at, length);
        else _job.phase = TapePhase::Tail;
        writeTone(kPitch2K, kSyncPeriods);
        return 60;
    }
    const uint8_t bit = _job.bit;
    const bool one = bit == 9 || (bit && peek(_job.at) >> (bit - 1) & 1);
    if (!_job.slow) {
        _job.slow = true;
        writeTone(kPitch2K, one ? 4 : 8);
        return 60;
    }
    _job.slow = false;
    if (++_job.bit == 10) {
        _job.bit = 0;
        _job.at++;
        _job.left--;
    }
    writeTone(kPitch1K, one ? 4 : 2);
    return 60;
}

void Mpf1::seekLead() {
    _job.phase = TapePhase::Lead;
    _job.count = kLeadPeriods;
    _job.time = 0;
    _job.low = false;
    output(1, kPoint);
}

// Watches the input, like a loop of 33 cycles. Its answer goes to the speaker.
uint32_t Mpf1::tapeReadStep() {
    if (_job.phase == TapePhase::Name) {
        if (--_job.count) {
            callThen(ScanOnce, TapeReadStep);
            return 30;
        }
        _job.time = 0;
        _job.low = false;
        if (word(Parameters) != word(Temporary)) {
            seekLead();
            return 60;
        }
        output(1, kDash);
        uint16_t at, length;
        if (block(at, length)) startBlock(TapePhase::Body, at, length);
        else showMessage(ErrorText);
        return 200;
    }
    const bool high = input(0) & 0x80;
    if (_job.time < 0xFFFF) _job.time++;
    if (!_job.low) {
        if (!high) {
            _job.low = true;
            output(2, 0xFF);
        }
    } else if (high) {
        const uint16_t time = _job.time;
        _job.low = false;
        _job.time = 0;
        output(2, 0x7F);
        if (time <= 0xFF || _job.phase == TapePhase::Lead) readPeriod(time < 42);
        else if (_job.phase == TapePhase::Header) seekLead();
        else showMessage(ErrorText);
    }
    return 33;
}

void Mpf1::readPeriod(bool fast) {
    if (_job.phase == TapePhase::Lead) {
        if (_job.count) {
            if (fast) seekLead();
            else _job.count--;
        } else if (fast) { // the first period of the first start bit
            startBlock(TapePhase::Header, Parameters, 7);
        }
        return;
    }
    if (!fast) {
        _job.balance -= 2;
        _job.slow = true;
        return;
    }
    _job.balance++;
    if (!_job.slow) return;
    const bool one = _job.balance < 0; // the next bit has begun
    _job.balance = 0;
    _job.slow = false;
    readBit(one);
}

void Mpf1::readBit(bool one) {
    if (_job.bit && _job.bit < 9) _job.byte = uint8_t(_job.byte >> 1 | one << 7);
    if (++_job.bit < 10) return;
    _job.bit = 0;
    poke(_job.at++, _job.byte);
    if (!--_job.left) readDone();
}

void Mpf1::readDone() {
    if (_job.phase == TapePhase::Header) { // shows the name for a while
        putHex(Display + 2, peek(Parameters));
        putHex(Display + 4, peek(Parameters + 1));
        _job.phase = TapePhase::Name;
        _job.count = 151;
        return;
    }
    uint16_t at, length;
    if (block(at, length) && sum(at, length) == peek(Checksum)) {
        finish(word(Parameters + 4));
        _cpu.pc = MainLoop;
    } else {
        showMessage(ErrorText);
    }
}

} // namespace retro
