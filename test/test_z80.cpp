// Runs a CP/M program that exercises the Z80, such as ZEXALL.COM, and prints
// what it prints. With numbers after its name, runs only those of its tests.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>

#include "../src/z80.h"

using namespace retro;

namespace {

struct Cpm final : BusZ80 {
    uint8_t memory[0x10000] = {};
    uint8_t read(uint16_t a) override { return memory[a]; }
    void write(uint16_t a, uint8_t v) override { memory[a] = v; }
    uint8_t input(uint16_t) override { return 0xFF; }
    void output(uint16_t, uint8_t) override {}
};
Cpm cpm;

// The list of tests, which the program walks with LD HL,list; LD A,(HL); INC HL; OR (HL)
int findList() {
    for (int a = 0x100; a < 0x200; a++) {
        static const uint8_t code[] = {0x7E, 0x23, 0xB6};
        if (cpm.memory[a] == 0x21 && !memcmp(&cpm.memory[a + 3], code, sizeof code))
            return cpm.memory[a + 1] | cpm.memory[a + 2] << 8;
    }
    return 0;
}

} // namespace

int main(int argc, char **argv) {
    FILE *f = argc > 1 ? fopen(argv[1], "rb") : nullptr;
    if (!f || !fread(&cpm.memory[0x100], 1, 0xE000, f)) {
        fprintf(stderr, "usage: test_z80 program.com [test...]\n");
        return 2;
    }
    fclose(f);
    if (argc > 2) {
        const int list = findList();
        uint8_t chosen[256] = {};
        for (int i = 2; list && i < argc && i < 120; i++)
            memcpy(&chosen[(i - 2) * 2], &cpm.memory[list + atoi(argv[i]) * 2], 2);
        if (!list) return 2;
        memcpy(&cpm.memory[list], chosen, size_t(argc) * 2 - 2);
    }
    cpm.memory[5] = 0xC9; // the system's entry point, and the end of its memory
    cpm.memory[7] = 0xF0;
    Z80 cpu(cpm);
    cpu.pc = 0x100;
    std::string printed;
    while (cpu.pc) {
        if (cpu.pc == 5) {
            if (cpu.r[Z80::C] == 2) printed += char(cpu.r[Z80::E]);
            if (cpu.r[Z80::C] == 9)
                for (uint16_t a = cpu.pair(Z80::DE); cpm.memory[a] != '$'; a++) printed += char(cpm.memory[a]);
        }
        cpu.step();
    }
    fputs(printed.c_str(), stdout);
    return printed.find("ERROR") == std::string::npos && printed.find("complete") != std::string::npos ? 0 : 1;
}
