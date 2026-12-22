#include "PluginProcessor.h"
#include "PanelBridge.h"
#include "PanelGesture.h"
#include "PluginEditor.h"
#include "SoundInit.h"
#include "StageImport.h"
#include "Wave2Import.h"
#include "nsmp/category.hpp"
#include "synth/w2_wheel.h"

#include <algorithm>

namespace {

// Where the decoded Nord library lives. Gitignored and fetched separately, so
// the plugin looks for it rather than embedding it: see docs/references.md.
juce::File findContentDirectory();

// Found once: a walk of the disk, and the editor asks for it on every paint (programFile).
const juce::File& contentDirectory() {
    static const juce::File content = findContentDirectory();
    return content;
}

juce::File findContentDirectory() {
    // Walk up from the binary until a `content` directory holding `samples` or
    // `piano` appears. That finds it whether the plugin is running from the
    // build tree or installed beside the repository.
    auto dir = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
    for (int i = 0; i < 8 && dir.exists(); ++i) {
        dir = dir.getParentDirectory();
        auto candidate = dir.getChildFile("content");
        if (candidate.getChildFile("samples").isDirectory()
            || candidate.getChildFile("piano").isDirectory())
            return candidate;
    }
#ifdef NORDVST_CONTENT_DIR
    // installed outside the tree (a VST3 folder): the content of the repository it was built from
    if (const juce::File built(NORDVST_CONTENT_DIR); built.getChildFile("samples").isDirectory()
                                                   || built.getChildFile("piano").isDirectory())
        return built;
#endif
    return {};
}

// The file of `files` whose name without extension is `name`; none if absent.
juce::File named(const juce::Array<juce::File>& files, const juce::var& name) {
    const auto wanted = name.toString();
    for (const auto& file : files)
        if (wanted.isNotEmpty() && file.getFileNameWithoutExtension() == wanted) return file;
    return {};
}

// A `.nsmp` file's instrument, decoded; nullptr for one that does not read.
std::unique_ptr<nordvst::nsmp::Instrument> decodeSample(const juce::File& file) {
    juce::MemoryBlock raw;
    if (!file.loadFileAsData(raw)) return nullptr;
    // the instrument owns what it decodes: the file's bytes are not kept
    auto loaded = std::make_unique<nordvst::nsmp::Instrument>(
        nordvst::nsmp::loadInstrument({static_cast<const std::uint8_t*>(raw.getData()), raw.getSize()}));
    return loaded->ok ? std::move(loaded) : nullptr;
}

// A `.npno` file opened for streaming, its strokes still decoding (StreamedPiano::open); nullptr
// for one that does not read.
std::unique_ptr<nordvst::npno::StreamedPiano> openPiano(const juce::File& file) {
    auto loaded = nordvst::npno::StreamedPiano::open(std::filesystem::path(file.getFullPathName().toWideCharPointer()));
    return loaded && loaded->instrument().ok ? std::move(loaded) : nullptr;
}

// A sample of the library (`.nsmp`, `.nsmp3`, ...), as availableSamples() lists them.
bool isSampleFile(const juce::File& file) {
    return file.getFileExtension().startsWithIgnoreCase(".nsmp");
}

// Every file matching `pattern` of the user's library folder `library` (ns4::kLibraryFolders), or of
// `content/<where>` without one, in name order.
juce::Array<juce::File> contentFiles(const char* library, const char* where, const char* pattern) {
    juce::Array<juce::File> found;
    const auto own = NordVstProcessor::defaultPatchFolder().getChildFile(library);
    const auto dir = own.isDirectory() ? own : contentDirectory().getChildFile(where);
    if (!dir.isDirectory()) return found;
    for (const auto& entry : juce::RangedDirectoryIterator(dir, false, pattern))
        found.add(entry.getFile());
    found.sort();
    return found;
}

// The tune lists' index of 0: their middle (-24..+24, -50..+50; panel_params_test holds them so).
constexpr int kTuneCoarseZero = (int(std::size(nordvst::panel::ksynth_osc_tune_coarse_options)) - 1) / 2;
constexpr int kTuneFineZero = (int(std::size(nordvst::panel::ksynth_osc_tune_fine_options)) - 1) / 2;
// A layer's PAN fader over its travel: -kPan..kPan (layerPanSynX's range), the middle 0.
constexpr int kPan = nordvst::synth::AnalogSection::kPanSteps;

}  // namespace

juce::AudioProcessorValueTreeState::ParameterLayout
NordVstProcessor::panelLayout() {
    using namespace nordvst::panel;
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    // **Every parameter comes out of the generated table**, so the set a host
    // sees is the set the panel draws — 84 of them, and adding a control to
    // `compose_panel.py` adds its parameter here without anyone touching this
    // file. The alternative is a hand-kept list, which is the thing that let
    // the old `PanelLayout.h` describe a panel nobody had composed for months.
    //
    // The defaults are the only thing chosen here, and they are chosen the
    // dullest way there is: a level at the middle, a cap off, a list at its
    // first name. Nothing downstream reads any of them yet, so a default that
    // meant something would be a claim about behaviour that does not exist.
    // One exception: MASTER LEVEL opens at full. It is read, and at the middle
    // a fresh instance played one soft sample at about -35 dBFS, which is
    // silence on a monitor turned down. Full is the hardware's unity.
    // And FX FOCUS opens on SYNTH: a fresh instance loads a sample and no
    // piano, so the layer the effects edit is the one that sounds.
    // And GLIDE opens off (ticket 12): it is read, and at the middle a MONO
    // note would slide in over a second an octave. VIBRATO's DLY TIME opens
    // on the firmware's 0.7 s, SYNTH's OCTAVE SHIFT on 0. Every default is the
    // generated table's (tools/emit_layout.py DEFAULTS).
    // Nothing reads these: they stay for the projects that hold them, and a host offers no automation of
    // what would do nothing. What they name works another way, as a command or on the MENU display.
    constexpr std::string_view unread[] = {
        "clock.tap", "host.fxa", "host.fxb", "host.fxc", "host.piano", "piano.a.model", "piano.a.select",
        "piano.b.model", "piano.b.select", "piano.list", "plugin.midi", "plugin.size", "preset.piano",
        "preset.synth", "program.select", "program.store", "program.store_as", "synth.list", "synth.model",
        "synth.select"};
    for (const auto& spec : kParameters) {
        const bool read = std::find(std::begin(unread), std::end(unread), spec.id) == std::end(unread);
        const juce::ParameterID id{spec.id, 1};
        const juce::String name{spec.label};
        switch (spec.kind) {
        case ParamKind::level:
            layout.add(std::make_unique<juce::AudioParameterFloat>(
                id, name, juce::NormalisableRange<float>(0.0f, 1.0f), spec.defaultValue,
                juce::AudioParameterFloatAttributes().withAutomatable(read)));
            break;
        case ParamKind::toggle:
            layout.add(std::make_unique<juce::AudioParameterBool>(id, name, spec.defaultValue > 0.5f,
                                                                    juce::AudioParameterBoolAttributes().withAutomatable(read)));
            break;
        case ParamKind::choice: {
            juce::StringArray options;
            for (int i = 0; i < spec.optionCount; ++i)
                options.add(spec.options[i]);
            layout.add(std::make_unique<juce::AudioParameterChoice>(id, name, options, int(spec.defaultValue),
                                                                      juce::AudioParameterChoiceAttributes().withAutomatable(read)));
            break;
        }
        }
    }
    return layout;
}

// The WAVE type's tables: content/firmware/ns4_bank0_CODE.bin, which tools/ns4_os_extract.py
// writes from the Nord Stage 4 OS update (never committed). Read once for the process, by the
// first instance, and immutable afterwards.
static const nordvst::synth::WaveBank& sharedWaveBank() {
    static const nordvst::synth::WaveBank bank = nordvst::synth::loadWaveBank(std::filesystem::path(
        contentDirectory().getChildFile("firmware").getChildFile("ns4_bank0_CODE.bin").getFullPathName().toWideCharPointer()));
    return bank;
}

// OSC TYPE W2's wave tables: content/wave2/bank0_CODE.bin, the Wave 2 OS v1.24 (never committed), read once likewise.
static const nordvst::synth::w2::WaveTableImage& sharedW2Tables() {
    static const nordvst::synth::w2::WaveTableImage image = nordvst::synth::w2::loadWaveTables(std::filesystem::path(
        contentDirectory().getChildFile("wave2").getChildFile("bank0_CODE.bin").getFullPathName().toWideCharPointer()));
    return image;
}

// OSC TYPE W2's FM words: content/wave2/fm_words.bin, which tools/wave2/w2_fm_words.py writes from the
// Wave 2 OS (never committed), read once likewise.
static const nordvst::synth::w2::FmBank& sharedW2Fm() {
    static const nordvst::synth::w2::FmBank bank = nordvst::synth::w2::loadFmBank(std::filesystem::path(
        contentDirectory().getChildFile("wave2").getChildFile("fm_words.bin").getFullPathName().toWideCharPointer()));
    return bank;
}

// The parameters that are the instance's and not the sound's: a program neither stores nor moves them, a
// project keeps them, but for a MORPH ASSIGN key lit. MASTER LEVEL (manual p. 38), BYPASS and PANIC; the MORPH
// ASSIGN lamps and the display's page; the keys that hold nothing.
static const std::vector<juce::String>& instanceParameters() {
    static const auto ids = [] {
        std::vector<juce::String> found{"master.level", "clock.tap", "piano.list", "synth.list", "synth.model", "synth.select"};
        for (const auto& cap : nordvst::rack::dialCaps()) found.emplace_back(cap);
        for (const auto& spec : nordvst::panel::kParameters)
            for (const char* group : {"plugin.", "host.", "program.", "preset.", "morph."})
                if (std::string_view(spec.id).starts_with(group)) found.push_back(spec.id);
        return found;
    }();
    return ids;
}

