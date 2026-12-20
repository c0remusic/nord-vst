// The WAVE bank of source/synth/wave_bank.h (the stage 0x1247B6 and its run-time table loader),
// against nd-matrix-1 (golden/synth_wave_rust.h, dumped by tools/ndm1_synth_wave_dump.rs):
//
// (a) the stage on the boot table (wave id 0, compiled in), running at 2F from the voice start,
//     word for word against nd-matrix-1's wave_bank_sample: 8 pitches, the top key and above;
// (b) the 46 tables the loader builds from the user's bank0_CODE image (argv[1],
//     content/firmware/ns4_bank0_CODE.bin, written by tools/ns4_os_extract.py) against the ones
//     nd-matrix-1's tables_from_file builds from the update file through its own extraction: FNV
//     fingerprints of rows and wave words, and the stage on every table at 4 pitches. Skipped, with
//     the loader's message, when the image is absent: the tables are never committed. Table 0 is
//     also held to the compiled-in boot table, which the firmware's boot copy is;
// - on FV: eight lanes of different pitch word for word against eight float stages, in the default
//   MXCSR and with denormals flushed, a lane restarted mid-run (startLane), at UNISON OFF and 3;
// - the loader's failure paths: an absent file, a registry record off its layout.
//
// (c) the type-54 P words (ticket 15): the stage on the boot table at UNISON OFF, 1, 2, 3 and on
//     a stress set of words, against nd-matrix-1's firmware-exact Python model fed the same words
//     (golden/synth_wave_unison_py.h, tools/ndm1_synth_wave_unison_py.py), within the bound the
//     one-lane form holds at UNISON OFF, per unit of the mix's reach (synth_osc_unison_test's);
// (d) SUPER 2..4 (ticket 15) on their WAVE tables against nd-matrix-1's Python model (see below);
//
// Every check is calibrated on a known-bad input printed beside it. Then a bench of the stage on
// 8 lanes, as a share of one core for the 46-voice pool at 2F.

#include "golden/compare.h"
#include "golden/synth_wave_rust.h"
#include "golden/synth_super24_bank_py.h"
#include "golden/synth_wave_unison_py.h"
#include "synth/wave_bank.h"
#include "synth/waves.h"

#include <immintrin.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

