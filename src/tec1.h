// Talking Electronics' TEC-1: a Z80, 2K of RAM, six LED digits that the program
// scans, 20 keys on an encoder chip that interrupts, and a speaker. Runs a dump
// of an original monitor if there is one, otherwise a built-in one
// (programs/tec1/monitor.asm).
//
//   0000-07FF  monitor ROM; the address lines A14 and A15 aren't decoded
//   0800-0FFF  RAM
//   1000-37FF  optional RAM, on the expansion socket
//   3800-3FFF  optional second ROM, for JMON's utilities
//   Ports: 0 keyboard, 1 digits and speaker, 2 segments, 3 "key is down"
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "speaker.h"
#include "tape.h"
#include "z80.h"

namespace retro {

class Tec1 final : public LoadTarget, private BusZ80 {
public:
    // The encoder's codes; 0-15 are the digits. The last two have their own
    // connections.
    enum Key : uint8_t { Plus = 0x10, Minus, Go, Address, Shift, Reset };
    static constexpr int kKeys = 22, kDigits = 6, kSegments = 8;
    // With the later boards' crystal. The first had a knob instead, from about
    // 250 kHz to 2 MHz, which the slow clock stands for: it is half as fast.
    static constexpr uint32_t kClock = 3579545 / 2;
    static constexpr size_t kRomSize = 0x1000, kMonitorSize = 0x400;

    // rom: the 2K from 0000 and the 2K from 3800, or null for the built-in
    // monitor. Kept, not copied.
    explicit Tec1(const uint8_t *rom = nullptr);
    Tec1(const Tec1 &) = delete;
    Tec1 &operator=(const Tec1 &) = delete;

    void run(uint32_t microseconds);
    // Only one key at a time, except that SHIFT stays down for the next one.
    void keyDown(uint8_t key);
    void keyUp(uint8_t key);
    bool shifted() const { return _shift; }

    bool slowClock = false;
    bool expandedRam = false; // RAM at 1000-37FF

    // Brightness (0-1) of each segment, from how long it was lit since the last
    // call. Digits run left to right; segments are a-g and the point.
    void readDisplay(float out[kDigits][kSegments]);
    size_t readSound(int16_t *out, size_t max) { return _speaker.read(out, max); }

    bool usesRom() const { return _rom; }
    bool inMonitor() const; // rather than in a program, or a routine it called
    bool halted() const { return _cpu.halted; }
    // The program's registers: while the monitor's ROM runs, the last ones.
    struct Registers {
        uint16_t main[4], shadow[4]; // AF BC DE HL
        uint16_t ix, iy, sp, pc;
        uint8_t i;
        bool iff;
    };
    Registers registers() const { return inRom() ? _last : current(); }
    const char *status() const; // what the machine is doing
    // Where a disassembly should look: the address on the display while the
    // monitor has control, otherwise the program.
    uint16_t codeAddress() const;

    // LoadTarget
    void reset() override;
    bool poke(uint32_t addr, uint8_t value) override;
    void setStart(uint16_t, uint16_t offset) override; // types the address

    uint8_t peek(uint32_t addr) const;

private:
    // The built-in monitor's
    enum : uint16_t { Current = 0x806, Mode = 0x808, StackLimit = 0x810, SystemStack = 0x850 };
    static const uint8_t kMonitor[kMonitorSize];

    Z80 _cpu{*this};
    Speaker _speaker{kClock};
    const uint8_t *_rom;
    uint8_t _ram[0x3000] = {}; // from 0800
    uint8_t _digits = 0, _segments = 0;
    uint64_t _cycles = 0, _target = 0; // at kClock, whatever the Z80's clock
    uint32_t _partialCycle = 0;        // millionths
    uint64_t _lastProgram = 0;         // when it last ran outside the ROM
    bool _outside = false;             // the last instruction was outside the ROM
    Registers _last = {};

    static constexpr uint8_t kNone = 0xFF;
    uint8_t _key = 0;          // the encoder's output, which stays
    uint8_t _next = kNone;     // waits until the encoder has seen no key
    bool _pressed = false, _releasing = false, _nextReleased = false;
    bool _shift = false;
    uint64_t _keyChanged = 0;

    uint64_t _litSince = 0, _frameStart = 0;
    uint32_t _onTime[kDigits][kSegments] = {};
    uint8_t _shape[kDigits] = {}; // what each digit showed last

    uint8_t read(uint16_t addr) override { return peek(addr); }
    void write(uint16_t addr, uint8_t value) override { poke(addr, value); }
    uint8_t input(uint16_t port) override;
    void output(uint16_t port, uint8_t value) override;

    bool inRom() const { return (_cpu.pc & 0x3FFF) < 0x800 || (_rom && (_cpu.pc & 0x3FFF) >= 0x3800); }
    Registers current() const;
    void creditDisplay();
    void resetHardware();
    void step();
    void scanKeys();
    void type(uint8_t key);
    void pass(uint32_t milliseconds);
};

} // namespace retro
