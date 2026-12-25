// Host tests for the KIM-1. See test/run.sh.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <initializer_list>
#include <string>
#include <vector>

#include "check.h"
#include "../src/disassembler.h"
#include "../src/kim1.h"
#include "../src/programs.h"
#include "../src/tape.h"

using namespace retro;

struct Ram final : Bus {
    std::vector<uint8_t> m = std::vector<uint8_t>(0x10000);
    uint8_t read(uint16_t a) override { return m[a]; }
    void write(uint16_t a, uint8_t v) override { m[a] = v; }
};

struct Machine : Kim1 {
    using Kim1::Kim1;
    void load(uint16_t at, std::initializer_list<uint8_t> bytes) {
        for (uint8_t b : bytes) CHECK(poke(at++, b));
    }
    void press(uint8_t key) {
        keyDown(key);
        keyUp(key);
        run(100000);
    }
    void go(uint16_t at) {
        setPoint(at);
        press(Go);
    }
    std::string printed() {
        std::string s;
        while (!ttyOut.empty()) s += char(ttyOut.pop());
        return s;
    }
    // The segments lit at half brightness or more.
    std::vector<int> lit() {
        float f[kDigits][kSegments];
        readDisplay(f);
        std::vector<int> v;
        for (auto &d : f) {
            int bits = 0;
            for (int s = 0; s < kSegments; s++) bits |= (d[s] >= 0.5f) << s;
            v.push_back(bits);
        }
        return v;
    }
};

static void cpuArithmetic() {
    struct { uint8_t setup, carry, a, op, v, result; int flagsSet, flagsClear; } cases[] = {
        {0xF8, 0x18, 0x58, 0x69, 0x46, 0x04, Mos6502::C, 0},             // SED CLC ADC
        {0xF8, 0x38, 0x40, 0xE9, 0x13, 0x27, Mos6502::C, 0},             // SED SEC SBC
        {0xF8, 0x38, 0x12, 0xE9, 0x21, 0x91, 0, Mos6502::C},             // with a borrow
        {0xD8, 0x18, 0x7F, 0x69, 0x01, 0x80, Mos6502::V | Mos6502::N, 0},
    };
    for (auto &c : cases) {
        Ram ram;
        Mos6502 cpu(ram);
        const uint8_t prog[] = {c.setup, c.carry, 0xA9, c.a, c.op, c.v};
        memcpy(&ram.m[0x200], prog, sizeof prog);
        cpu.pc = 0x200;
        for (int i = 0; i < 4; i++) cpu.step();
        CHECK(cpu.a == c.result);
        CHECK((cpu.p & c.flagsSet) == c.flagsSet && !(cpu.p & c.flagsClear));
        CHECK(cpu.cycles == 8);
    }
}

// Klaus Dormann's functional test, if M6502_TEST names its 64K image.
static void cpuFunctionalTest() {
    const char *path = getenv("M6502_TEST");
    if (!path) {
        puts("M6502_TEST is not set: skipped the 6502 functional test");
        return;
    }
    Ram ram;
    FILE *f = fopen(path, "rb");
    CHECK(f && fread(ram.m.data(), 1, 0x10000, f) == 0x10000);
    if (!f) return;
    fclose(f);
    Mos6502 cpu(ram);
    cpu.pc = 0x0400;
    uint16_t pc;
    do {
        pc = cpu.pc;
        cpu.step();
    } while (cpu.pc != pc); // every outcome is a jump to itself
    printf("6502 functional test ended at $%04X\n", pc);
    CHECK(pc == 0x3469);
}

static void timer() {
    Riot6530 r;
    r.write(0x05, 3); // divide by 8
    r.tick(8);
    CHECK(r.read(0x06, 0, 0) == 2);
    r.tick(24);
    CHECK(r.read(0x07, 0, 0) == 0x80);
    CHECK(r.read(0x06, 0, 0) == 0xFF);
    CHECK(r.read(0x07, 0, 0) == 0);
}

