// The performance controls through the processor: PANIC, SUSTPED, PSTICK, LAYER EFFECTS ON, TRANSPOSE,
// PIANO ON and SYNTH ON.
//
// Needs a piano in content/piano; exits 2 without one.

#include "../source/plugin/PluginEditor.h"
#include "../source/plugin/PluginProcessor.h"
#include "golden/held_keys_arm.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace {

using nordvst::panel::MorphSource;

constexpr int kFrames = 512;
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

juce::File smallestPiano;

// A processor playing SYNTH A in ANALOG and PIANO A, as `settings` has them; PIANO B holds a piano too, off.
std::unique_ptr<NordVstProcessor> make(std::vector<std::pair<const char*, float>> settings) {
    auto owner = std::make_unique<NordVstProcessor>();   // too large for the stack
    for (const int layer : {0, 1}) check(owner->loadPiano(smallestPiano, layer), "the piano loads");
    set(*owner, "synth.a.mode", 1.0f);
    set(*owner, "synth.a.decay", 1.0f);   // a held key stays at its level
    for (const auto& [id, value] : settings) set(*owner, id, value);
    owner->setNonRealtime(true);   // a bounce: the streamed piano waits
    owner->prepareToPlay(48000.0, kFrames);
    return owner;
}

// The peak of `blocks` blocks, `events` at the start of the first.
float play(NordVstProcessor& p, int blocks, const std::vector<juce::MidiMessage>& events = {}) {
    juce::AudioBuffer<float> buffer(2, kFrames);
    juce::MidiBuffer midi;
    for (const auto& e : events) midi.addEvent(e, 0);
    float peak = 0.0f;
    for (int b = 0; b < blocks; ++b) {
        p.processBlock(buffer, midi);
        midi.clear();
        peak = std::max(peak, buffer.getMagnitude(0, kFrames));
    }
    return peak;
}

const auto on = [](int note) { return juce::MidiMessage::noteOn(1, note, 0.8f); };
const auto off = [](int note) { return juce::MidiMessage::noteOff(1, note); };
const auto cc = [](int number, int value) { return juce::MidiMessage::controllerEvent(1, number, value); };

// Every way a sound lasts: keys held, the pedal, KB HOLD, the arpeggiator, DELAY and REVERB tails of
// each section's own and GLOBAL. Known-bad: an All Notes Off, after which the tails still sound.
void panic() {
    using Settings = std::vector<std::pair<const char*, float>>;
    const Settings tails = {{"synth.a.delay.on", 1.0f}, {"synth.a.delay.feedback", 0.8f}, {"synth.a.delay.mix", 0.8f},
                            {"piano.a.reverb.on", 1.0f}, {"piano.a.reverb.mix", 0.8f}};
    const auto with = [&](Settings more) {
        more.insert(more.begin(), tails.begin(), tails.end());
        return more;
    };
    for (const auto& [name, settings] : std::vector<std::pair<std::string, Settings>>{
             {"keys and pedal", with({})},
             {"KB HOLD", with({{"synth.kb.hold", 1.0f}})},
             {"the arpeggiator", with({{"synth.kb.hold", 1.0f}, {"synth.a.arp.run", 1.0f}})},
             {"PIANO B alone", {{"synth.a.on", 0.0f}, {"piano.a.on", 0.0f}, {"piano.b.on", 1.0f}, {"piano.b.level", 1.0f},
                                {"piano.b.delay.on", 1.0f}, {"piano.b.delay.feedback", 0.8f}, {"piano.b.delay.mix", 0.8f}}},
             {"GLOBAL effects", with({{"fx.global.reverb", 1.0f}, {"fx.global.delay", 1.0f}})}}) {
        const auto owner = make(settings);
        auto& p = *owner;
        const std::vector<juce::MidiMessage> keys = {cc(64, 127), cc(1, 100), on(48), on(60), on(67)};
        const float before = play(p, 60, keys);
        std::vector<juce::MidiMessage> more;   // past the polyphony: voices stolen, fading at the PANIC
        for (int note = 30; note < 80; ++note) more.push_back(on(note));
        (void)play(p, 1, more);
        p.setMorphDepth(MorphSource::wheel, "synth.a.filter.freq", -0.5f);
        set(p, "plugin.panic", 1.0f);
        const float after = play(p, 200);   // longer than DELAY's echoes
        check(before > 0.01f && after == 0.0f,
              name + ": " + std::to_string(before) + " before PANIC, " + std::to_string(after) + " from it on");
        check(p.morphSource(MorphSource::wheel) == 0.0f, name + ": the wheel back at 0");
        // the keys let go after it stay silent; the next ones sound, and come up with the pedal up
        set(p, "plugin.panic", 0.0f);
        const float let = play(p, 4, {off(48), off(60), off(67)}), next = play(p, 20, {on(64)});
        check(let == 0.0f && next > 1.0e-3f, name + ": the next key sounds, " + std::to_string(let) + " then " + std::to_string(next));
    }
    const auto owner = make(tails);
    (void)play(*owner, 60, {on(48), on(60)});
    (void)play(*owner, 1, {cc(123, 0)});
    check(play(*owner, 60) > 1.0e-3f, "calibration: an All Notes Off leaves the tails");
}

