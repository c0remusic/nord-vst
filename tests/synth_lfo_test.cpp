// The SYNTH LFO of source/synth/lfo.h (analog-port ticket 13) against the Stage 4 firmware run in
// nd-matrix-1's SHARC oracle (golden/synth_lfo_oracle.h, tools/ndm1_synth_lfo_oracle.py):
//
// - the synth core's record block, word for word: 294 cases of the five waves' routines on a
//   phase grid with its edges, the S/H word, the bias and the one-pole smoother (the y word, its
//   FIX BY 29 and the stored state);
// - PNO core 1's phase step and S/H LCG, word for word over 600 passes of six slots (rates up to
//   2^31, phases across the wrap, six seeds);
// - the RATE words against the ARM's table in the firmware image (argv[1], @0x27AA90).
//
// Every check is calibrated: the same golden must fail on a known-bad input (the phase one step
// off, the arithmetic in float32 rather than 40-bit registers, the stored word rounded rather
// than truncated, the S/H seed one off, a rate word one off).

#include "golden/synth_lfo_oracle.h"
#include "synth/lfo.h"
#include "synth/osc_env.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <vector>

namespace {

namespace s = nordvst::synth;
namespace g = nordvst::golden::synth_lfo;

int failures = 0;

void check(bool ok, const char* what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}


int waveOf(std::uint32_t stage) {
    constexpr std::uint32_t kStages[s::LfoShaper::kWaves] = {0x12538C, 0x12539E, 0x1253A7, 0x1253AE, 0x1253BA};
    for (int w = 0; w < s::LfoShaper::kWaves; ++w)
        if (kStages[w] == stage) return w;
    return -1;
}

float f(std::uint32_t w) { return std::bit_cast<float>(w); }
std::uint32_t u(float x) { return std::bit_cast<std::uint32_t>(x); }

enum class Bad { none, phase, float32, rounded };

// The oracle's shaper cases off: y word, fixed word or stored state. The bad ones: the phase a
// step off; the same operations in float32; in 40 bits, the stored word rounded to nearest.
int shaperOff(Bad bad) {
    int off = 0;
    for (int i = 0; i < g::kCaseCount; ++i) {
        const std::uint32_t* c = g::kCases + 6 * i;
        const std::uint32_t* want = g::kOut + 3 * i;
        const int w = waveOf(c[0]);
        if (w < 0) {   // a stage no wave of the panel's runs: the golden is not this port's
            ++off;
            continue;
        }
        const std::uint32_t phase = c[1] + (bad == Bad::phase ? 1u : 0u);
        s::LfoShaper sh{.state = f(c[5])};
        const auto o = sh.pass(w, phase, c[2], f(c[3]), f(c[4]));
        std::uint32_t y = u(o.y), fixed = std::uint32_t(o.fixed);
        if (bad == Bad::float32 || bad == Bad::rounded) {
            const double r = s::LfoShaper::smooth(s::LfoShaper::target(w, phase, c[2], f(c[3])), f(c[5]), f(c[4]));
            const float xf = float(s::LfoShaper::target(w, phase, c[2], 0.0f)) + f(c[3]);
            const float yf = bad == Bad::float32 ? xf + f(c[4]) * (f(c[5]) - xf) : float(r);
            y = u(yf);
            fixed = nordvst::fx::sharc::fixBy(bad == Bad::float32 ? double(yf) : r, 29);
        }
        off += y != want[1] || fixed != want[2] || (bad == Bad::none && u(sh.state) != want[0]);
    }
    return off;
}

// The chained cases off: kChainedPasses passes on the same inputs, each from the stored state;
// `unstored` feeds each pass the last one's 40 bits rounded, not truncated: the calibration.
int chainedOff(bool unstored) {
    int off = 0;
    for (int i = 0; i < g::kChainedCount; ++i) {
        const std::uint32_t* c = g::kChained + 6 * i;
        const std::uint32_t* want = g::kChainedOut + 3 * i;
        const int w = waveOf(c[0]);
        s::LfoShaper sh{.state = f(c[5])};
        double kept = sh.state;
        s::LfoShaper::Out o{};
        for (int p = 0; p < g::kChainedPasses; ++p) {
            if (unstored) sh.state = float(kept);
            o = sh.pass(w, c[1], c[2], f(c[3]), f(c[4]));
            kept = s::LfoShaper::smooth(s::LfoShaper::target(w, c[1], c[2], f(c[3])), kept, f(c[4]));
        }
        off += w < 0 || u(o.y) != want[1] || std::uint32_t(o.fixed) != want[2];
    }
    return off;
}

// PNO core 1's phases and S/H words off, over every pass and slot, from the seeds + `seedNudge`.
int phaseOff(std::uint32_t seedNudge) {
    int off = 0;
    for (int k = 0; k < 6; ++k) {
        s::LfoPhase p{.phase = g::kPnoPhase[k], .last = g::kPnoPhase[k] + 0x80000000u, .sh = g::kPnoSeed[k] + seedNudge};
        for (int i = 0; i < g::kPnoPasses; ++i) {
            p.step(g::kPnoRate[k]);
            off += p.phase != g::kPnoPhaseOut[6 * i + k] || p.sh != g::kPnoShOut[6 * i + k];
        }
    }
    return off;
}

// The same slots under MST CLK, all on one word: the phases read and the S/H words off, the
// multiplier `nudge` too many.
int clockedOff(std::uint32_t nudge) {
    int off = 0;
    for (int k = 0; k < 6; ++k) {
        s::LfoPhase p{.phase = 0, .last = 0x80000000u, .sh = g::kPnoSeed[k]};
        std::uint32_t word = 0;
        for (int i = 0; i < g::kPnoPasses; ++i) {
            word += g::kClockStep;
            const std::uint32_t read = p.step(0x12345u, &word, g::kClockTimes[k] + nudge);
            off += read + 0x80000000u != g::kClockLastOut[6 * i + k] || p.sh != g::kClockShOut[6 * i + k];
        }
    }
    return off;
}

// The ARM's RATE table in the image (@0x27AA90, u32 value << 8); empty without the image.
std::vector<std::uint32_t> armRates(const char* image) {
    std::ifstream in(image, std::ios::binary);
    std::vector<std::uint32_t> words(128);
    if (!in.seekg(0x27AA90) || !in.read(reinterpret_cast<char*>(words.data()), 512)) return {};
    for (auto& v : words) v <<= 8;   // the image is little-endian, as the CPU
    return words;
}

// RATE's words off the ARM's, word 64 nudged by `nudge`; -1 without the image.
int rateOff(const std::vector<std::uint32_t>& arm, std::uint32_t nudge) {
    if (arm.empty()) return -1;
    int off = 0;
    for (int i = 0; i < 128; ++i) off += arm[std::size_t(i)] != s::lfo_words::kRate[i] + (i == 64 ? nudge : 0u);
    return off;
}

}  // namespace