static void timerInterrupt() {
    Machine k;
    // The handler at $0300 counts in $10 and acknowledges the timer.
    k.load(0x17FE, {0x00, 0x03});
    k.load(0x0300, {0xE6, 0x10, 0xAD, 0x06, 0x17, 0x40});         // INC $10; LDA $1706; RTI
    k.load(0x0200, {0x58, 0xA9, 10, 0x8D, 0x0F, 0x17, 0x4C, 0x06, 0x02}); // CLI; start /1024 with IRQ
    k.go(0x0200);
    CHECK(k.peek(0x10) == 1);
}

static void keypadEntry() {
    Machine k;
    k.run(1000);
    CHECK(k.inMonitor());
    for (uint8_t key : {+Kim1::AD, 0, 3, 0, 0, +Kim1::DA, 0xA, 9, +Kim1::Plus, 4, 2}) k.press(key);
    CHECK(k.peek(0x0300) == 0xA9 && k.peek(0x0301) == 0x42);
    CHECK(k.point() == 0x0301);
    CHECK((k.lit() == std::vector<int>{0x3F, 0x4F, 0x3F, 0x06, 0x66, 0x5B}));
}

static void goRunsUntilBrk() {
    Machine k;
    k.load(0x0200, {0xA9, 0x42, 0x85, 0x10, 0x00}); // LDA #$42; STA $10; BRK
    k.go(0x0200);
    CHECK(k.inMonitor());
    CHECK(k.peek(0x10) == 0x42);
    CHECK(k.registers().a == 0x42 && k.registers().sp == 0xFF);
    CHECK(k.point() == 0x0206); // BRK pushes its address + 2
}

static void stopAndReset() {
    Machine k;
    k.load(0x0200, {0x4C, 0x00, 0x02}); // JMP $0200
    k.go(0x0200);
    CHECK(!k.inMonitor());
    k.stop();
    k.run(1000);
    CHECK(k.inMonitor() && k.point() == 0x0200);
    k.press(Kim1::Go); // resumes
    CHECK(!k.inMonitor());
    k.reset();
    k.run(1000);
    CHECK(k.inMonitor());
    // ST in the monitor does nothing.
    k.stop();
    k.run(1000);
    k.go(0x0200);
    CHECK(!k.inMonitor());
}

static void singleStep() {
    Machine k;
    k.load(0x0200, {0xE8, 0x20, 0x63, 0x1F, 0xE8}); // INX; JSR INCPT; INX
    k.sst = true;
    k.go(0x0200);
    CHECK(k.point() == 0x0201);
    k.press(Kim1::Go);
    CHECK(k.point() == 0x1F63); // stops at the routine's entry
    k.press(Kim1::Go);          // the ROM runs at full speed
    CHECK(k.point() == 0x0205);
    CHECK(k.registers().x == 2);
}

static std::string disassembled(std::initializer_list<uint8_t> code, int length) {
    static const retro::Symbol symbols[] = {{0x00FA, "POINTL"}, {0x1F1F, "SCANDS"}};
    uint8_t bytes[4] = {};
    std::copy(code.begin(), code.end(), bytes);
    char text[retro::kCodeText];
    CHECK(retro::disassemble6502(0x0200, bytes, symbols, 2, text) == length);
    return text;
}

