#pragma once
// PIANO SELECT's TYPE key (manual p. 24): the types in the firmware's order (category.hpp kPianoTypes), the
// next one that has a piano, and which piano of it. Run on the Stage 4's ARM, OS v1.66
// (tools/ndm1_piano_type_oracle.py, VERIFIED run, tests/golden/piano_type_arm.h):
// - a press goes to the next type with a piano, round past the last; alone in the list, a type stays, and
//   an empty list does nothing;
// - it lands on the last piano chosen in that type, on either layer, and on the type's first until then;
// - the piano the press leaves counts as chosen too. A layer put in focus does not.
// The Stage's own list of a type is in the order its library stores; here it is the list's. Framework-free.

#include <cstddef>
#include <span>

namespace nordvst::pianotypes {

inline constexpr int kCount = 6;
// The panel's words for them (RackLayout.h, the options of the selector "piano.select").
inline constexpr const char* kOptions[kCount] = {"GRAND", "UPRIGHT", "ELECTRIC", "CLAV", "DIGITAL", "MISC"};

/** The place of the piano a press on `type` loads: `last`, the one last chosen (-1 for none), when it is there
    and of the type, else the type's first; -1 for a type without one. `types` is each listed piano's type. */
[[nodiscard]] inline int pianoOf(int type, std::span<const int> types, int last = -1) {
    if (last >= 0 && last < int(types.size()) && types[std::size_t(last)] == type) return last;
    for (std::size_t i = 0; i < types.size(); ++i)
        if (types[i] == type) return int(i);
    return -1;
}

/** The type TYPE goes to from `type` (-1 for no piano: the first, ASSUMED, for the Stage's layer always has
    a type); -1 when no piano is listed. */
[[nodiscard]] inline int nextType(int type, std::span<const int> types) {
    for (int step = 1; step <= kCount; ++step)
        if (const int next = (type + step) % kCount; pianoOf(next, types) >= 0) return next;
    return -1;
}

}  // namespace nordvst::pianotypes
