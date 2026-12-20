// The last ANALOG waves (analog-port ticket 10) against nd-matrix-1: PURE 6 and MISC 0..2 of
// source/synth/misc.h (firmware stages), PURE 2's saw helper (source/synth/pure.h), and the
// level (P[16]) and cutoff (EMPIRICAL) table of source/synth/wave_level.h:
//
// - the generator bit exact against nd-matrix-1's Python golden (16 steps) and word for word
//   against its Rust over 4096 steps, its jump-ahead (ticket 16) against the steps; MISC 0 and 1
//   word for word against its Rust over 4096 samples from the voice start and within its
//   tolerance, 2e-5, of its Python goldens; MISC 2's core word for word on nd-matrix-1's grid and
//   within 3e-5 of the Python model; the saw helper within 2e-6 of its Python model;
// - each stage running at 2F, word for word against nd-matrix-1's FwStageState::sample,
//   golden/synth_engine_rust.h dumped by tools/ndm1_synth_engine_dump.rs: 7 rows of pitch and OSC
//   CTRL, the top key, a knob above 1;
// - on FV: eight lanes of different pitch and knob word for word against eight float stages, in
//   the default MXCSR and with denormals flushed, lane 3 restarted mid-run (startLane, and a noise
//   stage's lane 3 given the boot words);
// - the table: every row, every total cutoff factor, the row of every (category, wave); WAVE's
//   row against its type-54 P[16] (ticket 15); PURE 3..5's levels against their own P[16]
//   (ticket 16).
//
// Ticket 16 retired the engine waves (engine_waves.h: nd-matrix-1's render_va of PURE 0..5, SUB
// OSC 1 and 2, SYNC 0, SHAPE 1, SHAPE SINE 6): PURE 0..5 play the firmware's stages, held to the
// oracle by synth_pure_oracle_test and to the models by synth_osc_unison_test. The golden's
// kEngine* rows, nd-matrix-1's render of those waves, are no longer read here.
//
// Every check is calibrated on a known-bad input printed beside it: a seed one off, the rounded
// word in place of the truncated one, a knob or a pitch one ulp off, the saw at twice its
// increment, a lane not restarted, a table read without its exceptions. Then a bench of each
// stage on 8 lanes, as a share of one core for the 46-voice pool at 2F.

#include "golden/compare.h"
#include "golden/synth_engine_rust.h"
#include "synth/misc.h"
#include "synth/pure.h"
#include "synth/unison.h"
#include "synth/wave_level.h"

#include <immintrin.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <tuple>
#include <vector>