static void disassembler() {
    CHECK(disassembled({0xEA}, 1) == "NOP");
    CHECK(disassembled({0x0A}, 1) == "ASL A");
    CHECK(disassembled({0xA9, 0x42}, 2) == "LDA #$42");
    CHECK(disassembled({0xA5, 0x10}, 2) == "LDA $10");
    CHECK(disassembled({0xB5, 0x10}, 2) == "LDA $10,X");
    CHECK(disassembled({0xB6, 0x10}, 2) == "LDX $10,Y");
    CHECK(disassembled({0xA1, 0x10}, 2) == "LDA ($10,X)");
    CHECK(disassembled({0xB1, 0x10}, 2) == "LDA ($10),Y");
    CHECK(disassembled({0xAD, 0x34, 0x12}, 3) == "LDA $1234");
    CHECK(disassembled({0xBD, 0x34, 0x12}, 3) == "LDA $1234,X");
    CHECK(disassembled({0xB9, 0x34, 0x12}, 3) == "LDA $1234,Y");
    CHECK(disassembled({0x6C, 0x34, 0x12}, 3) == "JMP ($1234)");
    CHECK(disassembled({0xD0, 0xFE}, 2) == "BNE $0200");
    CHECK(disassembled({0xD0, 0x7F}, 2) == "BNE $0281");
    CHECK(disassembled({0x02}, 1) == ".BYTE $02");
    CHECK(disassembled({0x20, 0x1F, 0x1F}, 3) == "JSR SCANDS");
    CHECK(disassembled({0x85, 0xFA}, 2) == "STA POINTL");
    CHECK(disassembled({0xB1, 0xFA}, 2) == "LDA ($FA),Y"); // the name doesn't fit
}

static uint8_t windowMemory[0x10000];
static void codeWindow() {
    static const uint8_t code[] = {0xA9, 0x42, 0x20, 0x1F, 0x1F, 0xE8, 0xD0, 0xFA, 0x4C, 0x00, 0x02};
    memcpy(&windowMemory[0x0200], code, sizeof code);
    retro::CodeWindow w(retro::disassemble6502, [](uint16_t a) { return windowMemory[a]; }, nullptr, 0);
    w.follow(0x0200, true);
    CHECK(w.current() == 0 && !strcmp(w.line(0), "0200 A9 42    LDA #$42"));
    CHECK(!strcmp(w.line(1), "0202 20 1F 1F JSR $1F1F") && !strcmp(w.line(3), "0206 D0 FA    BNE $0202"));
    w.follow(0x0206, true); // still in the window
    CHECK(w.current() == 3 && !strncmp(w.line(0), "0200", 4));
    w.follow(0x0208, true); // scrolls by one, to show what comes next
    CHECK(w.current() == 3 && !strncmp(w.line(0), "0202", 4));
    w.follow(0x0207, false); // an operand
    CHECK(w.current() == 2);
    w.follow(0x0203, true); // code that overlaps other code
    CHECK(w.current() == 0 && !strncmp(w.line(0), "0203", 4));
    // Wherever it goes, it finds the address and shows an instruction after it.
    for (int i = 0; i < 0x10000; i++) windowMemory[i] = uint8_t(rand());
    for (int i = 0; i < 100000; i++) {
        const bool exact = rand() & 1;
        const uint16_t at = uint16_t(i % 3 ? i : rand());
        w.follow(at, exact);
        CHECK(w.current() >= 0 && w.current() < retro::CodeWindow::kLines - 1);
        const int start = int(strtol(w.line(w.current()), nullptr, 16));
        CHECK(exact ? start == at : uint16_t(at - start) < 3);
    }
}

static void jam() {
    Machine k;
    k.load(0x0200, {0x02});
    k.go(0x0200);
    CHECK(strstr(k.message(), "jammed at $0200"));
    k.reset();
    k.run(1000);
    CHECK(!*k.message() && k.inMonitor());
}

static void unknownRomRoutine() {
    Machine k;
    k.load(0x0200, {0x4C, 0x00, 0x18}); // JMP $1800, the tape dump
    k.go(0x0200);
    CHECK(k.inMonitor());
    CHECK(strstr(k.message(), "$1800"));
}

