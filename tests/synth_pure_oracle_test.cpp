// PURE 0..5 and the noise stages (PURE 6, MISC 0, MISC 1) against the Stage 4 firmware's own words
// (analog-port ticket 16): tests/golden/synth_pure_oracle.h, from sharc-org running ORG core 2's
// stages on the UNISON level words, levels 0..3, random phases, notes and states
// (tools/ndm1_synth_pure_oracle.py).
//
// The port is floats on float phases, the firmware 40-bit registers on Q32 phases: a call's words
// are held to the oracle's within the stage's bound per oscillator, times the mix's reach (the
// sum of its weights' magnitudes, times P[16] over level 0's), as synth_osc_unison_test holds the
// two-lane forms to nd-matrix-1's models. Each call starts from the oracle's own inputs (phases,
// generator words, pink rows, low-pass and high-pass states). The generator words after a call
// are held exactly. Level 0 is the one-lane form the section plays at UNISON OFF, its lane x
// against the oracle's lane x and lane y (which mirrors it at level 0).
//
// Calibrated on known-bad inputs printed beside each check: the lanes' words swapped, the
// one-lane form at levels 1..3, the generator words swapped. Also printed: the OSC CTRL width law
// (pure.h) against each pulse type's firmware word, the finding decision 5 asked for.

#include "golden/compare.h"
#include "golden/synth_pure_oracle.h"
#include "synth/misc.h"
#include "synth/osc_unison.h"
#include "synth/pure.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <utility>