NordVstProcessor::NordVstProcessor()
    : AudioProcessor([] {
          // the main output, then one a layer for the settings page's own outputs, off until the host asks
          auto buses = BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true);
          for (const auto& place : nordvst::places::kPlaces) buses = buses.withOutput(place.name, juce::AudioChannelSet::stereo(), false);
          return buses;
      }()),
      state_(*this, nullptr, "NORDVST", panelLayout()),
      waveBank_(sharedWaveBank()),
      w2Tables_(sharedW2Tables()),
      w2Fm_(sharedW2Fm()) {
    for (int l = 0; l < kSynthLayers; ++l)
        synth_[l].setWaveBank(waveBank_), synth_[l].setW2Tables(w2Tables_), synth_[l].setW2Fm(w2Fm_);
    // a rack layer's parameters' prefix: PIANO A and B (`piano.a.`), then SYNTH A, B and C
    const auto layerPrefix = [](int layer) {
        return juce::String(layer < kSynthRack ? nordvst::panel::layeredId("piano.", nordvst::panel::kPianoLayers[layer])
                                               : nordvst::panel::layeredId("synth.", nordvst::panel::kSynthLayers[layer - kSynthRack]));
    };
    // Every Morph entry there is, made here, before audio runs and before the parameters below
    // resolve their depths: the ones a Stage program's import writes, every layer's, and MASTER
    // LEVEL's. setMorphDepth then only writes depths in place, never adding a key, so the
    // pointers into morph_ stay valid and the audio thread never reads a map being rehashed.
    for (const char* layer : nordvst::panel::kSynthLayers)
        for (const auto& m : nordvst::panel::kMorphs) morph_[nordvst::panel::layeredId(m.id, layer)] = {};
    for (int layer = 0; layer < nordvst::fx::Rack::kLayers; ++layer)
        for (const auto& m : nordvst::panel::kFxMorphs) morph_[layerPrefix(layer) + m.id] = {};
    for (const auto& m : nordvst::panel::kLevelMorphs) morph_[m.id] = {};
    for (const auto& m : nordvst::panel::kPianoLevelMorphs) morph_[m.id] = {};
    masterMorph_ = &(morph_["master.level"] = {});
    masterLevel_ = state_.getRawParameterValue("master.level");
    transpOn_ = state_.getRawParameterValue("transp.on");
    transpValue_ = state_.getRawParameterValue("transp.value");
    clockTempo_ = state_.getRawParameterValue("clock.tempo");
    clockKeys_ = state_.getRawParameterValue("clock.kbs");
    bypass_ = state_.getRawParameterValue("plugin.bypass");
    splitOn_ = state_.getRawParameterValue("split.on");
    fxOn_ = state_.getRawParameterValue("fx.on");
    kbHold_ = state_.getRawParameterValue(nordvst::panel::kKbHoldParameter);
    pianoSection_ = state_.getRawParameterValue(nordvst::panel::kPianoSectionParameter);
    synthSection_ = state_.getRawParameterValue(nordvst::panel::kSynthSectionParameter);
    pianoFocus_ = state_.getRawParameterValue(nordvst::panel::kPianoFocusParameter);
    for (int l = 0; l < kPianoLayers; ++l) {
        auto& p = pianos_[std::size_t(l)];
        const auto prefix = layerPrefix(l);
        const auto raw = [&](const char* name) {
            auto* v = state_.getRawParameterValue(prefix + name);
            jassert(v != nullptr);
            return v;
        };
        p.on = raw("on"), p.level = {raw("level"), morphOf(prefix + "level")}, p.octave = raw("octave");
        p.touch = raw("touch"), p.timbre = raw("timbre"), p.dynComp = raw("dyncomp"), p.unison = raw("unison");
        p.softRelease = raw("acoustics.soft_rel"), p.zone = raw("zone"), p.sustped = raw("pedal.sustped"), p.pstick = raw("pedal.pstick");
    }
    synthFocus_ = state_.getRawParameterValue(nordvst::panel::kSynthFocusParameter);
    // UNISON's list is its levels, one per entry (osc_unison.h)
    static_assert(std::size(nordvst::panel::ksynth_unison_options) == nordvst::synth::kUnisonLevels);
    static_assert(std::size(nordvst::panel::ksynth_osc_dual_options) == nordvst::synth::w2::kDualModes);
    // the LFO's lists are lfo.h's: its waves, and LfoDest OFF .. FILTER
    static_assert(std::size(nordvst::panel::ksynth_lfo_wave_options) == nordvst::synth::LfoShaper::kWaves);
    static_assert(std::size(nordvst::panel::ksynth_lfo_dest_options) == int(nordvst::synth::LfoDest::Filter) + 1);
    // the amp envelope's VELOCITY list is OFF, 1, 2, 3 (the tunes' lists are centred on 0: kTune*Zero)
    static_assert(std::size(nordvst::panel::ksynth_ampenv_vel_options) == 4);
    // its SUSTAIN list is OFF (VoiceAdrs::kSustainOff once 1 is taken off the index), then 0..127
    static_assert(std::size(nordvst::panel::ksynth_ampenv_sustain_options) == 129
                  && std::size(nordvst::panel::ksynth_fenv_sustain_options) == 129
                  && std::size(nordvst::panel::ksynth_osc_env_mode_options) == nordvst::synth::VoiceAdrs::kOscEnvAr + 1
                  && nordvst::synth::VoiceAdrs::kSustainOff == -1);
    // the arpeggiator's lists: arp.h's ArpMode ARP, POLY; Edt_Syn_kArpDir's four directions, which
    // arpDirectionFromPanel maps to the walk's codes; the patterns OFF and the 28 presets
    static_assert(std::size(nordvst::panel::ksynth_arp_mode_options) == int(nordvst::synth::ArpMode::Poly) + 1);
    static_assert(std::size(nordvst::panel::ksynth_arp_dir_options) == nordvst::synth::kArpPanelDirections);
    static_assert(std::size(nordvst::panel::ksynth_arp_pattern_options) == nordvst::synth::kArpPatterns);
    // the sample filter's lists: TYPE 0, 1 and KBD TRK 0..3, the Wave 2's values (ticket 75)
    static_assert(std::size(nordvst::panel::ksynth_smpflt_type_options) == 2
                  && std::size(nordvst::panel::ksynth_smpflt_kbd_options) == 4);
    // Each layer's parameters, `synth.<layer>.<name>` (the generated table's kSynthLayered, and
    // the layer's ON, LEVEL and PAN). A misspelt id would freeze every SYNTH control at once
    // (applyPanel reads none then).
    static_assert(std::size(nordvst::panel::kSynthLayers) == kSynthLayers);
    bool wired = synthFocus_ != nullptr;
    for (int l = 0; l < kSynthLayers; ++l) {
        auto& s = synthParams_[std::size_t(l)];
        s.prefix = layerPrefix(kSynthRack + l);
        const auto raw = [&](const char* name) {
            auto* v = state_.getRawParameterValue(s.prefix + name);
            wired = wired && v != nullptr;
            return v;
        };
        const auto knobAt = [&](const char* name) { return Knob{raw(name), morphOf(s.prefix + name)}; };
        s.on = raw("on"), s.level = knobAt("level"), s.pan = raw("pan"), s.mode = raw("mode");
        s.attack = knobAt("attack"), s.decay = knobAt("decay"), s.release = knobAt("release"), s.ampEnvVel = raw("ampenv.vel");
        s.ampEnvSus = raw("ampenv.sustain"), s.ampEnvTransient = raw("ampenv.transient"), s.skipAtk = raw("skipatk");
        s.fenvSus = raw("fenv.sustain"), s.fenvInv = raw("fenv.inv"), s.oscEnvMode = raw("osc.env.mode");
        s.oscWheel = raw("osc.ctrl.wheel"), s.filterWheel = raw("filter.freq.wheel"), s.lfoWheel = raw("lfo.amount.wheel");
        s.smpFltOn = raw("smpflt.on"), s.smpFltType = raw("smpflt.type"), s.smpFltFreq = knobAt("smpflt.freq");
        s.smpFltKbd = raw("smpflt.kbd"), s.smpFltVel = knobAt("smpflt.vel");
        s.filterOn = raw("filter.on"), s.filterType = raw("filter.type"), s.filterFreq = knobAt("filter.freq");
        s.filterRes = knobAt("filter.res"), s.filterEnv = knobAt("filter.env"), s.filterKbd = raw("filter.kbd");
        s.filterDrive = raw("filter.drive");
        s.filterVel = raw("filter.vel"), s.filterAttack = knobAt("fenv.attack"), s.filterDecay = knobAt("fenv.decay");
        s.filterRelease = knobAt("fenv.release");
        s.oscCtrl = knobAt("osc.ctrl"), s.oscType = raw("osc.type"), s.oscCat = raw("osc.cat"), s.oscWave = raw("osc.wave");
        s.oscEnvAttack = knobAt("osc.env.attack"), s.oscEnvDecay = knobAt("osc.env.decay");
        s.oscEnvRelease = knobAt("osc.env.release"), s.oscEnvAmt = knobAt("osc.env.amt");
        s.oscEnvPitch = raw("osc.env.pitch"), s.oscEnvVel = raw("osc.env.vel"), s.unison = raw("unison");
        s.oscDual = raw("osc.dual");
        s.tuneCoarse = raw("osc.tune.coarse"), s.tuneFine = raw("osc.tune.fine");
        s.voiceMode = raw("voice"), s.voicePrio = raw("voice.prio"), s.glide = knobAt("glide");
        s.vibrato = raw("vibrato"), s.vibratoRate = knobAt("vibrato.rate"), s.vibratoAmount = knobAt("vibrato.amount");
        s.vibratoDelay = raw("vibrato.delay"), s.octave = raw("octave");
        s.lfoWave = raw("lfo.wave"), s.lfoDest = raw("lfo.dest"), s.lfoRate = knobAt("lfo.rate");
        s.lfoAmount = knobAt("lfo.amount"), s.lfoClock = raw("lfo.mstclk");
        s.arpRun = raw("arp.run"), s.arpMode = raw("arp.mode"), s.arpDir = raw("arp.dir");
        s.arpZigzag = raw("arp.zigzag"), s.arpPattern = raw("arp.pattern"), s.arpRate = knobAt("arp.rate"), s.arpClock = raw("arp.mstclk");
        s.arpRange = knobAt("arp.range"), s.arpKbSync = raw("arp.kbsync"), s.kbExclude = raw("kb.exclude");
        s.zone = raw("zone"), s.sustped = raw("pedal.sustped");
        s.pstick = raw("pedal.pstick"), s.bendRange = raw("pedal.range");
    }
    sectionWired_ = wired;
    jassert(sectionWired_);
    // The rack's layers: PIANO A and B (FX FOCUS's first section), then SYNTH A, B and C (ticket 21).
    static_assert(std::size(nordvst::panel::kLayerSections) == kSections.size());
    // every effect parameter's name in a layer, from the generated table: PIANO A's, `mod2.rate`
    const auto first = layerPrefix(0);
    for (const auto& p : nordvst::panel::kParameters)
        if (const juce::String id = p.id; id.startsWith(first) && nordvst::panel::isFocused(id.substring(first.length()).toStdString()))
            sharedNames_.push_back(id.substring(first.length()));
    synthGroupOf_.assign(sharedNames_.size(), -1);
    // and SYNTH's under FILTER's, the LFO's and the arpeggiator's GROUP: `filter.freq`
    for (const std::string_view part : nordvst::panel::kSynthLayered) {
        const auto name = part.substr(std::string_view("synth.").size());
        if (const int g = nordvst::panel::synthGroup(name); g >= 0) {
            sharedNames_.push_back(juce::String(std::string(name)));
            synthGroupOf_.push_back(kFirstSynthGroup + g);
        }
    }
    // each name's GLOBAL flag, by its block (`delay.tempo`: DELAY's), so an edit does no string work
    for (const auto& name : sharedNames_) {
        int g = -1;
        for (int i = 0; i < int(std::size(nordvst::panel::kFxGlobalParameters)); ++i)
            if (name.startsWith(juce::String(nordvst::panel::kFxGlobalParameters[i]).fromLastOccurrenceOf(".", false, false) + "."))
                g = i;
        globalOf_.push_back(g);
    }
    for (int layer = 0; layer < nordvst::fx::Rack::kLayers; ++layer) {
        // `<layer>.<block>.<name>`, the ids the panel's generated table holds
        const auto prefix = layerPrefix(layer);
        const auto raw = [&](const char* block, const char* name) {
            auto* v = state_.getRawParameterValue(prefix + block + "." + name);
            jassert(v != nullptr);
            return v;
        };
        const auto knobOf = [&](const char* block, const char* name) {
            return Knob{raw(block, name), morphOf(prefix + block + "." + name)};
        };
        const auto mod = [&](const char* block) {
            return ModParams{raw(block, "on"), raw(block, "type"), raw(block, "variation"), knobOf(block, "rate"),
                             knobOf(block, "amount")};
        };
        const auto k = std::size_t(layer);
        mod1_[k] = mod("mod1"), mod1Clock_[k] = raw("mod1", "mstclk");
        mod2_[k] = mod("mod2");
        amp_[k] = {raw("amp", "on"),     raw("amp", "type"),   raw("amp", "variation"), raw("amp", "bass"),
                   raw("amp", "mid"),    raw("amp", "treble"), knobOf("amp", "drive"),  knobOf("amp", "freq")};
        delay_[k] = {raw("delay", "on"),       raw("delay", "effects"),   raw("delay", "variation"),
                     raw("delay", "filter"),   raw("delay", "pingpong"), raw("delay", "analog"),
                     knobOf("delay", "tempo"), knobOf("delay", "feedback"), knobOf("delay", "mix"), raw("delay", "mstclk")};
        comp_[k] = {raw("comp", "on"), raw("comp", "amount")};
        reverb_[k] = {raw("reverb", "on"), raw("reverb", "type"), raw("reverb", "variation"), raw("reverb", "color"),
                      knobOf("reverb", "mix")};
        // the sharing's table, and its ears on every one
        for (int n = 0; n < int(sharedNames_.size()); ++n) {
            const auto id = prefix + sharedNames_[std::size_t(n)];
            auto* param = dynamic_cast<juce::RangedAudioParameter*>(state_.getParameter(id));
            sharedParams_[k].push_back(param);
            if (param == nullptr) {   // PIANO has no FILTER
                jassert(layer < kSynthRack && synthGroupOf_[std::size_t(n)] >= 0);
                continue;
            }
            sharedIndex_.try_emplace(id, layer, n);
            state_.addParameterListener(id, this);
        }
    }
    fxFocus_ = state_.getRawParameterValue(nordvst::panel::kFocusParameter);
    for (std::size_t s = 0; s < kSections.size(); ++s) {
        const auto& section = nordvst::panel::kLayerSections[s];
        fxLayerFocus_[s] = state_.getRawParameterValue(section.fxFocus);
        jassert(fxLayerFocus_[s] != nullptr);
    }
    for (std::size_t g = 0; g < group_.size(); ++g) {
        group_[g] = state_.getRawParameterValue(kGroupIds[g]);
        jassert(group_[g] != nullptr);
        state_.addParameterListener(kGroupIds[g], this);
    }
    for (std::size_t g = 0; g < fxGlobal_.size(); ++g) {
        fxGlobal_[g] = state_.getRawParameterValue(nordvst::panel::kFxGlobalParameters[g]);
        state_.addParameterListener(nordvst::panel::kFxGlobalParameters[g], this);
    }
    jassert(fxFocus_ != nullptr && pianoFocus_ != nullptr
            && std::none_of(fxGlobal_.begin(), fxGlobal_.end(), [](auto* g) { return g == nullptr; }));
    state_.addParameterListener("plugin.panic", this);
    for (const auto& spec : nordvst::panel::kParameters) {
        const juce::String id(spec.id);
        const auto& instance = instanceParameters();
        // a focus moved is no edit, as on the Stage 4 (OS v1.66, run 2026-12-16)
        if (!id.endsWith("focus") && std::find(instance.begin(), instance.end(), id) == instance.end()) state_.addParameterListener(id, &edits_);
    }
    readGroups();
    late_ = std::vector<std::atomic<bool>>(std::size_t(getParameters().size()));
    // DELAY's lists, read by name: the panel prints them in its own order (OFF,
    // CHOR, FLAM, VIBE, SPACE, ENS; OFF, HP, BP, LP), fx::Delay numbers them its
    // way, and neither order is retyped here.
    using nordvst::fx::Delay;
    const auto byName = [&](const char* id, std::initializer_list<std::pair<const char*, int>> names,
                            auto& out) {
        const auto* list = dynamic_cast<const juce::AudioParameterChoice*>(state_.getParameter(id));
        jassert(list != nullptr && list->choices.size() == int(out.size()));
        for (std::size_t i = 0; i < out.size(); ++i) {
            out[i] = Delay::kNone;
            bool found = false;
            for (const auto& [name, value] : names)
                if (list != nullptr && list->choices[int(i)] == name) {
                    out[i] = value;
                    found = true;
                }
            jassert(found);
        }
    };
    byName("piano.a.delay.effects",
           {{"OFF", Delay::kNone}, {"CHOR", Delay::kChorus}, {"VIBE", Delay::kVibe}, {"ENS", Delay::kEnsemble},
            {"FLAM", Delay::kFlam}, {"SPACE", Delay::kSpace}},
           delayEffect_);
    byName("piano.a.delay.filter",
           {{"OFF", Delay::kFilterNone}, {"HP", Delay::kHp}, {"LP", Delay::kLp}, {"BP", Delay::kBp}},
           delayFilter_);

    // Load something on construction so the plugin makes sound the moment it is
    // instantiated, rather than presenting a silent panel.
    // SYNTH only: a whole piano file is hundreds of MB to decode, too much for
    // every instantiation, host scans included. PIANO loads from a saved state.
    const auto samples = availableSamples();
    if (!samples.isEmpty()) loadSample(samples.getFirst());
    // The SYNTH layers on SOUND INIT's settings, and A on its sample's own as when a player chooses it: the
    // parameters' defaults, knobs at the middle, are a slow attack. A saved state replaces them all.
    for (int l = 0; l < kSynthLayers; ++l) {
        const auto init = nordvst::panel::soundInit(l, false, false);
        writeImported({&init});
    }
    if (const auto& a = instrument_[0]; a && a->own) {
        const auto settings = nordvst::panel::sampleSettings(0, *a->own);
        writeImported({&settings});
    }
    edits_.any = false;
    // A host may ask for the latency before it prepares: the 48 kHz figure,
    // the commonest, until prepareToPlay states the real one.
    setLatencySamples(nordvst::fx::Rack::latencyFrames(48000.0));
    startTimerHz(20);   // late_
}

void NordVstProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    // The gain is set **before** prepare, not after: `prepare` resets, and a
    // reset snaps the ramp to its target. Set afterwards, the first block
    // would ramp from whatever the player was last holding to what the panel
    // says — a fade-in at every transport start, from a number nobody chose.
    applyPanel();
    for (auto& master : masters_) master.prepare(sampleRate);
    releasePedals();
    for (auto& p : pianos_) {
        p.player.prepare(sampleRate, std::size_t(samplesPerBlock));
        p.keys.clear();
    }
    rack_.prepare(sampleRate, samplesPerBlock);
    for (int l = 0; l < kPianoLayers; ++l) rack_.setOutput(l, nordvst::panel::kPianoOut);
    for (int l = 0; l < kSynthLayers; ++l) rack_.setOutput(kSynthRack + l, nordvst::panel::kSynthOut);
    synth_.prepare();
    clock_ = nordvst::fx::MasterClock(sampleRate);
    noKeys(0);
    for (auto& a : arp_) a.prepare(int(std::lround(sampleRate)));
    for (auto& h : hold_) h.clear();
    for (auto& k : synthKeys_) k.clear();
    for (auto& lp : pedals_) lp.pumpDown = false;
    carried_.clear();
    carried_.ensureSize(4096);   // a few hundred messages: more than a load's drop holds
    silentMs_ = 50 + std::uint32_t(2000.0 * samplesPerBlock / sampleRate);   // two blocks and a hiccup
    applyMode();
    // below 44 kHz the rack has no F, and the SYNTH section is silent in both modes
    synthAtF_ = rack_.layerRate(kSynthRack) == nordvst::fx::RateMatch::kFrameRateHz;
    // The rack delays the mix by the same amount whatever is switched on: its
    // four-frame blocks, and at most host rates the resampling to the
    // firmware's rate around them (40 frames at 48 kHz). Constant for a rate,
    // so the host is told here, once per prepare.
    setLatencySamples(rack_.latencyFrames());
}

NordVstProcessor::Outputs NordVstProcessor::Outputs::from(std::size_t frame) const {
    const auto on = [frame](nordvst::fx::Rack::Layer l) { return nordvst::fx::Rack::Layer{l.left + frame, l.right + frame}; };
    Outputs o{on(main), {}};
    for (std::size_t l = 0; l < layers.size(); ++l) o.layers[l] = on(layers[l]);
    return o;
}

