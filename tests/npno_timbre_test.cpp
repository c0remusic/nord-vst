// PIANO TIMBRE (npno/timbre.hpp) against the firmware's own numbers.
//
//   1. The 108 gain words the ARM wrote for a new voice, mode forced
//      (nd-matrix-1 piano-timbre-gain-cases.json): 11 modes and none, keys
//      24, 60, 96, velocities 30, 80, 127. Each case also pins the curve-6
//      internal velocity r8.
//   2. The edit-to-mode map of the handler 0xC011EC2C, per class.
//   3. The class byte, read from the files: Clavinet D6 4, Velvet Grand 5,
//      Felt Upright 6, EP1 2, Wurlitzer 1 3, EGrand 1, Marimba 16.
//   4. Known-bad: the words read one mode off must fail, or the mode is not
//      what the check looks at.
//
// Usage:
//     npno_timbre_test <content/piano>

#include "../source/npno/npno.hpp"
#include "../source/npno/timbre.hpp"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace nordvst;

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    if (!ok) {
        ++failures;
        std::printf("  FAIL  %s\n", what.c_str());
    }
}

struct Case {
    int mode, key, velocity, r8;
    std::uint32_t word;
};

const Case kCases[] = {
#include "npno_timbre_cases.inc"
};

std::uint32_t floatWord(std::uint32_t q23) {
    const float f = float(q23) / 8388608.0f;
    std::uint32_t bits;
    std::memcpy(&bits, &f, sizeof bits);
    return bits;
}

int mismatches(int modeShift, bool report) {
    int bad = 0;
    for (const auto& c : kCases) {
        const int mode = c.mode ? c.mode + modeShift : 0;
        const auto got = floatWord(npno::timbreQ23(mode, c.key, c.velocity));
        if (got != c.word) {
            ++bad;
            if (report)
                std::printf("  mode %#x key %d velocity %d: %08x, firmware %08x\n", c.mode, c.key,
                            c.velocity, got, c.word);
        }
    }
    return bad;
}

int classOf(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in), {}};
    const auto header = npno::parseHeader(bytes);
    return header.ok ? header.soundClass : -2;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: npno_timbre_test <content/piano>\n");
        return 2;
    }
    const std::string dir = argv[1];

    check(std::size(kCases) == 108, "108 oracle cases");
    for (const auto& c : kCases)
        check(npno::timbre_tables::kR8[std::size_t(c.velocity - 1)] == c.r8,
              "r8 of velocity " + std::to_string(c.velocity));
    const int bad = mismatches(0, true);
    std::printf("gain words: %d of %zu equal the firmware\n", int(std::size(kCases)) - bad,
                std::size(kCases));
    check(bad == 0, "every gain word");
    check(mismatches(1, false) > 0, "known-bad: one mode off must mismatch");

    struct Map { int soundClass, edit, mode; };
    for (const auto& m : std::initializer_list<Map>{
             {-1, 0, -1}, {-1, 1, 0x10}, {-1, 2, 0x11}, {-1, 3, 0x12}, {-1, 5, 0x10},
             {1, 1, 0x10}, {5, 1, 0x19}, {6, 1, 0x19}, {6, 3, 0x12}, {2, 0, -1},
             {2, 1, 0x13}, {3, 5, 0x17}, {4, 3, -1}, {16, 2, 0x11}})
        check(npno::timbreMode(m.soundClass, m.edit) == m.mode,
              "class " + std::to_string(m.soundClass) + " edit " + std::to_string(m.edit));

    struct Count { int soundClass; bool five; int settings; };
    for (const auto& c : std::initializer_list<Count>{{1, false, 4}, {2, false, 6}, {3, false, 6}, {2, true, 4}, {4, false, 1}, {5, false, 4},
                                                      {5, true, 4}, {6, false, 4}, {7, false, 4}, {14, false, 4}, {15, true, 4}, {16, false, 4}, {-1, false, 4}})
        check(npno::timbreCount(c.soundClass, c.five) == c.settings,
              "class " + std::to_string(c.soundClass) + (c.five ? ", version 5" : "") + ": " + std::to_string(c.settings) + " settings");
    for (const int soundClass : {1, 2, 3, 5, 6, 7, 14, 16})
        for (int edit = 0; edit < 8; ++edit)
            check(npno::timbreMode(soundClass, edit) == npno::timbreMode(soundClass, edit % npno::timbreCount(soundClass, false)),
                  "class " + std::to_string(soundClass) + ", edit " + std::to_string(edit) + ": plays as its remainder");

    struct File { const char* name; int soundClass; };
    for (const auto& f : std::initializer_list<File>{
             {"Clavinet D6  6.1.npno", 4}, {"Velvet Grand Med 6.1.npno", 5},
             {"Felt Upright Lrg 6.2.npno", 6}, {"EP1 Deep Timbre Lrg 6.1.npno", 2},
             {"Wurlitzer 1  6.3.npno", 3}, {"EGrand 3 Sml 6.1.npno", 1},
             {"Marimba  6.1.npno", 16}})
        check(classOf(dir + "/" + f.name) == f.soundClass, std::string("class of ") + f.name);

    std::printf("%s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