namespace {

namespace sy = nordvst::synth;
namespace g = nordvst::golden::synth_pure_oracle;
namespace ow = nordvst::synth::osc_unison_words;
using golden::value;

int failures = 0;

void check(bool ok, const char* what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}

constexpr int kLevels = g::kLevels;
constexpr int kTrials = g::kTrials;

// The words of block (stage `s` of `count`, level) in a golden table of kWordCount words a row.
const std::uint32_t (&rowOf(const std::uint32_t* table, int s, int level))[ow::kWordCount] {
    return *reinterpret_cast<const std::uint32_t(*)[ow::kWordCount]>(table + (s * kLevels + level) * ow::kWordCount);
}

// The golden's words as the port's, P[16] over level 0's; `swap` the lanes' (known-bad).
sy::OscUnisonWords wordsOf(const std::uint32_t (&row)[ow::kWordCount], const std::uint32_t (&level0)[ow::kWordCount],
                           bool swap) {
    sy::OscUnisonWords w = ow::fromBits(row, level0[8]);
    if (swap) {
        std::swap(w.x, w.y);
        std::swap(w.r1x, w.r1y);
    }
    return w;
}

// The reach of an error e in each oscillator at a lane (synth_osc_unison_test's): the mix's weights'
// magnitudes, oscillator 2's where the stage mixes one, times P[16] over level 0's.
double reach(const sy::OscUnisonWords& w, bool laneY, bool twoOscillators) {
    const sy::LaneWeights& l = laneY ? w.y : w.x;
    const double second = twoOscillators ? std::fabs(l.own2) + std::fabs(l.other2) : 0.0;
    return (std::fabs(l.own1) + std::fabs(l.other1) + second) * std::fabs(w.p16OverLevel0);
}

// Whether every stage's golden words are the ones osc_unison_tables.h plays (the same CSV rows);
// `nudge` flips one bit of the last noise type's level 3 word 8 (known-bad).
bool tablesAreTheOracles(bool nudge = false) {
    const int pure[g::kPureTypes][2] = {{0, 0}, {0, 1}, {0, 2}, {0, 3}, {0, 4}, {0, 5}};
    const int noise[g::kNoiseTypes][2] = {{0, 6}, {7, 0}, {7, 1}};
    const auto same = [nudge](const std::uint32_t* table, int s, int cat, int wave) {
        for (int k = 0; k < ow::kStageCount; ++k) {
            if (ow::kStages[k][0] != cat || ow::kStages[k][1] != wave) continue;
            for (int l = 0; l < kLevels; ++l)
                for (int i = 0; i < ow::kWordCount; ++i) {
                    const bool flip = nudge && table == g::kNoiseWords && s == g::kNoiseTypes - 1 && l == kLevels - 1 && i == 8;
                    if (ow::kOscUnisonBits[k][l][i] != (rowOf(table, s, l)[i] ^ std::uint32_t(flip))) return false;
                }
            return true;
        }
        return false;
    };
    for (int s = 0; s < g::kPureTypes; ++s)
        if (!same(g::kPureWords, s, pure[s][0], pure[s][1])) return false;
    for (int s = 0; s < g::kNoiseTypes; ++s)
        if (!same(g::kNoiseWords, s, noise[s][0], noise[s][1])) return false;
    return true;
}

// --- PURE 0..5 -------------------------------------------------------------------------------

struct Worst {
    double ratio = 0.0, words = 0.0;   // the worst of distance / (reach e), and of the distance
    void take(double d, double r) {
        words = std::fmax(words, d);
        ratio = std::fmax(ratio, d / r);
    }
};

enum class Form { Good, Swapped, OneLane };

// PURE type `ty` (0..5), its calls of every level against the oracle at the bound `e` per
// oscillator; lane y of each level into `wy` (level 0's against the one-lane form: the mirror).
template <class Stage>
Worst pureType(int ty, double e, Form form, Worst* wy = nullptr, double* incOff = nullptr, double* incBad = nullptr) {
    Worst wx;
    const auto& level0 = rowOf(g::kPureWords, ty, 0);
    // the pulse word W, Q31 cycles: the offset 2W, w = W 2^-31 cycles
    const float width = float(double(g::kPurePulse[ty]) / 2147483648.0);
    for (int level = 0; level < kLevels; ++level) {
        const sy::OscUnisonWords words = wordsOf(rowOf(g::kPureWords, ty, level), level0, form == Form::Swapped);
        const bool lanes = level > 0 && form != Form::OneLane;
        const double p16 = value(level0[8]);
        for (int t = 0; t < kTrials; ++t) {
            const int c = (ty * kLevels + level) * kTrials + t;
            const float dt = value(g::kPurePitch[c]) * 0.5f;
            const std::uint32_t* ph = g::kPurePhase + 4 * c;
            const float r[4] = {words.r1x, words.r1y, words.r2x, words.r2y};
            // the firmware samples phase + k inc, k = 1..4, the port phase + k inc, k = 0..3: it
            // starts an increment on (synth_osc_unison_test's at)
            const auto at = [&](int k) {
                const double p = std::fmod(double(ph[k]) / 4294967296.0 + double(dt * r[k]), 1.0);
                const float q = float(p);
                return q >= 1.0f ? 0.0f : q;
            };
            Stage st;
            st.t = at(0), st.ty = at(1), st.t2x = at(2), st.t2y = at(3);
            float x[4], y[4];
            st.process(x, dt, width, lanes ? &words : nullptr, y);
            const std::uint32_t* want = g::kPureOut + 8 * c;
            const double rx = lanes ? reach(words, false, true) : 1.0, ry = lanes ? reach(words, true, true) : 1.0;
            for (int i = 0; i < 4; ++i) {
                wx.take(std::fabs(double(x[i]) - double(value(want[i])) / p16), rx * e);
                if (wy != nullptr)
                    wy->take(std::fabs(double(lanes ? y[i] : x[i]) - double(value(want[4 + i])) / p16), ry * e);
            }
            // the firmware's increment FIX(f r, 31) against the port's dt r: four of them a call;
            // `incBad` against dt without the ratio (known-bad)
            if (incOff != nullptr)
                for (int k = 0; k < 4; ++k) {
                    const double moved = double(g::kPurePhaseAfter[4 * c + k] - ph[k]) / 4294967296.0;
                    *incOff = std::fmax(*incOff, std::fabs(moved - 4.0 * double(dt * r[k])));
                    *incBad = std::fmax(*incBad, std::fabs(moved - 4.0 * double(dt)));
                }
        }
    }
    return wx;
}

template <class Stage>
void testPure(int ty, const char* name, double e) {
    Worst wy, wyBad;
    double incOff = 0.0, incBad = 0.0;
    const Worst wx = pureType<Stage>(ty, e, Form::Good, &wy, &incOff, &incBad);
    const Worst swapped = pureType<Stage>(ty, e, Form::Swapped, &wyBad);
    const Worst oneLane = pureType<Stage>(ty, e, Form::OneLane);
    std::printf("%s: lane x worst %.3g, %.2f of the bound (%.3g an oscillator); lane y %.3g, %.2f; "
                "the lanes' words swapped %.2f, %.2f; the one-lane form %.2f; increments %.3g cycles off "
                "(without the ratio %.3g)\n",
                name, wx.words, wx.ratio, e, wy.words, wy.ratio, swapped.ratio, wyBad.ratio, oneLane.ratio, incOff, incBad);
    check(wx.ratio < 1.0 && wy.ratio < 1.0, "both lanes within the bound of the oracle, levels 0..3");
    check(swapped.ratio >= 1.0 && wyBad.ratio >= 1.0 && oneLane.ratio >= 1.0,
          "calibrated: the lanes' words swapped, and the one-lane form at levels 1..3, fail it");
    check(incOff < 1e-6, "each oscillator's increment is dt times its ratio");
    check(incBad >= 1e-6, "calibrated: dt without the ratio fails it");
}

// --- PURE 6, MISC 0, MISC 1 --------------------------------------------------------------------

// Noise type `s` (0 PURE 6, 1 MISC 0, 2 MISC 1) against the oracle at the bound `e` per
// oscillator; `wordsAfter` counts the generator words after the call that differ.
template <class Stage>
Worst noiseType(int s, double e, bool swapWords, Worst& wy, int& wordsAfter) {
    Worst wx;
    const auto& level0 = rowOf(g::kNoiseWords, s, 0);
    const double p16 = value(level0[8]);
    for (int level = 0; level < kLevels; ++level) {
        const sy::OscUnisonWords words = wordsOf(rowOf(g::kNoiseWords, s, level), level0, false);
        for (int t = 0; t < kTrials; ++t) {
            const int c = (s * kLevels + level) * kTrials + t;
            Stage st;
            std::uint32_t wx0 = g::kNoiseState[2 * c], wy0 = g::kNoiseState[2 * c + 1];
            if (swapWords) std::swap(wx0, wy0);
            st.noise.set(0, wx0, wy0, {});
            if constexpr (requires { st.rows; }) {
                for (int j = 0; j < sy::misc_words::kPinkRows; ++j) {
                    st.rows[j] = value(g::kNoisePink[20 * c + j]);
                    st.rowsY[j] = value(g::kNoisePink[20 * c + 10 + j]);
                }
                st.counter = g::kNoiseCounter[2 * c], st.counterY = g::kNoiseCounter[2 * c + 1];
                st.x1 = value(g::kNoiseHp[4 * c]), st.y1 = value(g::kNoiseHp[4 * c + 1]);
                st.x1y = value(g::kNoiseHp[4 * c + 2]), st.y1y = value(g::kNoiseHp[4 * c + 3]);
            }
            if constexpr (requires { st.zy; }) st.z = value(g::kNoiseLp[2 * c]), st.zy = value(g::kNoiseLp[2 * c + 1]);
            float x[4], y[4];
            st.process(x, 0.01f, 0.5f, level > 0 ? &words : nullptr, y);
            const std::uint32_t* want = g::kNoiseOut + 8 * c;
            const double rx = level > 0 ? reach(words, false, false) : 1.0;
            const double ry = level > 0 ? reach(words, true, false) : 1.0;
            for (int i = 0; i < 4; ++i) {
                wx.take(std::fabs(double(x[i]) - double(value(want[i])) / p16), rx * e);
                wy.take(std::fabs(double(level > 0 ? y[i] : x[i]) - double(value(want[4 + i])) / p16), ry * e);
            }
            wordsAfter += (st.noise.x != g::kNoiseStateAfter[2 * c]) + (st.noise.y != g::kNoiseStateAfter[2 * c + 1]);
        }
    }
    return wx;
}

template <class Stage>
void testNoise(int s, const char* name, double e) {
    Worst wy, wyBad;
    int after = 0, afterBad = 0;
    const Worst wx = noiseType<Stage>(s, e, false, wy, after);
    const Worst bad = noiseType<Stage>(s, e, true, wyBad, afterBad);
    std::printf("%s: lane x worst %.3g, %.2f of the bound (%.3g an oscillator); lane y %.3g, %.2f; generator "
                "words after %d of %d off; the lanes' generator words swapped %.2f, %.2f, %d off\n",
                name, wx.words, wx.ratio, e, wy.words, wy.ratio, after, 2 * kLevels * kTrials, bad.ratio, wyBad.ratio,
                afterBad);
    check(wx.ratio < 1.0 && wy.ratio < 1.0 && after == 0,
          "both lanes within the bound of the oracle, levels 0..3, the generator words after the call exact");
    check(bad.ratio >= 1.0 && wyBad.ratio >= 1.0 && afterBad > 0, "calibrated: the generator words swapped fail it");
}

// The width law (pure.h) at OSC CTRL 0 (the knob's bottom, the program format's default) and
// 0.5 (the plugin parameter's default) against each type's firmware word: reported, not held
// (decision 5: the law stays the engine's).
void reportWidths() {
    std::printf("OSC CTRL width law against the firmware's fixed width W (w = W 2^-31 cycles):\n");
    for (int type = 0; type < 3; ++type) {
        const double fw = double(g::kPurePulse[3 + type]) / 2147483648.0;
        const float at0 = sy::pulseWidth(type, 0.0f), atHalf = sy::pulseWidth(type, 0.5f);
        std::printf("  PURE %d: firmware %.9f (0x%08x); law at OSC CTRL 0 %.9f (%+.3g), at 0.5 %.9f (%+.3g)\n",
                    3 + type, fw, g::kPurePulse[3 + type], double(at0), double(at0) - fw, double(atHalf),
                    double(atHalf) - fw);
    }
}

}  // namespace

