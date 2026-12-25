// Intel 8086: every opcode, including the undocumented aliases, SALC, SETMO and
// POP CS. Cycle counts are the data sheet's plus the address calculation; the
// bus and the prefetch queue are not modelled. Ported from gtk-rust-retro.
#pragma once
#include <stdint.h>

namespace retro {

class Bus8086 {
public:
    virtual uint8_t read(uint32_t addr) = 0;
    virtual void write(uint32_t addr, uint8_t value) = 0;
    virtual uint8_t input(uint16_t port) = 0;
    virtual void output(uint16_t port, uint8_t value) = 0;

protected:
    ~Bus8086() = default;
};

class I8086 {
public:
    enum Flag : uint16_t {
        Carry = 0x0001, Parity = 0x0004, Aux = 0x0010, Zero = 0x0040, Sign = 0x0080,
        Trap = 0x0100, IntEnable = 0x0200, Direction = 0x0400, Overflow = 0x0800,
    };
    // In the order of the instruction encoding
    enum Register : uint8_t { AX, CX, DX, BX, SP, BP, SI, DI };
    enum Segment : uint8_t { ES, CS, SS, DS };

    explicit I8086(Bus8086 &bus) : _bus(bus) { reset(); }

    uint16_t regs[8] = {};
    uint16_t sregs[4];
    uint16_t ip;
    bool halted;

    void reset(); // starts at FFFF:0000; the general registers keep their contents
    void nmi() { _nmi = true; }
    bool nmiPending() const { return _nmi; }
    // Runs one instruction or takes an NMI; returns the clock cycles.
    uint32_t step();

    uint16_t flags() const { return _flags; }
    void setFlags(uint16_t v) { _flags = (v & kFlagsUsed) | kFlagsFixed; }
    void popFrame(); // undoes an interrupt, as IRET does

    static uint32_t physical(uint16_t segment, uint16_t offset) {
        return ((uint32_t(segment) << 4) + offset) & 0xFFFFF;
    }
    uint32_t pc() const { return physical(sregs[CS], ip); }

private:
    // The other bits read as 1 (12-15 and 1) or 0.
    static constexpr uint16_t kFlagsUsed = 0x0FD5, kFlagsFixed = 0xF002;
    enum Repeat : uint8_t { None, WhileEqual, WhileNotEqual };
    static constexpr uint8_t kNoOverride = 0xFF;

    struct Operand { // decoded ModR/M
        uint8_t reg, rm;
        bool memory;
        uint8_t segment;
        uint16_t offset;
        uint8_t cycles; // of the address calculation
    };

    Bus8086 &_bus;
    uint16_t _flags;
    bool _nmi;
    bool _inhibit; // no interrupt or trap right after a segment register load
    uint8_t _override = kNoOverride;
    Repeat _repeat = None;

    bool flag(uint16_t f) const { return _flags & f; }
    void setFlag(uint16_t f, bool on) { _flags = on ? _flags | f : _flags & ~f; }
    void setSZP(uint16_t v, bool word);

    uint8_t reg8(uint8_t r) const { return r < 4 ? uint8_t(regs[r]) : regs[r - 4] >> 8; }
    void setReg8(uint8_t r, uint8_t v);
    uint16_t reg(uint8_t r, bool word) const { return word ? regs[r] : reg8(r); }
    void setReg(uint8_t r, bool word, uint16_t v);

    uint16_t load(uint8_t segment, uint16_t offset, bool word);
    void store(uint8_t segment, uint16_t offset, bool word, uint16_t v);
    uint16_t fetch(bool word);
    uint16_t fetchSigned() { return uint16_t(int8_t(fetch(false))); }
    void push(uint16_t v);
    void pushRegister(uint8_t r);
    uint16_t pop();
    uint8_t dataSegment() const { return _override == kNoOverride ? uint8_t(DS) : _override; }

    Operand operand();
    uint16_t get(const Operand &o, bool word) { return o.memory ? load(o.segment, o.offset, word) : reg(o.rm, word); }
    void set(const Operand &o, bool word, uint16_t v);
    static uint32_t cost(const Operand &o, uint32_t ifRegister, uint32_t ifMemory) {
        return o.memory ? ifMemory + o.cycles : ifRegister;
    }

    uint16_t alu(uint8_t op, uint16_t a, uint16_t b, bool word);
    uint16_t increment(uint16_t v, bool down, bool word);
    uint16_t shift(uint8_t op, uint16_t v, uint8_t count, bool word);
    bool condition(uint8_t n) const;
    void interrupt(uint8_t n);
    void decimalAdjust(bool subtract);
    void asciiAdjust(bool subtract);
    void multiply(uint16_t v, bool isSigned, bool word);
    bool divide(uint16_t v, bool isSigned, bool word);

    uint32_t execute(uint8_t op);
    uint32_t stringOperation(uint8_t op);
    uint32_t group3(bool word);
    uint32_t group45(bool word);
};

} // namespace retro
