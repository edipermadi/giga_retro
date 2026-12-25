// Tests the TEC-1 with its built-in monitor, and the example programs also with
// the original monitors listed in TEC1_ROM.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fstream>
#include <iterator>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "../src/programs.h"
#include "../src/tape.h"
#include "../src/tec1.h"
#include "check.h"

using retro::Tec1;

static std::unique_ptr<Tec1> m;

static void run(int ms) {
    for (; ms > 0; ms -= 5) m->run(5000);
}

// The display as text, with ? for what isn't a digit, and a point after lit ones
static std::string shown() {
    static const uint8_t font[] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F, 0x77, 0x7C, 0x39, 0x5E, 0x79, 0x71};
    float level[Tec1::kDigits][Tec1::kSegments];
    m->readDisplay(level);
    run(100);
    m->readDisplay(level);
    std::string s;
    for (auto &d : level) {
        uint8_t bits = 0;
        for (int i = 0; i < 8; i++) bits |= uint8_t((d[i] > 0.4f) << i);
        const void *at = memchr(font, bits & 0x7F, 16);
        s += !(bits & 0x7F) ? ' ' : at ? "0123456789ABCDEF"[static_cast<const uint8_t *>(at) - font] : '?';
        if (bits & 0x80) s += '.';
    }
    return s;
}

static void press(uint8_t key, int ms = 50) {
    m->keyDown(key);
    run(ms);
    m->keyUp(key);
    run(60);
}

// a = AD, g = GO, s = SHIFT, r = RESET
static void keys(const char *names) {
    static const char all[] = "0123456789ABCDEF+-gasr";
    for (; *names; names++) press(uint8_t(strchr(all, *names) - all));
}

static void start(const uint8_t *rom = nullptr) {
    m.reset(new Tec1(rom));
    run(500);
}

static void enter(uint16_t at, std::initializer_list<uint8_t> code) {
    for (uint8_t b : code) CHECK(m->poke(at++, b));
}

static void load(int program) {
    retro::TapeLoader tape(*m);
    CHECK(tape.load(retro::kTec1Programs.items[program].tape));
}

static void testMonitor() {
    start();
    CHECK(m->inMonitor() && shown() == "0900" "0.0.");
    keys("3E+42+FF");
    CHECK(m->peek(0x900) == 0x3E && m->peek(0x901) == 0x42 && m->peek(0x902) == 0xFF);
    CHECK(shown() == "0902F.F.");
    keys("1");
    CHECK(shown() == "0902F.1."); // more digits shift in
    CHECK(m->peek(0x902) == 0xF1);
    keys("FF--");
    CHECK(shown() == "09003.E.");
    keys("a");
    CHECK(shown() == "0.9.0.0.3E");
    keys("A");
    CHECK(shown().substr(0, 8) == "0.0.0.A.");
    keys("0900g"); // only ends the address
    CHECK(m->inMonitor() && shown() == "09003.E.");
    keys("g"); // LD A,42H; RST 38H
    CHECK(m->registers().main[0] >> 8 == 0x42 && m->registers().pc == 0x903);
    CHECK(m->inMonitor() && shown() == "09030.0.");

    // RET ends a program too, and leaves the address alone.
    enter(0x900, {0x01, 0x34, 0x12, 0xC9});
    keys("a0900agg");
    CHECK(m->registers().main[1] == 0x1234 && shown() == "09000.1.");

    // Held + and - repeat, digits don't.
    keys("a0900a");
    press(Tec1::Plus, 1500);
    const std::string there = shown();
    CHECK(there > "0905" && there < "0914");
    keys("a0900a");
    press(5, 1500);
    CHECK(m->peek(0x900) == 0x05);

    // SHIFT + and -
    enter(0x900, {1, 2, 3, 4});
    m->poke(0xFFF, 0x77);
    m->poke(0xFFE, 0x66);
    keys("a0901as+");
    CHECK(m->peek(0x900) == 1 && m->peek(0x901) == 0 && m->peek(0x902) == 2 && m->peek(0x904) == 4);
    CHECK(m->peek(0xFFF) == 0x66 && !m->shifted());
    keys("s-");
    CHECK(m->peek(0x901) == 2 && m->peek(0x903) == 4 && m->peek(0xFFE) == 0x66 && m->peek(0xFFF) == 0);
    keys("a0FFFa5as-"); // wherever that is, nothing breaks
    keys("a0FFFa5s-");
    CHECK(m->peek(0xFFF) == 0 && m->peek(0xFFE) == 0x66);
    keys("5s+");
    CHECK(m->peek(0xFFF) == 0 && m->peek(0xFFE) == 0x66);
    keys("a0850as+a0900a"); // not the monitor's memory
    CHECK(m->inMonitor() && shown().substr(0, 4) == "0900");

    // Two quick keys, the second before the first is released
    m->keyDown(1);
    run(10);
    m->keyDown(2);
    run(10);
    m->keyUp(1);
    m->keyUp(2);
    run(400);
    CHECK(m->peek(0x900) == 0x12);

    // Every key at both speeds, tapped as quickly as the panel can
    for (bool slow : {false, true}) {
        m->slowClock = slow;
        keys("r");
        run(600);
        for (int round = 0; round < 8; round++) {
            const uint8_t high = uint8_t(round * 2), low = uint8_t(round * 2 + 1);
            for (uint8_t k : {high, low, uint8_t(Tec1::Plus)}) {
                m->keyDown(k);
                run(10);
                m->keyUp(k);
                run(100);
            }
            CHECK(m->peek(uint16_t(0x900 + round)) == (high << 4 | low));
        }
    }
    m->slowClock = false;

    CHECK(!m->poke(0x1000, 1) && m->peek(0x1000) == 0xFF && !m->poke(0x10, 0));
    m->expandedRam = true;
    CHECK(m->poke(0x1000, 1) && m->peek(0x5000) == 1 && !m->poke(0x3800, 1));
}

