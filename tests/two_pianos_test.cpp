// PIANO A and B (two-pianos tickets 02, 03): a piano each, through its own settings, zone, effects and
// Morphs; both saved; and a project from when the plugin had one piano sounds as it did.
//
// The old project is tests/golden/state_v6_one_piano.nordprog, written by the plugin at 63da18c (state
// version 6, the Clavinet, its settings off their defaults, two Morphs, GLOBAL REVERB). It must play, word
// for word, what byHand() does: a fresh instance with those settings put on the layer that played. Until
// 2026-12-16 the reference was the hash of what 63da18c played. The build with two pianos gave the same
// hashes, until 64a5cbf took the x2.5 that GLOBAL REVERB put on PIANO away: the user's word, so this project
// plays 8 dB softer since. With that gain put back by hand the hashes came back, and byHand() matched too. A
// change of the sound that old and new projects share is thus not this test's to see.
//
//     two_pianos_test <the golden folder>

#include "../source/plugin/PluginProcessor.h"

#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using nordvst::panel::MorphSource;

int failures = 0;

void check(bool ok, const std::string& what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

void set(NordVstProcessor& p, const char* id, float value) {
    auto* param = p.state().getParameter(id);
    if (param == nullptr) return check(false, std::string("no parameter ") + id);
    param->setValueNotifyingHost(param->convertTo0to1(value));
}

float get(NordVstProcessor& p, const char* id) { return p.state().getRawParameterValue(id)->load(); }

// Both channels of 120 blocks: the wheel at 100, C3, C4, G4 and C5 held for half of them.
std::vector<float> play(NordVstProcessor& p) {
    constexpr int kFrames = 512;
    p.setNonRealtime(true);   // a bounce: the streamed pianos wait
    p.prepareToPlay(48000.0, kFrames);
    juce::AudioBuffer<float> buffer(2, kFrames);
    juce::MidiBuffer midi;
    std::vector<float> out;
    for (int block = 0; block < 120; ++block) {
        if (block == 0) {
            midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 100), 0);
            for (int note : {48, 60, 67, 72}) midi.addEvent(juce::MidiMessage::noteOn(1, note, 0.6f), 0);
        }
        if (block == 60)
            for (int note : {48, 60, 67, 72}) midi.addEvent(juce::MidiMessage::noteOff(1, note), 100);
        buffer.clear();
        p.processBlock(buffer, midi);
        midi.clear();
        for (int ch = 0; ch < 2; ++ch) out.insert(out.end(), buffer.getReadPointer(ch), buffer.getReadPointer(ch) + kFrames);
    }
    return out;
}

// The wheel already at 100, so a Morph's gain ramps from nowhere at the next prepare.
void wheelUp(NordVstProcessor& p) {
    p.prepareToPlay(48000.0, 64);
    juce::AudioBuffer<float> buffer(2, 64);
    juce::MidiBuffer midi(juce::MidiMessage::controllerEvent(1, 1, 100));
    p.processBlock(buffer, midi);
}

float peakOf(const std::vector<float>& sound) {
    float peak = 0.0f;
    for (const float v : sound) peak = std::max(peak, std::abs(v));
    return peak;
}

float apart(const std::vector<float>& a, const std::vector<float>& b) {
    float peak = 0.0f;
    for (std::size_t i = 0; i < a.size(); ++i) peak = std::max(peak, std::abs(a[i] - b[i]));
    return peak;
}

void open(NordVstProcessor& p, const juce::ValueTree& tree) {
    juce::MemoryOutputStream bytes;
    tree.writeToStream(bytes);
    p.setStateInformation(bytes.getData(), int(bytes.getDataSize()));
}

// The old project with PIANO's lamps A (1) and B (2) lit as `lit` has them.
juce::ValueTree oldState(const juce::File& file, int lit) {
    juce::MemoryBlock raw;
    file.loadFileAsData(raw);
    auto tree = juce::ValueTree::readFromData(raw.getData(), raw.getSize());
    tree.getChildWithProperty("id", "piano.a.on").setProperty("value", float(lit & 1), nullptr);
    tree.getChildWithProperty("id", "piano.b.on").setProperty("value", float(lit >> 1), nullptr);
    return tree;
}

