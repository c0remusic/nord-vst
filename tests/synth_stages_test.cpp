// The ANALOG strip stages of source/synth/ against nd-matrix-1:
//
// - word for word against nd-matrix-1's own Rust output (golden/synth_stages_rust.h, dumped by
//   tools/ndm1_synth_stages_dump.rs), for every stage;
// - at nd-matrix-1's own tolerance against the goldens it holds itself to: the Python model
//   grid of SUB OSC 0 (3e-5), the Python model rows of LP24 (2e-5), the oracle slew of the gain
//   de-zipper (2e-6); and word for word against the ADR oracle words (golden/synth_stages_golden.h);
// - against the Stage 4's own ARM and voice core, run: the attack and the velocity, the attack a sample gives
//   its soft notes, where DECAY ends (golden/synth_attack_oracle.h, synth_sample_attack_oracle.h, synth_decay_oracle.h).
//
// Every check is calibrated: rerun on a known-bad input (one word nudged by an ulp, nd-matrix-1's
// render increment, a stale table entry, a rescaled pole), it must fail.

#include "golden/synth_attack_oracle.h"
#include "golden/synth_decay_oracle.h"
#include "golden/synth_sample_attack_oracle.h"
#include "golden/synth_stages_golden.h"
#include "golden/synth_stages_rust.h"
#include "nsmp/map.hpp"
#include "synth/adr.h"
#include "synth/adr_lanes.h"
#include "synth/gain_dezip.h"
#include "synth/lp24.h"
#include "synth/shapes.h"
#include "synth/w2_env.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