void NordVstProcessor::renderSections(const Outputs& outs, std::size_t frames, bool play) {
    // In spans of the prepared size: a host may send a longer block than it
    // announced, and the rack's layers are not grown on the audio thread.
    applyMode();
    for (int l = 0; l < nordvst::fx::Rack::kLayers; ++l) rack_.setApart(l, outs.apart(l));
    for (std::size_t done = 0; frames > 0;) {
        const auto out = outs.from(done);
        const auto n = std::min(frames, std::size_t(rack_.maxFrames()));
        // a layer's chain rests once no voice sounds there, its ON lit
        // or not (below 44 kHz no SYNTH voice renders), and its tail is
        // silent; PIANO by the same rule. A dropped block (!play) plays
        // no voice, and its voices are not read: a load holds them.
        for (int l = 0; l < kPianoLayers; ++l)
            rack_.setLayerVoiced(l, play && pianos_[std::size_t(l)].player.activeVoices() > 0);
        for (int l = 0; l < kSynthLayers && sectionWired_; ++l)
            rack_.setLayerVoiced(kSynthRack + l, play && synthAtF_ && synth_[l].activeVoices() > 0);
        // The rack asks each layer for its frames at its rate: PIANO A and B at
        // the host rate, SYNTH A, B and C (ANALOG or SAMPLES each) at F, each into
        // its own layer, a section's when its A's are asked (every layer at a
        // rate takes as many frames: the rack's layers keep one schedule).
        rack_.process(out.layers, out.main, int(n), [&](int layer, nordvst::fx::Rack::Layer into, int count) {
            if (!play) return;
            if (layer == 0) {
                const std::array pianos{into, rack_.layer(1)};
                for (int l = 0; l < kPianoLayers; ++l)
                    pianos_[std::size_t(l)].player.render(pianos[std::size_t(l)].left, pianos[std::size_t(l)].right, std::size_t(count));
            }
            // the layers render at F; below 44 kHz the rack has no F, and
            // SYNTH stays silent rather than play at the wrong rate
            else if (layer == kSynthRack && synthAtF_) {
                std::array<nordvst::synth::SynthLayers::Out, kSynthLayers> outs;
                for (int l = 0; l < kSynthLayers; ++l) {
                    const auto o = rack_.layer(kSynthRack + l);
                    outs[std::size_t(l)] = {o.left, o.right};
                }
                synth_.render(outs, count);
            }
        });
        masters_[0].process(out.main.left, out.main.right, int(n));
        for (int l = 0; l < nordvst::fx::Rack::kLayers; ++l)
            if (out.apart(l)) masters_[std::size_t(busOf(l))].process(out.layers[std::size_t(l)].left, out.layers[std::size_t(l)].right, int(n));
        done += n;
        frames -= n;
    }
}

void NordVstProcessor::setMorphDepth(nordvst::panel::MorphSource source,
                                     const juce::String& id, float depth) {
    const auto found = morph_.find(id);
    jassert(found != morph_.end());
    if (found == morph_.end()) return;
    depth = juce::jlimit(-1.0f, 1.0f, depth);
    if (std::exchange(found->second[std::size_t(source)], depth) != depth) edits_.any = true;
    if (loading_) return;
    const auto shared = sharedIndex_.find(id);
    if (shared == sharedIndex_.end()) return;
    const auto [layer, n] = shared->second;
    const Section to = sharedWith(layer, n);
    for (int l = to.first; l < to.end; ++l)
        morph_.find(sharedParams_[std::size_t(l)][std::size_t(n)]->paramID)->second[std::size_t(source)] = depth;
}

float NordVstProcessor::morphDepth(nordvst::panel::MorphSource source,
                                   const juce::String& id) const {
    const auto found = morph_.find(id);
    return found == morph_.end() ? 0.0f : found->second[std::size_t(source)];
}

nordvst::panel::Morph NordVstProcessor::morph(const juce::String& id) const {
    nordvst::panel::Morph m;
    if (const auto* depths = morphOf(id); depths != nullptr && id != "master.level") m.depths = *depths;
    if (!m.any()) return m;   // most, at every frame of the editor
    m.set = state_.getRawParameterValue(id)->load();
    const int layer = (id.startsWith("piano.") ? 0 : kSynthRack) + int(id[6] - 'a');   // piano.b.level, synth.b.level
    for (int s = 0; s < nordvst::panel::kMorphSourceCount; ++s) m.sources[std::size_t(s)] = morphSource(nordvst::panel::MorphSource(s), layer);
    return m;
}

void NordVstProcessor::clearMorphs(nordvst::panel::MorphSource source) {
    for (auto& [id, depths] : morph_) depths[std::size_t(source)] = 0.0f;
}

float NordVstProcessor::morphSource(nordvst::panel::MorphSource source) const {
    return morphSource(source, kAnyChannel);
}

const std::array<float, 3>* NordVstProcessor::morphOf(const juce::String& id) const {
    const auto found = morph_.find(id);
    return found == morph_.end() ? nullptr : &found->second;
}

float NordVstProcessor::morphedValue(const std::atomic<float>* raw, const std::array<float, 3>* depths, int layer) const {
    if (raw == nullptr) return 0.0f;
    if (depths == nullptr) return raw->load();
    const auto& row = morphSource_[std::size_t(layer)];
    const float sources[3] = {row[0].load(), row[1].load(), row[2].load()};
    return nordvst::panel::morphed(raw->load(), depths->data(), sources);
}

float NordVstProcessor::zoneGain(const std::atomic<float>* code, const nordvst::zones::Split& split, bool splitOn,
                                 int note) const {
    return nordvst::zones::openEdges(nordvst::zones::range(int(std::lround(code->load())), split, splitOn)).gain(note);
}

// MODE: each SYNTH layer plays ANALOG (2F, the decimator) or SAMPLES (F,
// none), both at F into the rack; the layer holds the mode. A switch is a
// discontinuity, as on the hardware: the layer's voices stop (setSamples), and
// the layer's latency follows its mode (the rack reads its layer that much
// less late, so the rack's layers stay aligned). Every block, and at prepare.
void NordVstProcessor::applyMode() {
    for (int l = 0; l < kSynthLayers; ++l) {
        const auto* mode = synthParams_[std::size_t(l)].mode;
        synth_[l].setSamples(mode == nullptr || mode->load() <= 0.5f);
        rack_.feedAtF(kSynthRack + l, true, synth_[l].latencyF());
    }
}

// A list parameter's index, `last` the list's last.
static int listIndex(const std::atomic<float>* v, int last) { return std::clamp(int(std::lround(v->load())), 0, last); }

int NordVstProcessor::fxFocusedIn(int s) const {
    const auto [first, end] = kSections[std::size_t(s)];
    return first + listIndex(fxLayerFocus_[std::size_t(s)], end - first - 1);
}

void NordVstProcessor::readGroups() {
    for (std::size_t g = 0; g < groupOn_.size(); ++g) groupOn_[g] = group_[g]->load() > 0.5f;
}

int NordVstProcessor::groupOf(int layer, int n) const {
    const int own = synthGroupOf_[std::size_t(n)];
    return own >= 0 ? own : layer >= kSynthRack ? 1 : 0;
}

NordVstProcessor::Section NordVstProcessor::sharedWith(int layer, int n) const {
    const int unit = globalOf_[std::size_t(n)];
    if (unit >= 0 && fxGlobal_[std::size_t(unit)]->load() > 0.5f) return kEvery;
    const int g = groupOf(layer, n);
    return groupOn_[std::size_t(g)] ? sectionOfGroup(g) : Section{0, 0};
}

int NordVstProcessor::groupIndex(const juce::String& id) {
    for (int g = 0; g < int(kGroupIds.size()); ++g)
        if (id == kGroupIds[std::size_t(g)]) return g;
    return -1;
}

// The unit whose GLOBAL flag `id` is (fx::Rack::Unit), -1 for any other parameter.
static int globalUnit(const juce::String& id) {
    for (int u = 0; u < nordvst::fx::Rack::kUnits; ++u)
        if (id == nordvst::panel::kFxGlobalParameters[u]) return u;
    return -1;
}

int NordVstProcessor::fxFocusedLayer() const {
    return fxFocusedIn(fxFocus_->load() < 0.5f ? 0 : 1);   // FX FOCUS lists PIANO, SYNTH
}

void NordVstProcessor::copyUnit(int source, int unit) {
    for (int n = 0; n < int(sharedNames_.size()); ++n)
        if (globalOf_[std::size_t(n)] == unit) copyWithMorphs(source, kEvery, n);
}

void NordVstProcessor::copyGroup(int source, int g) {
    for (int n = 0; n < int(sharedNames_.size()); ++n)
        if (groupOf(source, n) == g) copyWithMorphs(source, sectionOfGroup(g), n);
}

void NordVstProcessor::copyWithMorphs(int source, Section to, int n) {
    copyShared(source, to, n);
    if (const auto* from = morphOf(sharedParams_[std::size_t(source)][std::size_t(n)]->paramID))
        for (int l = to.first; l < to.end; ++l) morph_.find(sharedParams_[std::size_t(l)][std::size_t(n)]->paramID)->second = *from;
}

void NordVstProcessor::copyShared(int source, Section to, int n) {
    const auto* from = sharedParams_[std::size_t(source)][std::size_t(n)];
    const float v = from->convertFrom0to1(from->getValue());
    for (int l = to.first; l < to.end; ++l) {
        auto* p = sharedParams_[std::size_t(l)][std::size_t(n)];
        if (const float to01 = p->convertTo0to1(v); l != source && p->getValue() != to01) p->setValueNotifyingHost(to01);
    }
}

// GROUP and GLOBAL share settings by writing them (the user's decisions 3 and 4 of 2026-12-03), a
// change the host automates as an edit is (ASSUMED), but later when it comes on the audio thread (late_).
void NordVstProcessor::parameterChanged(const juce::String& id, float value) {
    if (loading_) return;
    if (id == "plugin.panic") {
        if (value > 0.5f) panic_.store(true);
    } else if (!juce::MessageManager::existsAndIsCurrentThread()) {
        late_[std::size_t(state_.getParameter(id)->getParameterIndex())] = true;
        anyLate_ = true;
    } else if (!sharing_) {
        share(id, value);
        sharedAt_ = juce::Time::getMillisecondCounter();
    }
}

std::vector<int> NordVstProcessor::takeLate() {
    std::vector<int> taken;
    if (anyLate_.exchange(false))
        for (int i = 0; i < int(late_.size()); ++i)
            if (late_[std::size_t(i)].exchange(false)) taken.push_back(i);
    return taken;
}

void NordVstProcessor::timerCallback() {
    if (loading_ || juce::Time::getMillisecondCounter() - sharedAt_ < kEchoMs) return;
    for (const int i : takeLate()) {
        const auto* p = static_cast<juce::RangedAudioParameter*>(getParameters()[i]);
        share(p->paramID, p->convertFrom0to1(p->getValue()));
    }
}

void NordVstProcessor::share(const juce::String& id, float value) {
    const juce::ScopedValueSetter<bool> own(sharing_, true);
    if (const int group = groupIndex(id); group >= 0) {
        // GROUP put on: what it shares, from the section's FX-focused layer (the effects') or SYNTH's
        // focused one into its others
        const bool on = value > 0.5f;
        auto& was = groupOn_[std::size_t(group)];
        if (on && !was) copyGroup(group < kFirstSynthGroup ? fxFocusedIn(group) : kSynthRack + focusedLayer(), group);
        was = on;
    } else if (const auto found = sharedIndex_.find(id); found != sharedIndex_.end()) {
        // an edit: under GLOBAL its unit into every layer, under GROUP into its section's others
        const auto [layer, n] = found->second;
        copyShared(layer, sharedWith(layer, n), n);
    } else if (const int unit = globalUnit(id); unit >= 0) {
        // a GLOBAL put on or off: the FX-focused layer's unit into every layer (ticket 23)
        copyUnit(fxFocusedLayer(), unit);
    }
}

int NordVstProcessor::focusedPiano() const { return listIndex(pianoFocus_, kPianoLayers - 1); }

int NordVstProcessor::focusedLayer() const {
    return synthFocus_ == nullptr ? 0 : listIndex(synthFocus_, kSynthLayers - 1);
}

// PSTICK's ranges in semitones, up and down, the firmware's list (tools/emit_layout.py synth.pedal.range)
static constexpr struct { double up, down; } kBendRanges[] = {{1, 1}, {2, 2}, {3, 3}, {4, 4}, {5, 5}, {7, 7}, {10, 10}, {12, 12}, {2, 12}, {2, 24}};
static_assert(std::size(kBendRanges) == std::size(nordvst::panel::ksynth_pedal_range_options));

int NordVstProcessor::transposition() const {
    if (transpOn_->load() <= 0.5f) return 0;
    return int(std::lround(transpValue_->load())) + nordvst::ns4::field("common.transposeValue").min;   // transp.value's first
}

void NordVstProcessor::readClock(int frames) {
    static_assert(nordvst::ns4::field("common.masterClockRate").min == nordvst::fx::kSlowestBpm);   // clock.tempo's first
    // A host says one tempo a block: a change inside it is heard from the next one
    std::optional<double> bpm, beats;
    if (const auto* host = getPlayHead())
        if (const auto at = host->getPosition()) {
            if (const auto given = at->getBpm()) bpm = *given;
            if (const auto given = at->getPpqPosition(); given && at->getIsPlaying()) beats = *given;
        }
    clock_.block(bpm, beats, nordvst::fx::kSlowestBpm + double(clockTempo_->load()), frames);
    hostBpm_.store(bpm.value_or(0.0));
    clockBeat_.store(int(std::int64_t(std::floor(clock_.beats)) & 3));
}

void NordVstProcessor::putClock(int at, bool jumped) {
    const double beats = clock_.beats + at * clock_.perFrame;
    for (auto& a : arp_) a.setClock(beats, clock_.perFrame, jumped);
    for (int l = 0; l < kSynthLayers; ++l) synth_[l].setClock(beats, clock_.perSecond(), jumped);
    rack_.setClock(beats, clock_.perSecond(), jumped);
}

bool NordVstProcessor::onClock(int layer) const {
    const auto lit = [](const std::atomic<float>* p) { return p->load() > 0.5f; };
    const auto k = std::size_t(layer);
    if (layer >= nordvst::fx::Rack::kSynth) {
        const auto& s = synthParams_[k - nordvst::fx::Rack::kSynth];
        if (lit(s.arpClock) || lit(s.lfoClock)) return true;
    }
    const auto& m = mod1_[k];
    return lit(m.on) && lit(mod1Clock_[k]) && nordvst::fx::Mod1::onClock(m.firmwareType());
}

void NordVstProcessor::layerKey(int layer, int note, bool down, int at) {
    if (note < 0 || note >= 128) return;
    auto& keys = layerKeys_[std::size_t(layer)];
    const bool none = keys.none();
    keys.set(std::size_t(note), down);
    if (keys.none()) noKeys(layer, at);
    if (!none || !down || !onClock(layer)) return;
    const auto sync = nordvst::fx::KeySync(std::clamp(int(std::lround(clockKeys_->load())), 0, 2));
    if (counting_ == 0 && clock_.keyDown(at, sync)) putClock(at, true);
    counting_ |= 1u << layer;
}

void NordVstProcessor::noKeys(int layer, int at) {
    layerKeys_[std::size_t(layer)].reset();
    const unsigned bit = 1u << layer;
    if (counting_ == bit) clock_.keysUp(at);
    counting_ &= ~bit;
}

void NordVstProcessor::noKeys(int at) {
    for (int k = 0; k < nordvst::fx::Rack::kLayers; ++k) noKeys(k, at);
}

