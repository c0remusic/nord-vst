// The plugin exposes exactly the panel's controls, and nothing else.
//
// The parameter set is generated from the composed panel, which means the way
// it can go wrong is not a typo — it is the generator and the processor
// drifting apart, or JUCE silently refusing an id. Both are invisible until a
// host shows a parameter list with a hole in it, so they are checked here:
//
//   * one parameter per row of `kParameters`, and no more — two rows sharing
//     an id collapse into one and the panel silently loses a control;
//   * every id present and unique, so a renamed control cannot quietly vanish;
//   * every kind mapped to the JUCE class that carries it — a choice that
//     became a float would automate between two names.
//
// **What it cannot see, found by calibrating it**: dropping a control from the
// composed panel passes here. The header and the openings list are generated
// from one table in one pass, so a row missing from both leaves this test
// comparing a consistent pair. That gap is covered upstream and named rather
// than papered over — `tools/emit_layout.py --check` fails when the header is
// older than the table, and `tools/layout_check.py` counts what the table
// holds. This test's scope is the header against the processor.
//
// No audio, no editor, no window. Constructing the processor is enough.

#include "../source/plugin/PluginEditor.h"
#include "../source/plugin/PluginProcessor.h"
#include "../source/plugin/SoundInit.h"
#include "../source/synth/waves.h"

#include <algorithm>
#include <iostream>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>

namespace {

// A SYNTH part's parameter on layer A (ticket 19: `synth.octave` is `synth.a.octave`); any other id
// as it is.
std::string layerA(std::string_view id) { return nordvst::panel::focusedId(id, {"synth", "a"}); }

int failures = 0;

void check(bool ok, const std::string& what) {
    if (ok) return;
    std::cerr << "  FAIL  " << what << '\n';
    ++failures;
}


// **One press, through the host's own parameter.** PanelGesture.h decides what
// a part does; this checks the value it leaves on the JUCE parameter, which is
// where a choice's index meets its normalised value.
void press(NordVstProcessor& processor, const char* id, float along = 0.5f) {
    using namespace nordvst::panel;
    const auto* part = nordvst::panel::opening(id);
    if (part == nullptr) return check(false, std::string("no opening ") + id);
    const auto g = gestureFor(*part, along, "piano");
    auto* param = processor.state().getParameter(g.param->id);
    param->setValueNotifyingHost(pressedValue(*param, g));
}

std::string current(NordVstProcessor& processor, const char* id) {
    return processor.state().getParameter(id)->getCurrentValueAsText().toStdString();
}

void checkPresses() {
    const auto owner = std::make_unique<NordVstProcessor>();  // too large for the stack
    NordVstProcessor& processor = *owner;
    const auto before = processor.state().getRawParameterValue("split.on")->load();
    press(processor, "split.on");
    check(processor.state().getRawParameterValue("split.on")->load() != before, "SPLIT toggles");
    press(processor, "piano.unison.2");
    check(current(processor, "piano.a.unison") == "2", "UNISON's 2 lamp picks 2, not " + current(processor, "piano.a.unison"));
    // KB ZONE is the firmware's zone code, 5 (the whole keyboard) by default; the cap steps codes
    press(processor, "piano.zone.select");
    check(current(processor, "piano.a.zone") == "2-4", "ZONE steps from code 5 to 6, not " + current(processor, "piano.a.zone"));
    for (int i = 0; i < 12; ++i) press(processor, "piano.zone.select");
    check(current(processor, "piano.a.zone") == "2-4", "ZONE wraps through its 12 codes");
    for (int i = 0; i < 3; ++i) press(processor, "piano.octave.down");  // from 0
    check(current(processor, "piano.a.octave") == "-2", "OCTAVE stops at -2, not " + current(processor, "piano.a.octave"));
    press(processor, "piano.octave.up");
    check(current(processor, "piano.a.octave") == "-1", "OCTAVE steps up to -1");
    press(processor, "piano.select", 0.2f);
    check(current(processor, "piano.a.select") == "MISC", "the paddle's top steps back to the end, not " + current(processor, "piano.a.select"));
}
}  // namespace

