// The firmware FM oscillator of source/synth/fm.h (strip types 49..53, stages 0x124269 / 0x12453F,
// the ARM band-table generator, the voice inputs), against nd-matrix-1 (golden/synth_fm_rust.h,
// dumped by tools/ndm1_synth_fm_dump.rs):
//
// (a) the 20 stage goldens: word for word against nd-matrix-1's Rust on them (outputs and the
//     accumulators after the call), and within nd-matrix-1's 1e-3 of its Python models;
// (b) the band tables: the generator word for word against nd-matrix-1's on its variant grid
//     (5 types x a4 {0, 1} x a8 {0x20000, 0x80000, 0x180000}), FNV fingerprints of the table of
//     all 430 selectable waves, within 1 ulp of the committed tables (nd-matrix-1's own bound);
//     partial_words, position_word and pitch_term on their grids;
// (c) the voice (FmVoice::select, set_note, render4) through the stage interface at 2F
//     (p0 = 2 dt, x = shape = 0.2): every category, six waves of both banks, four notes up to the
//     top key, lane 0; long runs of both lanes as fingerprints;
// (d) the rate: a carrier alone (x = 0) sounds at the note's pitch at 2F;
// (f) UNISON levels 1..3: both lanes on the level words, word for word against nd-matrix-1
//     (golden/synth_fm_unison_rust.h, tools/ndm1_synth_fm_unison_dump.rs), and process(unison);
// - on FV: eight lanes of different note and shape word for word against eight float stages, in
//   the default MXCSR and with denormals flushed, a lane restarted mid-run (startLane).
//
// Every check is calibrated on a known-bad input printed beside it. Then a bench of each type's
// stage on 8 lanes, as a share of one core for the 46-voice pool at 2F, and of the generator.

#include "golden/compare.h"
#include "golden/synth_fm_rust.h"
#include "golden/synth_fm_unison_rust.h"
#include "synth/fm.h"

#include <immintrin.h>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <vector>