// The lamp: lit by the press, out again by itself; a second press acts again.
void lamp() {
    const auto owner = make({});
    auto& p = *owner;
    NordVstEditor editor(p);
    editor.endPanic();
    set(p, "plugin.panic", 1.0f);
    editor.endPanic();
    check(get(p, "plugin.panic") == 1.0f, "PANIC is lit by its press");
    juce::Thread::sleep(int(NordVstEditor::kPanicMs) + 50);
    editor.endPanic();
    check(get(p, "plugin.panic") == 0.0f, "and goes out again");
    (void)play(p, 1);
    const float sounding = play(p, 20, {on(60)});
    check(sounding > 0.01f, "its going out stops nothing");
    set(p, "plugin.panic", 1.0f);
    check(play(p, 20) == 0.0f, "and a second press stops the sound again");
}

// What SYNTH A and PIANO A sound like 100 blocks after their key came up under the pedal.
std::pair<float, float> held(NordVstProcessor& p) {
    (void)play(p, 40, {cc(64, 127), on(60)});
    (void)play(p, 100, {off(60)});
    for (int l : {0, 2}) (void)p.takeLayerPeak(l);
    (void)play(p, 4);
    return {p.takeLayerPeak(2), p.takeLayerPeak(0)};
}

// SUSTPED: CC 64 holds a layer's notes where its switch is on, and on every layer from the start, as
// before the switch was read. Known-bad: a project saved before it, whose stored switch is off.
void sustain() {
    constexpr float kHeld = 1.0e-3f;
    const auto owner = make({{"synth.a.release", 0.0f}});
    auto& p = *owner;
    for (const char* id : {"piano.a.pedal.sustped", "piano.b.pedal.sustped", "synth.a.pedal.sustped", "synth.b.pedal.sustped",
                           "synth.c.pedal.sustped"})
        check(get(p, id) == 1.0f, std::string(id) + " opens on");
    auto [synth, piano] = held(p);
    check(synth > kHeld && piano > kHeld, "the pedal holds SYNTH " + std::to_string(synth) + " and PIANO " + std::to_string(piano));
    set(p, "synth.a.pedal.sustped", 0.0f);
    (void)play(p, 100);
    for (int l : {0, 2}) (void)p.takeLayerPeak(l);
    (void)play(p, 4);
    check(p.takeLayerPeak(2) < kHeld && p.takeLayerPeak(0) > kHeld, "SYNTH A's switched off under the pedal lets its notes go, PIANO's stay");
    (void)play(p, 100, {cc(64, 0)});
    std::tie(synth, piano) = held(p);
    check(synth < kHeld && piano > kHeld, "SYNTH A's off: the pedal holds PIANO alone");
    (void)play(p, 100, {cc(64, 0)});
    set(p, "synth.a.pedal.sustped", 1.0f), set(p, "piano.a.pedal.sustped", 0.0f);
    std::tie(synth, piano) = held(p);
    check(synth > kHeld && piano < kHeld, "PIANO A's off: the pedal holds SYNTH alone");

    // the state keeps the switches; one from before version 9 holds them off, and opens with them on
    set(p, "synth.a.pedal.sustped", 0.0f);
    for (const int version : {7, 8, 9}) {
        auto tree = p.stateTree();
        tree.setProperty("stateVersion", version, nullptr);
        juce::MemoryOutputStream bytes;
        tree.writeToStream(bytes);
        const auto opened = make({{"synth.a.pedal.sustped", 0.0f}});
        opened->setStateInformation(bytes.getData(), int(bytes.getDataSize()));
        std::tie(synth, piano) = held(*opened);
        const bool acts = synth > kHeld && piano > kHeld, silent = synth < kHeld && piano < kHeld;
        check(version < 9 ? acts : silent, "a state of version " + std::to_string(version) + (version < 9 ? " keeps its pedal" : " keeps its switches"));
    }

}

