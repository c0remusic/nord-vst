// Written by tools/ndm1_piano_type_oracle.py from the Stage 4 ARM (OS v1.66): do not edit.
// A scenario: the pianos of each type in the list, and the steps from layer A on type 0, piano 0:
// {step (0 TYPE pressed, 1 MODEL to piano `arg`, 2 layer `arg` in focus), arg, then the focused
// layer's type and piano}.
#pragma once
#include <vector>

struct PianoTypeStep { int step, arg, type, piano; };
struct PianoTypeScenario { int pianos[6]; std::vector<PianoTypeStep> steps; };
inline const std::vector<PianoTypeScenario> kPianoTypeArm{
    {{4, 3, 5, 0, 2, 2}, {{1, 3, 0, 3}, {0, 0, 1, 0}, {1, 2, 1, 2}, {0, 0, 2, 0}, {1, 3, 2, 3}, {0, 0, 4, 0}, {0, 0, 5, 0}, {0, 0, 0, 3}, {0, 0, 1, 2}, {0, 0, 2, 3}, {0, 0, 4, 0}, {0, 0, 5, 0}, {0, 0, 0, 3}}},
    {{4, 3, 5, 0, 2, 2}, {{0, 0, 1, 0}, {1, 1, 1, 1}, {2, 1, 0, 0}, {0, 0, 1, 1}, {0, 0, 2, 0}, {1, 1, 2, 1}, {2, 0, 1, 1}, {0, 0, 2, 1}}},
    {{4, 3, 5, 0, 2, 2}, {{1, 1, 0, 1}, {2, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 2, 0}, {0, 0, 4, 0}, {0, 0, 5, 0}, {0, 0, 0, 0}}},
    {{4, 3, 5, 0, 2, 2}, {{1, 1, 0, 1}, {0, 0, 1, 0}, {2, 1, 0, 0}, {2, 0, 1, 0}, {0, 0, 2, 0}, {0, 0, 4, 0}, {0, 0, 5, 0}, {0, 0, 0, 1}}},
    {{2, 0, 0, 0, 0, 0}, {{1, 1, 0, 1}, {0, 0, 0, 1}}},
    {{0, 0, 0, 0, 0, 0}, {{0, 0, 0, 0}}},
};
