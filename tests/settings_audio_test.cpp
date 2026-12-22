// The settings page in the plugin (nord-plugin ticket 25): a layer plays its MIDI channel alone, and
// hears its pedals (PUMP's too), ALL NOTES OFF, pitch wheel and Morph sources alone, the
// pedals at CC 67 and 66 do what their roles say (Una Corda, Sostenuto, Pump, Off), a layer apart sounds on its
// own bus and not on the main one, the project keeps its settings and a program does not, and the
// settings for every instance live in their file.
//
// Needs content/piano and content/samples, as master_level_test does.

#include "../source/plugin/PluginProcessor.h"
#include "temp_folder.h"

#include <algorithm>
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

constexpr int kFrames = 512;
juce::File piano, sample;

void set(NordVstProcessor& p, const std::string& id, float value) {
    auto* param = p.state().getParameter(id);
    check(param != nullptr, "calibration: the parameter " + id);
    if (param) param->setValueNotifyingHost(value);
}

// PIANO A and SYNTH A on, the other layers off, the effects off.
std::unique_ptr<NordVstProcessor> make() {
    auto p = std::make_unique<NordVstProcessor>();
    p->setNonRealtime(true);
    check(p->loadPiano(piano, 0) && p->loadSample(sample, 0), "calibration: the sounds");
    for (const char* id : {"piano.a", "piano.b", "synth.a", "synth.b", "synth.c"})
        set(*p, std::string(id) + ".on", std::string(id) == "piano.a" || std::string(id) == "synth.a");
    return p;
}

struct Played {
    float main = 0.0f, own = 0.0f;   // peaks, from block `from` on
    std::array<float, 5> layers{};   // each layer's meter, over every block
};

