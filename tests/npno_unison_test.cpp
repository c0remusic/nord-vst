// PIANO UNISON (npno/unison.hpp) against the ARM's two voices, on the files the
// firmware ran with: Velvet Grand Med 6.1 (every key at velocity 100, and
// UNISON 1..3 at velocities 1, 64, 127), EP4 Mk5 80s Lrg 6.1 and Black Upright
// Med 6.1 (velocities 40 and 100).
//
// Per note-on (tests/npno_unison_cases.inc):
//   1. the second voice's root is the instrument's unisonZone root;
//   2. both gain words, the main voice's at the note's key sum and the second
//      voice's at its root key's, equal the Q23 level the player computes;
//   3. the detunes are +T and -T of unisonCents.
// The pan words (0x5A / 0x26, mirrored) were asserted on every case when the
// table was generated, and are the constants of unison.hpp.
// Known-bad: the second voice levelled at the played note's key sum, and the
// second voice taken at the note's own root, must each miss.
//
// Usage:
//     npno_unison_test <content/piano>

#include "../source/npno/npno.hpp"
#include "../source/npno/touch.hpp"
#include "../source/npno/unison.hpp"

#include <bit>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

using namespace nordvst;

namespace {

struct UnisonCase {
    const char* sound;
    int setting, note, velocity, root;
    std::uint32_t mainWord, secondWord;
    int mainCents, secondCents;
};

#include "npno_unison_cases.inc"

int failures = 0;

void check(bool ok, const std::string& what) {
    if (!ok) {
        ++failures;
        std::printf("  FAIL  %s\n", what.c_str());
    }
}

nsmp::Instrument layoutOf(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in), {}};
    const auto header = npno::parseHeader(bytes);
    return header.ok ? npno::layout(header) : nsmp::Instrument{};
}

// The Q23 amplitude a float gain word carries.
std::uint32_t q23(std::uint32_t word) { return std::uint32_t(std::bit_cast<float>(word) * 8388608.0f); }

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: npno_unison_test <content/piano>\n");
        return 2;
    }
    std::map<std::string, nsmp::Instrument> sounds;
    int ownKeySum = 0, ownRoot = 0;
    for (const auto& c : kUnison) {
        auto& inst = sounds[c.sound];
        if (!inst.ok) inst = layoutOf(std::string(argv[1]) + "/" + c.sound);
        if (!inst.ok) {
            check(false, std::string(c.sound) + " does not load");
            continue;
        }
        const std::string at = std::string(c.sound) + " U" + std::to_string(c.setting) + " n"
                               + std::to_string(c.note) + " v" + std::to_string(c.velocity);
        const int position = npno::velocityPosition(npno::Touch::medium, c.velocity);
        const auto* zone = inst.zoneFor(c.note, position);
        const auto voice = zone ? npno::unisonVoice(inst, *zone, position) : npno::UnisonVoice{};
        const auto* second = voice.zone;
        if (!second) {
            check(false, at + ": no zone");
            continue;
        }
        check(second->rootKey == c.root,
              at + ": second voice on root " + std::to_string(second->rootKey) + ", firmware " + std::to_string(c.root));
        const auto main = npno::noteQ23(zone->level, position, inst.keySum[std::size_t(c.note)], 0, false);
        const auto other = npno::noteQ23(second->level, position, inst.keySum[std::size_t(voice.levelKey)], 0, false);
        check(main == q23(c.mainWord), at + ": main level " + std::to_string(main) + ", firmware "
                                           + std::to_string(q23(c.mainWord)));
        check(other == q23(c.secondWord), at + ": second level " + std::to_string(other) + ", firmware "
                                              + std::to_string(q23(c.secondWord)));
        check(npno::unisonCents(c.setting, c.note) == c.mainCents && -npno::unisonCents(c.setting, c.note) == c.secondCents,
              at + ": detune " + std::to_string(npno::unisonCents(c.setting, c.note)) + ", firmware "
                  + std::to_string(c.mainCents) + " / " + std::to_string(c.secondCents));
        ownKeySum += npno::noteQ23(second->level, position, inst.keySum[std::size_t(c.note)], 0, false) != q23(c.secondWord);
        ownRoot += zone->rootKey != c.root;
    }
    check(ownKeySum > 0, "known-bad: the second voice at the played note's key sum matches every case");
    check(ownRoot > 0, "known-bad: the second voice on the note's own root matches every case");
    std::printf("npno_unison: %zu cases, known-bad misses %d (key sum) and %d (own root)\n",
                std::size(kUnison), ownKeySum, ownRoot);
    if (failures) {
        std::printf("%d failures\n", failures);
        return 1;
    }
    std::printf("all tests passed\n");
    return 0;
}
