// The KIM-1: memory map, two 6530s, keypad matrix, LED display, and either the
// original monitor ROM or a built-in monitor that stands in for it.
//
// Only A0-A12 are decoded, so these 8K repeat through the 64K:
//   $0000-$03FF  1K RAM
//   $0400-$13FF  optional expansion RAM
//   $1700-$173F  6530-003 I/O and timer (user ports)
//   $1740-$177F  6530-002 I/O and timer (keypad, display)
//   $1780-$17FF  RAM in the 6530s
//   $1800-$1FFF  monitor ROM
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "mos6502.h"
#include "riot6530.h"

namespace retro {

// A small queue. When it is full, new entries are dropped.
template <size_t Size> class ByteQueue {
public:
    bool empty() const { return _head == _tail; }
    void push(uint8_t v) {
        const size_t next = (_head + 1) % Size;
        if (next == _tail) return;
        _data[_head] = v;
        _head = next;
    }
    uint8_t pop() { // only when not empty
        const uint8_t v = _data[_tail];
        _tail = (_tail + 1) % Size;
        return v;
    }
    void clear() { _head = _tail = 0; }

private:
    uint8_t _data[Size];
    size_t _head = 0, _tail = 0;
};

class Kim1 : private Bus {
public:
    // Keypad codes, as the monitor's GETKEY returns them; 0-15 are the digits.
    enum Key : uint8_t { AD = 0x10, DA, Plus, Go, Pc, NoKey };
    static constexpr int kKeys = 21, kDigits = 6, kSegments = 7;
    static constexpr size_t kRomSize = 0x800;

    struct Registers {
        uint16_t pc;
        uint8_t a, x, y, sp, p;
    };

    // rom: the 2K at $1800-$1FFF, or null for the built-in monitor.
    explicit Kim1(const uint8_t *rom = nullptr);
    Kim1(const Kim1 &) = delete;
    Kim1 &operator=(const Kim1 &) = delete;

    // Runs for this many cycles (= microseconds) on average.
    void run(uint32_t cycles);

    void keyDown(uint8_t key);
    void keyUp(uint8_t key);
    void stop() { _cpu.nmi(); } // ST
    void reset();               // RS

    bool sst = false;         // the single-step switch
    bool expandedRam = false; // RAM at $0400-$13FF

    // Teletype, through the built-in monitor's routines.
    ByteQueue<256> ttyIn, ttyOut;

    // Brightness (0-1) of each segment, from how long it was lit since the
    // last call. Digits run left to right; segments are a-g.
    void readDisplay(float out[kDigits][kSegments]);

    bool usesRom() const { return _rom; }
    bool inMonitor() const { return _inMonitor; }
    bool dataMode() const { return _dataMode; } // built-in monitor only
    // The program's registers: the saved ones while the monitor has control.
    Registers registers() const;
    // Why the program stopped, or empty.
    const char *message() const { return _message; }

    // The monitor's current address.
    uint16_t point() const { return _mem[POINTL] | _mem[POINTH] << 8; }
    void setPoint(uint16_t a);

    uint8_t peek(uint16_t addr) const { return _mem[addr & 0x1FFF]; }
    // Stores into RAM; returns false if there is none at the address.
    bool poke(uint16_t addr, uint8_t value);

    // Zero page locations the monitor uses.
    enum : uint8_t {
        PCL = 0xEF, PCH, PREG, SPUSER, ACC, YREG, XREG,
        INH = 0xF9, POINTL, POINTH, TEMP
    };

private:
    Mos6502 _cpu{*this};
    Riot6530 _riot002, _riot003;
    uint8_t _mem[0x2000] = {};
    const bool _rom;
    bool _inMonitor = false, _dataMode = false;
    uint64_t _target = 0; // the cycle count run() works towards
    char _message[48] = "";

    bool _keys[kKeys] = {}, _releasing[kKeys] = {};
    uint64_t _pressedAt[kKeys] = {};

    int _litDigit = -1;
    uint8_t _litSegments = 0;
    uint64_t _litSince = 0, _frameStart = 0;
    uint32_t _onTime[kDigits][kSegments] = {};

    uint8_t read(uint16_t addr) override;
    void write(uint16_t addr, uint8_t value) override;
    bool isRam(uint16_t a) const;
    uint8_t decoder() const { return _riot002.pbPins(0xFF) >> 1 & 0x0F; }
    uint8_t keypadPins() const;
    void creditDisplay();
    void addOnTime(int digit, uint8_t segments, uint32_t cycles);
    void processReleases();
    void tick(uint32_t cycles);

    // Built-in monitor
    void installStubs();
    void enterMonitor();
    void monitorKey(uint8_t key);
    void go();
    void romRoutine(uint16_t pc);
    void scanDisplay();
    void showDigit(uint8_t segments);
    uint8_t anyKey();
    uint8_t currentKey() const;
    void spend(uint32_t cycles);
    void returnWith(uint8_t a, uint32_t cycles);
    void print(char c);
    void printHex(uint8_t v);
};

} // namespace retro
