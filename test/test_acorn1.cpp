// Tests the Acorn System 1 with its built-in monitor and, if ACORN1_ROM names a
// dump, with the original; then presses random keys on both and compares them.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fstream>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "../src/acorn1.h"
#include "../src/programs.h"
#include "../src/tape.h"
#include "check.h"

using retro::Acorn1;

static std::unique_ptr<Acorn1> m;

static void run(int ms) {
    for (; ms > 0; ms -= 5) m->run(5000);
}

// The digits as text, with ? for other shapes and a point after lit ones
static std::string shown() {
    static const uint8_t font[] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F, 0x77, 0x7C, 0x58, 0x5E, 0x79, 0x71};
    float level[Acorn1::kDigits][Acorn1::kSegments];
    m->readDisplay(level);
    run(35);
    m->readDisplay(level);
    std::string s;
    for (auto &d : level) {
        uint8_t bits = 0;
        for (int i = 0; i < 8; i++) bits |= uint8_t((d[i] > 0.6f) << i);
        const void *at = memchr(font, bits & 0x7F, 16);
        s += !(bits & 0x7F) ? ' ' : at ? "0123456789ABCDEF"[static_cast<const uint8_t *>(at) - font] : '?';
        if (bits & 0x80) s += '.';
    }
    return s;
}

static std::string right() {
    const std::string s = shown();
    return s.substr(s.size() - 2);
}

// u and d are the arrows, x is RST.
static const char kNames[] = "0123456789ABCDEFMGPSLRudx";

static void press(Acorn1 &machine, char name) {
    const uint8_t key = uint8_t(strchr(kNames, name) - kNames);
    machine.keyDown(key);
    machine.run(50000);
    machine.keyUp(key);
    machine.run(100000);
}
static void keys(const char *names) {
    for (; *names; names++) press(*m, *names);
}

static void enter(uint16_t at, std::initializer_list<uint8_t> code) {
    for (uint8_t b : code) CHECK(m->poke(at++, b));
}

static const char kDots[] = " . . . . . . . .";

static void testCommands(const uint8_t *rom) {
    m.reset(new Acorn1(rom));
    run(100);
    CHECK(m->inMonitor() && shown() == kDots);
    keys("M");
    CHECK(shown() == "A.0000 .  ");
    keys("0200M");
    CHECK(shown() == "A.0200 .00");
    keys("A9u77u20u60uFEu4Cu04uFF"); // the manual's: LDA #$77; JSR RDHEXTD; JMP RESTART
    CHECK(shown() == "A.0207 .FF");
    static const uint8_t typed[] = {0xA9, 0x77, 0x20, 0x60, 0xFE, 0x4C, 0x04, 0xFF};
    for (int i = 0; i < 8; i++) CHECK(m->peek(uint16_t(0x200 + i)) == typed[i]);
    CHECK(m->codeAddress() == 0x207);
    keys("dd");
    CHECK(m->codeAddress() == 0x205);
    CHECK(shown() == "A.0205 .4C");
    keys("G0200G");
    CHECK(m->inMonitor() && right() == "77" && m->registers().pc == 0x205);
    keys("5"); // a digit brings the dots back
    CHECK(shown() == kDots);

    // The manual's breakpoint example, with the PC and flags it shows
    enter(0x200, {0x78, 0xB8, 0x18, 0xF8, 0xA2, 0xFF, 0x9A, 0xA9, 0x11, 0xA0, 0x33, 0xA2, 0x22, 0xEA,
                  0x69, 0x19, 0x20, 0x60, 0xFE, 0x4C, 0x04, 0xFF});
    keys("P020DP");
    CHECK(m->peek(0x20D) == 0 && m->peek(0x18) == 0xEA && right() == "00");
    keys("G0200G");
    CHECK(m->inMonitor() && shown() == "1122333C");
    CHECK(m->registers().pc == 0x20D && m->registers().x == 0x22 && m->registers().sp == 0xFF);
    keys("0");
    CHECK(shown() == "020D01FC" && m->codeAddress() == 0x20D);
    CHECK(m->peek(0x20D) == 0 && m->codeByte(0x20D) == 0xEA && m->codeByte(0x20E) == 0x69);
    keys("P020DP"); // takes it out again
    CHECK(m->peek(0x20D) == 0xEA);
    CHECK(m->codeByte(0x20D) == 0xEA);
    keys("R"); // goes on: 11 + 19 in decimal
    CHECK(m->inMonitor() && right() == "30");

    // Cassette
    for (int i = 0; i < 40; i++) m->poke(uint32_t(0x300 + i), uint8_t(i * 37 + 1));
    keys("S0300S");
    CHECK(m->peek(0x10) == 0x08);
    keys("0328S");
    CHECK(!strncmp(m->status(), "Storing", 7) && shown() == "        ");
    run(1600);
    CHECK(!strncmp(m->status(), "S:", 2) || !strcmp(m->status(), "Monitor"));
    for (int i = 0; i < 40; i++) m->poke(uint32_t(0x300 + i), 0);
    keys("x");
    CHECK(m->peek(0x305) == 0);
    keys("L");
    CHECK(!strncmp(m->status(), "Loading", 7));
    run(3000);
    CHECK(m->inMonitor() && shown() == kDots);
    for (int i = 0; i < 40; i++) CHECK(m->peek(uint16_t(0x300 + i)) == uint8_t(i * 37 + 1));
    CHECK(m->peek(0x328) == 0);

    m.reset(new Acorn1(rom));
    run(100);
    keys("L");
    run(2000);
    CHECK(strstr(m->status(), "empty"));
    keys("x");
    CHECK(shown() == kDots);

    // Single-bit access to the ports, and the RAM beside them
    enter(0x200, {0xA9, 0xFF, 0x8D, 0x22, 0x0E, 0x8D, 0x11, 0x0E, 0xAD, 0x01, 0x0F, 0x85, 0x30, 0x8D, 0x01, 0x0E,
                  0xAD, 0x01, 0x0E, 0x85, 0x31, 0x8D, 0x85, 0x0F, 0x4C, 0x04, 0xFF});
    keys("G0200G");
    CHECK(m->peek(0x30) == 0x80 && m->peek(0x31) == 0 && m->peek(0xE85) == 0 && m->inMonitor());
}

