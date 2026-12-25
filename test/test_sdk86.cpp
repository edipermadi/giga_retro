// Host tests for the SDK-86. See test/run.sh.
#include <stdlib.h>
#include <string.h>

#include <initializer_list>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "../src/programs.h"
#include "../src/sdk86.h"
#include "check.h"

using namespace retro;
using Cpu = I8086;

static uint8_t rom[0x2000];
static bool haveRom = false;

static void load(Sdk86 &m, uint32_t at, std::initializer_list<uint8_t> bytes) {
    for (uint8_t b : bytes) CHECK(m.poke(at++, b));
}

// R = REG
static uint8_t keyFor(char c) {
    static const char names[] = "0123456789ABCDEF.,-+:R";
    return uint8_t(strchr(names, c) - names);
}

static void keys(Sdk86 &m, const char *names) {
    for (; *names; names++) {
        m.press(keyFor(*names));
        m.run(20000);
    }
}

// The display as text; a lit point follows its digit.
static std::string shown(const Sdk86 &m) {
    static const struct { uint8_t segments; char c; } glyphs[] = {
        {0x3F, '0'}, {0x06, '1'}, {0x5B, '2'}, {0x4F, '3'}, {0x66, '4'}, {0x6D, '5'}, {0x7D, '6'}, {0x07, '7'},
        {0x7F, '8'}, {0x6F, '9'}, {0x77, 'A'}, {0x7C, 'b'}, {0x39, 'C'}, {0x5E, 'd'}, {0x79, 'E'}, {0x71, 'F'},
        {0x76, 'H'}, {0x38, 'L'}, {0x73, 'P'}, {0x30, 'I'}, {0x50, 'r'}, {0x40, '-'}, {0x00, ' '}};
    std::string s;
    for (int d = 0; d < 8; d++) {
        if (d == 4) s += '|';
        char c = '?';
        for (auto &g : glyphs)
            if (g.segments == (m.digit(d) & 0x7F)) c = g.c;
        s += c;
        if (m.digit(d) & 0x80) s += '.';
    }
    return s;
}

static std::string printed(Sdk86 &m) {
    std::string s;
    while (!m.ttyOut.empty()) s += char(m.ttyOut.pop());
    return s;
}

// The core itself was compared with gtk-rust-retro's, which passes the
// SingleStepTests, when it was ported. These check the basics.
struct Bench final : Bus8086 {
    std::vector<uint8_t> m = std::vector<uint8_t>(0x100000);
    Cpu cpu{*this};
    Bench(std::initializer_list<uint8_t> program, int steps) {
        cpu.sregs[Cpu::CS] = 0;
        cpu.ip = 0x100;
        cpu.regs[Cpu::SP] = 0x1000;
        size_t at = 0x100;
        for (uint8_t b : program) m[at++] = b;
        while (steps--) cpu.step();
    }
    uint8_t read(uint32_t a) override { return m[a]; }
    void write(uint32_t a, uint8_t v) override { m[a] = v; }
    uint8_t input(uint16_t) override { return 0xFF; }
    void output(uint16_t, uint8_t) override {}
};

static void cpu() {
    Bench add({0xB8, 0xFF, 0x7F, 0x05, 0x01, 0x00}, 2); // MOV AX,7FFF; ADD AX,1
    CHECK(add.cpu.regs[Cpu::AX] == 0x8000 && (add.cpu.flags() & 0x8D5) == 0x894);
    Bench move({0xBE, 0x00, 0x01, 0xBF, 0x00, 0x03, 0xB9, 0x04, 0x00, 0xF3, 0xA4}, 4); // REP MOVSB
    CHECK(!memcmp(&move.m[0x100], &move.m[0x300], 4) && move.cpu.regs[Cpu::CX] == 0 && move.cpu.regs[Cpu::SI] == 0x104);
    Bench divide({0xB3, 0x00, 0xF6, 0xF3}, 1);
    divide.m[1] = 0x03;
    divide.cpu.step();
    CHECK(divide.cpu.ip == 0x300 && divide.m[0xFFA] == 0x04);
    Bench negative({0xB8, 0xF9, 0xFF, 0x99, 0xB9, 0x02, 0x00, 0xF7, 0xF9}, 4); // -7 / 2
    CHECK(negative.cpu.regs[Cpu::AX] == 0xFFFD && negative.cpu.regs[Cpu::DX] == 0xFFFF);
    Bench trap({0xB8, 0x00, 0x01, 0x50, 0x9D, 0x90, 0x90}, 0);
    trap.m[5] = 0x04;
    for (int i = 0; i < 3; i++) trap.cpu.step();
    CHECK(trap.cpu.ip == 0x105);
    trap.cpu.step();
    CHECK(trap.cpu.ip == 0x400);
    Bench sp({0x54, 0x58}, 2); // PUSH SP; POP AX
    CHECK(sp.cpu.regs[Cpu::AX] == 0x0FFE);
}

