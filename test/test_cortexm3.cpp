// Compares the Cortex-M3 with QEMU's, on random instructions.
//   test_cortexm3 make SEED cases.bin             writes cases
//   test_cortexm3 check cases.bin results.bin     compares the results with ours
// See cortexm3_qemu.s for the formats, and run.sh for how to run it.
#include <stdlib.h>
#include <string.h>

#include <random>
#include <vector>

#include "../src/cortexm3.h"
#include "check.h"

using retro::CortexM3;

namespace {

constexpr uint32_t kField = 0x21000000, kFieldSize = 0x800000, kCode = 0x21400000;
constexpr uint32_t kData = 0x20010000, kWords = 2048, kDataSize = kWords * 4;
constexpr int kCases = 50000;

struct Case {
    uint32_t r[15], apsr;
    uint16_t code[6];
    uint32_t spare;
};
struct Result {
    uint32_t r[16], xpsr, exception, sum, spare;
};
static_assert(sizeof(Case) == 80 && sizeof(Result) == 80, "as in cortexm3_qemu.s");

struct Memory final : retro::BusM3 {
    uint8_t data[kDataSize];
    uint8_t code[12];
    bool outside = false;

    bool read(uint32_t addr, int size, uint32_t &value) override {
        value = 0;
        for (int i = 0; i < size; i++) {
            const uint32_t a = addr + uint32_t(i);
            uint32_t byte;
            if (a - kData < kDataSize) byte = data[a - kData];
            else if (a - kCode < sizeof code) byte = code[a - kCode];
            else if (a - kField < kFieldSize) byte = a & 1 ? 0xDF : 0;
            else return !(outside = true);
            value |= byte << (8 * i);
        }
        return true;
    }
    bool write(uint32_t addr, int size, uint32_t value) override {
        if (addr - kData > kDataSize - uint32_t(size)) return !(outside = true);
        for (int i = 0; i < size; i++) data[addr - kData + uint32_t(i)] = uint8_t(value >> (8 * i));
        return true;
    }
};

Memory memory;
CortexM3 cpu(memory);

// False if the case can't be compared.
bool run(const Case &c, Result &result) {
    uint32_t pattern = 0;
    for (uint32_t i = 0; i < kWords; i++, pattern += 0x9E3779B1) memcpy(memory.data + 4 * i, &pattern, 4);
    memcpy(memory.code, c.code, sizeof c.code);
    // The exception frame that starts the case in QEMU
    const uint32_t frame[8] = {c.r[0], c.r[1], c.r[2], c.r[3], c.r[12], c.r[14], kCode, c.apsr | 0x01000000};
    memcpy(memory.data + (c.r[13] - 32 - kData), frame, sizeof frame);
    memory.outside = false;
    cpu.reset();
    memcpy(cpu.r, c.r, sizeof c.r);
    cpu.r[15] = kCode;
    cpu.setApsr(c.apsr);
    for (int steps = 0; !cpu.event; steps++) {
        uint32_t op, low;
        if (steps == 20 || !memory.read(cpu.r[15], 2, op) || !memory.read(cpu.r[15] + 2, 2, low)) return false;
        // These change what the handler sees: CPS, and MSR but for the flags
        if ((op & 0xFFE0) == 0xB660 || ((op & 0xFFE0) == 0xF380 && (low & 0xD000) == 0x8000 && low & 0xFC)) return false;
        cpu.step();
    }
    if (memory.outside || cpu.event == CortexM3::Sleep || cpu.event == CortexM3::Breakpoint) return false;
    const uint32_t sp = cpu.r[13];
    if (sp - kData < 64 || sp - kData > kDataSize) return false; // no room for the exception
    memcpy(result.r, cpu.r, sizeof result.r);
    result.xpsr = cpu.apsr() | uint32_t(cpu.it & 3) << 25 | uint32_t(cpu.it >> 2) << 10;
    result.exception = cpu.event == CortexM3::Service ? 11 : 3;
    memset(memory.data + (sp - 40 - kData), 0, 40);
    uint32_t sum = 0;
    for (uint32_t i = 0; i < kWords; i++) {
        uint32_t word;
        memcpy(&word, memory.data + 4 * i, 4);
        sum = word + (sum >> 1 | sum << 31);
    }
    result.sum = sum;
    return true;
}

// What ARM's manual calls unpredictable: QEMU and real processors differ. SP is
// also left out of most places where it's rarely useful.
bool bad(uint32_t r) { return r == 13 || r == 15; }

bool unpredictable16(uint32_t op) {
    const uint32_t rn = op >> 8 & 7, rm = op >> 3 & 15, rd = (op & 7) | (op >> 4 & 8);
    if (op >> 11 == 0x18) return op >> rn & 1 && op & ((1u << rn) - 1); // STM of its base, not as the first
    if (op == 0xBABC) return true; // HLT, which QEMU takes as a call to the host
    if ((op & 0xFFF0) == 0xB650) return true; // SETEND, which can end QEMU
    if (op >> 8 == 0x47) return op & 7 || rm == 15;
    if (op >> 8 == 0x45) return (rd < 8 && rm < 8) || rd == 15 || rm == 15;
    if (op >> 8 == 0x44) return rd == 15 && rm == 15;
    return false;
}

bool unpredictable32(uint32_t op, uint32_t low) {
    const uint32_t rn = op & 15, rt = low >> 12, rd = low >> 8 & 15, rm = low & 15;
    const uint32_t which = op >> 5 & 15;
    const bool loads = op & 0x10, writes = op & 0x20;
    if ((op & 0xFE40) == 0xE800) { // LDM, STM
        if (rn == 15 || low & 0x2000 || !(low & (low - 1)) || (writes && low >> rn & 1)) return true;
        return loads ? low >> 14 == 3 : low >> 15;
    }
    if ((op & 0xFE40) == 0xE840) {
        if (op & 0x120) return bad(rt) || bad(rd) || (loads && rt == rd) || (writes && (rn == rt || rn == rd || rn == 15)) || (!loads && rn == 15);
        if (!(op & 0x80)) return bad(rt) || rn == 15 || (loads ? rd != 15 : bad(rd) || rd == rn || rd == rt);
        if (loads && (low & 0xE0) == 0) return low >> 8 != 0xF0 || rn == 13 || bad(rm);
        return bad(rt) || rn == 15 || rd != 15 || (loads ? rm != 15 : bad(rm) || rm == rn || rm == rt);
    }
    if ((op & 0xFE00) == 0xEA00 || (op & 0xFA00) == 0xF000) {
        const bool reg = op >> 12 == 14;
        if (!reg && low & 0x8000) goto branches;
        if (reg ? low & 0x8000 || bad(rm) : !(op & 0x400) && low >> 12 && low >> 12 < 4 && !(low & 0xFF)) return true;
        const bool sum = which == 8 || which == 13;
        if (rn == 13 && !sum) return true;
        if (rn == 15 && which != 2 && which != 3) return true;
        if (rd == 13) return !(sum && rn == 13 && (!reg || (low & 0x7030) == 0));
        return rd == 15 && (!loads || (which != 0 && which != 4 && which != 8 && which != 13));
    }
    if ((op & 0xFA00) == 0xF200 && !(low & 0x8000)) {
        const uint32_t kind = op >> 4 & 31;
        if (kind == 0 || kind == 10) return rd == 15 || (rd == 13 && rn != 13);
        if (kind == 4 || kind == 12) return bad(rd);
        return bad(rd) || rn == 13 || (rn == 15 && kind != 22) || op & 0x400 || low & 0x20;
    }
branches:
    if (op >> 11 == 0x1E) {
        if ((low & 0xD000) != 0x8000 || (op >> 7 & 7) != 7) return false;
        const uint32_t special = low & 0xFF;
        switch (op >> 4 & 0x7F) {
        case 0x38: return bad(rn) || (low & 0xFF00) != 0x8800 || special > 3;
        case 0x3A: return rn != 15 || low >> 8 != 0x80;
        case 0x3B: return rn != 15 || low >> 8 != 0x8F;
        case 0x3E: return rn != 15 || low >> 12 != 8 || bad(rd) || (special > 3 && special != 8);
        default: return false;
        }
    }
    if ((op & 0xFE00) == 0xF800) {
        const uint32_t size = op >> 5 & 3;
        const bool immediate = !(op & 0x80) && rn != 15 && low & 0x800;
        if (!immediate && !(op & 0x80) && rn != 15 && bad(rm)) return true;
        if (rt == 13 && size != 2) return true;
        if (rt == 15 && (!loads || size == 1)) return true;
        if (immediate && low & 0x100 && (rn == rt || rt == 15) && (rn == rt || size != 2)) return true;
        if (immediate && (low & 0x700) == 0x600 && bad(rt)) return true;
        if (rt == 15 && size == 0 && immediate && (low & 0x700) != 0x400) return true;
        return false;
    }
    if ((op & 0xFF00) == 0xFA00) {
        if (bad(rd) || bad(rm) || rn == 13) return true;
        if (op & 0x80) return rn != rm;
        return low & 0x80 ? low & 0x40 : rn == 15;
    }
    if ((op & 0xFFF0) == 0xFB00 && rt == 15 && low & 0x10) return true; // MLS
    if ((op & 0xFF00) == 0xFB00) return bad(rn) || bad(rm) || bad(rd) || rt == 13 || (op & 0x80 && (op & 0x50) != 0x10 && (rt == rd || rt == 15));
    return false;
}

// The Cortex-M4's: undefined here, but QEMU runs some of them.
bool dsp(uint32_t op, uint32_t low) {
    if ((op & 0xFF60) == 0xF320 && !(low & 0xF0C0)) return true;                   // SSAT16, USAT16
    if ((op & 0xFF80) == 0xFA00 && low & 0x80) return (op & 15) != 15 || op & 0x20; // SXTAB and others
    if ((op & 0xFF80) == 0xFB00) return op & 0x70 || low & 0xE0;                   // SMLABB and others
    return (op & 0xFF80) == 0xFB80 && low & 0xF0 && (low & 0xF0) != 0xF0;
}

bool unpredictable(const uint16_t *code) {
    int i = 0;
    if (code[0] >> 8 == 0xBF && code[0] & 15) {
        const uint32_t mask = code[0] & 15;
        if ((code[0] >> 4 & 15) == 14 && mask & (mask - 1)) return true;
        i = 1;
    }
    for (; i < 5; i++) {
        if (code[i] >= 0xE800) {
            const uint32_t op = code[i], low = code[i + 1];
            if (i && op >> 11 == 0x1E && (low & 0xD000) == 0x8000 && (op >> 7 & 7) != 7) return true; // B in an IT block
            return dsp(op, low) || unpredictable32(op, low);
        }
        if (unpredictable16(code[i])) return true;
    }
    return false;
}

int make(unsigned seed, const char *path) {
    std::mt19937 random(seed);
    const auto pick = [&](uint32_t n) { return uint32_t(random() % n); };
    std::vector<Case> cases;
    while (cases.size() < kCases) {
        Case c = {};
        for (uint32_t &r : c.r) {
            const uint32_t kind = pick(10);
            r = kind < 5   ? kData + kDataSize / 4 + pick(kDataSize / 2)
                : kind < 6 ? pick(256)
                : kind < 7 ? (pick(2) ? 0x7FFFFFFFu : 0xFFFFFFFFu) + pick(3)
                : kind < 8 ? kCode + pick(4096)
                           : uint32_t(random());
            if (pick(2)) r &= ~3u;
        }
        c.r[13] = (kData + kDataSize / 4 + pick(kDataSize / 2)) & ~7u;
        c.apsr = pick(32) << 27;
        for (uint16_t &op : c.code) op = 0xDF00;
        const uint32_t kind = pick(10);
        if (kind < 3) {
            c.code[0] = uint16_t(pick(0xE800));
        } else if (kind < 8) {
            c.code[0] = uint16_t(0xE800 + pick(0x1800));
            c.code[1] = uint16_t(random());
            if (pick(3) == 0) c.code[1] |= 0xF000; // more of what needs ones there
        } else { // an IT block of 16-bit instructions, or one 32-bit one
            const uint32_t condition = pick(14);
            c.code[0] = uint16_t(0xBF00 | condition << 4 | (1 + pick(15)));
            if (pick(2)) {
                for (int i = 1; i < 5; i++) c.code[i] = uint16_t(pick(0xB000)); // no branches, nor IT
                for (int i = 1; i < 5; i++)
                    if (c.code[i] >> 8 == 0x47 || (c.code[i] & 0xFC87) == 0x4487) c.code[i] = 0x4240;
            } else {
                c.code[0] = uint16_t(0xBF08 | condition << 4);
                c.code[1] = uint16_t(0xE800 + pick(0x1800));
                c.code[2] = uint16_t(random());
            }
        }
        if (unpredictable(c.code)) continue;
        Result r;
        if (run(c, r)) cases.push_back(c);
    }
    FILE *f = fopen(path, "wb");
    const uint32_t n = kCases;
    if (!f || fwrite(&n, 4, 1, f) != 1 || fwrite(cases.data(), sizeof(Case), n, f) != n || fclose(f)) return 1;
    return 0;
}

int check(const char *casesPath, const char *resultsPath) {
    FILE *f = fopen(casesPath, "rb"), *g = fopen(resultsPath, "rb");
    uint32_t n;
    if (!f || !g || fread(&n, 4, 1, f) != 1) return printf("cortexm3: no results\n"), 1;
    int undefined = 0;
    for (uint32_t i = 0; i < n; i++) {
        Case c;
        Result theirs, ours = {};
        if (fread(&c, sizeof c, 1, f) != 1 || fread(&theirs, sizeof theirs, 1, g) != 1)
            return printf("cortexm3: the results end early\n"), 1;
        if (!run(c, ours)) return printf("cortexm3: a case that can't be compared\n"), 1;
        undefined += cpu.event == CortexM3::Undefined;
        bool same = ours.exception == theirs.exception;
        // After a fault in the middle of an instruction, only the fault counts.
        if (cpu.event == CortexM3::Service || cpu.event == CortexM3::Undefined) {
            same = same && ours.sum == theirs.sum && !((ours.xpsr ^ theirs.xpsr) & 0xFE00FC00);
            for (int k = 0; k < 16; k++) same = same && ours.r[k] == theirs.r[k];
        }
        // A misaligned STREX faults, but not in QEMU without an LDREX before it.
        const uint32_t op = c.code[c.code[0] >> 8 == 0xBF];
        if (cpu.event == CortexM3::Unaligned && (op & 0xFFF0) == 0xE840) same = true;
        if (same) continue;
        failures++;
        if (failures > 40) continue;
        printf("%04X %04X %04X %04X %04X, event %d:", c.code[0], c.code[1], c.code[2], c.code[3], c.code[4], cpu.event);
        for (int k = 0; k < 16; k++)
            if (ours.r[k] != theirs.r[k]) printf(" R%d %08X, QEMU %08X;", k, ours.r[k], theirs.r[k]);
        if ((ours.xpsr ^ theirs.xpsr) & 0xFE00FC00) printf(" PSR %08X, QEMU %08X;", ours.xpsr, theirs.xpsr & 0xFE00FC00);
        if (ours.exception != theirs.exception) printf(" exception %d, QEMU %d;", ours.exception, theirs.exception);
        if (ours.sum != theirs.sum) printf(" memory differs");
        printf("\n");
    }
    if (failures) printf("cortexm3: FAILED, %d of %u differ\n", failures, n);
    else printf("cortexm3: %u cases agree with QEMU, %d of them undefined\n", n, undefined);
    return failures != 0;
}

} // namespace

int main(int argc, char **argv) {
    if (argc == 4 && !strcmp(argv[1], "make")) return make(unsigned(atoi(argv[2])), argv[3]);
    if (argc == 4 && !strcmp(argv[1], "check")) return check(argv[2], argv[3]);
    return 2;
}