int main() {
    check(tablesAreTheOracles(), "the golden's level words are osc_unison_tables.h's (the same CSV rows)");
    check(!tablesAreTheOracles(true), "calibrated: one bit of the last row flipped fails it");
    // the bounds an oscillator, synth_osc_unison_test's: the saw's and pulse's window has a slope
    // of 1 / dt where the float phase is coarsest (near the wrap, and at t - w), so 1e-5 at dt 0.01;
    // MISC 0 and 1 at nd-matrix-1's tolerance of their Python goldens (synth_engine_test)
    testPure<sy::Pure0T<float>>(0, "PURE 0 sine", 2e-6);
    testPure<sy::Pure1T<float>>(1, "PURE 1 triangle", 2e-6);
    testPure<sy::Pure2T<float>>(2, "PURE 2 saw", 2e-5);
    testPure<sy::PurePulseT<float>>(3, "PURE 3 square", 2e-5);
    testPure<sy::PurePulseT<float>>(4, "PURE 4 pulse 33", 2e-5);
    testPure<sy::PurePulseT<float>>(5, "PURE 5 pulse 10", 2e-5);
    testNoise<sy::Pure6T<float>>(0, "PURE 6", 2e-6);
    testNoise<sy::Misc0T<float>>(1, "MISC 0", 2e-5);
    testNoise<sy::Misc1T<float>>(2, "MISC 1", 2e-5);
    reportWidths();
    std::printf("%s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
