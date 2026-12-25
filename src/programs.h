// Example programs, as paper tape.
#pragma once

namespace retro {

struct Program {
    const char *name;
    const char *tape;
};
extern const Program kPrograms[];
extern const int kProgramCount;

} // namespace retro
