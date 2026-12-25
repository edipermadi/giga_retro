// The Thumb-2 disassembler: must call undefined what the Cortex-M3 core does.
// Writes a listing for compare_thumb.py to compare with objdump.
#include <string.h>

#include <random>

#include "../src/cortexm3.h"
#include "../src/disassembler.h"
#include "check.h"

using namespace retro;

struct Memory final : BusM3 { // the instruction, and zeros
    uint16_t code[2];
    bool read(uint32_t addr, int, uint32_t &value) override {
        value = addr - 0x1000 < 4 ? code[(addr - 0x1000) / 2] : 0;
        return true;
    }
    bool write(uint32_t, int, uint32_t) override { return true; }
};

static Memory memory;
static CortexM3 cpu(memory);

static int disassemble(uint16_t op, uint16_t low, char *text) {
    const uint8_t bytes[kCodeBytes] = {uint8_t(op), uint8_t(op >> 8), uint8_t(low), uint8_t(low >> 8)};
    return disassembleThumb(0x1000, bytes, nullptr, 0, text);
}

static void is(uint16_t op, uint16_t low, const char *expected) {
    char text[kCodeText];
    const int length = disassemble(op, low, text);
    if (strcmp(text, expected) || length != (op < 0xE800 ? 2 : 4)) {
        printf("%04X %04X: %s, not %s\n", op, low, text, expected);
        failures++;
    }
}

int main(int argc, char **argv) {
    is(0x2042, 0, "MOVS R0,#42");
    is(0xE7FE, 0, "B 1000");
    is(0x4801, 0, "LDR R0,1008");
    is(0xBF16, 0, "ITET NE");
    is(0xBF08, 0, "IT EQ");
    is(0xB5F0, 0, "PUSH {R4-R7,LR}");
    is(0xF240, 0x1234, "MOVW R2,#134");
    is(0xF04F, 0x4780, "MOV R7,#40000000");
    is(0xF851, 0x0022, "LDR R0,[R1,R2,LSL #2]");
    is(0xF000, 0xF87E, "BL 1100");
    is(0xE8BD, 0x5555, "LDM SP!,{R0,R2,R4,R6,R8,R10,..");
    is(0xDE00, 0, "undefined");
    is(0xEE00, 0x0A10, "undefined");

    FILE *f = argc > 1 ? fopen(argv[1], "w") : nullptr;
    std::mt19937 random(1);
    for (uint32_t op = 0; op < 0x10000; op++) {
        const int lows = op < 0xE800 ? 1 : 60;
        for (int i = 0; i < lows; i++) {
            const uint16_t low = lows == 1 ? 0xBF00 : uint16_t(random() | (i % 4 ? 0 : 0xF000));
            char text[kCodeText] = "";
            const int length = disassemble(uint16_t(op), low, text);
            memory.code[0] = uint16_t(op);
            memory.code[1] = low;
            cpu.reset();
            for (int r = 0; r < 15; r++) cpu.r[r] = 0x2000;
            cpu.r[15] = 0x1000;
            cpu.step();
            const bool undefined = !strcmp(text, "undefined");
            if (length != (lows == 1 ? 2 : 4) || strlen(text) >= size_t(kCodeText) || undefined != (cpu.event == CortexM3::Undefined)) {
                if (failures++ < 30) printf("%04X %04X: %s, the core's event is %d\n", unsigned(op), low, text, cpu.event);
            }
            if (f && !undefined && !strstr(text, "..")) {
                if (lows == 1) fprintf(f, "%04X %s\n", unsigned(op), text);
                else if (i < 25) fprintf(f, "%04X%04X %s\n", unsigned(op), low, text);
            }
        }
    }
    if (f) fclose(f);
    if (failures) return printf("disasmthumb: FAILED, %d\n", failures), 1;
    printf("disasmthumb: all tests passed\n");
}
