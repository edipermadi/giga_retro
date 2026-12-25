// Tests the 8086 disassembler: every instruction must be as long as the 8086 core
// finds it. With a file name, it writes them all, for test/compare8086.py.
#include <stdio.h>
#include <string.h>

#include <initializer_list>
#include <string>
#include <vector>

#include "../src/disassembler.h"
#include "../src/i8086.h"
#include "check.h"

struct Memory final : retro::Bus8086 {
    std::vector<uint8_t> bytes = std::vector<uint8_t>(0x100000);
    uint8_t read(uint32_t a) override { return bytes[a & 0xFFFFF]; }
    void write(uint32_t, uint8_t) override {}
    uint8_t input(uint16_t) override { return 0; }
    void output(uint16_t, uint8_t) override {}
};

static void check(std::initializer_list<uint8_t> code, const char *expected) {
    uint8_t bytes[retro::kCodeBytes] = {};
    int n = 0;
    for (uint8_t b : code) bytes[n++] = b;
    char text[retro::kCodeText];
    const int length = retro::disassemble8086(0x0100, bytes, nullptr, 0, text);
    if (strcmp(text, expected)) printf("%s, not %s\n", text, expected);
    CHECK(length == n && !strcmp(text, expected));
}

int main(int argc, char **argv) {
    check({0xB0, 0x42}, "MOV AL,42");
    check({0xC7, 0x80, 0x34, 0x12, 0x78, 0x56}, "MOV W[BX+SI+1234],5678");
    check({0xC6, 0x47, 0xFE, 0x05}, "MOV B[BX-02],05");
    check({0x83, 0xEC, 0xFE}, "SUB SP,FFFE");
    check({0x26}, "ES:");
    check({0xF3}, "REPE");
    check({0xCC}, "INT 3");
    check({0xCD, 0x21}, "INT 21");
    check({0xEB, 0xFE}, "JMP 0100");
    check({0xE8, 0xFD, 0xFF}, "CALL 0100");
    check({0xEA, 0x00, 0x00, 0x00, 0xFE}, "JMP FE00:0000");
    check({0xFF, 0x1F}, "CALL FAR [BX]");
    check({0xFE, 0x17}, "undocumented");

    FILE *listing = argc > 1 ? fopen(argv[1], "w") : nullptr;
    static Memory memory;
    uint16_t at = 0;
    for (int op = 0; op < 256; op++)
        for (int modrm = 0; modrm < 256; modrm++) {
            const uint8_t code[] = {uint8_t(op), uint8_t(modrm), 0x85, 0x12, 0x9A, 0x56};
            char text[retro::kCodeText];
            const int length = retro::disassemble8086(at, code, nullptr, 0, text);
            CHECK(length >= 1 && length <= retro::kCodeBytes && *text && strlen(text) < sizeof text);
            if (listing) {
                fprintf(listing, "%04X ", at);
                for (int i = 0; i < length; i++) fprintf(listing, "%02X", code[i]);
                fprintf(listing, " %s\n", text);
            }

            // The core's instruction pointer shows the length, except for jumps.
            // It takes prefixes together with the instruction, and stops at HLT.
            const std::string s = text;
            bool skip = s.back() == ':' || s == "undocumented";
            for (const char *name : {"J", "CALL", "RET", "INT", "IRET", "LOOP", "LOCK", "REP", "HLT", "POP CS", "MOV CS,"})
                skip |= !s.compare(0, strlen(name), name);
            for (const char *name : {"DIV", "IDIV", "AAM"}) skip |= !s.compare(0, strlen(name), name); // may interrupt
            if (!skip) {
                memcpy(&memory.bytes[at], code, sizeof code);
                retro::I8086 cpu(memory);
                cpu.sregs[retro::I8086::CS] = 0;
                cpu.ip = at;
                cpu.regs[retro::I8086::SP] = 0x8000;
                cpu.step();
                if (cpu.ip != uint16_t(at + length)) printf("%s: %d bytes, not %d\n", text, length, uint16_t(cpu.ip - at));
                CHECK(cpu.ip == uint16_t(at + length));
            }
            at = uint16_t(at + 8);
        }
    if (listing) fclose(listing);
    puts(failures ? "disasm8086: FAILED" : "disasm8086: all tests passed");
    return failures != 0;
}
