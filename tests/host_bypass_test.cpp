// The host's bypass (processBlockBypassed) silences the plugin and nothing else: what the MIDI does during it
// holds after it, as with the panel's own BYPASS. JUCE's default drops the block, MIDI and all, so a key let
// go there stayed down for ever.
//
// Each script runs on three instances: one never bypassed, one the host bypasses, one with BYPASS lit over
// the same blocks. Once the sound is back the bypassed ones play what the first does.
//
// Needs content/piano and content/samples; exits 2 without them, like panel_audio.

#include "../source/plugin/PluginProcessor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

void set(NordVstProcessor& p, const std::string& id, float value) {
    auto* param = p.state().getParameter(id);
    if (param == nullptr) return check(false, "no parameter " + id);
    param->setValueNotifyingHost(param->convertTo0to1(value));
}

constexpr int kFrames = 256;
// The blocks bypassed, the first compared after them (the gain is back), and the script's end, 1.7 s later.
constexpr int kFrom = 40, kTo = 80, kBack = 120, kEnd = 400;

struct Event {
    int block;
    juce::MidiMessage message;
    bool panic = false;   // PANIC pressed instead
};
const auto kPanic = [](int block) { return Event{block, {}, true}; };
juce::MidiMessage on(int note) { return juce::MidiMessage::noteOn(1, note, 0.8f); }
juce::MidiMessage off(int note) { return juce::MidiMessage::noteOff(1, note); }
juce::MidiMessage cc(int number, int value) { return juce::MidiMessage::controllerEvent(1, number, value); }
juce::MidiMessage bend(int value) { return juce::MidiMessage::pitchWheel(1, value); }   // 8192 at rest

enum class Bypass { none, host, panel };

// The left channel of the script's blocks.
std::vector<float> play(NordVstProcessor& p, const std::vector<Event>& script, Bypass how) {
    p.prepareToPlay(48000.0, kFrames);
    juce::AudioBuffer<float> buffer(2, kFrames);
    std::vector<float> out;
    for (int block = 0; block < kEnd; ++block) {
        const bool now = block >= kFrom && block < kTo;
        if (how == Bypass::panel && (block == kFrom || block == kTo)) set(p, "plugin.bypass", now);
        juce::MidiBuffer midi;
        for (const auto& e : script)
            if (e.block == block) {
                if (e.panic) set(p, "plugin.panic", 0.0f), set(p, "plugin.panic", 1.0f);
                else midi.addEvent(e.message, 70);
            }
        for (int ch = 0; ch < 2; ++ch) std::fill_n(buffer.getWritePointer(ch), kFrames, 1.0f);   // a host's leftovers
        if (now && how == Bypass::host) p.processBlockBypassed(buffer, midi);
        else p.processBlock(buffer, midi);
        out.insert(out.end(), buffer.getReadPointer(0), buffer.getReadPointer(0) + kFrames);
    }
    return out;
}

// The highest sample of blocks `from` to `to`, and the widest step between two.
float peakOf(const std::vector<float>& sound, int from, int to) {
    float peak = 0.0f;
    for (int i = from * kFrames; i < to * kFrames; ++i) peak = std::max(peak, std::abs(sound[std::size_t(i)]));
    return peak;
}
float stepOf(const std::vector<float>& sound, int from, int to) {
    float step = 0.0f;
    for (int i = from * kFrames; i < to * kFrames; ++i) step = std::max(step, std::abs(sound[std::size_t(i)] - sound[std::size_t(i) - 1]));
    return step;
}
float apart(const std::vector<float>& a, const std::vector<float>& b, int from) {
    float most = 0.0f;
    for (std::size_t i = std::size_t(from * kFrames); i < a.size(); ++i) most = std::max(most, std::abs(a[i] - b[i]));
    return most;
}

struct Script {
    const char* name;
    std::vector<Event> events;
    bool silent, silentUnderHold;   // after the bypass nothing is held: without KB HOLD, and with it
};
const std::vector<Script> kScripts = {
    {"two keys let go", {{2, on(60)}, {2, on(64)}, {50, off(60)}, {60, off(64)}}, true, false},
    {"the pedal let go", {{2, cc(64, 127)}, {3, on(60)}, {50, off(60)}, {60, cc(64, 0)}}, true, false},
    {"all notes off", {{2, on(60)}, {3, on(64)}, {50, juce::MidiMessage::allNotesOff(1)}}, true, true},
    {"a key held through, a key pressed and held, one pressed and let go, the wheel",
     {{2, on(60)}, {50, on(67)}, {52, on(72)}, {60, off(72)}, {61, cc(1, 127)}, {300, juce::MidiMessage::allNotesOff(1)}, {399, cc(1, 0)}}, false, false},
    {"the pitch wheel let go, then moved and let go",
     {{2, on(60)}, {5, bend(16383)}, {50, bend(8192)}, {55, bend(0)}, {65, bend(8192)}, {300, juce::MidiMessage::allNotesOff(1)}}, false, false},
    {"PANIC", {{2, cc(64, 127)}, {3, on(60)}, {3, on(64)}, {50, off(64)}, kPanic(55)}, true, true},
    {"PANIC, then a key pressed and held", {{2, on(60)}, kPanic(50), {55, on(67)}, {300, juce::MidiMessage::allNotesOff(1)}}, false, false},
};

