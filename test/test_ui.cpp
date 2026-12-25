// Runs the screens on the PC: taps them, checks the machine's reaction and
// saves pictures of it as PPM files in the directory given. See test/run.sh.
#include <lvgl.h>
#include <stdio.h>
#include <string.h>

#include <string>

#include "check.h"
#include "../src/acorn1_emulator.h"
#include "../src/armtrainer_emulator.h"
#include "../src/home.h"
#include "../src/kim1_emulator.h"
#include "../src/mpf1_emulator.h"
#include "../src/programs.h"
#include "../src/sdk85_emulator.h"
#include "../src/sdk86_emulator.h"
#include "../src/tec1_emulator.h"

static uint32_t clockMs = 0;
static lv_point_t finger;
static bool fingerDown = false;
static uint16_t frame[kScreenWidth * kScreenHeight];
static uint8_t drawBuffer[kScreenWidth * 40 * 2] __attribute__((aligned(64)));
static unsigned long flushedPixels = 0;

static Kim1Emulator kim1(nullptr);
static retro::Kim1 &kim = kim1.machine;
static Sdk85Emulator sdk85;
static Sdk86Emulator sdk86(nullptr);
static Mpf1Emulator mpf1(nullptr);
static Tec1Emulator tec1(nullptr);
static Acorn1Emulator acorn1(nullptr);
static ArmTrainerEmulator armTrainer;
static Emulator *const emulators[] = {&kim1, &sdk85, &sdk86, &mpf1, &tec1, &acorn1, &armTrainer};
static std::string sent; // to the serial port

static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px) {
    const int w = lv_area_get_width(a);
    for (int y = a->y1; y <= a->y2; y++, px += w * 2) memcpy(&frame[y * kScreenWidth + a->x1], px, w * 2);
    flushedPixels += lv_area_get_size(a);
    lv_display_flush_ready(d);
}

static void run(int ms) {
    for (int i = 0; i < ms; i += 5) {
        clockMs += 5;
        if (Emulator *e = home::current()) {
            e->run(5000);
            char out[64];
            sent.append(out, e->send(out, sizeof out));
        }
        lv_timer_handler();
    }
}

static void tap(int x, int y, int hold = 80) {
    finger = {x, y};
    fingerDown = true;
    run(hold);
    fingerDown = false;
    run(80);
}

// Taps a key by its place on the keypad.
static void key(int row, int column) { tap(68 + column * 116, 436 + row * 65); }

static void keys(const char *names) {
    static const char *const rows[] = {"GTRS", "@#P+", "CDEF", "89AB", "4567", "0123"}; // @ = AD, # = DA
    for (; *names; names++)
        for (int r = 0; r < 6; r++)
            if (const char *at = strchr(rows[r], *names)) key(r, int(at - rows[r]));
}

// The same for the SDK-85: M = SUBST MEM, R = EXAM REG, S = SINGLE STEP,
// X = RESET, V = VECT INTR.
static void keypad(const char *const *rows, const char *names, int top, int step) {
    for (; *names; names++)
        for (int r = 0; r < 4; r++)
            if (const char *at = strchr(rows[r], *names)) tap(46 + int(at - rows[r]) * 77, top + r * step);
}