namespace {

namespace sy = nordvst::synth;
namespace fm = nordvst::synth::fm;
namespace g = nordvst::golden::synth_fm;

using nordvst::fx::sharc::f;
using nordvst::fx::sharc::w;

int failures = 0;

void check(bool ok, const char* what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}

std::uint64_t fnv(const std::vector<std::uint32_t>& v) {
    std::uint64_t h = 0xCBF29CE484222325ull;
    for (std::uint32_t x : v)
        for (int b = 0; b < 4; ++b) h = (h ^ ((x >> (8 * b)) & 0xFF)) * 0x00000100000001B3ull;
    return h;
}

int ulps(std::uint32_t a, std::uint32_t b) { return int(a > b ? a - b : b - a); }

fm::Table csvTable(int ty) { return fm::Table::fromBits(g::kCsvTable + 361 * (ty - 49)); }

// ---- (a) the stage goldens ----

struct CaseRun {
    std::uint32_t out[8];
    std::uint32_t acc[16];
};

// One golden case on the float stages; `xScale` multiplies x, `p0Ulp` moves p0 up that many ulps.
CaseRun runCase(const std::uint32_t* c, float xScale = 1.0f, int p0Ulp = 0) {
    fm::Words s{};
    for (int i = 0; i < 4; ++i) s.ratio[i / 2][i % 2] = f(c[4 + i]);
    for (int i = 0; i < 12; ++i) s.arm[i] = f(c[13 + i]);
    for (int i = 0; i < 8; ++i) s.weights[i] = f(c[25 + i]);
    for (int i = 0; i < 2; ++i) s.gain[i] = f(c[33 + i]);
    fm::In<float> in{};
    for (int l = 0; l < 2; ++l) {
        in.p0[l] = f(c[2 + l] + std::uint32_t(p0Ulp));
        in.pos[l] = c[9 + l];
        in.x[l] = f(c[11 + l]) * xScale;
    }
    std::uint32_t acc[2][4][2];
    for (int i = 0; i < 16; ++i) acc[i / 8][(i / 2) % 4][i % 2] = c[35 + i];
    const fm::Table t = csvTable(int(c[1]));
    float buf[4][2];
    if (c[0] == 1)
        fm::stage1<false>(acc, s, in, t, buf);
    else
        fm::stage2<false>(acc, s, in, t, buf);
    CaseRun r{};
    for (int i = 0; i < 8; ++i) r.out[i] = w(buf[i / 2][i % 2]);
    for (int i = 0; i < 16; ++i) r.acc[i] = acc[i / 8][(i / 2) % 4][i % 2];
    return r;
}

void testCases() {
    std::printf("(a) Stage goldens (20 cases, both stages, five types)\n");
    int off = 0, accOff = 0, nudged = 0, scaleOne = 0;
    float worst = 0.0f, worstBad = 0.0f;
    for (int i = 0; i < g::kCases; ++i) {
        const std::uint32_t* c = g::kCase + i * g::kCaseWords;
        scaleOne += c[8] != 31;
        const CaseRun r = runCase(c);
        const CaseRun bad = runCase(c, 1.0f, 4);
        const CaseRun loud = runCase(c, 1.5f);
        for (int k = 0; k < 8; ++k) {
            off += r.out[k] != c[59 + k];
            nudged += bad.out[k] != c[59 + k];
            worst = std::fmax(worst, std::fabs(f(r.out[k]) - f(c[51 + k])));
            worstBad = std::fmax(worstBad, std::fabs(f(loud.out[k]) - f(c[51 + k])));
        }
        for (int k = 0; k < 16; ++k) accOff += r.acc[k] != c[67 + k];
    }
    std::printf("    %d of 160 output words and %d of 320 accumulators differ from nd-matrix-1's Rust;"
                " p0 four ulps up: %d words differ\n", off, accOff, nudged);
    check(scaleOne == 0, "every golden has the FIX scale 31 the port fixes");
    check(off == 0 && accOff == 0 && nudged > 0,
          "word-identical to nd-matrix-1's fm_stage1 / fm_stage2 (calibrated: p0 moved differs)");
    std::printf("    against the Python models: max |error| %.3g; x times 1.5: %.3g\n", double(worst), double(worstBad));
    check(worst < 1e-3f && worstBad >= 1e-3f,
          "within nd-matrix-1's 1e-3 of the Python models (calibrated: x moved exceeds it)");
}

// ---- (b) tables and pitch words ----

void testTables() {
    std::printf("(b) Band tables, partial words, pitch words\n");
    int gridOff = 0, gridBad = 0;
    for (int v = 0; v < 30; ++v) {
        const std::uint32_t* key = g::kGridKey + 3 * v;
        fm::Table t, bad;
        fm::tableFor(int(key[0]), key[1], key[2], t);
        fm::tableFor(key[0] == 53 ? 49 : int(key[0]) + 1, key[1], key[2], bad);
        for (int k = 0; k < 361; ++k) {
            gridOff += t.word(k) != g::kGrid[361 * v + k];
            gridBad += bad.word(k) != g::kGrid[361 * v + k];
        }
    }
    std::printf("    generator grid: %d of 10830 words differ; on the next type's words %d\n", gridOff, gridBad);
    check(gridOff == 0 && gridBad > 0,
          "the generator is word-identical to nd-matrix-1's fm_table_for (calibrated: another type differs)");

    int selOff = 0, selBad = 0, n = 0;
    for (int cat = 0; cat < 5; ++cat)
        for (int bank = 1; bank <= 2; ++bank)
            for (int wave = 0; wave < fm::kWaves[bank - 1]; ++wave, ++n) {
                std::uint32_t a4, a8;
                fm::partialWords(bank, wave, a4, a8);
                fm::Table t;
                fm::tableFor(49 + cat, a4, a8, t);
                std::vector<std::uint32_t> words(361);
                for (int k = 0; k < 361; ++k) words[std::size_t(k)] = t.word(k);
                selOff += fnv(words) != g::kSelectFnv[n];
                words[200] ^= 1;
                selBad += fnv(words) == g::kSelectFnv[n];
            }
    std::printf("    %d of %d selectable tables miss their fingerprint; with one low bit flipped %d match\n", selOff,
                n, selBad);
    check(n == 430 && selOff == 0 && selBad == 0,
          "the table of every FM-H / FM-I wave of every category matches (calibrated: one bit off misses)");

    int worst = 0, worstBad = 0;
    for (int ty = 49; ty <= 53; ++ty) {
        fm::Table t, bad;
        fm::tableFor(ty, 0, 0x80000, t);
        fm::tableFor(ty, 0, 0x80001, bad);
        const fm::Table c = csvTable(ty);
        for (int k = 0; k < 361; ++k) {
            worst = std::max(worst, ulps(t.word(k), c.word(k)));
            worstBad = std::max(worstBad, ulps(bad.word(k), c.word(k)));
        }
    }
    std::printf("    default words (a4 0, a8 0x80000) against the committed tables: %d ulp; a8 0x80001: %d ulp\n",
                worst, worstBad);
    check(worst <= 1 && worstBad > 1,
          "the generator is within 1 ulp of the five committed tables (calibrated: a8 one up exceeds it)");

    int partOff = 0;
    for (int bank = 1; bank <= 2; ++bank)
        for (int wave = 0; wave < 62; ++wave) {
            std::uint32_t a4 = 0xFFFFFFFFu, a8 = 0xFFFFFFFFu;
            if (!fm::partialWords(bank, wave, a4, a8)) a4 = a8 = 0xFFFFFFFFu;
            const std::uint32_t* want = g::kPartial + 2 * (62 * (bank - 1) + wave);
            partOff += a4 != want[0] || a8 != want[1];
        }
    std::uint32_t a4, a8;
    const bool rejects = !fm::partialWords(1, 25, a4, a8) && !fm::partialWords(2, 61, a4, a8) &&
                         !fm::partialWords(3, 0, a4, a8) && !fm::partialWords(1, -1, a4, a8);
    check(partOff == 0 && rejects, "partial_words of banks 1 and 2, waves 0..61, and the out-of-range ones");

    int posOff = 0, posBad = 0;
    for (std::size_t i = 0; i < std::size(g::kPosSemi); ++i) {
        posOff += fm::positionWord(f(g::kPosSemi[i])) != g::kPosWord[i];
        posBad += fm::positionWord(f(g::kPosSemi[i]) + 0.01f) != g::kPosWord[i];
    }
    int pitchOff = 0, pitchBad = 0;
    for (std::size_t i = 0; i < std::size(g::kPitchMidi); ++i) {
        pitchOff += w(fm::pitchTerm(f(g::kPitchMidi[i]))) != g::kPitchTerm[i];
        pitchBad += w(fm::pitchTerm(f(g::kPitchMidi[i])) * 2.0f) != g::kPitchTerm[i];
    }
    std::printf("    position_word %d of %zu differ (semi + 0.01: %d); pitch_term %d of %zu (2 x: %d)\n", posOff,
                std::size(g::kPosSemi), posBad, pitchOff, std::size(g::kPitchMidi), pitchBad);
    check(posOff == 0 && posBad > 0 && pitchOff == 0 && pitchBad > 0,
          "position_word and pitch_term word for word (calibrated: moved inputs differ)");
}

// ---- (c) the voice through the stage interface ----

// FmVoice: select, set_note, then `calls` calls of process at dt = p0 / 2, x = `x`; lane 0.
std::vector<std::uint32_t> voice(int bank, int cat, int wave, float note, int calls, float x = fm::kXDefault) {
    sy::FmStageT<float> s;
    s.select(bank, cat, wave);
    s.setNote(0, note);
    const float dt = fm::pitchTerm(note) * 0.5f;
    std::vector<std::uint32_t> out;
    for (int k = 0; k < calls; ++k) {
        float y[4];
        s.process(y, dt, x);
        for (float v : y) out.push_back(w(v));
    }
    return out;
}

void testVoice() {
    std::printf("(c) The voice at 2F: 5 categories x 6 waves x 4 notes, lane 0, and long runs\n");
    int off = 0, bad = 0, n = 0;
    for (int cat = 0; cat < 5; ++cat)
        for (std::uint32_t bw : g::kRunWave)
            for (int ni = 0; ni < 4; ++ni) {
                const int bank = int(bw >> 8), wave = int(bw & 0xFF);
                const std::uint32_t* want = g::kRun + std::size_t(n++) * 4 * g::kRunCalls;
                const float note = f(g::kRunNote[ni]);
                const auto got = voice(bank, cat, wave, note, g::kRunCalls);
                const auto nudged = voice(bank, cat, wave, note, g::kRunCalls, std::nextafter(fm::kXDefault, 1.0f));
                for (int k = 0; k < 4 * g::kRunCalls; ++k) {
                    off += got[std::size_t(k)] != want[k];
                    bad += nudged[std::size_t(k)] != want[k];
                }
            }
    std::printf("    %d of %d words differ; x one ulp up: %d differ\n", off, n * 4 * g::kRunCalls, bad);
    check(off == 0 && bad > 0, "FmVoice word for word through process (calibrated: x one ulp off differs)");

    int longOff = 0, longBad = 0, m = 0;
    for (int cat = 0; cat < 5; ++cat)
        for (const int bank : {1, 2}) {
            sy::FmStageT<float> s;
            s.select(bank, cat, bank == 1 ? 1 : 12);
            const fm::In<float> in{{fm::pitchTerm(60.0f), fm::pitchTerm(60.0f)},
                                   {fm::positionWord(0.0f), fm::positionWord(0.0f)},
                                   {fm::kXDefault, fm::kXDefault}};
            std::vector<std::uint32_t> words;
            for (int k = 0; k < g::kLongCalls; ++k) {
                float buf[4][2];
                s.render(buf, in, *s.words);
                for (auto& smp : buf) words.insert(words.end(), {w(smp[0]), w(smp[1])});
            }
            longOff += fnv(words) != g::kLongFnv[m];
            words.back() ^= 1;
            longBad += fnv(words) == g::kLongFnv[m];
            ++m;
        }
    std::printf("    long runs (2048 calls, both lanes): %d of 10 miss; one bit flipped: %d match\n", longOff, longBad);
    check(longOff == 0 && longBad == 0, "both lanes over 8192 samples match (calibrated: one bit off misses)");
}

// ---- (d) the rate ----

// Upward zero crossings a second of a carrier alone (x = 0: no modulation) at 2F; `dtScale`
// scales the stage's dt.
double carrierHz(int bank, int cat, int wave, float hz, float dtScale) {
    const double twoF = 2.0 * fm::kFsy;
    sy::FmStageT<float> s;
    s.select(bank, cat, wave);
    s.setNote(0, 69.0f);
    const float dt = float(hz / twoF) * dtScale;
    float prev = 0.0f;
    int crossings = 0;
    const int calls = int(twoF) / 4;
    for (int k = 0; k < calls; ++k) {
        float y[4];
        s.process(y, dt, 0.0f);
        for (float v : y) {
            crossings += prev < 0.0f && v >= 0.0f;
            prev = v;
        }
    }
    return crossings * twoF / (4.0 * calls);
}

void testRate() {
    std::printf("(d) Rate: a 440 Hz note, carrier alone (x = 0), at 2F\n");
    const double type49 = carrierHz(1, 0, 1, 440.0f, 1.0f);
    const double type52 = carrierHz(2, 3, 12, 440.0f, 1.0f);
    const double half = carrierHz(1, 0, 1, 440.0f, 0.5f);
    std::printf("    type 49: %.1f Hz, type 52: %.1f Hz; p0 = f / 2F instead (dt halved): %.1f Hz\n", type49, type52,
                half);
    check(std::fabs(type49 - 440.0) <= 2.0 && std::fabs(type52 - 440.0) <= 2.0 && std::fabs(half - 220.0) <= 2.0,
          "p0 = 2 dt plays the note's pitch at 2F (calibrated: p0 = dt plays an octave low)");
}

// ---- (e) lane 0 alone ----

// process (lane 0 alone, fm::xOnlyExact) against render's both-lane mix, lane 0, per type, from
// the bottom key to dt 0.3, where the carrier's fade is 0 and lane 0's terms are signed zeros
// (the case the proof is about). `bump` moves the full path's x one ulp (known-bad).
void testXOnly() {
    std::printf("(e) Lane 0 alone (process) against the full mix (render), every type\n");
    const float dts[5] = {fm::pitchTerm(21.0f) * 0.5f, fm::pitchTerm(60.0f) * 0.5f, fm::pitchTerm(108.0f) * 0.5f,
                          0.12f, 0.3f};
    int off = 0, bad = 0, zeros = 0, total = 0;
    for (int cat = 0; cat < 5; ++cat)
        for (const float dt : dts)
            for (const bool bump : {false, true}) {
                sy::FmStageT<float> fast, full;
                fast.select(2, cat, 30);
                full.select(2, cat, 30);
                fast.setNote(0, 72.0f);
                const float x = bump ? std::nextafter(0.6f, 1.0f) : 0.6f;
                const fm::In<float> in{{2.0f * dt, 2.0f * dt}, {fm::positionWord(12.0f), fm::positionWord(12.0f)}, {x, x}};
                for (int k = 0; k < 256; ++k) {
                    float y[4], buf[4][2];
                    fast.process(y, dt, 0.6f);
                    full.render(buf, in, *full.words);
                    for (int n = 0; n < 4; ++n) {
                        (bump ? bad : off) += w(y[n]) != w(buf[n][0]);
                        if (!bump) zeros += y[n] == 0.0f, ++total;
                    }
                }
            }
    std::printf("    %d of %d words differ (%d of them zero words); full path with x one ulp up: %d differ\n", off, total,
                zeros, bad);
    check(off == 0 && zeros > 0 && bad > 0,
          "lane 0 alone is the full mix's lane 0 word for word, zeros included (calibrated: x one ulp off differs)");
}

// ---- lanes ----

constexpr int kCalls = 256, kRestart = 100;
const float kLaneNote[8] = {21.0f, 36.0f, 48.5f, 60.0f, 67.0f, 84.0f, 96.0f, 108.0f};
const float kLaneShape[8] = {0.0f, 0.1f, 0.2f, 0.35f, 0.5f, 0.7f, 0.9f, 1.0f};

void testLanesOnce(int bank, int cat, int wave) {
    std::vector<float> lanes(std::size_t(kCalls) * 4 * 8);
    sy::FmStageT<sy::FV> s;
    s.select(bank, cat, wave);
    for (int l = 0; l < 8; ++l) s.setNote(l, kLaneNote[l]);
    const sy::FV dt = sy::FV::from([](int l) { return fm::pitchTerm(kLaneNote[l]) * 0.5f; });
    const sy::FV x = sy::FV::load(kLaneShape);
    for (int k = 0; k < kCalls; ++k) {
        if (k == kRestart) {
            s.startLane(3);
            s.setNote(3, kLaneNote[3]);
        }
        sy::FV y[4];
        s.process(y, dt, x);
        for (int n = 0; n < 4; ++n) y[n].store(lanes.data() + (4 * k + n) * 8);
    }
    int off = 0, nudged = 0;
    for (int l = 0; l < 8; ++l)
        for (const bool bad : {false, true}) {
            const float d = fm::pitchTerm(kLaneNote[l]) * 0.5f;
            const float dt1 = bad ? std::nextafter(d, 1.0f) : d;
            std::vector<std::uint32_t> one;
            const auto play = [&](int calls) {
                sy::FmStageT<float> s1;
                s1.select(bank, cat, wave);
                s1.setNote(0, kLaneNote[l]);
                for (int k = 0; k < calls; ++k) {
                    float y[4];
                    s1.process(y, dt1, kLaneShape[l]);
                    for (float v : y) one.push_back(w(v));
                }
            };
            if (l == 3) {
                play(kRestart);
                play(kCalls - kRestart);
            } else {
                play(kCalls);
            }
            for (int n = 0; n < 4 * kCalls; ++n) (bad ? nudged : off) += w(lanes[std::size_t(n) * 8 + l]) != one[std::size_t(n)];
        }
    std::printf("    bank %d category %d wave %d: %d of %d words off; one-ulp-off pitches %d\n", bank, cat, wave, off,
                8 * 4 * kCalls, nudged);
    check(off == 0 && nudged > 0,
          "lanes are the float stages word for word, lane 3 restarted (calibrated: one ulp off differs)");
}

void testLanes() {
    const unsigned csr = _mm_getcsr();
    for (const bool ftz : {false, true}) {
        if (ftz) golden::flushDenormals();
        std::printf("Lanes (eight voices of different note and shape), %s\n",
                    ftz ? "denormals flushed (FTZ / DAZ)" : "default mode");
        testLanesOnce(1, 0, 1);   // type 49, stage 1
        testLanesOnce(2, 4, 60);  // type 53, stage 1
        testLanesOnce(1, 2, 24);  // type 51, stage 2
        testLanesOnce(2, 3, 0);   // type 52, stage 2
    }
    _mm_setcsr(csr);
}

// ---- bench ----

void bench() {
    const unsigned csr = _mm_getcsr();
    golden::flushDenormals();
    std::printf("Bench: each FM type alone, 46 voices at 2F (6 registers), x = 0.5\n");
    constexpr int kBenchCalls = 100000;
    const double callsPerSecond = 6.0 * 2.0 * fm::kFsy / 4.0;
    for (int cat = 0; cat < 5; ++cat) {
        sy::FmStageT<sy::FV> s;
        s.select(1, cat, 1);
        for (int l = 0; l < 8; ++l) s.setNote(l, 33.0f + 10.0f * float(l));
        const sy::FV dt = sy::FV::from([](int l) { return fm::pitchTerm(33.0f + 10.0f * float(l)) * 0.5f; });
        sy::FV acc;
        const auto t0 = std::chrono::steady_clock::now();
        for (int k = 0; k < kBenchCalls; ++k) {
            sy::FV y[4];
            s.process(y, dt, sy::FV(0.5f));
            acc = acc + y[0] + y[1] + y[2] + y[3];
        }
        const double ns =
            std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / kBenchCalls;
        std::printf("    type %d (stage %d): %.1f ns a call of 8 lanes, %.2f %% of one core (sink %g)\n", 49 + cat,
                    cat == 0 || cat == 4 ? 1 : 2, ns, 100.0 * ns * 1e-9 * callsPerSecond, double(acc.lane(0)));
    }
    constexpr int kBuilds = 2000;
    fm::Table t;
    float sink = 0.0f;
    const auto t0 = std::chrono::steady_clock::now();
    for (int k = 0; k < kBuilds; ++k) {
        fm::tableFor(49 + k % 5, 1, std::uint32_t(k % 61) << 16, t);
        sink += t.w[fm::kPad + 200];
    }
    const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / kBuilds;
    std::printf("    the generator (select): %.1f us a table (sink %g)\n", us, double(sink));
    _mm_setcsr(csr);
}

// (f) UNISON levels 1..3 (analog-port ticket 12): both lanes of the stage on the level's words, word
// for word against nd-matrix-1's fm_stage1 / fm_stage2 on them (golden/synth_fm_unison_rust.h,
// tools/ndm1_synth_fm_unison_dump.rs), every category, three waves, two notes; and process(unison)
// lane 0 against that golden's lane 0. Calibrated: level 0's words differ.
void testUnison() {
    namespace u = nordvst::golden::synth_fm_unison;
    std::printf("(f) UNISON 1..3: 5 categories x 3 waves x 2 notes, both lanes, and process lane 0\n");
    int off = 0, offProcess = 0, offProcessY = 0, level0 = 0, n = 0;
    for (int cat = 0; cat < 5; ++cat)
        for (int level = 1; level < sy::kUnisonLevels; ++level)
            for (std::uint32_t bw : u::kRunWave)
                for (std::uint32_t nb : u::kRunNote) {
                    const int bank = int(bw >> 8), wave = int(bw & 0xFF);
                    const float note = f(nb);
                    const std::uint32_t* want = u::kRun + std::size_t(n++) * 8 * u::kRunCalls;
                    const fm::Words& words = fm::kLevelWords[std::size_t(cat)][std::size_t(level - 1)];
                    sy::FmStageT<float> both, zero, one, stereo;
                    for (auto* s : {&both, &zero, &one, &stereo}) {
                        s->select(bank, cat, wave, s == &one || s == &stereo ? level : 0);
                        s->setNote(0, note);
                    }
                    const float p0 = fm::pitchTerm(note);
                    const std::uint32_t pos = fm::positionWord(note - 60.0f);
                    const fm::In<float> in{{p0, p0}, {pos, pos}, {fm::kXDefault, fm::kXDefault}};
                    for (int c = 0; c < u::kRunCalls; ++c) {
                        float buf[4][2], buf0[4][2], y[4], lx[4], ly[4];
                        both.render(buf, in, words);
                        zero.render(buf0, in, *zero.words);
                        one.process(y, 0.5f * p0, fm::kXDefault);
                        stereo.process(lx, 0.5f * p0, fm::kXDefault, ly);   // lane 1 too (ticket 17)
                        for (int k = 0; k < 4; ++k) {
                            const std::uint32_t* wk = want + (4 * c + k) * 2;
                            off += (w(buf[k][0]) != wk[0]) + (w(buf[k][1]) != wk[1]);
                            offProcess += w(y[k]) != wk[0];
                            offProcessY += (w(lx[k]) != wk[0]) + (w(ly[k]) != wk[1]);
                            level0 += w(buf0[k][0]) != wk[0];
                        }
                    }
                }
    std::printf("    %d of %d words differ, process lane 0 %d of %d, both lanes %d of %d; level 0's words %d differ\n",
                off, n * 8 * u::kRunCalls, offProcess, n * 4 * u::kRunCalls, offProcessY, n * 8 * u::kRunCalls, level0);
    check(off == 0 && offProcess == 0 && offProcessY == 0, "UNISON levels word for word against nd-matrix-1, both lanes");
    check(level0 > 0, "calibrated: level 0's words differ");

    // process at UNISON 1 mixes pass 0 alone (fm::onePassExact) and advances pass 1's
    // accumulators: switched to level 2 mid-note, lane 0 is the full stage's (both passes
    // rendered at level 1). Calibrated: pass 1's accumulators left standing at the switch differ.
    int switched = 0, standing = 0, m = 0;
    for (int cat = 0; cat < 5; ++cat) {
        const std::uint32_t bw = u::kRunWave[0];
        const int bank = int(bw >> 8), wave = int(bw & 0xFF);
        const float note = f(u::kRunNote[0]);
        sy::FmStageT<float> one, full, still;
        for (auto* s : {&one, &full, &still}) {
            s->select(bank, cat, wave, 1);
            s->setNote(0, note);
        }
        const float p0 = fm::pitchTerm(note);
        const std::uint32_t pos = fm::positionWord(note - 60.0f);
        const fm::In<float> in{{p0, p0}, {pos, pos}, {fm::kXDefault, fm::kXDefault}};
        for (int c = 0; c < 2 * u::kRunCalls; ++c) {
            const int level = c < u::kRunCalls ? 1 : 2;
            if (c == u::kRunCalls) {
                one.select(bank, cat, wave, 2);
                for (auto& slot : still.acc[1])   // pass 1 as it stood at the first call
                    for (std::uint32_t& a : slot) a = 0u;
            }
            const fm::Words& words = fm::kLevelWords[std::size_t(cat)][std::size_t(level - 1)];
            float buf[4][2], bufStill[4][2], y[4];
            full.render(buf, in, words);
            still.render(bufStill, in, words);
            one.process(y, 0.5f * p0, fm::kXDefault);
            if (level == 2)
                for (int k = 0; k < 4; ++k) {
                    switched += w(y[k]) != w(buf[k][0]);
                    standing += w(bufStill[k][0]) != w(buf[k][0]);
                    ++m;
                }
        }
    }
    std::printf("    UNISON 1 -> 2 mid-note: %d of %d words differ from the full stage; pass 1 left standing %d\n",
                switched, m, standing);
    check(switched == 0 && standing > 0,
          "UNISON 1's one-pass form keeps pass 1's accumulators (calibrated: left standing differs)");
}

}  // namespace

int main() {
    testCases();
    testTables();
    testVoice();
    testRate();
    testXOnly();
    testLanes();
    testUnison();
    bench();
    std::printf("%s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