static void portDrivenDisplay() {
    Machine k;
    k.load(0x0200, {0xA9, 0x7F, 0x8D, 0x41, 0x17, 0xA9, 0x06, 0x8D, 0x40, 0x17, // segments b and c
                    0xA9, 0x09, 0x8D, 0x42, 0x17, 0x4C, 0x0F, 0x02});           // on the first digit
    k.go(0x0200);
    k.lit();
    k.run(16000);
    CHECK((k.lit() == std::vector<int>{0x06, 0, 0, 0, 0, 0}));
    k.reset();
    k.run(1000);
    k.lit();
    CHECK(k.lit()[0] == 0x3F); // back to the monitor's display
}

// Programs often scan with CONVD themselves.
static void convd() {
    Machine k;
    k.load(0x0200, {0xA9, 0x7F, 0x8D, 0x41, 0x17,       // PADD = outputs
                    0xA2, 0x09, 0xA0, 0x05,             // LDX #9; LDY #5
                    0x98, 0x20, 0x48, 0x1F, 0x88,       // TYA; JSR CONVD; DEY
                    0x10, 0xF9, 0x4C, 0x05, 0x02});     // BPL; JMP $0205
    k.go(0x0200);
    k.lit();
    k.run(50000);
    CHECK((k.lit() == std::vector<int>{0x6D, 0x66, 0x4F, 0x5B, 0x06, 0x3F}));
}

// Reads the keypad the way the ROM does, through the ports.
static void keypadMatrix() {
    Machine k;
    for (uint8_t key = 0; key < Kim1::kKeys; key++) {
        const uint8_t select = key / 7 * 2 + 1;
        k.load(0x0200, {0xA9, 0x00, 0x8D, 0x41, 0x17, 0xA9, select, 0x8D, 0x42, 0x17, // PADD = 0; select the row
                        0xAD, 0x40, 0x17, 0x85, 0x10, 0x4C, 0x0A, 0x02});             // LDA SAD; STA $10; loop
        k.reset();
        k.run(1000);
        k.go(0x0200);
        CHECK(k.peek(0x10) == 0xFF);
        k.keyDown(key);
        k.run(1000);
        CHECK(k.peek(0x10) == uint8_t(~(0x40 >> key % 7)));
        k.keyUp(key);
        k.run(100000);
        CHECK(k.peek(0x10) == 0xFF);
    }
}

static void memoryMap() {
    Machine k;
    CHECK(k.poke(0x03FF, 1) && !k.poke(0x0400, 1) && !k.poke(0x1C00, 1));
    CHECK(k.poke(0x2010, 0x55) && k.peek(0x10) == 0x55); // repeats every 8K
    k.expandedRam = true;
    CHECK(k.poke(0x0400, 1) && k.poke(0x13FF, 1) && !k.poke(0x1400, 1));
}

static void tapes() {
    Machine k;
    TapeLoader t(k);
    CHECK(t.line(";0302001020300065") == TapeLoader::Stored); // 3+2+0+10+20+30
    CHECK(k.peek(0x0202) == 0x30 && k.point() == 0x0200);
    CHECK(t.line(";0000010001") == TapeLoader::Finished);
    CHECK(t.bytes() == 3 && t.start() == 0x0200 && !t.error());
    CHECK(t.line(";0302001020300066") == TapeLoader::Failed);
    CHECK(t.line(";0302001020") == TapeLoader::Failed);
    CHECK(t.line(";") == TapeLoader::Failed);
    CHECK(t.line(";0000010001") == TapeLoader::Failed); // the tape as a whole
    CHECK(t.line("hello") == TapeLoader::Ignored);

    CHECK(t.load(":020300001122C8\r\n:00000001FF\r\n"));
    CHECK(k.peek(0x0301) == 0x22 && k.point() == 0x0300);
    CHECK(!t.load(":020300001122C9\n:00000001FF\n"));
    CHECK(!t.load(":020400001122C7\n:00000001FF\n") && t.error()); // no RAM at $0400
    CHECK(!t.load(""));

    // Loading takes over from a running program.
    k.load(0x0200, {0x4C, 0x00, 0x02});
    k.go(0x0200);
    CHECK(!k.inMonitor());
    CHECK(t.load(":020300001122C8\n:00000001FF\n"));
    k.run(1000);
    CHECK(k.inMonitor() && k.point() == 0x0300);
}