void NordVstProcessor::applyPanel() {
    if (masterLevel_ == nullptr || bypass_ == nullptr) return;
    // MASTER LEVEL acts on the sum (renderSections); a state's, at once
    const bool loaded = masterLoaded_.exchange(false);
    const float masterGain = nordvst::fx::masterGain(morphedValue(masterLevel_, masterMorph_, kAnyChannel));
    for (auto& master : masters_) {
        master.set(masterGain);
        if (loaded) master.snap();
    }
    // BYPASS silences the layers: an instrument has no input to pass through
    const float sounding = hostBypassed_ || bypass_->load() > 0.5f ? 0.0f : 1.0f;
    // each PIANO layer's settings on its player: a list's order is the firmware's edit value, but for
    // TIMBRE (timbreSwap)
    for (std::size_t k = 0; k < pianos_.size(); ++k) {
        auto& p = pianos_[k];
        p.player.setGain(sounding * nordvst::panel::kPianoIn * pianoGain(p, int(k)));
        p.player.setTouch(nordvst::npno::Touch(listIndex(p.touch, 2)));   // LIGHT, MED, HEAVY
        p.player.setTimbre(nordvst::panel::timbreSwap(listIndex(p.timbre, 5)));
        p.player.setDynComp(listIndex(p.dynComp, nordvst::npno::kDynCompSettings - 1));
        p.player.setUnison(listIndex(p.unison, nordvst::npno::kUnisonSettings - 1));
        p.player.setSoftRelease(p.softRelease->load() > 0.5f);
        p.player.setSustain(pedals_[k].sustain && p.sustped->load() > 0.5f);
        p.player.setBend(p.pstick->load() > 0.5f ? 2.0 * bend_[k] : 0.0);
    }

    // Each SYNTH layer's knobs on its section (ANALOG and SAMPLES), in the firmware's units: each
    // knob as its 0..127 byte (FREQ through the firmware's knob law, in the section), the lists
    // as their index, in the firmware's order.
    for (int l = 0; l < kSynthLayers; ++l) {
        if (!sectionWired_) break;
        const SynthParams& s = synthParams_[std::size_t(l)];
        auto& section = synth_[l];
        const int layer = kSynthRack + l;   // its Morph sources and wheel, from its MIDI channel
        // A knob with its Morphs added, as its 0..127 byte.
        const auto byte = [&](const Knob& k) { return int(std::lround(127.0f * std::clamp(knob(k, layer), 0.0f, 1.0f))); };
        // The lists as their raw index: MORPH moves knobs, not lists.
        const auto index = [](const std::atomic<float>* p) { return int(std::lround(p->load())); };
        // VIBRATO's WHEEL, A.T. and PEDAL read the Morph sources' wires: CC 1, channel pressure,
        // CC 11, a performance input of the section's
        using nordvst::panel::MorphSource;
        section.setControllers(morphSource(MorphSource::wheel, layer), morphSource(MorphSource::aftertouch, layer),
                               morphSource(MorphSource::pedal, layer));
        // The Wave 2's mod wheel directions (wave2-port ticket 66): the knobs the mode table gives
        // the wheel move from their byte (MORPH's, so a program's MORPH still applies) toward 127
        const auto wheelOn = [](const std::atomic<float>* p) { return p->load() > 0.5f; };
        const auto wheel = nordvst::synth::w2::wheelTargets(wheelOn(s.filterWheel), wheelOn(s.oscWheel),
                                                            wheelOn(s.lfoWheel));
        const int wheelCc = int(std::lround(127.0f * std::clamp(morphSource(MorphSource::wheel, layer), 0.0f, 1.0f)));
        const auto moved = [&](bool driven, int knob) {
            return driven ? nordvst::synth::w2::wheelByte(knob, wheelCc) : knob;
        };
        section.set(
            {.adr = {.attack = byte(s.attack), .decay = byte(s.decay),
                     .release = byte(s.release)},
             .filterAdr = {.attack = byte(s.filterAttack),
                           .decay = byte(s.filterDecay),
                           .release = byte(s.filterRelease)},
             .oscAdr = {.attack = byte(s.oscEnvAttack),
                        .decay = byte(s.oscEnvDecay),
                        .release = byte(s.oscEnvRelease)},
             .filterType = nordvst::synth::FilterType(index(s.filterType)),
             .cutoffKnob = moved(wheel.filter, byte(s.filterFreq)),
             .resonance = knob(s.filterRes, layer),
             .envAmount = byte(s.filterEnv),
             .kbdTrack = index(s.filterKbd),
             .velocity = index(s.filterVel) == 1,
             .osc = {.wave = nordvst::synth::selectedWave(index(s.oscType), index(s.oscCat), index(s.oscWave)),
                     // the knob's byte as the shape word k / 127 (oscillator.h)
                     .shape = float(moved(wheel.osc, byte(s.oscCtrl))) / 127.0f,
                     // ENV AMT, bipolar: the knob's travel as -60..60 steps, its middle 0,
                     // fractions kept (the firmware edit's range, osc_env.h)
                     .envSteps = 2.0f * nordvst::synth::osc_env_words::kFullSteps
                                     * std::clamp(knob(s.oscEnvAmt, layer), 0.0f, 1.0f)
                                 - nordvst::synth::osc_env_words::kFullSteps,
                     .envToPitch = index(s.oscEnvPitch) == 1,
                     .envVelocity = index(s.oscEnvVel) == 1,
                     // UNISON's list OFF, 1, 2, 3 is its level
                     .unison = index(s.unison),
                     // DUAL's list 0..3 is the Wave 2's dual mode
                     .dual = index(s.oscDual)},
             .level = sounding * nordvst::panel::kSynthIn,
             // the lists' order is the section's: OFF (poly), MONO, LEGATO; LAST, LO, HI
             .voiceMode = index(s.voiceMode),
             .priority = index(s.voicePrio),
             .glide = byte(s.glide),
             // VIBRATO's list is the section's: OFF, ON, WHEEL, DLY, PEDAL, A.T.
             .vibrato = index(s.vibrato),
             .vibratoRate = byte(s.vibratoRate),
             .vibratoAmount = int(std::lround(nordvst::synth::AnalogSection::kVibratoAmountMax
                                              * std::clamp(knob(s.vibratoAmount, layer), 0.0f, 1.0f))),
             .vibratoDelay = index(s.vibratoDelay),
             // OCTAVE's list is -2, -1, 0, +1, +2
             .octave = index(s.octave) - 2,
             // the LFO's lists are lfo.h's orders: TRI, SAW, INV SAW, SQUARE, S/H; OFF, OSC CTRL,
             // PITCH, FILTER. RATE and AMOUNT are knobs, MORPH moves them
             .lfoWave = index(s.lfoWave),
             .lfoDest = index(s.lfoDest),
             .lfoRate = byte(s.lfoRate),
             .lfoClock = s.lfoClock->load() > 0.5f,
             .lfoAmount = moved(wheel.lfo, byte(s.lfoAmount)),
             // the tunes' lists centred on 0; the amp envelope's VELOCITY OFF, 1, 2, 3 is its
             // setting; the layer's LEVEL fader as its byte (MORPH moves it), its PAN the fader's
             // travel as -kPan..kPan, its middle 0
             .tuneCoarse = index(s.tuneCoarse) - kTuneCoarseZero,
             .tuneFine = index(s.tuneFine) - kTuneFineZero,
             .ampVelocity = index(s.ampEnvVel),
             // SUSTAIN's list is OFF, then 0..127
             .ampSustain = index(s.ampEnvSus) - 1,
             .filterSustain = index(s.fenvSus) - 1,
             .envInvert = s.fenvInv->load() > 0.5f,
             // OSC ENV MODE's list is OFF, AD, AR: VoiceAdrs' order
             .oscEnvMode = index(s.oscEnvMode),
             .ampFast = s.ampEnvTransient->load() > 0.5f,
             .skipAttack = s.skipAtk->load() > 0.5f,
             // the sample filter's TYPE list LP12, LP24 and KBD TRK list 0, 1/3, 2/3, 1 are the
             // Wave 2's values; FREQ and VEL AMT knobs as their byte
             .sampleFilter = {.on = s.smpFltOn->load() > 0.5f,
                              .type = index(s.smpFltType),
                              .freq = byte(s.smpFltFreq),
                              .kbd = index(s.smpFltKbd),
                              .velAmt = byte(s.smpFltVel)},
             .filterOn = s.filterOn->load() > 0.5f,
             .filterDrive = index(s.filterDrive),
             .layerLevel = byte(s.level),
             .layerPan = int(std::lround(2.0f * kPan * std::clamp(s.pan->load(), 0.0f, 1.0f))) - kPan});
        section.setSustain(pedals_[std::size_t(kSynthRack + l)].sustain && s.sustped->load() > 0.5f);
        const auto& range = kBendRanges[listIndex(s.bendRange, int(std::size(kBendRanges)) - 1)];
        const float bend = bend_[std::size_t(layer)];
        section.setBend(s.pstick->load() > 0.5f ? (bend > 0.0 ? range.up : range.down) * bend : 0.0);
        // The arpeggiator: RATE and RANGE are knobs (MORPH moves them), the mode list arp.h's order,
        // the direction through arpDirectionFromPanel. RUN switched releases the step, then the
        // layer's notes (the firmware's all-notes-off); the keys held stay in the pool.
        arp_[std::size_t(l)].set({.run = s.arpRun->load() > 0.5f,
                                  .mode = nordvst::synth::ArpMode(index(s.arpMode)),
                                  .direction = nordvst::synth::arpDirectionFromPanel(index(s.arpDir)),
                                  .zigzag = s.arpZigzag->load() > 0.5f,
                                  .rate = byte(s.arpRate),
                                  .clock = s.arpClock->load() > 0.5f,
                                  .range = byte(s.arpRange),
                                  .pattern = index(s.arpPattern),
                                  .monoVoice = index(s.voiceMode) != nordvst::synth::AnalogSection::kPoly,
                                  .kbSync = s.arpKbSync->load() > 0.5f},
                                 [&](int note) { section.untrigger(note); }, [&] { section.allNotesOff(); });
        // KB HOLD is the section's, and EXCLUDE takes the layer out of it (manual p. 36)
        hold_[std::size_t(l)].set(kbHold_->load() > 0.5f && s.kbExclude->load() <= 0.5f,
                                  [this, l](int note) { synthKeyUp(l, note, 0); });
    }
    synth_.groupLfos(group_[std::size_t(kFirstSynthGroup + nordvst::panel::kLfoGroup)]->load() > 0.5f);

    // MOD 1 and MOD 2 per layer. The type list's index is the kFx1Type /
    // kFx2Type halved and VARIATION the odd one (Mod2::type); RATE and AMOUNT
    // are the 0..127 the laws read.
    const auto level = [](const std::atomic<float>* v) { return int(std::lround(v->load() * 127.0f)); };
    // REVERB's lists, like AMP's, are composed in fx::Reverb's own order (SPRING ..
    // CATH; OFF, BRIGHT, DARK), so their index is the unit's number.
    // AMP SIM/EQ: the type list's index is fx::Amp's model (OFF, SMALL, JC,
    // TWIN, LP, HP); BASS, GAIN and TREBLE are bipolar, their middle 0 dB, as
    // counts -60..60 of 0.25 dB (ASSUMED by nd-matrix-1).
    const auto counts = [](const std::atomic<float>* v) { return int(std::lround(v->load() * 120.0f)) - 60; };
    // DELAY: TEMPO is kDlyRateClkDiv's 14 bits, the knob's left end the longest time;
    // its lists go through the tables the constructor read by name.
    const auto pick = [](const std::atomic<float>* v, const auto& table) {
        return table[std::size_t(std::clamp(int(v->load() + 0.5f), 0, int(std::size(table)) - 1))];
    };
    const auto on = [](const std::atomic<float>* v) { return v->load() > 0.5f; };
    const int delayTaps = delayTaps_.load(std::memory_order_acquire);   // read before the TEMPO it set
    std::array<nordvst::fx::LayerFx, nordvst::fx::Rack::kLayers> fx;
    for (int layer = 0; layer < nordvst::fx::Rack::kLayers; ++layer) {
        // the knobs MORPH moves (a program's, ticket 21), as their 0..127, at the layer's Morph sources
        const auto turned = [this, layer](const Knob& k) { return int(std::lround(std::clamp(knob(k, layer), 0.0f, 1.0f) * 127.0f)); };
        const int expression = int(std::lround(morphSource(nordvst::panel::MorphSource::pedal, layer) * 127.0f));   // CC 11's byte
        const auto& m1 = mod1_[std::size_t(layer)];
        const bool rateMorphed = m1.rate.depths != nullptr && (*m1.rate.depths)[std::size_t(nordvst::panel::MorphSource::pedal)] != 0.0f;
        const auto& m2 = mod2_[std::size_t(layer)];
        const auto& a = amp_[std::size_t(layer)];
        const auto& d = delay_[std::size_t(layer)];
        const auto& c = comp_[std::size_t(layer)];
        const auto& r = reverb_[std::size_t(layer)];
        fx[std::size_t(layer)] = {.mod1On = m1.on->load() > 0.5f, .mod1Type = m1.firmwareType(),
                          .mod1Rate = wahPedal_[std::size_t(layer)].rate(m1.firmwareType(), turned(m1.rate), expression, rateMorphed),
                          .mod1Amount = turned(m1.amount), .mod1Presses = pedals_[std::size_t(layer)].pumpPresses,
                          .mod1Clocked = on(mod1Clock_[std::size_t(layer)]),
                          .mod2On = m2.on->load() > 0.5f, .mod2Type = m2.firmwareType(),
                          .mod2Rate = turned(m2.rate), .mod2Amount = turned(m2.amount),
                          .ampOn = a.on->load() > 0.5f, .ampModel = int(a.type->load() + 0.5f),
                          .ampVariation = a.variation->load() > 0.5f, .ampDrive = turned(a.drive),
                          .ampBass = counts(a.bass), .ampMid = counts(a.mid),
                          .ampTreble = counts(a.treble), .ampMidFreq = turned(a.freq),
                          .compOn = on(c.on), .compAmount = level(c.amount),
                          .delayOn = on(d.on),
                          .delayTempo = int(std::lround(std::clamp(knob(d.tempo, layer), 0.0f, 1.0f) * 16383.0f)),
                          .delayClockBpm = on(d.mstclk) ? clock_.bpm : 0.0,
                          .delayTaps = delayTaps,
                          .delayFeedback = turned(d.feedback), .delayMix = turned(d.mix),
                          .delayEffect = pick(d.effects, delayEffect_), .delayVariation = on(d.variation),
                          .delayFilter = pick(d.filter, delayFilter_), .delayPingPong = on(d.pingpong),
                          .delayAnalog = on(d.analog),
                          .reverbOn = on(r.on), .reverbType = int(r.type->load() + 0.5f),
                          .reverbVariation = on(r.variation), .reverbMix = turned(r.mix),
                          .reverbColor = int(r.color->load() + 0.5f)};
    }
    // LAYER EFFECTS ON (manual p. 48: "All effects can be turned On or Off at once"): off, as with each
    // unit's own ON off, which stay as they are. ASSUMED, the firmware's reader of the switch not traced:
    // that the GLOBAL units are among them, and that a tail ends as it does at the unit's own ON.
    if (!on(fxOn_))
        for (auto& f : fx) f.mod1On = f.mod2On = f.ampOn = f.compOn = f.delayOn = f.reverbOn = false;
    // GLOBAL: each unit put GLOBAL runs once, on the layers' sum, with the FX-focused layer's
    // values, the ones the panel shows (ticket 23, the user's decision of 2026-12-14). A routing
    // departure: the firmware links a GLOBAL DELAY's or COMP's ids across layers and keeps a unit
    // per layer (VERIFIED form; ASSUMED there, that the focused layer's values win when the stored
    // ones differ). GLOBAL REVERB leaves the level as it is (docs/effects-spec.md).
    nordvst::fx::Rack::Global global;
    for (std::size_t u = 0; u < global.size(); ++u) global[u] = on(fxGlobal_[u]);
    rack_.setGlobal(global, fx[std::size_t(fxFocusedLayer())]);
    for (int layer = 0; layer < nordvst::fx::Rack::kLayers; ++layer) rack_.set(layer, fx[std::size_t(layer)]);
}

bool NordVstProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono()) return false;
    // a layer's own output: stereo, or off
    for (int b = 1; b < layouts.outputBuses.size(); ++b)
        if (const auto& own = layouts.outputBuses[b]; !own.isDisabled() && own != juce::AudioChannelSet::stereo()) return false;
    return true;
}

