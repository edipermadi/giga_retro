// Tests the 8085 disassembler: every instruction must be as long as the 8085 core
// finds it. With two file names, it writes the 8085's and the Z80's names for all
// opcodes, for test/compare8085.py.
#include <stdio.h>
#include <string.h>

#include <initializer_list>
#include <string>

#include "../src/disassembler.h"
#include "../src/i8085.h"
#include "check.h"

struct Memory final : retro::Bus8085 {
    uint8_t bytes[0x10000] = {};
    uint8_t read(uint16_t a) override { return bytes[a]; }
    void write(uint16_t, uint8_t) override {}
    uint8_t input(uint8_t) override { return 0; }
    void output(uint8_t, uint8_t) override {}
};

static void check(std::initializer_list<uint8_t> code, const char *expected) {
    static const retro::Symbol symbols[] = {{0x0363, "UPDAD"}};
    uint8_t bytes[retro::kCodeBytes] = {};
    int n = 0;
    for (uint8_t b : code) bytes[n++] = b;
    char text[retro::kCodeText];
    const int length = retro::disassemble8085(0x2000, bytes, symbols, 1, text);
    if (strcmp(text, expected)) printf("%s, not %s\n", text, expected);
    CHECK(length == n && !strcmp(text, expected));
}

int main(int argc, char **argv) {
    check({0x3E, 0x42}, "MVI A,42");
    check({0xCD, 0x63, 0x03}, "CALL UPDAD");
    check({0x31, 0xC2, 0x20}, "LXI SP,20C2");
    check({0x36, 0x05}, "MVI M,05");
    check({0xF5}, "PUSH PSW");
    check({0x20}, "RIM");
    check({0x30}, "SIM");
    check({0x28, 0x05}, "LDHI 05");
    check({0xDD, 0x34, 0x12}, "JNK 1234");

    FILE *intel = argc > 2 ? fopen(argv[1], "w") : nullptr, *zilog = argc > 2 ? fopen(argv[2], "w") : nullptr;
    static Memory memory;
    for (int op = 0; op < 256; op++) {
        uint8_t *code = &memory.bytes[0x2000];
        const uint8_t all[] = {uint8_t(op), 0x34, 0x12, 0, 0, 0};
        memcpy(code, all, sizeof all);
        char text[retro::kCodeText], other[retro::kCodeText];
        const int length = retro::disassemble8085(0x2000, code, nullptr, 0, text);
        retro::disassembleZ80(0x2000, code, nullptr, 0, other);
        CHECK(int(strlen(text)) <= retro::kNarrowText);
        if (intel) fprintf(intel, "%02X %s\n", op, text);
        if (zilog) fprintf(zilog, "%02X %s\n", op, other);

        // Conditional jumps and calls that don't happen show the length; the
        // others are known.
        const std::string s = text;
        if (s == "HLT" || s == "PCHL" || s == "RET" || !s.compare(0, 3, "RST")) {
            CHECK(length == 1);
            continue;
        }
        if (!s.compare(0, 4, "JMP ") || !s.compare(0, 5, "CALL ")) {
            CHECK(length == 3);
            continue;
        }
        bool passed = false; // with some flags it goes on to the next instruction
        for (int flags = 0; flags < 256; flags++) {
            retro::I8085 cpu(memory);
            cpu.reset();
            cpu.pc = 0x2000;
            cpu.sp = 0x8000;
            cpu.flags = uint8_t(flags);
            cpu.step();
            passed |= cpu.pc == 0x2000 + length;
        }
        if (!passed) printf("%s isn't %d bytes long\n", text, length);
        CHECK(passed);
    }
    if (intel) fclose(intel);
    if (zilog) fclose(zilog);
    puts(failures ? "disasm8085: FAILED" : "disasm8085: all tests passed");
    return failures != 0;
}