namespace {

namespace sy = nordvst::synth;
namespace g = nordvst::golden::synth_engine;

using nordvst::fx::sharc::f;
using nordvst::fx::sharc::w;

int failures = 0;

void check(bool ok, const char* what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}

int differing(const std::vector<std::uint32_t>& got, const std::uint32_t* want) {
    int n = 0;
    for (std::size_t i = 0; i < got.size(); ++i) n += got[i] != want[i];
    return n;
}

// The largest difference over the first n words (all of `got` by default).
double worst(const std::vector<std::uint32_t>& got, const std::uint32_t* want, std::size_t n = SIZE_MAX) {
    double m = 0;
    for (std::size_t i = 0; i < std::min(n, got.size()); ++i)
        m = std::fmax(m, std::fabs(double(f(got[i])) - double(f(want[i]))));
    return m;
}

// --- The stages, in kFwRun* order ---------------------------------------------------------------

constexpr int kStages = g::kFwStages;
const char* kNames[kStages] = {"PURE 6", "MISC 0", "MISC 1", "MISC 2"};
// What the stage reads: the noise stages read neither dt nor shape; MISC 2 the knob.
bool isNoise(int i) { return i < 3; }
// The generator's boot words on the oracle's core, which nd-matrix-1's goldens start from (misc.h).
constexpr auto& kBoot = sy::misc_words::kNoiseBoot[sy::misc_words::kOracleCore];

// Calls f(stage) with stage i on T.
template <class T, class F>
void withStage(int i, F f) {
    switch (i) {
        case 0: { sy::Pure6T<T> s; return f(s); }
        case 1: { sy::Misc0T<T> s; return f(s); }
        case 2: { sy::Misc1T<T> s; return f(s); }
        default: { sy::Misc2T<T> s; return f(s); }
    }
}

const std::uint32_t* runWant(int i) {
    return g::kFwRunOut + std::size_t(i) * std::size_t(g::kRunRows) * g::kRunSamples;
}

// --- The generator and the cores on nd-matrix-1's goldens ------------------------------------

void testNoise() {
    std::printf("PURE 6 generator\n");
    const int n = int(std::size(g::kNoiseState));
    std::vector<std::uint32_t> st, out, rounded, seed4, lanes;
    std::uint32_t s = kBoot[0], b = 4;
    for (int i = 0; i < n; ++i) {
        s = sy::noiseStep(s);
        b = sy::noiseStep(b);
        st.push_back(s);
        out.push_back(w(sy::noiseSample(s)));
        rounded.push_back(w(sy::noiseExact(s)));
        seed4.push_back(w(sy::noiseSample(b)));
    }
    // FV: lane k runs the sequence k steps late, so every lane meets every word
    sy::IV v;
    std::vector<std::uint32_t> lane[8];
    for (int i = 0; i < n + 8; ++i) {
        for (int k = 0; k < 8; ++k)
            if (i == k) sy::setWord(v, k, kBoot[0]);
        v = sy::noiseStep(v);
        const sy::FV x = sy::noiseSample(v);
        for (int k = 0; k < 8; ++k)
            if (i >= k && i - k < n) lane[k].push_back(w(x.lane(k)));
    }
    int lanesOff = 0;
    for (auto& l : lane) lanesOff += differing(l, g::kNoiseOut);
    int pyState = 0, pyOut = 0;
    for (int i = 0; i < int(std::size(g::kNoiseStatePython)); ++i) {
        pyState += st[i] != g::kNoiseStatePython[i];
        pyOut += out[i] != g::kNoiseOutPython[i];
    }
    std::printf("    Python 16 steps: %d states, %d samples differ; Rust %d steps: %d states, %d samples, %d on 8 "
                "lanes; seed 4 %d, the rounded word %d\n",
                pyState, pyOut, n, differing(st, g::kNoiseState), differing(out, g::kNoiseOut), lanesOff,
                differing(seed4, g::kNoiseOut), differing(rounded, g::kNoiseOut));
    check(pyState == 0 && pyOut == 0, "bit exact against nd-matrix-1's Python golden");
    check(differing(st, g::kNoiseState) == 0 && differing(out, g::kNoiseOut) == 0 && lanesOff == 0,
          "word-identical to nd-matrix-1's Rust, on u32 and on 8 lanes");
    check(differing(seed4, g::kNoiseOut) > 0 && differing(rounded, g::kNoiseOut) > 0,
          "calibrated: seed 4 and the rounded word differ");
    // the jump-ahead (ticket 16): k steps at once against k steps, k = 0 .. 4096, and a long jump
    // as two (2^40 + 3 steps, then 12345); the bad jump: one step short
    int jumpOff = 0, jumpBad = 0;
    std::uint32_t walked = 12345u;
    for (std::uint64_t k = 0; k <= 4096; ++k) {
        jumpOff += sy::noiseJump(k)(12345u) != walked;
        jumpBad += k > 0 && sy::noiseJump(k - 1)(12345u) == walked;
        walked = sy::noiseStep(walked);
    }
    const std::uint64_t far = (std::uint64_t(1) << 40) + 3;
    const bool split = sy::noiseJump(far + 12345)(7u) == sy::noiseJump(far)(sy::noiseJump(12345)(7u));
    std::printf("    jump-ahead: %d of 4097 positions off, one step short %d equal; 2^40 + 3 + 12345 steps as two: %s\n",
                jumpOff, jumpBad, split ? "the same word" : "a different word");
    check(jumpOff == 0 && split, "the jump-ahead is the steps");
    check(jumpBad == 0, "calibrated: a jump one step short is never the walked word");
}

// MISC 0 and 1 from the voice start, `seed` the generator's start (lane x's; lane y's the boot word).
template <class S>
std::vector<std::uint32_t> sequence(int n, std::uint32_t seed = kBoot[0]) {
    S st;
    st.noise.set(0, seed, kBoot[1], {});
    std::vector<std::uint32_t> out;
    for (int c = 0; c < n / 4; ++c) {
        float y[4];
        st.process(y, 0.01f, 0.5f);
        for (float v : y) out.push_back(w(v));
    }
    return out;
}

void testMiscSequences() {
    std::printf("MISC 0 and 1 from the voice start\n");
    const int n = int(std::size(g::kPink));
    const auto pink = sequence<sy::Misc0T<float>>(n), lp = sequence<sy::Misc1T<float>>(n);
    const auto pinkBad = sequence<sy::Misc0T<float>>(n, 4), lpBad = sequence<sy::Misc1T<float>>(n, 4);
    const double pw = worst(pink, g::kPinkPython, 32), lw = worst(lp, g::kLowpassPython, 32);
    std::printf("    %d samples: pink %d, red %d differ from nd-matrix-1; Python 32 samples worst %.3g, %.3g; "
                "seed 4: %d, %d differ, Python %.3g, %.3g\n",
                n, differing(pink, g::kPink), differing(lp, g::kLowpass), pw, lw, differing(pinkBad, g::kPink),
                differing(lpBad, g::kLowpass), worst(pinkBad, g::kPinkPython, 32), worst(lpBad, g::kLowpassPython, 32));
    check(differing(pink, g::kPink) == 0 && differing(lp, g::kLowpass) == 0,
          "word-identical to nd-matrix-1 over 4096 samples (the slowest pink row refreshed 4 times)");
    check(pw < 2e-5 && lw < 2e-5, "within nd-matrix-1's tolerance 2e-5 of its Python goldens");
    check(differing(pinkBad, g::kPink) > 0 && differing(lpBad, g::kLowpass) > 0 &&
              worst(pinkBad, g::kPinkPython, 32) >= 2e-5 && worst(lpBad, g::kLowpassPython, 32) >= 2e-5,
          "calibrated: seed 4 differs and fails the tolerance");
}

// A core on a golden grid: `iSyScale` 2 doubles i_sy, `nudge` moves the phase one ulp.
void testGrids() {
    std::printf("MISC 2 core and the saw helper on nd-matrix-1's grids\n");
    const auto fm = [](float iSyScale, bool nudge) {
        std::vector<std::uint32_t> out;
        for (int i = 0; i < int(std::size(g::kFmGridPython)); ++i) {
            float t = f(g::kFmGridPhase[i]);
            if (nudge) t = std::nextafter(t, 2.0f);
            out.push_back(w(sy::miscFmCore(t, f(g::kFmGridPhase2[i]), iSyScale * f(g::kFmGridInc[i]), f(g::kFmGridShape[i]))));
        }
        return out;
    };
    {
        const auto got = fm(1.0f, false);
        std::printf("    MISC 2: %d of %zu words differ, worst %.3g against the Python model; phase one ulp off %d "
                    "differ, i_sy = 2 dt worst %.3g\n",
                    differing(got, g::kFmGridRust), got.size(), worst(got, g::kFmGridPython),
                    differing(fm(1.0f, true), g::kFmGridRust), worst(fm(2.0f, false), g::kFmGridPython));
        check(differing(got, g::kFmGridRust) == 0 && worst(got, g::kFmGridPython) < 3e-5,
              "grid word-identical to nd-matrix-1, within its tolerance of the Python model");
        check(differing(fm(1.0f, true), g::kFmGridRust) > 0 && worst(fm(2.0f, false), g::kFmGridPython) >= 3e-5,
              "calibrated: a phase one ulp off differs, i_sy = 2 dt fails the tolerance");
    }
    // PURE 2's saw (pure.h, ticket 16) is the helper 0x12501F itself, sawDiff times its fade, not
    // nd-matrix-1's closed form (kSawGridRust): held to the helper's Python model at its tolerance
    const auto saw = [](float incScale) {
        std::vector<std::uint32_t> out;
        for (int i = 0; i < int(std::size(g::kSawGridPython)); ++i) {
            const float inc = incScale * f(g::kSawGridInc[i]);
            out.push_back(w(sy::pureSawCore(f(g::kSawGridPhase[i]), inc, inc, 0.0f)));
        }
        return out;
    };
    std::printf("    PURE 2 saw: worst %.3g against the Python model (the closed form's Rust words: %d of %zu differ); "
                "at twice the increment worst %.3g\n",
                worst(saw(1.0f), g::kSawGridPython), differing(saw(1.0f), g::kSawGridRust), saw(1.0f).size(),
                worst(saw(2.0f), g::kSawGridPython));
    check(worst(saw(1.0f), g::kSawGridPython) < 2e-6, "the saw helper within 2e-6 of its Python model");
    check(worst(saw(2.0f), g::kSawGridPython) >= 2e-6, "calibrated: twice the increment fails it");
}

// --- Running at 2F ----------------------------------------------------------------------------

enum class Bad { None, Shape, Seed };
const char* kBadNames[] = {"", "knob one ulp off", "seed 4"};

// Stage i on the rows of kRun*, a bad seed or knob on row 1.
std::vector<std::uint32_t> run(int i, Bad bad = Bad::None) {
    std::vector<std::uint32_t> out;
    for (int r = 0; r < g::kRunRows; ++r) {
        const float dt = f(g::kRunDt[r]);
        float shape = f(g::kRunShape[r]);
        if (r == 1 && bad == Bad::Shape) shape = std::nextafter(shape, 2.0f);
        withStage<float>(i, [&](auto& s) {
            if constexpr (requires { s.noise; })
                if (r == 1 && bad == Bad::Seed) s.noise.set(0, 4, kBoot[1], {});
            for (int c = 0; c < g::kRunSamples / 4; ++c) {
                float y[4];
                s.process(y, dt, shape);
                for (float v : y) out.push_back(w(v));
            }
        });
    }
    return out;
}

void testRunning() {
    std::printf("Running at 2F (7 rows x 256 samples, the top key, a knob above 1)\n");
    for (int i = 0; i < kStages; ++i) {
        const std::uint32_t* want = runWant(i);
        const int off = differing(run(i), want);
        std::printf("    %s: %d of %d words differ;", kNames[i], off, g::kRunRows * g::kRunSamples);
        // the bad input the stage reads: the seed; MISC 2's knob
        const Bad b = isNoise(i) ? Bad::Seed : Bad::Shape;
        const int n = differing(run(i, b), want);
        std::printf(" %s %d\n", kBadNames[int(b)], n);
        check(off == 0 && n > 0, "word-identical to nd-matrix-1 (calibrated: the bad input differs)");
    }
}

// --- Lanes ------------------------------------------------------------------------------------

constexpr float kSy = float(nordvst::fx::sharc::kFirmwareRateHz);
const float kLaneDt[8] = {1e-4f, 261.6256f / (2 * kSy), 0.004f, 0.0123f, 0.03f, 12543.854f / (2 * kSy), 0.16f, 0.31f};
const float kLaneCtrl[8] = {-0.1f, 0.05f, 0.25f, 0.5f, 0.6180339f, 0.97f, 1.0f, 1.4f};
constexpr int kCalls = 256, kRestart = 100;

void testLanesOnce() {
    for (int i = 0; i < kStages; ++i) {
        std::vector<float> lanes(std::size_t(kCalls) * 4 * 8);
        withStage<sy::FV>(i, [&](auto& s) {
            const sy::FV d = sy::FV::load(kLaneDt), c = sy::FV::load(kLaneCtrl);
            for (int k = 0; k < kCalls; ++k) {
                if (k == kRestart) {
                    s.forEachState([](sy::FV& v) { v.setLane(3, 0.0f); });
                    if constexpr (requires { s.startLane(3); }) s.startLane(3);   // the pink counters
                    // a fresh float stage's generator words: the boot words (a note-on keeps them)
                    if constexpr (requires { s.noise; })
                        s.noise.set(3, kBoot[0], kBoot[1], {});
                }
                sy::FV y[4];
                s.process(y, d, c);
                for (int n = 0; n < 4; ++n) y[n].store(lanes.data() + (4 * k + n) * 8);
            }
        });
        // float stages per lane; the bad run: no restart on lane 3, and (but for the noise) every
        // pitch one ulp off
        int off = 0, nudged = 0;
        for (int lane = 0; lane < 8; ++lane) {
            for (const bool bad : {false, true}) {
                const float dt = bad && !isNoise(i) ? std::nextafter(kLaneDt[lane], 1.0f) : kLaneDt[lane];
                std::vector<std::uint32_t> one;
                const auto play = [&](int calls) {
                    withStage<float>(i, [&](auto& s) {
                        for (int k = 0; k < calls; ++k) {
                            float y[4];
                            s.process(y, dt, kLaneCtrl[lane]);
                            for (float v : y) one.push_back(w(v));
                        }
                    });
                };
                if (lane == 3 && !bad) {
                    play(kRestart);
                    play(kCalls - kRestart);  // a fresh stage: the restart
                } else {
                    play(kCalls);
                }
                for (int n = 0; n < 4 * kCalls; ++n) {
                    const bool differs = w(lanes[std::size_t(n) * 8 + lane]) != one[n];
                    (bad ? nudged : off) += differs;
                }
            }
        }
        std::printf("    %s: %d of %d words off; against the bad run %d\n", kNames[i], off, 8 * 4 * kCalls, nudged);
        check(off == 0 && nudged > 0,
              "lanes are the float stages word for word, lane 3 restarted (calibrated: the bad run differs)");
    }
}

void testLanes() {
    const unsigned csr = _mm_getcsr();
    std::printf("Lanes (eight voices per register), default mode\n");
    testLanesOnce();
    golden::flushDenormals();
    std::printf("Lanes, denormals flushed (FTZ / DAZ)\n");
    testLanesOnce();
    _mm_setcsr(csr);
}

// --- The table --------------------------------------------------------------------------------

void testTable() {
    std::printf("level and cutoff table\n");
    int rowsOff = 0, totalOff = 0, plainOff = 0, ofOff = 0, ofBad = 0, fittedRows = 0, factorOff = 0;
    check(int(std::size(sy::kLevelRows)) == g::kRows, "13 rows");
    // verified's gains over GAIN_PER_P16 = 1.6, the firmware's bare P[16] (the user's choice,
    // 2026-12-16), with the Other and FM rows at the saw's, as oracle(): verified plus oracle. WAVE's
    // (nd-matrix-1's Sampled row) is its type-54 level (ticket 15), held below.
    const auto gainOff = [](float gain, int r) {
        if (r == int(sy::LevelRow::Wave)) return 0;
        const bool oracle = r == int(sy::LevelRow::Other) || r == int(sy::LevelRow::Fm);
        const float want = f(g::kRowGainVerified[oracle ? int(sy::LevelRow::PureSaw) : r]) / 1.6f;
        return int(std::fabs(gain - want) > 1e-7f);
    };
    for (int r = 0; r < g::kRows; ++r) {
        const auto& row = sy::kLevelRows[r];
        // the level: PTableSpec::verified's gain; shape and cutoff: PTable::FITTED's
        rowsOff += gainOff(row.gain, r) + (w(row.shape) != g::kRowShape[r]) +
                   (w(row.cutoff) != g::kRowCutoff[r]);
        rowsOff += gainOff(sy::waveLevel(sy::LevelRow(r)), r);
        factorOff += gainOff(f(g::kRowGainVerified[r]), r);   // the bad table: with the factor
        // the bad table: PTable::FITTED's levels, nd-matrix-1's default table
        fittedRows += g::kRowGain[r] != g::kRowGainVerified[r];
        for (int t = 0; t < 6; ++t) {
            const std::uint32_t want = g::kRowTypeCutoff[r * 6 + t];
            totalOff += w(sy::waveCutoffScale(sy::LevelRow(r), sy::FilterType(t))) != want;
            // the bad table: the row factor times the type factor, without the SUPER / LP24 total
            plainOff += w(row.cutoff * sy::typeCutoffScale(sy::FilterType(t))) != want;
        }
    }
    for (int c = 0; c < 8; ++c)
        for (int v = 0; v < 9; ++v) {
            const std::uint32_t want = g::kRowOfAnalog[c * 9 + v];
            ofOff += std::uint32_t(sy::levelRowOf(c, v)) != want;
            // the bad map: every SHAPE SINE wave on the SHAPE SINE row
            ofBad += std::uint32_t(c == 4 ? sy::LevelRow::ShapeSine : sy::levelRowOf(c, v)) != want;
        }
    std::printf("    rows %d words differ, total cutoff %d of 78, row of (cat, wave) %d of 72; FITTED's levels %d "
                "rows, without the SUPER / LP24 total %d, SHAPE SINE all on its row %d\n",
                rowsOff, totalOff, ofOff, fittedRows, plainOff, ofBad);
    check(rowsOff == 0 && totalOff == 0 && ofOff == 0,
          "the table is nd-matrix-1's (levels PTableSpec::verified without its 1.6, the rest word-identical to "
          "PTable::FITTED)");
    check(factorOff == g::kRows - 1, "calibrated: the levels with the 1.6 are off on every row");
    check(int(sy::LevelRow::Fm) == g::kRowFm && int(sy::LevelRow::Wave) == g::kRowSampled,
          "FM and WAVE take their own rows");
    // WAVE's row (ticket 15): a single-oscillator row, its type-54 P[16]; the bad row: nd-matrix-1's
    // Sampled gain, FITTED's idle 1.0
    const std::uint32_t waveWant = sy::osc_unison_words::kWaveUnisonBits[0][8];
    std::printf("    WAVE's level %g; nd-matrix-1's Sampled row %g\n", double(sy::waveLevel(sy::LevelRow::Wave)),
                double(f(g::kRowGainVerified[g::kRowSampled])));
    check(w(sy::waveLevel(sy::LevelRow::Wave)) == waveWant && g::kRowGainVerified[g::kRowSampled] != waveWant,
          "WAVE's level is its P[16] (calibrated: the Sampled row's 1.0 is not)");
    check(fittedRows > 0 && plainOff > 0 && ofBad > 0,
          "calibrated: FITTED's levels and the table without its exceptions differ");
    // PURE 3..5 (ticket 16, the user's decision 2): P[16] 0.175, 0.2, 0.25; the bad
    // table: nd-matrix-1's PurePulse row, type 3's, for all three
    const float pulseWant[3] = {0.175f, 0.2f, 0.25f};
    int pulseOff = 0, rowOff = 0;
    for (int k = 0; k < 3; ++k) {
        pulseOff += std::fabs(sy::analogWaveLevel(0, 3 + k) - pulseWant[k]) > 1e-7f;
        rowOff += std::fabs(sy::waveLevel(sy::LevelRow::PurePulse) - pulseWant[k]) > 1e-7f;
    }
    std::printf("    PURE 3, 4, 5 levels %g, %g, %g; %d of 3 off their P[16]; the PurePulse row for all, %d off\n",
                double(sy::analogWaveLevel(0, 3)), double(sy::analogWaveLevel(0, 4)), double(sy::analogWaveLevel(0, 5)),
                pulseOff, rowOff);
    check(pulseOff == 0 && rowOff == 2, "PURE 3..5 each at its own P[16] (calibrated: one row for all misses two)");
}

// --- Bench ------------------------------------------------------------------------------------

// Each stage alone on FV, eight voices across the keyboard (55 Hz .. the top key), OSC CTRL 0.5,
// as a share of one core for the 46-voice pool at 2F: ceil(46 / 8) = 6 registers, 2F / 4 calls a
// second each. Denormals flushed, as in the plugin.
template <class S>
void time(const char* name, S& s) {
    constexpr int kBenchCalls = 200000;
    const double callsPerSecond = 6.0 * 2.0 * nordvst::fx::sharc::kFirmwareRateHz / 4.0;
    const sy::FV d = sy::minv(sy::FV::from([](int k) { return 55.0f * float(1 << k) / (2 * kSy); }),
                              sy::FV(12543.854f / (2 * kSy)));
    const sy::FV c(0.5f);
    sy::FV acc;
    const auto t0 = std::chrono::steady_clock::now();
    for (int k = 0; k < kBenchCalls; ++k) {
        sy::FV y[4];
        s.process(y, d, c);
        acc = acc + y[0] + y[1] + y[2] + y[3];
    }
    const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / kBenchCalls;
    std::printf("    %s: %.1f ns a call of 8 lanes, %.2f %% of one core (sink %g)\n", name, ns,
                100.0 * ns * 1e-9 * callsPerSecond, double(acc.lane(0)));
}

void bench() {
    const unsigned csr = _mm_getcsr();
    golden::flushDenormals();
    std::printf("Bench: each stage alone, 46 voices at 2F (6 registers)\n");
    for (int i = 0; i < kStages; ++i) withStage<sy::FV>(i, [&](auto& s) { time(kNames[i], s); });
    sy::Pure0T<sy::FV> sine;
    time("PURE 0 (ticket 16)", sine);
    sy::Pure1T<sy::FV> triangle;
    time("PURE 1", triangle);
    sy::Pure2T<sy::FV> saw;
    time("PURE 2", saw);
    sy::PurePulseT<sy::FV> pulse;   // PURE 3..5, the knob's 0.5 as its width
    time("PURE 3..5", pulse);
    sy::SubOsc0T<sy::FV> sub;
    time("SUB OSC 0 (reference)", sub);
    sy::Super0T<sy::FV> super0(*sy::stageWords(6, 0));
    time("SUPER 0 (reference, the costliest wave)", super0);
    _mm_setcsr(csr);
}

}  // namespace

int main() {
    testNoise();
    testMiscSequences();
    testGrids();
    testRunning();
    testLanes();
    testTable();
    bench();
    std::printf("%s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