void NordVstProcessor::processBlock(juce::AudioBuffer<float>& buffer,
                                    juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();
    keyboard_.processNextMidiBuffer(midi, 0, buffer.getNumSamples(), true);
    blocks_.fetch_add(1, std::memory_order_relaxed);

    if (rack_.maxFrames() == 0) return;  // not prepared
    auto* left = buffer.getWritePointer(0);
    auto* right = getMainBusNumOutputChannels() > 1 ? buffer.getWritePointer(1) : left;
    // a layer the settings page puts apart, on its own bus when the host gave it one
    Outputs outs{{left, right}, {}};
    for (int l = 0; l < nordvst::fx::Rack::kLayers; ++l) {
        outs.layers[std::size_t(l)] = outs.main;
        if (!apart_[std::size_t(l)].load(std::memory_order_relaxed)) continue;
        auto bus = getBusBuffer(buffer, false, busOf(l));
        if (bus.getNumChannels() == 2) outs.layers[std::size_t(l)] = {bus.getWritePointer(0), bus.getWritePointer(1)};
    }
    const auto frames = std::size_t(buffer.getNumSamples());
    readClock(int(frames));

    // A load's sound goes in here (swapSound). try_lock, never lock: a load takes swap_ only when no
    // audio ran, and the block that comes back just then is dropped. A dropped block
    // still advances the rack (the last render below, silent), so the frames
    // in flight are released rather than replayed after the gap. Its MIDI is
    // carried to the next block that plays, at its start: a key-up lost here
    // would leave its key sounding for ever.
    lastBlockMs_ = juce::Time::getMillisecondCounter();
    std::unique_lock<std::mutex> guard(swap_, std::try_to_lock);
    if (guard.owns_lock()) {
        if (auto* s = swapping_.exchange(nullptr)) {
            s->make();
            s->made = true;   // and `s` is gone
        }
    } else {
        dropped_.fetch_add(1, std::memory_order_relaxed);
        for (const auto metadata : midi) carried_.addEvent(metadata.getMessage(), 0);
    }
    const bool play = guard.owns_lock()
                      && (std::any_of(instrument_.begin(), instrument_.end(), [](const auto& i) { return i && i->ok; })
                          || std::any_of(pianos_.begin(), pianos_.end(),
                                         [](const auto& p) { return p.piano && p.piano->instrument().ok; }));

    // Render in the gaps between timed events so each lands on its sample
    // rather than the block boundary. The events are the block's MIDI and the
    // arpeggiator's steps (ticket 14), in time order, a MIDI event before a
    // step on the same sample. The arpeggiator runs only in a block that
    // plays (ASSUMED: its clock waits out a dropped block).
    std::size_t done = 0;
    if (play) {
        const auto renderTo = [&](std::size_t at) {
            if (at <= done) return;
            renderSections(outs.from(done), at - done);
            done = at;
        };
        // The layers' arpeggiators move together, to the first next tick of any of them at a
        // time, so the steps reach the layers in time order (layer A first on a shared sample).
        std::size_t stepped = 0;
        const auto stepTo = [&](std::size_t at) {
            while (stepped < at) {
                std::size_t n = at - stepped;
                for (const auto& a : arp_) n = std::min(n, std::size_t(a.untilTick()));
                for (int l = 0; l < kSynthLayers; ++l)
                    arp_[std::size_t(l)].run(int(n),
                                             [&](int offset, int note, int velocity, unsigned lanes) {
                                                 renderTo(stepped + std::size_t(offset));
                                                 synth_[l].trigger(note, velocity, lanes);
                                             },
                                             [&](int offset, int note) {
                                                 renderTo(stepped + std::size_t(offset));
                                                 synth_[l].untrigger(note);
                                             });
                stepped += n;
            }
        };
        if (panic_.exchange(false)) panic();   // before the panel, which switches the effects on again
        applyPanel();
        putClock(0, clock_.jumped);
        clock_.jumped = false;   // kept over the blocks that do not play
        // a bounce renders faster than the piano streams: its voices wait
        for (auto& p : pianos_)
            if (p.piano) p.piano->setOffline(isNonRealtime());
        for (const auto metadata : carried_) handleMidi(metadata.getMessage(), 0);
        for (const auto metadata : midi) {
            const auto at = std::size_t(juce::jlimit(0, int(frames), metadata.samplePosition));
            stepTo(at);
            renderTo(at);
            handleMidi(metadata.getMessage(), int(at));
        }
        stepTo(frames);
    }
    // carried MIDI has played, or there was nothing loaded for it to play on
    if (guard.owns_lock()) carried_.clear();
    if (guard.owns_lock() && !play) noKeys(0);   // their key-ups are not heard either
    renderSections(outs.from(done), frames - done, play);
    publishPeaks();

    if (buffer.getNumChannels() == 1) return;  // mono: right aliases left
}

void NordVstProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const juce::ScopedValueSetter<bool> bypassed(hostBypassed_, true);
    processBlock(buffer, midi);
}

void NordVstProcessor::handleMidi(const juce::MidiMessage& message, int at) {
    // **The three Morph sources, off the wire.** CC 1, channel pressure
    // and CC 11 — declared in `PanelBridge.h`, and read here so a Morph
    // moves inside the block it arrived in rather than at the next
    // boundary.
    // Each reaches the layers that hear its channel, as the pitch wheel and the pedals do
    // (morphSource_, bend_, pedals_), and kAnyChannel from every channel.
    const int channel = message.getChannel();
    const Hearing hears = hearing(channel);   // read once: the settings page may change a channel meanwhile
    const auto toLayers = [&](auto&& set) {
        for (int l = 0; l < nordvst::settings::kLayers; ++l)
            if (hears[std::size_t(l)]) set(l);
    };
    const auto source = [&](nordvst::panel::MorphSource s, int value) {
        const float at = float(value) / 127.0f;
        morphSource_[std::size_t(kAnyChannel)][std::size_t(s)].store(at);
        toLayers([&](int l) { morphSource_[std::size_t(l)][std::size_t(s)].store(at); });
    };
    using nordvst::panel::MorphSource;
    if (message.isController() && message.getControllerNumber() == 1) source(MorphSource::wheel, message.getControllerValue());
    if (message.isChannelPressure()) source(MorphSource::aftertouch, message.getChannelPressureValue());
    if (message.isController() && message.getControllerNumber() == 11) source(MorphSource::pedal, message.getControllerValue());
    // polyphonic aftertouch: the layers the key was struck on, by its channel (keyPressure_)
    // A pressure under the hardest moves no source, and asks no applyPanel.
    bool pressed = false;
    if (const int key = message.getNoteNumber(); message.isAftertouch() && key >= 0 && key < 128) {
        pressed = pressKey(kAnyChannel, key, message.getAfterTouchValue());
        for (int l = 0; l < nordvst::settings::kLayers; ++l)
            if (struckOn_[std::size_t(l)][std::size_t(key)] == channel) pressed |= pressKey(l, key, message.getAfterTouchValue());
    }
    // MOD 1's pump pedal (manual p. 69): each press ducks a PUMP in PED.
    if (message.isController() && message.getControllerNumber() == 87)
        toLayers([&](int l) { pumpPedal(l, message.getControllerValue() >= 64); });
    // the pedals at CC 67 and 66, as the settings page sets them
    if (message.isController())
        for (std::size_t i = 0; i < nordvst::settings::kPedalControllers.size(); ++i)
            if (message.getControllerNumber() == nordvst::settings::kPedalControllers[i]) pedal(i, hears, message.getControllerValue() >= 64, at);
    // CC 64, each layer through its SUSTPED
    if (message.isSustainPedalOn() || message.isSustainPedalOff())
        toLayers([&](int l) { pedals_[std::size_t(l)].sustain = message.isSustainPedalOn(); });
    if (message.isPitchWheel()) {
        const float bend = juce::jlimit(-1.0f, 1.0f, float(message.getPitchWheelValue() - 8192) / 8191.0f);
        toLayers([&](int l) { bend_[std::size_t(l)] = bend; });
    }
    if (message.isController() || message.isChannelPressure() || pressed || message.isPitchWheel()) applyPanel();

    // **The split is applied to note-ons only.** A note-off outside the
    // zone has nothing to stop and a note-off *inside* it must always
    // arrive, or moving the split while a key is held would strand the
    // voice sounding for ever.
    // Each layer's KB ZONE gates it on the key played (before OCTAVE, nd-matrix-1
    // zone-key-ranges.md, and before TRANSPOSE, VERIFIED both): the firmware's range of its zone
    // code under the split points. The keybed's edges, bounds of every code there, are opened to the whole MIDI range.
    // PIANO takes the crossfade at a point as a gain. A SYNTH layer only gates: its key path
    // copies the gain into RAM and never reads it, and the DSP word is bit for bit the same
    // with and without the fade (ARM run of 0xC01EC690, split Mid C4 width 1, keys 54..72).
    // SYNTH's keys reach each layer whose ON is lit, through its KB HOLD and its arpeggiator,
    // which passes them on to the layer with RUN off and walks them with RUN on. A key-up reaches
    // every layer: one that never had the key lets go of nothing. ON put out stops the new keys
    // alone: what the keys down, the pedal, KB HOLD or the arpeggiator hold sounds on until they
    // let go (manual p. 36; VERIFIED, unicorn run: tools/ndm1_held_keys_oracle.py).
    // A note TRANSPOSE moves out of 0..127 is not played (ASSUMED: the firmware's keys stop at 21 and 108).
    // A layer plays the notes of its MIDI channel (the settings page's, All by default), and the
    // SOSTENUTO pedal holds, on its layers, the key-ups of the keys down when it went down (Pedals.h).
    if (message.isNoteOn()) {
        const int note = message.getNoteNumber();
        if (note < 0 || note >= 128) return;   // a byte: one past 127 from a malformed message indexes nothing
        toLayers([&](int l) {
            struckOn_[std::size_t(l)][std::size_t(note)] = std::uint8_t(channel);
            pedals_[std::size_t(l)].sostenuto.keyDown(channel, note);
        });
        const auto points = split();
        const bool splitOn = splitOn_->load() > 0.5f;
        const int moved = note + transposition();
        for (int l = 0; sectionWired_ && synthSection_->load() > 0.5f && l < kSynthLayers; ++l) {
            if (!hears[std::size_t(kSynthRack + l)] || synthParams_[std::size_t(l)].on->load() <= 0.5f
                || zoneGain(synthParams_[std::size_t(l)].zone, points, splitOn, note) <= 0.0f)
                continue;
            auto& keys = synthKeys_[std::size_t(l)];
            if (keys.at(note) != moved) endSynthKey(l, note, at);   // down twice with no key-up, TRANSPOSE moved between
            if (moved < 0 || moved >= 128 || keys.down(note, moved) < 0) continue;
            const bool again = hold_[std::size_t(l)].keyDown(moved, [this, l, at](int n) { synthKeyUp(l, n, at); });
            layerKey(nordvst::fx::Rack::kSynth + l, moved, true, at);   // the arpeggio starts at the clock's 0
            arp_[std::size_t(l)].keyDown(moved, message.getVelocity(),
                                         [this, l, again](int n, int v) { synth_[l].noteOn(n, v, again); },
                                         [this, l](int n) { synth_[l].untrigger(n); });
        }
        for (int k = 0; pianoSection_->load() > 0.5f && k < kPianoLayers; ++k) {
            auto& p = pianos_[std::size_t(k)];
            // OCTAVE moves the note and not the zone (nd-matrix-1 morph-and-zones.md, VERIFIED); a layer
            // off starts no key, and one at LEVEL 0 plays under a gain a Morph may raise
            const int shifted = moved + 12 * (int(std::lround(p.octave->load())) - 2);
            const float zone = zoneGain(p.zone, points, splitOn, note);
            if (hears[std::size_t(k)] && zone > 0.0f && p.on->load() > 0.5f && shifted >= 0 && shifted < 128) {
                layerKey(k, note, true, at);
                if (const int was = p.keys.up(note); was >= 0) p.player.noteOff(was);
                // UNA CORDA: the note under nd-matrix-1's gain (Pedals.h)
                if (p.keys.down(note, shifted) >= 0) p.player.noteOn(shifted, message.getVelocity(), pedals_[std::size_t(k)].soft ? zone * nordvst::pedals::kUnaCorda : zone);
            }
        }
    } else if (message.isNoteOff()) {
        const int key = message.getNoteNumber();
        if (key < 0 || key >= 128) return;
        // the key's pressure goes with it, held by SOSTENUTO or not
        bool eased = false;
        for (int row = 0; row <= kAnyChannel; ++row)
            if (keyPressure_[std::size_t(row)][std::size_t(key)] != 0
                && (row == kAnyChannel || struckOn_[std::size_t(row)][std::size_t(key)] == channel))
                eased |= pressKey(row, key, 0);
        // each layer hears the key-up of the channel its key was struck on, unless its SOSTENUTO holds
        // it (which hears every key-up of its channel, so that a key struck again on another one since
        // leaves it no key down)
        for (int l = 0; l < nordvst::settings::kLayers; ++l) {
            const bool held = pedals_[std::size_t(l)].sostenuto.keyUp(channel, key);
            if (struckOn_[std::size_t(l)][std::size_t(key)] == channel && !held) endKey(l, key, at);
        }
        if (eased) applyPanel();
    } else if (message.isAllNotesOff() || message.isAllSoundOff()) {
        // on the layers that hear its channel, as a note
        toLayers([&](int l) {
            if (l < kSynthRack) {
                auto& p = pianos_[std::size_t(l)];
                p.player.allNotesOff();
                p.keys.clear();
            } else {
                const int s = l - kSynthRack;
                synth_[s].allNotesOff();
                hold_[std::size_t(s)].clear();
                synthKeys_[std::size_t(s)].clear();
                arp_[std::size_t(s)].allNotesOff();
            }
            noKeys(l, at);
        });
    }
}

void NordVstProcessor::endKey(int layer, int key, int at) {
    if (layer < kSynthRack) {
        layerKey(layer, key, false, at);
        auto& p = pianos_[std::size_t(layer)];
        if (const int was = p.keys.up(key); was >= 0) p.player.noteOff(was);
    } else {
        endSynthKey(layer - kSynthRack, key, at);
    }
    // the key struck on no channel now: a polyphonic aftertouch of it reaches no layer
    struckOn_[std::size_t(layer)][std::size_t(key)] = 0;
}

bool NordVstProcessor::pressKey(int row, int key, int value) {
    auto& keys = keyPressure_[std::size_t(row)];
    keys[std::size_t(key)] = std::uint8_t(value);
    const float hardest = float(*std::max_element(keys.begin(), keys.end())) / 127.0f;
    auto& source = morphSource_[std::size_t(row)][std::size_t(nordvst::panel::MorphSource::aftertouch)];
    return source.exchange(hardest) != hardest;
}

NordVstProcessor::Hearing NordVstProcessor::hearing(int channel) const {
    Hearing hears;
    for (int l = 0; l < nordvst::settings::kLayers; ++l) hears[std::size_t(l)] = heard(l, channel);
    return hears;
}

void NordVstProcessor::pumpPedal(int layer, bool down) {
    auto& lp = pedals_[std::size_t(layer)];
    if (down && !lp.pumpDown) lp.pumpPresses = (lp.pumpPresses + 1) & 0xFF;
    lp.pumpDown = down;
}

void NordVstProcessor::pedal(std::size_t pedal, const Hearing& hears, bool down, int at) {
    using nordvst::settings::Role;
    for (std::size_t l = 0; l < pedals_.size(); ++l) {
        if (!hears[l]) continue;
        auto& lp = pedals_[l];
        const Role role = down ? pedalRole(pedal) : std::exchange(lp.pressedAs[pedal], Role::off);
        if (down) lp.pressedAs[pedal] = role;
        switch (role) {
        case Role::unaCorda: lp.soft = down; break;
        case Role::sostenuto:
            if (down) lp.sostenuto.press();
            else
                lp.sostenuto.release([this, l, at](int on, int key) {
                    // a key struck again since, on another channel, is that one's
                    if (struckOn_[l][std::size_t(key)] == on) endKey(int(l), key, at);
                });
            break;
        case Role::pump: pumpPedal(int(l), down); break;
        case Role::off: break;
        }
    }
}