namespace {

namespace sy = nordvst::synth;
namespace uw = nordvst::synth::unison_words;
namespace wb = nordvst::synth::wave_bank;
namespace g = nordvst::golden::synth_wave;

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

// fw_super2.rs tests fnv: FNV-1a 64 over the little-endian bytes of the words.
std::uint64_t fnv(const std::vector<std::uint32_t>& v) {
    std::uint64_t h = 0xCBF29CE484222325ull;
    for (std::uint32_t x : v)
        for (int b = 0; b < 4; ++b) h = (h ^ ((x >> (8 * b)) & 0xFF)) * 0x00000100000001B3ull;
    return h;
}

// The stage on `t` from the voice start, `samples` a row, each row's dt; `nudge` puts dt one
// ulp up.
std::vector<std::uint32_t> run(const uw::BandTable& t, const std::uint32_t* dts, int rows, int samples,
                               bool nudge = false) {
    std::vector<std::uint32_t> out;
    for (int r = 0; r < rows; ++r) {
        const float dt = nudge ? std::nextafter(f(dts[r]), 1.0f) : f(dts[r]);
        sy::WaveBankT<float> s(t);
        for (int c = 0; c < samples / 4; ++c) {
            float y[4];
            s.process(y, dt, 0.0f);
            for (float v : y) out.push_back(w(v));
        }
    }
    return out;
}

// The boot table with every sample's low bit flipped: a known-bad table.
const uw::BandTable& flippedBoot() {
    static const std::vector<std::uint32_t> flipped = [] {
        std::vector<std::uint32_t> v(uw::kSuper24Wave, uw::kSuper24Wave + 985);
        for (auto& x : v) x ^= 0x00010001u;
        return v;
    }();
    static const uw::BandTable bad = [] {
        uw::BandTable t = uw::kBootTable;
        t.wave = flipped.data();
        return t;
    }();
    return bad;
}

void testBoot() {
    std::printf("(a) Boot table (wave id 0) at 2F from the voice start (8 rows x 256 samples)\n");
    const int n = g::kBootRows * g::kBootSamples;
    const int off = differing(run(uw::kBootTable, g::kBootDt, g::kBootRows, g::kBootSamples), g::kBootOut);
    const int nudged = differing(run(uw::kBootTable, g::kBootDt, g::kBootRows, g::kBootSamples, true), g::kBootOut);
    const int flips = differing(run(flippedBoot(), g::kBootDt, g::kBootRows, g::kBootSamples), g::kBootOut);
    std::printf("    %d of %d words differ; dt one ulp off %d, sample low bits flipped %d\n", off, n, nudged, flips);
    check(off == 0 && nudged > 0 && flips > 0,
          "word-identical to nd-matrix-1's wave_bank_sample (calibrated: each bad input differs)");
}

namespace gu = nordvst::golden::synth_wave_unison;
namespace ow = nordvst::synth::osc_unison_words;
constexpr int kBlocks = sy::kUnisonLevels + 1;   // the golden's: levels 0..3, then the stress words

// Block b's words: level b's (none at 0: the one-lane form), or the stress set.
sy::OscUnisonWords blockWords(int b) {
    return ow::fromBits(b == sy::kUnisonLevels ? gu::kStress : ow::kWaveUnisonBits[b], ow::kWaveUnisonBits[0][8]);
}

// Which output is held to which golden lane: lane x to kOut, lane y to kOutY (ticket 17), and lane
// x to kOutY (the calibration of lane y: a section without lane y would copy lane x).
enum class Lane { X, Y, XAsY };

// The worst distance of the stage on block `b` against the model, over level 0's P[16] (the
// level table's), each call from the model's input phases; `uni` the words the stage plays
// (nullptr: the one-lane form), on table `t`.
double worstOf(int b, const sy::OscUnisonWords* uni, const uw::BandTable& t = uw::kBootTable, Lane lane = Lane::X) {
    const float p16 = f(ow::kWaveUnisonBits[0][8]);
    const std::uint32_t* want = lane == Lane::X ? gu::kOut : gu::kOutY;
    double worst = 0.0;
    for (int r = 0; r < int(std::size(gu::kDt)); ++r) {
        const std::size_t at = std::size_t((b * int(std::size(gu::kDt)) + r) * gu::kCalls * 4);
        sy::WaveBankT<float> s(t);
        for (int c = 0; c < gu::kCalls; ++c) {
            for (int k = 0; k < 4; ++k) s.ph[k] = gu::kPhase[at + std::size_t(4 * c + k)];
            float x[4], y[4];
            s.process(x, f(gu::kDt[r]), 0.0f, uni, y);
            const float* got = lane == Lane::Y ? y : x;
            for (int i = 0; i < 4; ++i)
                worst = std::fmax(worst, std::fabs(double(got[i]) - double(f(want[at + std::size_t(4 * c + i)])) / p16));
        }
    }
    return worst;
}

// The most an error e in each oscillator's output can add up to at a lane: sum |w| |P[16] ratio|.
double reach(const sy::OscUnisonWords& w, const sy::LaneWeights& l) {
    return (std::fabs(l.own1) + std::fabs(l.other1) + std::fabs(l.own2) + std::fabs(l.other2)) * std::fabs(w.p16OverLevel0);
}

void testUnison() {
    std::printf("(c) The type-54 words at UNISON OFF, 1..3 and stress, against nd-matrix-1's Python model\n");
    // one oscillator's allowance: the stage's float words against the core's 40-bit registers, a
    // few ulps of its outputs (up to about 4); UNISON OFF is one oscillator at reach 1
    constexpr double kBound = 1e-6;
    const double off = worstOf(0, nullptr), flips = worstOf(0, nullptr, flippedBoot());
    std::printf("    UNISON OFF, the one-lane form: %.3g (bound %.3g); sample low bits flipped %.3g\n", off, kBound, flips);
    check(off < kBound && flips >= kBound,
          "UNISON OFF within the bound of the model on the type-54 words (calibrated: flipped samples fail)");
    double ratio = 0.0, ratioOneLane = 1e300, ratioPlaceholder = 1e300, ratioY = 0.0, ratioXAsY = 1e300;
    for (int b = 1; b < kBlocks; ++b) {
        const sy::OscUnisonWords w = blockWords(b);
        // fw_wave.rs's placeholder in the words' place: both oscillators of lane x at 0.5
        sy::OscUnisonWords placeholder = w;
        placeholder.x.own1 = placeholder.x.own2 = 0.5f;
        const double bound = reach(w, w.x) * kBound, boundY = reach(w, w.y) * kBound;
        ratio = std::fmax(ratio, worstOf(b, &w) / bound);
        ratioOneLane = std::fmin(ratioOneLane, worstOf(b, nullptr) / bound);
        ratioPlaceholder = std::fmin(ratioPlaceholder, worstOf(b, &placeholder) / bound);
        ratioY = std::fmax(ratioY, worstOf(b, &w, uw::kBootTable, Lane::Y) / boundY);
        ratioXAsY = std::fmin(ratioXAsY, worstOf(b, &w, uw::kBootTable, Lane::XAsY) / boundY);
    }
    std::printf("    levels 1..3 and stress: at most %.2f of their bound; the one-lane form there at least %.3g "
                "times it, the placeholder weights 0.5 / 0.5 %.3g times\n",
                ratio, ratioOneLane, ratioPlaceholder);
    std::printf("    lane y (ticket 17): at most %.2f of its bound; lane x in its place at least %.3g times it\n", ratioY,
                ratioXAsY);
    check(ratio < 1.0, "UNISON 1..3 and the stress words within their oscillators' bound of the model");
    check(ratioY < 1.0 && ratioXAsY >= 1.0,
          "lane y within its oscillators' bound of the model (calibrated: lane x's output fails it)");
    check(ratioOneLane >= 1.0 && ratioPlaceholder >= 1.0,
          "calibrated: the one-lane form, and the placeholder weights, fail it at each");
}

std::vector<std::uint8_t> readFile(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

void testFailures(const std::vector<std::uint8_t>& image) {
    std::printf("Loader failure paths\n");
    const sy::WaveBank absent = sy::loadWaveBank(std::filesystem::path("no/such/ns4_bank0_CODE.bin"));
    std::printf("    absent: %s\n", absent.error.c_str());
    check(!absent.available() && absent.error.find("no/such") != std::string::npos,
          "an absent image is unavailable, and the message names it");
    const sy::WaveBank empty = sy::loadWaveBank(nullptr, 0);
    check(!empty.available(), "an empty image is unavailable");
    if (image.empty()) return;
    std::vector<std::uint8_t> bad = image;
    bad[wb::kRegistry - wb::kLoadBase + 28 * 7 + 8] ^= 1;  // record 7's `8` word
    const sy::WaveBank foreign = sy::loadWaveBank(bad.data(), bad.size());
    std::printf("    record 7 off its layout: %s\n", foreign.error.c_str());
    check(!foreign.available() && foreign.tables.empty(), "a record off its layout makes the bank unavailable");
}

void testImage(const sy::WaveBank& bank, const std::vector<std::uint8_t>& image) {
    std::printf("(b) The 46 tables of the OS image against nd-matrix-1's tables_from_file\n");
    check(bank.available() && int(bank.tables.size()) == g::kTables, "the loader builds 46 tables");
    if (!bank.available()) return;

    int fpOff = 0;
    for (int k = 0; k < g::kTables; ++k) {
        const auto& t = bank.tables[std::size_t(k)];
        fpOff += fnv(t.rows) != g::kTableFnvRows[k] || fnv(t.wave) != g::kTableFnvWave[k] ||
                 t.wave.size() != g::kTableWords[k];
    }
    // known-bad: one sample of table 40 (Bell) changed in the image, and the tail trim undone
    std::vector<std::uint8_t> bad = image;
    std::uint32_t data = 0;
    wb::word(bad.data(), bad.size(), wb::kRegistry + 28 * 40 + 20, data);
    bad[data - wb::kLoadBase + 2 * 100] ^= 1;
    const sy::WaveBank badBank = sy::loadWaveBank(bad.data(), bad.size());
    const bool sampleSeen = fnv(badBank.tables[40].wave) != g::kTableFnvWave[40];
    std::vector<std::uint32_t> untrimmed = bank.tables[45].wave;
    untrimmed.push_back(0);
    const bool trimSeen = fnv(untrimmed) != g::kTableFnvWave[45];
    std::printf("    %d of %d tables miss a fingerprint; one image sample changed %s, a word added %s\n", fpOff,
                g::kTables, sampleSeen ? "missed" : "MATCHED", trimSeen ? "missed" : "MATCHED");
    check(fpOff == 0 && sampleSeen && trimSeen,
          "rows and wave words match nd-matrix-1's fingerprints (calibrated: a changed sample, a longer table)");

    const auto& t0 = bank.tables[0];
    const auto& t1 = bank.tables[1];
    const bool boot = t0.wave.size() == 985 && std::equal(t0.wave.begin(), t0.wave.end(), uw::kSuper24Wave) &&
                      std::equal(t0.rows.begin(), t0.rows.end(), uw::kSuper24Rows);
    const bool notBoot = !std::equal(t1.wave.begin(), t1.wave.end(), uw::kSuper24Wave);
    check(boot && notBoot, "table 0 (Second) is the compiled-in boot table, rows and words (calibrated: table 1 is not)");

    const int per = g::kTableRows * g::kTableSamples;
    int off = 0, swapped = 0;
    for (int k = 0; k < g::kTables; ++k) {
        const std::uint32_t* want = g::kTableOut + std::size_t(k) * per;
        off += differing(run(bank.view(k), g::kTableDt, g::kTableRows, g::kTableSamples), want);
        swapped += differing(run(bank.view((k + 1) % g::kTables), g::kTableDt, g::kTableRows, g::kTableSamples), want) > 0;
    }
    std::printf("    %d of %d words differ; %d of %d tables differ on their neighbour's table\n", off, g::kTables * per,
                swapped, g::kTables);
    check(off == 0 && swapped == g::kTables,
          "the stage on every table word-identical to nd-matrix-1 (calibrated: the wrong table differs)");
}

// (d) SUPER Organ, Saw Bright, Square Bright (types 24..26, ticket 15): stage 0x124985 (unison.h
// Super24T) on WAVE tables 8, 24, 25 at UNISON 0..3, from the staggered start, against
// nd-matrix-1's Python model fed the same rebuilt tables and the CSV's words
// (golden/synth_super24_bank_py.h, tools/ndm1_synth_super24_bank_py.py). The oracle checked the
// model on the boot table only: on these tables it is ASSUMED. Bound: nd-matrix-1's 5e-4 for its
// Python models of the unison stages (synth_unison_test). Calibrated: the boot table, the stage
// before this ticket, must fail it.
namespace gs = nordvst::golden::synth_super24_bank;

// `lane`: lane x (UNISON 0..3), or lane y against kOutY (ticket 17; UNISON 1..3, level 0 has no
// lane y words: the section copies lane x there).
double super24Worst(const sy::WaveBank& bank, bool boot, Lane lane = Lane::X) {
    double worst = 0.0;
    const std::uint32_t* want = lane == Lane::X ? gs::kOut : gs::kOutY;
    for (int k = 0; k < 3; ++k) {
        const uw::BandTable t = boot ? uw::kBootTable : bank.view(gs::kTables[k]);
        for (int level = 0; level < sy::kUnisonLevels; ++level)
            for (const std::uint32_t dt : gs::kDt)
                for (const std::uint32_t spread : gs::kSpread) {
                    sy::Super24T<float> s(sy::unisonWords(level, 2 + k), t);
                    for (int c = 0; c < gs::kCalls; ++c) {
                        float x[4], y[4];
                        s.process(x, f(dt), f(spread), y);
                        const float* got = lane == Lane::Y ? y : x;
                        for (int i = 0; i < 4; ++i, ++want)
                            if (lane == Lane::X || level > 0)
                                worst = std::fmax(worst, std::fabs(double(got[i]) - double(f(*want))));
                    }
                }
    }
    return worst;
}

void testSuper24(const sy::WaveBank& bank) {
    std::printf("(d) SUPER 2..4 on WAVE tables 8, 24, 25, UNISON 0..3, against nd-matrix-1's Python model\n");
    const double worst = super24Worst(bank, false), boot = super24Worst(bank, true);
    std::printf("    %zu words: worst %.3g; on the boot table %.3g\n", std::size(gs::kOut), worst, boot);
    check(worst < 5e-4 && boot >= 5e-4, "within 5e-4 of the model (calibrated: the boot table fails)");
    const double y = super24Worst(bank, false, Lane::Y), xAsY = super24Worst(bank, false, Lane::XAsY);
    std::printf("    lane y at UNISON 1..3 (ticket 17): worst %.3g; lane x in its place %.3g\n", y, xAsY);
    check(y < 5e-4 && xAsY >= 5e-4, "lane y within 5e-4 of the model (calibrated: lane x's output fails it)");
}

// The stage on FV, eight lanes of different pitch, against eight float stages; lane 3 restarted
// (startLane, after zeroing its float words) at call kRestart.
constexpr float kSy = float(nordvst::fx::sharc::kFirmwareRateHz);
const float kLaneDt[8] = {1e-4f, 261.6256f / (2 * kSy), 0.004f, 0.0123f, 0.03f, 4186.009f / (2 * kSy), 0.16f, 0.31f};
constexpr int kCalls = 256, kRestart = 100;

void testLanesOnce(const char* name, const uw::BandTable& t, const sy::OscUnisonWords* uni = nullptr) {
    std::vector<float> lanes(std::size_t(kCalls) * 4 * 8);
    sy::WaveBankT<sy::FV> s(t);
    const sy::FV d = sy::FV::load(kLaneDt);
    for (int k = 0; k < kCalls; ++k) {
        if (k == kRestart) {
            s.forEachState([](sy::FV& v) { v.setLane(3, 0.0f); });
            s.startLane(3);
        }
        sy::FV y[4];
        s.process(y, d, 0.0f, uni);
        for (int n = 0; n < 4; ++n) y[n].store(lanes.data() + (4 * k + n) * 8);
    }
    int off = 0, nudged = 0;
    for (int lane = 0; lane < 8; ++lane) {
        for (const bool bad : {false, true}) {
            const float dt = bad ? std::nextafter(kLaneDt[lane], 1.0f) : kLaneDt[lane];
            std::vector<std::uint32_t> one;
            const auto play = [&](int calls) {
                sy::WaveBankT<float> s1(t);
                for (int k = 0; k < calls; ++k) {
                    float y[4];
                    s1.process(y, dt, 0.0f, uni);
                    for (float v : y) one.push_back(w(v));
                }
            };
            if (lane == 3) {
                play(kRestart);
                play(kCalls - kRestart);  // a fresh stage: the restart
            } else {
                play(kCalls);
            }
            for (int n = 0; n < 4 * kCalls; ++n) (bad ? nudged : off) += w(lanes[std::size_t(n) * 8 + lane]) != one[n];
        }
    }
    std::printf("    %s: %d of %d words off; against one-ulp-off pitches %d\n", name, off, 8 * 4 * kCalls, nudged);
    check(off == 0 && nudged > 0,
          "lanes are the float stages word for word, lane 3 restarted (calibrated: one ulp off differs)");
}

void testLanes(const sy::WaveBank& bank) {
    const unsigned csr = _mm_getcsr();
    for (const bool ftz : {false, true}) {
        if (ftz) golden::flushDenormals();
        std::printf("Lanes (eight voices per register), %s\n", ftz ? "denormals flushed (FTZ / DAZ)" : "default mode");
        testLanesOnce("boot table", uw::kBootTable);
        testLanesOnce("boot table, UNISON 3", uw::kBootTable, sy::waveUnisonWords(3));
        if (bank.available()) testLanesOnce("table 40 (Bell)", bank.view(40));
    }
    _mm_setcsr(csr);
}

// The stage alone on FV, eight voices across the keyboard (55 Hz .. the top key), as a share of
// one core for the 46-voice pool at 2F: ceil(46 / 8) = 6 registers, 2F / 4 calls a second each.
// Denormals flushed, as in the plugin.
void time(const char* name, const uw::BandTable& t, const sy::OscUnisonWords* uni = nullptr) {
    constexpr int kBenchCalls = 200000;
    const double callsPerSecond = 6.0 * 2.0 * nordvst::fx::sharc::kFirmwareRateHz / 4.0;
    const sy::FV d = sy::minv(sy::FV::from([](int k) { return 55.0f * float(1 << k) / (2 * kSy); }),
                              sy::FV(4186.009f / (2 * kSy)));
    sy::WaveBankT<sy::FV> s(t);
    sy::FV acc;
    const auto t0 = std::chrono::steady_clock::now();
    for (int k = 0; k < kBenchCalls; ++k) {
        sy::FV y[4];
        s.process(y, d, 0.0f, uni);
        acc = acc + y[0] + y[1] + y[2] + y[3];
    }
    const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / kBenchCalls;
    std::printf("    %s: %.1f ns a call of 8 lanes, %.2f %% of one core (sink %g)\n", name, ns,
                100.0 * ns * 1e-9 * callsPerSecond, double(acc.lane(0)));
}

void bench(const sy::WaveBank& bank) {
    const unsigned csr = _mm_getcsr();
    golden::flushDenormals();
    std::printf("Bench: the WAVE stage alone, 46 voices at 2F (6 registers)\n");
    time("boot table", uw::kBootTable);
    if (bank.available()) time("table 9 (Principal, the largest)", bank.view(9));
    time("boot table, UNISON 3 (four table reads a hold)", uw::kBootTable, sy::waveUnisonWords(3));
    _mm_setcsr(csr);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: synth_wave_test <ns4_bank0_CODE.bin>\n");
        return 2;
    }
    testBoot();
    testUnison();
    const std::filesystem::path path = argv[1];
    const std::vector<std::uint8_t> image = std::filesystem::exists(path) ? readFile(path) : std::vector<std::uint8_t>{};
    const sy::WaveBank bank = sy::loadWaveBank(path);
    testFailures(image);
    if (image.empty())
        std::printf("(b) SKIPPED: %s\n", bank.error.c_str());
    else
        testImage(bank, image);
    // the golden's inputs are the port's, with or without the image
    bool same = true;
    for (int j = 0; j < 16; ++j) same = same && gs::kStart[j] == w(uw::kStartPhases[j]);
    for (int k = 0; k < 3; ++k) same = same && gs::kTables[k] == sy::kWaves[sy::waveAt(6, 2 + k)].waveTable;
    check(same,
          "the SUPER 2..4 golden's tables and start phases are the port's");
    if (bank.available())
        testSuper24(bank);
    else
        std::printf("(d) SKIPPED: %s\n", bank.error.c_str());
    testLanes(bank);
    bench(bank);
    std::printf("%s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
