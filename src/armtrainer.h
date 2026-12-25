// A trainer board that never was: what the KIM-1 might have been with an ARM
// Cortex-M3. Eight LED digits, 24 keys and a monitor to enter, run and step
// through Thumb-2 code. The design and the monitor are this project's own.
//
//   00000000-00003FFF  16K of RAM; programs start at 0100
//   40000000  the digits' segments from the left, a byte each: a-g and the point
//   40000008  a key's code, or FFFFFFFF if none was pressed
//   4000000C  the serial port: a character, or FFFFFFFF; writing sends one
//   40000010  the speaker, in bit 0
//   40000014  the time in microseconds
//
// Monitor routines are called with SVC, with an argument and the result in R0:
//   0  end the program (also what returning with BX LR does)
//   1  show R0 as eight hexadecimal digits
//   2  wait for a key and return its code
//   3  send a character
//   4  return a received character, or FFFFFFFF
//   5  wait for R0 milliseconds
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "byte_queue.h"
#include "cortexm3.h"
#include "speaker.h"
#include "tape.h"

namespace retro {

class ArmTrainer final : public LoadTarget, private BusM3 {
public:
    // Programs get these codes; 0-15 are the digits. Reset and Stop are wired.
    enum Key : uint8_t { Mem = 0x10, Reg, Step, Go, Minus, Plus, Reset, Stop };
    static constexpr int kDigits = 8, kSegments = 8, kRegisters = 16;
    static constexpr uint32_t kRamSize = 0x4000, kStart = 0x100;

    ArmTrainer();
    ArmTrainer(const ArmTrainer &) = delete;
    ArmTrainer &operator=(const ArmTrainer &) = delete;

    void run(uint32_t microseconds);
    void press(uint8_t key);

    bool fastClock = false; // 2 MHz instead of 1

    TtyQueue ttyIn, ttyOut; // what is connected to the serial port
    size_t readSound(int16_t *out, size_t max) { return _speaker.read(out, max); }

    // The segments lit in a digit, from the left: a-g in bits 0-6, the point in 7.
    uint8_t digit(int n) const { return _display[n]; }
    bool inMonitor() const { return !_running; }
    uint32_t registerValue(int r) const { return _cpu.r[r]; }
    uint32_t apsr() const { return _cpu.apsr(); }
    // The address the monitor is at, or the program's next instruction
    uint16_t codeAddress() const;
    const char *status() const { return _status; }

    // LoadTarget
    void reset() override;
    bool poke(uint32_t addr, uint8_t value) override;
    void setStart(uint16_t segment, uint16_t offset) override;
    uint8_t peek(uint32_t addr) const { return addr < kRamSize ? _ram[addr] : 0xFF; }

private:
    enum View : uint8_t { Address, Data, WhichRegister, Register, Program };

    // Time is in half microseconds.
    static constexpr uint32_t kClock = 2000000;

    CortexM3 _cpu{*this};
    Speaker _speaker{kClock};
    uint8_t _ram[kRamSize] = {};
    uint8_t _display[kDigits] = {};
    ByteQueue<16> _keys;
    uint64_t _now = 0, _target = 0;
    bool _running = false, _stepping = false;
    bool _speakerOn = false, _drawn = false; // whether the program has shown something
    uint32_t _start = kStart;                // where it was last started

    View _view = Address;
    uint16_t _address = kStart;
    uint8_t _register = 0;
    char _status[48];

    bool read(uint32_t addr, int size, uint32_t &value) override;
    bool write(uint32_t addr, int size, uint32_t value) override;
    bool readPort(uint32_t reg, uint32_t &value);
    void send(uint8_t c);

    void prepare(uint32_t start); // the registers that starting a program sets
    void resume(bool step);
    void execute();
    bool service(uint32_t number); // false if it has to wait
    void stop(const char *format, uint32_t value);
    void end();
    void monitorKey(uint8_t key);
    void showAddress(uint32_t at);
    void show();
    void showHex(int first, int count, uint32_t value, bool points);
};

} // namespace retro
