// Acorn's System 1 (1979): a 6502 at 1 MHz, 1K of RAM, and an INS8154 with 128
// more bytes and the ports for eight LED digits, 24 keys and a cassette. Runs a
// dump of the original monitor if there is one, otherwise a built-in one
// (programs/acorn1/monitor.asm).
//
//   0000-03FF  RAM
//   0E00-0E7F  INS8154 ports, and again at 0F00
//   0E80-0EFF  INS8154 RAM, and again at 0F80
//   F800-FFFF  monitor ROM; the original's 512 bytes repeat
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "mos6502.h"
#include "tape.h"

namespace retro {

class Acorn1 final : public LoadTarget, private Bus {
public:
    // The monitor's codes; 0-15 are the digits.
    enum Key : uint8_t { Modify = 0x10, Go, Point, Store, Load, Return, Up, Down, Reset };
    static constexpr int kKeys = 25, kDigits = 8, kSegments = 8;
    static constexpr size_t kMonitorSize = 0x800;

    // rom: the 2K from F800, or null for the built-in monitor. Kept, not copied.
    explicit Acorn1(const uint8_t *rom = nullptr);
    Acorn1(const Acorn1 &) = delete;
    Acorn1 &operator=(const Acorn1 &) = delete;

    void run(uint32_t microseconds);
    void keyDown(uint8_t key);
    void keyUp(uint8_t key);

    // Brightness (0-1) of each segment, from how long it was lit since the last
    // call. Digits run left to right; segments are a-g and the point.
    void readDisplay(float out[kDigits][kSegments]);

    bool usesRom() const { return _rom != kMonitor; }
    bool inMonitor() const { return !_program; } // rather than in a program, or a routine it called
    // The program's registers: while the monitor's ROM runs, the last ones.
    struct Registers {
        uint16_t pc;
        uint8_t a, x, y, sp, p;
    };
    Registers registers() const { return inRom() ? _last : current(); }
    // Where a disassembly should look: the address that M, G or P is working on,
    // otherwise the program.
    uint16_t codeAddress() const;
    uint8_t codeByte(uint16_t addr) const; // the original one at the breakpoint where it stopped
    const char *status() const; // what the machine is doing

    // LoadTarget
    void reset() override;
    bool poke(uint32_t addr, uint8_t value) override;
    void setStart(uint16_t, uint16_t offset) override;

    uint8_t peek(uint16_t addr) const;
    uint16_t peekWord(uint16_t addr) const { return uint16_t(peek(addr) | peek(uint16_t(addr + 1)) << 8); }

    // The monitor's variables
    enum : uint8_t { ModifyAddress = 0, GoAddress = 2, PointAddress = 4, Digits = 0x10, Saved = 0x18, Correction = 0x1B, NmiVector = 0x1C, IrqVector = 0x1E };

private:
    static const uint8_t kMonitor[kMonitorSize];
    enum : uint16_t { GetByte = 0xFEDD, ResetEntry = 0xFEF3, Restart = 0xFF04, Break = 0xFFB3 };

    Mos6502 _cpu{*this};
    const uint8_t *const _rom;
    uint8_t _ram[0x400] = {}, _ioRam[0x80] = {};
    uint8_t _latch[2] = {}, _direction[2] = {}; // the INS8154's ports
    uint64_t _target = 0;
    bool _program = false;
    Registers _last = {};

    bool _keys[kKeys] = {}, _releasing[kKeys] = {};
    uint64_t _pressedAt[kKeys] = {};

    uint64_t _litSince = 0, _frameStart = 0;
    uint32_t _onTime[kDigits][kSegments] = {};

    // The cassette with its interface: one recording, sampled at the interface's
    // low tone. It holds a minute, or 1.8K.
    static constexpr uint32_t kSample = 832, kLeader = 600;
    enum TapeMode : uint8_t { Stopped, Recording, Playing, Missing } _tapeMode = Stopped;
    uint8_t _tape[9 * 1024];
    size_t _tapeLength = 0; // samples
    uint64_t _tapeStart = 0;

    uint8_t read(uint16_t addr) override { return isIo(addr) ? readIo(addr & 0x7F) : peek(addr); }
    void write(uint16_t addr, uint8_t value) override;
    static bool isIo(uint16_t a) { return (a & 0xFE80) == 0x0E00; }
    uint8_t readIo(uint8_t reg);
    void writeIo(uint8_t reg, uint8_t value);
    void setPort(int port, uint8_t latch, uint8_t direction);
    uint8_t pins(int port);
    int digit() const { return (_latch[0] | ~_direction[0]) & 7; }
    bool inRom() const { return _cpu.pc >= 0xF800; }
    Registers current() const { return {_cpu.pc, _cpu.a, _cpu.x, _cpu.y, _cpu.sp, _cpu.p}; }
    void creditDisplay();
    void resetHardware();
    void step();
    void runTape();
    bool tapeInput();
    void processReleases();
};

} // namespace retro