// These run on the built-in monitor, and on the original one if there is a dump.
static void examineMemory(const uint8_t *r) {
    Sdk86 m(r);
    CHECK(shown(m) == "- 86|  1.1");
    keys(m, "0100,12,34.");
    CHECK(m.peek(0x100) == 0x12 && m.peek(0x101) == 0x34 && shown(m) == "-   |    ");
    keys(m, "7102,ABCD,");
    CHECK(m.peek(0x102) == 0xCD && m.peek(0x103) == 0xAB && shown(m) == " 104|0000.");
    keys(m, ".010:2,"); // segment:offset
    CHECK(shown(m) == "   2|  Cd.");
    keys(m, ".0100+2F-3,"); // arithmetic
    CHECK(shown(m) == " 12C|  00.");
    keys(m, ".0FF00:0,12,"); // ROM can't be changed
    CHECK(shown(m) == "-Err|    ");
}

static void examineRegisters(const uint8_t *r) {
    Sdk86 m(r);
    static const char *const names[] = {"   A", "   b", "   C", "   d", "  5P", "  bP", "  5I", "  dI",
                                        "  C5", "  d5", "  55", "  E5", "  IP", "  FL"};
    keys(m, "10");
    for (const char *name : names) {
        CHECK(shown(m).substr(0, 4) == name);
        keys(m, ",");
    }
    CHECK(shown(m) == "-   |    ");
    keys(m, "1155AA.");
    CHECK(m.registerValue(Sdk86::BX) == 0x55AA);
    keys(m, "0R4,"); // REG SP is 0100
    CHECK(shown(m) == " 100|  00.");
}

static void goAndBreakpoint(const uint8_t *r) {
    Sdk86 m(r);
    load(m, 0x100, {0xB8, 0x34, 0x12, 0x40, 0xCC, 0x90}); // MOV AX,1234; INC AX; INT 3
    keys(m, "2100,103.");
    CHECK(shown(m) == "-   |br  " && m.registerValue(Sdk86::IP) == 0x103);
    CHECK(m.registerValue(Sdk86::AX) == 0x1234 && m.peek(0x103) == 0x40);
    keys(m, "2.");
    CHECK(shown(m) == "-   |    " && m.registerValue(Sdk86::AX) == 0x1235 && m.registerValue(Sdk86::IP) == 0x105);
}

static void codeAddress(const uint8_t *r) {
    Sdk86 m(r);
    load(m, 0x100, {0x40, 0xEB, 0xFD, 0x90}); // INC AX; JMP 0100; NOP
    keys(m, "3100,");
    CHECK(m.codeAddress().physical() == 0x101);
    keys(m, ".");
    if (!r) { // where EB and the breakpoint are is only known for the built-in monitor
        keys(m, "010:2,");
        CHECK(m.codeAddress().segment == 0x10 && m.codeAddress().offset == 2);
        keys(m, ",");
        CHECK(m.codeAddress().physical() == 0x103);
        keys(m, ".2100,103."); // the breakpoint is never reached
        CHECK(!m.inMonitor() && m.peek(0x103) == 0xCC && m.codeByte(0x103) == 0x90);
        CHECK(m.codeAddress().physical() >= 0x100 && m.codeAddress().physical() < 0x103);
    }
}

static void singleStep(const uint8_t *r) {
    Sdk86 m(r);
    load(m, 0x100, {0x40, 0xEB, 0xFD}); // INC AX; JMP 0100
    keys(m, "3100,");
    CHECK(shown(m) == " 101.|  Eb" && m.registerValue(Sdk86::AX) == 1);
    keys(m, ",,");
    CHECK(shown(m) == " 101.|  Eb" && m.registerValue(Sdk86::AX) == 2);
    keys(m, ".");
    CHECK(shown(m) == "-   |    ");
}

static void interrupted(const uint8_t *r) {
    Sdk86 m(r);
    load(m, 0x100, {0x40, 0xF4, 0xEB, 0xFC}); // INC AX; HLT; JMP 0100
    keys(m, "2100.");
    CHECK(!m.inMonitor() && m.halted() && shown(m) == "E   |    ");
    m.press(Sdk86::Intr);
    m.run(20000);
    CHECK(m.inMonitor() && m.registerValue(Sdk86::IP) == 0x102 && shown(m) == "-   |    ");
    keys(m, "2.");
    CHECK(!m.inMonitor());
    m.press(Sdk86::Reset);
    m.run(20000);
    CHECK(m.inMonitor() && m.peek(0x100) == 0x40 && m.registerValue(Sdk86::IP) == 0);
}