static void testCalls() {
    start();
    // Key codes as they come from RST 08H, to 0A00H on
    enter(0x900, {0x21, 0x00, 0x0A, 0xCF, 0x77, 0x23, 0x18, 0xFB});
    keys("g");
    CHECK(!m->inMonitor());
    keys("5F+ag");
    for (int i = 0; i < 5; i++) CHECK(m->peek(uint16_t(0xA00 + i)) == "\x05\x0F\x10\x13\x12"[i]);
    CHECK(!m->inMonitor() && !m->peek(0xA05));
    keys("r");
    run(500);
    CHECK(m->inMonitor());
    // Digits through 0043H, then RST 18H until a key
    enter(0x900, {0x11, 0x00, 0x08, 0x3E, 0x12, 0xCD, 0x43, 0x00, 0x3E, 0xAB, 0xCD, 0x43, 0x00,
                  0xAF, 0x12, 0x13, 0x12, 0xDF, 0x20, 0xFD, 0xFF});
    keys("g");
    CHECK(shown() == "12AB  ");
    keys("7");
    CHECK(m->inMonitor() && m->registers().main[0] >> 8 == 7 && m->registers().i == 7);
}

// The pitch of the sound in the next milliseconds, in Hz
static int pitch(int ms) {
    int16_t s[512];
    while (m->readSound(s, 512)) {}
    int crossings = 0, total = 0;
    bool high = false;
    for (int t = 0; t < ms; t += 5) {
        m->run(5000);
        while (const size_t n = m->readSound(s, 512)) {
            total += int(n);
            for (size_t i = 0; i < n; i++)
                if ((s[i] > 1000 && !high) || (s[i] < -1000 && high)) crossings += high = !high;
        }
    }
    return total ? int(int64_t(crossings) * 32000 / total) : 0;
}

static void testPrograms(const uint8_t *rom, const char *name) {
    start(rom);
    printf("TEC-1 with %s\n", name);
    load(0); // Counter
    CHECK(m->inMonitor());
    for (int at : {0x0A5C, 0x0BDE, 0x0F13, 0x0846, 0x0977, 0x0D21, 0x0900}) { // with each digit
        m->reset(); // as the loader does; the original monitors can miss a key otherwise
        m->setStart(0, uint16_t(at));
        run(400);
        if (m->codeAddress() != at) printf("the code at %04X, not %04X\n", m->codeAddress(), at);
        CHECK(m->codeAddress() == at);
    }
    keys("g");
    run(5000);
    CHECK(!m->inMonitor());
    const int before = atoi(shown().c_str());
    run(10000);
    const int count = atoi(shown().c_str()) - before;
    if (count < 95 || count > 107) printf("the counter ran from %d by %d\n", before, count);
    CHECK(before > 30 && before < 70 && count >= 95 && count <= 107);
    for (int i = 0; i < 1000; i++) { // the panel stays in the program
        m->run(777);
        CHECK(m->codeAddress() >= 0x900 && m->codeAddress() < 0xA00);
    }

    load(1); // Invaders: shoot whatever is in front, then stop
    keys("g");
    int hits = 0;
    for (int i = 0; i < 400 && hits < 20; i++) {
        const std::string s = shown();
        const size_t at = s.find_first_not_of(' ');
        if (at == std::string::npos || s[at] == '?') continue;
        press(uint8_t(s[at] - '0'), 60);
        hits++;
    }
    CHECK(hits == 20);
    run(9000);
    const int score = atoi(shown().substr(4).c_str());
    if (score < 15 || score > 20) printf("score %d\n", score);
    CHECK(shown().substr(0, 4) == "    " && score >= 15 && score <= 20);
    keys("5");
    CHECK(shown().substr(4) != std::to_string(score));

    load(2); // Tune
    m->keyDown(Tec1::Go);
    run(60);
    m->keyUp(Tec1::Go);
    run(90);
    const int c = pitch(150);
    run(640);
    const int g = pitch(100); // C C G
    if (abs(c - 523) > 12 || abs(g - 784) > 16) printf("C %d Hz, G %d Hz\n", c, g);
    CHECK(abs(c - 523) <= 12 && abs(g - 784) <= 16);

    load(3); // Hello
    keys("g");
    run(20000);
    CHECK(!m->inMonitor());
    keys("r");
    run(1500);
    CHECK(m->inMonitor());
}

int main() {
    testMonitor();
    testCalls();
    testPrograms(nullptr, "the built-in monitor");
    std::istringstream names(getenv("TEC1_ROM") ? getenv("TEC1_ROM") : "");
    for (std::string name; names >> name;) {
        std::ifstream f(name, std::ios::binary);
        std::vector<char> data{std::istreambuf_iterator<char>(f), {}};
        CHECK(data.size() == 2048 || data.size() == 4096);
        std::vector<uint8_t> rom(data.begin(), data.end());
        rom.resize(4096, 0xFF);
        testPrograms(rom.data(), name.substr(name.rfind('/') + 1).c_str());
    }
    puts(failures ? "tec1: FAILED" : "tec1: all tests passed");
    return failures != 0;
}
