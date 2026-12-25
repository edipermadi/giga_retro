// Host tests for the SDK-85. See test/run.sh. The programs marked as Intel's
// are printed in chapter 6 of the SDK-85 User's Manual.
#include <stdlib.h>
#include <string.h>

#include <initializer_list>
#include <string>
#include <vector>

#include "../src/programs.h"
#include "../src/sdk85.h"
#include "check.h"

using namespace retro;
using Cpu = I8085;

struct Ram final : Bus8085 {
    std::vector<uint8_t> m = std::vector<uint8_t>(0x10000);
    uint8_t read(uint16_t a) override { return m[a]; }
    void write(uint16_t a, uint8_t v) override { m[a] = v; }
    uint8_t input(uint8_t) override { return 0xFF; }
    void output(uint8_t, uint8_t) override {}
};

struct Bench { // a bare 8085 with a program at $0100
    Ram ram;
    Cpu cpu{ram};
    Bench(std::initializer_list<uint8_t> program, int steps = 0) {
        uint16_t at = cpu.pc = 0x0100;
        cpu.sp = 0x1000;
        for (uint8_t b : program) ram.m[at++] = b;
        while (steps--) cpu.step();
    }
    bool flag(uint8_t f) { return cpu.flags & f; }
};

static void load(Sdk85 &m, uint16_t at, std::initializer_list<uint8_t> bytes) {
    for (uint8_t b : bytes) CHECK(m.poke(at++, b));
}

// M = SUBST MEM, R = EXAM REG, G = GO, S = SINGLE STEP, comma = NEXT, dot = EXEC
static void keys(Sdk85 &m, const char *names) {
    for (; *names; names++) {
        const char *special = strchr(".,GMRS", *names);
        m.press(special ? uint8_t(Sdk85::Exec + (special - strchr(".,GMRS", '.'))) : uint8_t(strtol(std::string(1, *names).c_str(), nullptr, 16)));
        m.run(20000);
    }
}

// The display as text; a lit point follows its digit.
static std::string shown(const Sdk85 &m) {
    static const struct { uint8_t segments; char c; } glyphs[] = {
        {0x3F, '0'}, {0x06, '1'}, {0x5B, '2'}, {0x4F, '3'}, {0x66, '4'}, {0x6D, '5'}, {0x7D, '6'}, {0x07, '7'},
        {0x7F, '8'}, {0x6F, '9'}, {0x77, 'A'}, {0x7C, 'b'}, {0x39, 'C'}, {0x5E, 'd'}, {0x79, 'E'}, {0x71, 'F'},
        {0x67, '9'}, {0x76, 'H'}, {0x38, 'L'}, {0x73, 'P'}, {0x50, 'r'}, {0x40, '-'}, {0x00, ' '}};
    std::string s;
    for (int d = 0; d < 6; d++) {
        if (d == 4) s += '|';
        char c = '?';
        for (auto &g : glyphs)
            if (g.segments == (m.digit(d) & 0x7F)) c = g.c;
        s += c;
        if (m.digit(d) & 0x80) s += '.';
    }
    return s;
}

static std::string printed(Sdk85 &m) {
    std::string s;
    while (!m.ttyOut.empty()) s += char(m.ttyOut.pop());
    return s;
}

