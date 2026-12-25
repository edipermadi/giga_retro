// Zilog Z80 (NMOS) with its undocumented instructions and flags, and the time
// each instruction takes. Interrupt mode 0 always runs RST 38H, as on a board
// with nothing but pull-up resistors on the data bus.
#pragma once
#include <stdint.h>

namespace retro {

class BusZ80 {
public:
    virtual uint8_t read(uint16_t addr) = 0;
    virtual void write(uint16_t addr, uint8_t value) = 0;
    virtual uint8_t input(uint16_t port) = 0;
    virtual void output(uint16_t port, uint8_t value) = 0;
    virtual uint8_t acknowledge() { return 0xFF; } // the vector for interrupt mode 2
    virtual void returnFromInterrupt() {}          // RETI, which the Z80's peripherals watch for

protected:
    ~BusZ80() = default;
};

class Z80 {
public:
    enum Flag : uint8_t { CF = 0x01, NF = 0x02, PF = 0x04, XF = 0x08, HF = 0x10, YF = 0x20, ZF = 0x40, SF = 0x80 };
    // Register codes, as in the opcodes, except that code 6 is F here.
    enum Register : uint8_t { B, C, D, E, H, L, F, A };
    enum Pair : uint8_t { BC, DE, HL, AF };

    explicit Z80(BusZ80 &bus) : _bus(bus) {}

    uint8_t r[8] = {0, 0, 0, 0, 0, 0, 0xFF, 0xFF};
    uint16_t shadow[4] = {}; // BC' DE' HL' AF'
    uint16_t ix = 0, iy = 0, sp = 0xFFFF, pc = 0;
    uint16_t wz = 0; // the internal register that shows in some flags
    uint8_t i = 0, refresh = 0, im = 0;
    uint8_t q = 0; // the flags, if the last instruction set them
    bool iff1 = false, iff2 = false;
    bool halted = false;
    bool interrupt = false; // the INT input, a level

    void reset();
    void nmi() { _nmi = true; }
    // True if the next step() accepts an interrupt.
    bool interruptPending() const { return _nmi || (interrupt && iff1 && !_eiDelay); }
    // Runs one instruction, or one round of a repeated one, or accepts an
    // interrupt; returns the clock cycles.
    uint32_t step();

    uint16_t pair(uint8_t n) const { return n == AF ? r[A] << 8 | r[F] : r[n * 2] << 8 | r[n * 2 + 1]; }
    void setPair(uint8_t n, uint16_t v);
    void push(uint16_t v);
    uint16_t pop();
    void exchangeAF() { exchange(AF); }
    void exchangeAll() { exchange(BC), exchange(DE), exchange(HL); }

private:
    BusZ80 &_bus;
    bool _nmi = false, _eiDelay = false;
    uint16_t *_index = nullptr; // IX or IY in place of HL, for this instruction
    uint32_t _t = 0;

    uint8_t opcode();
    uint8_t byte() { return _bus.read(pc++); }
    uint16_t word();
    uint16_t readWord(uint16_t a);
    void writeWord(uint16_t a, uint16_t v);
    void exchange(uint8_t n);
    void setFlags(uint8_t v) { r[F] = q = v; }
    bool condition(uint8_t n) const;
    uint16_t memory(); // the address of (HL) or (IX+d)
    uint16_t hl() const { return _index ? *_index : pair(HL); }
    void setHl(uint16_t v);
    uint16_t pairOrSp(uint8_t n) const { return n == HL ? hl() : n == 3 ? sp : pair(n); }
    void setPairOrSp(uint8_t n, uint16_t v);
    uint8_t get(uint8_t n) const;
    void set(uint8_t n, uint8_t v);
    void jumpRelative();
    void call(uint16_t to);

    void execute(uint8_t op);
    void block0(uint8_t op);
    void block3(uint8_t op);
    void bits();
    void extended();
    void repeatable(uint8_t op);

    void alu(uint8_t op, uint8_t v);
    uint8_t increment(uint8_t v, bool down);
    uint8_t rotate(uint8_t op, uint8_t v);
    void rotateA(uint8_t op);
    void daa();
    void add16(uint16_t v);
    void addCarry16(uint16_t v, bool subtract);
};

} // namespace retro
