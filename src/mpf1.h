// Multitech's Micro-Professor MPF-1: a Z80 at 1.79 MHz, 2K of RAM, six LED
// digits and 36 keys that the program scans, a speaker, a cassette interface, a
// Z80 CTC and the outputs of a Z80 PIO. Runs the original monitor if there is a
// dump of it; otherwise a built-in one does the same, with its variables and
// subroutines at the same addresses.
//
//   0000-0FFF  monitor ROM (2K, or 4K with Tiny BASIC)
//   1800-1FFF  RAM; the monitor uses it from 1F9F
//   2000-27FF  optional RAM, in the board's second socket
//   Ports: 00-03 8255, 40-43 CTC, 80-83 PIO; A2-A5 aren't decoded
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "cassette.h"
#include "speaker.h"
#include "tape.h"
#include "z80.h"
#include "z80ctc.h"

namespace retro {

class Mpf1 final : public LoadTarget, private BusZ80 {
public:
    // Codes as the monitor's SCAN returns them; 0-15 are the digits. The last
    // four have their own connections.
    enum Key : uint8_t {
        Plus = 0x10, Minus, Go, Step, Data, SetBreak, Insert, Delete,
        Pc, Addr, ClearBreak, Reg, Move, Rela, TapeWrite, TapeRead,
        User, Intr, Moni, Reset
    };
    static constexpr int kKeys = 36, kDigits = 6, kSegments = 8;
    static constexpr uint32_t kClock = 3579545 / 2;
    static constexpr size_t kRomSize = 0x1000;

    // rom: 4K from 0000, or null for the built-in monitor. Kept, not copied.
    explicit Mpf1(const uint8_t *rom = nullptr);
    Mpf1(const Mpf1 &) = delete;
    Mpf1 &operator=(const Mpf1 &) = delete;

    void run(uint32_t microseconds);
    void keyDown(uint8_t key);
    void keyUp(uint8_t key);

    bool expandedRam = false; // RAM at 2000-27FF

    // Brightness (0-1) of each segment, from how long it was lit since the last
    // call. Digits run left to right; segments are a-g and the point.
    void readDisplay(float out[kDigits][kSegments]);
    size_t readSound(int16_t *out, size_t max) { return _speaker.read(out, max); }

    bool usesRom() const { return _rom; }
    // The monitor runs with a stack of its own, just above the program's.
    bool inMonitor() const { return _cpu.pc < 0x800 && _cpu.sp > UserStack && _cpu.sp <= SystemStack; }
    bool halted() const { return _cpu.halted; }
    // The program's registers: the saved ones while the monitor has control.
    struct Registers {
        uint16_t main[4], shadow[4]; // AF BC DE HL
        uint16_t ix, iy, sp, pc;
        uint8_t i;
        bool iff;
    };
    Registers registers() const;
    const char *status() const; // what the machine is doing
    // Where a disassembly should look: the address on the display while digits
    // change that or its data, otherwise the program, also while it calls the ROM.
    uint16_t codeAddress() const;
    uint8_t codeByte(uint16_t addr) const; // the original one at the breakpoint
    bool hasCode(uint16_t addr) const { return _rom || addr >= KeyCodes; } // or it is a built-in routine

    // LoadTarget
    void reset() override;
    bool poke(uint32_t addr, uint8_t value) override;
    void setStart(uint16_t, uint16_t offset) override { setWord(UserPc, offset); }

    uint8_t peek(uint32_t addr) const;

    // The monitor's variables
    enum Address : uint16_t {
        UserStack = 0x1F9F, SystemStack = 0x1FAF,
        Parameters = 0x1FAF, // of the current command, two bytes each
        Checksum = 0x1FB5,
        Display = 0x1FB6, // six digits, from the right
        UserAf = 0x1FBC, UserHl = 0x1FC2, ShadowAf = 0x1FC4, UserIx = 0x1FCC, UserIy = 0x1FCE, UserSp = 0x1FD0,
        UserIff = 0x1FD2, UserI = 0x1FD3,
        FlagBits = 0x1FD4, // F and F', a hexadecimal digit for each bit
        UserPc = 0x1FDC,
        Current = 0x1FDE, // the address on the display
        BreakAddress = 0x1FE0, BreakByte = 0x1FE2,
        Item = 0x1FE3, // the register or parameter on the display
        State = 0x1FE4, PowerUp = 0x1FE5, Test = 0x1FE6, SavedA = 0x1FE7, SavedHl = 0x1FE8, Temporary = 0x1FEA,
        Rst38 = 0x1FEE, // where RST 38H goes
        BeepOn = 0x1FF0, BeepPitch = 0x1FF1, BeepLength = 0x1FF2
    };
    enum MonitorState : uint8_t {
        Message, EnterAddress, EnterData, SelectRegister, Moving, Relating, Writing, Reading, ShowRegister, EnterRegister
    };

private:
    Z80 _cpu{*this};
    Z80Ctc _ctc;
    Cassette _cassette;
    Speaker _speaker{kClock};
    const uint8_t *_rom;
    uint8_t _ram[0x800] = {}, _extra[0x800] = {};
    uint8_t _segments = 0, _control = 0; // 8255 ports B and C
    uint8_t _pioData[2] = {}, _pioMode[2] = {1, 1}, _pioInputs[2] = {0xFF, 0xFF};
    bool _pioMaskNext[2] = {}, _pioInputsNext[2] = {};
    uint64_t _cycles = 0, _target = 0;
    uint32_t _partialCycle = 0; // millionths
    uint16_t _caller = 0; // where the program goes on after the ROM routine it called
    unsigned _fetches = 0;      // since the program allowed the single-step interrupt

