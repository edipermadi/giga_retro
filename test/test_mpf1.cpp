// Tests the MPF-1. With MPF1_ROM set to a dump of its monitor (2K or 4K), runs
// everything on that too, and presses the same random keys on the original and
// the built-in monitor to compare their memory. MPF1_SEED picks other keys.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <memory>
#include <random>
#include <string>
#include <vector>

#include "../src/mpf1.h"
#include "../src/programs.h"
#include "../src/tape.h"
#include "check.h"

using retro::Mpf1;

namespace {

uint8_t rom[Mpf1::kRomSize];
const uint8_t *monitorRom = nullptr; // for the machines that the tests make

struct Machine {
    std::unique_ptr<Mpf1> owner{new Mpf1(monitorRom)};
    Mpf1 &m = *owner;
    retro::TapeLoader loader{m};

    Machine() { m.reset(); }

    void run(int ms) {
        for (int i = 0; i < ms; i++) m.run(1000);
    }
    void tap(uint8_t key) {
        m.keyDown(key);
        run(70);
        m.keyUp(key);
        run(130);
    }
    // Digits, + and -, and small letters for the others
    void keys(const char *names) {
        static const char codes[] = "0123456789ABCDEF+-gsdbixpacrmlwtuynz";
        for (; *names; names++)
            if (const char *at = strchr(codes, *names)) tap(uint8_t(at - codes));
    }
    // The display as text, with a point after the digits that have one
    std::string display() {
        float level[Mpf1::kDigits][Mpf1::kSegments];
        m.readDisplay(level);
        run(100);
        m.readDisplay(level);
        std::string s;
        for (auto &digit : level) {
            int lit = 0;
            for (int i = 0; i < 7; i++) lit |= (digit[i] > 0.5f) << i;
            static const uint8_t patterns[] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F, 0x77, 0x7C,
                                               0x39, 0x5E, 0x79, 0x71, 0x00, 0x40, 0x73, 0x50, 0x1C, 0x6E, 0x3D, 0x76, 0x38};
            const void *at = memchr(patterns, lit, sizeof patterns);
            s += at ? "0123456789AbCdEF -PruyGHL"[static_cast<const uint8_t *>(at) - patterns] : '?';
            if (digit[7] > 0.5f) s += '.';
        }
        return s;
    }
    bool shows(const char *expected) {
        const std::string s = display();
        if (s == expected) return true;
        printf("shows \"%s\" instead of \"%s\"\n", s.c_str(), expected);
        return false;
    }
    void store(uint16_t at, std::initializer_list<int> bytes) {
        for (int b : bytes) m.poke(at++, uint8_t(b));
    }
    uint16_t word(uint16_t a) { return uint16_t(m.peek(a) | m.peek(a + 1u) << 8); }
};

void testMemory() {
    Machine t;
    CHECK(t.shows("uPF--1"));
    t.keys("0"); // refused: the display stays dark until the key is up
    CHECK(t.shows("uPF--1"));
    t.keys("a1800d3E+05+");
    CHECK(t.m.peek(0x1800) == 0x3E && t.m.peek(0x1801) == 0x05);
    CHECK(t.shows("18020.0."));
    t.keys("-");
    CHECK(t.shows("18010.5."));
    t.keys("a1");
    CHECK(t.shows(monitorRom ? "0.0.0.1.00" : "0.0.0.1.FF"));
    t.keys("a1800i"); // INS leaves room after the byte
    CHECK(t.shows("18010.0.") && t.m.peek(0x1802) == 5 && t.m.peek(0x1800) == 0x3E);
    t.keys("x");
    CHECK(t.shows("18010.5."));
    t.keys("a1800m1800+1801+1900g");
    CHECK(t.m.peek(0x1900) == 0x3E && t.m.peek(0x1901) == 5 && t.shows("19003.E."));
    t.keys("a1800m+");
    CHECK(t.shows("1.8.0.1.-E") && t.m.peek(0x1FE3) == 1);
    t.keys("0+0g");
    CHECK(t.shows("-Err  "));
    t.keys("a1810l+1800g"); // a jump from 1810 to 1800
    CHECK(t.m.peek(0x1811) == 0xEE && t.shows("1811E.E."));
    t.keys("l1810+1900g");
    CHECK(t.shows("-Err  "));
}