static void portsAndMove(const uint8_t *r) {
    Sdk86 m(r);
    keys(m, "8FFF8,");
    CHECK(shown(m) == "FFF8|FFFF"); // inputs after a reset
    keys(m, ".9FFFE,8080.9FFF8,1234.8FFF8,");
    CHECK(shown(m) == "FFF8|1234");
    keys(m, ".5FFFF,9B.4FFF9,");
    CHECK(shown(m) == "FFF9|  FF");
    keys(m, ".");
    load(m, 0x300, {1, 2, 3});
    keys(m, "6300,302,400.");
    CHECK(m.peek(0x400) == 1 && m.peek(0x402) == 3 && m.peek(0x403) == 0);
    keys(m, "6300,30F,301."); // fills
    CHECK(m.peek(0x310) == 1);
}

// "Rolling dice", from section 3-13 of the User's Manual
static void intelDice(const uint8_t *r) {
    Sdk86 m(r);
    load(m, 0x100, {0x8C, 0xC9, 0x8E, 0xD9, 0xBA, 0xEA, 0xFF, 0xB0, 0xD3, 0xEE, 0xBA, 0xEA, 0xFF, 0xEC, 0x24, 0x0F,
                    0x74, 0xFB, 0xE8, 0x28, 0x00, 0xBB, 0x00, 0x00, 0x43, 0x80, 0xFB, 0x07, 0x74, 0xF7, 0x8B, 0xFB,
                    0x8A, 0x4D, 0x47, 0x90, 0xBA, 0xEA, 0xFF, 0xB0, 0x87, 0xEE, 0xBA, 0xE8, 0xFF, 0x8A, 0xC1, 0xEE,
                    0xBA, 0xEA, 0xFF, 0xEC, 0x24, 0x0F, 0x74, 0xE0, 0xE8, 0x02, 0x00, 0xEB, 0xCD, 0xBA, 0xEA, 0xFF,
                    0xB0, 0x40, 0xEE, 0xBA, 0xE8, 0xFF, 0xEC, 0xC3, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D});
    keys(m, "210:0.");
    CHECK(shown(m) == "    |    ");
    keys(m, "1"); // rolls
    std::string faces;
    for (int i = 0; i < 100; i++) {
        m.run(113);
        const char c = shown(m)[0]; // the leftmost digit, as the manual says
        if (faces.find(c) == std::string::npos) faces += c;
    }
    CHECK(faces.size() == 6);
    keys(m, "1"); // stops
    const std::string stopped = shown(m);
    m.run(50000);
    CHECK(shown(m) == stopped && stopped.substr(1) == "   |    ");
}

static void loading(const uint8_t *r) {
    Sdk86 m(r);
    TapeLoader t(m);
    CHECK(t.load(":020000020010EC\n:02000000B80046\n:0400000300100000E9\n:00000001FF\n"));
    CHECK(m.peek(0x100) == 0xB8 && t.startSegment() == 0x10 && t.start() == 0);
    CHECK(m.registerValue(Sdk86::CS) == 0x10 && m.registerValue(Sdk86::IP) == 0);
    CHECK(t.load(":0101000090" "6E\n:00000001FF\n") && m.registerValue(Sdk86::CS) == 0 && t.start() == 0x100);
    CHECK(!t.load(":0110000000EF\n:00000001FF\n")); // no RAM at 1000
    CHECK(!t.load(":0108000000F7\n:00000001FF\n"));
    m.expandedRam = true;
    CHECK(t.load(":0108000000F7\n:00000001FF\n"));
}

