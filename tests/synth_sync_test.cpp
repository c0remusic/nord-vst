// The ANALOG SYNC stages of source/synth/sync.h, their ratio table, and the ENV AMT laws of
// source/synth/osc_env.h, against nd-matrix-1:
//
// - word for word against nd-matrix-1's own Rust output (golden/synth_sync_rust.h, dumped by
//   tools/ndm1_synth_sync_dump.rs): each stage's golden grid and the running stage at 2F, the
//   table, the ratio law, the ENV AMT word under both destinations and the pitch law;
// - at nd-matrix-1's own tolerances against the Python bit-exact model grid of each stage, the
//   ARM words of the ENV AMT setter (1e-3 steps) and the oracle pitch rows (0.25 semitone);
// - on FV: eight lanes of different pitch and shape word for word against eight float stages, in
//   the default MXCSR and with denormals flushed.
//
// Every check is calibrated: rerun on a known-bad input (a shape word or step one ulp off,
// i_sy = 2 dt, the other destination's law, a linear 12-semitone depth),
// it must fail; the table check was seen failing on a table word one ulp off.

#include "golden/compare.h"
#include "golden/synth_sync1_half_py.h"
#include "golden/synth_sync_pulse_py.h"
#include "golden/synth_sync_rust.h"
#include "synth/osc_env.h"
#include "synth/sync.h"
#include "synth/wave_level.h"

#include <immintrin.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <vector>