// KB HOLD and SUSTPED on one layer: what SYNTH A still plays, its key up, with the pedal down and then up.
// KB HOLD keeps the note whatever the pedal does; without it the pedal does, where SUSTPED is on.
void holdAndPedal() {
    constexpr float kHeld = 1.0e-3f;
    for (const bool hold : {false, true})
        for (const bool sustped : {false, true}) {
            const auto owner = make({{"piano.a.on", 0.0f}, {"synth.a.release", 0.0f}, {"synth.kb.hold", float(hold)},
                                     {"synth.a.pedal.sustped", float(sustped)}});
            auto& p = *owner;
            const bool down = held(p).first > kHeld;
            (void)play(p, 100, {cc(64, 0)});
            const bool up = play(p, 4) > kHeld;
            const std::string what = std::string("KB HOLD ") + (hold ? "on" : "off") + ", SUSTPED " + (sustped ? "on" : "off");
            check(down == (hold || sustped) && up == hold,
                  what + ": " + (down ? "sounds" : "silent") + " with the pedal down, " + (up ? "sounds" : "silent") + " with it up");
            // KB HOLD put off: the pedal, down, takes the note over where it acts on the layer
            if (!hold) continue;
            (void)play(p, 1, {cc(64, 127)});
            set(p, "synth.kb.hold", 0.0f);
            (void)play(p, 100);
            check((play(p, 4) > kHeld) == sustped, what + ", then KB HOLD off under the pedal");
            (void)play(p, 100, {cc(64, 0)});
            check(play(p, 4) < kHeld, what + ", then the pedal up: silent");
        }
}

// A key KB HOLD holds, pressed again with another down: it plays again, as on the Stage 4
// (tests/golden/transpose_arm.h, kKeySteps), and everything held ends with the hold. Known-bad: the layer
// taking it for a key already down, and playing nothing: the same samples as with no press, so the same peak.
void holdAgain() {
    const auto after = [](bool again) {
        const auto owner = make({{"piano.a.on", 0.0f}, {"synth.a.release", 0.0f}, {"synth.kb.hold", 1.0f}});
        auto& p = *owner;
        check(play(p, 20, {on(67), on(60)}) > 1.0e-2f, "calibration: both sound");
        (void)play(p, 20, {off(60)});
        const float level = again ? play(p, 20, {on(60)}) : play(p, 20);
        (void)play(p, 1, {off(60), off(67)});
        set(p, "synth.kb.hold", 0.0f);
        (void)play(p, 100);
        check(play(p, 4) < 1.0e-3f, "KB HOLD off: nothing left sounding");
        return level;
    };
    const float again = after(true), left = after(false);
    check(again != left, "a key KB HOLD holds, pressed again: " + std::to_string(left) + ", then " + std::to_string(again));
}

// SYNTH A's ON, or the section's, put out with a key down or held by the pedal, KB HOLD or the arpeggiator:
// it sounds where the Stage 4's does (golden/held_keys_arm.h). Known-bad: the layer letting go at its ON.
void layerOut() {
    namespace g = nordvst::golden::held_keys;
    std::unique_ptr<NordVstProcessor> p;
    int scenario = -1, wrong = 0, sounding = 0;
    bool runs = false;
    for (const auto& step : g::kLayer) {
        if (step.scenario != scenario) {
            scenario = step.scenario, runs = false;
            p = make({{"piano.a.on", 0.0f}, {"synth.a.release", 0.0f}, {"synth.a.arp.rate", 1.0f}});
        }
        const auto kind = char(step.kind);
        runs = runs || kind == 'R';
        if (kind == '+') (void)play(*p, 1, {on(step.key)});
        if (kind == '-') (void)play(*p, 1, {off(step.key)});
        if (kind == 'P' || kind == 'p') (void)play(*p, 1, {cc(64, kind == 'P' ? 127 : 0)});
        if (kind == 'L' || kind == 'S' || kind == 'l') set(*p, "synth.a.on", kind == 'l' ? 1.0f : 0.0f);
        if (kind == 'H' || kind == 'h') set(*p, "synth.kb.hold", kind == 'H' ? 1.0f : 0.0f);
        if (kind == 'R') set(*p, "synth.a.arp.run", 1.0f);
        (void)play(*p, 60);
        const bool sounds = play(*p, 60) > 1.0e-3f, want = (runs ? step.pool : step.note) >= 0;
        wrong += sounds != want, sounding += want;
    }
    check(wrong == 0 && sounding > 0, "a layer put out: " + std::to_string(wrong) + " steps of " + std::to_string(std::size(g::kLayer)) + " not as on the Stage 4");
}

// A factory program's switches (tools/ns4_decode.py over the 384 RevK programs): SUSTPED and PSTICK on SYNTH
// A, B, C and PIANO A, B, and PSTICK's range on SYNTH A, B, C.
void programs() {
    struct Row { const char *name, *sustped, *pstick, *range; };
    constexpr Row kRows[] = {{"Cathedral Pipes", "01111", "01100", "111"}, {"Forever Split", "10111", "11100", "111"},
                             {"ScissorSplit Whl", "11011", "11100", "117"}, {"Rich FM Pad Whl", "11111", "10000", "111"},
                             {"Simple Tune", "11111", "11101", "111"}, {"Q and A", "11111", "11100", "911"}};
    constexpr const char* kLayers[] = {"synth.a.", "synth.b.", "synth.c.", "piano.a.", "piano.b."};
    const auto root = NordVstProcessor::contentFolder().getChildFile("ns4p/revk");
    const auto owner = make({});
    auto& p = *owner;
    for (const auto& row : kRows) {
        const auto files = root.findChildFiles(juce::File::findFiles, true, juce::String(row.name) + ".ns4p");
        if (files.isEmpty()) {
            std::printf("  skipped: no %s.ns4p in content/ns4p/revk\n", row.name);
            continue;
        }
        check(p.loadProgram(files.getFirst()), std::string(row.name) + " opens");
        const auto read = [&](const char* what, std::size_t layers) {
            std::string got;
            for (std::size_t l = 0; l < layers; ++l) got += std::to_string(int(get(p, (std::string(kLayers[l]) + "pedal." + what).c_str())));
            return got;
        };
        const auto sustped = read("sustped", 5), pstick = read("pstick", 5), range = read("range", 3);
        check(sustped == row.sustped && pstick == row.pstick && range == row.range,
              std::string(row.name) + ": SUSTPED " + sustped + ", PSTICK " + pstick + ", range " + range);
    }
}

