#pragma once
// The ANALOG waves that play (SUB OSC 0 from ticket 03, SHAPE and SHAPE SINE from 05,
// SYNC from 06, MULTI and SUPER from 07, PURE and MISC from 10), in the
// firmware's category order, each with its firmware category and wave index
// (nd-matrix-1 docs/research/data/synth-wave-categories.csv, VERIFIED there by
// a walk of the firmware's wave table). A wave without a stage port yet is not
// in the list, so the panel cannot pick it (the user's choice, 2026-11-30);
// docs/synth-spec.md lists what is missing. SYNC's PULSE 33 and PULSE 10 play SYNC 3's
// stage on their own pulse words (sync.h, analog-port ticket 15). SUPER 2, 3 and 4 (Organ, Saw
// Bright, Square Bright) play SUPER's stage on their WAVE-registry tables (unison.h, `waveTable`
// below, ticket 15), silent without the OS image as the WAVE type is. SHAPE 1 plays its
// firmware stage (shapes.h, ticket 15). And SUB OSC 1 and 2, SYNC 0
// and SHAPE SINE 6 are out, which nd-matrix-1's
// engine plays as its legacy saw or sine (the user's choice, ticket 10).
//
// The panel's CAT list (tools/emit_layout.py DIALED) is these categories, in
// this order, and its WAVE list is a position in the category:
// panel_params_test holds the two together.

#include <algorithm>
#include <cstddef>

namespace nordvst::synth {

struct PlayableWave {
    const char* name;  // the display's WAVE name
    int firmwareCat;   // kOscCat
    int firmwareWave;  // the wave's index in its category
    int waveTable = -1;  // the WAVE-registry table its stage reads (wave_bank.h), or -1: none
};

// Grouped by category, in the firmware's order (kWaveCategories).
inline constexpr PlayableWave kWaves[] = {
    {"Sine", 0, 0},
    {"Triangle", 0, 1},
    {"Saw", 0, 2},
    {"Square", 0, 3},
    {"Pulse 33", 0, 4},
    {"Pulse 10", 0, 5},
    {"White Noise", 0, 6},
    {"Sub Square Saw", 1, 0},
    {"Triangle", 2, 1},
    {"Saw", 2, 2},
    {"Square", 2, 3},
    {"Pulse 33", 2, 4},
    {"Pulse 10", 2, 5},
    {"Chop Saw 1", 2, 6},
    {"Chop Saw 2", 2, 7},
    {"Chop Square", 2, 8},
    {"Triangle", 3, 0},
    {"Saw", 3, 1},
    {"Square", 3, 2},
    {"Half Sine", 3, 3},
    {"Parabolic", 3, 4},
    {"Saw", 4, 0},
    {"Square", 4, 1},
    {"Pulse", 4, 2},
    {"Squeeze", 4, 3},
    {"Fold", 4, 4},
    {"ESaw", 4, 5},
    {"Saw", 5, 0},
    {"Saw 8ve", 5, 1},
    {"Saw 5th", 5, 2},
    {"Saw 5th+", 5, 3},
    {"Saw 8ve 8ve+", 5, 4},
    {"Saw 8ve 5th+", 5, 5},
    {"Saw", 6, 0},
    {"Square", 6, 1},
    // SUPER 2..4 (types 24..26): one stage on one set of P words, each on the table the ARM sends
    // with it, 8 FullOrganPlus, 24 SawBright, 25 SqrBright (0xC01AE94C, 0xC01AE9B4, 0xC01AEA1C;
    // analog-port ticket 15's code-only run)
    {"Organ", 6, 2, 8},
    {"Saw Bright", 6, 3, 24},
    {"Square Bright", 6, 4, 25},
    {"Pink Noise", 7, 0},
    {"Red Noise", 7, 1},
    {"Bell", 7, 2},
};
inline constexpr int kWaveCount = int(std::size(kWaves));

// The categories the panel lists, each over a run of kWaves.
struct WaveCategory {
    const char* name;  // the display's CAT name
    int firmwareCat;
    int first, count;  // its waves, kWaves[first .. first + count)
};
inline constexpr WaveCategory kWaveCategories[] = {
    {"PURE", 0, 0, 7},
    {"SUB OSC", 1, 7, 1},
    {"SYNC", 2, 8, 8},
    {"SHAPE", 3, 16, 5},
    {"SHAPE SINE", 4, 21, 6},
    {"MULTI", 5, 27, 6},
    {"SUPER", 6, 33, 5},
    {"MISC", 7, 38, 3},
};

// Every wave sits in its category's run, and the runs cover kWaves.
consteval bool categoriesCoverWaves() {
    int next = 0;
    for (const auto& c : kWaveCategories) {
        if (c.first != next) return false;
        for (int i = c.first; i < c.first + c.count; ++i)
            if (kWaves[i].firmwareCat != c.firmwareCat) return false;
        next += c.count;
    }
    return next == kWaveCount;
}
static_assert(categoriesCoverWaves());

// The category of kWaves[wave].
[[nodiscard]] inline const WaveCategory& categoryOf(int wave) {
    for (const auto& c : kWaveCategories)
        if (wave < c.first + c.count) return c;
    return kWaveCategories[std::size(kWaveCategories) - 1];
}

// The index in kWaves of position `wave` of category `cat` (both the panel's
// indices); a position past the category's last wave reads its last.
[[nodiscard]] inline int waveAt(int cat, int wave) {
    const auto& c = kWaveCategories[std::clamp(cat, 0, int(std::size(kWaveCategories)) - 1)];
    return c.first + std::clamp(wave, 0, c.count - 1);
}

}  // namespace nordvst::synth