static void save(const char *dir, const char *name) {
    run(300);
    FILE *f = fopen((std::string(dir) + "/" + name + ".ppm").c_str(), "wb");
    if (!f) {
        CHECK(!"open the picture file");
        return;
    }
    fprintf(f, "P6 %d %d 255\n", kScreenWidth, kScreenHeight);
    for (uint16_t p : frame) {
        const uint8_t rgb[3] = {uint8_t((p >> 11) * 255 / 31), uint8_t((p >> 5 & 63) * 255 / 63), uint8_t((p & 31) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

static void sdkKeys(const char *names) {
    static const char *const rows[] = {"XVCDEF", "SG89AB", "MR4567", ",.0123"};
    keypad(rows, names, 452, 97);
}

// The SDK-86: X = RESET, I = INTR, R = REG.
static void sdk86Keys(const char *names) {
    static const char *const rows[] = {"XICDEF", "+-89AB", ":R4567", ",.0123"};
    keypad(rows, names, 459, 95);
}

static void testSdk85(const char *dir) {
    retro::Sdk85 &m = sdk85.machine;
    tap(240, 261);
    CHECK(home::current() == &sdk85);
    save(dir, "sdk85");
    sdkKeys("M2000,01,23,45,67,89,AB,CD,EF.");
    static const uint8_t typed[] = {0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF};
    for (int i = 0; i < 8; i++) CHECK(m.peek(uint16_t(0x2000 + i)) == typed[i]);
    sdkKeys("RA5A,");
    save(dir, "sdk85_examine");
    sdkKeys(".S2000,");
    CHECK(m.registers().a == 0x5A && m.registers().pc == 0x2003 && m.registers().bc == 0x4523);

    tap(420, 24); // the menu: the SID switch, then the counter
    save(dir, "sdk85_menu");
    CHECK(!m.sid);
    tap(382, 589);
    CHECK(m.sid && !m.expandedRam);
    tap(240, 180);
    CHECK(m.peek(0x2000) == 0x31);
    sdkKeys("S,,");
    save(dir, "sdk85_step");
    sdkKeys(".G2000.");
    run(2000);
    CHECK(!m.inMonitor());
    save(dir, "sdk85_counter");
    sdkKeys("V");
    CHECK(m.halted());

    // Each machine keeps its own state.
    tap(316, 24);
    tap(240, 167);
    CHECK(home::current() == &kim1);
    tap(316, 24);
    tap(240, 261);
    CHECK(home::current() == &sdk85 && m.halted());

    sent.clear();
    for (const char *p = retro::kSdk85Programs.items[4].tape; *p; p++) sdk85.receive(*p);
    run(50);
    CHECK(sent.find("bytes at $2000, press GO, EXEC") != std::string::npos);
    sdkKeys("G.");
    sent.clear();
    for (char c : {'H', 'I', '\r', '\n'}) sdk85.receive(c);
    run(100);
    CHECK(sent == "HI\r\n");
    save(dir, "sdk85_teletype");
}

static void testSdk86(const char *dir) {
    retro::Sdk86 &m = sdk86.machine;
    tap(240, 355);
    CHECK(home::current() == &sdk86);
    save(dir, "sdk86");
    sdk86Keys("010:0,01,23,45,67,89,AB,CD,EF."); // EB
    static const uint8_t typed[] = {0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF};
    for (int i = 0; i < 8; i++) CHECK(m.peek(uint32_t(0x100 + i)) == typed[i]);
    sdk86Keys("0RC+103-2,"); // REG IP + 103 - 2
    save(dir, "sdk86_examine");
    CHECK(m.digit(1) == 0x06 && m.digit(3) == 0x06 && (m.digit(6) & 0x7F) == 0x5B); // " 101", "23"
    sdk86Keys(".X");

    tap(420, 24); // the menu: the clock switch, then the counter
    save(dir, "sdk86_menu");
    tap(382, 519);
    CHECK(m.fastClock && !m.expandedRam);
    tap(382, 519);
    tap(240, 246);
    CHECK(m.peek(0x100) == 0xBA && !m.fastClock);
    sdk86Keys("3,,,.");
    save(dir, "sdk86_step");
    sdk86Keys("2100.");
    run(2000);
    CHECK(!m.inMonitor());
    save(dir, "sdk86_counter");
    sdk86Keys("I");
    CHECK(m.inMonitor());
    save(dir, "sdk86_interrupted");

    sent.clear();
    for (const char *p = retro::kSdk86Programs.items[2].tape; *p; p++) sdk86.receive(*p);
    run(50);
    CHECK(sent.find("bytes at $0100, press 2 (GO) and .") != std::string::npos);
    sdk86Keys("2.");
    run(300);
    sent.clear();
    for (char c : {'H', 'I', '\r', '\n'}) sdk86.receive(c);
    run(100);
    CHECK(sent == "HI\r\n");
    save(dir, "sdk86_teletype");
    tap(240, 350);
    save(dir, "sdk86_code");
}

// The MPF-1, with small letters for the commands: z = RS, n = MONI, a = ADDR,
// p = PC, r = REG, g = GO, s = STEP, w = TAPE WR.
static void mpf1Keys(const char *names) {
    static const char *const rows[] = {"zniuwt", "adprix", "bcCDEF", "ml89AB", "sg4567", "-+0123"};
    for (; *names; names++)
        for (int r = 0; r < 6; r++)
            if (const char *at = strchr(rows[r], *names)) {
                tap(46 + int(at - rows[r]) * 77, 443 + r * 63);
                run(60);
            }
}

static void testMpf1(const char *dir) {
    retro::Mpf1 &m = mpf1.machine;
    tap(240, 449);
    CHECK(home::current() == &mpf1);
    run(1500);
    save(dir, "mpf1");
    mpf1Keys("a1800d01+23+45+67+89+AB+CD+EF");
    static const uint8_t typed[] = {0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF};
    for (int i = 0; i < 8; i++) CHECK(m.peek(uint16_t(0x1800 + i)) == typed[i]);
    mpf1Keys("a1800s"); // LD BC,4523H
    CHECK(m.registers().main[1] == 0x4523 && m.registers().pc == 0x1803);
    mpf1Keys("r1");
    save(dir, "mpf1_register");
    tap(240, 250); // no teletype to show
    mpf1Keys("m1");
    save(dir, "mpf1_move");

    tap(420, 24); // the menu: the RAM switch, then the counter
    save(dir, "mpf1_menu");
    tap(382, 519);
    CHECK(m.expandedRam);
    tap(240, 244);
    CHECK(m.peek(0x1800) == 0x21);
    mpf1Keys("pss");
    save(dir, "mpf1_step");
    mpf1Keys("pg");
    run(2000);
    CHECK(!m.inMonitor());
    save(dir, "mpf1_counter");
    int16_t samples[512];
    while (mpf1.sound(samples, 512)) {}
    run(20);
    CHECK(mpf1.sound(samples, 512) > 400);
    mpf1Keys("n");
    CHECK(m.inMonitor());

    sent.clear();
    for (const char *p = retro::kMpf1Programs.items[2].tape; *p; p++) mpf1.receive(*p);
    run(50);
    CHECK(sent.find("bytes at $1800, press PC and GO") != std::string::npos);
}

// The TEC-1, with small letters for the other keys: r = RESET, s = SHIFT,
// a = AD, g = GO.
static void tec1Keys(const char *names) {
    static const char *const rows[] = {"CDEF", "89AB", "4567", "0123"}, *const others[] = {"rs", "ag", "-+"};
    for (; *names; names++) {
        for (int r = 0; r < 4; r++)
            if (const char *at = strchr(rows[r], *names)) tap(200 + int(at - rows[r]) * 77, 459 + r * 95);
        for (int r = 0; r < 3; r++)
            if (const char *at = strchr(others[r], *names)) tap(46 + int(at - others[r]) * 77, 475 + r * 126);
    }
}

static void testTec1(const char *dir) {
    retro::Tec1 &m = tec1.machine;
    tap(240, 543);
    CHECK(home::current() == &tec1);
    run(300);
    save(dir, "tec1");
    tec1Keys("01+23+45+67+89+AB+CD+EF");
    static const uint8_t typed[] = {0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF};
    for (int i = 0; i < 8; i++) CHECK(m.peek(uint16_t(0x900 + i)) == typed[i]);
    tec1Keys("a0902as");
    CHECK(m.shifted());
    save(dir, "tec1_shift");
    tec1Keys("-");
    CHECK(!m.shifted() && m.peek(0x902) == 0x67 && m.peek(0x901) == 0x23);
    tec1Keys("a09");
    save(dir, "tec1_address");

    tap(420, 24); // the menu: the switches, then Invaders
    save(dir, "tec1_menu");
    tap(382, 487);
    CHECK(m.expandedRam && !m.slowClock);
    tap(382, 559);
    CHECK(m.slowClock);
    tap(382, 559);
    tap(240, 276);
    CHECK(m.peek(0x900) == 0x21 && m.inMonitor());
    save(dir, "tec1_loaded");
    tec1Keys("g");
    run(3000);
    CHECK(!m.inMonitor());
    save(dir, "tec1_invaders");
    int16_t samples[512];
    while (tec1.sound(samples, 512)) {}
    run(20);
    CHECK(tec1.sound(samples, 512) > 400);
    tec1Keys("r");
    CHECK(m.inMonitor());

    sent.clear();
    for (const char *p = retro::kTec1Programs.items[2].tape; *p; p++) tec1.receive(*p);
    run(50);
    CHECK(sent.find("bytes at $0900, press GO") != std::string::npos);
    tap(240, 350); // no teletype to show
    save(dir, "tec1_code");
}

// The System 1: u and d are the arrows, x is RST.
static void acorn1Keys(const char *names) {
    static const char *const rows[] = {"CDEFMG", "89ABPS", "4567LR", "0123ud"};
    for (; *names; names++) {
        if (*names == 'x') tap(240, 763);
        for (int r = 0; r < 4; r++)
            if (const char *at = strchr(rows[r], *names)) tap(46 + int(at - rows[r]) * 77, 445 + r * 82);
    }
}

static void testAcorn1(const char *dir) {
    retro::Acorn1 &m = acorn1.machine;
    save(dir, "home_all");
    tap(240, 637);
    CHECK(home::current() == &acorn1);
    run(300);
    save(dir, "acorn1");
    acorn1Keys("xM0200M01u23u45u67u89uABuCDuEF");
    static const uint8_t typed[] = {0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF};
    for (int i = 0; i < 8; i++) CHECK(m.peek(uint16_t(0x200 + i)) == typed[i]);
    acorn1Keys("d");
    save(dir, "acorn1_modify");
    CHECK(m.peek(0) == 0x06 && m.peek(1) == 0x02);

    tap(420, 24); // the menu: Counter
    save(dir, "acorn1_menu");
    tap(240, 316);
    CHECK(m.peek(0x200) == 0xA2 && m.inMonitor());
    acorn1Keys("GG");
    run(3000);
    CHECK(!m.inMonitor());
    flushedPixels = 0;
    run(1000);
    printf("System 1 counter: %lu pixels redrawn per second\n", flushedPixels);
    save(dir, "acorn1_counter");
    acorn1Keys("x");
    CHECK(m.inMonitor());

    sent.clear();
    for (const char *p = retro::kAcorn1Programs.items[1].tape; *p; p++) acorn1.receive(*p);
    run(50);
    CHECK(sent.find("bytes at $0200, press G twice") != std::string::npos);
    save(dir, "acorn1_loaded");
    acorn1Keys("GG");
    run(2200);
    save(dir, "acorn1_ducks");

    acorn1Keys("xP020EPG0200G"); // a breakpoint
    CHECK(m.inMonitor() && m.codeAddress() == 0x020E);
    save(dir, "acorn1_break");
    tap(240, 340); // no teletype to show
    save(dir, "acorn1_tapped");
}

// The ARM trainer: X = RESET, . = STOP, M = MEM, R = REG, S = STEP, G = GO.
static void armKeys(const char *names) {
    static const char *const rows[] = {"X.CDEF", "MR89AB", "SG4567", "-+0123"};
    keypad(rows, names, 476, 90);
}

static void testArmTrainer(const char *dir) {
    retro::ArmTrainer &m = armTrainer.machine;
    tap(240, 731);
    CHECK(home::current() == &armTrainer);
    save(dir, "arm");
    armKeys("+2042+F240+1234+DF01+4770");
    CHECK(m.peek(0x100) == 0x42 && m.peek(0x103) == 0xF2 && m.peek(0x108) == 0x70);
    save(dir, "arm_enter");
    CHECK(!strcmp(m.status(), "Digits set the data, + the next"));
    armKeys("M0100SS");
    CHECK(m.registerValue(0) == 0x42 && m.registerValue(2) == 0x34 + 0x100 && m.registerValue(15) == 0x106);
    armKeys("R789ABCDEF");
    CHECK(m.registerValue(7) == 0x89ABCDEF);
    save(dir, "arm_register");
    armKeys("G");
    CHECK(m.inMonitor() && m.digit(7) == 0x5B);
    save(dir, "arm_ended");

    tap(420, 24); // the menu: the counter
    save(dir, "arm_menu");
    tap(240, 246);
    CHECK(m.peek(0x100) == 0 && m.peek(0x101) == 0x24);
    save(dir, "arm_loaded");
    armKeys("SSSSSSS");
    save(dir, "arm_step");
    armKeys("G");
    run(5000);
    CHECK(!m.inMonitor());
    save(dir, "arm_counter");
    armKeys(".");
    CHECK(m.inMonitor());
    m.poke(0x100, 0);
    m.poke(0x101, 0xDE);
    armKeys("M0100G");
    save(dir, "arm_fault");

    sent.clear();
    for (const char *p = retro::kArmTrainerPrograms.items[3].tape; *p; p++) armTrainer.receive(*p);
    run(50);
    CHECK(sent.find("bytes at $0100, press GO") != std::string::npos);
    armKeys("G");
    run(300);
    sent.clear();
    for (char c : {'H', 'I', '\r', '\n'}) armTrainer.receive(c);
    run(100);
    CHECK(sent == "HI\r\n");
    save(dir, "arm_teletype");
    tap(240, 370);
    save(dir, "arm_code");
}

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : ".";
    lv_init();
    lv_tick_set_cb([]() -> uint32_t { return clockMs; });
    lv_display_t *d = lv_display_create(kScreenWidth, kScreenHeight);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
    lv_display_set_flush_cb(d, flush);
    lv_display_set_buffers(d, drawBuffer, nullptr, sizeof drawBuffer, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_indev_t *indev = lv_indev_create();
    lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(indev, [](lv_indev_t *, lv_indev_data_t *data) {
        data->point = finger;
        data->state = fingerDown ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    });
    lv_timer_set_period(lv_indev_get_read_timer(indev), 10);
    home::create(emulators, sizeof emulators / sizeof *emulators);
    save(dir, "home");
    CHECK(!home::current());
    tap(240, 60); // nothing there
    CHECK(!home::current());
    tap(240, 167);
    CHECK(home::current() == &kim1);

    // Every digit key, in both modes
    keys("@0123");
    CHECK(kim.point() == 0x0123);
    keys("4567");
    CHECK(kim.point() == 0x4567);
    keys("89AB");
    CHECK(kim.point() == 0x89AB);
    keys("CDEF");
    CHECK(kim.point() == 0xCDEF);
    keys("@0200#A9+42+00");
    CHECK(kim.peek(0x0200) == 0xA9 && kim.peek(0x0201) == 0x42 && kim.peek(0x0202) == 0x00);
    keys("@0200G"); // LDA #$42; BRK
    CHECK(kim.registers().a == 0x42 && kim.inMonitor());
    keys("@0200");
    save(dir, "monitor");

    // The gap between two keys belongs to one of them.
    keys("@0000");
    tap(122, 436 + 5 * 65);
    tap(125, 436 + 5 * 65);
    CHECK((kim.point() & 0xFF) == 0x01);

    keys("S"); // single step, on and off
    CHECK(kim.sst);
    save(dir, "sst");
    keys("S");
    CHECK(!kim.sst);

    // Load the counter from the menu and run it.
    tap(420, 24);
    save(dir, "menu");
    keys("5"); // only closes the menu, which covers the keys
    CHECK((kim.point() & 0xF) != 5);
    tap(420, 24);
    tap(240, 260);
    CHECK(kim.point() == 0x0200 && kim.peek(0x0200) == 0xD8);
    save(dir, "loaded");
    keys("G");
    CHECK(!kim.inMonitor());
    run(1000);
    flushedPixels = 0;
    run(1000);
    printf("counter: %lu pixels redrawn per second\n", flushedPixels);
    save(dir, "counter");

    // The disassembly follows the program; a tap switches it to the teletype.
    save(dir, "code_running");
    keys("T@0200");
    save(dir, "code");
    keys("SGGG"); // step through it
    CHECK(kim.inMonitor() && kim.point() == 0x0205);
    save(dir, "code_step");
    keys("S@1F1F");
    save(dir, "code_rom");
    tap(240, 235); // the registers stay
    save(dir, "code_registers");
    tap(240, 340);
    save(dir, "code_teletype");
    tap(240, 340);
    keys("@0200G");
    CHECK(!kim.inMonitor());

    // Going home pauses the program, and opening the KIM-1 again resumes it.
    tap(316, 24);
    CHECK(!home::current());
    const uint16_t count = kim.point();
    const uint8_t low = kim.peek(retro::Kim1::INH);
    run(1000);
    CHECK(kim.point() == count && kim.peek(retro::Kim1::INH) == low);
    save(dir, "home_paused");
    tap(240, 167);
    CHECK(home::current() == &kim1 && !kim.inMonitor());
    run(1000);
    CHECK(kim.peek(retro::Kim1::INH) != low);
    save(dir, "resumed");
    keys("T");
    CHECK(kim.inMonitor());

    // Load the teletype program over the serial port, then type on it.
    sent.clear();
    for (const char *p = retro::kKim1Programs.items[3].tape; *p; p++) kim1.receive(*p);
    run(50);
    CHECK(sent.find("bytes at $0200, press GO") != std::string::npos);
    keys("G");
    sent.clear();
    for (char c : {'H', 'I', '\r', '\n'}) kim1.receive(c);
    run(100);
    CHECK(sent == "HI\r\r\n");
    save(dir, "teletype");
    keys("R");
    CHECK(kim.inMonitor());

    // What the program prints covers the code only until it stops.
    keys("@0200G");
    kim1.receive('A');
    run(100);
    save(dir, "code_covered");
    keys("T");
    save(dir, "code_back");

    tap(316, 24);
    testSdk85(dir);
    tap(316, 24);
    testSdk86(dir);
    tap(316, 24);
    testMpf1(dir);
    tap(316, 24);
    testTec1(dir);
    tap(316, 24);
    testAcorn1(dir);
    tap(316, 24);
    testArmTrainer(dir);

    puts(failures ? "FAILED" : "ui: all tests passed");
    return failures != 0;
}
