// MASTER LEVEL acts after the sum, as on the Stage 4 (source/fx/master.h): the render at half is the
// render at full times the knob's gain, sample by sample, whatever the effects do; a change glides by
// the firmware's pole from the sample it arrives at; a prepare or a state load starts on the value.
// Seen failing on MASTER in the layers' gain ahead of the effects, as it was: 0.26 to 0.8 of the peak off.
//
// Needs content/samples and content/piano, as host_bypass_test does.

#include "../source/plugin/PluginProcessor.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

int failures = 0;
void check(bool ok, const std::string& what) {
    if (ok) return;
    ++failures;
    std::printf("  FAIL  %s\n", what.c_str());
}

constexpr int kFrames = 512;
constexpr int kBlocks = 80;
constexpr int kChange = 40;   // the block a change arrives in
#include "master_taper_cases.inc"
const double kHalf = std::bit_cast<float>(kTaper[64]);   // the firmware's gain at half

using Settings = std::vector<std::pair<std::string, float>>;
void set(NordVstProcessor& p, const std::string& id, float value) {
    auto* param = p.state().getParameter(id);
    check(param != nullptr, "calibration: the parameter " + id);
    if (param) param->setValueNotifyingHost(value);
}

struct Rendered {
    std::vector<float> left, right;
    std::array<float, 5> peaks{};
};

struct Sound {
    const char* name;
    bool piano;
    Settings settings;
};
// AMP at DRIVE full into COMP, then the units every layer has; the last with every unit GLOBAL.
const Settings kDriven = {{"amp.on", 1.0f}, {"amp.type", 0.6f}, {"amp.drive", 1.0f}, {"comp.on", 1.0f}, {"comp.amount", 1.0f},
                          {"delay.on", 1.0f}, {"delay.analog", 1.0f}, {"reverb.on", 1.0f}};
const std::vector<Sound> kSounds = {
    {"SYNTH A, effects off", false, {}},
    {"SYNTH A, AMP and COMP", false, kDriven},
    {"PIANO A, AMP and COMP", true, kDriven},
    {"PIANO A, every unit GLOBAL", true, kDriven},
};

juce::File piano, sample;

std::unique_ptr<NordVstProcessor> make(const Sound& s, float master) {
    auto p = std::make_unique<NordVstProcessor>();
    p->setNonRealtime(true);   // the streamed piano waits
    const std::string layer = s.piano ? "piano.a" : "synth.a";
    check(s.piano ? p->loadPiano(piano, 0) : p->loadSample(sample, 0), "calibration: the sound");
    for (const char* id : {"piano.a", "piano.b", "synth.a", "synth.b", "synth.c"}) set(*p, std::string(id) + ".on", id == layer);
    set(*p, "fx.focus", s.piano ? 0.0f : 1.0f);
    for (const auto& [id, value] : s.settings) set(*p, layer + "." + id, value);
    if (std::string(s.name).ends_with("GLOBAL"))
        for (const char* unit : {"mod1", "mod2", "amp", "comp", "delay", "reverb"}) set(*p, std::string("fx.global.") + unit, 1.0f);
    set(*p, "master.level", master);
    return p;
}

// A chord held, `before` called ahead of block kChange, `midi` added to that block.
Rendered play(NordVstProcessor& p, double rate, const std::function<void()>& before = {}, const juce::MidiBuffer& midi = {}) {
    p.prepareToPlay(rate, kFrames);
    Rendered out;
    juce::AudioBuffer<float> buffer(2, kFrames);
    for (int block = 0; block < kBlocks; ++block) {
        juce::MidiBuffer events;
        if (block == 0)
            for (int note : {48, 55, 64}) events.addEvent(juce::MidiMessage::noteOn(1, note, 1.0f), 0);
        if (block == kChange) {
            if (before) before();
            events.addEvents(midi, 0, kFrames, 0);
        }
        p.processBlock(buffer, events);
        out.left.insert(out.left.end(), buffer.getReadPointer(0), buffer.getReadPointer(0) + kFrames);
        out.right.insert(out.right.end(), buffer.getReadPointer(1), buffer.getReadPointer(1) + kFrames);
    }
    for (int l = 0; l < int(out.peaks.size()); ++l) out.peaks[std::size_t(l)] = p.takeLayerPeak(l);
    return out;
}

float peakOf(const std::vector<float>& x, std::size_t from = 0) {
    float peak = 0.0f;
    for (std::size_t i = from; i < x.size(); ++i) peak = std::max(peak, std::abs(x[i]));
    return peak;
}

// The furthest `got` is from `full` times gain(sample), in parts of `full`'s peak.
double apart(const Rendered& got, const Rendered& full, const std::function<double(std::size_t)>& gain) {
    double most = 0.0;
    for (std::size_t i = 0; i < full.left.size(); ++i) {
        const double g = gain(i);
        most = std::max({most, std::abs(got.left[i] - g * full.left[i]), std::abs(got.right[i] - g * full.right[i])});
    }
    return most / std::max(peakOf(full.left), peakOf(full.right));
}

