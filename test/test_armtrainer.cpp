#include <string.h>

#include <initializer_list>

#include "../src/armtrainer.h"
#include "../src/programs.h"
#include "check.h"

using retro::ArmTrainer;

static const uint8_t kHex[16] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07,
                                 0x7F, 0x6F, 0x77, 0x7C, 0x39, 0x5E, 0x79, 0x71};

// Digits, and M(EM) R(EG) S(TEP) G(O) + - X for reset and . for stop
static void keys(ArmTrainer &m, const char *names) {
    for (; *names; names++) {
        const char *digits = "0123456789ABCDEFMRSG-+X.";
        m.press(uint8_t(strchr(digits, *names) - digits));
        m.run(20000);
    }
}

static const char *shown(const ArmTrainer &m) {
    static char text[9];
    for (int i = 0; i < 8; i++) {
        const uint8_t lit = m.digit(i) & 0x7F;
        text[i] = lit ? '?' : ' ';
        for (int d = 0; d < 16; d++)
            if (kHex[d] == lit) text[i] = "0123456789ABCDEF"[d];
    }
    return text;
}

static bool shows(const ArmTrainer &m, const char *text) {
    if (!strcmp(shown(m), text)) return true;
    printf("shows '%s', not '%s'; %s\n", shown(m), text, m.status());
    return false;
}
static bool says(const ArmTrainer &m, const char *text) {
    if (strstr(m.status(), text)) return true;
    printf("says '%s', not '%s'\n", m.status(), text);
    return false;
}

static void enterAndRun() {
    ArmTrainer m;
    CHECK(shows(m, "01000000"));
    CHECK(m.digit(0) & 0x80 && !(m.digit(4) & 0x80)); // the points show where digits go
    keys(m, "+2042+3001+DF01+4770"); // MOVS R0,#42; ADDS R0,#1; SVC 1; BX LR
    CHECK(m.digit(4) & 0x80 && shows(m, "01064770"));
    CHECK(m.peek(0x100) == 0x42 && m.peek(0x101) == 0x20);
    keys(m, "--");
    CHECK(shows(m, "01023001"));
    CHECK(m.codeAddress() == 0x102);
    keys(m, "G");
    CHECK(m.inMonitor() && shows(m, "00000043") && says(m, "ended"));
    CHECK(m.registerValue(0) == 0x43 && m.registerValue(15) == 0x100);
    keys(m, "R0");
    CHECK(shows(m, "00000043") && says(m, "R0:"));
    keys(m, "G"); // again, from any view
    CHECK(shows(m, "00000043") && says(m, "ended"));
    keys(m, "M");
    CHECK(shows(m, "01002042"));
}

static void stepping() {
    ArmTrainer m;
    // MOVS R0,#5; CMP R0,#5; ITE EQ; MOVEQ R1,#1; MOVNE R1,#2; BL 0110; BKPT 7; at 0110: MOVW R2,#1234; BX LR
    keys(m, "+2005+2805+BF0C+2101+2102+F000+F801+BE07");
    keys(m, "M0110+F241+2234+4770M0100");
    keys(m, "S");
    CHECK(shows(m, "01022805") && m.registerValue(0) == 5 && says(m, "0102"));
    keys(m, "SSS");
    CHECK(m.registerValue(1) == 1 && m.registerValue(15) == 0x108);
    keys(m, "S"); // skipped, as it's for NE
    CHECK(m.registerValue(1) == 1 && m.registerValue(15) == 0x10A);
    keys(m, "S");
    CHECK(m.registerValue(15) == 0x110 && m.registerValue(14) == 0x10F && m.codeAddress() == 0x110);
    keys(m, "SS");
    CHECK(m.registerValue(2) == 0x1234 && shows(m, "010EBE07"));
    keys(m, "M0100G");
    CHECK(says(m, "Breakpoint at 010E") && shows(m, "010EBE07"));
    keys(m, "M010E+4770-G"); // goes on from the PC, and BX LR returns to itself
    CHECK(!m.inMonitor() && m.registerValue(15) == 0x10E);
}

static void registers() {
    ArmTrainer m;
    keys(m, "R");
    CHECK(says(m, "Which"));
    keys(m, "712345678");
    CHECK(m.registerValue(7) == 0x12345678 && shows(m, "12345678") && says(m, "R7"));
    keys(m, "+");
    CHECK(says(m, "R8:") && shows(m, "00000000"));
    keys(m, "RD");
    CHECK(says(m, "SP:") && shows(m, "00004000"));
    keys(m, "M0200+0038+DF01+4770M0200G"); // MOVS R0,R7: a start leaves the registers alone
    CHECK(shows(m, "12345678"));
    keys(m, "X");
    CHECK(m.registerValue(7) == 0 && shows(m, "01000000") && m.peek(0x200) == 0x38);
}

static void run(ArmTrainer &m, std::initializer_list<uint16_t> code) {
    keys(m, "X");
    uint32_t at = 0x100;
    for (uint16_t op : code) {
        m.poke(at++, uint8_t(op));
        m.poke(at++, uint8_t(op >> 8));
    }
    keys(m, "G");
}