// 40 blocks of a held A4, its attack past, with the wheel at `wheel` (0 .. 16383).
std::vector<float> bent(NordVstProcessor& p, int wheel) {
    set(p, "plugin.panic", 0.0f), set(p, "plugin.panic", 1.0f);
    (void)play(p, 20, {juce::MidiMessage::pitchWheel(1, wheel), on(69)});
    juce::AudioBuffer<float> buffer(2, kFrames);
    juce::MidiBuffer midi;
    std::vector<float> x;
    for (int b = 0; b < 40; ++b) {
        p.processBlock(buffer, midi);
        x.insert(x.end(), buffer.getReadPointer(0), buffer.getReadPointer(0) + kFrames);
    }
    return x;
}

// Its frequency on SYNTH, filtered to one zero crossing a period.
double synthPitch(NordVstProcessor& p, int wheel) {
    const auto x = bent(p, wheel);
    double first = -1.0, last = -1.0;
    int periods = -1;
    for (std::size_t i = 1; i < x.size(); ++i)
        if (x[i - 1] < 0.0f && x[i] >= 0.0f) {
            last = double(i) - double(x[i]) / double(x[i] - x[i - 1]);
            if (first < 0.0) first = last;
            ++periods;
        }
    return periods > 0 ? periods * 48000.0 / (last - first) : 0.0;
}

// And on PIANO, whose harmonics cross more often: the lag its sound repeats at, 340 to 600 Hz.
double pianoPitch(NordVstProcessor& p, int wheel) {
    const auto x = bent(p, wheel);
    const auto match = [&](std::size_t lag) {
        double sum = 0.0;
        for (std::size_t i = 0; i + 200 < x.size(); ++i) sum += double(x[i]) * double(x[i + lag]);
        return sum;
    };
    std::size_t best = 80;
    for (std::size_t lag = 80; lag <= 140; ++lag)
        if (match(lag) > match(best)) best = lag;
    const double a = match(best - 1), b = match(best), c = match(best + 1);   // the peak between samples
    return 48000.0 / (double(best) + 0.5 * (a - c) / (a - 2.0 * b + c));
}

