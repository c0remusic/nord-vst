// A layer apart (nord-plugin ticket 25, the user's decision of 2026-12-19): on an output of its own it
// leaves the GLOBAL bus and runs its own units, GLOBAL or not; the bus, the other layers' sum, goes on
// the main output. Checked against two racks without the routing: the apart layer's output is what the
// layer renders alone with its unit its own, and the main output what the rack renders with that layer
// silent. PIANO A, whose up kernel the bus rides, and PIANO B, at the firmware's rate (no resampling)
// and at 48 kHz.

#include "fx/rack.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace {

using nordvst::fx::LayerFx;
using nordvst::fx::Rack;

constexpr int kFrames = 8192;
constexpr int kSpan = 512;

int failures = 0;
void check(bool ok, const std::string& what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

struct Out {
    std::vector<float> left = std::vector<float>(kFrames, 0.0f), right = std::vector<float>(kFrames, 0.0f);
};

float note(int layer, int i, int ch) { return 0.3f * std::sin(float(i) * (0.011f + 0.007f * float(layer) + (ch ? 0.003f : 0.0f))); }

// The rack over kFrames at `rate`, REVERB GLOBAL when `global`, each layer fed its note but those
// `silent` names; layer `apart` (-1: none) on `own`, the rest on `main`; `told`: the rack told it is apart.
void render(double rate, bool global, const std::vector<int>& silent, int apart, Out& main, Out& own, bool told = true) {
    auto rack = std::make_unique<Rack>();
    rack->prepare(rate, kSpan);
    const LayerFx fx{.delayOn = true, .delayTempo = 12000, .delayFeedback = 80, .delayMix = 70,
                     .reverbOn = true, .reverbType = nordvst::fx::Reverb::kHall, .reverbMix = 90};
    Rack::Global g{};
    g[Rack::kReverb] = global;
    rack->setGlobal(g, fx);
    for (int l = 0; l < Rack::kLayers; ++l) rack->set(l, fx);
    if (apart >= 0 && told) rack->setApart(apart, true);
    for (int at = 0; at < kFrames; at += kSpan) {
        Rack::Outputs outs;
        outs.fill({main.left.data() + at, main.right.data() + at});
        if (apart >= 0) outs[std::size_t(apart)] = {own.left.data() + at, own.right.data() + at};
        rack->process(outs, {main.left.data() + at, main.right.data() + at}, kSpan, [&](int l, Rack::Layer buffer, int count) {
            if (std::find(silent.begin(), silent.end(), l) != silent.end()) return;
            for (int i = 0; i < count; ++i) {
                buffer.left[i] += note(l, at + i, 0);
                buffer.right[i] += note(l, at + i, 1);
            }
        });
    }
}

float difference(const Out& a, const Out& b) {
    float peak = 0.0f;
    for (std::size_t i = 0; i < std::size_t(kFrames); ++i)
        peak = std::max({peak, std::abs(a.left[i] - b.left[i]), std::abs(a.right[i] - b.right[i])});
    return peak;
}
float level(const Out& a) {
    float peak = 0.0f;
    for (std::size_t i = 0; i < std::size_t(kFrames); ++i) peak = std::max({peak, std::abs(a.left[i]), std::abs(a.right[i])});
    return peak;
}

}  // namespace

int main() {
    const std::vector<int> others = {0, 1, 2, 3, 4};
    for (const double rate : {nordvst::fx::Mod2::kFirmwareRateHz, 48000.0}) {
        for (const int layer : {0, 1}) {
            const std::string at = (layer == 0 ? "PIANO A" : "PIANO B") + std::string(rate == 48000.0 ? " at 48 kHz" : " at F");
            std::vector<int> alone, without = {layer};
            for (int l : others)
                if (l != layer) alone.push_back(l);
            Out main, own, unused;
            render(rate, true, {}, layer, main, own);
            // the layer by itself, its REVERB its own; the rest under GLOBAL REVERB, the layer silent
            Out ownRef, mainRef;
            render(rate, false, alone, -1, ownRef, unused);
            render(rate, true, without, -1, mainRef, unused);
            check(level(own) > 0.05f && level(main) > 0.05f, at + ": both outputs sound");
            check(difference(own, ownRef) < 1e-6f, at + " apart: its own chain, REVERB included (" + std::to_string(difference(own, ownRef)) + ")");
            check(difference(main, mainRef) < 1e-6f, at + " apart: the main output is the GLOBAL bus without it (" + std::to_string(difference(main, mainRef)) + ")");
            // the known-bad form: an output of its own, the rack not told: under GLOBAL it stays in the bus
            // (PIANO A's output then carries the bus, PIANO B's is silent)
            Out busMain, busOwn;
            render(rate, true, {}, layer, busMain, busOwn, false);
            check(difference(busOwn, ownRef) > 1e-3f && difference(busMain, mainRef) > 1e-3f, at + ": untold, it stays in the bus");
        }
    }
    std::printf("%s\n", failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