static void faults() {
    ArmTrainer m;
    run(m, {0xDE00});
    CHECK(says(m, "Undefined instruction at 0100") && m.inMonitor());
    run(m, {0x2001, 0x0780, 0x6800}); // MOVS R0,#1; LSLS R0,#30; LDR R0,[R0,#0]: the display
    CHECK(says(m, "nothing at 00004000")); // the display can be read, and then all of the RAM is run
    run(m, {0x4800, 0x6800, 0x0000, 0x2000}); // LDR R0,0104; LDR R0,[R0]
    CHECK(says(m, "There is nothing at 20000000") && m.registerValue(15) == 0x102);
    run(m, {0x2002, 0xC802}); // MOVS R0,#2; LDM R0!,{R1}
    CHECK(says(m, "Not a multiple of 4: 00000002"));
    run(m, {0x2002, 0x4700}); // BX R0
    CHECK(says(m, "even address, 0002"));
    run(m, {0xDF63});
    CHECK(says(m, "no SVC 63"));
    run(m, {0xE7FE}); // B 0100
    CHECK(!m.inMonitor());
    keys(m, ".");
    CHECK(m.inMonitor() && says(m, "Stopped at 0100"));
}

static void services() {
    ArmTrainer m;
    run(m, {0xDF02, 0xDF01, 0xE7FC}); // SVC 2; SVC 1; B 0100
    CHECK(!m.inMonitor() && shows(m, "        "));
    keys(m, "7");
    CHECK(shows(m, "00000007"));
    keys(m, "M+");
    CHECK(shows(m, "00000015")); // its code: function keys go to the program too
    keys(m, ".");
    CHECK(says(m, "Stopped at 0100"));
    keys(m, "S"); // waits for a key, which ends the step
    CHECK(!m.inMonitor());
    keys(m, "9");
    CHECK(m.inMonitor() && m.registerValue(0) == 9 && m.registerValue(15) == 0x102);

    run(m, {0xF04F, 0x30FF, 0xDF05, 0xE7FE}); // MOV R0,#FFFFFFFF; SVC 5: seven weeks
    for (int i = 0; i < 100; i++) m.run(10000);
    CHECK(!m.inMonitor() && m.registerValue(15) == 0x106);
    keys(m, ".X");
    run(m, {0x2061, 0xDF03, 0xDF04, 0xDF01, 0x4770}); // sends an A; receives nothing
    CHECK(!m.ttyOut.empty() && m.ttyOut.pop() == 'a' && shows(m, "FFFFFFFF"));
    m.ttyIn.push('Z');
    run(m, {0xDF04, 0xDF01, 0x4770});
    CHECK(shows(m, "0000005A"));

    // The time: MOV R7,#40000000; LDR R4,[R7,#14]; MOVS R0,#32; SVC 5; LDR R0,[R7,#14]; SUBS R0,R0,R4; SVC 1; BX LR
    run(m, {0xF04F, 0x4780, 0x697C, 0x2032, 0xDF05, 0x6978, 0x1B00, 0xDF01, 0x4770});
    for (int i = 0; i < 10; i++) m.run(10000);
    CHECK(m.registerValue(0) >= 50000 && m.registerValue(0) < 50020);
}

static void load(ArmTrainer &m, const char *name) {
    retro::TapeLoader loader(m);
    for (int i = 0; i < retro::kArmTrainerPrograms.count; i++)
        if (!strcmp(retro::kArmTrainerPrograms.items[i].name, name)) {
            CHECK(loader.load(retro::kArmTrainerPrograms.items[i].tape) && loader.start() == 0x100);
            return;
        }
    CHECK(!"no such program");
}

static void programs() {
    ArmTrainer m;
    load(m, "Counter");
    CHECK(shows(m, "01002400"));
    keys(m, "G");
    for (int i = 0; i < 1255; i++) m.run(10000); // 12.57 s with the key
    CHECK(shows(m, "00000125"));
    keys(m, ".");

    load(m, "Dice");
    keys(m, "G5");
    for (int i = 0; i < 77; i++) m.run(1234);
    keys(m, "1");
    char first[9];
    strcpy(first, shown(m));
    m.run(100000);
    CHECK(!strcmp(first, shown(m)));
    CHECK(first[2] >= '1' && first[2] <= '6' && first[5] >= '1' && first[5] <= '6' && first[0] == ' ');
    keys(m, "1");
    m.run(3210);
    keys(m, "1");
    CHECK(!m.inMonitor() && strcmp(first, shown(m)));
    keys(m, ".");

    load(m, "Tune");
    int16_t samples[512];
    while (m.readSound(samples, 512)) {}
    m.press(ArmTrainer::Go);
    int crossings = 0;
    bool high = false;
    for (int i = 0; i < 20; i++) { // 200 ms of E5, 659 Hz
        m.run(10000);
        for (size_t n; (n = m.readSound(samples, 512)) != 0;)
            for (size_t k = 0; k < n; k++)
                if ((samples[k] > 0) != high) high = !high, crossings++;
    }
    if (crossings < 255 || crossings > 272) printf("%d crossings\n", crossings), failures++;
    CHECK(shows(m, "00000003"));
    keys(m, ".");

    load(m, "Teletype");
    keys(m, "G");
    char text[128] = "";
    size_t n = 0;
    for (int i = 0; i < 50; i++) {
        if (i == 30) m.ttyIn.push('X'), m.ttyIn.push('\r');
        m.run(10000);
        while (!m.ttyOut.empty() && n < sizeof text - 1) text[n++] = char(m.ttyOut.pop());
    }
    CHECK(!strcmp(text, "\r\nHELLO FROM THE ARM\r\nTYPE ON YOUR PC\r\nX\r\n"));
    CHECK(m.digit(0) == 0x76 && m.digit(4) == 0x3F);
}

int main() {
    enterAndRun();
    stepping();
    registers();
    faults();
    services();
    programs();
    if (failures) return printf("armtrainer: FAILED\n"), 1;
    printf("armtrainer: all tests passed\n");
}
