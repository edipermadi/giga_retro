// ARM's Cortex-M3: all of the ARMv7-M instruction set (Thumb-2), without its
// exceptions. What would cause one stops step() with an event instead, for the
// machine to handle. Cycle counts follow the technical reference manual roughly.
#pragma once
#include <stdint.h>

namespace retro {

class BusM3 {
public:
    // size: 1, 2 or 4 bytes, at any address. False if there is nothing.
    virtual bool read(uint32_t addr, int size, uint32_t &value) = 0;
    virtual bool write(uint32_t addr, int size, uint32_t value) = 0;

protected:
    ~BusM3() = default;
};

class CortexM3 {
public:
    enum Event : uint8_t {
        None,
        Service,    // SVC; number holds its operand, and the PC is after it
        Sleep,      // WFI or WFE; the PC is after it
        // For these the PC stays at the instruction.
        Breakpoint, // BKPT; number holds its operand
        Undefined,
        NoMemory,   // number holds the address
        Unaligned,  // the same
        NotThumb,   // a jump to an address with bit 0 clear, which would mean ARM code
    };

    explicit CortexM3(BusM3 &bus) : _bus(bus) {}

    uint32_t r[16] = {}; // 13 SP, 14 LR, 15 PC: the next instruction's address
    bool n = false, z = false, c = false, v = false, q = false;
    uint8_t it = 0; // the IT block's state: condition and mask, or 0

    Event event = None;
    uint32_t number = 0;

    void reset(); // all but the PC, SP and memory
    uint32_t step(); // runs one instruction; returns the clock cycles
    bool condition(int code) const;

    uint32_t apsr() const { return uint32_t(n) << 31 | uint32_t(z) << 30 | uint32_t(c) << 29 | uint32_t(v) << 28 | uint32_t(q) << 27; }
    void setApsr(uint32_t value);

private:
    enum Shift : uint8_t { LSL, LSR, ASR, ROR, RRX };

    BusM3 &_bus;
    uint32_t _at = 0, _next = 0, _cycles = 0;
    bool _exclusive = false; // after LDREX
    uint32_t _processSp = 0;
    uint8_t _primask = 0, _basepri = 0, _faultmask = 0, _control = 0;

    void fail(Event e, uint32_t what = 0) {
        event = e;
        number = what;
    }
    uint32_t reg(int i) const { return i == 15 ? _at + 4 : r[i]; }
    void set(int i, uint32_t value);
    void jump(uint32_t to) {
        _next = to & ~1u;
        _cycles += 2;
    }
    void exchange(uint32_t to); // a jump that checks bit 0
    void flags(uint32_t result) {
        n = result >> 31;
        z = !result;
    }
    uint32_t add(uint32_t a, uint32_t b, bool carry, bool setFlags);
    static uint32_t shift(uint32_t value, Shift type, uint32_t amount, bool &carry);
    static uint32_t shiftImmediate(uint32_t value, int type, int amount, bool &carry);
    bool load(uint32_t addr, int size, uint32_t &value);
    bool store(uint32_t addr, int size, uint32_t value);
    void loadTo(int rt, uint32_t addr, int size, bool sign);
    void loadMany(int rn, uint32_t start, uint32_t list, bool writeBack, uint32_t end);
    void storeMany(int rn, uint32_t start, uint32_t list, bool writeBack, uint32_t end);

    void step16(uint32_t op);
    void process16(int op, int rd, int rm);
    void misc16(uint32_t op);
    void step32(uint32_t op, uint32_t low);
    void process(int op, bool s, int rn, int rd, uint32_t operand, bool carry);
    void plainImmediate(uint32_t op, uint32_t low);
    void branches(uint32_t op, uint32_t low);
    void loadStore(uint32_t op, uint32_t low);
    void dualOrExclusive(uint32_t op, uint32_t low);
    void registers(uint32_t op, uint32_t low);
    void multiply(uint32_t op, uint32_t low);
    uint32_t special(int which) const;
    void setSpecial(int which, uint32_t value);
};

} // namespace retro
