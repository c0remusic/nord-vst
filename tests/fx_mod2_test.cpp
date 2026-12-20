// The MOD 2 unit (laws, host rate) through the rack's four-frame blocks, against
// nd-matrix-1's FwLawStage, dumped for each wired type at four settings and three
// host rates (tools/ndm1_mod2_stage_dump.rs), and the rack around it.
//
// The context after the laws must match word for word: the laws are the same
// float operations in the same order, and the address words are written as
// nd-matrix-1 builds them (tools/fx_tables_import.py). The output is held to
// the golden rule (golden/compare.h) over 2048 frames.
//
// What this does not see: the routines' insides where a row starts them with
// equal lanes and no feedback state. On PHAS 1, unswapped lanes, a mix without
// feedback and a missing clip all pass here; the routines' golden vectors
// (fx_routines) are what catch them, and so is ENS reading its LFO with the
// left phase's fraction, and SPIN's feedback crossed between the lanes. The
// other way round, those vectors never wrap a ring backwards, run ENS's
// variation, bound SPIN's speed, or run the laws: only this test sees them.

#include "fx/mod2.h"
#include "fx/rack.h"
#include "golden/compare.h"
#include "golden/mod2_stage.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

namespace {

using nordvst::fx::Mod2;
namespace sharc = nordvst::fx::sharc;
using nordvst::fx::Rack;

// The dump's input: frame i is [sin(0.05 i), cos(0.031 i)].
void fillStageInput(float* left, float* right, int n) {
    for (int i = 0; i < n; ++i) {
        left[i] = std::sin(float(i) * 0.05f);
        right[i] = std::cos(float(i) * 0.031f);
    }
}

template <int N>
int checkCase(const golden::mod2_stage::CaseOf<N>& c) {
    Mod2 mod2;
    mod2.prepare(c.rate_hz);
    mod2.set(true, c.type, c.rate, c.amount);

    int bad = 0;
    for (int k = 0; k < sharc::kContextWords; ++k) {
        const int offset = k - sharc::kOrigin;
        if (mod2.context()[k] != c.context[k]) {
            if (bad < 6)
                std::printf("  type %d rate %d amount %d: c[%d] = %08x, want %08x\n", c.type, c.rate, c.amount,
                            offset, mod2.context()[k], c.context[k]);
            ++bad;
        }
    }

    // nd-matrix-1 rescales VIBE's tap to the host rate in a ring it does not
    // grow: from 96 kHz the tap is past the firmware's 0x400 words and its
    // stage reads outside the ring. Mod2 grows it (as FLANG's), so only the
    // context compares there; checkEcho holds the tap to its time instead.
    const std::uint32_t tap = c.context[sharc::kOrigin - 32];
    if ((c.type == Mod2::kVibe || c.type == Mod2::kVibe + 1) &&
        nordvst::fx::vibeRingWords(tap, 0) != nordvst::fx::kVibeRingWords) {
        std::printf("type %d rate %3d amount %3d at %6.0f Hz: context %s, output not compared (tap %d words)\n",
                    c.type, c.rate, c.amount, double(c.rate_hz), bad ? "DIFFERS" : "matches", -std::int32_t(tap));
        return bad;
    }

    // The unit at the stage's host rate, on four-frame blocks, released one
    // block late: FwLawStage's own four-frame buffer. (The rack now runs its
    // chains at the firmware's rate through RateMatch, so these host-rate
    // stages hold the unit and its rate scaling, not the rack.)
    const int n = N;
    std::vector<float> in(2 * std::size_t(n)), left(n, 0.0f), right(n, 0.0f);
    fillStageInput(in.data(), in.data() + n, n);
    Mod2 unit;
    unit.prepare(c.rate_hz);
    unit.set(true, c.type, c.rate, c.amount);
    for (int i = 0; i + Mod2::kBlockFrames <= n; i += Mod2::kBlockFrames) {
        float block[2 * Mod2::kBlockFrames];
        for (int f = 0; f < Mod2::kBlockFrames; ++f) {
            block[2 * f] = in[std::size_t(i + f)];
            block[2 * f + 1] = in[std::size_t(n + i + f)];
        }
        unit.processBlock(block);
        for (int f = 0; f < Mod2::kBlockFrames && i + f + Mod2::kBlockFrames < n; ++f) {
            left[std::size_t(i + f + Mod2::kBlockFrames)] = block[2 * f];
            right[std::size_t(i + f + Mod2::kBlockFrames)] = block[2 * f + 1];
        }
    }
    int off = 0;
    float worst = 0.0f;
    for (int i = 0; i < n; ++i) {
        for (int ch = 0; ch < 2; ++ch) {
            const float got = ch ? right[std::size_t(i)] : left[std::size_t(i)];
            const std::uint32_t want = c.out[2 * i + ch];
            worst = std::fmax(worst, std::fabs(got - golden::value(want)));
            if (!golden::close(std::bit_cast<std::uint32_t>(got), want)) ++off;
        }
    }
    std::printf("type %d rate %3d amount %3d at %6.0f Hz: context %s, output %d of %d off, worst %.2e\n",
                c.type, c.rate, c.amount, double(c.rate_hz), bad ? "DIFFERS" : "matches", off, 2 * n,
                double(worst));
    return bad + off;
}

// A delay keeps its length in seconds: FLANG's first echo of an impulse comes
// at the same time at 48 and 192 kHz, which needs a ring longer than the
// firmware's at 192 kHz. The impulse comes after a second, once the delay
// smoothing (per call, so faster at a higher rate) has settled.
// The impulse response of a unit, from the impulse on, at `fs`.
std::vector<float> impulseResponse(int type, int rate, int amount, double fs, int start, int n) {
    Mod2 mod2;
    mod2.prepare(fs);
    mod2.set(true, type, rate, amount);
    std::vector<float> frames(2 * std::size_t(start + n), 0.0f);
    frames[2 * std::size_t(start)] = 1.0f;
    for (int i = 0; i < start + n; i += Mod2::kBlockFrames) mod2.processBlock(frames.data() + 2 * i);
    return frames;
}

double echoTime(double fs) {
    const int start = int(fs) / 4 * 4, n = int(fs * 0.05) / 4 * 4;
    const auto frames = impulseResponse(Mod2::kFlanger, 0, 127, fs, start, n);
    // the first echo's peak, the dry frame left out
    for (int i = start + 2; i + 1 < start + n; ++i) {
        const float y = std::fabs(frames[2 * std::size_t(i)]);
        if (y > 1.0e-3f && y >= std::fabs(frames[2 * std::size_t(i - 1)]) && y > std::fabs(frames[2 * std::size_t(i + 1)]))
            return double(i - start) / fs;
    }
    return -1.0;
}

// Two frames at 48 kHz: the routine writes before it reads, a frame per pass
// that stays a frame and does not scale, and a peak is placed to a frame.
int checkEcho() {
    const double a = echoTime(48000.0), b = echoTime(192000.0);
    const bool ok = a > 0.0 && std::fabs(a - b) < 2.0 / 48000.0;
    std::printf("FLANG echo: %.3f ms at 48 kHz, %.3f ms at 192 kHz: %s\n", a * 1e3, b * 1e3, ok ? "match" : "FAIL");
    return ok ? 0 : 1;
}

// VIBE's tap (300 DSP frames, 6.9 ms) keeps its time too, past the firmware's
// ring from 96 kHz: the strongest echo between 3 and 12 ms after the impulse.
double vibeEcho(double fs) {
    const int start = int(fs) / 4 * 4, n = int(fs * 0.012) / 4 * 4;
    const auto frames = impulseResponse(Mod2::kVibe, 0, 0, fs, start, n);
    int best = -1;
    for (int i = start + int(fs * 0.003); i < start + n; ++i)
        if (best < 0 || std::fabs(frames[2 * std::size_t(i)]) > std::fabs(frames[2 * std::size_t(best)])) best = i;
    return double(best - start) / fs;
}

int checkVibeEcho() {
    const double a = vibeEcho(48000.0), b = vibeEcho(192000.0);
    // Three frames at 48 kHz: the all-pass stages and the sections run per host
    // frame on the DSP's coefficients, so their delay is frames, not seconds.
    const bool ok = std::fabs(a - 300.0 / Mod2::kFirmwareRateHz) < 0.0005 && std::fabs(a - b) < 3.0 / 48000.0;
    std::printf("VIBE echo: %.3f ms at 48 kHz, %.3f ms at 192 kHz: %s\n", a * 1e3, b * 1e3, ok ? "match" : "FAIL");
    return ok ? 0 : 1;
}

// A kFx2Type with no routine here (a gap in kTypes, or past it) passes the
// signal through, like the unit switched off.
int checkUnwired() {
    namespace t = nordvst::fx::mod2_tables;
    int bad = 0, gaps = 0;
    for (int type = 0; type <= int(std::size(t::kTypes)); ++type) {   // and one past the table
        if (type < int(std::size(t::kTypes)) && t::kTypes[type].routine != t::Routine::None) continue;
        ++gaps;
        Mod2 mod2;
        mod2.prepare(48000.0);
        mod2.set(true, type, 64, 64);
        float frames[2 * Mod2::kBlockFrames] = {0.5f, -0.25f, 0.125f, 1.0f, -1.0f, 0.75f, 0.0f, 0.3f};
        const auto before = std::vector<float>(std::begin(frames), std::end(frames));
        mod2.processBlock(frames);
        if (!std::equal(before.begin(), before.end(), frames)) ++bad;
    }
    std::printf("unwired types: %d, %s\n", gaps, bad ? "FAIL" : "pass through");
    return bad;
}

// The rack: with every unit off the mix is the layers' sum four frames late;
// with MOD 2 on for one layer that layer is what the unit gives on the same
// four-frame blocks, still four frames late, and the layers are left silent
// for the next span. Switching the unit off and on again restarts it from
// its row, not from where it stopped.
int checkRack() {
    // at F the rack runs its chains directly, no resampling: exactly the unit's
    const int n = 1024, d = Rack::kBlock;
    std::vector<float> aL(n), aR(n), bL(n), bR(n);
    fillStageInput(aL.data(), aR.data(), n);
    for (int i = 0; i < n; ++i) {
        bL[std::size_t(i)] = 0.25f * std::sin(float(i) * 0.011f);
        bR[std::size_t(i)] = -0.25f * std::sin(float(i) * 0.013f);
    }
    // Layer 0 gets a, SYNTH A gets b; the mix must be want0 + b, d frames late
    // (want0 interleaved), and the layers must be left silent.
    auto check = [&](Rack& rack, const std::vector<float>& want0) {
        std::copy(aL.begin(), aL.end(), rack.layer(0).left);
        std::copy(aR.begin(), aR.end(), rack.layer(0).right);
        std::copy(bL.begin(), bL.end(), rack.layer(Rack::kSynth).left);
        std::copy(bR.begin(), bR.end(), rack.layer(Rack::kSynth).right);
        std::vector<float> outL(n, 0.0f), outR(n, 0.0f);
        rack.process(outL.data(), outR.data(), n);
        int bad = 0;
        for (int i = 0; i < n; ++i) {
            const auto k = std::size_t(i), j = std::size_t(i - d);
            const float wl = i < d ? 0.0f : want0[2 * j] + bL[j];
            const float wr = i < d ? 0.0f : want0[2 * j + 1] + bR[j];
            if (outL[k] != wl || outR[k] != wr) ++bad;
            for (int l = 0; l < Rack::kLayers; ++l)
                if (rack.layer(l).left[k] != 0.0f || rack.layer(l).right[k] != 0.0f) ++bad;
        }
        return bad;
    };

    std::vector<float> dry(2 * std::size_t(n));
    for (int i = 0; i < n; ++i) {
        dry[2 * std::size_t(i)] = aL[std::size_t(i)];
        dry[2 * std::size_t(i) + 1] = aR[std::size_t(i)];
    }
    std::vector<float> wet = dry;
    Mod2 alone;
    alone.prepare(Mod2::kFirmwareRateHz);
    alone.set(true, Mod2::kPhaser, 90, 40);
    for (int i = 0; i + Mod2::kBlockFrames <= n; i += Mod2::kBlockFrames)
        alone.processBlock(wet.data() + 2 * i);

    auto offHeap = std::make_unique<Rack>(), onHeap = std::make_unique<Rack>();   // too big for the stack
    Rack &off = *offHeap, &on = *onHeap;
    off.prepare(Mod2::kFirmwareRateHz, n);
    on.prepare(Mod2::kFirmwareRateHz, n);
    on.set(0, {.mod2On = true, .mod2Type = Mod2::kPhaser, .mod2Rate = 90, .mod2Amount = 40});
    int bad = check(off, dry) + check(on, wet);

    // switching the unit off and on again restarts it from its row
    Mod2 fresh;
    fresh.prepare(Mod2::kFirmwareRateHz);
    fresh.set(true, Mod2::kPhaser, 90, 40);
    alone.set(false, Mod2::kPhaser, 90, 40);
    alone.set(true, Mod2::kPhaser, 90, 40);
    for (int k = 0; k < sharc::kContextWords; ++k)
        if (alone.context()[k] != fresh.context()[k]) ++bad;

    std::printf("rack: %s (%d samples off)\n", bad ? "FAIL" : "match", bad);
    return bad;
}
} // namespace

int main() {
    golden::flushDenormals();
    int bad = 0;
    for (const auto& c : golden::mod2_stage::kCases) bad += checkCase(c);
    for (const auto& c : golden::mod2_stage::kLong) bad += checkCase(c);
    bad += checkRack();
    bad += checkEcho();
    bad += checkVibeEcho();
    bad += checkUnwired();
    std::printf("%s\n", bad ? "FAIL" : "match");
    return bad ? 1 : 0;
}