namespace {

namespace sy = nordvst::synth;
namespace g = nordvst::golden::synth_sync;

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

double worst(const std::vector<std::uint32_t>& got, const std::uint32_t* want) {
    double m = 0;
    for (std::size_t i = 0; i < got.size(); ++i)
        m = std::fmax(m, std::fabs(double(f(got[i])) - double(f(want[i]))));
    return m;
}

using Core = float (*)(float, float, float, float);

// One stage: its golden grid, nd-matrix-1's tolerance against the Python model, the core and a
// running stage (on float or FV) of 4 samples a call.
struct Stage {
    const char* name;
    int n;
    const std::uint32_t *phase, *inc, *shape, *python, *rust;
    double tolerance;
    Core core;
    void (*run)(std::vector<std::uint32_t>& out, const float* dt, const float* shape, int rows, int calls);
    void (*lanes)(float* out, const float* dt, const float* shape, int calls);  // 8 lanes, FV
};

template <class S>
void runFloat(std::vector<std::uint32_t>& out, const float* dt, const float* shape, int rows, int calls) {
    for (int r = 0; r < rows; ++r) {
        S st;
        for (int c = 0; c < calls; ++c) {
            float y[4];
            st.process(y, dt[r], shape[r]);
            for (float v : y) out.push_back(w(v));
        }
    }
}

// One FV stage, lane k at dt[k], shape[k]: out[(4 c + i) 8 + k].
template <class S>
void runLanes(float* out, const float* dt, const float* shape, int calls) {
    S st;
    const sy::FV d = sy::FV::load(dt), s = sy::FV::load(shape);
    for (int c = 0; c < calls; ++c) {
        sy::FV y[4];
        st.process(y, d, s);
        for (int i = 0; i < 4; ++i) y[i].store(out + (4 * c + i) * 8);
    }
}

#define STAGE(Name, core, S, tol)                                                                   \
    Stage {                                                                                         \
        #Name, int(std::size(g::k##Name##GridPython)), g::k##Name##GridPhase, g::k##Name##GridInc,  \
            g::k##Name##GridShape, g::k##Name##GridPython, g::k##Name##GridRust, tol, core<float>,  \
            runFloat<S<float>>, runLanes<S<sy::FV>>                                                 \
    }

// In kRun* order. Tolerances: nd-matrix-1's tests of each stage against its Python model.
const Stage kStages[g::kStages] = {
    STAGE(Sync1, sy::sync1Core, sy::Sync1T, 3e-5),  // grid: the core, before the high pass
    STAGE(Sync2, sy::sync2Core, sy::Sync2T, 2e-6),
    STAGE(Sync3, sy::sync3Core, sy::Sync3T, 2e-5),  // grid: the core, before the high pass
    STAGE(Sync6, sy::sync6Core, sy::Sync6T, 2e-5),
    STAGE(Sync7, sy::sync7Core, sy::Sync7T, 2e-5),
    STAGE(Sync8, sy::sync8Core, sy::Sync8T, 2e-5),
};

// The grid as nd-matrix-1's own test calls the core; `iSyScale` 2 doubles i_sy, `nudge` moves
// every shape word by one ulp.
std::vector<std::uint32_t> grid(const Stage& s, float iSyScale = 1.0f, bool nudge = false) {
    std::vector<std::uint32_t> out;
    for (int i = 0; i < s.n; ++i) {
        const float inc = f(s.inc[i]);
        float shape = f(s.shape[i]);
        if (nudge) shape = std::nextafter(shape, 2.0f);
        out.push_back(w(s.core(f(s.phase[i]), inc, iSyScale * inc, shape)));
    }
    return out;
}

// The running stage, rows of kRun*; `nudge` moves row 1's shape word by one ulp.
std::vector<std::uint32_t> run(const Stage& s, bool nudge = false) {
    float dt[g::kRunRows], shape[g::kRunRows];
    for (int r = 0; r < g::kRunRows; ++r) {
        dt[r] = f(g::kRunDt[r]);
        shape[r] = f(g::kRunShape[r]);
    }
    if (nudge) shape[1] = std::nextafter(shape[1], 2.0f);
    std::vector<std::uint32_t> out;
    s.run(out, dt, shape, g::kRunRows, g::kRunSamples / 4);
    return out;
}

void testStage(int k) {
    const Stage& s = kStages[k];
    std::printf("%s\n", s.name);
    const auto gr = grid(s);
    const int gridOff = differing(gr, s.rust);
    const double gridWorst = worst(gr, s.python);
    std::printf("    grid: %d of %d words differ from nd-matrix-1, worst %.3g against its Python model\n", gridOff,
                s.n, gridWorst);
    check(gridOff == 0, "grid word-identical to nd-matrix-1");
    check(gridWorst < s.tolerance, "grid within nd-matrix-1's tolerance of the Python model");
    check(differing(grid(s, 1.0f, true), s.rust) > 0, "calibrated: shape words one ulp off differ");
    check(worst(grid(s, 2.0f), s.python) >= s.tolerance, "calibrated: i_sy = 2 dt fails the tolerance");
    const std::uint32_t* want = g::kRunOut + std::size_t(k) * g::kRunRows * g::kRunSamples;
    const auto r = run(s);
    const int runOff = differing(r, want);
    std::printf("    running at 2F: %d of %d words differ\n", runOff, int(r.size()));
    if (k == 0) {
        // SYNC 1 runs into the second half cycle, where nd-matrix-1's Rust reads the phase unsigned
        // and the firmware signed (testSync1Half): its running stage is held to the Python model
        // instead, at UNISON level 0, by synth_osc_unison_test
        check(runOff > 0, "SYNC 1's run leaves nd-matrix-1's Rust in the second half cycle");
        return;
    }
    check(runOff == 0, "running stage at 2F word-identical (6 rows x 256 samples, one shape word above 1)");
    check(differing(run(s, true), want) > 0, "calibrated: a shape word one ulp off differs");
}

// SYNC 1 at phases 0.5 .. 1, which nd-matrix-1's grid does not reach: the firmware forms the slave
// phase with a signed fractional product (SSFR), so there it is (t - 1) h, not t h (nd-matrix-1's
// Rust reads t h). Against the Python model (golden/synth_sync1_half_py.h) at nd-matrix-1's
// tolerance; seen failing on the core that read t h (worst 0.98).
void testSync1Half() {
    namespace h = nordvst::golden::synth_sync1_half;
    std::printf("SYNC 1, phases 0.5 .. 1\n");
    double worstHalf = 0.0;
    for (std::size_t i = 0; i < std::size(h::kOut); ++i) {
        const float inc = f(h::kInc[i]);
        const float got = sy::sync1Core(f(h::kPhase[i]), inc, inc, f(h::kShape[i]));
        worstHalf = std::fmax(worstHalf, std::fabs(double(got) - double(f(h::kOut[i]))));
    }
    std::printf("    %zu words: worst %.3g against the Python model\n", std::size(h::kOut), worstHalf);
    check(worstHalf < 3e-5, "the second half cycle within nd-matrix-1's tolerance of the Python model");
}

// SYNC 3, 4, 5 on their pulse words (the ARM's per type) against nd-matrix-1's Python model
// (golden/synth_sync_pulse_py.h), whose starts cover the whole cycle: there the float port of SYNC 3
// is up to 8e-5 from the firmware model at these phases, against 2e-5 on
// nd-matrix-1's grid (phases 0.04 .. 0.29). SYNC 3's rows are the control. Calibrated: SYNC 4 and 5
// on SYNC 3's word 0.5, the stage before this port, must fail.
void testPulse() {
    namespace p = nordvst::golden::synth_sync_pulse;
    std::printf("SYNC 3, 4, 5 on their pulse words\n");
    using sy::sync_words::kPulse10, sy::sync_words::kPulse33, sy::sync_words::kPulseSquare;
    check(p::kPulse[0] == kPulseSquare && p::kPulse[1] == kPulse33 && p::kPulse[2] == kPulse10,
          "the grid's pulse words are sync.h's");
    const Core cores[3] = {sy::sync3Core<float>, sy::sync3Core<float, kPulse33>, sy::sync3Core<float, kPulse10>};
    const std::uint32_t* want[3] = {p::kOut3, p::kOut4, p::kOut5};
    const int n = int(std::size(p::kPhase));
    constexpr double kTol = 8e-5;
    const auto worstOf = [&](Core core, const std::uint32_t* out) {
        std::vector<std::uint32_t> got;
        for (int i = 0; i < n; ++i) {
            const float inc = f(p::kInc[i]);
            got.push_back(w(core(f(p::kPhase[i]), inc, inc, f(p::kShape[i]))));
        }
        return worst(got, out);
    };
    for (int k = 0; k < 3; ++k) {
        const double got = worstOf(cores[k], want[k]);
        std::printf("    SYNC %d: %d words, worst %.3g against the Python model\n", 3 + k, n, got);
        check(got < kTol, "within 8e-5 of the Python model, SYNC 3's bound off its grid");
    }
    const double bad4 = worstOf(cores[0], want[1]), bad5 = worstOf(cores[0], want[2]);
    std::printf("    on the word 0.5: SYNC 4 worst %.3g, SYNC 5 %.3g\n", bad4, bad5);
    check(bad4 >= kTol && bad5 >= kTol, "calibrated: SYNC 4 and 5 on SYNC 3's pulse word fail");
}

// SYNC 2..5 from Q32 phases about the slave's edges (golden kWord*): the two-lane form's output on the
// phase word; for comparison on the word of its float phase, and the one-lane form on that float phase.
void testPhaseWords() {
    namespace p = nordvst::golden::synth_sync_pulse;
    std::printf("SYNC 2..5 on phase words\n");
    // h as the stages store it, and the shift of SYNC 2's block A, on float and FV
    int ratioOff = 0, nearest = 0, lanesOff = 0, shiftOff = 0, quotient = 0;
    const int n = int(std::size(p::kSetupShape));
    for (int i = 0; i < n; ++i) {
        const auto step = sy::syncStep(f(p::kSetupShape[i]));
        const float h = step.stored();
        ratioOff += w(h) != p::kSetupRatio[i], nearest += w(step.ratio()) != p::kSetupRatio[i];
        shiftOff += sy::reciprocalWord(h) != p::kSetupShift[i], quotient += sy::fix<31>(-1.0f / h) != p::kSetupShift[i];
        if (i % 8 != 0) continue;
        const sy::FV lanes = sy::syncStep(sy::FV::from([&](int k) { return f(p::kSetupShape[i + k]); })).stored();
        const sy::IV shifts = sy::reciprocalWord(lanes);
        alignas(32) std::uint32_t s[8];
        _mm256_store_si256(reinterpret_cast<__m256i*>(s), shifts.v);
        for (int k = 0; k < 8; ++k)
            lanesOff += w(lanes.lane(k)) != p::kSetupRatio[i + k] || s[k] != p::kSetupShift[i + k];
    }
    std::printf("    h stored: %d of %d words off (rounded to nearest: %d), on FV %d; the shift %d off (a float quotient %d)\n",
                ratioOff, n, nearest, lanesOff, shiftOff, quotient);
    check(ratioOff == 0 && lanesOff == 0 && nearest > 0, "h is the model's word (calibrated: rounded to nearest it is not)");
    check(shiftOff == 0 && quotient > 0, "the shift is the model's word (calibrated: from a float quotient it is not)");
    const auto worstOf = [&](auto setup, const std::uint32_t* want, int form) {
        double worst = 0.0;
        for (int i = 0; i < 4 * int(std::size(p::kWordPhase)); ++i) {
            const float inc = f(p::kWordInc[i / 4]);
            const std::uint32_t x = p::kWordPhase[i / 4] + std::uint32_t(i % 4 + 1) * sy::fix<32>(inc);
            const float t = sy::phaseOf<float>(x);
            const decltype(setup) s(inc, inc, f(p::kWordShape[i / 4]));
            const float got = s.scaled(form == 0 ? s.raw(x) : form == 1 ? s.raw(sy::wordOf(t)) : s.raw(t));
            worst = std::fmax(worst, std::fabs(double(got) - double(f(want[i]))));
        }
        return worst;
    };
    const auto wave = [&](auto setup, int k, const std::uint32_t* want) {
        constexpr double kTol = 5e-6;
        const double word = worstOf(setup, want, 0), rounded = worstOf(setup, want, 1), cycles = worstOf(setup, want, 2);
        std::printf("    SYNC %d: on the word %.3g, on its float phase's word %.3g, the one-lane form %.3g\n", k, word, rounded, cycles);
        check(word < kTol && rounded >= kTol && cycles >= kTol,
              "within 5e-6 on the word (calibrated: its float phase's word and the one-lane form are over it)");
    };
    wave(sy::Sync2Setup<float>(0.01f, 0.01f, 0.5f), 2, p::kWordOut2);
    wave(sy::Sync3Setup<float>(0.01f, 0.01f, 0.5f), 3, p::kWordOut3);
    wave(sy::Sync3Setup<float, sy::sync_words::kPulse33>(0.01f, 0.01f, 0.5f), 4, p::kWordOut4);
    wave(sy::Sync3Setup<float, sy::sync_words::kPulse10>(0.01f, 0.01f, 0.5f), 5, p::kWordOut5);
}

// Every playable SYNC wave's level (SYNC 0 is not in kWaves): P[16] x weight 1 of its type 28..35
// (synth-p-words.csv, a = b = 0: Square 0x3e333333, Pulse 33 0x3e4ccccd, the others 0x3e800000;
// the user's rule, ticket 15). The words are typed here
// from the CSV on purpose, apart from the generated sync_level_tables.h they check. The weight is 1
// on every SYNC type, so this check does not see the weight term. Calibrated: the Other row
// nd-matrix-1 plays SYNC on must fail Square and Pulse 33.
void testLevels() {
    std::printf("SYNC levels\n");
    constexpr std::uint32_t kP16[9] = {0, 0x3e800000, 0x3e800000, 0x3e333333, 0x3e4ccccd,
                                       0x3e800000, 0x3e800000, 0x3e800000, 0x3e800000};
    const auto lawOff = [&](float level, int wave) {
        return w(level) != kP16[wave];
    };
    int off = 0;
    for (int wave = 1; wave <= 8; ++wave) {
        std::printf("    SYNC %d: %.3f\n", wave, sy::analogWaveLevel(2, wave));
        off += lawOff(sy::analogWaveLevel(2, wave), wave);
    }
    check(off == 0, "levels P[16]");
    const float other = sy::waveLevel(sy::LevelRow::Other);
    check(lawOff(other, 3) && lawOff(other, 4), "calibrated: SYNC 3 and 4 on the Other row fail");
}

// The table, and the ratio law on float and FV. The table check has no bad input of its own: it
// was seen failing, with the ratio checks, on a sync.h whose entry 1 was one ulp off.
void testRatio() {
    std::printf("Sync table and ratio\n");
    int tableOff = 0;
    for (int i = 0; i < 258; ++i) tableOff += sy::sync_words::kTable[i] != g::kTable[i];
    check(tableOff == 0, "table word-identical");
    const int n = int(std::size(g::kRatio));
    std::vector<std::uint32_t> got, nudged, lanes;
    for (int i = 0; i < n; ++i) {
        const float s = f(g::kRatioShape[i]);
        got.push_back(w(sy::syncRatio(s)));
        nudged.push_back(w(sy::syncRatio(std::nextafter(s, 3.0f))));
    }
    for (int i = 0; i < n; i += 8) {
        const sy::FV r = sy::syncRatio(sy::FV::from([&](int k) { return f(g::kRatioShape[std::min(i + k, n - 1)]); }));
        for (int k = 0; k < 8 && i + k < n; ++k) lanes.push_back(w(r.lane(k)));
    }
    std::printf("    %d shapes -0.5 .. 2.5: %d differ, %d on FV\n", n, differing(got, g::kRatio),
                differing(lanes, g::kRatio));
    check(differing(got, g::kRatio) == 0, "ratio word-identical to nd-matrix-1");
    check(differing(lanes, g::kRatio) == 0, "ratio on FV word-identical to nd-matrix-1");
    check(differing(nudged, g::kRatio) > 0, "calibrated: shape words one ulp off differ");
}

// Each stage on FV, eight lanes of different pitch and shape, against eight float stages.
void testLanesOnce() {
    constexpr int kCalls = 256;
    constexpr float kSy = float(nordvst::fx::sharc::kFirmwareRateHz);
    const float dt[8] = {1e-4f, 261.6256f / (2 * kSy), 0.004f, 0.0123f, 0.03f, 0.07f, 0.16f, 0.31f};
    const float shape[8] = {-0.1f, 0.05f, 0.25f, 0.5f, 0.6180339f, 0.97f, 1.0f, 1.4f};
    for (const Stage& s : kStages) {
        std::vector<float> lanes(std::size_t(kCalls) * 4 * 8);
        s.lanes(lanes.data(), dt, shape, kCalls);
        int off = 0, nudged = 0;
        for (int k = 0; k < 8; ++k) {
            std::vector<std::uint32_t> one, bad;
            s.run(one, &dt[k], &shape[k], 1, kCalls);
            const float worse = std::nextafter(shape[k], 2.0f);
            s.run(bad, &dt[k], &worse, 1, kCalls);
            for (int i = 0; i < 4 * kCalls; ++i) {
                const std::uint32_t lane = w(lanes[std::size_t(i) * 8 + k]);
                off += lane != one[i];
                nudged += lane != bad[i];
            }
        }
        std::printf("    %s: %d of %d words off; against one-ulp-off shapes %d\n", s.name, off, 8 * 4 * kCalls,
                    nudged);
        check(off == 0 && nudged > 0, "lanes are the float stages word for word (calibrated: one ulp off differs)");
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

// synth_osc_env_pitch_tests.rs steps_of_word: the steps whose pitch word is `word` (bisection).
float stepsOfWord(float word) {
    float lo = 0.0f, hi = 60.0f;
    for (int i = 0; i < 40; ++i) {
        const float mid = 0.5f * (lo + hi);
        if (sy::oscEnvWord(mid, true) < std::fabs(word))
            lo = mid;
        else
            hi = mid;
    }
    return std::copysign(0.5f * (lo + hi), word);
}

// The ENV AMT laws: the word under both destinations, the pitch, the ARM words, the oracle pitch.
void testOscEnv() {
    std::printf("Osc envelope ENV AMT laws\n");
    const int n = int(std::size(g::kAmtSteps));
    constexpr int kL = int(std::size(g::kLevels));
    std::vector<std::uint32_t> ctrl, pitch, ctrlBad, pitchBad, st, stLanes;
    for (int i = 0; i < n; ++i) {
        const float x = f(g::kAmtSteps[i]);
        ctrl.push_back(w(sy::oscEnvWord(x, false)));
        pitch.push_back(w(sy::oscEnvWord(x, true)));
        ctrlBad.push_back(w(sy::oscEnvWord(std::nextafter(x, 100.0f), false)));
        pitchBad.push_back(w(sy::oscEnvWord(std::nextafter(x, 100.0f), true)));
        float level[8] = {};
        for (int l = 0; l < kL; ++l) {
            level[l] = f(g::kLevels[l]);
            st.push_back(w(sy::oscEnvPitchSemitones(x, level[l])));
        }
        const sy::FV v = sy::oscEnvPitchSemitones(x, sy::FV::load(level));
        for (int l = 0; l < kL; ++l) stLanes.push_back(w(v.lane(l)));
    }
    std::printf("    %d steps -62 .. 62: Osc Ctrl %d differ, Pitch %d, semitones %d (FV %d)\n", n,
                differing(ctrl, g::kAmtWordCtrl), differing(pitch, g::kAmtWordPitch), differing(st, g::kAmtPitch),
                differing(stLanes, g::kAmtPitch));
    check(differing(ctrl, g::kAmtWordCtrl) == 0 && differing(ctrlBad, g::kAmtWordCtrl) > 0,
          "Osc Ctrl word word-identical (calibrated: steps one ulp off differ)");
    check(differing(pitch, g::kAmtWordPitch) == 0 && differing(pitchBad, g::kAmtWordPitch) > 0,
          "Pitch word word-identical (calibrated: steps one ulp off differ)");
    check(differing(st, g::kAmtPitch) == 0 && differing(stLanes, g::kAmtPitch) == 0,
          "pitch semitones word-identical, on float and FV");

    // the setter's rows, as nd-matrix-1 checks them: word x 60 against the rows' DSP steps
    // (the ARM word x 60 to 4 decimals) within 1e-3 steps; and against the ARM word itself
    double armWorst = 0, wordWorst = 0, armSwapped = 0;
    int armExact = 0;
    const int m = int(std::size(g::kArmWord));
    for (int i = 0; i < m; ++i) {
        const bool toPitch = g::kArmDst[i] == 1;
        const float x = f(g::kArmSteps[i]), dsp = f(g::kArmDspSteps[i]);
        const float got = sy::oscEnvWord(x, toPitch) * 60.0f;
        armExact += w(sy::oscEnvWord(x, toPitch)) == g::kArmWord[i];
        armWorst = std::fmax(armWorst, std::fabs(double(got) - dsp));
        wordWorst = std::fmax(wordWorst, std::fabs(double(got) - double(f(g::kArmWord[i])) * 60.0));
        armSwapped = std::fmax(armSwapped, std::fabs(double(sy::oscEnvWord(x, !toPitch) * 60.0f) - dsp));
    }
    std::printf("    %d ARM rows: worst %.3g steps (%.3g against the ARM words, %d exact); other destination's law %.3g\n",
                m, armWorst, wordWorst, armExact, armSwapped);
    check(armWorst < 1e-3 && wordWorst < 1e-3, "ARM rows within 1e-3 steps");
    check(armSwapped >= 1e-3, "calibrated: the other destination's law fails");

    // the oracle pitch rows: 0.25 semitone (the FFT peak estimator's floor)
    double pWorst = 0, pLinear = 0;
    const int p = int(std::size(g::kPitchOracleSt));
    for (int i = 0; i < p; ++i) {
        const float word = f(g::kPitchOracleWord[i]), level = f(g::kPitchOracleLevel[i]), oracle = f(g::kPitchOracleSt[i]);
        pWorst = std::fmax(pWorst, std::fabs(double(sy::oscEnvPitchSemitones(stepsOfWord(word), level)) - oracle));
        pLinear = std::fmax(pLinear, std::fabs(12.0 * word * level - oracle));  // nd-matrix-1's engine depth
    }
    std::printf("    %d oracle pitch rows: worst %.3g st; a linear 12 st depth %.3g\n", p, pWorst, pLinear);
    check(pWorst < 0.25, "oracle pitch rows within 0.25 semitone");
    check(pLinear >= 0.25, "calibrated: a linear 12-semitone depth fails");
}

}  // namespace

int main() {
    for (int k = 0; k < g::kStages; ++k) testStage(k);
    testSync1Half();
    testPulse();
    testPhaseWords();
    testLevels();
    testRatio();
    testLanes();
    testOscEnv();
    std::printf("%s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
