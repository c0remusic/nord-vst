// MOD 1, the unit, against nd-matrix-1's own stages: every kFx1Type at four
// settings and three host rates (tools/ndm1_mod1_stage_dump.rs). The context
// the unit builds must match word for word, and its output frame for frame
// once the stage's latency is taken off (4 frames for A-PAN and TREM, 2 for
// the others, which run on two frames per call).

#include "fx/mod1.h"
#include "fx/rack.h"
#include "golden/compare.h"
#include "golden/mod1_stage.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace {

using nordvst::fx::Mod1;
namespace sharc = nordvst::fx::sharc;

int checkCase(const golden::mod1_stage::Case& c) {
    Mod1 mod1;
    mod1.prepare(c.rate_hz);
    mod1.set(true, c.type, c.rate, c.amount);

    // PUMP in PED starts at rest, where the stage starts in the middle of a duck: its five words of
    // the start are the unit's own (checkPump), and the stage's output is the routine's from the stage's
    const bool atRest = c.type == Mod1::kPumpPedal;
    const auto start = [&](int at) { return atRest && (at == -31 || at == -30 || at == -14 || at == -13 || at == -20); };
    int bad = 0;
    for (int k = 0; k < sharc::kContextWords; ++k) {
        if (mod1.context()[k] != c.context[k] && !start(k - sharc::kOrigin)) {
            if (bad < 6)
                std::printf("  type %d rate %d amount %d: c[%d] = %08x, want %08x\n", c.type, c.rate, c.amount,
                            k - sharc::kOrigin, mod1.context()[k], c.context[k]);
            ++bad;
        }
    }

    // The unit in place, four frames per call, against the stage's output
    // `latency` frames later.
    constexpr int n = golden::mod1_stage::kFrames;
    std::vector<float> frames(2 * std::size_t(n));
    for (int i = 0; i < n; ++i) {
        frames[2 * std::size_t(i)] = std::sin(float(i) * 0.05f);
        frames[2 * std::size_t(i) + 1] = std::cos(float(i) * 0.031f);
    }
    std::uint32_t stage[sharc::kContextWords];
    std::copy(std::begin(c.context), std::end(c.context), stage);
    std::uint32_t* const s = stage + sharc::kOrigin;
    for (int i = 0; i + Mod1::kBlockFrames <= n; i += Mod1::kBlockFrames) {
        if (!atRest) mod1.processBlock(frames.data() + 2 * i);
        else for (int half = 0; half < Mod1::kBlockFrames; half += 2) nordvst::fx::pump(s, s - 31, frames.data() + 2 * (i + half), 2);
    }
    int off = 0;
    float worst = 0.0f;
    for (int i = 0; i + c.latency < n; ++i)
        for (int ch = 0; ch < 2; ++ch) {
            const float got = frames[2 * std::size_t(i) + ch];
            const std::uint32_t want = c.out[2 * (i + c.latency) + ch];
            worst = std::fmax(worst, std::fabs(got - golden::value(want)));
            if (!golden::close(std::bit_cast<std::uint32_t>(got), want)) ++off;
        }
    std::printf("type %2d rate %3d amount %3d at %6.0f Hz: context %s, output %d of %d off, worst %.2e\n",
                c.type, c.rate, c.amount, double(c.rate_hz), bad ? "DIFFERS" : "matches", off,
                2 * (n - c.latency), double(worst));
    return bad + off;
}

// Off, the unit leaves the signal as it is.
int checkOff() {
    Mod1 mod1;
    mod1.prepare(48000.0);
    mod1.set(false, Mod1::kRm, 64, 127);
    float frames[8] = {0.5f, -0.25f, 0.125f, 1.0f, -1.0f, 0.75f, 0.0f, 0.3f};
    const auto dry = std::vector<float>(frames, frames + 8);
    mod1.processBlock(frames);
    const bool same = std::equal(dry.begin(), dry.end(), frames);
    std::printf("off: %s\n", same ? "passes the signal through" : "CHANGES the signal");
    return same ? 0 : 1;
}