// The old project's settings, written out here and not read from it, in a fresh instance: on the one layer
// that played, or with none lit.
void byHand(NordVstProcessor& p, const juce::File& piano, int lit) {
    const bool b = lit == 2;
    const std::string layer = b ? "piano.b." : "piano.a.";
    check(p.loadPiano(piano, int(b)), "calibration: the piano by hand");
    for (const auto& [id, value] : std::initializer_list<std::pair<const char*, float>>{
             {"synth.a.on", 0.0f}, {"split.on", 1.0f}, {"piano.a.on", float(lit & 1)}, {"piano.b.on", float(b)},
             {"fx.focus", 0.0f}, {"piano.fx.focus", float(b)}})
        set(p, id, value);
    for (const auto& [id, value] : std::initializer_list<std::pair<const char*, float>>{
             {"level", b ? 0.6f : 0.8f}, {"octave", 3.0f}, {"zone", 6.0f}, {"touch", 0.0f}, {"timbre", 3.0f}, {"dyncomp", 2.0f},
             {"unison", 1.0f}, {"acoustics.soft_rel", 1.0f}, {"mod1.on", 1.0f}, {"mod1.type", 1.0f}, {"mod1.rate", 0.6f},
             {"delay.on", 1.0f}, {"delay.tempo", 0.9f}, {"delay.mix", 0.3f}, {"reverb.on", 1.0f}, {"reverb.type", 4.0f},
             {"reverb.mix", 0.4f}})
        set(p, (layer + id).c_str(), value);
    set(p, "fx.global.reverb", 1.0f);   // last: it copies the unit of the layer FX FOCUS is on
    p.setMorphDepth(MorphSource::wheel, juce::String(layer) + "delay.mix", 0.4f);
    p.setMorphDepth(MorphSource::pedal, juce::String(layer) + "reverb.mix", -0.25f);
}

void oldProjects(const juce::File& file, const juce::File& piano) {
    const auto name = piano.getFileNameWithoutExtension();
    constexpr const char* kLit[4] = {"no layer", "A", "B", "A and B"};
    check(int(oldState(file, 0).getProperty("stateVersion")) == 6, "the old project is of state version 6");
    for (int lit = 0; lit < 4; ++lit) {
        const auto owner = std::make_unique<NordVstProcessor>();   // too large for the stack
        auto& p = *owner;
        open(p, oldState(file, lit));
        const auto sound = play(p);
        const std::string what = std::string(kLit[lit]) + " lit: ";
        const auto hand = std::make_unique<NordVstProcessor>();
        byHand(*hand, piano, lit);
        check(sound == play(*hand) && (peakOf(sound) > 1.0e-3f) == (lit != 0),
              "an old project with " + what + "word for word its settings by hand, peak " + std::to_string(peakOf(sound)));
        const bool b = lit == 2;   // the layer that played
        check(get(p, "piano.a.on") == float(lit & 1) && get(p, "piano.b.on") == float(b), what + "the layer that played is lit");
        check(p.pianoName(0) == name && p.pianoName(1) == (b ? name : juce::String()), what + "and it holds the piano");
        check(get(p, "piano.focus") == float(b) && get(p, "piano.fx.focus") == float(b), what + "and the focuses");
    }
    // the settings and the Morphs in both layers
    const auto owner = std::make_unique<NordVstProcessor>();
    auto& p = *owner;
    open(p, oldState(file, 1));
    bool same = true;
    for (const auto& param : nordvst::panel::kParameters)
        if (const std::string id = param.id; id.starts_with("piano.a.") && id != "piano.a.on" && id != "piano.a.level")
            same = same && get(p, id.c_str()) == get(p, ("piano.b." + id.substr(8)).c_str());
    check(same && get(p, "piano.b.octave") == 3.0f && get(p, "piano.b.reverb.type") == 4.0f, "both layers have the old settings");
    check(get(p, "piano.a.level") != get(p, "piano.b.level"), "calibration: each keeps its own LEVEL");
    for (const char* l : {"piano.a.", "piano.b."})
        check(p.morphDepth(MorphSource::wheel, juce::String(l) + "delay.mix") == 0.4f
                  && p.morphDepth(MorphSource::pedal, juce::String(l) + "reverb.mix") == -0.25f,
              std::string(l) + "* has the old Morphs");
}

