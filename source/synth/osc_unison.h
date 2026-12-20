#pragma once
// UNISON on the single-oscillator stages (analog-port ticket 12): the firmware's stages are two
// oscillators on two lanes, mixed at the lane x output by P words the ARM writes per wave type
// and UNISON variant (nd-matrix-1 synth-p-writer s4, VERIFIED by run): at level 0 oscillator 1 of
// lane x alone, at ratio 1, weight 1 (the one-lane form the ports play); at levels 1..3 oscillator
// 1 of lane y joins it (the cross weight), and from level 2 oscillator 2 of both lanes, each a few
// cents apart, with a lower P[16]. nd-matrix-1's Python models (synth_wave_model.mix_lanes, the
// stage's) are the golden: out = mixLanes (below) x the stage's scale x P[16].
//
// Lane y (analog-port ticket 17): the same mix with the lanes' roles swapped, on its own weights
// P[-15] (its oscillator 1), P[-14] (lane x's), P[-11], P[-10], times its own scale (its
// increment's) and P[17], which equals P[16] in every row (static_assert below). Lane x is the
// left channel, lane y the right, at unity (INFERRED: the stage writes lane x to the even words
// of the voice record, lane y to the odd ones; the path to the DAC is not traced).
//
// The words come from tools/ndm1_synth_osc_unison_py.py (osc_unison_tables.h); level n is
// (a, b) = (n, n), ASSUMED.

#include "synth/osc_unison_tables.h"
#include "synth/wave_unison_tables.h"

#include <array>
#include <bit>
#include <utility>

namespace nordvst::synth {

// One lane's mix weights: its own oscillator 1 and 2, and the other lane's.
struct LaneWeights {
    float own1, other1, own2, other2;
};

// The P words one stage's two-lane mix reads at a UNISON level.
struct OscUnisonWords {
    float r1x, r1y, r2x, r2y;   // ratios: P[-32], P[-31] (oscillator 1), P[-30], P[-29] (2)
    LaneWeights x;              // weights at lane x: P[-16], P[-13], P[-12], P[-9]
    LaneWeights y;              // weights at lane y: P[-15], P[-14], P[-11], P[-10]
    float p16OverLevel0;        // P[16] (= P[17]) over level 0's (the level table applies level 0's P[16])
};

namespace osc_unison_words {
inline constexpr int kWordCount = 14;   // the generated rows: lane x's 9 words, then lane y's 5
constexpr OscUnisonWords fromBits(const std::uint32_t (&b)[kWordCount], std::uint32_t p16Level0) {
    const auto f = [](std::uint32_t w) { return std::bit_cast<float>(w); };
    return {f(b[0]), f(b[1]), f(b[2]), f(b[3]), {f(b[4]), f(b[5]), f(b[6]), f(b[7])},
            {f(b[9]), f(b[10]), f(b[11]), f(b[12])}, f(b[8]) / f(p16Level0)};
}

// One stage's levels 1..3, each P[16] over level 0's.
constexpr std::array<OscUnisonWords, 3> levelWords(const std::uint32_t (&b)[4][kWordCount]) {
    return {fromBits(b[1], b[0][8]), fromBits(b[2], b[0][8]), fromBits(b[3], b[0][8])};
}

// Lane y's gain P[17] is lane x's P[16] in every row (nd-matrix-1's 150 rows), so one scale
// serves both lanes.
consteval bool laneGainsEqual() {
    for (const auto& stage : kOscUnisonBits)
        for (const auto& level : stage)
            if (level[8] != level[13]) return false;
    for (const auto& level : kWaveUnisonBits)
        if (level[8] != level[13]) return false;
    return true;
}
static_assert(laneGainsEqual());

template <std::size_t... S>
constexpr auto allWords(std::index_sequence<S...>) {
    return std::array<std::array<OscUnisonWords, 3>, sizeof...(S)>{levelWords(kOscUnisonBits[S])...};
}

// [stage][level - 1]: levels 1..3
inline constexpr auto kWords = allWords(std::make_index_sequence<kStageCount>{});

// The WAVE stage's (type 54, ticket 15; tools/ndm1_synth_wave_unison_py.py), [level - 1]
inline constexpr auto kWaveWords = levelWords(kWaveUnisonBits);
}  // namespace osc_unison_words

// synth_wave_model.mix_lanes at one lane, before P[16]: m1 = o1 (other) w other1 + o1 (own) w own1,
// then m2 = (o2 (own) w own2 + m1) + o2 (other) w other2, in that order. Lane x is mixLanes(w.x,
// o1x, o1y, o2x, o2y), lane y mixLanes(w.y, o1y, o1x, o2y, o2x). Every two-lane form calls it
// (shapes.h, misc.h, wave_bank.h); a stage of one oscillator a lane (MISC 2, common_mix) takes m1
// alone.
template <class T>
T mixLanes(const LaneWeights& w, T own1, T other1) {
    return other1 * w.other1 + own1 * w.own1;
}
template <class T>
T mixLanes(const LaneWeights& w, T own1, T other1, T own2, T other2) {
    return (own2 * w.own2 + mixLanes(w, own1, other1)) + other2 * w.other2;
}

// The words of ANALOG (category, wave) at UNISON `level`; nullptr at level 0 (the one-lane form)
// or for a stage that does not have them.
// UNISON's levels: OFF, 1, 2, 3, the panel's synth.unison options. AnalogSection::set clamps
// the level into them once; the lookups below take it as given.
inline constexpr int kUnisonLevels = 4;

inline const OscUnisonWords* oscUnisonWords(int firmwareCat, int wave, int level) {
    if (level <= 0) return nullptr;
    for (int s = 0; s < osc_unison_words::kStageCount; ++s)
        if (osc_unison_words::kStages[s][0] == firmwareCat && osc_unison_words::kStages[s][1] == wave)
            return &osc_unison_words::kWords[std::size_t(s)][std::size_t(level - 1)];
    return nullptr;
}

// The WAVE type's words at UNISON `level`; nullptr at level 0 (the one-lane form).
inline const OscUnisonWords* waveUnisonWords(int level) {
    return level <= 0 ? nullptr : &osc_unison_words::kWaveWords[std::size_t(level - 1)];
}

}  // namespace nordvst::synth