    bool _keys[kKeys] = {}, _releasing[kKeys] = {};
    uint64_t _pressedAt[kKeys] = {};

    uint64_t _litSince = 0, _frameStart = 0;
    uint32_t _onTime[kDigits][kSegments] = {};

    uint8_t read(uint16_t addr) override { return peek(addr); }
    void write(uint16_t addr, uint8_t value) override { poke(addr, value); }
    uint8_t input(uint16_t port) override;
    void output(uint16_t port, uint8_t value) override;
    uint8_t acknowledge() override { return _keys[Intr] ? 0xFF : _ctc.acknowledge(); }
    void returnFromInterrupt() override { _ctc.returnFromInterrupt(); }

    void setControl(uint8_t v);
    void setSegments(uint8_t v);
    void writePio(uint8_t reg, uint8_t v);
    uint8_t keyRows() const;
    void creditDisplay();
    void resetHardware();
    void tick(uint32_t cycles);
    void step();
    void processReleases();

    uint16_t word(uint16_t a) const { return uint16_t(peek(a) | peek(uint16_t(a + 1)) << 8); }
    void setWord(uint16_t a, uint16_t v) {
        poke(a, uint8_t(v));
        poke(uint16_t(a + 1), v >> 8);
    }

    // --- Built-in monitor (mpf1_monitor.cpp) ---
    // It works on the Z80's registers and the variables above, in steps short
    // enough to keep the time, and is somewhere in the ROM's addresses between
    // them. Subroutines end with a return, for the monitor and programs alike.
    enum Entry : uint16_t {
        Start = 0x0000, BreakTrap = 0x28, SoftBreak = 0x30, Interrupted = 0x38, NmiEntry = 0x66,
        Tone1K = 0x5DE, Tone2K = 0x5E2, Tone = 0x5E4, RamCheck = 0x5F6, Scan = 0x5FE, ScanOnce = 0x624,
        ShowWord = 0x665, ShowByte = 0x671, ShowByteAt = 0x674, HexPair = 0x678, HexDigit = 0x689,
        RamTest = 0x694, RomTest = 0x6A6,
        // Between steps; nothing else is at these addresses.
        IntroStep = 0x700, MainLoop, KeyFound, KeyBeeped, ToneStep, ScanStep, ScanReleased, ScanPressed, Column,
        ColumnKeys, TapeWriteStep, TapeReadStep,
        KeyCodes = 0x77B, Banner = 0x79F, Blank = 0x7A5, ErrorText = 0x7A9, SysSpText = 0x7AF, ErrSpText = 0x7B5,
        ParameterNames = 0x7BC, RegText = 0x7CA, RegisterNames = 0x7D0, HexFont = 0x7F0
    };
    enum class TapePhase : uint8_t { Lead, Header, Name, Body, Tail };
    struct TapeJob {
        TapePhase phase;
        uint16_t at, left; // the block being moved
        uint8_t bit;       // of the byte, with the start and stop bits
        bool slow;         // in the second part of a bit
        uint8_t byte;
        int balance;       // of fast against slow periods in the bit
        uint16_t count;    // of periods, or of scans to show the name
        uint16_t time;     // spent in the current period
        bool low;          // in the second half of the period
    } _job = {};

    uint32_t monitorStep(); // returns the cycles, or 0 if no routine starts here
    uint32_t leave(uint32_t cycles);
    void callThen(uint16_t routine, uint16_t next);
    void coldStart();
    void showMessage(uint16_t text);
    void saveProgram(uint16_t pc);
    void resumeProgram(uint16_t pc, bool singleStep);
    bool isRam(uint16_t a) const;
    void monitorKey(uint8_t key);
    void digitKey(uint8_t digit);
    void commandKey(uint8_t key);
    void nextItem(int step);
    void go();
    void refuse() { poke(Test, peek(Test) | 0x80); }
    void enterDigit(uint16_t a, int bytes, uint8_t digit);
    void showMemory(MonitorState s);
    void showParameter();
    uint8_t parameterName() const;
    void showRegister(MonitorState s);
    void convertFlags();
    void addPoints(uint16_t a, int count);
    void putHex(uint16_t a, uint8_t v);
    uint8_t font(uint8_t digit) const { return peek(HexFont + (digit & 15)); }
    bool moveBlock();
    void shift(bool insert);
    void relate();
    void finish(uint16_t at);
    bool block(uint16_t &at, uint16_t &length) const;
    uint8_t sum(uint16_t at, uint16_t length) const;
    void writeTone(uint8_t pitch, uint16_t periods);
    uint32_t tapeWriteStep();
    uint32_t tapeReadStep();
    void startBlock(TapePhase phase, uint16_t at, uint16_t length);
    void readPeriod(bool fast);
    void readBit(bool one);
    void readDone();
    void seekLead();
    static uint8_t tableByte(uint16_t a);
};

} // namespace retro