void testPrograms() {
    Machine t;
    // LD A,5; ADD A,4; LD (1830H),A; RST 30H
    t.store(0x1800, {0x3E, 5, 0xC6, 4, 0x32, 0x30, 0x18, 0xF7, 0});
    t.keys("pg");
    CHECK(t.m.peek(0x1830) == 9 && t.shows("18080.0."));
    t.keys("r0");
    CHECK(t.display().substr(0, 2) == "09" && t.display().substr(4) == "AF" && t.m.registers().main[0] >> 8 == 9);
    t.keys("a1800s");
    CHECK(t.shows("1802C.6.") && t.m.registers().main[0] >> 8 == 5);
    t.keys("s");
    CHECK(t.m.registers().main[0] >> 8 == 9 && t.m.registers().pc == 0x1804);
    t.keys("a1804b"); // a breakpoint stops after its instruction
    CHECK(t.shows("1.8.0.4.3.2."));
    t.m.poke(0x1830, 0);
    t.keys("pa1800g");
    CHECK(t.m.registers().pc == 0x1807 && t.m.peek(0x1830) == 9 && t.m.peek(0x1804) == 0x32);
    t.keys("c");
    CHECK(t.word(0x1FE0) == 0xFFFF);

    // Registers: set BC, then the carry through the flag display
    t.keys("r1d34+12");
    CHECK(t.m.registers().main[1] == 0x1234);
    t.keys("rDd1");
    CHECK(t.m.registers().main[0] & 1);
    CHECK(t.shows("100.1.FL"));

    // A bad stack, and MONI from an endless loop and from HALT
    t.store(0x1840, {0x31, 0, 0, 0xF7});
    t.keys("a1840g");
    CHECK(t.shows("Err-5P"));
    t.keys("z");
    CHECK(t.shows("uPF--1"));
    t.store(0x1840, {0x18, 0xFE, 0x76});
    t.keys("a1840g");
    CHECK(!t.m.inMonitor());
    t.tap(Mpf1::Moni);
    CHECK(t.shows("18401.8."));
    t.keys("a1842g");
    CHECK(t.m.halted());
    t.tap(Mpf1::Moni);
    CHECK(t.m.registers().pc == 0x1843);
    t.tap(Mpf1::Moni);
    CHECK(t.shows("5y5-5P"));
}

void testInterrupts() {
    Machine t;
    // IM 1; EI; JR $, with INTR sent to 1820: INC B; EI; RET
    t.store(0x1800, {0xED, 0x56, 0x06, 0, 0xFB, 0x18, 0xFE});
    t.store(0x1820, {0x04, 0x76});
    t.store(0x1FEE, {0x20, 0x18});
    t.keys("a1800g");
    CHECK(!t.m.halted());
    t.tap(Mpf1::Intr);
    CHECK(t.m.halted() && t.m.registers().main[1] >> 8 == 1);

    // CTC channel 1 interrupts every 256 * 233 cycles, as in Multitech's
    // frequency counter: 30 a second.
    t.m.keyDown(Mpf1::Reset);
    t.run(100);
    t.store(0x1800, {0x3E, 0x19, 0xED, 0x47, 0x3E, 0x40, 0xD3, 0x40, 0x3E, 0xB5, 0xD3, 0x41, 0x3E, 0xE9, 0xD3, 0x41,
                     0xED, 0x5E, 0x1E, 0, 0xFB, 0x18, 0xFE});
    t.store(0x1942, {0x60, 0x19});
    t.store(0x1960, {0x1C, 0xFB, 0xED, 0x4D}); // INC E; EI; RETI
    t.keys("a1800g");
    const int before = t.m.registers().main[2] & 0xFF;
    t.run(2000);
    const int count = (t.m.registers().main[2] & 0xFF) - before;
    CHECK(count >= 59 && count <= 61);

    // The PIO's outputs can be read back.
    t.store(0x1800, {0x3E, 0x0F, 0xD3, 0x82, 0x3E, 0x5A, 0xD3, 0x80, 0xAF, 0xDB, 0x80, 0xDB, 0x81, 0x47, 0xDB, 0x80, 0xF7});
    t.tap(Mpf1::Moni);
    t.keys("a1800g");
    CHECK(t.m.registers().main[0] >> 8 == 0x5A && t.m.registers().main[1] >> 8 == 0xFF);
}

// Counts how often the sound rises through zero in a second.
int frequency(Machine &t) {
    int16_t samples[64];
    int rises = 0, last = 0, total = 0;
    while (t.m.readSound(samples, 64)) {}
    for (int ms = 0; ms < 500; ms++) {
        t.run(1);
        while (const size_t n = t.m.readSound(samples, 64)) {
            total += int(n);
            for (size_t i = 0; i < n; i++) {
                if (abs(samples[i]) < 500) continue;
                if (last < 0 && samples[i] > 0) rises++;
                last = samples[i];
            }
        }
    }
    CHECK(abs(total - 16000) < 10);
    return rises * 2;
}