// PSTICK: the pitch wheel bends a layer whose switch is on, SYNTH by its range, PIANO by 2 semitones.
// Known-bad: the switch off, which is PIANO's default, and every layer before ticket 23.
void bend() {
    const auto semitones = [](double f, double of) { return 12.0 * std::log2(f / of); };
    const auto near = [](double a, double b) { return std::abs(a - b) < 0.03; };
    const auto owner = make({{"piano.a.on", 0.0f}, {"synth.a.attack", 0.0f}, {"synth.a.filter.freq", 0.35f}, {"synth.a.filter.kbd", 0.0f}});
    auto& p = *owner;
    for (const char* l : {"a", "b", "c"}) {
        const std::string id = std::string("synth.") + l + ".pedal.";
        check(get(p, (id + "pstick").c_str()) == 1.0f && get(p, (id + "range").c_str()) == 1.0f, id + "* open on, at 2 semitones");
    }
    check(get(p, "piano.a.pedal.pstick") == 0.0f && get(p, "piano.b.pedal.pstick") == 0.0f, "PIANO's open off");
    const double still = synthPitch(p, 8192), up = semitones(synthPitch(p, 16383), still), down = semitones(synthPitch(p, 0), still);
    std::printf("  SYNTH A at %.3f Hz; the wheel up %+.3f, down %+.3f semitones\n", still, up, down);
    check(still > 0.0 && near(up, 2.0) && near(down, -2.0), "SYNTH bends 2 semitones up and down");
    // Known-bad: the last two taken for -12 and -24, a stick turned round.
    constexpr std::pair<double, double> kRanges[] = {{1, -1}, {2, -2}, {3, -3}, {4, -4}, {5, -5}, {7, -7}, {10, -10}, {12, -12}, {2, -12}, {2, -24}};
    for (int i = 0; i < 10; ++i) {
        set(p, "synth.a.pedal.range", float(i));
        const double top = semitones(synthPitch(p, 16383), still), bottom = semitones(synthPitch(p, 0), still);
        check(near(top, kRanges[i].first) && near(bottom, kRanges[i].second), "range " + std::to_string(i) + ": " + std::to_string(top) + " and " + std::to_string(bottom));
    }
    // still at +2/-24, which Q and A's layer A holds (programs()): its code 9 is the option of that name
    const auto* range = dynamic_cast<juce::AudioParameterChoice*>(p.state().getParameter("synth.a.pedal.range"));
    check(range != nullptr && range->getCurrentChoiceName() == "+2/-24", "the host names the last one +2/-24");
    const double below = semitones(synthPitch(p, 8191), still), rest = semitones(synthPitch(p, 8192), still), above = semitones(synthPitch(p, 8193), still);
    std::printf("  +2/-24 a step under the middle %+.5f, at rest %+.5f, a step over %+.5f semitones\n", below, rest, above);
    check(rest == 0.0 && std::abs(below) < 0.005 && std::abs(above) < 0.005, "the wheel at rest bends nothing, and leaves the middle by a step either way");
    set(p, "synth.a.pedal.range", 1.0f), set(p, "synth.a.pedal.pstick", 0.0f);
    check(near(semitones(synthPitch(p, 16383), still), 0.0), "SYNTH A's off: the wheel moves nothing");

    set(p, "synth.a.on", 0.0f), set(p, "piano.a.on", 1.0f);
    const double key = pianoPitch(p, 8192);
    check(key > 0.0 && semitones(pianoPitch(p, 16383), key) == 0.0, "PIANO's off: the wheel moves nothing");
    set(p, "piano.a.pedal.pstick", 1.0f);
    const double high = semitones(pianoPitch(p, 16383), key), low = semitones(pianoPitch(p, 0), key);
    std::printf("  PIANO A at %.3f Hz; the wheel up %+.3f, down %+.3f semitones\n", key, high, low);
    check(std::abs(high - 2.0) < 0.1 && std::abs(low + 2.0) < 0.1, "PIANO bends 2 semitones up and down");
    set(p, "plugin.panic", 0.0f), set(p, "plugin.panic", 1.0f);
    (void)play(p, 1);
}

// LAYER EFFECTS ON: off, the sound of every unit off, GLOBAL ones too, and each unit's own ON left as it was.
void effects() {
    constexpr const char* kUnits[] = {"mod1", "mod2", "amp", "comp", "delay", "reverb"};
    const auto sound = [](NordVstProcessor& p) {
        std::vector<float> out;
        juce::AudioBuffer<float> buffer(2, kFrames);
        juce::MidiBuffer midi;
        set(p, "plugin.panic", 0.0f), set(p, "plugin.panic", 1.0f);
        for (int b = 0; b < 100; ++b) {
            if (b == 2) midi.addEvent(on(60), 0);
            if (b == 60) midi.addEvent(off(60), 0);
            p.processBlock(buffer, midi);
            midi.clear();
            for (int c = 0; c < 2; ++c) out.insert(out.end(), buffer.getReadPointer(c), buffer.getReadPointer(c) + kFrames);
        }
        return out;
    };
    const auto apart = [](const std::vector<float>& a, const std::vector<float>& b) {
        float most = 0.0f;
        for (std::size_t i = 0; i < a.size(); ++i) most = std::max(most, std::abs(a[i] - b[i]));
        return most;
    };
    for (const char* global : {"", "delay", "reverb"}) {
        const auto one = make({}), other = make({});
        for (auto* p : {one.get(), other.get()}) {
            check(get(*p, "fx.on") == 1.0f, "LAYER EFFECTS ON opens on");
            if (*global != 0) set(*p, (std::string("fx.global.") + global).c_str(), 1.0f);
        }
        const auto units = [&](NordVstProcessor& p, float value) {
            for (const char* layer : {"piano.a.", "synth.a."})
                for (const char* unit : kUnits) set(p, (std::string(layer) + unit + ".on").c_str(), value);
        };
        units(*one, 1.0f), units(*other, 0.0f);
        const std::string what = *global != 0 ? std::string("GLOBAL ") + global + ": " : std::string();
        const auto dry = sound(*other);
        check(apart(sound(*one), dry) > 1.0e-3f, "calibration: " + what + "the six units are heard");
        set(*one, "fx.on", 0.0f);
        (void)play(*one, 1);
        const float off = apart(sound(*one), dry);
        check(off == 0.0f, what + "LAYER EFFECTS off plays the six units off, " + std::to_string(off) + " apart");
        bool kept = true;
        for (const char* unit : kUnits) kept = kept && get(*one, (std::string("synth.a.") + unit + ".on").c_str()) == 1.0f;
        check(kept, what + "the units' own ON stay on");
        set(*one, "fx.on", 1.0f);
        check(apart(sound(*one), dry) > 1.0e-3f, what + "on again, they are heard");
    }
    // a state keeps it off; one from before it opens with it on, whatever the instance had
    const auto owner = make({{"fx.on", 0.0f}});
    for (const bool old : {false, true}) {
        auto tree = owner->stateTree();
        if (old) tree.removeChild(tree.getChildWithProperty("id", "fx.on"), nullptr);
        juce::MemoryOutputStream bytes;
        tree.writeToStream(bytes);
        const auto opened = make({{"fx.on", old ? 0.0f : 1.0f}});
        opened->setStateInformation(bytes.getData(), int(bytes.getDataSize()));
        check(get(*opened, "fx.on") == float(old), old ? "a state from before it opens with the effects on" : "a state keeps them off");
    }
}

