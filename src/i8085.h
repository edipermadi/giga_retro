// Intel 8085: the 8080 instruction set with 8085 timings and flags, RIM/SIM,
// the on-chip interrupts, and the undocumented instructions (DSUB, ARHL, RDEL,
// LDHI, LDSI, RSTV, SHLX, LHLX, JNK, JK) with the V and K flags.
#pragma once
#include <stdint.h>

namespace retro {

class Bus8085 {
public:
    virtual uint8_t read(uint16_t addr) = 0;
    virtual void write(uint16_t addr, uint8_t value) = 0;
    virtual uint8_t input(uint8_t port) = 0;
    virtual void output(uint8_t port, uint8_t value) = 0;

protected:
    ~Bus8085() = default;
};

class I8085 {
public:
    enum Flag : uint8_t { CY = 0x01, V = 0x02, P = 0x04, AC = 0x10, K = 0x20, Z = 0x40, S = 0x80 };
    enum Mask : uint8_t { M55 = 1, M65 = 2, M75 = 4 };
    // Register codes, as in the opcodes. Code 6 is memory at HL.
    enum Register : uint8_t { B, C, D, E, H, L, M, A };
    enum Pair : uint8_t { BC, DE, HL, SP };

    explicit I8085(Bus8085 &bus) : _bus(bus) {}

    uint8_t r[8] = {};
    uint8_t flags = 0;
    uint16_t sp = 0, pc = 0;
    bool halted = false;
    bool interruptsEnabled = false;
    uint8_t mask = M55 | M65 | M75;
    // Interrupt inputs: TRAP and RST 7.5 latch edges, the others are levels.
    bool trap = false, rst75 = false, rst65 = false, rst55 = false;
    bool sid = false, sod = false;

    void reset(); // RESET IN: other registers keep their contents
    // Runs one instruction or accepts an interrupt; returns the T-states.
    uint32_t step();
    // True if the next step() accepts an interrupt.
    bool interruptPending() const { return pendingVector() != 0; }

    uint16_t pair(uint8_t n) const { return n == SP ? sp : uint16_t(r[n * 2] << 8 | r[n * 2 + 1]); }
    void setPair(uint8_t n, uint16_t v);
    void push(uint16_t v);
    uint16_t pop();
    uint8_t rim() const;

private:
    Bus8085 &_bus;
    bool _eiDelay = false; // interrupts wait one instruction after EI

    uint8_t pendingVector() const;
    void setFlag(uint8_t f, bool on) { flags = on ? flags | f : flags & ~f; }
    bool condition(uint8_t n) const;
    void setSZP(uint8_t v);
    void setOverflow(bool v);
    uint8_t get(uint8_t n) { return n == M ? _bus.read(pair(HL)) : r[n]; }
    void set(uint8_t n, uint8_t v);
    uint8_t byte() { return _bus.read(pc++); }
    uint16_t word();
    uint16_t readWord(uint16_t a);
    void writeWord(uint16_t a, uint16_t v);
    void call(uint16_t to) { push(pc); pc = to; }

    uint8_t add(uint8_t v, bool carry);
    uint8_t subtract(uint8_t v, bool borrow);
    void alu(uint8_t op, uint8_t v);
    void daa();
    void sim();
    void dsub();
};

} // namespace retro