static void waitingForTeletypeCanBeStopped() {
    Machine k;
    k.load(0x0200, {0x20, 0x5A, 0x1E, 0x00}); // JSR GETCH; BRK
    k.go(0x0200);
    CHECK(!k.inMonitor());
    k.stop();
    k.run(2000);
    CHECK(k.inMonitor());
}

static void examplePrograms() {
    CHECK(kKim1Programs.count == 4);
    Machine k[4];
    for (int i = 0; i < 4; i++) {
        CHECK(TapeLoader(k[i]).load(kKim1Programs.items[i].tape));
        k[i].press(Kim1::Go);
        CHECK(!k[i].inMonitor() && !*k[i].message());
    }
    // Counter: about 15 a second
    k[0].run(2000000);
    CHECK(k[0].peek(Kim1::INH) >= 0x25 && k[0].peek(Kim1::INH) <= 0x40);
    k[0].lit();
    k[0].run(20000);
    CHECK(k[0].lit()[0] == 0x3F);
    // Hello: dark at first, then the H comes in from the right
    CHECK((k[1].lit() == std::vector<int>{0, 0, 0, 0, 0, 0}));
    k[1].run(200000);
    k[1].lit();
    k[1].run(30000);
    CHECK((k[1].lit() == std::vector<int>{0, 0, 0, 0, 0, 0x76}));
    // Dice: rolls only while a key is down, and only valid throws
    k[2].run(100000);
    const int before = k[2].peek(Kim1::INH);
    k[2].run(100000);
    CHECK(k[2].peek(Kim1::INH) == before);
    k[2].keyDown(5);
    bool seen[256] = {};
    for (int i = 0; i < 400; i++) {
        k[2].run(1000);
        const int v = k[2].peek(Kim1::INH);
        if ((v & 15) != 7 && v != 0x71) seen[v] = true;
    }
    int throws = 0;
    for (int v = 0; v < 256; v++) {
        if (!seen[v]) continue;
        CHECK(v >> 4 >= 1 && v >> 4 <= 6 && (v & 15) >= 1 && (v & 15) <= 6);
        throws++;
    }
    CHECK(throws == 36);
    // Teletype
    CHECK(k[3].printed() == "\r\nHELLO FROM THE KIM-1\r\nTYPE ON YOUR PC\r\n");
    for (char c : {'H', 'I', '\r'}) k[3].ttyIn.push(c);
    k[3].run(10000);
    CHECK(k[3].printed() == "HI\r\r\n");
}

static void keepsTime() {
    // Uneven slices must not add up to extra cycles.
    Machine a, b;
    for (Machine *m : {&a, &b}) {
        CHECK(TapeLoader(*m).load(kKim1Programs.items[0].tape));
        m->press(Kim1::Go);
    }
    a.run(5000000);
    for (int i = 0; i < 50000; i++) b.run(100);
    CHECK(a.peek(Kim1::INH) == b.peek(Kim1::INH) && a.peek(Kim1::POINTL) == b.peek(Kim1::POINTL));
}

int main() {
    cpuArithmetic();
    cpuFunctionalTest();
    timer();
    timerInterrupt();
    keypadEntry();
    goRunsUntilBrk();
    stopAndReset();
    singleStep();
    disassembler();
    codeWindow();
    jam();
    unknownRomRoutine();
    portDrivenDisplay();
    convd();
    keypadMatrix();
    memoryMap();
    tapes();
    waitingForTeletypeCanBeStopped();
    examplePrograms();
    keepsTime();
    puts(failures ? "FAILED" : "kim1: all tests passed");
    return failures != 0;
}
