// Intel's SDK-86 design kit: an 8086, RAM, an 8279 with eight LED digits and 24
// keys, an 8251A serial port and two 8255A parallel ports. Runs the original
// keypad monitor if there is a dump of it; otherwise a built-in one behaves the
// same, down to its error messages. Follows the SDK-86 User's Manual (9800698A).
//
//   00000-007FF  RAM (to 00FFF with the extra 2K); the first 256 bytes are the
//                interrupt vectors, the monitor's data and the stack
//   FE000-FFFFF  monitor ROMs
//   Ports: FFE8, FFEA  8279 data, and command or status
//          FFF0, FFF2  8251A data, and control or status
//          FFF8-FFFF   8255As: P2 at the even ports, P1 at the odd ones
#pragma once
#include <stdint.h>

#include "byte_queue.h"
#include "i8086.h"
#include "i8279.h"
#include "tape.h"

namespace retro {

class I8255 {
public:
    void reset() { write(3, 0x9B); }
    uint8_t read(uint8_t reg) const;
    void write(uint8_t reg, uint8_t v);

private:
    uint8_t _latches[3] = {};
    uint8_t _mode = 0x9B; // all inputs
};

class Sdk86 final : public LoadTarget, private Bus8086 {
public:
    // Codes as the 8279 reports them; 0-15 are the digits. Reset and Intr are
    // wired to the 8086 instead.
    enum Key : uint8_t { Period = 0x10, Comma, Minus, Plus, Colon, Reg, Reset, Intr };
    static constexpr int kDigits = 8, kSegments = 8;
    // In the order the monitor keeps them
    enum Register : uint8_t { AX, BX, CX, DX, SP, BP, SI, DI, CS, DS, SS, ES, IP, FL, kRegisters };

    // rom: 8K from FE000, or null for the built-in monitor. Kept, not copied.
    explicit Sdk86(const uint8_t *rom = nullptr);
    Sdk86(const Sdk86 &) = delete;
    Sdk86 &operator=(const Sdk86 &) = delete;

    void run(uint32_t microseconds);
    void press(uint8_t key);

    bool expandedRam = false; // 4K instead of 2K
    bool fastClock = false;   // 4.9 MHz instead of 2.45, jumper W41

    TtyQueue ttyIn, ttyOut; // what is connected to the serial port

    // The segments lit in a digit, from the left: a-g in bits 0-6, the point in 7.
    uint8_t digit(int n) const { return _kbd.display[kDigits - 1 - n]; }

    bool usesRom() const { return _rom; }
    bool inMonitor() const { return _rom ? _cpu.pc() >= kKeypadRom && !_cpu.halted : _inMonitor; }
    bool halted() const { return !_inMonitor && _cpu.halted; }
    // The program's registers: the saved ones while the monitor has control.
    uint16_t registerValue(uint8_t r) const;
    const char *message() const { return _message; } // why the program stopped
    const char *prompt() const;                      // what the monitor expects

    // Where a disassembly should look: the address that the built-in monitor's EB
    // or EW is at, otherwise the program.
    struct Address {
        uint16_t segment, offset;
        uint32_t physical() const { return I8086::physical(segment, offset); }
    };
    Address codeAddress() const;
    uint8_t codeByte(uint32_t addr) const; // the original one at the breakpoint

    // LoadTarget
    void reset() override;
    bool poke(uint32_t addr, uint8_t value) override;
    void setStart(uint16_t segment, uint16_t offset) override;

    uint8_t peek(uint32_t addr) const;

private:
    static constexpr uint32_t kRomStart = 0xFE000, kKeypadRom = 0xFF000;
    enum Field : uint8_t { DataField, AddressField };
    enum State : uint8_t {
        Command, FirstAddress, MemoryData, SelectRegister, RegisterData, StartAddress, Breakpoint,
        InputPort, InputData, OutputPort, OutputData, MoveStart, MoveEnd, MoveTo,
    };
    // Reads values such as "DS", "1F0" or "SP-2+8".
    struct Expression {
        enum Step : uint8_t { Operand, Digits, RegisterName, AfterRegister };
        Step step;
        Field field;
        bool byte, blankZeros, addition;
        uint8_t points;
        uint16_t value, total;
    };

    I8086 _cpu{*this};
    I8279 _kbd;
    I8255 _ports[2]; // P2, P1
    const uint8_t *_rom;
    uint8_t _ram[0x1000] = {};
    uint64_t _cycles = 0, _target = 0;
    uint32_t _partialCycle = 0; // millionths
    uint32_t _sending = 0;      // cycles until the serial port can take a character
    char _message[56] = "";

    // Built-in monitor
    bool _inMonitor = false;
    State _state = Command;
    uint8_t _command = 0;     // the key that started the current command
    bool _entering = false;   // a value has been started
    bool _hasSegment = false; // the colon has been typed
    bool _stepped = false;    // the current ST command has run something
    Expression _expression;
    Address _address = {}, _source = {}, _breakpoint = {};
    uint16_t _end = 0, _port = 0;
    uint8_t _register = 0, _replaced = 0;
    bool _breakpointSet = false;

    uint8_t read(uint32_t addr) override { return peek(addr); }
    void write(uint32_t addr, uint8_t value) override { poke(addr, value); }
    uint8_t input(uint16_t port) override;
    void output(uint16_t port, uint8_t value) override;
    void tick(uint32_t cycles);

    uint16_t word(uint32_t at) const { return peek(at) | peek(at + 1) << 8; }
    uint16_t word(Address a) const;
    void setWord(uint32_t at, uint16_t v);
    uint16_t saved(uint8_t r) const;
    void save(uint8_t r, uint16_t v);
    void coldStart();
    void romEntry(uint32_t pc);
    void enterMonitor();
    void resume(bool trap);

    void show(Field f, const uint8_t *characters, uint8_t points = 0);
    void blank(Field f, uint8_t points = 0);
    void showWord(Field f, uint16_t v, uint8_t points, bool blankZeros);
    void showByte(uint8_t v, uint8_t points);

    enum Outcome : uint8_t { More, Done, Bad };
    void startExpression(Field f, bool byte, uint8_t points, bool blankZeros);
    void showExpression(uint16_t v);
    Outcome expressionKey(uint8_t key);
    Outcome addressKey(uint8_t key, uint16_t segment); // to _address

    void monitorKey(uint8_t key);
    bool commandKey(uint8_t key); // these return false for an error
    bool stateKey(uint8_t key);
    bool memoryKey(uint8_t key);
    bool registerKey(uint8_t key);
    bool startKey(uint8_t key);
    bool outputKey(uint8_t key);
    void finish();
    void askAddress(State s, uint8_t points);
    void askPort(State s);
    void showMemory();
    void showRegister();
    void showStart();
    void showInput();
    bool wide() const { return _command >= 7; }
    bool setBreakpoint();
    void go(Address from);
    bool move();
};

} // namespace retro
