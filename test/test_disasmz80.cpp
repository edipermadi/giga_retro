// Tests the Z80 disassembler: every instruction must be as long as the Z80 core
// finds it, and with a file name writes them all, for run.sh to assemble again.
#include <stdio.h>
#include <string.h>

#include <initializer_list>
#include <string>

#include "../src/disassembler.h"
#include "../src/z80.h"
#include "check.h"

static int lengthOf(std::initializer_list<uint8_t> code, std::string &text) {
    static const retro::Symbol symbols[] = {{0x0624, "SCAN1"}, {0x05F6, "RAMCHK"}};
    uint8_t bytes[4] = {};
    int n = 0;
    for (uint8_t b : code) bytes[n++] = b;
    char out[retro::kCodeText];
    const int length = retro::disassembleZ80(0x1800, bytes, symbols, 2, out);
    text = out;
    return length;
}

static void check(std::initializer_list<uint8_t> code, const char *expected) {
    std::string text;
    const bool same = lengthOf(code, text) == int(code.size()) && text == expected;
    if (!same) printf("%s, not %s\n", text.c_str(), expected);
    CHECK(same);
}

struct Memory final : retro::BusZ80 {
    uint8_t bytes[0x10000] = {};
    uint8_t read(uint16_t a) override { return bytes[a]; }
    void write(uint16_t, uint8_t) override {}
    uint8_t input(uint16_t) override { return 0; }
    void output(uint16_t, uint8_t) override {}
};

int main(int argc, char **argv) {
    check({0x3E, 0x42}, "LD A,42");
    check({0xCD, 0x24, 0x06}, "CALL SCAN1");
    check({0xC4, 0x24, 0x06}, "CALL NZ,SCAN1");
    check({0xC4, 0xF6, 0x05}, "CALL NZ,05F6"); // the name doesn't fit
    check({0x10, 0xFE}, "DJNZ 1800");
    check({0x20, 0x7F}, "JR NZ,1881");
    check({0xDD, 0x36, 0x05, 0x42}, "LD (IX+05),42");
    check({0xFD, 0x7E, 0x80}, "LD A,(IY-80)");
    check({0xDD, 0x66, 0xFF}, "LD H,(IX-01)");
    check({0xDD, 0x7C}, "LD A,IXH");
    check({0xFD, 0x26, 0x42}, "LD IYH,42");
    check({0xDD, 0xCB, 0x05, 0xFE}, "SET 7,(IX+05)");
    check({0xDD, 0xCB, 0x05, 0xC0}, "undocumented"); // SET 0,(IX+05), and to B
    check({0xDD, 0xE9}, "JP (IX)");
    check({0xED, 0x7B, 0x34, 0x12}, "LD SP,(1234)");
    check({0xED, 0xB0}, "LDIR");
    check({0xED, 0x00}, "undocumented");
    check({0xDD}, "undocumented");
    check({0xE7}, "RST 20");

    FILE *listing = argc > 1 ? fopen(argv[1], "w") : nullptr;
    static Memory memory;
    static const uint8_t prefixes[][3] = {{0}, {0xCB}, {0xED}, {0xDD}, {0xFD}, {0xDD, 0xCB, 0x05}, {0xFD, 0xCB, 0x85}};
    for (const auto &prefix : prefixes) {
        int before = 0;
        while (before < 3 && prefix[before]) before++;
        for (int op = 0; op < 256; op++) {
            if (!before && (op == 0xCB || op == 0xDD || op == 0xED || op == 0xFD)) continue;
            if (before == 1 && prefix[0] >= 0xDD && prefix[0] != 0xED && op == 0xCB) continue;
            uint8_t *code = &memory.bytes[0x1800];
            const uint8_t rest[] = {uint8_t(op), 0x05, 0x42, 0x13};
            memcpy(code, prefix, size_t(before));
            memcpy(code + before, rest, sizeof rest);
            char text[retro::kCodeText];
            const int length = retro::disassembleZ80(0x1800, code, nullptr, 0, text);
            CHECK(length >= 1 && length <= 4 && strlen(text) < sizeof text);
            const bool unknown = !strcmp(text, "undocumented");
            const std::string all = text;
            if (listing) {
                for (int i = 0; i < length; i++) fprintf(listing, "%02X", code[i]);
                fprintf(listing, " %s\n", text);
            }

            // The core's program counter shows the length, except for jumps and
            // HALT, and prefixes without effect, which the core skips.
            if (unknown && length == 1) continue;
            bool jumps = prefix[0] == 0xED && (op & 0xC7) == 0x45; // RETN and its copies
            for (const char *name : {"J", "DJNZ", "CALL", "RET", "RST", "HALT"}) jumps |= !all.compare(0, strlen(name), name);
            if (jumps) continue;
            retro::Z80 cpu(memory);
            cpu.reset();
            cpu.pc = 0x1800;
            cpu.sp = 0x8000;
            cpu.setPair(retro::Z80::BC, 1); // block instructions end
            if (all == "INIR" || all == "INDR" || all == "OTIR" || all == "OTDR") cpu.setPair(retro::Z80::BC, 0x100);
            cpu.step();
            if (cpu.pc != 0x1800 + length) printf("%s: %d bytes, not %d\n", text, length, cpu.pc - 0x1800);
            CHECK(cpu.pc == 0x1800 + length);
        }
    }
    if (listing) fclose(listing);
    puts(failures ? "disasmz80: FAILED" : "disasmz80: all tests passed");
    return failures != 0;
}