static void examplePrograms(const uint8_t *r) {
    CHECK(kSdk86Programs.count == 3);
    Sdk86 counter(r), dice(r), teletype(r);
    Sdk86 *const all[] = {&counter, &dice, &teletype};
    for (int i = 0; i < 3; i++) {
        CHECK(TapeLoader(*all[i]).load(kSdk86Programs.items[i].tape));
        keys(*all[i], "2.");
        CHECK(!all[i]->inMonitor());
    }
    counter.run(5000000);
    const int count = atoi(shown(counter).substr(5).c_str());
    CHECK(count > 50 && count < 200 && shown(counter).substr(0, 5) == "    |");
    counter.press(Sdk86::Intr);
    counter.run(20000);
    CHECK(counter.inMonitor());
    keys(counter, "2.");
    counter.run(500000);
    CHECK(atoi(shown(counter).substr(5).c_str()) > count);

    keys(dice, "5");
    dice.run(300001);
    keys(dice, "5");
    const std::string rolled = shown(dice);
    dice.run(100000);
    CHECK(shown(dice) == rolled && strchr("123456", rolled[1]) && strchr("123456", rolled[3]) && rolled[2] == ' ');

    teletype.run(400000);
    CHECK(shown(teletype) == "HELL|0   ");
    CHECK(printed(teletype) == "\r\nHELLO FROM THE SDK-86\r\nTYPE ON YOUR PC\r\n");
    for (char c : {'H', 'I', '\r'}) teletype.ttyIn.push(uint8_t(c));
    teletype.run(100000);
    CHECK(printed(teletype) == "HI\r\n");
}

static void serialMonitor() { // the other original ROM: GO FE00:0
    Sdk86 m(rom);
    keys(m, "2FE00:0.");
    m.run(1000000);
    CHECK(printed(m).find("SDK-86 MONITOR") != std::string::npos);
    for (char c : std::string("SW 100,1234\r")) { // it drops what is typed while it echoes
        m.ttyIn.push(uint8_t(c));
        m.run(20000);
    }
    CHECK(m.peek(0x100) == 0x34 && m.peek(0x101) == 0x12);
}