void NordVstProcessor::releasePedals() {
    for (auto& lp : pedals_) {
        lp.sostenuto.clear();
        lp.soft = false;
        lp.pressedAs.fill(nordvst::settings::Role::off);
    }
}

void NordVstProcessor::panic() {
    for (auto& lp : pedals_) lp.sustain = false;
    releasePedals();
    bend_.fill(0.0f);
    for (int l = 0; l < kSynthLayers; ++l) {
        hold_[std::size_t(l)].clear();
        synthKeys_[std::size_t(l)].clear();
        arp_[std::size_t(l)].allNotesOff();
        synth_[l].silence();
    }
    noKeys(0);   // the Master Clock runs on, and the next key is a first one
    for (auto& p : pianos_) {
        p.player.setSustain(false);
        p.player.reset();
        p.keys.clear();
    }
    for (auto& row : morphSource_)
        for (auto& source : row) source.store(0.0f);
    for (auto& row : keyPressure_) row.fill(0);
    rack_.silence();
}

void NordVstProcessor::endSynthKey(int layer, int key, int at) {
    const int note = synthKeys_[std::size_t(layer)].up(key);
    if (note >= 0 && hold_[std::size_t(layer)].keyUp(note)) synthKeyUp(layer, note, at);
}

void NordVstProcessor::synthKeyUp(int layer, int note, int at) {
    layerKey(nordvst::fx::Rack::kSynth + layer, note, false, at);
    arp_[std::size_t(layer)].keyUp(note, [this, layer](int n) { synth_[layer].noteOff(n); });
}

float NordVstProcessor::pianoGain(const PianoLayer& p, int layer) const {
    // LEVEL through the firmware's law (v / 127)^2 (handler 0xC011A7A4, nd-matrix-1
    // piano-bus-convention.md, VERIFIED run)
    const float v = knob(p.level, layer);
    return v * v;
}

void NordVstProcessor::publishPeaks() {
    const auto raise = [](std::atomic<float>& held, float to) {
        float seen = held.load(std::memory_order_relaxed);
        while (seen < to && !held.compare_exchange_weak(seen, to, std::memory_order_relaxed)) {}
    };
    for (int l = 0; l < kMeteredLayers; ++l) {
        raise(layerPeak_[std::size_t(l)], rack_.takePeak(l));
        raise(layerReduction_[std::size_t(l)], rack_.takeReduction(l));
    }
}

juce::AudioProcessorEditor* NordVstProcessor::createEditor() {
    return new NordVstEditor(*this);
}

// A Morph's child in the state: its control, and its depth from each MorphSource, in that order.
static const juce::Identifier kMorphId{"id"};
static const juce::Identifier kMorphDepths[nordvst::panel::kMorphSourceCount] = {"wheel", "aftertouch", "pedal"};

// --- the settings page (ticket 25) ---

namespace {

using nordvst::settings::Role;

// The settings for every instance of the process, and their file (setSettingsFile).
struct SharedSettings {
    std::mutex lock;
    juce::File file;   // none: %APPDATA%\Nord VST\settings.xml
    std::optional<nordvst::settings::Global> global;   // the file's, read at the first call
    // the pedals' roles, for the audio thread
    std::array<std::atomic<int>, nordvst::settings::kPedalControllers.size()> roles{int(Role::unaCorda), int(Role::sostenuto)};
    std::atomic<bool> followFx{true};   // for the editors, at every frame
    std::unique_ptr<nordvst::Favourites> favourites;   // read at the first call
};
SharedSettings& sharedSettings() {
    static SharedSettings s;
    return s;
}

const juce::Identifier kSettingsTag{"SETTINGS"}, kLeft{"left"}, kMiddle{"middle"}, kScale{"scale"}, kFolder{"folder"}, kFollowFx{"followFx"};

juce::String roleName(Role r) { return juce::String(std::string(nordvst::settings::kRoleNames[std::size_t(r)])); }
Role roleNamed(const juce::String& name, Role otherwise) {
    for (std::size_t i = 0; i < nordvst::settings::kRoleNames.size(); ++i)
        if (name == roleName(Role(i))) return Role(i);
    return otherwise;
}

// The file's settings; a missing or unreadable one, or a value out of range, gives the default.
nordvst::settings::Global readGlobal(const juce::File& file) {
    nordvst::settings::Global g;
    const auto xml = juce::parseXML(file);
    if (xml == nullptr) return g;
    const auto t = juce::ValueTree::fromXml(*xml);
    g.left = roleNamed(t.getProperty(kLeft).toString(), g.left);
    g.middle = roleNamed(t.getProperty(kMiddle).toString(), g.middle);
    if (const int scale = t.getProperty(kScale, g.scale); scale >= 0 && scale < int(nordvst::settings::kScales.size())) g.scale = scale;
    g.folder = t.getProperty(kFolder).toString().toStdString();
    g.followFx = t.getProperty(kFollowFx, g.followFx);
    return g;
}

// None outside the plugin (NORDVST_USER_SETTINGS, CMakeLists.txt) until a test hands one: a test or a tool
// neither reads nor writes the user's, and runs on the defaults.
juce::File settingsFile(const SharedSettings& s) {
    if (s.file != juce::File()) return s.file;
#if NORDVST_USER_SETTINGS
    // %APPDATA% on Windows; ~/Library on a Mac, whose applications keep theirs in Application Support
    auto data = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
  #if JUCE_MAC
    data = data.getChildFile("Application Support");
  #endif
    return data.getChildFile("Nord VST").getChildFile("settings.xml");
#else
    return {};
#endif
}

// Under the lock: what is read of the settings held without it, the pedals' roles on the audio thread.
void publish(SharedSettings& s) {
    s.followFx.store(s.global->followFx);
    s.roles[0].store(int(s.global->left));
    s.roles[1].store(int(s.global->middle));
}

// Under the lock: the settings, read from the file at the first call, and published.
const nordvst::settings::Global& globalLocked(SharedSettings& s) {
    if (!s.global) {
        s.global = readGlobal(settingsFile(s));
        publish(s);
    }
    return *s.global;
}

const juce::Identifier kProjectTag{"PROJECT_SETTINGS"};
juce::Identifier channelKey(int l) { return juce::Identifier("channel" + juce::String(l)); }
juce::Identifier apartKey(int l) { return juce::Identifier("apart" + juce::String(l)); }

}  // namespace

nordvst::settings::Global NordVstProcessor::globalSettings() {
    auto& s = sharedSettings();
    const std::lock_guard<std::mutex> hold(s.lock);
    return globalLocked(s);
}

void NordVstProcessor::setGlobalSettings(const nordvst::settings::Global& g) {
    auto& s = sharedSettings();
    const std::lock_guard<std::mutex> hold(s.lock);
    s.global = g;
    publish(s);
    juce::ValueTree t(kSettingsTag);
    t.setProperty(kLeft, roleName(g.left), nullptr);
    t.setProperty(kMiddle, roleName(g.middle), nullptr);
    t.setProperty(kScale, g.scale, nullptr);
    t.setProperty(kFolder, juce::String(g.folder), nullptr);
    t.setProperty(kFollowFx, g.followFx, nullptr);
    const auto file = settingsFile(s);
    if (file == juce::File()) return;
    file.getParentDirectory().createDirectory();
    file.replaceWithText(t.toXmlString());
}

void NordVstProcessor::setSettingsFile(const juce::File& file) {
    auto& s = sharedSettings();
    const std::lock_guard<std::mutex> hold(s.lock);
    s.file = file;
    s.global.reset();
    globalLocked(s);
    s.favourites.reset();
}

nordvst::Favourites& NordVstProcessor::favourites() {
    auto& s = sharedSettings();
    const std::lock_guard<std::mutex> hold(s.lock);
    if (!s.favourites) {
        const auto file = settingsFile(s);
        s.favourites = std::make_unique<nordvst::Favourites>(file == juce::File() ? file : file.getSiblingFile("favourites.xml"));
    }
    return *s.favourites;
}

bool NordVstProcessor::followsFx() { return sharedSettings().followFx.load(); }

nordvst::settings::Role NordVstProcessor::pedalRole(std::size_t pedal) {
    return Role(sharedSettings().roles[pedal].load(std::memory_order_relaxed));
}

juce::File NordVstProcessor::defaultPatchFolder() {
    const auto folder = globalSettings().folder;
    return folder.empty() ? documentsFolder() : juce::File(juce::String(folder));
}

nordvst::settings::Project NordVstProcessor::projectSettings() const {
    nordvst::settings::Project p;
    for (std::size_t l = 0; l < p.channel.size(); ++l) {
        p.channel[l] = channel_[l].load();
        p.apart[l] = apart_[l].load();
    }
    return p;
}

void NordVstProcessor::setProjectSettings(const nordvst::settings::Project& p) {
    for (std::size_t l = 0; l < p.channel.size(); ++l) {
        channel_[l].store(std::clamp(p.channel[l], 0, nordvst::settings::kChannels));
        apart_[l].store(p.apart[l]);
    }
}

void NordVstProcessor::getStateInformation(juce::MemoryBlock& destination) {
    juce::MemoryOutputStream stream(destination, false);
    // the project's settings, which a program (stateTree) does not carry
    auto state = stateTree();
    juce::ValueTree project(kProjectTag);
    const auto p = projectSettings();
    for (int l = 0; l < nordvst::settings::kLayers; ++l) {
        project.setProperty(channelKey(l), p.channel[std::size_t(l)], nullptr);
        project.setProperty(apartKey(l), p.apart[std::size_t(l)], nullptr);
    }
    state.appendChild(project, nullptr);
    state.writeToStream(stream);
}

void NordVstProcessor::keepPatterns() {
    for (int l = 0; l < kSynthLayers; ++l)
        if (const int on = listIndex(synthParams_[std::size_t(l)].arpPattern, nordvst::synth::kArpPatterns - 1); on > 0) keptPattern_[std::size_t(l)] = on;
}

juce::ValueTree NordVstProcessor::stateTree() {
    // The tree's own state, with the loaded sample hung on it as a property.
    // The sample is not a parameter — it is content, chosen by name, and a
    // host that interpolated between two of them would be doing something
    // nobody asked for.
    auto state = state_.copyState();
    state.setProperty("stateVersion", kStateVersion, nullptr);
    for (int l = 0; l < kSynthLayers; ++l)
        state.setProperty(juce::String("sample.") + nordvst::panel::kSynthLayers[l], loadedName(l), nullptr);
    for (int l = 0; l < kPianoLayers; ++l)
        state.setProperty(juce::String("piano.") + nordvst::panel::kPianoLayers[l], pianoName(l), nullptr);
    state.setProperty("split", int(split_.load()), nullptr);
    for (int l = 0; l < kSynthLayers; ++l)
        state.setProperty(juce::String("pattern.") + nordvst::panel::kSynthLayers[l], keptPattern(l), nullptr);
    state.setProperty("program", programName_, nullptr);
    state.setProperty("edited", edited(), nullptr);
    juce::ValueTree morphs(kMorphsChild);
    for (const auto& [id, depths] : morph_) {
        if (depths == std::array<float, 3>{}) continue;
        juce::ValueTree morph("MORPH");
        morph.setProperty(kMorphId, id, nullptr);
        for (std::size_t s = 0; s < depths.size(); ++s) morph.setProperty(kMorphDepths[s], depths[s], nullptr);
        morphs.appendChild(morph, nullptr);
    }
    state.appendChild(morphs, nullptr);
    return state;
}

// A saved parameter's id and value, as JUCE writes them.
static const juce::Identifier kParamId{"id"}, kParamValue{"value"};

static void setParam(juce::ValueTree& state, const std::string& id, float value) {
    auto param = state.getChildWithProperty(kParamId, juce::String(id));
    if (!param.isValid()) {
        param = juce::ValueTree("PARAM");
        param.setProperty(kParamId, juce::String(id), nullptr);
        state.appendChild(param, nullptr);
    }
    param.setProperty(kParamValue, value, nullptr);
}

// A state from before PIANO A and B had a piano each (version 7), rewritten to sound as it did (the
// user's decision of 2026-12-16): its one set of PIANO settings, effects and Morphs goes to both
// layers, and its piano to A, and to B too when B alone was lit. Both lit, B made no sound: it goes off.
// The focuses go to the layer that played.
static void splitPiano(juce::ValueTree& state) {
    using namespace nordvst::panel;
    if (int(state.getProperty("stateVersion", 0)) >= 7) return;
    static const juce::Identifier kPiano{"piano"};
    const auto split = [](juce::ValueTree tree, const juce::Identifier& key) {
        for (int i = tree.getNumChildren(); --i >= 0;) {
            const auto child = tree.getChild(i);
            const auto id = child.getProperty(key).toString().toStdString();
            if (!id.starts_with("piano.") || parameter(layeredId(id, "a")) == nullptr) continue;
            for (const char* l : kPianoLayers) {
                auto own = child.createCopy();
                own.setProperty(key, juce::String(layeredId(id, l)), nullptr);
                tree.appendChild(own, nullptr);
            }
            tree.removeChild(i, nullptr);
        }
    };
    split(state, kParamId);
    split(state.getChildWithName(NordVstProcessor::kMorphsChild), kMorphId);
    const auto set = [&](const char* id, float value) { setParam(state, id, value); };
    const auto lit = [&](const char* id) {
        return float(state.getChildWithProperty(kParamId, id).getProperty(kParamValue, parameter(id)->defaultValue)) > 0.5f;
    };
    const bool b = !lit("piano.a.on") && lit("piano.b.on");
    if (!b) set("piano.b.on", 0.0f);
    set(kPianoFocusParameter, b ? 1.0f : 0.0f);
    set(kPianoFxFocusParameter, b ? 1.0f : 0.0f);
    const auto piano = state.getProperty(kPiano).toString();
    state.setProperty("piano.a", piano, nullptr);
    state.setProperty("piano.b", b ? piano : juce::String(), nullptr);
    state.removeProperty(kPiano, nullptr);
}

// A state from before KB HOLD was the section's (version 8) has one a layer: on when any layer holds,
// the others out of it, so that each holds or not as it did.
static void joinKbHold(juce::ValueTree& state) {
    using namespace nordvst::panel;
    if (int(state.getProperty("stateVersion", 0)) >= 8) return;
    std::array<bool, std::size(kSynthLayers)> holds{};
    for (std::size_t l = 0; l < holds.size(); ++l)
        if (const auto own = state.getChildWithProperty(kParamId, juce::String(layeredId(kKbHoldParameter, kSynthLayers[l])));
            own.isValid()) {
            holds[l] = float(own.getProperty(kParamValue)) > 0.5f;
            state.removeChild(own, nullptr);
        }
    // none: replaceState opens both on their defaults, off
    if (std::find(holds.begin(), holds.end(), true) == holds.end()) return;
    setParam(state, kKbHoldParameter, 1.0f);
    for (std::size_t l = 0; l < holds.size(); ++l)
        setParam(state, layeredId("synth.kb.exclude", kSynthLayers[l]), holds[l] ? 0.0f : 1.0f);
}

// A state from before the effects' GROUP was saved (SYNTH's: version 4, PIANO's: 7) sounded with it on, the
// default then, and holds none, or (one opened and saved since) its id without a value.
static void groupEffects(juce::ValueTree& state) {
    for (const auto& s : nordvst::panel::kLayerSections)
        if (!state.getChildWithProperty(kParamId, s.fxGroup).hasProperty(kParamValue)) setParam(state, s.fxGroup, 1.0f);
}

// A saved state or program, its pianos, KB HOLD and GROUP as this version keeps them; invalid for bytes
// that hold none.
static juce::ValueTree readState(const void* data, std::size_t size) {
    auto state = juce::ValueTree::readFromData(data, size);
    if (!state.isValid()) return state;
    splitPiano(state);
    joinKbHold(state);
    groupEffects(state);
    return state;
}