// From 1 to half, the pole's first step at sample `from`: 0.995 each four frames at F, at any host rate.
// The four are the port's own (master.h): this holds the start and the host rate, not them.
std::function<double(std::size_t)> glide(std::size_t from, double rate) {
    return [=](std::size_t i) {
        if (i < from) return 1.0;
        return kHalf + (1.0 - kHalf) * std::pow(0.995, double(i + 1 - from) * 43402.34375 / 4.0 / rate);
    };
}

constexpr double kTight = 2.0e-6;

}  // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI juce;
    for (const auto& f : NordVstProcessor::availablePianos())
        if (f.getFileNameWithoutExtension() == "Clavinet D6  6.1") piano = f;
    const auto samples = NordVstProcessor::availableSamples();
    if (!piano.existsAsFile() || samples.isEmpty()) {
        std::printf("  content/piano lacks the Clavinet, or content/samples is empty\n");
        return 2;
    }
    sample = samples.getFirst();
    const std::size_t changed = std::size_t(kChange * kFrames);

    // Half is full times the knob's gain from the first sample: no effect hears MASTER, and the first
    // block after a prepare is on the value.
    for (const auto& s : kSounds) {
        const auto full = play(*make(s, 1.0f), 48000.0);
        const auto half = play(*make(s, 0.5f), 48000.0);
        const double off = apart(half, full, [](std::size_t) { return kHalf; });
        std::printf("  %s: half against full times the knob's gain, %.2g of the peak\n", s.name, off);
        check(peakOf(full.left) > 1.0e-3f, std::string("calibration: sounds, ") + s.name);
        check(off < kTight, std::string("MASTER at half is the knob's gain on the sum, ") + s.name);
        check(full.peaks[s.piano ? 0 : 2] > 1.0e-3f, std::string("calibration: the layer's meter reads, ") + s.name);
        check(half.peaks == full.peaks, std::string("the layers' level meters stand before MASTER, ") + s.name);
        check(peakOf(play(*make(s, 0.0f), 48000.0).left) == 0.0f, std::string("MASTER at 0 is silence, ") + s.name);
    }

    // A change glides from the sample it arrives at, as long at every host rate.
    const Sound& s = kSounds[1];
    for (const double rate : {44100.0, 48000.0, 96000.0}) {
        const std::string at = " at " + std::to_string(int(rate));
        const auto full = play(*make(s, 1.0f), rate);
        const auto p = make(s, 1.0f);
        const auto knob = play(*p, rate, [&] { set(*p, "master.level", 0.5f); });
        const double off = apart(knob, full, glide(changed, rate));
        check(off < kTight, "MASTER turned glides by the firmware's pole" + at + ", " + std::to_string(off));
        check(apart(knob, full, glide(changed + 48, rate)) > 10.0 * kTight, "calibration: 48 samples late is seen" + at);

        // MORPH: the wheel inside a block; the reference has the wheel too
        juce::MidiBuffer wheel;
        wheel.addEvent(juce::MidiMessage::controllerEvent(1, 1, 127), 100);
        const auto still = play(*make(s, 1.0f), rate, {}, wheel);
        const auto q = make(s, 1.0f);
        q->setMorphDepth(nordvst::panel::MorphSource::wheel, "master.level", -0.5f);
        const double morphed = apart(play(*q, rate, {}, wheel), still, glide(changed + 100, rate));
        check(morphed < kTight, "MORPH moves MASTER from the wheel's own sample" + at + ", " + std::to_string(morphed));
    }

    // Back at full, the sound is the untouched one to the bit.
    {
        const auto full = play(*make(s, 1.0f), 48000.0);
        const auto p = make(s, 0.5f);
        const auto back = play(*p, 48000.0, [&] { set(*p, "master.level", 1.0f); });
        check(std::equal(full.left.end() - 5 * kFrames, full.left.end(), back.left.end() - 5 * kFrames),
              "MASTER back at full leaves the sound as it was, to the bit");
    }

    // A state loaded while it plays: on its MASTER from the next sample.
    {
        juce::MemoryBlock loud, soft;
        make(s, 1.0f)->getStateInformation(loud);
        make(s, 0.5f)->getStateInformation(soft);
        const auto load = [&](const juce::MemoryBlock& state) {
            const auto p = make(s, 1.0f);
            return play(*p, 48000.0, [&] { p->setStateInformation(state.getData(), int(state.getSize())); });
        };
        const auto full = load(loud);
        check(peakOf(full.left, changed) > 1.0e-3f, "calibration: the notes play on over the load");
        const double off = apart(load(soft), full, [&](std::size_t i) { return i < changed ? 1.0 : kHalf; });
        check(off < kTight, "a state's MASTER holds from the first block after the load, " + std::to_string(off));
    }

    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