// What `p` plays of `events`, each (block, message), over `blocks` blocks.
std::vector<float> render(NordVstProcessor& p, int blocks, const std::vector<std::pair<int, juce::MidiMessage>>& events,
                          int moveAt = -1, float moveTo = 0.0f) {
    juce::AudioBuffer<float> buffer(2, kFrames);
    juce::MidiBuffer midi;
    std::vector<float> x;
    for (int b = 0; b < blocks; ++b) {
        if (b == moveAt) set(p, "transp.value", moveTo + 6.0f);
        for (const auto& [at, message] : events)
            if (at == b) midi.addEvent(message, 0);
        p.processBlock(buffer, midi);
        midi.clear();
        x.insert(x.end(), buffer.getReadPointer(0), buffer.getReadPointer(0) + kFrames);
    }
    return x;
}

// TRANSPOSE (manual p. 40; tests/golden/transpose_arm.h): a key moved plays as the key it moves to, to the
// sample, through KB HOLD, the arpeggiator and the piano's string resonance; KB ZONE tests the key played;
// a held note stays as it began, and its key-up ends it. Known-bad: TRANSP off, or the value not read.
void transpose() {
    using Settings = std::vector<std::pair<const char*, float>>;
    const auto with = [](Settings s, Settings more) {
        s.insert(s.end(), more.begin(), more.end());
        return s;
    };
    const Settings up = {{"transp.on", 1.0f}, {"transp.value", 3.0f + 6.0f}};
    const Settings quick = {{"synth.a.release", 0.0f}};
    const std::vector<std::pair<int, juce::MidiMessage>> played = {{0, on(60)}, {4, on(64)}, {50, off(60)}, {60, off(64)}},
                                                         there = {{0, on(63)}, {4, on(67)}, {50, off(63)}, {60, off(67)}};
    const auto loudest = [](const std::vector<float>& x, std::size_t from) {
        float most = 0.0f;
        for (std::size_t i = from; i < x.size(); ++i) most = std::max(most, std::abs(x[i]));
        return most;
    };
    for (const auto& [name, settings] : std::vector<std::pair<std::string, Settings>>{
             {"SYNTH", {{"piano.a.on", 0.0f}}},
             {"SYNTH up an octave", {{"piano.a.on", 0.0f}, {"synth.a.octave", 3.0f}}},
             {"the arpeggiator", {{"piano.a.on", 0.0f}, {"synth.a.arp.run", 1.0f}}},
             {"KB HOLD", {{"piano.a.on", 0.0f}, {"synth.kb.hold", 1.0f}}},
             {"PIANO", {{"synth.a.on", 0.0f}, {"piano.a.acoustics.string_res", 1.0f}}}}) {
        const auto moved = render(*make(with(settings, up)), 80, played), plain = render(*make(settings), 80, there);
        const auto still = render(*make(with(settings, {{"transp.value", 9.0f}})), 80, played);
        check(loudest(plain, 0) > 1.0e-3f && moved == plain, name + ": 60 and 64 at +3 play as 63 and 67");
        check(still != plain, name + ": and not with TRANSP off");
    }
    // moved under a held note: the note as it began, ended by its key-up, then the next key at the new value
    for (const char* only : {"piano.a.on", "synth.a.on"}) {
        const std::string name = only[0] == 's' ? "PIANO" : "SYNTH";   // the other is off
        const Settings settings = with(quick, {{only, 0.0f}});
        const std::vector<std::pair<int, juce::MidiMessage>> key = {{0, on(60)}, {60, off(60)}};
        const auto plain = render(*make(with(settings, up)), 160, key), moved = render(*make(with(settings, up)), 160, key, 20, -4.0f);
        check(moved == plain && loudest(plain, std::size_t(150 * kFrames)) < 1.0e-3f, name + ": the value moved under a key changes nothing of its note, which its key-up ends");
        // two keys on one note, as the ARM has them: the second starts nothing, its key-up ends it
        const std::vector<std::pair<int, juce::MidiMessage>> both = {{0, on(60)}, {30, on(58)}, {60, off(58)}, {70, off(60)}}, one = {{0, on(63)}, {60, off(63)}};
        check(render(*make(with(settings, up)), 100, both, 20, 5.0f) == render(*make(settings), 100, one), name + ": a second key come to the note sounding");
    }
    // KB ZONE: SYNTH A above the split alone, the keys either side of it moved across
    const auto owner = make(with(quick, {{"piano.a.on", 0.0f}, {"split.on", 1.0f}, {"synth.a.zone", float(nordvst::zones::aloneCode(3))}}));
    auto& p = *owner;
    nordvst::zones::Split split;
    split.point = {false, true, false};
    split.width = {0, 0, 0};
    p.setSplit(split);
    const int first = nordvst::zones::kSplitKeys[std::size_t(nordvst::zones::splitIndex(split.point, split.position, 1))];
    for (const int by : {-6, 0, 6}) {
        set(p, "transp.on", 1.0f), set(p, "transp.value", float(by + 6));
        const float below = play(p, 20, {on(first - 1)});
        (void)play(p, 100, {off(first - 1)});
        const float above = play(p, 20, {on(first)});
        (void)play(p, 100, {off(first)});
        check(below < 1.0e-3f && above > 1.0e-3f, "the split tests the key played, at " + std::to_string(by));
    }
    // what stops the notes forgets them: another key then comes to the note of one still down, and sounds.
    // Known-bad: the note still counted as sounding, the key mute.
    const auto stopped = [&](const std::string& what, const char* only, auto&& stop) {
        const auto held = make(with(with(quick, up), {{only, 0.0f}}));
        (void)play(*held, 20, {on(60)});
        stop(*held);
        (void)play(*held, 100);
        set(*held, "transp.on", 0.0f);
        const float next = play(*held, 20, {on(63)});
        check(next > 1.0e-3f, what + ", then the key its note came to: " + std::to_string(next));
    };
    for (const char* only : {"piano.a.on", "synth.a.on"}) {
        const std::string name = only[0] == 's' ? "PIANO: " : "SYNTH: ";
        stopped(name + "PANIC", only, [](NordVstProcessor& q) { set(q, "plugin.panic", 1.0f); });
        stopped(name + "All Notes Off", only, [](NordVstProcessor& q) { (void)play(q, 1, {cc(123, 0)}); });
        stopped(name + "a new prepare", only, [](NordVstProcessor& q) { q.prepareToPlay(48000.0, kFrames); });
    }
    stopped("SYNTH A off and on", "piano.a.on", [](NordVstProcessor& q) {
        set(q, "synth.a.on", 0.0f);
        (void)play(q, 1);
        set(q, "synth.a.on", 1.0f);
    });
    stopped("a piano loaded", "synth.a.on", [](NordVstProcessor& q) { check(q.loadPiano(smallestPiano, 0), "the piano loads again"); });
    stopped("the piano taken out and back", "synth.a.on", [](NordVstProcessor& q) {
        q.clearPiano(0);
        check(q.loadPiano(smallestPiano, 0), "the piano loads again");
    });
    // a state keeps both; one from before version 10 may hold TRANSP on, where nothing read it: it opens off
    for (const int version : {9, 10}) {
        auto tree = make(up)->stateTree();
        tree.setProperty("stateVersion", version, nullptr);
        if (version < 10) tree.removeChild(tree.getChildWithProperty("id", "transp.value"), nullptr);
        juce::MemoryOutputStream bytes;
        tree.writeToStream(bytes);
        const auto opened = make({{"transp.value", 0.0f}});
        opened->setStateInformation(bytes.getData(), int(bytes.getDataSize()));
        const bool kept = get(*opened, "transp.on") == 1.0f && get(*opened, "transp.value") == 9.0f;
        const bool fresh = get(*opened, "transp.on") == 0.0f && get(*opened, "transp.value") == 7.0f;
        check(version < 10 ? fresh : kept, "a state of version " + std::to_string(version) + (version < 10 ? " opens untransposed, at +1" : " keeps TRANSP and its value"));
    }
}