// PUMP in PED: full level until a press, one duck and its recovery a press, at RATE's speed, as the
// routine plays from the words the ARM writes; PUMP itself takes no press.
int checkPump() {
    constexpr int kFrames = 4 * 2500;   // 230 ms at F, over a duck at RATE 64 (186 ms, 91 % of it ducked)
    const auto run = [](Mod1& unit, int frames, float* lowest) {
        float last = 0.0f;
        *lowest = 2.0f;
        for (int i = 0; i < frames; i += Mod1::kBlockFrames) {
            float block[2 * Mod1::kBlockFrames];
            std::fill(std::begin(block), std::end(block), 1.0f);
            unit.processBlock(block);
            last = block[2 * Mod1::kBlockFrames - 1];
            for (const float x : block) *lowest = std::fmin(*lowest, x);
        }
        return last;
    };
    int bad = 0;
    const auto check = [&](bool ok, const char* what) {
        if (!ok) std::printf("  FAIL  PUMP in PED: %s\n", what), ++bad;
    };
    Mod1 unit;
    unit.prepare(nordvst::fx::Mod2::kFirmwareRateHz);
    float lowest = 0.0f;
    unit.set(true, Mod1::kPumpPedal, 64, 127, 7);   // presses before it was on are no duck
    check(run(unit, kFrames, &lowest) == 1.0f && lowest == 1.0f, "full level until a press");
    for (int press = 8; press < 10; ++press) {
        unit.set(true, Mod1::kPumpPedal, 64, 127, press);
        const float end = run(unit, kFrames, &lowest);
        check(lowest < 0.1f, "a press ducks");
        check(end > 0.999f, "and it recovers");
        check(run(unit, kFrames, &lowest) > 0.999f && lowest > 0.999f, "once");
    }
    unit.set(true, Mod1::kPumpPedal, 64, 127, 10);
    run(unit, kFrames / 4, &lowest);
    unit.set(true, Mod1::kPumpPedal, 64, 127, 11);
    const float early = run(unit, 400, &lowest);
    check(early < 0.3f, "a press before the end starts the duck again");
    unit.set(true, Mod1::kPumpPedal, 127, 127, 12);
    const float fast = run(unit, kFrames / 2, &lowest);
    unit.set(true, Mod1::kPumpPedal, 32, 127, 13);
    const float slow = run(unit, kFrames / 2, &lowest);
    check(fast > 0.999f && slow < 0.9f, "RATE sets how fast it recovers");

    Mod1 pump, pressed;
    for (auto* u : {&pump, &pressed}) u->prepare(nordvst::fx::Mod2::kFirmwareRateHz);
    pump.set(true, Mod1::kPump, 64, 127, 0);
    pressed.set(true, Mod1::kPump, 64, 127, 0);
    float a = 0.0f, b = 0.0f;
    for (int k = 0; k < 10; ++k) {
        pressed.set(true, Mod1::kPump, 64, 127, k);
        check(run(pump, 400, &a) == run(pressed, 400, &b) && a == b, "PUMP itself takes no press");
    }
    return bad;
}

