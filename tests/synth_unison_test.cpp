// The ANALOG unison stages of source/synth/unison.h (SUPER 0, SUPER 1, SUPER 2..4, MULTI 0..5 on
// the ARM's P words), against nd-matrix-1:
//
// - SUPER 2..4's tables against nd-matrix-1's fingerprints, its band index and FIR lanes against
//   nd-matrix-1's golden of its Python model, exactly (tests_fw_stage_golden10.rs);
// - the stages on nd-matrix-1's golden of the verified-words stages (tests_fw_stage_golden11.rs):
//   word for word against its Rust from the same start phases, and within its tolerance, 5e-4,
//   of its Python models fed the ARM words;
// - each (category, wave) running at 2F from the staggered start, word for word against
//   nd-matrix-1's FwStageState::sample_words (golden/synth_unison_rust.h, dumped by
//   tools/ndm1_synth_unison_dump.rs): 8 rows of pitch and OSC CTRL, the top key and above, a
//   knob above 1;
// - on FV: eight lanes of different pitch and knob word for word against eight float stages, in
//   the default MXCSR and with denormals flushed, and a lane restarted mid-run (startLane).
//
// Every check is calibrated on a known-bad input printed beside it: a table word flipped, the
// pitch doubled, the samples zero-extended, a voice dropped, a ratio word or a knob one ulp off.
// Then a bench of each stage on 8 lanes, as a share of one core for the 46-voice pool at 2F.

#include "golden/compare.h"
#include "golden/synth_unison_rust.h"
#include "golden/synth_unison_variants_py.h"
#include "golden/synth_unison_variants_rust.h"
#include "synth/shapes.h"
#include "synth/unison.h"

#include <immintrin.h>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <vector>