struct Layer {
    const char* name;
    std::string id;   // piano.a, synth.b
    std::vector<std::pair<std::string, float>> settings;
    bool held = false;   // KB HOLD keeps what is let go
};
const std::vector<Layer> kLayers = {
    {"PIANO A", "piano.a", {}},
    {"PIANO B", "piano.b", {}},
    {"SYNTH A", "synth.a", {}},
    {"SYNTH B", "synth.b", {}},
    {"SYNTH C", "synth.c", {}},
    {"SYNTH A, ANALOG", "synth.a", {{"synth.a.mode", 1.0f}}},
    {"SYNTH A, ARP RUN", "synth.a", {{"synth.a.arp.run", 1.0f}}},
    {"SYNTH A, KB HOLD", "synth.a", {{"synth.kb.hold", 1.0f}}, true},
};

void layer(const Layer& l, const juce::File& piano, const juce::File& sample) {
    std::array<std::unique_ptr<NordVstProcessor>, 3> p;   // one a Bypass: each plays every script
    for (auto& q : p) {
        q = std::make_unique<NordVstProcessor>();
        q->setNonRealtime(true);   // a bounce: the streamed pianos wait
        for (const char* id : {"piano.a", "piano.b", "synth.a", "synth.b", "synth.c"}) set(*q, std::string(id) + ".on", id == l.id);
        if (l.id.starts_with("piano")) check(q->loadPiano(piano, l.id == "piano.b"), "calibration: the piano");
        else check(q->loadSample(sample, l.id.back() - 'a'), "calibration: the sample");
        for (const auto& [id, value] : l.settings) set(*q, id, value);
        set(*q, l.id + ".level", 1.0f), set(*q, l.id + ".pedal.pstick", 1.0f);
        if (l.id.starts_with("synth")) set(*q, l.id + ".release", 0.3f);   // out well before the end
        q->setMorphDepth(nordvst::panel::MorphSource::wheel, juce::String(l.id) + ".level", -0.5f);
    }
    for (const auto& s : kScripts) {
        const auto plain = play(*p[0], s.events, Bypass::none);
        const auto host = play(*p[1], s.events, Bypass::host);
        const auto panel = play(*p[2], s.events, Bypass::panel);
        const std::string what = std::string(l.name) + ", " + s.name + ": ";
        const bool silent = l.held ? s.silentUnderHold : s.silent;
        check(peakOf(plain, kFrom, kFrom + 10) > 1.0e-3f
                  && (silent ? peakOf(plain, kEnd - 100, kEnd) < 1.0e-4f : peakOf(plain, 290, 300) > 1.0e-3f),
              "calibration: " + what + "sounds as the bypass begins, and after it what is held");
        if (silent) check(peakOf(host, kEnd - 100, kEnd) < 1.0e-4f, what + "no key stays down");
        check(apart(host, plain, kBack) < 1.0e-5f,
              what + "then as if never bypassed, " + std::to_string(apart(host, plain, kBack)) + " apart");
        check(peakOf(host, kFrom + 20, kTo) < 1.0e-4f, what + "silent meanwhile, " + std::to_string(peakOf(host, kFrom + 20, kTo)));
        check(stepOf(host, kTo, kBack) <= 1.1f * std::max(stepOf(plain, kTo, kBack), 1.0e-4f), what + "no click as it ends");
        check(host == panel, what + "BYPASS does the same, word for word");
    }
}

}  // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI juce;
    std::printf("the host's bypass\n");
    juce::File piano;
    for (const auto& f : NordVstProcessor::availablePianos())
        if (f.getFileNameWithoutExtension() == "Clavinet D6  6.1") piano = f;
    const auto samples = NordVstProcessor::availableSamples();
    if (!piano.existsAsFile() || samples.isEmpty()) {
        std::printf("  content/piano lacks the Clavinet, or content/samples is empty\n");
        return 2;
    }
    for (const auto& l : kLayers) layer(l, piano, samples.getFirst());
    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