static void cpuInstructions() {
    Bench ani({0x3E, 0x0F, 0xE6, 0x01}, 2); // the 8085 sets AC on AND
    CHECK(ani.cpu.r[Cpu::A] == 1 && ani.flag(Cpu::AC) && !ani.flag(Cpu::CY));
    Bench daa({0x3E, 0x99, 0xC6, 0x01, 0x27}, 3);
    CHECK(daa.cpu.r[Cpu::A] == 0 && daa.flag(Cpu::CY) && daa.flag(Cpu::Z));
    Bench sui({0x3E, 0x05, 0xD6, 0x06}, 2);
    CHECK(sui.cpu.r[Cpu::A] == 0xFF && sui.flag(Cpu::CY) && sui.flag(Cpu::S) && !sui.flag(Cpu::Z));
    Bench dsub({0x21, 0x34, 0x12, 0x01, 0x34, 0x02, 0x08}, 3);
    CHECK(dsub.cpu.pair(Cpu::HL) == 0x1000 && !dsub.flag(Cpu::CY));
    Bench arhl({0x21, 0x02, 0x80, 0x10}, 2);
    CHECK(arhl.cpu.pair(Cpu::HL) == 0xC001);
    Bench shlx({0x21, 0x00, 0x03, 0x28, 0x05, 0xD9, 0xED}, 4);
    CHECK(shlx.cpu.pair(Cpu::DE) == 0x0305 && shlx.ram.m[0x305] == 0x00 && shlx.ram.m[0x306] == 0x03);
    Bench jk({0x11, 0x00, 0x00, 0x1B, 0xFD, 0x00, 0x02}, 3);
    CHECK(jk.cpu.pc == 0x0200);

    Bench t({0xCD, 0x10, 0x01, 0x03}); // CALL; then RET, INX B
    t.ram.m[0x110] = 0xC9;
    CHECK(t.cpu.step() == 18);
    CHECK(t.cpu.step() == 10);
    CHECK(t.cpu.step() == 6);
}

static void cpuInterrupts() {
    Bench b({0x3E, 0xC8, 0x30, 0xFB, 0x00, 0x76}, 2); // unmask, SOD on; EI; NOP; HLT
    CHECK(b.cpu.sod && b.cpu.mask == 0);
    b.cpu.rst75 = true;
    b.cpu.step();
    b.cpu.step(); // one more instruction runs after EI
    CHECK(b.cpu.pc == 0x0105);
    b.cpu.step();
    CHECK(b.cpu.pc == 0x3C && !b.cpu.interruptsEnabled && !b.cpu.rst75 && b.cpu.pop() == 0x0105);

    Bench h({0x76, 0x00}, 2);
    CHECK(h.cpu.halted && h.cpu.pc == 0x0101);
    h.cpu.rst75 = true; // masked
    h.cpu.step();
    CHECK(h.cpu.halted);
    h.cpu.trap = true; // can't be masked
    h.cpu.step();
    CHECK(!h.cpu.halted && h.cpu.pc == 0x24);
}

// The 8080/8085 diagnostic, if TST8080 names the file.
static void cpuDiagnostic() {
    const char *path = getenv("TST8080");
    if (!path) {
        puts("TST8080 is not set: skipped the 8080/8085 diagnostic");
        return;
    }
    Bench b({});
    FILE *f = fopen(path, "rb");
    CHECK(f && fread(&b.ram.m[0x100], 1, 0x8000, f) > 0);
    if (!f) return;
    fclose(f);
    b.ram.m[5] = 0xC9; // CP/M's entry point
    std::string out;
    for (long i = 0; i < 10000000 && b.cpu.pc != 0; i++) {
        if (b.cpu.pc == 5 && b.cpu.r[Cpu::C] == 2) out += char(b.cpu.r[Cpu::E]);
        if (b.cpu.pc == 5 && b.cpu.r[Cpu::C] == 9)
            for (uint16_t a = b.cpu.pair(Cpu::DE); b.ram.m[a] != '$'; a++) out += char(b.ram.m[a]);
        b.cpu.step();
    }
    CHECK(out.find("CPU IS OPERATIONAL") != std::string::npos);
    printf("TST8080:%s\n", out.c_str());
}

static void displayWiring() {
    Sdk85 m;
    // Section 5-4 of the manual: writing 99 shows a 4.
    load(m, 0x2000, {0x3E, 0x90, 0x32, 0x00, 0x19, 0x3E, 0x99, 0x32, 0x00, 0x18, 0x76});
    keys(m, "G.");
    CHECK(m.digit(0) == 0x66);
}