int main() {
    using namespace nordvst::panel;

    const auto owner = std::make_unique<NordVstProcessor>();  // too large for the stack
    NordVstProcessor& processor = *owner;
    const auto& params = processor.getParameters();

    std::cout << "  " << params.size() << " parameters, table says "
              << kParameterCount << '\n';
    check(std::size_t(params.size()) == kParameterCount,
          "the processor's parameter count is the table's");

    std::unordered_map<std::string, juce::AudioProcessorParameter*> byId;
    for (auto* param : params)
        if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(
                param))
            byId[withId->paramID.toStdString()] = param;

    // Two rows sharing an id would build one parameter and pass every
    // per-row test below, because both rows would find it.
    std::unordered_map<std::string, int> seen;
    for (const auto& spec : kParameters) ++seen[spec.id];
    for (const auto& [id, count] : seen)
        check(count == 1, "the table names " + id + " once, not "
                              + std::to_string(count) + " times");

    int levels = 0, toggles = 0, choices = 0;
    for (const auto& spec : kParameters) {
        const auto found = byId.find(spec.id);
        if (found == byId.end()) {
            check(false, std::string("missing parameter ") + spec.id);
            continue;
        }
        auto* param = found->second;
        switch (spec.kind) {
        case ParamKind::level:
            ++levels;
            check(dynamic_cast<juce::AudioParameterFloat*>(param) != nullptr,
                  std::string(spec.id) + " is a level and should be a float");
            break;
        case ParamKind::toggle:
            ++toggles;
            check(dynamic_cast<juce::AudioParameterBool*>(param) != nullptr,
                  std::string(spec.id) + " is a toggle and should be a bool");
            break;
        case ParamKind::choice: {
            ++choices;
            auto* choice = dynamic_cast<juce::AudioParameterChoice*>(param);
            check(choice != nullptr,
                  std::string(spec.id) + " is a choice and should be one");
            if (choice != nullptr)
                check(choice->choices.size() == spec.optionCount,
                      std::string(spec.id) + " carries "
                          + std::to_string(spec.optionCount) + " names");
            break;
        }
        }
    }

    std::cout << "  " << levels << " level, " << toggles << " toggle, "
              << choices << " choice\n";

    // A host is offered for automation what something reads, and no more: PANIC, not TAP.
    std::string unoffered;
    for (const auto& spec : kParameters)
        if (const auto it = byId.find(spec.id); it != byId.end() && !it->second->isAutomatable()) unoffered += std::string(spec.id) + " ";
    check(unoffered == "clock.tap host.fxa host.fxb host.fxc host.piano piano.a.model piano.a.select piano.b.model piano.b.select "
                       "piano.list plugin.midi plugin.size preset.piano preset.synth program.select program.store "
                       "program.store_as synth.list synth.model synth.select ",
          "not automatable: " + unoffered);

    // Every opening that *should* have one does, which is the other direction:
    // a control the panel draws and the table forgot would pass every test
    // above.
    // A knob of a block that edits the focused layer (MOD 2) is one level per
    // PIANO layer and one per SYNTH layer (ticket 21: the FX layer focuses pick which).
    // And a part that edits the layer its section's focus chooses, one per layer (ticket 19).
    int controls = 0;
    const auto copies = [&](std::string_view id) {
        const int synth = int(std::size(kSynthLayers)), piano = int(std::size(kPianoLayers));
        return isFocused(id) ? piano + synth : isSynthLayered(id) ? synth : isPianoLayered(id) ? piano : 1;
    };
    for (const auto& part : kOpenings)
        if (part.kind == Kind::knob || part.kind == Kind::fader)
            controls += copies(part.id);
    // and a level a cap's context gives the display's dials (kDialContexts)
    // with no opening of its own (the oscillator envelope's three times), once; a Wave 2 page's
    // level the host lists already (kHostOnly, the sample filter's FREQ) is counted there
    const auto hostOnly = [](std::string_view id) {
        return std::find(std::begin(kHostOnly), std::end(kHostOnly), id) != std::end(kHostOnly);
    };
    std::set<std::string_view> dialed;
    for (const auto& c : kDialContexts)
        if (c.param != nullptr && opening(c.param) == nullptr   // PITCH / SMP's third dial has none
            && !hostOnly(layerA(c.param)))
            if (const auto* p = parameter(layerA(c.param)); p != nullptr && p->kind == ParamKind::level)
                dialed.insert(c.param);
    for (const auto id : dialed) controls += copies(id);
    // and the levels the host lists with no control on the panel (kHostOnly: VIBRATO's menu, the LFO's RATE and AMOUNT)
    for (const char* id : kHostOnly)
        if (const auto* p = parameter(id); p != nullptr && p->kind == ParamKind::level) ++controls;
    // Both sides of this come out of one generated file, so it is a
    // consistency check on the table and not an independent reading of the
    // panel. It still catches the generator classifying a knob as a toggle.
    check(levels == controls,
          "every knob and fader is a level — " + std::to_string(controls)
              + " on the panel");

    // **A cap that moves a value is not a parameter.** OCTAVE's two caps
    // shift a note offset up and down; automating "the up cap" is automating a
    // gesture, and a host that recorded it would replay a press rather than a
    // position. What the pair moves is the parameter, and the caps are how a
    // player moves it — the same shape as a rocker over its lamp column, which
    // the table already reads that way.
    for (const auto& [id, count] : seen) {
        const auto suffix = id.substr(id.find_last_of('.') + 1);
        check(suffix != "up" && suffix != "down" && suffix != "prev"
                  && suffix != "next",
              id + " is a stepper and should not be a parameter");
    }

    // And what the OCTAVE caps move is one control, printed once on the panel.
    for (const char* id : {"piano.octave", "synth.octave"}) {
        const auto found = byId.find(layerA(id));
        check(found != byId.end(),
              std::string(id) + " is the value its two caps move");
        if (found == byId.end()) continue;
        auto* choice = dynamic_cast<juce::AudioParameterChoice*>(found->second);
        check(choice != nullptr, std::string(id) + " steps, so it is a choice");
        if (choice != nullptr)
            check(choice->choices.size() == 5,
                  std::string(id) + " spans two octaves either way");
    }

    // **A list whose lamps can all be dark has an off position**, and which
    // lists those are is read off the photographs rather than assumed: a
    // column with no lamp lit in a frame where other lamps are lit has an off
    // state, because the instrument is plainly powered. UNISON and DYN COMP
    // both read dark on `stage4_piano.webp`; VOICE reads dark on
    // `stage4_synth.webp`, which is what *poly* looks like when MONO and
    // LEGATO are the only two names.
    //
    // TIMBRE read lit, but its off is the firmware's kEq 0 (npno/timbre.hpp).
    //
    // The lists not here are the ones a photograph shows lit: PIANO SELECT,
    // KB TOUCH and the four effect types always have a position.
    for (const char* id : {"piano.unison", "synth.unison", "piano.dyncomp",
                           "synth.voice", "piano.timbre"}) {
        const auto found = byId.find(layerA(id));
        check(found != byId.end(), std::string(id) + " is on the panel");
        if (found == byId.end()) continue;
        auto* choice = dynamic_cast<juce::AudioParameterChoice*>(found->second);
        check(choice != nullptr, std::string(id) + " is a choice");
        if (choice == nullptr) continue;
        check(choice->choices[0] == "OFF",
              std::string(id) + " can be off, and off is where it starts");
        check(choice->getIndex() == 0,
              std::string(id) + " defaults to off");
    }

    // **ACOUSTICS is three switches, not a list.** `stage4_piano.webp` has
    // STRING RES and PED NOISE lit at the same time, which no one-of-N control
    // can be, so a single choice could never express the state the photograph
    // is in. Ticket 17.
    for (const char* id : {"piano.acoustics.soft_rel",
                           "piano.acoustics.string_res",
                           "piano.acoustics.ped_noise"}) {
        const auto found = byId.find(layerA(id));
        check(found != byId.end(), std::string(id) + " is its own switch");
        if (found == byId.end()) continue;
        check(dynamic_cast<juce::AudioParameterBool*>(found->second) != nullptr,
              std::string(id) + " is a toggle");
    }
    check(byId.find("piano.acoustics") == byId.end(),
          "and ACOUSTICS is not one control over the three");

    // **CAT and WAVE are positions read in TYPE's context** (analog-port tickets 05 and
    // 08): CAT has one per category of the type with the most (waves.h, wave_bank.h),
    // WAVE one per wave of the largest category of either type.
    {
        namespace sy = nordvst::synth;
        const auto* type = dynamic_cast<juce::AudioParameterChoice*>(byId[layerA("synth.osc.type")]);
        const auto* cat = dynamic_cast<juce::AudioParameterChoice*>(byId[layerA("synth.osc.cat")]);
        const auto* wave = dynamic_cast<juce::AudioParameterChoice*>(byId[layerA("synth.osc.wave")]);
        check(type != nullptr && cat != nullptr && wave != nullptr, "TYPE, CAT and WAVE are lists");
        if (type != nullptr && cat != nullptr && wave != nullptr) {
            int largest = std::max({sy::kFmIWaves, sy::kW2AnalogWaves, sy::w2::kWaveTables});
            for (const auto& c : sy::kWaveCategories) largest = std::max(largest, c.count);
            for (const auto& c : sy::wave_bank::kCategories) largest = std::max(largest, c.count);
            const int cats = std::max({int(std::size(sy::kWaveCategories)), int(std::size(sy::wave_bank::kCategories)),
                                       sy::kFmCategories, sy::kW2FmCat + sy::w2::kFmCategories});
            check(cats == sy::kCatPositions && largest == sy::kWavePositions,
                  "kCatPositions and kWavePositions are the largest type's and category's");
            check(type->choices.size() == 4 && type->choices[sy::kTypeAnalog] == "ANALOG"
                      && type->choices[sy::kTypeWave] == "WAVE" && type->choices[sy::kTypeFm] == "FM"
                      && type->choices[sy::kTypeW2] == "W2",
                  "TYPE lists ANALOG, WAVE, FM and W2, in selectedWave's order");
            check(cat->choices.size() == cats, "CAT has a position per category of the largest type");
            check(wave->choices.size() == largest, "WAVE has one position per wave of the largest category");
            // a fresh instance opens on PURE Sine, the firmware's first ANALOG wave (the user's
            // choice, ticket 10)
            const int w = sy::selectedWave(type->getIndex(), cat->getIndex(), wave->getIndex());
            const auto names = sy::waveNames(w);
            check(std::string(names.type) == "ANALOG" && std::string(names.category) == "PURE" && names.wave == "Sine",
                  "the default wave is ANALOG PURE Sine");
        }
    }

    // **W2 is OSC TYPE's fourth choice** (wave2-port ticket 88): the state stores the type's
    // index, so a state saved with three choices (index 0..2) reloads on the same type. The saved
    // tree's value is rewritten to each old index and loaded back.
    {
        namespace sy = nordvst::synth;
        const std::string typeId = layerA("synth.osc.type");
        juce::MemoryBlock saved;
        processor.getStateInformation(saved);
        int same = 0;
        // the indices a state saved with three choices holds, as literals: the types they name
        // there must keep them
        static_assert(sy::kTypeAnalog == 0 && sy::kTypeWave == 1 && sy::kTypeFm == 2);
        for (int index : {0, 1, 2}) {
            auto tree = juce::ValueTree::readFromData(saved.getData(), saved.getSize());
            auto param = tree.getChildWithProperty("id", juce::String(typeId));
            param.setProperty("value", float(index), nullptr);
            juce::MemoryBlock old;
            juce::MemoryOutputStream stream(old, false);
            tree.writeToStream(stream);
            stream.flush();
            const auto other = std::make_unique<NordVstProcessor>();
            other->setStateInformation(old.getData(), int(old.getSize()));
            const auto* type = dynamic_cast<juce::AudioParameterChoice*>(other->state().getParameter(typeId));
            same += param.isValid() && type != nullptr && type->getIndex() == index
                    && type->getCurrentChoiceName() == juce::String(std::array{"ANALOG", "WAVE", "FM"}[index]);
        }
        check(same == 3, "a state saved before W2 reloads on its OSC TYPE (index 0..2 unchanged)");
    }

    // **CAT grew from 10 to 12 positions** (wave2-port ticket 96, W2 FM's ten categories): the state
    // stores CAT's index, so a state saved before reloads on the same wave. Written: FM's Inharmonic C
    // at +18 (CAT 7, WAVE 30) and ANALOG's sixth category (CAT 5), where the old normalised values
    // (7 / 9, 5 / 9) would land on other categories, not the ends, which clamp back. What does move is
    // a host's automation of CAT, which holds the normalised value.
    {
        namespace sy = nordvst::synth;
        juce::MemoryBlock saved;
        processor.getStateInformation(saved);
        int same = 0;
        for (const auto [type, cat, wave] : {std::array{sy::kTypeFm, 7, 30}, std::array{sy::kTypeAnalog, 5, 0}}) {
            auto tree = juce::ValueTree::readFromData(saved.getData(), saved.getSize());
            const auto put = [&](const char* id, int index) {
                tree.getChildWithProperty("id", juce::String(layerA(id))).setProperty("value", float(index), nullptr);
            };
            put("synth.osc.type", type), put("synth.osc.cat", cat), put("synth.osc.wave", wave);
            juce::MemoryBlock old;
            juce::MemoryOutputStream stream(old, false);
            tree.writeToStream(stream);
            stream.flush();
            const auto other = std::make_unique<NordVstProcessor>();
            other->setStateInformation(old.getData(), int(old.getSize()));
            const auto index = [&](const char* id) {
                const auto* p = dynamic_cast<juce::AudioParameterChoice*>(other->state().getParameter(layerA(id)));
                return p == nullptr ? -1 : p->getIndex();
            };
            const int w = sy::selectedWave(index("synth.osc.type"), index("synth.osc.cat"), index("synth.osc.wave"));
            same += w == sy::selectedWave(type, cat, wave);
        }
        check(same == 2, "a state saved with 10 CATs reloads on the same waves (FM Inharmonic C +18, ANALOG CAT 5)");
    }

    // Ticket 12's defaults: the table's (tools/emit_layout.py DEFAULTS) are the section's own
    // Settings, and DLY TIME's names are the section's law (vibratoDelaySeconds)
    {
        using Section = nordvst::synth::AnalogSection;
        const Section::Settings fresh;
        const auto def = [](const char* id) { return parameter(layerA(id))->defaultValue; };
        const auto byteOf = [](float v) { return int(std::lround(127.0f * v)); };
        const bool same = byteOf(def("synth.glide")) == fresh.glide && int(def("synth.octave")) - 2 == fresh.octave
                          && int(def("synth.vibrato.delay")) == fresh.vibratoDelay
                          && byteOf(def("synth.vibrato.rate")) == fresh.vibratoRate
                          && int(std::lround(Section::kVibratoAmountMax * def("synth.vibrato.amount"))) == fresh.vibratoAmount
                          && int(def("synth.vibrato")) == fresh.vibrato && int(def("synth.voice")) == fresh.voiceMode
                          && int(def("synth.voice.prio")) == fresh.priority
                          // ticket 13's LFO
                          && int(def("synth.lfo.wave")) == fresh.lfoWave && int(def("synth.lfo.dest")) == fresh.lfoDest
                          && byteOf(def("synth.lfo.rate")) == fresh.lfoRate
                          && byteOf(def("synth.lfo.amount")) == fresh.lfoAmount;
        check(same, "ticket 12's and 13's parameter defaults are the section's Settings");
        // ticket 14's arpeggiator: its parameters open on Arpeggiator::Settings, KB HOLD on KbHold's
        // (a fresh one passes a key-up on: hold off)
        const nordvst::synth::Arpeggiator::Settings arp;
        nordvst::synth::KbHold hold;
        const bool arpSame = (def("synth.arp.run") > 0.5f) == arp.run && int(def("synth.arp.mode")) == int(arp.mode)
                             && nordvst::synth::arpDirectionFromPanel(int(def("synth.arp.dir"))) == arp.direction
                             && (def("synth.arp.zigzag") > 0.5f) == arp.zigzag
                             && (def("synth.arp.kbsync") > 0.5f) == arp.kbSync
                             && byteOf(def("synth.arp.rate")) == arp.rate && byteOf(def("synth.arp.range")) == arp.range
                             && int(def("synth.arp.pattern")) == arp.pattern
                             && (def("synth.kb.hold") > 0.5f) == !hold.keyUp(60);
        check(arpSame, "ticket 14's parameter defaults are the arpeggiator's Settings");
        // ticket 15's: the tune lists centred on "0", and every default the section's Settings
        const auto zeroAt = [&](const char* id) {
            const auto* list = parameter(layerA(id));
            const int mid = (list->optionCount - 1) / 2;
            return juce::String(list->options[mid]) == "0" ? mid : -1000;
        };
        const bool stageSame = int(def("synth.osc.tune.coarse")) - zeroAt("synth.osc.tune.coarse") == fresh.tuneCoarse
                               && int(def("synth.osc.tune.fine")) - zeroAt("synth.osc.tune.fine") == fresh.tuneFine
                               && int(def("synth.ampenv.vel")) == fresh.ampVelocity
                               && (def("synth.filter.on") > 0.5f) == fresh.filterOn
                               && byteOf(def("synth.a.level")) == fresh.layerLevel;
        check(stageSame, "ticket 15's parameter defaults are the section's Settings");
        // the PATTERN list names arp_patterns.h's patterns, in its order (the list upper-cases them)
        const auto* list = parameter(layerA("synth.arp.pattern"));
        bool named = list->optionCount == nordvst::synth::kArpPatterns;
        for (int i = 0; named && i < list->optionCount; ++i)
            named = juce::String(list->options[i]) == juce::String(nordvst::synth::kArpPattern[i].name).toUpperCase();
        check(named, "the PATTERN list is arp_patterns.h's names, in its order");
        const auto* dly = parameter(layerA("synth.vibrato.delay"));
        bool names = dly->optionCount == 30;
        for (int i = 0; names && i < dly->optionCount; ++i)
            names = std::abs(std::stod(dly->options[i]) - Section::vibratoDelaySeconds(i)) < 1e-9;
        check(names, "DLY TIME's names are the section's 0.1 .. 3.0 s");
    }

    // A fresh instance opens on sounds a player would have chosen: SOUND INIT's on every SYNTH layer, and on
    // A, where the first sample is loaded, that sample's own settings. Its knobs at the middle were a 64 ATTACK,
    // a note some 200 ms late.
    {
        NordVstProcessor fresh;
        const auto off = [&](const nordvst::panel::Imported& want) {
            int n = 0;
            for (const auto& v : want.values) n += std::abs(fresh.state().getRawParameterValue(juce::String(v.id))->load() - v.value) > 1e-4f;
            return n;
        };
        const auto samples = NordVstProcessor::availableSamples();
        juce::MemoryBlock raw;
        const bool read = !samples.isEmpty() && samples.getFirst().loadFileAsData(raw);
        const auto first = nordvst::nsmp::loadInstrument({static_cast<const std::uint8_t*>(raw.getData()), raw.getSize()});
        for (int l = 0; l < 3; ++l) {
            const bool own = l == 0 && read && first.own;
            const auto want = own ? nordvst::panel::sampleSettings(l, *first.own) : nordvst::panel::soundInit(l, false, false);
            check(!want.values.empty() && off(want) == 0, "a fresh SYNTH layer " + std::to_string(l) + " opens on its sound's settings");
        }
        check(fresh.state().getRawParameterValue("synth.a.attack")->load() * 127.0f < 11.0f, "its ATTACK is 3 ms or less");
        check(!fresh.edited(), "and no E is lit");
    }

    checkPresses();
    if (failures == 0) std::cout << "  PASS\n";
    return failures == 0 ? 0 : 1;
}