// Presses the same random keys on both monitors and compares them.
static void compareMonitors() {
    const char *seed = getenv("SDK86_SEED");
    std::mt19937 random(seed ? unsigned(atoi(seed)) : 86);
    const auto pick = [&](int n) { return int(random() % unsigned(n)); };
    const auto number = [&]() -> std::string {
        static const char *const some[] = {"100", "101", "110", "120", "130", "134", "200", "7FE", "7FF", "800",
                                           "FF00", "R0", "R3", "R8", "RC", "RD", "RF", "10", "1", "12345", "", "R"};
        std::string s = some[pick(sizeof some / sizeof *some)];
        while (pick(6) == 0) s += pick(2) ? "+" + std::to_string(pick(300)) : "-" + std::to_string(pick(20));
        return s;
    };
    // Not below 100, where the original keeps its data
    const auto address = [&]() -> std::string {
        static const char *const some[] = {"100", "101", "110", "120", "130", "200", "7FE", "7FF", "800", "FF00", "R4+100"};
        std::string offset = some[pick(sizeof some / sizeof *some)];
        if (offset != "FF00" && pick(4) == 0) offset += "+" + std::to_string(pick(300)); // FF00 would wrap around
        return pick(4) ? offset : (pick(2) ? "R8:" : std::to_string(pick(20)) + ":") + offset;
    };
    const auto end = [&]() -> std::string { return pick(12) ? "." : std::string(1, "F,-+:R"[pick(6)]); };
    const auto next = [&]() -> std::string { return pick(15) ? "," : std::string(1, "F.-+:R"[pick(6)]); };
    static const char *const starts[] = {"100", "110", "120", "130", "10:0"};
    long pressed = 0;
    int runs = 0, restarts = 0;

    for (int round = 0; round < 60; round++) {
        std::unique_ptr<Sdk86> own(new Sdk86), original(new Sdk86(rom));
        for (Sdk86 *m : {own.get(), original.get()}) {
            for (uint32_t a = 0x100; a < 0x800; a++) m->poke(a, 0xCC); // stops stray programs
            m->setStart(0, 0x100);
            load(*m, 0x100, {0xB8, 0x34, 0x12, 0x40, 0x43, 0xCC});             // MOV AX,1234; INC AX; INC BX; INT 3
            load(*m, 0x110, {0xB9, 0x05, 0x00, 0x01, 0xC8, 0xE2, 0xFC, 0xCC}); // adds up; LOOP; INT 3
            load(*m, 0x120, {0x50, 0x9C, 0x5A, 0x58, 0xCD, 0x03});             // PUSH AX; PUSHF; POP DX; POP AX; INT 3
            load(*m, 0x130, {0xF9, 0xA1, 0x00, 0x02, 0xE8, 0x01, 0x00, 0xCC, 0x46, 0xC3}); // CALL and RET
        }
        std::string history;
        for (int command = 0; command < 60; command++) {
            std::string s;
            switch (pick(12)) {
            case 0: s = "0" + address() + next(); break;
            case 1: s = "7" + address() + next(); break;
            case 2: s = std::string("1") + "012356789ABCDEF.4"[pick(16)]; break;
            case 3: s = std::string("2") + starts[pick(5)] + end(); break;
            case 4: s = std::string("2") + starts[pick(5)] + "," + address() + end(); break;
            case 5: s = std::string("3") + (pick(2) ? starts[pick(5)] : "") + ",,,,"; break;
            case 6: { // not to FF00, from where it could wrap around to its data
                std::string to = address();
                while (to.find("FF00") != std::string::npos) to = address();
                s = "6" + address() + next() + number() + next() + to + end();
                break;
            }
            case 7: s = (pick(2) ? "8" : "4") + ("FFF8+" + std::to_string(pick(8))) + next(); break;
            case 8: s = (pick(2) ? "9" : "5") + ("FFF8+" + std::to_string(pick(8))) + next() + number(); break;
            default: s = std::string(1, "0123456789ABCDEF.,-+:R"[pick(22)]); break;
            }
            if (s.size() > 1 && strchr("0179", s[0])) // more values
                for (int n = pick(3); n > 0; n--) s += number() + next();
            s += end();
            bool restart = false;
            for (char c : s) {
                history += c;
                pressed++;
                for (Sdk86 *m : {own.get(), original.get()}) {
                    m->press(keyFor(c));
                    m->run(6000);
                    for (int i = 0; i < 40 && !m->inMonitor(); i++) m->run(1000);
                }
                if (!own->inMonitor() || !original->inMonitor()) { // a program that doesn't end
                    if (own->inMonitor() != original->inMonitor()) {
                        printf("built-in %s %04X, original %s %04X, after %s\n", shown(*own).c_str(), own->registerValue(12),
                               shown(*original).c_str(), original->registerValue(12), history.c_str());
                        CHECK(own->inMonitor() == original->inMonitor());
                        return;
                    }
                    restart = true;
                    break;
                }
                // The original takes seconds to move a large block.
                for (int i = 0; i < 100 && shown(*own)[0] == '-' && shown(*original)[0] != '-'; i++) original->run(100000);
                // CS is in the ROM, which the built-in monitor lacks, GO would run its data, or it can't
                // save the registers: its own stack ends at C0, and RAM at 800.
                if (original->registerValue(Sdk86::CS) >= 0xF000 || original->registerValue(Sdk86::IP) < 0x100 ||
                    original->registerValue(Sdk86::SP) < 0xE0 || original->registerValue(Sdk86::SP) > 0x700) {
                    restart = true;
                    break;
                }
                bool same = shown(*own) == shown(*original);
                for (uint8_t r = 0; r < Sdk86::kRegisters; r++) same &= own->registerValue(r) == original->registerValue(r);
                // A stack elsewhere than below 100 would hold what the original saves.
                if (original->registerValue(Sdk86::SP) != 0x100 || original->registerValue(Sdk86::SS)) restart = true;
                else for (uint32_t a = 0x100; a < 0x800; a++) same &= own->peek(a) == original->peek(a);
                if (!same) {
                    printf("built-in %s, original %s, after %s\n", shown(*own).c_str(), shown(*original).c_str(),
                           history.c_str());
                    CHECK(same);
                    return;
                }
                // What is left of the command could run the original's data.
                if (restart || shown(*original).substr(0, 4) == "-Err") break;
            }
            runs++;
            if (restart) {
                restarts++;
                break;
            }
        }
    }
    printf("Both monitors agreed on %ld keys, %d commands, %d early restarts\n", pressed, runs, restarts);
}

int main() {
    if (const char *path = getenv("SDK86_ROM")) {
        FILE *f = fopen(path, "rb");
        haveRom = f && fread(rom, 1, sizeof rom, f) == sizeof rom;
        CHECK(haveRom);
        if (f) fclose(f);
    } else {
        puts("SDK86_ROM is not set: skipped the comparison with the original monitor");
    }
    cpu();
    for (const uint8_t *r : {(const uint8_t *)nullptr, (const uint8_t *)rom}) {
        if (r && !haveRom) break;
        const int before = failures;
        examineMemory(r);
        examineRegisters(r);
        goAndBreakpoint(r);
        singleStep(r);
        codeAddress(r);
        interrupted(r);
        portsAndMove(r);
        intelDice(r);
        loading(r);
        examplePrograms(r);
        if (failures != before) printf("with the %s monitor\n", r ? "original" : "built-in");
    }
    if (haveRom) {
        serialMonitor();
        compareMonitors();
    }
    puts(failures ? "FAILED" : "sdk86: all tests passed");
    return failures != 0;
}