static void monitorCommands() {
    Sdk85 m;
    CHECK(shown(m) == "- 80|85");
    keys(m, "M20");
    CHECK(shown(m) == "0020.|  ");
    keys(m, "00,3E,");
    CHECK(shown(m).substr(0, 5) == "2001|");
    keys(m, "47,CF");
    CHECK(shown(m) == "2002|CF.");
    keys(m, ".");
    CHECK(shown(m) == "-   |  ");
    CHECK(m.peek(0x2000) == 0x3E && m.peek(0x2001) == 0x47 && m.peek(0x2002) == 0xCF);
    keys(m, "G");
    CHECK(shown(m) == "2000.|3E");
    keys(m, "2000.");
    CHECK(shown(m) == "- 80|85" && m.inMonitor()); // RST 1 signs on again
    CHECK(!strcmp(m.message(), "RST 1 at $2002"));
    keys(m, "RA");
    CHECK(shown(m) == "   A|47.");
    keys(m, "00.RA");
    CHECK(shown(m) == "   A|00.");
}

static void examineOrder() {
    Sdk85 m;
    keys(m, "RA");
    const char *const names[] = {"   A", "   b", "   C", "   d", "   E", "   F", "   1", // I looks like 1
                                 "   H", "   L", " 5PH", " 5PL", " PCH", " PCL"};
    for (const char *name : names) {
        CHECK(shown(m).substr(0, 4) == name);
        keys(m, ",");
    }
    CHECK(shown(m) == "-   |  ");
    keys(m, "R420,C2."); // SPH, then SPL
    CHECK(m.registers().sp == 0x20C2);
}

static void errors() {
    Sdk85 m;
    for (const char *wrong : {"5", "M,", "M1000,5,", "R1", "G2000,", "SG"}) {
        m.reset();
        keys(m, wrong);
        CHECK(shown(m) == "-Err|  ");
    }
}

static void singleStep() {
    Sdk85 m;
    load(m, 0x2000, {0x3C, 0xCD, 0x6E, 0x03, 0xFB, 0x76, 0x3C}); // INR A; CALL UPDDT; EI; HLT; INR A
    keys(m, "S2000,");
    CHECK(shown(m) == "2001.|Cd" && m.registers().a == 1);
    keys(m, ","); // the ROM routine is one step
    CHECK(shown(m) == "2004.|Fb" && m.inMonitor());
    keys(m, ",,");
    CHECK(m.registers().pc == 0x2006 && (m.peek(0x20F1) & 8)); // EI is remembered
    keys(m, ",.");
    CHECK(m.registers().pc == 0x2007 && shown(m) == "-   |  ");
}

static void codeAddress() {
    Sdk85 m;
    load(m, 0x2000, {0x3E, 0x05, 0xCD, 0xF1, 0x05, 0xC3, 0x02, 0x20}); // MVI A,5; CALL DELAY; JMP 2002
    CHECK(m.codeAddress() == 0x2000);
    keys(m, "M2001");
    CHECK(m.codeAddress() == 0x2001);
    keys(m, ",");
    CHECK(m.codeAddress() == 0x2001);
    keys(m, ",");
    CHECK(m.codeAddress() == 0x2002);
    keys(m, ".S2000,");
    CHECK(m.codeAddress() == 0x2002);
    keys(m, ".G.");
    for (int i = 0; i < 1000; i++) { // in the program, also during DELAY
        m.run(777);
        CHECK(!m.inMonitor() && m.codeAddress() >= 0x2002 && m.codeAddress() < 0x2008);
    }
    CHECK(!Sdk85::hasCode(0x05F1) && Sdk85::hasCode(0x0384) && Sdk85::hasCode(0x2000));
}

static void resetKeepsRam() {
    Sdk85 m;
    load(m, 0x2000, {0xC3, 0x00, 0x20});
    keys(m, "G.");
    CHECK(!m.inMonitor() && shown(m) == "E   |  ");
    m.press(Sdk85::Reset);
    CHECK(m.inMonitor() && m.peek(0x2000) == 0xC3 && shown(m) == "- 80|85");
}