void NordVstProcessor::setStateInformation(const void* data, int size) {
    auto state = readState(data, std::size_t(size));
    if (!state.isValid()) return;
    // a MORPH ASSIGN key lit is a gesture under way, not a setting: a project opens with none
    for (const auto& key : nordvst::rack::kMorphKeys) setParam(state, key.param, 0.0f);
    // the project's settings (getStateInformation); a project from before them opens on the defaults
    const auto project = state.getChildWithName(kProjectTag);
    nordvst::settings::Project p;
    for (int l = 0; l < nordvst::settings::kLayers; ++l) {
        p.channel[std::size_t(l)] = project.getProperty(channelKey(l), 0);
        p.apart[std::size_t(l)] = project.getProperty(apartKey(l), false);
    }
    setProjectSettings(p);
    state.removeChild(project, nullptr);
    openState(state);
}

void NordVstProcessor::openState(juce::ValueTree state) {
    if (!state.isValid()) return;
    // a place and a category are a stored file's (saveProgram), never the session's: those a .nordprog brings stay out
    state.removeProperty(kBankProperty, nullptr);
    state.removeProperty(kSlotProperty, nullptr);
    state.removeProperty(kCategoryProperty, nullptr);
    // the Morphs live in morph_, not in the tree; every entry is written, so a control the state names
    // none for has none, as all of them in a state from before patch-nav ticket 25
    const auto morphs = state.getChildWithName(kMorphsChild);
    state.removeChild(morphs, nullptr);
    loading_ = true;   // the state's blocks and Morphs as stored: no GROUP or GLOBAL sharing
    for (const auto& entry : morph_) {
        const auto morph = morphs.getChildWithProperty(kMorphId, entry.first);
        for (int s = 0; s < nordvst::panel::kMorphSourceCount; ++s)
            setMorphDepth(nordvst::panel::MorphSource(s), entry.first, float(morph.getProperty(kMorphDepths[s], 0.0f)));
    }
    if (state.hasType(state_.state.getType())) state_.replaceState(state);
    masterLoaded_ = true;
    importNote_.clear();
    programName_ = state.getProperty("program").toString();
    forgetPresets();

    // A state from before ticket 19 holds SYNTH's controls under ids that are gone, and layer A's
    // ON, LEVEL and the other layers' faders as nothing read them: SYNTH opens on its defaults, its
    // layers' parameters and SYNTH FOCUS (no migration, the user's decision 2 of 2026-12-03). One
    // from before ticket 21 holds SYNTH's effects under ids that are gone: they open on their
    // defaults, with the GLOBAL flags and the FX layer focus. One from before KB ZONE holds
    // its zones as OFF, LO, MID, HI under ids that now hold the firmware's codes: they open on the
    // whole keyboard, code 5. One from before ticket 23 holds no GLOBAL flag for MOD 1, MOD 2 or
    // AMP: they open off, not as the instance had them. One from before version 9 holds SUSTPED off,
    // where nothing read it: it opens on, the pedal acting as it did, and PSTICK on its defaults.
    // One from before version 10 may hold TRANSP on, which moved nothing: it opens off.
    const int version = state.getProperty("stateVersion", 0);
    for (auto* p : getParameters()) {
        const auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(p);
        if (withId == nullptr) continue;
        const auto& id = withId->paramID;
        bool layered = id == nordvst::panel::kSynthFocusParameter;
        for (const auto& s : synthParams_) layered = layered || id.startsWith(s.prefix);
        const auto fx = sharedIndex_.find(id);
        bool shared = (fx != sharedIndex_.end() && groupOf(fx->second.first, fx->second.second) == 1)   // SYNTH's effects
                      || id == nordvst::panel::kSynthFxFocusParameter;
        shared = shared || globalUnit(id) >= 0;
        const bool zone = id.endsWith(".zone");   // piano.<layer>.zone, synth.<layer>.zone
        const bool newGlobal = id == "fx.global.mod1" || id == "fx.global.mod2" || id == "fx.global.amp";
        const bool pedal = id.contains(".pedal.");   // SUSTPED, PSTICK, its range
        if ((version < 3 && layered) || (version < 4 && shared) || (version < 5 && zone) || (version < 6 && newGlobal)
            || (version < 9 && pedal) || (version < 10 && id == "transp.on"))
            p->setValueNotifyingHost(p->getDefaultValue());
    }
    readGroups();
    takeLate();   // the host's last changes were to the settings this replaces
    loading_ = false;

    // Each layer's sample by name, unless the layer holds it already; a layer the state names none
    // for holds none. A state from before ticket 19 names none: its layers keep what they hold.
    for (int l = 0; l < kSynthLayers; ++l) {
        const auto key = juce::String("sample.") + nordvst::panel::kSynthLayers[l];
        if (!state.hasProperty(key)) continue;
        if (const auto f = named(availableSamples(), state.getProperty(key)); f.existsAsFile()) {
            if (f.getFileNameWithoutExtension() != loadedName(l)) loadSample(f, l);
            continue;
        }
        setLayerInstrument(l, nullptr, {});
    }
    // A state saved with the hosted piano of ticket 10 carries a child for it;
    // nothing reads it any more, so such a project opens with no piano.
    // the split points; a state from before KB ZONE has none, and takes the firmware's defaults
    split_.store(state.hasProperty("split") ? std::uint32_t(int(state.getProperty("split")))
                                            : nordvst::zones::pack({}));
    for (int l = 0; l < kSynthLayers; ++l)   // a state from before it was kept: the first
        keptPattern_[std::size_t(l)] = std::clamp(int(state.getProperty(juce::String("pattern.") + nordvst::panel::kSynthLayers[l], 1)),
                                                  1, nordvst::synth::kArpPatterns - 1);
    for (int l = 0; l < kPianoLayers; ++l) {
        const auto piano = state.getProperty(juce::String("piano.") + nordvst::panel::kPianoLayers[l]).toString();
        if (piano.isEmpty())
            clearPiano(l);
        else if (piano != pianoName(l))
            if (const auto f = named(availablePianos(), piano); f.existsAsFile()) loadPiano(f, l);
    }
    // the program the project was saved on, gone since: the MENU screen says so (patch-nav ticket
    // 03); last, as a sample loaded above clears the note
    if (const auto file = programFile(); file != juce::File() && !file.existsAsFile())
        importNote_ = file.getFileNameWithoutExtension() + ": file not found";
    edits_.any = bool(state.getProperty("edited", false));
}

// The tree saveProgram wrote in `file`; invalid for one that cannot be read.
static juce::ValueTree storedTree(const juce::File& file) {
    juce::MemoryBlock block;
    return file.loadFileAsData(block) ? juce::ValueTree::readFromData(block.getData(), block.getSize()) : juce::ValueTree();
}

std::vector<std::uint8_t> NordVstProcessor::fileHead(const juce::File& file) {
    std::vector<std::uint8_t> bytes(4096, 0);
    juce::FileInputStream in(file);
    bytes.resize(in.openedOk() ? std::size_t(juce::jmax(0, in.read(bytes.data(), int(bytes.size())))) : 0);
    return bytes;
}

namespace {

std::filesystem::path pathOf(const juce::File& f) { return f.getFullPathName().toWideCharPointer(); }

// What a patch says of itself: its place, and its category (empty: none).
struct PatchHead {
    std::optional<nordvst::ns4::Slot> slot;
    juce::String category;
    bool read = false;   // the file could be
};

PatchHead readPatchHead(const juce::File& file) {
    const auto text = [](std::string_view s) { return juce::String::fromUTF8(s.data(), int(s.size())); };
    if (!file.hasFileExtension("nordprog")) {
        const auto bytes = NordVstProcessor::fileHead(file);
        return {nordvst::ns4::readSlot(bytes), text(nordvst::category::patchCategory(bytes)), !bytes.empty()};
    }
    // in the tree saveProgram wrote
    using P = NordVstProcessor;
    const auto state = storedTree(file);
    PatchHead h{.read = state.isValid()};
    if (state.hasProperty(P::kBankProperty) && state.hasProperty(P::kSlotProperty))
        h.slot = nordvst::ns4::Slot{nordvst::ns4::PatchKind::program, int(state[P::kBankProperty]), int(state[P::kSlotProperty])};
    if (state.hasProperty(P::kCategoryProperty)) h.category = text(nordvst::category::programCategory(int(state[P::kCategoryProperty])));
    return h;
}

// The heads read so far, by path, each with the size and time its file had. Any thread.
class PatchHeads {
public:
    std::optional<nordvst::ns4::Slot> slot(const std::filesystem::directory_entry& e) {
        std::error_code ec;
        // from the folder's listing, so a file already read is not opened again
        const Stamp stamp{e.file_size(ec), e.last_write_time(ec)};
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            if (const auto it = read_.find(e.path().native()); it != read_.end() && it->second.first == stamp) return it->second.second.slot;
        }
        auto head = readPatchHead(juce::File(e.path().wstring().c_str()));   // unlocked: a slow disk holds no other instance
        const std::lock_guard<std::mutex> lock(mutex_);
        if (!head.read) {   // held by another program: tried again at the next scan
            read_.erase(e.path().native());
            return {};
        }
        return (read_[e.path().native()] = {stamp, std::move(head)}).second.slot;
    }
    juce::String category(const std::filesystem::path& p) {
        const std::lock_guard<std::mutex> lock(mutex_);
        const auto it = read_.find(p.native());
        return it != read_.end() ? it->second.second.category : juce::String();
    }

private:
    using Stamp = std::pair<std::uintmax_t, std::filesystem::file_time_type>;
    std::mutex mutex_;
    std::unordered_map<std::filesystem::path::string_type, std::pair<Stamp, PatchHead>> read_;
};

PatchHeads& patchHeads() {
    static PatchHeads heads;
    return heads;
}

}  // namespace

std::vector<nordvst::ns4::Source> NordVstProcessor::scanPatches(const juce::File& folder, const std::function<bool()>& stop) {
    return nordvst::ns4::scanLibrary(pathOf(contentDirectory()), pathOf(folder), [&stop](const std::filesystem::directory_entry& e) {
        return stop && stop() ? std::nullopt : patchHeads().slot(e);
    });
}

juce::String NordVstProcessor::patchCategory(const juce::File& file) { return readPatchHead(file).category; }

juce::String NordVstProcessor::scannedCategory(const juce::File& file) { return patchHeads().category(pathOf(file)); }

std::optional<int> NordVstProcessor::categoryOf(const juce::File& file) {
    const auto state = storedTree(file);
    return state.hasProperty(kCategoryProperty) ? std::optional(int(state[kCategoryProperty])) : std::nullopt;
}

bool NordVstProcessor::saveProgram(const juce::File& file, std::optional<nordvst::ns4::Place> at, std::optional<int> category) {
    // The same tree the host is handed, in a file. A program that saved a
    // *different* shape from the session state would be two state formats to
    // keep in step, and the second one would rot. Its place and
    // its category are the additions, the instance's settings what it leaves out.
    auto state = stateTree();
    for (const auto& id : instanceParameters()) state.removeChild(state.getChildWithProperty(kParamId, id), nullptr);
    if (at) {
        state.setProperty(kBankProperty, at->bank, nullptr);
        state.setProperty(kSlotProperty, at->slot, nullptr);
    }
    if (category) state.setProperty(kCategoryProperty, *category, nullptr);
    juce::MemoryBlock block;
    juce::MemoryOutputStream stream(block, false);
    state.writeToStream(stream);
    stream.flush();
    if (!file.getParentDirectory().createDirectory()) return false;
    return file.replaceWithData(block.getData(), block.getSize());
}

bool NordVstProcessor::loadProgram(const juce::File& file) {
    bool opened = false;
    if (file.hasFileExtension("ns4p")) {
        opened = importStageProgram(file);
    } else if (file.hasFileExtension("nw2p")) {
        opened = importWave2Program(file);
    } else if (juce::MemoryBlock block; file.existsAsFile() && file.loadFileAsData(block)) {
        auto state = readState(block.getData(), block.getSize());
        if (state.isValid())   // the instance's settings as they are: one the state lacks would take its default
            for (const auto& id : instanceParameters()) setParam(state, id.toStdString(), state_.getRawParameterValue(id)->load());
        openState(state);
        importNote_.clear();   // the state's own program is not the one opened here
        opened = true;
    }
    // after the state, which names the program it was saved from; a refused file too, so the
    // browser steps on past it
    programName_ = programKey(file);
    if (opened) edits_.any = false;
    return opened;
}

juce::String NordVstProcessor::programKey(const juce::File& file) {
    if (!file.isAChildOf(contentDirectory())) return file.getFullPathName();
    return file.getRelativePathFrom(contentDirectory()).replaceCharacter('\\', '/');
}

juce::File NordVstProcessor::programFile() const {
    if (programName_.isEmpty()) return {};
#if JUCE_WINDOWS
    // a name from a project file: a local drive's path (C:\...) or one under the content, never one
    // from a root or another machine (\\host\share, //host, /\host), so opening a project reaches no
    // other machine
    const auto n = programName_.replaceCharacter('/', '\\');
    if (n.startsWith("\\")) return {};
    if (n.length() >= 3 && juce::CharacterFunctions::isLetter(n[0]) && n[1] == ':' && n[2] == '\\')
        return juce::File(programName_);
#else
    if (juce::File::isAbsolutePath(programName_)) return juce::File(programName_);
#endif
    return contentDirectory().getChildFile(programName_);
}

static bool isPresetFile(const juce::File& file) { return file.hasFileExtension("ns4n;ns4y"); }

// The library's file whose stem `hash` names; none for a sound it lacks.
static juce::File byHash(const juce::Array<juce::File>& files, std::uint32_t hash) {
    for (const auto& f : files)
        if (nordvst::ns4::soundHash(f.getFileNameWithoutExtension().toStdString()) == hash) return f;
    return {};
}

std::optional<nordvst::ns4::Program> NordVstProcessor::readStage(const juce::File& file, bool preset) {
    juce::MemoryBlock raw;
    if (!file.loadFileAsData(raw)) {
        importNote_ = file.getFileNameWithoutExtension() + ": unreadable";
        return {};
    }
    auto read = nordvst::ns4::read({static_cast<const std::uint8_t*>(raw.getData()), raw.getSize()});
    if (read.program && (read.program->kind != nordvst::ns4::PatchKind::program) != preset)
        read = {std::nullopt, preset ? "not a section preset" : "not a Stage 4 program"};
    if (!read.program) importNote_ = file.getFileNameWithoutExtension() + ": " + juce::String(read.error);
    return std::move(read.program);
}

bool NordVstProcessor::loadSampleByHash(std::uint32_t hash, int layer) {
    const auto f = byHash(availableSamples(), hash);
    return f != juce::File() && (f.getFileNameWithoutExtension() == loadedName(layer) || loadSample(f, layer));
}

bool NordVstProcessor::loadPianoByHash(std::uint32_t hash, int layer) {
    const auto f = byHash(availablePianos(), hash);
    return f != juce::File() && (f.getFileNameWithoutExtension() == pianoName(layer) || loadPiano(f, layer));
}

void NordVstProcessor::writeImported(std::initializer_list<const nordvst::panel::Imported*> imports) {
    loading_ = true;
    for (const auto* imported : imports)
        for (const auto& v : imported->values) {
            auto* p = state_.getParameter(juce::String(v.id));
            jassert(p != nullptr);
            if (p != nullptr) p->setValueNotifyingHost(p->convertTo0to1(v.value));
        }
    readGroups();
    takeLate();   // the host's last changes were to the settings these replace
    // the Morphs, on entries the constructor made, so no key is added here: the audio thread reads
    // the map unlocked (that the depths themselves are plain floats predates this)
    for (const auto* imported : imports)
        for (const auto& m : imported->morphs) setMorphDepth(m.source, juce::String(m.id), m.depth);
    loading_ = false;
}