void testSubroutines() {
    Machine t;
    // LD HL,0; CALL TONE1K; RST 30H
    t.store(0x1800, {0x21, 0, 0, 0xCD, 0xDE, 0x05, 0xF7});
    t.keys("a1800g");
    CHECK(abs(frequency(t) - 1006) < 12);
    t.m.poke(0x1804, 0xE2);
    t.tap(Mpf1::Moni);
    t.keys("a1800g");
    CHECK(abs(frequency(t) - 2002) < 20);
    t.tap(Mpf1::Moni);
    t.run(300);
    CHECK(frequency(t) == 0);

    // LD IX,1900H; CALL SCAN; LD B,A; CALL SCAN1; JR C,$-3; LD C,A; RST 30H
    t.store(0x1800, {0xDD, 0x21, 0, 0x19, 0xCD, 0xFE, 0x05, 0x47, 0xCD, 0x24, 0x06, 0x38, 0xFB, 0x4F, 0xF7});
    t.store(0x1900, {0x3F, 0x0F, 0x8F, 0xBD, 0x30, 0x02}); // "-10EFA"
    t.keys("a1800g");
    CHECK(t.shows("-10EFA"));
    t.keys("5");
    CHECK(t.m.registers().main[1] >> 8 == 5);
    CHECK((t.m.registers().main[1] & 0xFF) == 0x0D && t.m.registers().ix == 0x1900);

    // LD HL,1900H; LD A,0A3H; CALL HEX7SG; LD A,7; CALL HEX7; LD (HL),A; CALL RAMCHK; PUSH AF; LD H,0;
    // CALL RAMCHK; PUSH AF; POP BC; POP DE; RST 30H
    t.store(0x1800, {0x21, 0, 0x19, 0x3E, 0xA3, 0xCD, 0x78, 0x06, 0x3E, 7, 0xCD, 0x89, 0x06, 0x77, 0xCD, 0xF6, 0x05,
                     0xF5, 0x26, 0, 0xCD, 0xF6, 0x05, 0xF5, 0xC1, 0xD1, 0xF7});
    t.keys("a1800g");
    CHECK(t.m.peek(0x1900) == 0xBA && t.m.peek(0x1901) == 0x3F && t.m.peek(0x1902) == 0x38);
    CHECK((t.m.registers().main[2] & 0x40) && !(t.m.registers().main[1] & 0x40));

    // USER KEY is bit 6 of port 0. IN A,(0); AND 40H; LD B,A; RST 30H
    t.store(0x1800, {0xDB, 0, 0xE6, 0x40, 0x47, 0xF7});
    t.keys("a1800g");
    CHECK(t.m.registers().main[1] >> 8 == 0x40);
    t.m.keyDown(Mpf1::User);
    t.keys("a1800g");
    CHECK(t.m.registers().main[1] >> 8 == 0);
}

void testCassette() {
    Machine t;
    for (int i = 0; i < 64; i++) t.m.poke(uint16_t(0x1900 + i), uint8_t(i * 37 + 5));
    t.keys("w1234+1900+193Fg");
    t.run(2000);
    CHECK(!strcmp(t.m.status(), "Recording on the cassette"));
    t.run(14000);
    CHECK(t.shows("193F2.0.")); // 63 * 37 + 5
    for (int i = 0; i < 64; i++) t.m.poke(uint16_t(0x1900 + i), 0);
    t.keys("t1234g");
    t.run(1500);
    CHECK(t.shows(" . . . . . ."));
    CHECK(!strcmp(t.m.status(), "Playing the cassette"));
    t.run(3300);
    CHECK(t.display().substr(0, 4) == "1234");
    t.run(12000);
    CHECK(t.shows("193F2.0."));
    int wrong = 0;
    for (int i = 0; i < 64; i++) wrong += t.m.peek(uint16_t(0x1900 + i)) != uint8_t(i * 37 + 5);
    CHECK(!wrong);
    t.keys("t1111g"); // not on the tape
    t.run(18000);
    CHECK(t.m.peek(0x1FE4) == Mpf1::Reading);
    t.keys("z");
    CHECK(t.shows("uPF--1"));
}

void testLoader() {
    Machine t;
    CHECK(t.loader.load(":031800003E42F76E\n:00000001FF\n"));
    t.keys("pg");
    CHECK(t.m.registers().main[0] >> 8 == 0x42);
    CHECK(!t.loader.load(":0100000000FF\n")); // ROM
    CHECK(!t.m.poke(0x2000, 1));
    t.m.expandedRam = true;
    CHECK(t.m.poke(0x2000, 1) && t.m.peek(0x2000) == 1);
    for (int i = 0; i < retro::kMpf1Programs.count; i++) CHECK(t.loader.load(retro::kMpf1Programs.items[i].tape));
}