static void load(int program) {
    retro::TapeLoader tape(*m);
    CHECK(tape.load(retro::kAcorn1Programs.items[program].tape));
}

static void testPrograms(const uint8_t *rom) {
    m.reset(new Acorn1(rom));
    run(100);
    load(0); // Counter
    CHECK(m->codeAddress() == 0x200);
    keys("GG");
    run(10000);
    CHECK(!m->inMonitor());
    const int count = atoi(shown().c_str() + 2);
    if (count < 90 || count > 115) printf("count %d\n", count);
    CHECK(count >= 90 && count <= 115);
    for (int i = 0; i < 1000; i++) { // stays in the program, also while it calls the monitor
        m->run(777);
        CHECK(m->codeAddress() >= 0x200 && m->codeAddress() < 0x240);
    }
    keys("0");
    CHECK(atoi(shown().c_str() + 2) < 5);
    keys("x");
    CHECK(m->inMonitor());

    load(1); // Ducks: shoot them all
    keys("GG");
    for (int t = 0; t < 60000 && shown().substr(0, 6) != "      "; t += 35) {}
    int shots = 0;
    for (int i = 0; i < 4000 && m->peek(0x20); i++) {
        run(10);
        for (int d = 0; d < 8; d++)
            if (m->peek(uint16_t(0x10 + d)) == 0x63) {
                press(*m, char('0' + d));
                shots++;
                break;
            }
    }
    run(1000);
    const std::string result = shown();
    if (result != "      20") printf("ducks: %s after %d shots\n", result.c_str(), shots);
    CHECK(atoi(result.c_str() + 6) >= 18);
    keys("1");
    CHECK(m->peek(0x20) == 20);
    run(75000); // and none
    CHECK(shown() == "      00");
    keys("x");

    load(2); // Hello
    keys("GG");
    run(12000);
    CHECK(!m->inMonitor());
    keys("0");
    CHECK(m->inMonitor() && shown() == kDots);
}

