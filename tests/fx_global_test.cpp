// GLOBAL through the panel: the rack's clicks on the real editor, two pianos and three SYNTH layers loaded,
// and on which layers each unit is then heard, each layer alone by the others' ON.
//
// A unit is heard on a layer when the layer alone differs from the same with LAYER EFFECTS ON off. What is
// expected is what OS v1.66 does at its own keys (run on 2026-12-16 for COMP, DELAY and REVERB): GLOBAL put on
// or off gives every layer the FX-focused layer's unit, its ON too. So where that one's unit is off, GLOBAL
// puts it off everywhere; the unit's ON, pressed next, puts it on everywhere.
//
// Needs content/piano and content/samples; exits 2 without them, like panel_audio.

#include "../source/plugin/PluginEditor.h"
#include "../source/plugin/PluginProcessor.h"
#include "../source/plugin/RackLayout.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {

namespace rack = nordvst::rack;

int failures = 0;

void check(bool ok, const std::string& what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

const std::array<std::string, 5> kLayers{"piano.a", "piano.b", "synth.a", "synth.b", "synth.c"};
const std::array<std::string, 6> kUnits{"mod1", "mod2", "amp", "comp", "delay", "reverb"};
constexpr int kFrames = 512, kWidth = 1600;

void set(NordVstProcessor& p, const std::string& id, float value) {
    auto* param = p.state().getParameter(id);
    if (param == nullptr) return check(false, "no parameter " + id);
    param->setValueNotifyingHost(param->convertTo0to1(value));
}
float get(NordVstProcessor& p, const std::string& id) { return p.state().getRawParameterValue(id)->load(); }

juce::File piano, sample;

// An instance and its editor: every layer loaded and on, every unit off, its settings strong enough to be heard.
struct Rig {
    std::unique_ptr<NordVstProcessor> p = std::make_unique<NordVstProcessor>();
    std::unique_ptr<NordVstEditor> editor;

    Rig() {
        p->setNonRealtime(true);   // a bounce: the streamed pianos wait
        for (int l = 0; l < 2; ++l) check(p->loadPiano(piano, l), "calibration: the piano");
        for (int l = 0; l < 3; ++l) check(p->loadSample(sample, l), "calibration: the sample");
        for (const auto& l : kLayers)
            for (const auto& [id, value] : std::initializer_list<std::pair<const char*, float>>{
                     {"on", 1.0f}, {"mod1.type", 1.0f}, {"mod1.amount", 1.0f}, {"mod1.rate", 0.8f}, {"mod2.type", 2.0f},
                     {"mod2.amount", 1.0f}, {"amp.type", 3.0f}, {"amp.drive", 0.8f}, {"comp.amount", 1.0f}, {"delay.mix", 0.5f},
                     {"delay.tempo", 0.9f}, {"reverb.type", 4.0f}, {"reverb.mix", 0.6f}})
                set(*p, l + "." + id, value);
        editor = std::make_unique<NordVstEditor>(*p);
        editor->setSize(kWidth, int(float(kWidth) * rack::kRackHeight / rack::kRackWidth));
    }

    void click(float x, float y, bool shift = false) {
        const float k = float(kWidth) / rack::kRackWidth;
        const juce::Point<float> at(x * k, y * k);
        const auto now = juce::Time::getCurrentTime();
        const juce::MouseEvent e{juce::Desktop::getInstance().getMainMouseSource(), at,
                                 shift ? juce::ModifierKeys(juce::ModifierKeys::shiftModifier) : juce::ModifierKeys(),
                                 juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                                 juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX,
                                 juce::MouseInputSource::defaultTiltY, editor.get(), editor.get(), now, at, now, 1, false};
        editor->mouseDown(e);
        editor->mouseUp(e);
    }
    void on(const std::string& unit, bool shift = false) {
        for (const auto& b : rack::kButtons)
            if (b.action == rack::Button::toggle && b.param == unit + ".on") return click((b.x0 + b.x1) / 2, (b.y0 + b.y1) / 2, shift);
        check(false, "no ON for " + unit);
    }
    void lamp(const std::string& param, bool word = false) {
        for (const auto& l : rack::kLamps)
            if (l.param != nullptr && l.param == param)
                return word ? click((l.label[0] + l.label[2]) / 2, (l.label[1] + l.label[3]) / 2) : click(l.x, l.y);
        check(false, "no lamp for " + param);
    }
    void global(const std::string& unit, bool word = false) { lamp("fx.global." + unit, word); }
    // FX FOCUS by PIANO's key beside the effects, or by a layer's
    void focusPiano() {
        for (const auto& b : rack::kButtons)
            if (b.action == rack::Button::pick && b.param == std::string("fx.focus") && b.option == std::string("PIANO"))
                return click((b.x0 + b.x1) / 2, (b.y0 + b.y1) / 2);
        check(false, "no FX FOCUS PIANO");
    }
    void layer(const std::string& id) {
        for (const auto& b : rack::kButtons)
            if (b.action == rack::Button::layer && b.param == id + ".on") return click((b.x0 + b.x1) / 2, (b.y0 + b.y1) / 2);
        check(false, "no key for " + id);
    }

    std::vector<float> sound() {
        p->prepareToPlay(48000.0, kFrames);
        juce::AudioBuffer<float> buffer(2, kFrames);
        std::vector<float> out;
        set(*p, "plugin.panic", 0.0f), set(*p, "plugin.panic", 1.0f);   // each time from silence
        for (int block = 0; block < 24; ++block) {
            juce::MidiBuffer midi;
            if (block == 2)
                for (int note : {48, 60, 67}) midi.addEvent(juce::MidiMessage::noteOn(1, note, 0.9f), 0);
            if (block == 16) midi.addEvent(juce::MidiMessage::allNotesOff(1), 0);
            buffer.clear();
            p->processBlock(buffer, midi);
            for (int ch = 0; ch < 2; ++ch) out.insert(out.end(), buffer.getReadPointer(ch), buffer.getReadPointer(ch) + kFrames);
        }
        return out;
    }
    // The layers heard with an effect, alone in turn: "AB ABC", a dot for one without, a dash for a silent one.
    std::string heard() {
        std::array<float, 5> was{};
        for (std::size_t l = 0; l < 5; ++l) was[l] = get(*p, kLayers[l] + ".on");
        std::string out;
        for (std::size_t l = 0; l < 5; ++l) {
            for (std::size_t k = 0; k < 5; ++k) set(*p, kLayers[k] + ".on", k == l);
            const auto now = sound();
            set(*p, "fx.on", 0.0f);
            const auto dry = sound();
            set(*p, "fx.on", 1.0f);
            float most = 0.0f, peak = 0.0f;
            for (std::size_t i = 0; i < now.size(); ++i) most = std::max(most, std::abs(now[i] - dry[i])), peak = std::max(peak, std::abs(dry[i]));
            if (l == 2) out += ' ';
            out += peak < 1.0e-4f ? '-' : most > 0.02f * peak ? "ABABC"[l] : '.';
        }
        for (std::size_t l = 0; l < 5; ++l) set(*p, kLayers[l] + ".on", was[l]);
        return out;
    }
};

// The host hands its changes over on its audio thread while the editor makes others on the message thread
// (Live does, every block). Both at once on a unit under GLOBAL froze Live on 2026-12-17: each thread held
// the parameter it was changing and waited for the other's.
void hostThread(NordVstProcessor& p) {
    set(p, "fx.global.reverb", 1.0f);
    std::atomic<bool> done{false};
    std::thread watch([&] {
        for (int i = 0; i < 200 && !done; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
        if (done) return;
        std::printf("  FAIL  the host's thread and the editor's, under GLOBAL: frozen\n");
        std::fflush(stdout);
        std::_Exit(1);
    });
    std::thread host([&] { for (int i = 0; i < 20000; ++i) set(p, "synth.c.reverb.mix", float(i % 100) / 100.0f); });
    for (int i = 0; i < 20000; ++i) set(p, "piano.a.reverb.mix", float(i % 90) / 90.0f);
    host.join();
    done = true;
    watch.join();
    check(true, "the host's thread and the editor's, under GLOBAL: both go on");

    // what the host changes is shared all the same, from the message thread
    const auto reaches = [&](const std::string& from, const std::string& id, float value, const std::string& what) {
        std::thread([&] { set(p, from + "." + id, value); }).join();
        juce::MessageManager::getInstance()->runDispatchLoopUntil(1000);
        std::string got;
        bool all = true;
        for (const auto& l : kLayers) {
            if (id.starts_with("filter") && !l.starts_with("synth")) continue;
            const float v = get(p, l + "." + id);
            got += " " + std::to_string(v), all = all && std::abs(v - value) < 1.0e-4f;
        }
        check(all, what + ":" + got);
    };
    reaches("synth.b", "reverb.mix", 0.25f, "the host's change under GLOBAL reaches every layer");
    set(p, "synth.filter.group", 1.0f);
    reaches("synth.a", "filter.freq", 0.375f, "the host's change under GROUP reaches its section");
}

}  // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI juce;
    for (const auto& f : NordVstProcessor::availablePianos())
        if (f.getFileNameWithoutExtension() == "Clavinet D6  6.1") piano = f;
    if (const auto all = NordVstProcessor::availableSamples(); !all.isEmpty()) sample = all[0];
    if (!piano.existsAsFile() || !sample.existsAsFile()) {
        std::printf("no piano or no sample\n");
        return 2;
    }
    Rig r;
    const std::string everywhere = "AB ABC", nowhere = ".. ...";
    const auto expect = [&](const std::string& unit, const std::string& what, const std::string& where) {
        const auto heard = r.heard();
        check(heard == where, unit + ", " + what + ": " + heard);
    };
    const auto reset = [&] {
        for (const auto& u : kUnits) set(*r.p, "fx.global." + u, 0.0f);
        for (const char* group : {"piano.fx.group", "synth.fx.group"}) set(*r.p, group, 0.0f);
        for (const auto& l : kLayers)
            for (const auto& u : kUnits) set(*r.p, l + "." + u + ".on", 0.0f);
    };
    for (const auto& u : kUnits) {
        reset(), r.layer("synth.b"), r.on(u);
        expect(u, "calibration: ON in SYNTH B, GROUP and GLOBAL off", ".. .B.");
        r.global(u);
        expect(u, "GLOBAL's lamp there", everywhere);
        r.layer("piano.a"), set(*r.p, "piano.a.on", 0.0f), set(*r.p, "synth.b.on", 0.0f);
        expect(u, "the focus on PIANO A, it and SYNTH B turned off", everywhere);
        r.on(u);
        r.layer("synth.c");
        expect(u, "ON from there, then the focus on SYNTH C", nowhere);
        r.on(u);
        expect(u, "ON again, from SYNTH C", everywhere);
        r.on(u, true);
        check(get(*r.p, "fx.global." + u) == 0.0f, u + ", Shift + ON puts GLOBAL off");
        expect(u, "GLOBAL off: the layers keep it", everywhere);
        reset(), r.layer("synth.b"), r.on(u), r.focusPiano(), r.global(u, true);
        expect(u, "ON in SYNTH B, the focus on PIANO, GLOBAL's word", nowhere);
        r.on(u);
        expect(u, "then ON", everywhere);
    }
    reset(), hostThread(*r.p);
    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