// WAH in PED: the pedal's next move takes the filter, and the last of it and RATE to move keeps it.
int checkWah() {
    using nordvst::fx::WahPedal;
    int bad = 0;
    const auto check = [&](bool ok, const char* what) {
        if (!ok) std::printf("  FAIL  WAH in PED: %s\n", what), ++bad;
    };
    constexpr int kPed = Mod1::kWahPedal;
    WahPedal p;
    check(p.rate(kPed, 40, 0, false) == 40, "RATE's position before the pedal moves");
    check(p.rate(kPed, 40, 101, false) == 101, "the pedal's once it moves");
    check(p.rate(kPed, 40, 101, false) == 101 && p.rate(kPed, 40, 0, false) == 0, "and at each move, down to 0");
    check(p.rate(kPed, 50, 0, false) == 50, "RATE moved: RATE's");
    check(p.rate(kPed, 50, 9, false) == 9, "the pedal again");
    check(p.rate(Mod1::kWah, 50, 9, false) == 50 && p.rate(Mod1::kWah, 50, 20, false) == 50, "WAH's LFO keeps RATE");
    check(p.rate(kPed, 50, 20, false) == 50, "back in PED: RATE's, the pedal held where it was");
    check(p.rate(kPed, 50, 30, true) == 50, "a RATE the pedal morphs: the Morph's alone");
    // by RATE's own law: the same words
    Mod1 rate;
    rate.prepare(48000.0);
    rate.set(true, kPed, 101, 64);
    check(rate.context()[nordvst::fx::sharc::kOrigin - 16] == nordvst::fx::sharc::w(101.0f / 128.0f), "position 101 / 128, the word the OS sends");
    return bad;
}

// Through the rack, MOD 1 then MOD 2 on layer 0: the unit's output four frames
// late, then MOD 2 on it, as the two units in a row give it.
int checkRack() {
    using nordvst::fx::Mod2;
    using nordvst::fx::Rack;
    constexpr int n = 512;
    std::vector<float> in(2 * std::size_t(n)), chain(2 * std::size_t(n));
    for (int i = 0; i < n; ++i) {
        in[std::size_t(i)] = std::sin(float(i) * 0.05f);
        in[std::size_t(n + i)] = std::cos(float(i) * 0.031f);
        chain[2 * std::size_t(i)] = in[std::size_t(i)];
        chain[2 * std::size_t(i) + 1] = in[std::size_t(n + i)];
    }
    Mod1 mod1;
    Mod2 mod2;
    // at F the rack runs its chains directly, no resampling: exactly the units'
    mod1.prepare(Mod2::kFirmwareRateHz);
    mod2.prepare(Mod2::kFirmwareRateHz);
    mod1.set(true, Mod1::kTrem + 1, 100, 127);
    mod2.set(true, Mod2::kPhaser, 90, 40);
    for (int i = 0; i + Mod1::kBlockFrames <= n; i += Mod1::kBlockFrames) {
        mod1.processBlock(chain.data() + 2 * i);
        mod2.processBlock(chain.data() + 2 * i);
    }

    Rack rack;
    rack.prepare(Mod2::kFirmwareRateHz, n);
    rack.set(0, {.mod1On = true, .mod1Type = Mod1::kTrem + 1, .mod1Rate = 100, .mod1Amount = 127,
                 .mod2On = true, .mod2Type = Mod2::kPhaser, .mod2Rate = 90, .mod2Amount = 40});
    std::vector<float> left(n, 0.0f), right(n, 0.0f);
    std::copy_n(in.data(), n, rack.layer(0).left);
    std::copy_n(in.data() + n, n, rack.layer(0).right);
    rack.process(left.data(), right.data(), n);
    int off = 0;
    for (int i = rack.latencyFrames(); i < n; ++i) {
        const int at = i - rack.latencyFrames();
        off += left[std::size_t(i)] != chain[2 * std::size_t(at)];
        off += right[std::size_t(i)] != chain[2 * std::size_t(at) + 1];
    }
    std::printf("rack, MOD 1 then MOD 2: %d of %d samples off\n", off, 2 * (n - rack.latencyFrames()));
    return off;
}

} // namespace

int main() {
    golden::flushDenormals();
    int bad = 0;
    for (const auto& c : golden::mod1_stage::kCases) bad += checkCase(c);
    bad += checkOff();
    bad += checkPump();
    bad += checkWah();
    bad += checkRack();
    std::printf("%s\n", bad ? "FAIL" : "PASS");
    return bad ? 1 : 0;
}