// The layer `preset` goes to: its section's focused one.
static int targetOf(const nordvst::ns4::Program& preset, int piano, int synth) {
    return preset.kind == nordvst::ns4::PatchKind::pianoPreset ? piano : synth;
}

bool NordVstProcessor::importStagePreset(const juce::File& file, int layer) { return importStagePreset(file, at(layer)); }

bool NordVstProcessor::importStagePreset(const juce::File& file, Focused at) {
    const auto read = readStage(file, true);
    if (!read) return false;
    const auto imported = nordvst::panel::importPreset(
        *read, targetOf(*read, at.piano, at.synth), [this](std::uint32_t hash, int l) { return loadSampleByHash(hash, l); },
        [this](std::uint32_t hash, int l) { return loadPianoByHash(hash, l); });
    if (!imported.refused.empty()) {
        importNote_ = file.getFileNameWithoutExtension() + ": " + juce::String(imported.refused);
        return false;
    }
    writeImported({&imported});
    if (read->kind != nordvst::ns4::PatchKind::pianoPreset) keptPattern_[std::size_t(at.synth)] = 1;   // as a program's
    (read->kind == nordvst::ns4::PatchKind::pianoPreset ? pianoPreset_[std::size_t(at.piano)] : synthPreset_[std::size_t(at.synth)]) = file;
    juce::StringArray lines;
    for (const auto& n : imported.notes) lines.add(juce::String(n));
    importNote_ = lines.joinIntoString("\n");
    return true;
}

void NordVstProcessor::forgetPresets() {
    synthPreset_.fill({});
    pianoPreset_.fill({});
}

bool NordVstProcessor::importStageProgram(const juce::File& file) {
    const auto read = readStage(file, false);
    if (!read) return false;
    forgetPresets();
    // SAMPLES: the library's file whose stem a layer's hash names, loaded in that layer (unless it
    // is already)
    const auto imported = nordvst::panel::importSynthLayers(
        *read, [this](std::uint32_t hash, int layer) { return loadSampleByHash(hash, layer); });
    // PIANO: the library's .npno likewise; one it lacks leaves its layer with none, silent
    const auto piano = nordvst::panel::importPianoLayers(*read, [this](std::uint32_t hash, int layer) {
        const bool loaded = loadPianoByHash(hash, layer);
        if (!loaded) clearPiano(layer);
        return loaded;
    });
    const auto keyboard = nordvst::panel::importKeyboard(*read);
    setSplit(keyboard.split);
    for (auto& pattern : keptPattern_) pattern = 1;   // a program's own pattern is not imported (StageImport.h)
    writeImported({&imported, &piano, &keyboard});
    juce::StringArray lines;
    for (const auto& n : piano.notes) lines.add(juce::String(n));
    for (const auto& n : imported.notes) lines.add(juce::String(n));
    for (const auto& n : keyboard.notes) lines.add(juce::String(n));
    importNote_ = lines.joinIntoString("\n");
    return true;
}

bool NordVstProcessor::importWave2Program(const juce::File& file) {
    juce::MemoryBlock raw;
    const std::span<const std::uint8_t> bytes = file.loadFileAsData(raw)
        ? std::span(static_cast<const std::uint8_t*>(raw.getData()), raw.getSize()) : std::span<const std::uint8_t>();
    const auto read = nordvst::nw2::read(bytes);
    if (!read) {
        importNote_ = file.getFileNameWithoutExtension() + ": "
                      + (bytes.empty() ? juce::String("unreadable") : juce::String(nordvst::nw2::validate(bytes)));
        return false;
    }
    forgetPresets();
    const auto imported = nordvst::panel::importWave2(*read, [this](std::uint32_t hash, int layer) { return loadSampleByHash(hash, layer); });
    for (auto& pattern : keptPattern_) pattern = 1;   // as importStageProgram
    writeImported({&imported});
    juce::StringArray lines;
    for (const auto& n : imported.notes) lines.add(juce::String(n));
    importNote_ = lines.joinIntoString("\n");
    return true;
}

juce::Array<juce::File> NordVstProcessor::availableSamples() {
    return contentFiles("Samples", "samples", "*.nsmp*");
}

juce::File NordVstProcessor::contentFolder() { return contentDirectory(); }

juce::Array<juce::File> NordVstProcessor::availablePianos() {
    return contentFiles("Pianos", "piano", "*.npno");
}

bool NordVstProcessor::loadPiano(const juce::File& file, int layer) {
    if (layer < 0) layer = focusedPiano();
    const auto name = file.getFileNameWithoutExtension();
    auto loaded = takeDecoded(decodedPianos_, file);
    if (!loaded) {
        std::lock_guard<std::mutex> lock(decoded_);
        if (recentPianoName_ == name) loaded = std::move(recentPiano_);
    }
    // Opened here, it is decoded whole before it plays, as every load was before post-v1 ticket 01;
    // one openLater decoded ahead plays at once, its strokes coming in as they decode.
    if (!loaded) {
        loaded = openPiano(file);
        if (!loaded) return false;
        loaded->waitLoaded();
    }

    const auto& sound = loaded->instrument();
    const PianoOffers offers{nordvst::npno::timbreCount(sound.soundClass, sound.five), sound.softRelease};
    swapSound([&] {
        auto& p = pianos_[std::size_t(layer)];
        std::swap(p.piano, loaded);
        p.player.setInstrument(&p.piano->instrument(), p.piano.get());
        p.keys.clear();   // its voices stopped
    });
    juce::String oldName;
    {
        std::lock_guard<std::mutex> names(names_);
        oldName = std::exchange(pianoName_[std::size_t(layer)], name);
        pianoOffers_[std::size_t(layer)] = offers;
    }
    pianoPreset_[std::size_t(layer)] = juce::File();
    // `loaded` now holds the old piano, its heads, loops and streamer: kept as
    // the recent one, so going back to it (A, B, A) is a swap and not a decode.
    // The recent one it displaces is freed here, on this thread.
    // A reload of the same name is not kept: the file is read again each time.
    std::unique_ptr<nordvst::npno::StreamedPiano> displaced;
    if (loaded && oldName != name) {
        std::lock_guard<std::mutex> lock(decoded_);
        displaced = std::exchange(recentPiano_, std::move(loaded));
        recentPianoName_ = oldName;
    }
    return true;
}

void NordVstProcessor::clearPiano(int layer) {
    std::unique_ptr<nordvst::npno::StreamedPiano> old;   // freed here, on this thread
    swapSound([&] {
        auto& p = pianos_[std::size_t(layer)];
        p.player.setInstrument(nullptr);
        std::swap(p.piano, old);
    });
    std::lock_guard<std::mutex> names(names_);
    pianoName_[std::size_t(layer)] = {};
    pianoOffers_[std::size_t(layer)] = {};
}

juce::String NordVstProcessor::pianoName(int layer) const {
    if (layer < 0) layer = focusedPiano();
    std::lock_guard<std::mutex> guard(names_);
    return pianoName_[std::size_t(layer)];
}

NordVstProcessor::PianoOffers NordVstProcessor::pianoOffers() const {
    std::lock_guard<std::mutex> guard(names_);
    return pianoOffers_[std::size_t(focusedPiano())];
}

bool NordVstProcessor::loadSample(const juce::File& file, int layer) {
    if (layer < 0) layer = focusedLayer();
    auto loaded = takeDecoded(decodedSamples_, file);
    if (!loaded) loaded = decodeSample(file);
    if (!loaded) return false;

    setLayerInstrument(layer, std::move(loaded), file.getFileNameWithoutExtension());
    importNote_.clear();   // another sound: an opened Stage program's note no longer describes it
    forgetPreset(layer);
    return true;
}

void NordVstProcessor::openLater(const juce::File& file, std::function<void(bool)> done, int layer, bool keepEdits) {
    loader_.request([this, file, at = at(layer)] { decodeAhead(file, at); },
                    [this, file, at = at(layer), done = std::move(done), keepEdits] {
                        const bool sample = isSampleFile(file), piano = file.hasFileExtension("npno");
                        const auto& synth = synthParams_[std::size_t(at.synth)];
                        // the sample the layer plays already: chosen again it sets nothing, as on the Stage 4 (run)
                        const bool same = sample && synth.mode->load() < 0.5f && loadedName(at.synth) == file.getFileNameWithoutExtension();
                        const bool opened = sample               ? loadSample(file, at.synth)
                                            : piano              ? loadPiano(file, at.piano)
                                            : isPresetFile(file) ? importStagePreset(file, at)
                                                                 : loadProgram(file);
                        // heard at once; a preset lights its layer itself
                        const auto set = [this](const juce::String& id, float value) { state_.getParameter(id)->setValueNotifyingHost(value); };
                        if (opened && sample) {
                            set(synth.prefix + "mode", 0.0f);   // SAMPLES
                            set(synth.prefix + "on", 1.0f);
                            set(nordvst::panel::kSynthSectionParameter, 1.0f);
                            if (const auto& own = instrument_[std::size_t(at.synth)]->own; own && !same && !keepEdits) {
                                const auto settings = nordvst::panel::sampleSettings(at.synth, *own);
                                writeImported({&settings});
                            }
                        }
                        if (opened && piano) {
                            set(juce::String("piano.") + nordvst::panel::kPianoLayers[at.piano] + ".on", 1.0f);
                            set(nordvst::panel::kPianoSectionParameter, 1.0f);
                        }
                        if (opened && !same && (sample || piano || isPresetFile(file))) edits_.any = true;
                        if (done) done(opened);
                    });
}

void NordVstProcessor::decodeAhead(const juce::File& file, Focused at) {
    // what an overtaken request decoded and no load took: freed here, on the worker, but for the
    // recent piano it had taken (below)
    {
        std::map<juce::String, std::unique_ptr<nordvst::nsmp::Instrument>> samples;
        std::multimap<juce::String, std::unique_ptr<nordvst::npno::StreamedPiano>> pianos;
        {
            std::lock_guard<std::mutex> lock(decoded_);
            samples.swap(decodedSamples_);
            pianos.swap(decodedPianos_);
            if (!recentPiano_)
                for (auto& [path, p] : pianos)
                    if (juce::File(path).getFileNameWithoutExtension() == recentPianoName_) {
                        recentPiano_ = std::move(p);
                        break;
                    }
        }
    }
    // The loads that follow decode again what is not here, so each skip below mirrors a load that
    // does not happen: a program, Stage or saved, loads a layer's sample or piano only when the
    // layer does not hold it already; the panel's own loads always load. The recent piano goes with
    // the decoded ones: a program's first layer would put its own old piano in the recent one's place
    // before the second asked for it.
    // A newer request makes the rest of this one wasted work: each sound asks first. A piano is
    // only opened here: its strokes decode on its own threads, after the load has swapped it in.
    const auto sample = [this](const juce::File& f, int skipIfIn) {
        if (loader_.overtaken()) return;
        if (!f.existsAsFile() || (skipIfIn >= 0 && f.getFileNameWithoutExtension() == loadedName(skipIfIn))) return;
        if (auto decoded = decodeSample(f)) {
            std::lock_guard<std::mutex> lock(decoded_);
            decodedSamples_[f.getFullPathName()] = std::move(decoded);
        }
    };
    const auto piano = [this](const juce::File& f, int skipIfIn) {
        if (loader_.overtaken()) return;
        if (!f.existsAsFile() || (skipIfIn >= 0 && f.getFileNameWithoutExtension() == pianoName(skipIfIn))) return;
        {
            std::lock_guard<std::mutex> lock(decoded_);
            if (recentPiano_ && recentPianoName_ == f.getFileNameWithoutExtension()) {
                decodedPianos_.emplace(f.getFullPathName(), std::move(recentPiano_));
                return;
            }
        }
        if (auto opened = openPiano(f)) {
            std::lock_guard<std::mutex> lock(decoded_);
            decodedPianos_.emplace(f.getFullPathName(), std::move(opened));
        }
    };

    if (isSampleFile(file)) return sample(file, -1);
    if (file.hasFileExtension("npno")) return piano(file, -1);
    juce::MemoryBlock raw;
    if (!file.loadFileAsData(raw)) return;
    if (file.hasFileExtension("ns4p") || isPresetFile(file)) {   // as importStageProgram, importStagePreset
        const auto read = nordvst::ns4::read({static_cast<const std::uint8_t*>(raw.getData()), raw.getSize()});
        if (!read.program) return;
        std::optional<juce::Array<juce::File>> samples, pianos;   // listed once, if a layer names one
        const auto aheadSample = [&](std::uint32_t hash, int l) {
            if (!samples) samples = availableSamples();
            sample(byHash(*samples, hash), l);
            return true;
        };
        const auto aheadPiano = [&](std::uint32_t hash, int l) {
            if (!pianos) pianos = availablePianos();
            piano(byHash(*pianos, hash), l);
            return true;
        };
        if (read.program->kind != nordvst::ns4::PatchKind::program) {
            nordvst::panel::importPreset(*read.program, targetOf(*read.program, at.piano, at.synth), aheadSample, aheadPiano);
        } else {
            nordvst::panel::importSynthLayers(*read.program, aheadSample);
            nordvst::panel::importPianoLayers(*read.program, aheadPiano);
        }
        return;
    }
    if (file.hasFileExtension("nw2p")) {   // as importWave2Program
        if (const auto read = nordvst::nw2::read({static_cast<const std::uint8_t*>(raw.getData()), raw.getSize()})) {
            std::optional<juce::Array<juce::File>> samples;
            nordvst::panel::importWave2(*read, [&](std::uint32_t hash, int l) {
                if (!samples) samples = availableSamples();
                sample(byHash(*samples, hash), l);
                return true;
            });
        }
        return;
    }
    // a saved program, as setStateInformation
    const auto state = readState(raw.getData(), raw.getSize());
    if (!state.isValid()) return;
    for (int l = 0; l < kSynthLayers; ++l) {
        const auto key = juce::String("sample.") + nordvst::panel::kSynthLayers[l];
        if (state.hasProperty(key)) sample(named(availableSamples(), state.getProperty(key)), l);
    }
    const auto pianos = availablePianos();
    for (int l = 0; l < kPianoLayers; ++l)
        piano(named(pianos, state.getProperty(juce::String("piano.") + nordvst::panel::kPianoLayers[l])), l);
}

void NordVstProcessor::setLayerInstrument(int layer, std::unique_ptr<nordvst::nsmp::Instrument> instrument,
                                          const juce::String& name) {
    swapSound([&] {
        std::swap(instrument_[std::size_t(layer)], instrument);
        synth_[layer].setInstrument(instrument_[std::size_t(layer)].get());
    });
    std::lock_guard<std::mutex> names(names_);
    loadedName_[std::size_t(layer)] = name;
    // `instrument` holds the old one: freed here, on this thread
}

void NordVstProcessor::swapSound(const std::function<void()>& swap) {
    std::lock_guard<std::mutex> one(swaps_);
    Swap s{swap};
    swapping_ = &s;
    const auto playing = [&] {
        const auto last = lastBlockMs_.load();   // before the clock: a block may start between the two
        return juce::Time::getMillisecondCounter() - last < silentMs_;
    };
    for (; !s.made; juce::Thread::sleep(1)) {
        if (playing()) continue;
        // try_lock: held, a long block is under way, and to wait for its end would drop the next
        std::unique_lock<std::mutex> guard(swap_, std::try_to_lock);
        if (!guard.owns_lock()) continue;
        if (swapping_.exchange(nullptr) != nullptr) swap();
        return;   // made, here or by a block: the blocks take it under swap_ too
    }
}

juce::String NordVstProcessor::loadedName(int layer) const {
    if (layer < 0) layer = focusedLayer();
    std::lock_guard<std::mutex> guard(names_);
    return loadedName_[std::size_t(layer)];
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new NordVstProcessor();
}