static void compareMonitors(const uint8_t *rom) {
    const unsigned seed = getenv("ACORN1_SEED") ? unsigned(atoi(getenv("ACORN1_SEED"))) : 1;
    std::mt19937 random(seed);
    const auto pick = [&](int n) { return int(random() % unsigned(n)); };
    Acorn1 ours, theirs(rom);
    std::string log;
    int count = 0;
    char text[32];
    // Not the monitor's own variables, nor the stack
    const auto address = [&] { return pick(3) ? 0x210 + pick(0x1E0) : 0x30 + pick(0xC0); };
    const auto same = [&] {
        for (int a = 0; a < 0x400; a++) {
            if (a == 0x19 || a == 0x1A) continue;          // scratch
            if (a > 0x100 + ours.registers().sp - 40 && a < 0x200 && ours.inMonitor() && a < 0x1F8) continue;
            if (a >= 0x1E0 && a < 0x200) continue;          // return addresses
            if (ours.peek(uint16_t(a)) == theirs.peek(uint16_t(a))) continue;
            printf("%04X: built-in %02X, original %02X\n", a, ours.peek(uint16_t(a)), theirs.peek(uint16_t(a)));
            return false;
        }
        float a[8][8], b[8][8];
        for (Acorn1 *machine : {&ours, &theirs}) {
            machine->readDisplay(a);
            machine->run(35000);
        }
        ours.readDisplay(a);
        theirs.readDisplay(b);
        for (int d = 0; d < 8; d++)
            for (int s = 0; s < 8; s++)
                if ((a[d][s] > 0.6f) != (b[d][s] > 0.6f)) {
                    printf("digit %d differs\n", d);
                    return false;
                }
        return ours.inMonitor() == theirs.inMonitor();
    };
    const auto type = [&](const std::string &names) {
        for (char c : names) {
            log += c;
            count++;
            for (Acorn1 *machine : {&ours, &theirs}) press(*machine, c);
        }
    };
    for (int i = 0; i < 400; i++) {
        std::string s;
        const char command[] = "MGPS";
        const int at = address();
        switch (pick(12)) {
        case 0: case 1: case 2: // look and change
            snprintf(text, sizeof text, "M%04X%c", unsigned(at), "MGPSLRud"[pick(8)]);
            s = text;
            for (int n = pick(8); n >= 0; n--) s += "0123456789ABCDEFuuudd"[pick(21)];
            break;
        case 3: case 4: // breakpoints, and the arrows after them
            snprintf(text, sizeof text, "P%04X%c", unsigned(at), "MPSud"[pick(5)]);
            s = text;
            for (int n = pick(4); n > 0; n--) s += "ud"[pick(2)];
            break;
        case 5: { // a program with a break in it
            const uint8_t code[] = {0xA9, uint8_t(pick(256)), 0xA2, uint8_t(pick(256)), 0xA0, uint8_t(pick(256)),
                                    uint8_t(pick(2) ? 0xF8 : 0xD8), 0x69, uint8_t(pick(256)), 0x00,
                                    0x20, 0x60, 0xFE, 0x4C, 0x04, 0xFF};
            for (Acorn1 *machine : {&ours, &theirs})
                for (size_t b = 0; b < sizeof code; b++) machine->poke(uint32_t(0x240 + b), code[b]);
            type("xG0240G");
            CHECK(same());
            type(std::string(1, kNames[pick(16)]));
            CHECK(same());
            // Go on after the BRK, or not
            for (Acorn1 *machine : {&ours, &theirs}) machine->poke(0x249, 0xEA);
            s = pick(2) ? "R" : "x";
            break;
        }
        case 6: { // each of the display routines
            const uint8_t low[] = {0x00, 0x5E, 0x60, 0x64, 0x66, 0x6F, 0x7A, 0xA0, 0xA6};
            const uint8_t routine = low[pick(9)];
            const uint8_t code[] = {0xA9, uint8_t(pick(256)), 0xA2, uint8_t(0x20 + pick(200)), 0xA0, uint8_t(2 + pick(5)),
                                    0x20, routine, 0xFE, 0x08, 0x84, 0x20, 0x86, 0x21, 0x68, 0x29, 0x03, 0x85, 0x22,
                                    0x4C, 0x04, 0xFF};
            for (Acorn1 *machine : {&ours, &theirs})
                for (size_t b = 0; b < sizeof code; b++) machine->poke(uint32_t(0x240 + b), code[b]);
            // MHEXTD reads where X points: not from the ROM, which differs.
            if (routine == 0x5E)
                for (Acorn1 *machine : {&ours, &theirs}) {
                    machine->poke(code[3], 0x60);
                    machine->poke(uint32_t(code[3] + 1), 0x02);
                }
            s = "xG0240G";
            if (!routine) s += kNames[pick(24)]; // QUAD waits for a key
            break;
        }
        case 7: { // the cassette
            snprintf(text, sizeof text, "S%04X%c%04X%c", unsigned(at), command[pick(4)], unsigned(at + 1 + pick(8)), command[pick(4)]);
            type(text);
            for (Acorn1 *machine : {&ours, &theirs}) machine->run(600000);
            s = pick(2) ? "L" : "";
            break;
        }
        case 8: s = "x"; break;
        default: // anything, except what runs programs or takes long
            for (int n = 1 + pick(6); n > 0; n--) s += "0123456789ABCDEFPud"[pick(19)];
            s += 'x';
            break;
        }
        // Breakpoints at wild addresses would hit the monitor's own variables.
        if (s.back() == 'x' && s.size() > 1 && s.find('P') != std::string::npos) s = "x";
        type(s);
        if (s == "L")
            for (Acorn1 *machine : {&ours, &theirs}) machine->run(1500000);
        if (!same()) {
            printf("seed %u, after ...%s\n", seed, log.substr(log.size() > 60 ? log.size() - 60 : 0).c_str());
            CHECK(!"the same");
            return;
        }
    }
    printf("Both System 1 monitors agreed on %d keys\n", count);
}

int main(int argc, char **argv) {
    const bool compareOnly = argc > 1 && !strcmp(argv[1], "compare");
    std::vector<uint8_t> rom;
    if (const char *name = getenv("ACORN1_ROM")) {
        std::ifstream f(name, std::ios::binary);
        std::vector<char> data{std::istreambuf_iterator<char>(f), {}};
        CHECK(data.size() == 512);
        for (int i = 0; i < 4; i++) rom.insert(rom.end(), data.begin(), data.end());
    }
    if (!compareOnly) {
        puts("System 1 with the built-in monitor");
        testCommands(nullptr);
        testPrograms(nullptr);
    }
    if (rom.size() == Acorn1::kMonitorSize) {
        if (!compareOnly) {
            puts("System 1 with the original monitor");
            testCommands(rom.data());
            testPrograms(rom.data());
        }
        compareMonitors(rom.data());
    }
    puts(failures ? "acorn1: FAILED" : "acorn1: all tests passed");
    return failures != 0;
}