int main(int argc, char** argv) {
    std::printf("SYNTH LFO (ticket 13)\n");

    const int shaper = shaperOff(Bad::none);
    const int phase = shaperOff(Bad::phase), flt = shaperOff(Bad::float32), rounded = shaperOff(Bad::rounded);
    std::printf("  record block: %d of %d cases off; phase +1 %d, float32 %d, store rounded %d\n", shaper,
                g::kCaseCount, phase, flt, rounded);
    check(shaper == 0, "the five waves, the bias and the smoother are the oracle's words (40-bit registers)");
    check(phase > 0 && flt > 0 && rounded > 0, "calibration: a phase step off, float32, a rounded store show");

    const int chained = chainedOff(false), unstored = chainedOff(true);
    std::printf("  %d passes from the stored state: %d of %d cases off; the state kept in 40 bits %d\n",
                g::kChainedPasses, chained, g::kChainedCount, unstored);
    check(chained == 0, "each pass smooths from the state the last one stored, word for word");
    check(unstored > 0, "calibration: a state kept unstored shows");

    // the defaults: the images' smoothing coefficient and S/H seed
    const std::uint32_t c = nordvst::fx::sharc::w(nordvst::fx::sharc::kSmoothing);
    std::printf("  defaults: c %08x, seed %08x; the images' %08x, %08x\n", c, s::lfo_words::kSeed,
                g::kImageSmoothing, g::kImageSeed);
    check(c == g::kImageSmoothing && s::lfo_words::kSeed == g::kImageSeed,
          "the smoothing coefficient and the S/H seed are the images' words");

    const int steps = phaseOff(0), nudged = phaseOff(1);
    std::printf("  PNO core 1: %d of %d slot passes off over %d passes; the seeds one off %d\n", steps,
                6 * g::kPnoPasses, g::kPnoPasses, nudged);
    check(steps == 0, "the phase step and the S/H LCG are the oracle's words, pass for pass");
    check(nudged > 0, "calibration: a seed one off shows");

    const int clocked = clockedOff(0), clockedBad = clockedOff(1);
    std::printf("  PNO core 1 on another word: %d slot passes off; a multiplier one off %d\n", clocked, clockedBad);
    check(clocked == 0, "MST CLK: the phase read is the word times the multiplier, and S/H steps at its wraps");
    check(clockedBad > 0, "calibration: a multiplier one off shows");

    // a wave change: the ARM's one write, the phase word (0x40000000 for TRIANGLE, 0 for the others)
    int restartOff = 0, kept = 0;
    for (int w = 0; w < s::LfoShaper::kWaves; ++w) {
        s::LfoPhase p{.phase = 0x12345678u, .last = 0x9ABCDEF0u, .sh = 0x1111u};
        const s::LfoPhase before = p;
        p.restart(w);
        restartOff += p.phase != (w == 0 ? 0x40000000u : 0u) || p.last != before.last || p.sh != before.sh;
        kept += before.phase == p.phase;
    }
    std::printf("  wave change: %d of %d waves off the ARM's write; a phase kept %d\n", restartOff,
                s::LfoShaper::kWaves, kept);
    check(restartOff == 0, "a wave change writes the phase word alone, the ARM's value");
    check(kept == 0, "calibration: a phase not written shows");

    const char* path = argc > 1 ? argv[1] : "no/such/image";
    const auto arm = armRates(path);
    const int rate = rateOff(arm, 0), rateBad = rateOff(arm, 1);
    std::printf("  RATE: %d of 128 words off the ARM's table in %s; one word nudged %d\n", rate, path, rateBad);
    check(rate == 0, "RATE's words are the ARM's table @0x27AA90 (the image read)");
    check(rateBad == 1, "calibration: a word one off shows");

    // the destinations' depth words against the ARM's (synth-lfo-arm-words.csv: dst, amt, word)
    struct Arm {
        int amt;
        std::uint32_t shape, pitch, cutoff;   // DM(0xE02F0) OSC CTRL, DM(0xE02EA) PITCH, DM(0xE02EB) FILTER
    };
    constexpr Arm kArm[] = {{0, 0, 0, 0},
                            {32, 0x3e010204u, 0x01879a6cu, 0x10204080u},
                            {64, 0x3e810204u, 0x08aaaa40u, 0x20408100u},
                            {127, 0x3f000000u, 0x30000000u, 0x40000000u}};
    const auto depthsOff = [&](bool nudge) {
        int off = 0;
        for (const Arm& a : kArm) {
            const int amt = nudge ? a.amt ^ 1 : a.amt;   // the byte's neighbour, within 0..127
            off += u(s::lfoShapeDepth(amt)) != a.shape || std::uint32_t(s::lfoCutoffDepth(amt)) != a.cutoff;
            // kPitchTaper is rounded to 6 decimals (osc_env.h): the word's semitones within 1e-5
            const double pitch = double(std::int32_t(a.pitch)) * 0x1p-31 * 128.0;
            off += std::fabs(double(s::osc_env_words::kPitchTaper[amt]) - pitch) > 1e-5;
        }
        // DM(0xC13A9): 1.0 for every destination's amt but PITCH's, 0 there
        off += (s::lfoBias(s::LfoDest::Pitch) != 0.0f) + (s::lfoBias(s::LfoDest::Filter) != 1.0f)
               + (s::lfoBias(s::LfoDest::OscCtrl) != 1.0f) + (s::lfoBias(s::LfoDest::Off) != 1.0f);
        return off;
    };
    const int depths = depthsOff(false), depthsBad = depthsOff(true);
    std::printf("  depths: %d words off the ARM's for amt 0, 32, 64, 127; a neighbouring byte %d\n", depths, depthsBad);
    check(depths == 0, "OSC CTRL's, PITCH's and FILTER's depth words, and the bias, are the ARM's");
    check(depthsBad > 0, "calibration: a neighbouring byte shows");

    // FILTER against the oracle's cutoff terms (nd-matrix-1 synth-cutoff-terms-oracle.csv, kind
    // lfo, D207): amt, the LFO word DM(0xC1E37) (FIX(y BY 29)), the semitones the index moved
    struct Term {
        int amt;
        std::uint32_t lfo;
        double semitones;
    };
    constexpr Term kTerms[] = {
        {32, 0x0ccccccdu, 6.4575},   {32, 0xf3333333u, -6.4433},  {32, 0x1999999au, 12.9032},
        {32, 0xe6666666u, -12.8981}, {64, 0x0ccccccdu, 12.9032},  {64, 0xf3333333u, -12.8981},
        {64, 0x1999999au, 25.806},   {64, 0xe6666666u, -25.7968}, {127, 0x0ccccccdu, 25.6068},
        {127, 0xf3333333u, -25.5929}, {127, 0x1999999au, 51.2045}, {127, 0xe6666666u, -51.1951}};
    const auto termsOff = [&](int shift) {
        double worst = 0;
        for (const Term& t : kTerms) {
            const float got = s::lfoCutoffSemitones(s::lfoCutoffDepth(t.amt), std::int32_t(t.lfo) >> shift);
            worst = std::max(worst, std::fabs(double(got) - t.semitones));
        }
        return worst;
    };
    const double terms = termsOff(0), termsBad = termsOff(1);
    std::printf("  FILTER: worst %.4f semitones off the oracle's 12 rows; the LFO word halved %.4f\n", terms, termsBad);
    check(terms < 0.01, "FILTER's semitones are the oracle's index sum, within 0.01");
    check(termsBad > 0.01, "calibration: the LFO word halved shows");

    // lfoMove: each destination moves its own field alone, at full AMOUNT on y = 1 (FIX 2^29):
    // OFF nothing, OSC CTRL the shape 0.5, PITCH 48 semitones (4 octaves), FILTER 64 semitones
    const auto movesOff = [&](int shift) {
        constexpr s::LfoMove kWant[] = {{}, {.shape = 0.5f}, {.octaves = 4.0f}, {.cutoff = 64.0f}};
        int off = 0;
        for (int d = 0; d < 4; ++d) {
            const auto m = s::lfoMove(s::LfoDest((d + shift) % 4), 127, {1.0f, 1 << 29});
            off += m.octaves != kWant[d].octaves || m.cutoff != kWant[d].cutoff || m.shape != kWant[d].shape;
        }
        return off;
    };
    const int moves = movesOff(0), movesBad = movesOff(1);
    std::printf("  lfoMove: %d of 4 destinations off; each read as the next %d\n", moves, movesBad);
    check(moves == 0, "each destination moves its own field, at the ARM's depth");
    check(movesBad == 4, "calibration: a destination read as another shows");

    std::printf(failures == 0 ? "all passed\n" : "%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