void testExamples() {
    Machine t;
    const auto &programs = retro::kMpf1Programs;
    CHECK(programs.count == 4);
    CHECK(t.loader.load(programs.items[0].tape)); // counter
    t.keys("pg");
    t.run(10000);
    const std::string a = t.display();
    const int first = atoi(a.c_str());
    CHECK(first >= 90 && first <= 112);
    CHECK(t.loader.load(programs.items[1].tape)); // dice
    t.keys("pg1");
    t.run(1500);
    const std::string dice = t.display();
    CHECK(dice[0] >= '1' && dice[0] <= '6' && dice[5] >= '1' && dice[5] <= '6');
    CHECK(t.loader.load(programs.items[2].tape)); // tune
    t.keys("p");
    t.tap(Mpf1::Go);
    CHECK(frequency(t) > 300);
    t.run(12000);
    CHECK(t.m.inMonitor());
    CHECK(t.loader.load(programs.items[3].tape)); // hello
    t.keys("pg");
    bool hello = false;
    for (int i = 0; i < 60 && !hello; i++) hello = t.display().find("HELL0") != std::string::npos;
    CHECK(hello);
}

void compareMonitors() {
    const char *seed = getenv("MPF1_SEED");
    std::mt19937 random(seed ? unsigned(atoi(seed)) : 1);
    const auto pick = [&](int n) { return int(random() % unsigned(n)); };
    // Harmless instructions, and one that returns to the monitor
    static const uint8_t code[] = {0x00, 0x3C, 0x04, 0x0D, 0x80, 0xA9, 0x07, 0xEB,
                                   0x23, 0x1B, 0x08, 0xD9, 0x37, 0x27, 0x2F, 0xF7};
    int pressed = 0;
    for (int round = 0; round < 25; round++) {
        monitorRom = nullptr;
        Machine own;
        monitorRom = rom;
        Machine original;
        std::string log;
        for (int a = 0x1800; a < 0x1E00; a++) {
            const uint8_t v = code[pick(16)];
            own.m.poke(uint32_t(a), v);
            original.m.poke(uint32_t(a), v);
        }
        for (int n = 0; n < 120; n++) {
            Mpf1 &o = original.m;
            const uint8_t state = o.peek(Mpf1::State);
            const uint16_t at = original.word(Mpf1::Current), from = original.word(Mpf1::Parameters),
                           end = original.word(Mpf1::Parameters + 2), to = original.word(Mpf1::Parameters + 4);
            const bool memory = state == Mpf1::EnterAddress || state == Mpf1::EnterData;
            char key;
            const int kind = pick(20);
            if (kind < 9) key = "0123456789ABCDEF"[pick(16)];
            else if (kind < 11) key = "+-"[pick(2)];
            else if (kind < 13) key = "gs"[pick(2)];
            else key = "dbixpacrmlwtnz"[pick(14)];
            std::string typed(1, key);
            if (key == 'a' && pick(4)) typed += "1" + std::string(1, "89ABC"[pick(5)]) + "0123456789ABCDEF"[pick(16)] + "02468ACE"[pick(8)];
            if (key == 'm' && pick(4)) typed += "18" + std::to_string(10 + pick(80)) + "+19" + std::to_string(10 + pick(80)) + "+1" + "89AB"[pick(4)] + std::to_string(10 + pick(80));
            if (key == 'l' && pick(4)) typed += "18" + std::to_string(10 + pick(80)) + "+18" + std::to_string(10 + pick(80));
            if (key == 'g' || key == 's') {
                // Only what can't run or copy the ROM, which differs, or overwrite the original's stack
                if (memory && (at < 0x1800 || at >= 0x1DC0)) continue;
                if (state == Mpf1::Writing || state == Mpf1::Reading) continue;
                if (state == Mpf1::Moving && end >= from &&
                    (from < 0x1000 || uint32_t(to) + (end - from) >= 0x1F80 || to < 0x1000)) continue;
                const uint16_t sp = original.word(Mpf1::UserSp);
                if (memory && (sp < 0x1900 || sp > 0x2000)) break;
                // Bytes that were typed could read the ROM or the original's stack.
                if (memory && !memchr(code, o.peek(Mpf1::BreakByte), sizeof code)) {
                    o.poke(Mpf1::BreakByte, 0);
                    own.m.poke(Mpf1::BreakByte, 0);
                }
                for (uint32_t a = 0x1800; memory && a < 0x1E00; a++)
                    if (!memchr(code, o.peek(a), sizeof code)) {
                        o.poke(a, 0);
                        own.m.poke(a, 0);
                    }
            }
            log += typed;
            own.keys(typed.c_str());
            original.keys(typed.c_str());
            pressed += int(typed.size());
            if (!o.inMonitor()) {
                own.tap(Mpf1::Moni);
                original.tap(Mpf1::Moni);
                break; // the two stopped at different places
            }
            if (key == 'n') { // it saved the monitor's own registers, which differ
                for (uint32_t a = Mpf1::UserAf; a < Mpf1::BreakAddress; a++) own.m.poke(a, o.peek(a));
                for (uint32_t a = Mpf1::SavedA; a < Mpf1::Temporary; a++) own.m.poke(a, o.peek(a));
            }
            bool same = own.m.inMonitor();
            const bool elsewhere = (o.peek(Mpf1::State) == Mpf1::EnterAddress || o.peek(Mpf1::State) == Mpf1::EnterData) &&
                                  (original.word(Mpf1::Current) < 0x1000 || (original.word(Mpf1::Current) >= 0x1F70 && original.word(Mpf1::Current) < 0x1FAF));
            const bool hidden = o.peek(Mpf1::State) == Mpf1::Message || o.peek(Mpf1::State) == Mpf1::SelectRegister;
            for (uint32_t a = 0x1800; a < 0x2000; a++) {
                if (a >= 0x1F70 && a < 0x1FAF) continue; // the stacks
                const uint16_t breakpoint = original.word(Mpf1::BreakAddress);
                if (a == Mpf1::BreakByte && breakpoint >= 0x1F70 && breakpoint < 0x1FAF) continue;
                if ((elsewhere || hidden) && (a == Mpf1::Display || a == Mpf1::Display + 1)) continue;
                if (own.m.peek(a) != o.peek(a)) {
                    printf("%04X: built-in %02X, original %02X\n", a, own.m.peek(a), o.peek(a));
                    same = false;
                }
            }
            if (!elsewhere && own.display() != original.display()) {
                same = false;
                printf("built-in %s, original %s\n", own.display().c_str(), original.display().c_str());
            }
            if (!same) {
                printf("after %s\n", log.c_str());
                CHECK(same);
                return;
            }
        }
    }
    printf("Both MPF-1 monitors agreed on %d keys\n", pressed);
}

