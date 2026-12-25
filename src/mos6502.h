// NMOS 6502 core: documented opcodes, NMOS decimal mode, cycle counts and the
// JMP ($xxFF) page bug. Undocumented opcodes run as NOPs of the right length,
// except the JAM opcodes, which halt the CPU.
#pragma once
#include <stdint.h>

namespace retro {

class Bus {
public:
    virtual uint8_t read(uint16_t addr) = 0;
    virtual void write(uint16_t addr, uint8_t value) = 0;

protected:
    ~Bus() = default;
};

class Mos6502 {
public:
    enum Flag : uint8_t { C = 0x01, Z = 0x02, I = 0x04, D = 0x08, B = 0x10, U = 0x20, V = 0x40, N = 0x80 };

    explicit Mos6502(Bus &bus) : _bus(bus) {}

    uint8_t a = 0, x = 0, y = 0, sp = 0xFD, p = U | I;
    uint16_t pc = 0;
    uint64_t cycles = 0;  // since power-on
    bool irqLine = false; // level-triggered input, true = asserted
    bool jammed = false;  // a JAM opcode was executed; only reset() recovers

    void reset();
    void nmi() { _nmi = true; } // a falling edge on NMI
    void clearNmi() { _nmi = false; }
    // True if the next step() services an interrupt instead of an instruction.
    bool interruptPending() const { return _nmi || (irqLine && !(p & I)); }
    // Runs one instruction or interrupt entry; returns the cycles it took.
    uint32_t step();

    // Used by the built-in monitor to stand in for ROM routines.
    uint8_t pull();
    void rts() { pc = pull16() + 1; }
    void setZN(uint8_t v);

private:
    enum Mode { Imm, Zp, Zpx, Zpy, Abs, Abx, Aby, Izx, Izy };

    Bus &_bus;
    bool _nmi = false;
    uint32_t _extra = 0; // page-crossing and branch penalties

    void setFlag(uint8_t f, bool on) { p = on ? p | f : p & ~f; }
    uint8_t fetch() { return _bus.read(pc++); }
    uint16_t fetch16();
    uint16_t read16(uint16_t addr);
    uint16_t readZp16(uint8_t addr);
    void push(uint8_t v) { _bus.write(0x0100 | sp--, v); }
    void push16(uint16_t v);
    uint16_t pull16();
    void interrupt(uint16_t vector, bool brk);

    uint16_t index(uint16_t base, uint8_t by, bool penalty);
    uint16_t address(Mode m, bool penalty);
    uint8_t load(Mode m) { return _bus.read(address(m, true)); }
    void store(Mode m, uint8_t v) { _bus.write(address(m, false), v); }
    void loadInto(uint8_t &reg, Mode m) { setZN(reg = load(m)); }
    void modify(Mode m, uint8_t (Mos6502::*f)(uint8_t));
    void branch(bool taken);

    void alu(uint8_t op);
    void execute(uint8_t op);
    void adc(uint8_t v);
    void sbc(uint8_t v);
    void compare(uint8_t reg, uint8_t v);
    void bitTest(uint8_t v);
    uint8_t asl(uint8_t v);
    uint8_t lsr(uint8_t v);
    uint8_t rol(uint8_t v);
    uint8_t ror(uint8_t v);
    uint8_t inc(uint8_t v) { setZN(++v); return v; }
    uint8_t dec(uint8_t v) { setZN(--v); return v; }
};

} // namespace retro
