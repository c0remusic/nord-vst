// COMP: the gain computer against nd-matrix-1's golden vector, the unit
// against nd-matrix-1's own stage, and the unit's properties.
//
// The golden vector (golden/comp_golden.h) comes from nd-matrix-1's model of
// the routine, which matches the SHARC oracle word for word; the routine is
// held to the tolerance nd-matrix-1 asserts on its own port. The unit is held
// to FwCompressorStage with the firmware's gain-law words (golden/comp_rust.h,
// tools/ndm1_comp_dump.rs), its context and its output word for word.
//
// Every check is calibrated: run once as it is, which must pass, and once
// with one word or sample perturbed, which must fail. A check whose failing
// path has not been seen proves nothing.

#include "fx/comp.h"
#include "fx/compressor.h"
#include "golden/comp_golden.h"
#include "golden/comp_rust.h"
#include "golden/compare.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <vector>

namespace {

namespace fx = nordvst::fx;
namespace sharc = nordvst::fx::sharc;
namespace cmp = nordvst::fx::compressor;
namespace g = golden::comp;
namespace r = golden::comp_rust;

float val(std::uint32_t w) { return golden::value(w); }
std::uint32_t bits(float x) { return std::bit_cast<std::uint32_t>(x); }

// A perturbed copy of a word: well beyond any check's tolerance.
std::uint32_t nudge(std::uint32_t w) { return w + 0x10000u; }

// fw_compressor.rs rel_err: relative to the wanted value, floored at 1e-9.
double relErr(float a, float b) { return std::fabs(double(a) - double(b)) / std::fmax(std::fabs(double(b)), 1.0e-9); }

struct Context {
    std::uint32_t words[sharc::kContextWords] = {};
    std::uint32_t* c() { return &words[sharc::kOrigin]; }
    std::uint32_t* first() { return &c()[cmp::kFirst]; }
};

int failures = 0;

// ---- the routine against the golden vector

// Six blocks with the state carried: outputs at 1e-6 relative, and the
// written-back context words (normal ones) at 4e-6 relative or 1e-6 absolute,
// as fw_compressor.rs asserts. The perturbed run moves the first block's peak
// sample by 0.8 %, which both the outputs and the written-back level carry.
struct Golden { double out, context; bool contextOk; };

Golden routine(bool perturb) {
    Context x;
    std::copy(std::begin(g::kContextIn), std::end(g::kContextIn), x.first());
    Golden res{0.0, 0.0, true};
    for (int b = 0; b < 6; ++b) {
        float block[8];
        for (int k = 0; k < 8; ++k) block[k] = val(g::kInput[8 * b + k]);
        if (perturb && b == 0) block[5] = val(nudge(bits(block[5])));
        fx::compress(x.c(), block);
        for (int k = 0; k < 8; ++k) res.out = std::max(res.out, relErr(block[k], val(g::kOutput[8 * b + k])));
    }
    for (int i = 0; i < cmp::kWords; ++i) {
        const std::uint32_t want = g::kContext[i];
        const std::uint32_t e = (want >> 23) & 0xFF;
        if (e == 0 || e == 0xFF) continue;
        const float got = std::bit_cast<float>(x.first()[i]), w = std::bit_cast<float>(want);
        const double rel = relErr(got, w);
        res.context = std::max(res.context, rel);
        res.contextOk = res.contextOk && (rel < 4.0e-6 || std::fabs(double(got) - double(w)) < 1.0e-6);
    }
    return res;
}

void checkRoutine() {
    const Golden good = routine(false), bad = routine(true);
    const bool goodOk = good.out < 1.0e-6 && good.contextOk, badSeen = bad.out >= 1.0e-6 && !bad.contextOk;
    std::printf("gain computer 0x120630, 6 blocks: outputs worst %.2e (tolerance 1e-06), context worst %.2e; "
                "peak sample perturbed: outputs %.2e, context %.2e: %s\n",
                good.out, good.context, bad.out, bad.context,
                goodOk && badSeen ? "ok" : (goodOk ? "CHECK BLIND" : "FAILS"));
    const bool ok = goodOk && badSeen;
    failures += !ok;
}

// ---- the unit against nd-matrix-1's stage

void noise(std::uint32_t& state, int n, float* frame) {
    const float gain = (n / r::kStep) % 2 == 0 ? 1.8f : 0.1f;
    for (int ch = 0; ch < 2; ++ch) {
        state = state * 1664525u + 1013904223u;
        frame[ch] = (float(state >> 8) / 16777216.0f - 0.5f) * gain;
    }
}

std::vector<float> signal() {
    std::vector<float> x(2 * std::size_t(r::kFrames));
    std::uint32_t state = r::kSeed;
    for (int n = 0; n < r::kFrames; ++n) noise(state, n, x.data() + 2 * n);
    return x;
}

// The settled context of each setting against compressor_for_amount_row's:
// words that differ. The perturbed run builds at amount + 1.
int contextWords(bool perturb) {
    int off = 0;
    for (const auto& u : r::kUnits) {
        Context x;
        cmp::build(x.c(), u.amount[0] + (perturb ? 1 : 0));
        for (int i = 0; i < cmp::kWords; ++i) off += x.first()[i] != u.context[i];
    }
    return off;
}

void checkContexts() {
    const int total = int(std::size(r::kUnits)) * cmp::kWords;
    const int good = contextWords(false), bad = contextWords(true);
    const bool ok = good == 0 && bad > 0;
    std::printf("settled context, %d settings: %d of %d words differ from Rust; built one amount up: %d differ: %s\n",
                int(std::size(r::kUnits)), good, total, bad, ok ? "ok" : (good ? "FAILS" : "CHECK BLIND"));
    failures += !ok;
}

// The unit, set every block, the second amount from kChange on. Returns the
// worst relative distance; `identical` counts the words equal bit for bit.
// The perturbed run sets one sample of the first loud step to 1.0, above every
// peak of the signal, so the level and every gain after it move.
double unitCase(const r::Unit& u, bool perturb, int& identical) {
    fx::Comp comp;
    comp.prepare(48000.0);
    std::vector<float> frames = signal();
    if (perturb) frames[20] = 1.0f;
    for (int i = 0; i < r::kFrames; i += fx::Comp::kBlockFrames) {
        comp.set(true, u.amount[i < r::kChange ? 0 : 1]);
        comp.processBlock(frames.data() + 2 * i);
    }
    double worst = 0.0;
    identical = 0;
    for (int i = 0; i < 2 * r::kFrames; ++i) {
        identical += bits(frames[std::size_t(i)]) == u.out[i];
        worst = std::max(worst, relErr(frames[std::size_t(i)], val(u.out[i])));
    }
    return worst;
}

void checkUnits() {
    for (const auto& u : r::kUnits) {
        int same = 0, sameBad = 0;
        const double good = unitCase(u, false, same);
        unitCase(u, true, sameBad);
        const int total = 2 * r::kFrames;
        const bool ok = same == total && sameBad < total;
        std::printf("unit, amount %3d -> %3d: %4d of %d words identical, worst %.2e; "
                    "one sample perturbed: %4d identical: %s\n",
                    u.amount[0], u.amount[1], same, total, good, sameBad,
                    ok ? "ok" : (same == total ? "CHECK BLIND" : "FAILS"));
        failures += !ok;
    }
}

// ---- the unit's properties

std::vector<float> run(fx::Comp& comp, std::vector<float> x) {
    for (std::size_t i = 0; i + 2 * fx::Comp::kBlockFrames <= x.size(); i += 2 * fx::Comp::kBlockFrames)
        comp.processBlock(x.data() + i);
    return x;
}

void checkProperties() {
    const auto dry = signal();

    // off passes through; its failing path: the same unit on at 127
    fx::Comp off;
    off.prepare(48000.0);
    off.set(false, 127);
    fx::Comp on;
    on.prepare(48000.0);
    on.set(true, 127);
    const bool through = run(off, dry) == dry, changed = run(on, dry) != dry;
    std::printf("off: %s; on at 127: %s: %s\n", through ? "passes the signal through bit for bit" : "CHANGES the signal",
                changed ? "changes it" : "passes it", through && changed ? "ok" : "FAILS");
    failures += !(through && changed);

    // amount 0 is unity while the smoothed peak stays below 1.0 (the signal peaks at 0.9),
    // and reduces past it (the same signal doubled): what off as a bypass gives up
    fx::Comp zero;
    zero.prepare(48000.0);
    zero.set(true, 0);
    std::vector<float> loud = dry;
    for (float& s : loud) s *= 2.0f;
    fx::Comp zeroLoud;
    zeroLoud.prepare(48000.0);
    zeroLoud.set(true, 0);
    const bool unity = run(zero, dry) == dry, reduces = run(zeroLoud, loud) != loud;
    std::printf("amount 0: %s below 1.0, %s above: %s\n", unity ? "unity bit for bit" : "NOT unity",
                reduces ? "reduces" : "unity", unity && reduces ? "ok" : "FAILS");
    failures += !(unity && reduces);

    // reduction(): the last block's, 0 where nothing is reduced, the deepest at 127 for all its makeup
    const bool reads = off.reduction() == 0.0f && zero.reduction() == 0.0f && zeroLoud.reduction() > 0.0f
                       && on.reduction() > zeroLoud.reduction();
    std::printf("reduction: off %g, amount 0 %g, doubled %g, 127 %g: %s\n", double(off.reduction()),
                double(zero.reduction()), double(zeroLoud.reduction()), double(on.reduction()), reads ? "ok" : "FAILS");
    failures += !reads;
}

} // namespace

int main() {
    golden::flushDenormals();
    checkRoutine();
    checkContexts();
    checkUnits();
    checkProperties();
    std::printf("%s\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