namespace {

namespace sy = nordvst::synth;
namespace uw = nordvst::synth::unison_words;
namespace g = nordvst::golden::synth_unison;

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

// Calls f(stage) with the stage of kStageWaves[i] on T, built on the words `sw`.
template <class T, class F>
void withStage(int i, const sy::StageWords& sw, F f) {
    if (i == 0) {
        sy::Super0T<T> s(sw);
        f(s);
    } else if (i == 1) {
        sy::Super1T<T> s(sw);
        f(s);
    } else if (i <= 4) {
        sy::Super24T<T> s(sw);
        f(s);
    } else {
        sy::MultiT<T> s(sw);
        f(s);
    }
}

const char* kNames[uw::kStageWaveCount] = {"SUPER 0", "SUPER 1", "SUPER 2", "SUPER 3", "SUPER 4", "MULTI 0",
                                           "MULTI 1", "MULTI 2", "MULTI 3", "MULTI 4", "MULTI 5"};

// fw_super2.rs tests fnv: FNV-1a 64 over the little-endian bytes of the words.
std::uint64_t fnv(const std::uint32_t* v, int n) {
    std::uint64_t h = 0xCBF29CE484222325ull;
    for (int i = 0; i < n; ++i)
        for (int b = 0; b < 4; ++b) h = (h ^ ((v[i] >> (8 * b)) & 0xFF)) * 0x00000100000001B3ull;
    return h;
}

void testTables() {
    std::printf("SUPER 2..4 tables, band index, FIR\n");
    const bool same = fnv(uw::kSuper24Rows, 3072) == g::kFnvRows && fnv(uw::kSuper24Wave, 985) == g::kFnvWave &&
                      fnv(uw::kSuper24Fir, 4096) == g::kFnvFir && fnv(uw::kSuper24Lattice, 5) == g::kFnvLattice;
    std::vector<std::uint32_t> wave(uw::kSuper24Wave, uw::kSuper24Wave + 985);
    wave[500] ^= 1;
    const bool flipped = fnv(wave.data(), 985) != g::kFnvWave;
    check(same, "rows, wave, FIR and biquad words match nd-matrix-1's fingerprints");
    check(flipped, "calibrated: a wave word with one bit flipped misses its fingerprint");

    int bandOff = 0, bandDoubled = 0;
    const int nb = int(std::size(g::kBand));
    for (int i = 0; i < nb; ++i) {
        bandOff += sy::bandIndex(f(g::kBandPitch[i])) != int(g::kBand[i]);
        bandDoubled += sy::bandIndex(2.0f * f(g::kBandPitch[i])) != int(g::kBand[i]);
    }
    std::printf("    band index: %d of %d differ; pitch doubled %d\n", bandOff, nb, bandDoubled);
    check(bandOff == 0 && bandDoubled > 0, "band index exact (calibrated: the pitch doubled differs)");

    int zeroOff = 0, signedOff = 0, swapped = 0;
    const int nf = int(std::size(g::kFirRel));
    for (int n = 0; n < nf; ++n) {
        std::uint32_t words[6];
        for (int k = 0; k < 6; ++k) words[k] = g::kFirWords[6 * n + k];
        const int rel = int(g::kFirRel[n]), c0 = 8 * int(g::kFirPhase[n]);
        zeroOff += sy::firLane(words, rel, c0, false) != std::int32_t(g::kFirZero[n]);
        signedOff += sy::firLane(words, rel, c0, true) != std::int32_t(g::kFirSigned[n]);
        swapped += sy::firLane(words, rel, c0, false) != std::int32_t(g::kFirSigned[n]);
    }
    std::printf("    FIR lanes: %d of %d differ zero-extended, %d sign-extended; zero- for sign- %d\n", zeroOff, nf,
                signedOff, swapped);
    check(zeroOff == 0 && signedOff == 0 && swapped > 0,
          "FIR lanes exact both ways (calibrated: zero-extended samples miss the sign-extended golden)");

    // p_stage_words.rs only_the_unison_stages_have_stage_words
    bool found = true;
    for (int i = 0; i < uw::kStageWaveCount; ++i)
        found = found && sy::stageWords(uw::kStageWaves[i][0], uw::kStageWaves[i][1]) == &uw::kStageWords[i];
    const bool none = !sy::stageWords(0, 2) && !sy::stageWords(3, 0) && !sy::stageWords(6, 5);
    check(found && none, "stageWords: SUPER 0..4 and MULTI 0..5 have words, (0, 2), (3, 0), (6, 5) none");
}

// The index in kStageWaves of category * 16 + wave.
int stageIndex(std::uint32_t catWave) {
    for (int i = 0; i < uw::kStageWaveCount; ++i)
        if (std::uint32_t(uw::kStageWaves[i][0] * 16 + uw::kStageWaves[i][1]) == catWave) return i;
    return -1;
}

// golden11 rows: one call (4 samples) from the phases nd-matrix-1's test sets. `dropVoice0`
// zeroes voice 0's weights.
std::vector<std::uint32_t> g11(bool dropVoice0) {
    std::vector<std::uint32_t> out;
    for (int row = 0; row < int(std::size(g::kG11Dt)); ++row) {
        const int i = stageIndex(g::kG11Wave[row]);
        sy::StageWords sw = uw::kStageWords[i];
        if (dropVoice0) sw.own[0] = sw.cross[0] = 0.0f;
        withStage<float>(i, sw, [&](auto& s) {
            if constexpr (requires { s.x; }) {  // SUPER 0, 1 (8 phases a lane) and MULTI (3)
                for (int j = 0; j < int(std::size(s.x)); ++j) {
                    s.x[j] = f(g::kG11PhaseX[8 * row + j]);
                    s.y[j] = f(g::kG11PhaseY[8 * row + j]);
                }
            }
            float y[4];
            s.process(y, f(g::kG11Dt[row]), f(g::kG11S5[row]));
            for (float v : y) out.push_back(w(v));
        });
    }
    return out;
}

void testG11() {
    std::printf("Verified-words golden (SUPER 0, SUPER 1, MULTI 0, 4, 2)\n");
    const auto got = g11(false), dropped = g11(true);
    double worst = 0, worstDropped = 0;
    for (std::size_t k = 0; k < got.size(); ++k) {
        worst = std::fmax(worst, std::fabs(double(f(got[k])) - f(g::kG11Python[k])));
        worstDropped = std::fmax(worstDropped, std::fabs(double(f(dropped[k])) - f(g::kG11Python[k])));
    }
    const int off = differing(got, g::kG11Rust);
    std::printf("    %d of %d words differ from nd-matrix-1; worst %.3g against its Python models, %.3g with voice 0 "
                "dropped\n",
                off, int(got.size()), worst, worstDropped);
    check(off == 0, "word-identical to nd-matrix-1's Rust from the same start phases");
    check(worst < 5e-4, "within nd-matrix-1's tolerance, 5e-4, of the Python models fed the ARM words");
    check(worstDropped >= 5e-4, "calibrated: voice 0 dropped fails the tolerance");
}

enum class Bad { None, Ctrl, Ratio, Voice };

// The running stage of kStageWaves[i], rows of kRun*, from a fresh (staggered) stage.
std::vector<std::uint32_t> run(int i, Bad bad = Bad::None) {
    sy::StageWords sw = uw::kStageWords[i];
    if (bad == Bad::Ratio) sw.ratios[0][1] = std::nextafter(sw.ratios[0][1], 2.0f);
    if (bad == Bad::Voice) sw.own[0] = sw.cross[0] = 0.0f;
    std::vector<std::uint32_t> out;
    for (int r = 0; r < g::kRunRows; ++r) {
        float ctrl = f(g::kRunCtrl[r]);
        if (bad == Bad::Ctrl && r == 1) ctrl = std::nextafter(ctrl, 2.0f);
        withStage<float>(i, sw, [&](auto& s) {
            for (int c = 0; c < g::kRunSamples / 4; ++c) {
                float y[4];
                s.process(y, f(g::kRunDt[r]), ctrl);
                for (float v : y) out.push_back(w(v));
            }
        });
    }
    return out;
}

void testRunning() {
    std::printf("Running at 2F from the staggered start (8 rows x 256 samples)\n");
    for (int i = 0; i < uw::kStageWaveCount; ++i) {
        const std::uint32_t* want = g::kRunOut + std::size_t(i) * g::kRunRows * g::kRunSamples;
        const int off = differing(run(i), want);
        const int ctrl = differing(run(i, Bad::Ctrl), want);
        const int ratio = differing(run(i, Bad::Ratio), want);
        const int voice = differing(run(i, Bad::Voice), want);
        std::printf("    %s: %d of %d words differ; knob one ulp off %d, ratio word one ulp off %d, voice 0 dropped "
                    "%d\n",
                    kNames[i], off, g::kRunRows * g::kRunSamples, ctrl, ratio, voice);
        check(off == 0 && ctrl > 0 && ratio > 0 && voice > 0,
              "word-identical to nd-matrix-1 (calibrated: each bad input differs)");
    }
}

// Each stage on FV, eight lanes of different pitch and knob, against eight float stages; lane 3
// restarted (startLane, after zeroing its float words) at call kRestart.
constexpr float kSy = float(nordvst::fx::sharc::kFirmwareRateHz);
const float kLaneDt[8] = {1e-4f, 261.6256f / (2 * kSy), 0.004f, 0.0123f, 0.03f, 4186.009f / (2 * kSy), 0.16f, 0.31f};
const float kLaneCtrl[8] = {-0.1f, 0.05f, 0.25f, 0.5f, 0.6180339f, 0.97f, 1.0f, 1.4f};
constexpr int kCalls = 256, kRestart = 100;

void testLanesOnce() {
    for (int i = 0; i < uw::kStageWaveCount; ++i) {
        std::vector<float> lanes(std::size_t(kCalls) * 4 * 8);
        withStage<sy::FV>(i, uw::kStageWords[i], [&](auto& s) {
            const sy::FV d = sy::FV::load(kLaneDt), c = sy::FV::load(kLaneCtrl);
            for (int k = 0; k < kCalls; ++k) {
                if (k == kRestart) {
                    s.forEachState([](sy::FV& v) { v.setLane(3, 0.0f); });
                    s.startLane(3);
                }
                sy::FV y[4];
                s.process(y, d, c);
                for (int n = 0; n < 4; ++n) y[n].store(lanes.data() + (4 * k + n) * 8);
            }
        });
        int off = 0, nudged = 0;
        for (int lane = 0; lane < 8; ++lane) {
            for (const bool bad : {false, true}) {
                const float ctrl = bad ? std::nextafter(kLaneCtrl[lane], 2.0f) : kLaneCtrl[lane];
                std::vector<std::uint32_t> one;
                const auto play = [&](int calls) {
                    withStage<float>(i, uw::kStageWords[i], [&](auto& s) {
                        for (int k = 0; k < calls; ++k) {
                            float y[4];
                            s.process(y, kLaneDt[lane], ctrl);
                            for (float v : y) one.push_back(w(v));
                        }
                    });
                };
                if (lane == 3) {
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
        std::printf("    %s: %d of %d words off; against one-ulp-off knobs %d\n", kNames[i], off, 8 * 4 * kCalls, nudged);
        check(off == 0 && nudged > 0,
              "lanes are the float stages word for word, lane 3 restarted (calibrated: one ulp off differs)");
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

// Each stage alone on FV, eight voices across the keyboard (55 Hz .. the top key), OSC CTRL
// 0.5, as a share of one core for the 46-voice pool at 2F: ceil(46 / 8) = 6 registers, 2F / 4
// calls a second each. Denormals flushed, as in the plugin. SUB OSC 0, the wave of
// analog_section_test's bench, is timed alongside for reference.
template <class S>
void time(const char* name, S& s) {
    constexpr int kBenchCalls = 200000;
    const double callsPerSecond = 6.0 * 2.0 * nordvst::fx::sharc::kFirmwareRateHz / 4.0;
    const sy::FV d = sy::FV::from([](int k) { return 55.0f * float(1 << k) / (2 * kSy); });
    const sy::FV c(0.5f);
    sy::FV acc;
    const auto t0 = std::chrono::steady_clock::now();
    for (int k = 0; k < kBenchCalls; ++k) {
        sy::FV y[4];
        s.process(y, sy::minv(d, sy::FV(4186.009f / (2 * kSy))), c);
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
    for (int i = 0; i < uw::kStageWaveCount; ++i)
        withStage<sy::FV>(i, uw::kStageWords[i], [&](auto& s) { time(kNames[i], s); });
    sy::SubOsc0T<sy::FV> sub;
    time("SUB OSC 0 (reference)", sub);
    _mm_setcsr(csr);
}

}  // namespace

// UNISON (analog-port ticket 12): the stages on the words of each panel level, (a, b) =
// (level, level) (ASSUMED), against nd-matrix-1's Rust on the same words word for word, and its Rust
// against its Python models on them within 6e-4 (5.06e-4 on SUPER 1 at level 3; 5e-4 at level 0).
void testLevels() {
    namespace gv = nordvst::golden::synth_unison_variants;
    namespace gp = nordvst::golden::synth_unison_variants_py;
    std::printf("UNISON levels 1..3 (the level words, unison_variant_tables.h)\n");
    bool tablesSame = true;
    for (int i = 0; i < uw::kStageWaveCount; ++i)
        for (int level = 1; level <= 3; ++level)
            for (int k = 0; k < int(std::size(uw::kVariantWordBits[level - 1][i])); ++k) tablesSame = tablesSame && gv::kWords[(i * 3 + level - 1) * std::size(uw::kVariantWordBits[level - 1][i]) + k] == uw::kVariantWordBits[level - 1][i][k];
    check(tablesSame, "the level words are nd-matrix-1's dump's");
    const int per = gv::kRunRows * gv::kRunSamples;
    for (int i = 0; i < uw::kStageWaveCount; ++i) {
        int off = 0, flat = 0;
        for (int level = 1; level <= 3; ++level) {
            const std::uint32_t* want = gv::kRunOut + std::size_t((i * 3 + level - 1) * per);
            for (const int words : {level, 0}) {   // the level's words, and level 0's: the calibration
                std::vector<std::uint32_t> got;
                for (int r = 0; r < gv::kRunRows; ++r)
                    withStage<float>(i, sy::unisonWords(words, i), [&](auto& s) {
                        for (int c = 0; c < gv::kRunSamples / 4; ++c) {
                            float y[4];
                            s.process(y, f(gv::kRunDt[r]), f(gv::kRunCtrl[r]));
                            for (float v : y) got.push_back(w(v));
                        }
                    });
                (words == level ? off : flat) += differing(got, want);
            }
        }
        std::printf("    %s: %d of %d words differ over the 3 levels; on level 0's words %d\n", kNames[i], off, 3 * per,
                    flat);
        check(off == 0 && flat > 0, "word-identical to nd-matrix-1 at every level (calibrated: level 0's words differ)");
    }
    // golden11's cases on the level words, from the start phases nd-matrix-1's dump set; lane y
    // (ticket 17) beside lane x
    std::vector<std::uint32_t> got, gotY;
    const int rows = int(std::size(gp::kPyLevel));
    for (int row = 0; row < rows; ++row) {
        static constexpr int kCaseStage[5] = {0, 1, 5, 9, 7};   // golden11's SUPER 0, SUPER 1, MULTI 0, 4, 2
        const int i = kCaseStage[gp::kPyCase[row]];
        withStage<float>(i, sy::unisonWords(int(gp::kPyLevel[row]), i), [&](auto& s) {
            if constexpr (requires { s.x; }) {   // SUPER 0, 1 (8 phases a lane) and MULTI (3)
                for (int j = 0; j < int(std::size(s.x)); ++j) {
                    s.x[j] = f(gv::kG11PhaseX[8 * row + j]);
                    s.y[j] = f(gv::kG11PhaseY[8 * row + j]);
                }
            }
            const int k = row % 4;   // pitch (0.003, 0.015) outer, s5 (0.2, 0.7) inner
            float x[4], y[4];
            s.process(x, k < 2 ? 0.003f : 0.015f, k % 2 == 0 ? 0.2f : 0.7f, y);
            for (float v : x) got.push_back(w(v));
            for (float v : y) gotY.push_back(w(v));
        });
    }
    const int off = differing(got, gv::kG11Rust);
    double worst = 0, shifted = 0;
    const int words = 4 * rows, perLevel = words / 3;
    for (int k = 0; k < words; ++k) {
        worst = std::fmax(worst, std::fabs(double(f(gv::kG11Rust[k])) - f(gp::kPyOut[k])));
        shifted = std::fmax(shifted, std::fabs(double(f(gv::kG11Rust[k])) - f(gp::kPyOut[(k + perLevel) % words])));
    }
    std::printf("    golden11's cases: %d of %d words differ from nd-matrix-1's Rust; its Rust %.3g from its Python models "
                "(%.3g against the next level's)\n",
                off, words, worst, shifted);
    check(off == 0, "golden11's cases on the level words, word-identical to nd-matrix-1's Rust");
    check(worst < 6e-4 && shifted >= 6e-4,
          "nd-matrix-1's Rust within 6e-4 of its Python models on the level words (calibrated: another level's)");
    // lane y: nd-matrix-1's Rust holds lane x only, so its Python models are the golden, at the
    // bound its Rust holds lane x to them
    double worstY = 0, xAsY = 0;
    for (int k = 0; k < words; ++k) {
        worstY = std::fmax(worstY, std::fabs(double(f(gotY[std::size_t(k)])) - f(gp::kPyOutY[k])));
        xAsY = std::fmax(xAsY, std::fabs(double(f(got[std::size_t(k)])) - f(gp::kPyOutY[k])));
    }
    std::printf("    lane y (ticket 17): %.3g from the Python models; lane x's output in its place %.3g\n", worstY,
                xAsY);
    check(worstY < 6e-4 && xAsY >= 6e-4,
          "lane y within 6e-4 of the Python models on the level words (calibrated: lane x's output fails it)");
}

int main() {
    testTables();
    testG11();
    testRunning();
    testLevels();
    testLanes();
    bench();
    std::printf("%s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