// What each layer plays on its own, and the two together.
void together(const juce::File& one, const juce::File& other) {
    const auto owner = std::make_unique<NordVstProcessor>();
    auto& p = *owner;
    check(p.loadPiano(one, 0) && p.loadPiano(other, 1) && p.pianoName(0) != p.pianoName(1), "A and B hold a piano each");
    wheelUp(p);
    for (const auto& [id, value] : std::initializer_list<std::pair<const char*, float>>{
             {"synth.a.on", 0.0f}, {"piano.fx.group", 0.0f}, {"split.on", 1.0f}, {"piano.a.octave", 1.0f},
             {"piano.b.octave", 3.0f}, {"piano.b.zone", 6.0f}, {"piano.b.unison", 2.0f}, {"piano.a.dyncomp", 3.0f},
             {"piano.a.mod1.on", 1.0f}, {"piano.a.mod1.type", 1.0f}, {"piano.b.delay.on", 1.0f}, {"piano.b.level", 0.7f}})
        set(p, id, value);
    const auto with = [&](bool a, bool b) {
        set(p, "piano.a.on", a);
        set(p, "piano.b.on", b);
        (void)p.takeLayerPeak(0), (void)p.takeLayerPeak(1);
        return play(p);
    };
    const auto a = with(true, false);
    check(p.takeLayerPeak(0) > 0.01f && p.takeLayerPeak(1) == 0.0f, "A alone moves A's ladder alone");
    const auto b = with(false, true);
    check(p.takeLayerPeak(1) > 1.0e-3f && p.takeLayerPeak(0) == 0.0f, "B alone moves B's ladder alone");
    const auto both = with(true, true);
    const float peakA = p.takeLayerPeak(0), peakB = p.takeLayerPeak(1);
    auto sum = a;
    for (std::size_t i = 0; i < sum.size(); ++i) sum[i] += b[i];
    std::printf("  peaks: A %g, B %g, both %g; both against A + B: %g apart\n", peakOf(a), peakOf(b), peakOf(both), apart(both, sum));
    check(apart(both, sum) == 0.0f, "both lit play A alone and B alone, summed, word for word");
    check(peakA > 0.01f && peakB > 1.0e-3f && peakA != peakB, "both lit, each ladder has its own peak");
    check(apart(a, b) > 0.01f, "calibration: A and B sound apart");

    // a setting of one layer leaves the other as it was
    set(p, "piano.b.touch", 0.0f);
    set(p, "piano.b.zone", 5.0f);
    set(p, "piano.b.reverb.on", 1.0f);
    check(with(true, false) == a && apart(with(false, true), b) > 1.0e-3f, "B's KB TOUCH, KB ZONE and REVERB change B alone");

    // a LEVEL Morph: B at 0, raised by the wheel after the key
    set(p, "piano.b.level", 0.0f);
    check(peakOf(with(false, true)) == 0.0f, "calibration: B at LEVEL 0 is silent");
    p.setMorphDepth(MorphSource::wheel, "piano.b.level", 1.0f);
    check(peakOf(with(false, true)) > 1.0e-3f, "and a wheel Morph on its LEVEL brings it up");

    // saved and opened again, as a project and as a program
    set(p, "piano.focus", 1.0f);
    const auto sound = with(true, true);
    const auto names = std::pair{p.pianoName(0), p.pianoName(1)};
    const juce::TemporaryFile program(".nordprog");
    check(p.saveProgram(program.getFile()), "a program with two pianos is stored");
    const auto project = std::make_unique<NordVstProcessor>(), later = std::make_unique<NordVstProcessor>();
    for (auto* q : {project.get(), later.get()}) wheelUp(*q);
    open(*project, p.stateTree());
    check(std::pair{project->pianoName(0), project->pianoName(1)} == names && project->pianoName() == names.second
              && play(*project) == sound,
          "a project opens with both, its focus, and sounds the same");
    // through openLater, over the two pianos the other way round: each layer's is decoded ahead
    check(later->loadPiano(other, 0) && later->loadPiano(one, 1), "the pianos the other way round");
    bool done = false, opened = false;
    const auto wait = [&] {
        for (int i = 0; i < 600 && !done; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    };
    later->openLater(program.getFile(), [&](bool ok) { done = true, opened = ok; });
    wait();
    check(opened && std::pair{later->pianoName(0), later->pianoName(1)} == names && play(*later) == sound,
          "and the program, opened off the message thread, likewise");
    // a piano picked for A, the focus moved to B before it opens: it is A's
    set(*later, "piano.focus", 0.0f);
    done = false;
    later->openLater(other, [&](bool ok) { done = true, opened = ok; });
    set(*later, "piano.focus", 1.0f);
    wait();
    check(opened && later->pianoName(0) == other.getFileNameWithoutExtension() && later->pianoName(1) == names.second,
          "a piano goes to the layer focused when it was picked");
    // one piano in both
    check(p.loadPiano(one, 1) && p.pianoName(0) == p.pianoName(1) && peakOf(with(true, true)) > 0.01f, "both may play the same piano");
}

void sharing() {
    const auto owner = std::make_unique<NordVstProcessor>();
    auto& p = *owner;
    // off in a fresh instance (the user's choice of 2026-12-16; the firmware's is on), each layer on its own
    check(get(p, "piano.fx.group") == 0.0f && get(p, "synth.fx.group") == 0.0f, "a fresh instance: both GROUPs off");
    set(p, "piano.fx.group", 1.0f), set(p, "synth.fx.group", 1.0f);
    set(p, "piano.a.mod2.rate", 0.9f);
    check(get(p, "piano.b.mod2.rate") == get(p, "piano.a.mod2.rate") && get(p, "synth.a.mod2.rate") == 0.5f,
          "GROUP: an edit of A's effect is B's too, and no SYNTH layer's");
    set(p, "synth.b.mod2.rate", 0.2f);
    check(get(p, "synth.a.mod2.rate") == get(p, "synth.b.mod2.rate") && get(p, "piano.a.mod2.rate") == 0.9f,
          "SYNTH's GROUP leaves PIANO's layers");
    set(p, "piano.fx.group", 0.0f);
    set(p, "piano.b.mod2.rate", 0.1f);
    check(get(p, "piano.a.mod2.rate") == 0.9f, "GROUP off: B's edit stays in B");
    set(p, "piano.fx.focus", 1.0f);
    set(p, "piano.fx.group", 1.0f);
    check(get(p, "piano.a.mod2.rate") == get(p, "piano.b.mod2.rate") && get(p, "synth.a.mod2.rate") == 0.2f,
          "GROUP put on: the FX-focused layer's units into the other");
    set(p, "piano.fx.group", 0.0f);
    set(p, "fx.global.delay", 1.0f);
    set(p, "piano.b.delay.mix", 0.8f);
    check(get(p, "piano.a.delay.mix") == 0.8f && get(p, "synth.a.delay.mix") == 0.8f && get(p, "synth.c.delay.mix") == 0.8f,
          "GLOBAL: an edit of B's DELAY is the five layers'");
    // the Morphs go with the values, as in the firmware (run on 2026-12-16): on a press and on a later edit
    const auto wheel = [&](const char* id) { return p.morphDepth(MorphSource::wheel, id); };
    set(p, "fx.global.delay", 0.0f);
    p.setMorphDepth(MorphSource::wheel, "piano.b.delay.mix", 0.25f);
    p.setMorphDepth(MorphSource::wheel, "piano.b.mod2.rate", 0.5f);
    check(wheel("piano.a.delay.mix") == 0.0f && wheel("piano.a.mod2.rate") == 0.0f, "GROUP and GLOBAL off: B's Morphs stay in B");
    set(p, "piano.fx.group", 1.0f);
    check(wheel("piano.a.mod2.rate") == 0.5f && wheel("piano.a.delay.mix") == 0.25f && wheel("synth.a.mod2.rate") == 0.0f,
          "GROUP put on: the FX-focused layer's Morphs into the other");
    p.setMorphDepth(MorphSource::wheel, "piano.a.mod2.rate", -0.5f);
    check(wheel("piano.b.mod2.rate") == -0.5f && wheel("synth.a.mod2.rate") == 0.0f, "GROUP on: a Morph of A's is B's too");
    set(p, "fx.focus", 0.0f);   // PIANO
    set(p, "fx.global.delay", 1.0f);
    check(wheel("synth.a.delay.mix") == 0.25f && wheel("synth.c.delay.mix") == 0.25f && wheel("synth.c.mod2.rate") == 0.0f,
          "GLOBAL put on: the FX-focused layer's Morphs of that unit into every layer");
    p.setMorphDepth(MorphSource::wheel, "synth.b.delay.mix", 0.75f);
    check(wheel("piano.a.delay.mix") == 0.75f && wheel("synth.c.delay.mix") == 0.75f, "GLOBAL on: a Morph of B's is the five layers'");
}

// The effects' GROUP in a saved state: kept as it is; a state from before it was saved opens with it on, as
// it sounded (SYNTH's before version 4, PIANO's before 7). Known-bad: today's default, off.
void savedGroups() {
    for (const int version : {3, 6, 10})
        for (const float stored : {0.0f, 1.0f}) {
            const auto from = std::make_unique<NordVstProcessor>(), to = std::make_unique<NordVstProcessor>();
            set(*from, "piano.fx.group", stored), set(*from, "synth.fx.group", stored);
            auto tree = from->stateTree();
            tree.setProperty("stateVersion", version, nullptr);
            const auto drop = [&](const char* id) { tree.removeChild(tree.getChildWithProperty("id", id), nullptr); };
            if (version < 4) drop("synth.fx.group");
            if (version < 7) drop("piano.fx.group");
            juce::MemoryOutputStream bytes;
            tree.writeToStream(bytes);
            to->setStateInformation(bytes.getData(), int(bytes.getDataSize()));
            check(get(*to, "synth.fx.group") == (version < 4 ? 1.0f : stored) && get(*to, "piano.fx.group") == (version < 7 ? 1.0f : stored),
                  "a state of version " + std::to_string(version) + " saved with GROUP " + (stored > 0.5f ? "on" : "off"));
        }
    // JUCE saves a parameter an old state lacked as its id alone
    const auto from = std::make_unique<NordVstProcessor>(), to = std::make_unique<NordVstProcessor>();
    auto tree = from->stateTree();
    tree.getChildWithProperty("id", "synth.fx.group").removeProperty("value", nullptr);
    juce::MemoryOutputStream bytes;
    tree.writeToStream(bytes);
    to->setStateInformation(bytes.getData(), int(bytes.getDataSize()));
    check(get(*to, "synth.fx.group") == 1.0f, "a state that names GROUP without a value opens with it on");
}

}  // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI juce;
    if (argc != 2) {
        std::printf("usage: two_pianos_test <golden>\n");
        return 2;
    }
    std::printf("PIANO A and B\n");
    sharing();
    savedGroups();
    const auto pianos = NordVstProcessor::availablePianos();
    juce::File clavinet, harpsichord;
    for (const auto& f : pianos) {
        if (f.getFileNameWithoutExtension() == "Clavinet D6  6.1") clavinet = f;
        if (f.getFileNameWithoutExtension() == "Ital Harpsich 1D Lute  6.1") harpsichord = f;
    }
    if (!clavinet.existsAsFile() || !harpsichord.existsAsFile()) {
        check(false, "content/piano lacks the Clavinet or the harpsichord: the two-piano cases cannot run");
    } else {
        oldProjects(juce::File(juce::String(argv[1])).getChildFile("state_v6_one_piano.nordprog"), clavinet);
        together(clavinet, harpsichord);
    }
    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