static void intelReadKeyboard() {
    Sdk85 m;
    load(m, 0x2000, {0x31, 0xC8, 0x20, 0x3E, 0x08, 0x30, 0xFB, 0xCD, 0xE7, 0x02, 0xCF});
    keys(m, "G2000.");
    m.run(100000);
    CHECK(!m.inMonitor());
    keys(m, "7");
    CHECK(m.inMonitor() && m.registers().a == 7);
}

static void intelKeyEcho() {
    Sdk85 m;
    load(m, 0x2000, {0x31, 0xC8, 0x20, 0x3E, 0x08, 0x30, 0xFB, 0xCD, 0xE7, 0x02, 0xCD, 0x6E, 0x03, 0xC3, 0x06, 0x20});
    keys(m, "G2000.A");
    CHECK(shown(m) == "E   |0A" || shown(m) == "E   |0A.");
    keys(m, ",");
    CHECK(shown(m).substr(5, 2) == "11");
}

static void intelCountdown() {
    Sdk85 m;
    // The listing's last three lines are the VECT INTR routine at 20D4.
    load(m, 0x2000, {0x31, 0x80, 0x20, 0x3E, 0x08, 0x30, 0xFB, 0x78, 0x3C, 0x27, 0x47, 0xC5,
                     0xCD, 0x6E, 0x03, 0x16, 0x18, 0xCD, 0xF1, 0x05, 0xC1, 0xC3, 0x06, 0x20});
    load(m, 0x20D4, {0xFB, 0x76, 0xC9});
    keys(m, "G2000.");
    const std::string first = shown(m);
    m.run(200000);
    CHECK(shown(m) != first); // counts
    m.press(Sdk85::VectIntr);
    m.run(200000);
    const std::string stopped = shown(m);
    m.run(500000);
    CHECK(shown(m) == stopped && m.halted());
    keys(m, "0"); // resumes
    m.run(200000);
    CHECK(shown(m) != stopped && !m.inMonitor());
}

static void intelFlashHelp() {
    Sdk85 m;
    load(m, 0x2000, {0x10, 0x0E, 0x11, 0x12, 0x15, 0x15, 0x15, 0x15});
    load(m, 0x2010, {0x31, 0xC8, 0x20, 0x3E, 0x01, 0x06, 0x00, 0x21, 0x04, 0x20, 0xCD, 0xB7, 0x02,
                     0x3E, 0x00, 0x06, 0x00, 0x21, 0x00, 0x20, 0xCD, 0xB7, 0x02, 0x11, 0xFF, 0xFF, 0xCD, 0xF1, 0x05,
                     0x3E, 0x00, 0x06, 0x00, 0x21, 0x04, 0x20, 0xCD, 0xB7, 0x02, 0x11, 0xFF, 0xFF, 0xCD, 0xF1, 0x05,
                     0xC3, 0x1D, 0x20});
    keys(m, "G2010.");
    int help = 0, dark = 0;
    for (int i = 0; i < 200; i++) { // each lasts 65535 x 24 T-states, 0.51 s
        m.run(20000);
        help += shown(m) == "HELP|  ";
        dark += shown(m) == "    |  ";
    }
    CHECK(help + dark == 200 && help > 80 && dark > 80);
}

static void timer() {
    I8155 t;
    t.write(4, 100);
    t.write(5, 0x40); // square wave, reloading
    t.write(0, 0xC0);
    CHECK(!t.tick(60) && t.tick(60));
    CHECK(t.read(0) == 0x40 && t.read(0) == 0); // reading clears it
    CHECK(!t.tick(70) && t.tick(20));
    t.write(0, 0x40);
    CHECK(!t.tick(1000));

    Sdk85 m; // its output is wired to TRAP
    load(m, 0x2000, {0x3E, 0x04, 0xD3, 0x25, 0x3E, 0xC0, 0xD3, 0x20, 0xC3, 0x08, 0x20});
    keys(m, "G.");
    CHECK(m.inMonitor() && strstr(m.message(), "TRAP") && shown(m) == "2008.|C3");
}

