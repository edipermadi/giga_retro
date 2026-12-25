// Intel's SDK-85 design kit: an 8085 at 3.072 MHz, an 8155 (RAM, ports, timer)
// and an 8279 with six LED digits and a 24-key keypad. A built-in monitor
// stands in for the ROM. Follows the SDK-85 User's Manual (9800451A).
//
//   $0000-$07FF  monitor ROM
//   $1800-$1FFF  8279: data, or command and status where A8 is set
//   $2000-$27FF  256 bytes of RAM in the 8155, repeated
//   $2800-$2FFF  the same for the optional second 8155
#pragma once
#include <stdint.h>

#include "byte_queue.h"
#include "i8085.h"
#include "tape.h"

namespace retro {

// The keyboard and display controller.
class I8279 {
public:
    uint8_t display[16];

    I8279() { clearDisplay(0xFF); }
    void press(uint8_t code);
    bool interrupt() const { return _count > 0; }
    uint8_t popKey();
    uint8_t readData();
    void writeData(uint8_t v);
    uint8_t status() const { return (_count & 7) | (_count == 8) << 3 | _overrun << 5; }
    void command(uint8_t v);

private:
    uint8_t _fifo[8], _count = 0, _address = 0;
    bool _increment = false, _readDisplay = false, _overrun = false;

    void clearDisplay(uint8_t v);
};

// The ports and timer of an 8155.
class I8155 {
public:
    uint8_t read(uint8_t reg);
    void write(uint8_t reg, uint8_t v);
    bool tick(uint32_t clocks); // true at terminal count

private:
    uint8_t _ports[3] = {}, _mode = 0;
    uint16_t _length = 0;
    int32_t _left = 0;
    bool _running = false, _terminalCount = false;
};

class Sdk85 final : public LoadTarget, private Bus8085 {
public:
    // Codes as the 8279 reports them; 0-15 are the digits. Reset and Vect Intr
    // are wired to the 8085 instead.
    enum Key : uint8_t { Exec = 0x10, Next, Go, SubstMem, ExamReg, SingleStep, Reset, VectIntr };
    static constexpr int kDigits = 6, kSegments = 8;

    struct Registers {
        uint16_t pc, bc, de, hl, sp;
        uint8_t a, flags;
    };

    Sdk85();
    Sdk85(const Sdk85 &) = delete;
    Sdk85 &operator=(const Sdk85 &) = delete;

    void run(uint32_t microseconds);
    void press(uint8_t key);

    bool expandedRam = false; // the second 8155
    bool sid = false;         // the SID pin
    bool sod() const { return _cpu.sod; }

    // Teletype, through the built-in monitor's routines.
    TtyQueue ttyIn, ttyOut;

    // The segments lit in a digit: a-g in bits 0-6, the point in bit 7.
    uint8_t digit(int n) const;

    bool inMonitor() const { return _inMonitor; }
    bool halted() const { return !_inMonitor && _cpu.halted; }
    // The program's registers: the saved ones while the monitor has control.
    Registers registers() const;
    const char *message() const { return _message; } // why the program stopped
    const char *prompt() const;                      // what the monitor expects

    // LoadTarget
    void reset() override;
    bool poke(uint16_t addr, uint8_t value) override;
    void setStart(uint16_t addr) override;

    uint8_t peek(uint16_t addr) const;

private:
    enum State : uint8_t { Command, SubstAddress, SubstData, ExamSelect, ExamData, GoAddress, StepAddress };
    enum Field : uint8_t { AddressField, DataField };

    I8085 _cpu{*this};
    I8279 _kbd;
    I8155 _io[2];
    uint8_t _rom[0x800] = {}, _ram[2][0x100] = {}, _romPorts[4] = {};
    uint64_t _cycles = 0, _target = 0;
    uint32_t _partialCycle = 0; // thousandths
    char _message[56] = "";

    bool _inMonitor = false, _stepping = false, _typed = false;
    State _state = Command;
    uint8_t _register = 0;
    uint16_t _value = 0;

    uint8_t read(uint16_t addr) override;
    void write(uint16_t addr, uint8_t value) override;
    uint8_t input(uint8_t port) override;
    void output(uint8_t port, uint8_t value) override;
    void tick(uint32_t cycles);

    // Built-in monitor
    uint16_t saved(uint8_t at) const { return _ram[0][at] | _ram[0][at + 1] << 8; }
    void save(uint8_t at, uint16_t v);
    void saveRegisters();
    void restoreRegisters();
    void coldStart();
    void signOn();
    void waitForCommand(bool error = false);
    void start(State s, Field f);
    void monitorKey(uint8_t key);
    void showEntry(Field f);
    void showPc();
    void showSubst();
    void showRegister();
    void show(Field f, const uint8_t *characters, bool point);
    void showHex(Field f, uint16_t v, bool point);
    void step();

    // ROM routines
    void romRoutine();
    void stopAt(const char *what, uint16_t at);
    void expandHex(uint16_t v);
    void outputCharacters();
    void returnFromRoutine(uint32_t cycles);
    void print(uint8_t c);
};

} // namespace retro