void testCodeAddress() {
    Machine t;
    t.store(0x1800, {0x3E, 0x05, 0x06, 0x42, 0xCD, 0x24, 0x06, 0x18, 0xFB}); // LD A,5; LD B,42H; CALL SCAN1; JR $-3
    t.keys("a1804");
    CHECK(t.m.codeAddress() == 0x1804 && t.m.codeByte(0x1804) == 0xCD);
    t.keys("b"); // a breakpoint at the call
    t.keys("a1800");
    CHECK(t.m.codeAddress() == 0x1800);
    t.keys("s");
    CHECK(t.m.inMonitor() && t.m.codeAddress() == 0x1802);
    t.keys("c"); // no breakpoint: runs on
    t.keys("a1800g");
    CHECK(!t.m.inMonitor());
    for (int i = 0; i < 1000; i++) { // in the program, also while SCAN1 runs
        t.m.run(777);
        CHECK(t.m.codeAddress() >= 0x1804 && t.m.codeAddress() < 0x1809);
    }

    // While the program runs, memory has the breakpoint's RST 28H.
    t.keys("n");
    CHECK(t.m.inMonitor());
    t.store(0x1809, {0x00});
    t.keys("a1809ba1800g");
    CHECK(!t.m.inMonitor() && t.m.peek(0x1809) == 0xEF && t.m.codeByte(0x1809) == 0x00);
}

void testAll() {
    testCodeAddress();
    printf("MPF-1 with the %s monitor\n", monitorRom ? "original" : "built-in");
    testMemory();
    testPrograms();
    testInterrupts();
    testSubroutines();
    testCassette();
    testLoader();
    testExamples();
}

} // namespace

int main() {
    testAll();
    if (const char *path = getenv("MPF1_ROM")) {
        memset(rom, 0xFF, sizeof rom);
        FILE *f = fopen(path, "rb");
        CHECK(f && fread(rom, 1, sizeof rom, f) >= 0x800);
        if (f) fclose(f);
        monitorRom = rom;
        testAll();
        compareMonitors();
    }
    puts(failures ? "mpf1: FAILED" : "mpf1: all tests passed");
    return failures ? 1 : 0;
}
