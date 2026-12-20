// PIANO SELECT's TYPE key (PianoTypes.h) against the Stage 4's ARM: every step of golden/piano_type_arm.h
// lands on the type and the piano the firmware does. Known-bad: a type's first piano each time, a memory
// per layer, one that a layer put in focus writes, one that forgets the piano TYPE leaves.

#include "../source/nsmp/category.hpp"
#include "../source/plugin/PianoTypes.h"
#include "golden/piano_type_arm.h"

#include <array>
#include <cctype>
#include <cstdio>
#include <string>
#include <vector>

namespace {

namespace pt = nordvst::pianotypes;

int failures = 0;

void check(bool ok, const std::string& what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

enum class Memory { asPorted, none, perLayer, focusWrites, forgetsLeft };

/** The golden's steps that `memory` gets wrong. */
int wrong(Memory memory) {
    int bad = 0;
    for (const auto& s : kPianoTypeArm) {
        std::vector<int> types, number;   // a list as the editor's: the pianos, each with its type
        for (int t = 0; t < pt::kCount; ++t)
            for (int n = 0; n < s.pianos[t]; ++n) types.push_back(t), number.push_back(n);
        std::array<std::array<int, pt::kCount>, 2> last;
        for (auto& l : last) l.fill(-1);
        int focus = 0, on[2] = {types.empty() ? -1 : 0, types.empty() ? -1 : 0};
        const auto at = [&](int i) { return i < 0 ? 0 : types[std::size_t(i)]; };
        const auto lastOf = [&](int type) -> int& { return last[memory == Memory::perLayer ? std::size_t(focus) : 0][std::size_t(type)]; };
        const auto keep = [&] {
            if (on[focus] >= 0 && memory != Memory::none) lastOf(at(on[focus])) = on[focus];
        };
        for (const auto& step : s.steps) {
            if (step.step == 1) {
                on[focus] = pt::pianoOf(at(on[focus]), types) + step.arg;
                keep();
            } else if (step.step == 2) {
                focus = step.arg;
                if (memory == Memory::focusWrites) keep();
            } else {
                if (memory != Memory::forgetsLeft) keep();
                if (const int next = pt::nextType(at(on[focus]), types); next >= 0) {
                    on[focus] = pt::pianoOf(next, types, lastOf(next));
                    keep();
                }
            }
            const int i = on[focus];
            bad += at(i) != step.type || (i < 0 ? 0 : number[std::size_t(i)]) != step.piano;
        }
    }
    return bad;
}

}  // namespace

int main() {
    std::printf("PIANO SELECT's types\n");
    int steps = 0;
    for (const auto& s : kPianoTypeArm) steps += int(s.steps.size());
    check(wrong(Memory::asPorted) == 0 && steps > 30, "every step lands where the firmware's does (" + std::to_string(steps) + ")");
    check(wrong(Memory::none) > 0, "known-bad: always a type's first piano");
    check(wrong(Memory::perLayer) > 0, "known-bad: a memory a layer");
    check(wrong(Memory::focusWrites) > 0, "known-bad: a layer put in focus writes it");
    check(wrong(Memory::forgetsLeft) > 0, "known-bad: the piano TYPE leaves is not kept");

    const int types[] = {2, 0, 2};
    check(pt::nextType(-1, types) == 0 && pt::nextType(0, types) == 2 && pt::nextType(2, types) == 0 && pt::nextType(0, {}) == -1,
          "no piano: the first type there is; an empty list: none");
    check(pt::pianoOf(2, types, 2) == 2 && pt::pianoOf(2, types, 1) == 0 && pt::pianoOf(2, types, 9) == 0 && pt::pianoOf(4, types, 0) == -1,
          "a piano of another type, or one gone from the list, is not a type's last");
    bool words = true;
    for (int t = 0; t < pt::kCount; ++t) {
        std::string upper = nordvst::category::kPianoTypes[t].text;
        for (auto& c : upper) c = char(std::toupper(static_cast<unsigned char>(c)));
        words = words && upper == pt::kOptions[t];
    }
    check(words, "the panel's words are the firmware's types, in its order");
    return failures == 0 ? 0 : 1;
}
