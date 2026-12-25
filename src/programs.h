// Example programs, as paper tape or Intel HEX.
#pragma once

namespace retro {

struct Program {
    const char *name;
    const char *tape;
};
struct ProgramList {
    const Program *items;
    int count;
};
extern const ProgramList kKim1Programs, kSdk85Programs, kSdk86Programs, kMpf1Programs, kTec1Programs, kAcorn1Programs,
    kArmTrainerPrograms;

} // namespace retro