namespace {

namespace sy = nordvst::synth;
namespace g = nordvst::golden::synth_stages;
namespace o = nordvst::golden::synth_adr_oracle;
namespace at = golden::attack;
namespace d = golden::decay;
namespace sa = golden::sample_attack;

int failures = 0;

void check(bool ok, const char* what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}

using nordvst::fx::sharc::f;
using nordvst::fx::sharc::w;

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

// The dump's seeded LCG.
float noise(std::uint32_t& s) {
    s = s * 1664525u + 1013904223u;
    return float(s >> 8) / 16777216.0f - 0.5f;
}

// --- SUB OSC 0 -------------------------------------------------------------------------------

// The golden grid, i_sy = dt as nd-matrix-1's own test passes it; `iSyScale` 2 is the render's f / F.
std::vector<std::uint32_t> subGrid(float iSyScale = 1.0f) {
    std::vector<std::uint32_t> out;
    for (int i = 0; i < 160; ++i) {
        const float dt = f(g::kSubGridDt[i]);
        out.push_back(w(sy::subCore(f(g::kSubGridPhase[i]), dt, iSyScale * dt, f(g::kSubGridShape[i]))));
    }
    return out;
}

// The running stage, 4 samples a call; `nudge` moves one row's shape word by an ulp.
std::vector<std::uint32_t> subRun(bool nudge = false) {
    std::vector<std::uint32_t> out;
    for (int r = 0; r < g::kSubRows; ++r) {
        sy::SubOsc0 osc;
        float s5 = f(g::kSubShape[r]);
        if (nudge && r == 1) s5 = std::nextafter(s5, 1.0f);
        for (int c = 0; c < g::kSubSamples / 4; ++c) {
            float y[4];
            osc.process(y, f(g::kSubDt[r]), s5);
            for (float v : y) out.push_back(w(v));
        }
    }
    return out;
}

void testSub() {
    std::printf("SUB OSC 0 (0x12179A)\n");
    const auto grid = subGrid();
    std::printf("    grid: %d of 160 words differ from nd-matrix-1, worst %.3g against its Python model\n",
                differing(grid, g::kSubGridRust), worst(grid, g::kSubGridPython));
    check(differing(grid, g::kSubGridRust) == 0, "grid word-identical to nd-matrix-1's sub_core");
    check(worst(grid, g::kSubGridPython) < 3e-5, "grid within 3e-5 of the Python model (nd-matrix-1's tolerance)");
    const auto bad = subGrid(2.0f);
    check(differing(bad, g::kSubGridRust) > 0 && worst(bad, g::kSubGridPython) >= 3e-5,
          "calibrated: i_sy = 2 dt (the render's f / F at 2F) fails both");
    const auto run = subRun();
    check(differing(run, g::kSubOut) == 0, "running stage at 2F word-identical (4 rows x 256 samples)");
    check(differing(subRun(true), g::kSubOut) > 0, "calibrated: a shape word nudged by one ulp differs");
}

// --- LP24 ------------------------------------------------------------------------------------

// nd-matrix-1's golden rows: position word, R word, its 48-sample input. `bad` 1 moves row 0's
// R word by one ulp (an input sample nudged so is lost in the rounding of cin x), 2 by 2 %.
std::vector<std::uint32_t> lpGold(int bad = 0) {
    std::vector<std::uint32_t> out;
    for (int r = 0; r < g::kLpGoldRows; ++r) {
        float rr = f(g::kLpGoldR[r]);
        if (bad == 1 && r == 0) rr = std::nextafter(rr, 2.0f);
        if (bad == 2 && r == 0) rr *= 1.02f;
        const auto co = sy::Lp24Coefs::make(rr, sy::TablePos::fromWord(g::kLpGoldW28[r]));
        sy::Lp24 flt;
        for (int c = 0; c < 12; ++c) {
            float x[4];
            for (int i = 0; i < 4; ++i) x[i] = f(g::kLpGoldInput[4 * c + i]);
            flt.process(x, co);
            for (float v : x) out.push_back(w(v));
        }
    }
    return out;
}

// The opt-in laws: cutoff index (a negative one sweeps 30 + call / 2) and panel resonance.
// `nudge` moves row 2's R by one ulp in every call.
struct LpRun {
    std::vector<std::uint32_t> r, coefs, out;
};

LpRun lpLaws(bool nudge = false) {
    LpRun run;
    std::uint32_t s = g::kSeed;
    std::vector<float> xs(4 * g::kLpCalls);
    for (float& x : xs) x = noise(s);
    for (int row = 0; row < g::kLpRows; ++row) {
        const float knob = f(g::kLpIndex[row]);
        const auto pos = sy::TablePos::fromValue(sy::resonancePosition(f(g::kLpRes[row])));
        sy::Lp24 flt;
        for (int c = 0; c < g::kLpCalls; ++c) {
            const float r = sy::cutoffR(knob < 0.0f ? 30.0f + 0.5f * float(c) : knob);
            const float rr = nudge && row == 2 ? std::nextafter(r, 2.0f) : r;
            const auto co = sy::Lp24Coefs::make(rr, pos);
            run.r.push_back(w(rr));
            run.coefs.insert(run.coefs.end(), {w(co.cin), w(co.g), w(co.k)});
            float x[4] = {xs[4 * c], xs[4 * c + 1], xs[4 * c + 2], xs[4 * c + 3]};
            flt.process(x, co);
            for (float v : x) run.out.push_back(w(v));
        }
    }
    return run;
}

void testLp24() {
    std::printf("LP24 (0x12566E)\n");
    const auto gold = lpGold();
    std::printf("    golden rows: %d of 144 words differ from nd-matrix-1, worst %.3g against its Python model\n",
                differing(gold, g::kLpGoldRust), worst(gold, g::kLpGoldPython));
    check(differing(gold, g::kLpGoldRust) == 0, "golden rows word-identical to nd-matrix-1's FwFilter");
    check(worst(gold, g::kLpGoldPython) < 2e-5, "golden rows within 2e-5 of the Python model (nd-matrix-1's tolerance)");
    check(differing(lpGold(1), g::kLpGoldRust) > 0, "calibrated: an R word nudged by one ulp differs");
    check(worst(lpGold(2), g::kLpGoldPython) >= 2e-5, "calibrated: an R word 2 % off fails the tolerance");
    const auto run = lpLaws();
    check(differing(run.r, g::kLpR) == 0, "cutoff law R word-identical (7 rows x 128 calls)");
    check(differing(run.coefs, g::kLpCoefs) == 0, "prologue cin, g, k word-identical");
    check(differing(run.out, g::kLpOut) == 0, "stage output word-identical (7 rows x 512 samples)");
    const auto bad = lpLaws(true);
    check(differing(bad.r, g::kLpR) > 0 && differing(bad.coefs, g::kLpCoefs) > 0 &&
              differing(bad.out, g::kLpOut) > 0,
          "calibrated: an R nudged by one ulp differs in R, prologue and output");
    // A wrong table: interpolating the damping table one index off moves the prologue.
    const auto pos = sy::TablePos::fromValue(sy::resonancePosition(f(g::kLpRes[2])));
    const auto off = sy::Lp24Coefs::make(f(g::kLpR[2 * g::kLpCalls]), {pos.idx + 1, pos.fr});
    check(w(off.k) != g::kLpCoefs[3 * 2 * g::kLpCalls + 2], "calibrated: the table read one index off differs");
}

// --- Amp ADR ---------------------------------------------------------------------------------

std::vector<std::uint32_t> adrOracle(const float* first, const float* second, int nFirst, int passes) {
    const sy::AdrRecord decay{o::kDecay[0], o::kDecay[1], o::kDecay[2]};
    sy::AdrRecord rec{first[0], first[1], first[2]};
    float y = 0.0f;
    std::vector<std::uint32_t> out;
    for (int p = 0; p < passes; ++p) {
        if (p == nFirst) rec = {second[0], second[1], second[2]};
        sy::AdrAction act;
        y = sy::adrStep(y, rec, act);
        out.push_back(w(y));
        if (act == sy::AdrAction::Link) rec = decay;
    }
    return out;
}

// From the fast record's start word until its negative threshold restarts (at most 4 passes).
std::vector<std::uint32_t> adrFast(const float* rec) {
    std::vector<std::uint32_t> out;
    float y = f(o::kFastStart);
    for (int p = 0; p < 4; ++p) {
        sy::AdrAction act;
        y = sy::adrStep(y, {rec[0], rec[1], rec[2]}, act);
        out.push_back(w(y));
        if (act == sy::AdrAction::Restart) break;
    }
    return out;
}

// nd-matrix-1's attack b at the key byte `g`, index w g / 128: the core's while its velocity table is at 0,
// before the ARM writes it (adr.h).
float attackTableAtZero(int knob, int g) { return sy::adr_tables::kAttackB[sy::attackIndex(knob, 0, g) + 64]; }

// No row gets to where its decay ends (adr.h), so nd-matrix-1's stop at 0.5 is not in these words; its
// attack index is.
// `bad` 1 takes the key byte of row 0 one lower (127 to 126: index -64 to -63), 2 reads its decay
// coefficient one index off in the table.
std::vector<std::uint32_t> adrRun(int bad = 0) {
    std::vector<std::uint32_t> out;
    for (int r = 0; r < g::kAdrRows; ++r) {
        const std::uint32_t* k = g::kAdrKnobs + 5 * r;
        sy::AmpAdr env;
        env.noteOn(int(k[0]), int(k[1]), int(k[2]));
        env.rec[0].b = attackTableAtZero(int(k[0]), int(k[3]) - (bad == 1 && r == 0 ? 1 : 0));
        if (bad == 2 && r == 0) env.rec[1].a = sy::decayCoeff(sy::rateIndexForKnob(int(k[1])) + 1);
        for (int p = 0; p < g::kAdrPasses; ++p) out.push_back(w(env.pass(p < int(k[4]))));
    }
    return out;
}

void testAdr() {
    std::printf("Amp ADR (pc 0x1274EB..0x127AFF, settled tables, oracle law)\n");
    const auto a = adrOracle(o::kAttack, o::kAttack, 100, 15);
    const auto b = adrOracle(o::kAttack, o::kRelease, 7, 15);
    check(differing(a, o::kAttackDecay) == 0, "attack, link, decay to sustain: the oracle words");
    check(differing(std::vector<std::uint32_t>(b.begin() + 7, b.end()), o::kReleaseFrom7) == 0,
          "release from attack pass 7: the oracle words");
    const auto d = adrFast(o::kFast);
    check(d.size() == 4 && differing(d, o::kFastFade) == 0, "negative threshold restarts: the oracle words");
    const float nudged[3] = {1.0f, std::nextafter(0.1f, 1.0f), 0.0f};
    check(differing(adrOracle(nudged, nudged, 100, 15), o::kAttackDecay) > 0,
          "calibrated: an attack b nudged by one ulp differs from the oracle");
    const float release[3] = {std::nextafter(o::kRelease[0], 1.0f), 0.0f, 0.0f};
    const auto rb = adrOracle(o::kAttack, release, 7, 15);
    check(differing(std::vector<std::uint32_t>(rb.begin() + 7, rb.end()), o::kReleaseFrom7) > 0,
          "calibrated: a release a nudged by one ulp differs from the oracle");
    const float fast[3] = {o::kFast[0], std::nextafter(o::kFast[1], 0.0f), o::kFast[2]};
    check(differing(adrFast(fast), o::kFastFade) > 0, "calibrated: a fast b nudged by one ulp differs");
    const auto run = adrRun();
    check(differing(run, g::kAdrLevel) == 0, "amp chain from knobs word-identical (4 rows x 4000 passes)");
    check(differing(adrRun(1), g::kAdrLevel) > 0, "calibrated: a key byte one lower differs");
    check(differing(adrRun(2), g::kAdrLevel) > 0, "calibrated: the decay table read one index off differs");
}

// --- The attack against velocity ----------------------------------------------------------------

// The cells of a golden grid the amp's first level is not on, to the 6 digits of adr_tables.h. `scaled`
// takes nd-matrix-1's attack index, which the velocity scales.
int attacksOff(const std::uint32_t (&grid)[at::kAttacks][at::kVelocities], bool scaled) {
    int off = 0;
    for (int a = 0; a < at::kAttacks; ++a)
        for (int v = 0; v < at::kVelocities; ++v) {
            sy::AmpAdr env;
            env.noteOn(at::kAttack[a], 64, 64);
            if (scaled) env.rec[0].b = attackTableAtZero(at::kAttack[a], sy::keyByteOf(at::kVelocity[v]));
            off += std::fabs(env.pass(true) / f(grid[a][v]) - 1.0f) > 1e-6f;
        }
    return off;
}

void testAttackVelocity() {
    std::printf("ATTACK against velocity (the ARM's words run on PNO core 2, tests/golden/synth_attack_oracle.h)\n");
    const int scaled = attacksOff(at::kFirst, true);
    check(attacksOff(at::kFirst, false) == 0, "the amp's attack is its knob's at every velocity, as the core's");
    check(attacksOff(at::kTableAtZero, true) == 0, "nd-matrix-1's scaled attack is the core's before the ARM writes its table");
    std::printf("    nd-matrix-1's law: %d of %d first levels off\n", scaled, at::kAttacks * at::kVelocities);
    check(scaled > 0, "calibrated: the attack scaled by velocity differs from the core's");
}

// --- The attack a sample gives its soft notes ---------------------------------------------------

// What a `.nsmp4` whose `sty` has these bytes 82, 83, 84 and 88 gives a note of `key` from key 60.
int softAttackOf(int low, int mid, int high, int on, int key) {
    std::vector<std::uint8_t> sty(92);
    sty[82] = std::uint8_t(low), sty[83] = std::uint8_t(mid), sty[84] = std::uint8_t(high), sty[88] = std::uint8_t(on);
    const auto own = nordvst::nsmp::parseSty(sty, 17);
    return own ? own->softAttack.index(60 + key) : 0;
}

// The kept levels of the oracle's notes the amp is not on, and the attacks that do not end on its pass. `key`
// is added to the note's, `keyByte` (over -1) stands for the oracle's: 127 is the knob's own attack.
int sampleAttacksOff(int key = 0, int keyByte = -1) {
    int off = 0;
    for (const sa::Note& n : sa::kNote) {
        sy::AmpAdr env;
        const int soft = softAttackOf(n.low, n.mid, n.high, n.on, n.key + key), byte = keyByte < 0 ? n.keyByte : keyByte;
        env.noteOn(n.attack, n.decay, 64, soft, byte);
        // the core's word of the same entry: adr_tables.h holds it to 6 digits
        const float b = f(sy::w2::kAttackBits[sy::attackIndex(n.attack, soft, byte) + 64]);
        off += std::fabs(env.rec[0].b / b - 1.0f) > 5e-6f;
        env.rec[0].b = b;
        for (int p = 0, kept = 0; kept < sa::kKept; ++p) {
            const bool attack = env.phase == 0;
            const float y = env.pass(true);
            off += (attack && env.phase != 0) != (p == n.end);
            if (p != n.pass[kept]) continue;
            off += w(y) != n.level[kept++];
        }
    }
    return off;
}

void testSampleAttack() {
    std::printf("A sample's attack (the ARM's table and PNO core 2, tests/golden/synth_sample_attack_oracle.h)\n");
    int off = 0, above = 0;
    for (const sa::Table& t : sa::kTable)
        for (int i = 0; i < sa::kEntries; ++i) {
            off += softAttackOf(t.low, t.mid, t.high, t.on, i - 64) != t.index[i];
            above += softAttackOf(t.low, t.mid, t.high, t.on, i - 63) != t.index[i];
        }
    std::printf("    %d entries of the ARM's table off; read a key up %d\n", off, above);
    check(off == 0, "a sample's softest attack by the key is the ARM's table, every entry");
    check(above > 0, "calibrated: the table read a key up differs");
    check(std::all_of(std::begin(sa::kNote), std::end(sa::kNote), [](const sa::Note& n) { return n.keyByte == sy::keyByteOf(n.velocity); }),
          "the ARM's key bytes are keyByteOf's in SAMPLES too");
    const int levels = sampleAttacksOff(), plain = sampleAttacksOff(0, 127), soft = sampleAttacksOff(0, 0), octave = sampleAttacksOff(12);
    std::printf("    %d levels or ends of %d notes off; without the sample's attack %d, at key byte 0 %d, an octave up %d\n",
                levels, sa::kNotes, plain, soft, octave);
    check(levels == 0, "the amp over the whole attack is the core's words, at velocities 40, 80 and 127");
    check(plain > 0 && soft > 0 && octave > 0,
          "calibrated: without it, at another key byte, or at another key, it differs");
}

// --- Where DECAY ends ---------------------------------------------------------------------------

// An oracle case's envelope `e` (0 amp, 1 filter, 2 oscillator) at its note-on, from its knobs. The
// attack's b is w2_env.h's word for the same table, as the core
// has it: adr_tables.h holds it to 6 digits, an ulp off at these knobs.
sy::AmpAdr decayEnv(int c, int e) {
    sy::AmpAdr env;
    env.noteOn(d::kAttack[e], d::kDecay[c][e], d::kRelease[e]);
    env.rec[0].b = f(sy::w2::kAttackBits[d::kAttack[e]]);
    return env;
}

struct DecayRun {
    int off = 0, lanesOff = 0;   // words kept that are not the core's: the scalar chain's, the lanes'
    int rises = 0;               // passes that rise after the attack
};

// Every case, the three envelopes: the levels the Stage 4's voice core ran on its own ARM's words, the
// key held 24 000 passes (1.1 s), then up. `end` a threshold in place of the decay record's own.
DecayRun decayRun(const float* end = nullptr) {
    constexpr int kEnvs = 3 * d::kCases, kWidth = sy::AdrLanes::kWidth;
    DecayRun out;
    sy::AdrLanes lanes[2];
    sy::AmpAdr scalar[kEnvs];
    for (int i = 0; i < kEnvs; ++i) {
        scalar[i] = decayEnv(i / 3, i % 3);
        if (end) scalar[i].rec[1].thr = *end;
        lanes[i / kWidth].start(i % kWidth, scalar[i].rec);
    }
    int kept = 0;
    for (int p = 0; p <= d::kPass[d::kKept - 1]; ++p) {
        bool gate[kWidth];
        std::fill(std::begin(gate), std::end(gate), p < d::kHold);
        const sy::FV level[2] = {lanes[0].pass(gate), lanes[1].pass(gate)};
        const bool keep = p == d::kPass[kept];
        for (int i = 0; i < kEnvs; ++i) {
            sy::AmpAdr& s = scalar[i];
            const float before = s.y;
            const bool attack = s.phase == 0;
            const float y = s.pass(gate[0]);
            out.rises += !attack && y > before;
            if (!keep) continue;
            out.off += w(y) != d::kLevel[i / 3][i % 3][kept];
            out.lanesOff += w(level[i / kWidth].lane(i % kWidth)) != d::kLevel[i / 3][i % 3][kept];
        }
        kept += keep;
    }
    return out;
}

void testDecayEnd() {
    std::printf("Where DECAY ends (the ARM's words run on PNO core 2, tests/golden/synth_decay_oracle.h)\n");
    const DecayRun run = decayRun();
    std::printf("    %d words: %d off, %d off in lanes, %d rises\n", 3 * d::kCases * d::kKept, run.off, run.lanesOff, run.rises);
    check(run.off == 0 && run.lanesOff == 0,
          "amp, filter and oscillator levels are the core's words, scalar and lanes");
    check(run.rises == 0, "a level past its attack never rises before a new key");
    check(w(sy::kHoldEnd) == d::kHoldEnd && w(sy::kDecayEnd) == d::kEnd,
          "DECAY 127 holds at the core's 0.9999945, a shorter one falls to its 5.5e-6");
    const float half = 0.5f;
    const DecayRun bad = decayRun(&half);
    check(bad.off > 0 && bad.lanesOff > 0,
          "calibrated: the image's own threshold, 0.5, before the ARM writes its word, differs");
}

// --- Gain de-zipper --------------------------------------------------------------------------

// `frames` frames toward each target from `state`; a pole other than the stage's is run by hand.
std::vector<std::uint32_t> gainRun(float pole, float state, const float* targets, int nTargets, int frames) {
    sy::GainDezip dz;
    dz.state = state;
    std::vector<std::uint32_t> out;
    for (int t = 0; t < nTargets; ++t)
        for (int n = 0; n < frames; ++n) {
            if (pole == sy::kGainPole)
                dz.process(targets[t]);
            else
                dz.state = nordvst::fx::sharc::smooth(dz.state, targets[t], pole);
            out.push_back(w(dz.state));
        }
    return out;
}

// The oracle scenario: state 1 toward 0.5 for 80 frames.
std::vector<std::uint32_t> gainSlew(float pole) {
    const float half = 0.5f;
    return gainRun(pole, 1.0f, &half, 1, 80);
}

std::vector<std::uint32_t> gainTargets(float pole) {
    float targets[4];
    for (int t = 0; t < 4; ++t) targets[t] = f(g::kGainTargets[t]);
    return gainRun(pole, 0.0f, targets, 4, g::kGainFrames);
}

void testGain() {
    std::printf("Gain de-zipper (SY1SY2 0.979 pole, at F)\n");
    const auto slew = gainSlew(sy::kGainPole);
    std::printf("    oracle slew: worst %.3g over 80 frames\n", worst(slew, g::kGainSlewOracle));
    check(differing(slew, g::kGainSlewRust) == 0, "oracle slew word-identical to nd-matrix-1's smoother");
    check(worst(slew, g::kGainSlewOracle) < 2e-6, "within 2e-6 of the oracle slew (nd-matrix-1's tolerance)");
    const float rescaled = std::sqrt(sy::kGainPole);  // nd-matrix-1's gain_pole_for(2F)
    check(worst(gainSlew(rescaled), g::kGainSlewOracle) >= 2e-6 && differing(gainSlew(rescaled), g::kGainSlewRust) > 0,
          "calibrated: the pole rescaled to 2F fails both");
    check(differing(gainTargets(sy::kGainPole), g::kGainOut) == 0, "target sequence word-identical (4 x 200 frames)");
    check(differing(gainTargets(std::nextafter(sy::kGainPole, 1.0f)), g::kGainOut) > 0,
          "calibrated: a pole one ulp off differs");
    check(w(sy::kGainPole) == 0x3F7A9FBEu, "pole word 0x3F7A9FBE, the image's b[10]");
}

}  // namespace

int main() {
    testSub();
    testLp24();
    testAdr();
    testAttackVelocity();
    testSampleAttack();
    testDecayEnd();
    testGain();
    std::printf("%s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