static void memoryMap() {
    Sdk85 m;
    CHECK(m.poke(0x20FF, 1) && !m.poke(0x1000, 1) && !m.poke(0x2800, 1) && !m.poke(0x0100, 1));
    CHECK(m.poke(0x2150, 0x55) && m.peek(0x2050) == 0x55); // repeats
    m.expandedRam = true;
    CHECK(m.poke(0x2800, 7) && m.peek(0x2800) == 7 && m.peek(0x2000) != 7);
}

static void unknownRomRoutine() {
    Sdk85 m;
    load(m, 0x2000, {0xCD, 0x00, 0x01});
    keys(m, "G.");
    CHECK(m.inMonitor() && strstr(m.message(), "$0100"));
}

static void hexFiles() {
    Sdk85 m;
    TapeLoader t(m);
    CHECK(t.load(":0220100076C98F\n:0400000300002010C9\n:00000001FF\n"));
    CHECK(m.peek(0x2010) == 0x76 && t.start() == 0x2010 && m.registers().pc == 0x2010);
    CHECK(!t.load(":0110000000EF\n:00000001FF\n")); // no RAM at $1000
}

static void examplePrograms() {
    CHECK(kSdk85Programs.count == 5);
    Sdk85 m[5];
    for (int i = 0; i < 5; i++) {
        CHECK(TapeLoader(m[i]).load(kSdk85Programs.items[i].tape));
        keys(m[i], "G.");
        CHECK(!m[i].inMonitor() && !*m[i].message());
    }
    // Counter: 20 a second, with a pause
    m[0].run(5000000);
    CHECK(shown(m[0]) >= "0095|" && shown(m[0]) <= "0110|~");
    m[0].press(Sdk85::VectIntr);
    m[0].run(100000);
    const std::string paused = shown(m[0]);
    m[0].run(500000);
    CHECK(shown(m[0]) == paused && m[0].halted());
    keys(m[0], "1");
    m[0].run(500000);
    CHECK(shown(m[0]) != paused);
    // HELP
    CHECK(shown(m[1]) == "HELP|  ");
    m[1].run(400000);
    CHECK(shown(m[1]) == "    |  ");
    // Key codes
    CHECK(shown(m[2]) == "0000|  ");
    keys(m[2], "A,");
    CHECK(shown(m[2]) == "0002|11");
    // Spinner: one segment, the same on every digit, through all six
    int seen = 0, sod = 0;
    for (int i = 0; i < 200; i++) {
        m[3].run(7000);
        const int s = m[3].digit(0);
        CHECK(s && !(s & (s - 1)));
        if (m[3].digit(5) == s) seen |= s;
        sod += m[3].sod();
    }
    CHECK(seen == 0x3F && sod > 10 && sod < 60);
    // Teletype
    m[4].run(100000);
    CHECK(printed(m[4]) == "\r\nHELLO FROM THE SDK-85\r\nTYPE ON YOUR PC\r\n");
    for (char c : {'H', 'I', '\r'}) m[4].ttyIn.push(uint8_t(c));
    m[4].run(50000);
    CHECK(printed(m[4]) == "HI\r\n");
}

int main() {
    cpuInstructions();
    cpuInterrupts();
    cpuDiagnostic();
    displayWiring();
    monitorCommands();
    examineOrder();
    errors();
    singleStep();
    codeAddress();
    resetKeepsRam();
    intelReadKeyboard();
    intelKeyEcho();
    intelCountdown();
    intelFlashHelp();
    timer();
    memoryMap();
    unknownRomRoutine();
    hexFiles();
    examplePrograms();
    puts(failures ? "FAILED" : "sdk85: all tests passed");
    return failures != 0;
}
