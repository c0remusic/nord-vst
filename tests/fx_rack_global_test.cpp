// GLOBAL on the layers' sum (ticket 23, the user's decision of 2026-12-14): a unit put GLOBAL runs
// once, on the sum of the layers, with the source layer's settings, in place of each layer's own.
// Checked word for word against a rack whose one layer is fed that sum and runs the unit itself:
// GLOBAL is block(sum), never sum(block per layer). The known-bad input is that second form, each
// layer through its own unit: AMP's drive and COMP's gain are not linear, so it must differ by more
// than rounding; for the others the rounding alone fails the word-for-word match (seen red with
// GLOBAL left off: every case FAIL, 1.2e-7 .. 0.40 from block(sum)).

#include "fx/rack.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

namespace {

using nordvst::fx::LayerFx;
using nordvst::fx::Rack;

constexpr int kFrames = 16384;
constexpr double kRate = nordvst::fx::Mod2::kFirmwareRateHz;   // at F the chains run on the frames as given

struct Out {
    std::vector<float> left = std::vector<float>(kFrames, 0.0f), right = std::vector<float>(kFrames, 0.0f);
};

// Two layers' notes, loud enough to drive the amp: PIANO A, and SYNTH A or PIANO B.
float piano(int i, int ch) { return 0.6f * std::sin(float(i) * (ch ? 0.021f : 0.017f)); }
float second(int i, int ch) { return 0.5f * std::sin(float(i) * (ch ? 0.093f : 0.071f) + 1.0f); }

// The rack over kFrames, `global` its GLOBAL units, `fx` every layer's settings and the source's;
// `summed` feeds layer 0 both notes and the other layers nothing, else layer `other` the second.
Out render(const Rack::Global& global, const LayerFx& fx, bool summed, int other = Rack::kSynth) {
    auto rack = std::make_unique<Rack>();   // too big for the stack
    rack->prepare(kRate, kFrames);
    rack->setGlobal(global, fx);
    for (int l = 0; l < Rack::kLayers; ++l) rack->set(l, fx);
    for (int i = 0; i < kFrames; ++i) {
        rack->layer(0).left[i] = summed ? piano(i, 0) + second(i, 0) : piano(i, 0);
        rack->layer(0).right[i] = summed ? piano(i, 1) + second(i, 1) : piano(i, 1);
        if (!summed) {
            rack->layer(other).left[i] = second(i, 0);
            rack->layer(other).right[i] = second(i, 1);
        }
    }
    Out out;
    rack->process(out.left.data(), out.right.data(), kFrames);
    return out;
}

float peakDifference(const Out& a, const Out& b) {
    float peak = 0.0f;
    for (int i = 0; i < kFrames; ++i)
        peak = std::max({peak, std::abs(a.left[std::size_t(i)] - b.left[std::size_t(i)]),
                         std::abs(a.right[std::size_t(i)] - b.right[std::size_t(i)])});
    return peak;
}

}  // namespace

int main() {
    using nordvst::fx::Amp;
    using nordvst::fx::Mod1;
    using nordvst::fx::Mod2;
    using nordvst::fx::Reverb;
    struct Case {
        const char* name;
        Rack::Unit unit;
        LayerFx fx;
        bool nonLinear;   // the known-bad form, a unit per layer, differs
    };
    const Case cases[] = {
        {"MOD 1 TREM", Rack::kMod1, {.mod1On = true, .mod1Type = Mod1::kTrem + 1, .mod1Rate = 100, .mod1Amount = 127}, false},
        {"MOD 2 PHASER", Rack::kMod2, {.mod2On = true, .mod2Type = Mod2::kPhaser, .mod2Rate = 90, .mod2Amount = 80}, false},
        {"AMP TWIN", Rack::kAmp, {.ampOn = true, .ampModel = Amp::kTwin, .ampDrive = 64}, true},
        {"COMP", Rack::kComp, {.compOn = true, .compAmount = 127}, true},
        {"DELAY", Rack::kDelay, {.delayOn = true, .delayTempo = 16000, .delayFeedback = 90, .delayMix = 90}, false},
        {"REVERB HALL", Rack::kReverb, {.reverbOn = true, .reverbType = Reverb::kHall, .reverbMix = 100}, false},
    };
    int bad = 0;
    for (const auto& c : cases) {
        Rack::Global global{};
        global[std::size_t(c.unit)] = true;
        const Out sum = render(global, c.fx, false);    // GLOBAL: the unit on the sum
        const Out reference = render({}, c.fx, true);   // block(sum): one layer fed the sum
        const Out perLayer = render({}, c.fx, false);   // sum(block per layer)
        const float off = peakDifference(sum, reference), apart = peakDifference(perLayer, reference);
        const float level = peakDifference(reference, Out{});   // a silent unit would match anything
        const bool ok = level > 0.01f && off == 0.0f && (!c.nonLinear || apart > 1.0e-3f);
        std::printf("  %s  %s GLOBAL: %g from block(sum) (peak %g); a unit per layer %g from it\n", ok ? "ok  " : "FAIL",
                    c.name, double(off), double(level), double(apart));
        bad += !ok;
        const float offB = peakDifference(render(global, c.fx, false, 1), reference);   // PIANO B's note
        if (offB != 0.0f) std::printf("  FAIL  %s GLOBAL with PIANO B: %g from block(sum)\n", c.name, double(offB));
        bad += offB != 0.0f;
    }
    // takeReduction: a layer's own COMP moves that layer's alone, the GLOBAL one every layer's; taken once
    for (const bool shared : {false, true}) {
        auto rack = std::make_unique<Rack>();
        rack->prepare(kRate, kFrames);
        const LayerFx on{.compOn = true, .compAmount = 127};
        Rack::Global global{};
        global[Rack::kComp] = shared;
        rack->setGlobal(global, on);
        rack->set(0, on);
        for (int i = 0; i < kFrames; ++i)
            for (int l = 0; l < 2; ++l) rack->layer(l).left[i] = rack->layer(l).right[i] = piano(i, 0);
        Out out;
        rack->process(out.left.data(), out.right.data(), kFrames);
        const float own = rack->takeReduction(0), other = rack->takeReduction(1), again = rack->takeReduction(0);
        const bool ok = own > 0.5f && (shared ? other == own : other == 0.0f) && again == 0.0f;
        std::printf("  %s  COMP%s: PIANO A reduced by %g, B by %g, then %g\n", ok ? "ok  " : "FAIL",
                    shared ? " GLOBAL" : "", double(own), double(other), double(again));
        bad += !ok;
    }
    std::printf("%s\n", bad ? "FAIL" : "PASS");
    return bad ? 1 : 0;
}