// PIANO A's ON put out with a key down, or held by the pedal: word for word the layer left on, its LEVEL
// included, to the end of the release; the layer then starts no key until it is lit again. Known-bad: the
// layer cut at its ON.
void pianoLayerOut() {
    for (const bool pedal : {false, true}) {
        const std::string what = std::string("PIANO A put out, ") + (pedal ? "the pedal holding its key" : "its key down") + ": ";
        const auto held = [&](bool putOut) {
            auto p = make({{"synth.a.on", 0.0f}});
            (void)render(*p, 10, {{0, cc(64, pedal ? 127 : 0)}, {0, on(60)}});
            if (pedal) (void)render(*p, 2, {{0, off(60)}});
            if (putOut) set(*p, "piano.a.on", 0.0f);
            set(*p, "piano.a.level", 0.5f);
            (void)p->takeLayerPeak(0);
            auto x = render(*p, 20, {});
            const float meter = p->takeLayerPeak(0);
            const auto release = render(*p, 20, {{0, pedal ? cc(64, 0) : off(60)}});
            x.insert(x.end(), release.begin(), release.end());
            return std::tuple(std::move(p), x, meter);
        };
        const auto [out, sound, meter] = held(true);
        const auto [left, same, its] = held(false);
        check(sound == same && meter == its && meter > 1.0e-3f, what + "it sounds on at its LEVEL, and its meter moves, " + std::to_string(meter));
        (void)play(*out, 200);
        (void)out->takeLayerPeak(0);
        check(play(*out, 20, {on(64)}) < 1.0e-6f && out->takeLayerPeak(0) < 1.0e-6f, what + "then no key starts");
        (void)play(*out, 1, {off(64)});
        set(*out, "piano.a.on", 1.0f);
        check(play(*out, 20, {on(64)}) > 1.0e-3f, what + "lit again, one does");
    }
    // a piano loaded, or taken out, on the layer put out ends what it held
    for (const bool load : {true, false}) {
        const auto p = make({{"synth.a.on", 0.0f}});
        (void)play(*p, 10, {on(60)});
        set(*p, "piano.a.on", 0.0f);
        (void)play(*p, 2);
        if (load) check(p->loadPiano(smallestPiano, 0), "the piano loads again");
        else p->clearPiano(0);
        (void)play(*p, 20);
        check(play(*p, 20) < 1.0e-6f, std::string("a piano ") + (load ? "loaded" : "taken out") + " on the layer put out: silent");
    }
}