// `blocks` blocks, `events(block)` the MIDI of each; `channels`: the buffer's (2, or 12 with the layers' buses).
template <class Events>
Played play(NordVstProcessor& p, int blocks, Events&& events, int from = 0, int channels = 2) {
    p.prepareToPlay(48000.0, kFrames);
    Played out;
    juce::AudioBuffer<float> buffer(channels, kFrames);
    for (int block = 0; block < blocks; ++block) {
        juce::MidiBuffer midi;
        events(block, midi);
        p.processBlock(buffer, midi);
        if (block < from) continue;
        for (int c = 0; c < channels; ++c)
            for (int i = 0; i < kFrames; ++i) (c < 2 ? out.main : out.own) = std::max(c < 2 ? out.main : out.own, std::abs(buffer.getSample(c, i)));
    }
    for (int l = 0; l < 5; ++l) out.layers[std::size_t(l)] = p.takeLayerPeak(l);
    return out;
}

}  // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI juce;
    // the settings for every instance in a file of the test's own, never the user's
    const TempFolder temp("nordvst_settings_audio");
    const auto file = juce::File(temp.path.wstring().c_str()).getChildFile("settings.xml");
    NordVstProcessor::setSettingsFile(file);
    for (const auto& f : NordVstProcessor::availablePianos())
        if (f.getFileNameWithoutExtension() == "Clavinet D6  6.1") piano = f;
    const auto samples = NordVstProcessor::availableSamples();
    if (!piano.existsAsFile() || samples.isEmpty()) {
        std::printf("  content/piano lacks the Clavinet, or content/samples is empty\n");
        return 2;
    }
    sample = samples.getFirst();

    std::printf("MIDI channels\n");
    {
        const auto note = [](int channel) {
            return [channel](int block, juce::MidiBuffer& m) {
                if (block == 0) m.addEvent(juce::MidiMessage::noteOn(channel, 60, 1.0f), 0);
            };
        };
        auto p = make();
        const auto all = play(*p, 20, note(5));
        check(all.layers[0] > 1e-3f && all.layers[2] > 1e-3f, "on All, both layers play channel 5");
        nordvst::settings::Project s;
        s.channel[0] = 2;   // PIANO A
        s.channel[2] = 3;   // SYNTH A
        p->setProjectSettings(s);
        const auto two = play(*p, 20, note(2));
        check(two.layers[0] > 1e-3f && two.layers[2] == 0.0f, "channel 2: PIANO A alone");
        const auto three = play(*p, 20, note(3));
        check(three.layers[0] == 0.0f && three.layers[2] > 1e-3f, "channel 3: SYNTH A alone");
        const auto five = play(*p, 20, note(5));
        check(five.main == 0.0f, "channel 5: neither");
        // a key-up on another channel lets go of nothing
        const auto held = play(*p, 60, [](int block, juce::MidiBuffer& m) {
            if (block == 0) m.addEvent(juce::MidiMessage::noteOn(2, 60, 1.0f), 0);
            if (block == 1) m.addEvent(juce::MidiMessage::noteOff(3, 60), 0);
        }, 40);
        const auto let = play(*p, 60, [](int block, juce::MidiBuffer& m) {
            if (block == 0) m.addEvent(juce::MidiMessage::noteOn(2, 60, 1.0f), 0);
            if (block == 1) m.addEvent(juce::MidiMessage::noteOff(2, 60), 0);
        }, 40);
        check(held.main > 4.0f * let.main, "a key-up on channel 3 leaves channel 2's note sounding");
        // a layer's channel changed while its key is down: the key-up of the channel it was struck on still ends it
        nordvst::settings::Project onTwo;
        onTwo.channel[0] = 2;
        onTwo.channel[2] = 3;   // SYNTH A out of the way
        p->setProjectSettings({});
        const auto moved = play(*p, 60, [&](int block, juce::MidiBuffer& m) {
            if (block == 0) m.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
            if (block == 1) p->setProjectSettings(onTwo), m.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
        }, 40);
        check(moved.main <= let.main, "a key down when its layer's channel changes still lets go");
        p->setProjectSettings(onTwo);
        const auto movedBack = play(*p, 60, [&](int block, juce::MidiBuffer& m) {
            if (block == 0) m.addEvent(juce::MidiMessage::noteOn(2, 60, 1.0f), 0);
            if (block == 1) p->setProjectSettings({}), m.addEvent(juce::MidiMessage::noteOff(3, 60), 0);
        }, 40);
        check(movedBack.main > 4.0f * let.main, "and a key-up on another channel does not, even on All since");
    }

    std::printf("pedals\n");
    {
        // PIANO A alone: a note let go at block 1, the sostenuto pedal (CC 66) down at block 0 after it
        const auto sostenuto = [](bool pedal, bool lift) {
            return [=](int block, juce::MidiBuffer& m) {
                if (block == 0) m.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
                if (block == 0 && pedal) m.addEvent(juce::MidiMessage::controllerEvent(1, 66, 127), 10);
                if (block == 0) m.addEvent(juce::MidiMessage::noteOn(1, 64, 1.0f), 20);   // after the press: not held
                if (block == 1) m.addEvent(juce::MidiMessage::noteOff(1, 60), 0), m.addEvent(juce::MidiMessage::noteOff(1, 64), 0);
                if (block == 30 && lift) m.addEvent(juce::MidiMessage::controllerEvent(1, 66, 0), 0);
            };
        };
        auto p = make();
        set(*p, "synth.a.on", 0.0f);
        const auto free = play(*p, 60, sostenuto(false, false), 25);
        const auto held = play(*p, 60, sostenuto(true, false), 25);
        const auto lifted = play(*p, 90, sostenuto(true, true), 70);
        std::printf("    late peak: free %.2e, held %.2e, lifted %.2e\n", double(free.main), double(held.main), double(lifted.main));
        check(held.main > 4.0f * free.main, "SOSTENUTO holds the key down at its press");
        check(lifted.main < held.main / 4.0f, "and lets it go when it lifts");
        // its role changed to Off under the pedal: the release still lets go of what the press held
        const auto changed = play(*p, 90, [&](int block, juce::MidiBuffer& m) {
            sostenuto(true, true)(block, m);
            if (block == 20) {
                auto g = NordVstProcessor::globalSettings();
                g.middle = nordvst::settings::Role::off;
                NordVstProcessor::setGlobalSettings(g);
            }
        }, 70);
        NordVstProcessor::setGlobalSettings({});
        check(changed.main < held.main / 4.0f, "a role changed under the pedal still lets go at its release");
        // a key struck again on channel 2, then let go on channel 1 first: up on both for SOSTENUTO, which
        // holds it no more when it goes down, nor its press on channel 1 after
        const auto restruck = [](bool pedal) {
            return [=](int block, juce::MidiBuffer& m) {
                if (block == 0) m.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0), m.addEvent(juce::MidiMessage::noteOn(2, 60, 1.0f), 10);
                if (block == 1) m.addEvent(juce::MidiMessage::noteOff(1, 60), 0), m.addEvent(juce::MidiMessage::noteOff(2, 60), 10);
                if (block == 2 && pedal) m.addEvent(juce::MidiMessage::controllerEvent(1, 66, 127), 0);
                if (block == 3) m.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
                if (block == 4) m.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
            };
        };
        const auto restruckHeld = play(*p, 60, restruck(true), 30), restruckFree = play(*p, 60, restruck(false), 30);
        std::printf("    struck again: held %.2e, free %.2e\n", double(restruckHeld.main), double(restruckFree.main));
        check(restruckHeld.main <= 2.0f * restruckFree.main, "a key let go on its other channel is not held by SOSTENUTO");

        // UNA CORDA (CC 67): the note under 0.76; with the pedal's role Off, as without it
        const auto soft = [](bool pedal) {
            return [=](int block, juce::MidiBuffer& m) {
                if (block == 0 && pedal) m.addEvent(juce::MidiMessage::controllerEvent(1, 67, 127), 0);
                if (block == 0) m.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 1);
            };
        };
        const auto loud = play(*p, 10, soft(false));
        const auto quiet = play(*p, 10, soft(true));
        const double ratio = double(quiet.main / loud.main);
        std::printf("    una corda: %.4f of the level\n", ratio);
        check(std::abs(ratio - double(nordvst::pedals::kUnaCorda)) < 0.01, "UNA CORDA: the note at 0.76 of its level");
        auto g = NordVstProcessor::globalSettings();
        g.left = nordvst::settings::Role::off;
        NordVstProcessor::setGlobalSettings(g);
        const auto off = play(*p, 10, soft(true));
        check(std::abs(off.main / loud.main - 1.0f) < 1e-4f, "its role Off: the pedal does nothing");
        NordVstProcessor::setGlobalSettings({});

        // each pedal reaches the layers of its channel alone, as a note does: PIANO A on channel 2
        nordvst::settings::Project onTwo;
        onTwo.channel[0] = 2;
        p->setProjectSettings(onTwo);
        const auto sustained = [](int pedalChannel) {
            return [=](int block, juce::MidiBuffer& m) {
                if (block == 0) m.addEvent(juce::MidiMessage::controllerEvent(pedalChannel, 64, 127), 0);
                if (block == 0) m.addEvent(juce::MidiMessage::noteOn(2, 60, 1.0f), 1);
                if (block == 1) m.addEvent(juce::MidiMessage::noteOff(2, 60), 0);
                if (block == 59) m.addEvent(juce::MidiMessage::controllerEvent(pedalChannel, 64, 0), kFrames - 1);
            };
        };
        const auto sustainTwo = play(*p, 60, sustained(2), 25);
        const auto sustainThree = play(*p, 60, sustained(3), 25);
        check(sustainTwo.main > 4.0f * sustainThree.main, "SUSTAIN on channel 2 holds PIANO A's note, on channel 3 not");
        const auto allOff = [](int channel) {
            return [=](int block, juce::MidiBuffer& m) {
                if (block == 0) m.addEvent(juce::MidiMessage::noteOn(2, 60, 1.0f), 0);
                if (block == 1) m.addEvent(juce::MidiMessage::allNotesOff(channel), 0);
            };
        };
        const auto allOffTwo = play(*p, 60, allOff(2), 25), allOffThree = play(*p, 60, allOff(3), 25);
        std::printf("    all notes off: channel 2 %.2e, channel 3 %.2e\n", double(allOffTwo.main), double(allOffThree.main));
        check(allOffThree.main > 2.0f * allOffTwo.main, "ALL NOTES OFF on channel 2 ends PIANO A's note, on channel 3 not");
        const auto onChannel = [](int pedalChannel) {
            return [=](int block, juce::MidiBuffer& m) {
                if (block == 0) m.addEvent(juce::MidiMessage::noteOn(2, 60, 1.0f), 0);
                if (block == 0) m.addEvent(juce::MidiMessage::controllerEvent(pedalChannel, 66, 127), 10);
                if (block == 1) m.addEvent(juce::MidiMessage::noteOff(2, 60), 0);
                if (block == 59) m.addEvent(juce::MidiMessage::controllerEvent(pedalChannel, 66, 0), kFrames - 1);
            };
        };
        const auto sostenutoTwo = play(*p, 60, onChannel(2), 25);
        const auto sostenutoThree = play(*p, 60, onChannel(3), 25);
        check(sostenutoTwo.main > 4.0f * sostenutoThree.main, "SOSTENUTO on channel 2 holds it, on channel 3 not");
        const auto softOn = [](int pedalChannel) {
            return [=](int block, juce::MidiBuffer& m) {
                if (block == 0) m.addEvent(juce::MidiMessage::controllerEvent(pedalChannel, 67, 127), 0);
                if (block == 0) m.addEvent(juce::MidiMessage::noteOn(2, 60, 1.0f), 1);
                if (block == 9) m.addEvent(juce::MidiMessage::controllerEvent(pedalChannel, 67, 0), kFrames - 1);
            };
        };
        const auto softTwo = play(*p, 10, softOn(2)), softThree = play(*p, 10, softOn(3));
        check(std::abs(softTwo.main / loud.main - nordvst::pedals::kUnaCorda) < 0.01f
                  && std::abs(softThree.main / loud.main - 1.0f) < 1e-4f,
              "UNA CORDA on channel 2 softens it, on channel 3 not");

        // the wheel's Morph and the pitch wheel, the same: PIANO A's LEVEL down to 0 under the wheel
        p->setMorphDepth(nordvst::panel::MorphSource::wheel, "piano.a.level", -1.0f);
        const auto wheeled = [](int wheelChannel) {
            return [=](int block, juce::MidiBuffer& m) {
                if (block == 0) m.addEvent(juce::MidiMessage::controllerEvent(wheelChannel, 1, 127), 0);
                if (block == 0) m.addEvent(juce::MidiMessage::noteOn(2, 60, 1.0f), 1);
                if (block == 9) m.addEvent(juce::MidiMessage::controllerEvent(wheelChannel, 1, 0), kFrames - 1);
            };
        };
        const auto wheelTwo = play(*p, 10, wheeled(2)), wheelThree = play(*p, 10, wheeled(3));
        check(wheelTwo.main < loud.main / 100.0f && std::abs(wheelThree.main / loud.main - 1.0f) < 1e-4f,
              "a Morph of the wheel on channel 2 moves PIANO A, on channel 3 not");
        p->setMorphDepth(nordvst::panel::MorphSource::wheel, "piano.a.level", 0.0f);
        // aftertouch, channel and polyphonic, the same; a polyphonic one leaves with its key
        p->setMorphDepth(nordvst::panel::MorphSource::aftertouch, "piano.a.level", -1.0f);
        const auto pressed = [](int channel, bool poly, bool keyUp) {
            return [=](int block, juce::MidiBuffer& m) {
                if (block == 0) m.addEvent(juce::MidiMessage::noteOn(2, 60, 1.0f), 0);
                if (block == 0 && poly) m.addEvent(juce::MidiMessage::noteOn(channel, 72, 1.0f), 0);
                if (block == 0) m.addEvent(poly ? juce::MidiMessage::aftertouchChange(channel, 72, 127)
                                                : juce::MidiMessage::channelPressureChange(channel, 127), 1);
                if (block == 0 && keyUp) m.addEvent(juce::MidiMessage::noteOff(channel, 72), 2);
                if (block == 9) m.addEvent(juce::MidiMessage::channelPressureChange(channel, 0), kFrames - 1);
                if (block == 9) m.addEvent(juce::MidiMessage::noteOff(channel, 72), kFrames - 1);
            };
        };
        const auto alone = play(*p, 10, [](int block, juce::MidiBuffer& m) {
            if (block == 0) m.addEvent(juce::MidiMessage::noteOn(2, 60, 1.0f), 0);
        }, 2);
        const auto pressTwo = play(*p, 10, pressed(2, false, false), 2), pressThree = play(*p, 10, pressed(3, false, false), 2);
        check(pressTwo.main < alone.main / 100.0f && std::abs(pressThree.main / alone.main - 1.0f) < 1e-4f,
              "channel pressure on channel 2 moves PIANO A, on channel 3 not");
        const auto polyTwo = play(*p, 10, pressed(2, true, false), 2), polyThree = play(*p, 10, pressed(3, true, false), 2);
        const auto polyLet = play(*p, 10, pressed(2, true, true), 2);
        std::printf("    poly aftertouch: channel 2 %.3f, channel 3 %.3f, key let go %.3f of the peak alone\n",
                    double(polyTwo.main / alone.main), double(polyThree.main / alone.main), double(polyLet.main / alone.main));
        check(polyTwo.main < polyThree.main / 2.0f, "polyphonic aftertouch on channel 2 moves PIANO A, on channel 3 not");
        check(polyLet.main > 2.0f * polyTwo.main, "and its key let go takes it away");
        const auto late = play(*p, 10, [](int block, juce::MidiBuffer& m) {
            if (block == 0) m.addEvent(juce::MidiMessage::noteOn(2, 60, 1.0f), 0), m.addEvent(juce::MidiMessage::noteOn(2, 72, 1.0f), 0);
            if (block == 0) m.addEvent(juce::MidiMessage::noteOff(2, 72), 1), m.addEvent(juce::MidiMessage::aftertouchChange(2, 72, 127), 2);
        }, 2);
        check(late.main > 2.0f * polyTwo.main, "a polyphonic aftertouch of a key already let go moves nothing");
        p->setMorphDepth(nordvst::panel::MorphSource::aftertouch, "piano.a.level", 0.0f);
        // the pitch wheel up a whole tone: the note's zero crossings, a tone higher
        set(*p, "piano.a.pedal.pstick", 1.0f);
        const auto crossings = [&](int wheelChannel) {
            p->prepareToPlay(48000.0, kFrames);
            juce::AudioBuffer<float> buffer(2, kFrames);
            int count = 0;
            float last = 0.0f;
            for (int block = 0; block < 12; ++block) {
                juce::MidiBuffer m;
                if (block == 0) m.addEvent(juce::MidiMessage::pitchWheel(wheelChannel, 16383), 0);
                if (block == 0) m.addEvent(juce::MidiMessage::noteOn(2, 60, 1.0f), 1);
                if (block == 11) m.addEvent(juce::MidiMessage::pitchWheel(wheelChannel, 8192), kFrames - 1);
                p->processBlock(buffer, m);
                for (int i = 0; block >= 2 && i < kFrames; ++i) {
                    const float x = buffer.getSample(0, i);
                    if ((x > 0.0f) != (last > 0.0f)) ++count;
                    last = x;
                }
            }
            return count;
        };
        const int bentTwo = crossings(2), bentThree = crossings(3);
        std::printf("    zero crossings: wheel on channel 2 %d, on channel 3 %d\n", bentTwo, bentThree);
        check(std::abs(double(bentTwo) / bentThree - std::exp2(2.0 / 12.0)) < 0.03,
              "the pitch wheel on channel 2 bends PIANO A a tone, on channel 3 not");
        set(*p, "piano.a.pedal.pstick", 0.0f);
        p->setProjectSettings({});
    }

    std::printf("pump\n");
    {
        // SYNTH A alone, on channel 2, MOD 1 on PUMP in PED: a press of its pedal ducks it. Each render
        // on a processor of its own, against the one without a press.
        const auto render = [](int controller, int channel) {
            auto p = make();
            set(*p, "piano.a.on", 0.0f);
            set(*p, "synth.a.mod1.on", 1.0f);
            if (auto* type = p->state().getParameter("synth.a.mod1.type")) type->setValueNotifyingHost(type->convertTo0to1(5.0f));
            set(*p, "synth.a.mod1.amount", 1.0f);
            set(*p, "synth.a.mod1.variation", 1.0f);
            nordvst::settings::Project onTwo;
            onTwo.channel[2] = 2;
            p->setProjectSettings(onTwo);
            p->prepareToPlay(48000.0, kFrames);
            juce::AudioBuffer<float> buffer(2, kFrames);
            std::vector<float> out;
            for (int block = 0; block < 60; ++block) {
                juce::MidiBuffer m;
                if (block == 0) m.addEvent(juce::MidiMessage::noteOn(2, 60, 1.0f), 0);
                if (block == 20 && controller > 0) m.addEvent(juce::MidiMessage::controllerEvent(channel, controller, 127), 0);
                p->processBlock(buffer, m);
                out.insert(out.end(), buffer.getReadPointer(0), buffer.getReadPointer(0) + kFrames);
            }
            return out;
        };
        const auto difference = [](const std::vector<float>& a, const std::vector<float>& b) {
            float peak = 0.0f;
            for (std::size_t i = 0; i < a.size(); ++i) peak = std::max(peak, std::abs(a[i] - b[i]));
            return peak;
        };
        const auto dry = render(0, 0);
        const float ccTwo = difference(dry, render(87, 2)), ccThree = difference(dry, render(87, 3));
        std::printf("    CC 87: channel 2 %.2e, channel 3 %.2e from the render without\n", double(ccTwo), double(ccThree));
        check(ccTwo > 1e-3f && ccThree < 1e-6f, "CC 87 on channel 2 ducks SYNTH A's PUMP, on channel 3 not");
        nordvst::settings::Global g;
        g.left = nordvst::settings::Role::pump;
        NordVstProcessor::setGlobalSettings(g);
        const float pedalTwo = difference(dry, render(67, 2)), pedalThree = difference(dry, render(67, 3));
        NordVstProcessor::setGlobalSettings({});
        check(pedalTwo > 1e-3f && pedalThree < 1e-6f, "CC 67 set to Pump, the same");
    }

    std::printf("outputs\n");
    {
        auto p = make();
        set(*p, "synth.a.on", 0.0f);
        p->enableAllBuses();
        check(p->getTotalNumOutputChannels() == 12, "calibration: the main output and a stereo bus a layer");
        const auto note = [](int block, juce::MidiBuffer& m) {
            if (block == 0) m.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
        };
        const auto onMain = play(*p, 20, note, 0, 12);
        check(onMain.main > 1e-3f && onMain.own == 0.0f, "PIANO A on Main: the buses silent");
        nordvst::settings::Project s;
        s.apart[0] = true;
        p->setProjectSettings(s);
        const auto own = play(*p, 20, note, 0, 12);
        check(own.main == 0.0f && std::abs(own.own - onMain.main) < 1e-6f, "PIANO A apart: on its own bus, at the level it had on Main");
        p->disableNonMainBuses();
        const auto noBus = play(*p, 20, note, 0, 2);
        check(std::abs(noBus.main - onMain.main) < 1e-6f, "apart, but the host gave no bus: on Main");
    }

    std::printf("project and programs\n");
    {
        auto p = make();
        nordvst::settings::Project s;
        s.channel = {1, 2, 3, 4, 16};
        s.apart = {true, false, true, false, true};
        p->setProjectSettings(s);
        juce::MemoryBlock saved;
        p->getStateInformation(saved);
        auto q = make();
        q->setStateInformation(saved.getData(), int(saved.getSize()));
        check(q->projectSettings() == s, "the project keeps the layers' channels and outputs");
        // a program carries none: the state's tree, as STORE writes it
        check(!p->stateTree().getChildWithName("PROJECT_SETTINGS").isValid(), "a program does not carry them");
        juce::MemoryBlock old;
        {
            juce::MemoryOutputStream stream(old, false);
            p->stateTree().writeToStream(stream);
        }
        q->setStateInformation(old.getData(), int(old.getSize()));
        check(q->projectSettings() == nordvst::settings::Project{}, "a project from before them opens on the defaults");
    }

    std::printf("every instance\n");
    {
        const auto open = make();   // an instance open before the change
        nordvst::settings::Global g;
        g.middle = nordvst::settings::Role::pump;
        g.scale = 3;
        g.folder = "D:/Sons/Nord";
        g.followFx = false;
        NordVstProcessor::setGlobalSettings(g);
        check(file.existsAsFile(), "written to the settings file");
        NordVstProcessor::setSettingsFile(file);   // read again
        check(NordVstProcessor::globalSettings() == g && !NordVstProcessor::followsFx(), "and read back as written");
        check(NordVstProcessor::defaultPatchFolder() == juce::File("D:/Sons/Nord"), "the sound folder is the library's");
        check(open->programDirectory() == juce::File("D:/Sons/Nord/Mes programmes"), "and STORE's, in an instance already open");
        file.replaceWithText("<SETTINGS left=\"Banjo\" scale=\"40\"/>");
        NordVstProcessor::setSettingsFile(file);
        check(NordVstProcessor::globalSettings() == nordvst::settings::Global{} && NordVstProcessor::followsFx(), "what it cannot read, or lacks, gives the defaults");
        check(NordVstProcessor::defaultPatchFolder() == NordVstProcessor::documentsFolder(), "and Documents\\Nord VST");
    }
    std::printf("%s\n", failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