// PIANO ON and SYNTH ON (manual pp. 23, 27; the firmware run, docs/references.md): off, a section starts no
// key; a key held when it goes off sounds on to its key-up, and KB HOLD's on (p. 36). Its layers keep their ON.
// Known-bad: the switch not read, and one that cuts what it holds.
void sections() {
    const auto silent = [](const std::vector<float>& x) { return std::all_of(x.begin(), x.end(), [](float v) { return std::abs(v) < 1.0e-6f; }); };
    struct Case { const char *on, *other; };
    for (const auto& s : {Case{"piano.section.on", "synth.section.on"}, Case{"synth.section.on", "piano.section.on"}}) {
        const std::string what = std::string(s.on) + ": ";
        const auto with = [&](const char* id, float value) { return make({{s.other, 0.0f}, {"synth.a.release", 0.0f}, {id, value}}); };
        check(!silent(render(*with(s.on, 1.0f), 20, {{0, on(60)}})), what + "on, a key sounds");
        const auto p = with(s.on, 0.0f);
        check(silent(render(*p, 20, {{0, on(60)}, {10, off(60)}})), what + "off, none does");
        set(*p, s.on, 1.0f);
        check(!silent(render(*p, 20, {{0, on(60)}})), what + "on again, layer A sounds");
        // put off under a held key, against the switch left alone
        const auto held = [&](bool putOff) {
            const auto q = with(s.on, 1.0f);
            (void)render(*q, 10, {{0, on(60)}});
            if (putOff) set(*q, s.on, 0.0f);
            return render(*q, 40, {{20, off(60)}});
        };
        const auto kept = held(true);
        check(!silent(kept) && kept == held(false), what + "put off under a held key, the key sounds on to its end");
    }
    const auto p = make({{"piano.section.on", 0.0f}, {"synth.a.release", 0.0f}, {"synth.kb.hold", 1.0f}});
    (void)render(*p, 10, {{0, on(60)}, {5, off(60)}});
    set(*p, "synth.section.on", 0.0f);
    (void)render(*p, 20, {});   // past a release
    check(!silent(render(*p, 20, {})), "KB HOLD's note sounds on with SYNTH off");
    // a state keeps the switches; one from before them opens with both on, whatever the instance had
    const auto owner = make({{"piano.section.on", 0.0f}, {"synth.section.on", 0.0f}});
    for (const bool old : {false, true}) {
        auto tree = owner->stateTree();
        for (const char* id : {"piano.section.on", "synth.section.on"})
            if (old) tree.removeChild(tree.getChildWithProperty("id", id), nullptr);
        juce::MemoryOutputStream bytes;
        tree.writeToStream(bytes);
        const float had = old ? 0.0f : 1.0f;
        const auto opened = make({{"piano.section.on", had}, {"synth.section.on", had}});
        opened->setStateInformation(bytes.getData(), int(bytes.getDataSize()));
        check(get(*opened, "piano.section.on") == float(old) && get(*opened, "synth.section.on") == float(old),
              old ? "a state from before the sections' ON opens with both on" : "a state keeps both off");
    }
}

}  // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    for (const auto& f : std::make_unique<NordVstProcessor>()->availablePianos())
        if (!smallestPiano.existsAsFile() || f.getSize() < smallestPiano.getSize()) smallestPiano = f;
    if (!smallestPiano.existsAsFile()) {
        std::printf("  no piano in content/piano: nothing played\n");
        return 2;
    }
    panic();
    lamp();
    sustain();
    holdAndPedal();
    holdAgain();
    layerOut();
    pianoLayerOut();
    programs();
    bend();
    effects();
    transpose();
    sections();
    std::printf("%s\n", failures == 0 ? "PASS" : "FAILED");
    return failures == 0 ? 0 : 1;
}
