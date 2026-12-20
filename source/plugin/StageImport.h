// A Nord Stage 4 program's SYNTH layers as the panel's parameters (analog-port tickets 15, 19).
//
// Framework-free, like PanelBridge.h: it takes a converted program (source/ns4/program.h) and
// gives the panel values its layers set, the Morph depths, and what the panel cannot play. The
// processor writes them into its tree (PluginProcessor.cpp importStageProgram).
//
// Which layers: those SYNTH scene I enables, each layer's ON lit, with SYNTH ON as stored; every
// layer's settings are imported, a layer off included, as the program holds them, but its sample (a
// layer off keeps the one it holds). With no layer lit, layer A is, as the firmware does (ticket 19's
// decision 4; nd-matrix-1 engine-routing.md, section 7). What an import leaves out, it names, for the layers it plays:
// the arpeggiator's GATE mode and stored pattern, an OCTAVE SHIFT past +-2; scene II is not read. A wave
// the panel cannot play, or a sample the library lacks, loads its layer silent (its LEVEL 0) and
// named: no stand-in (decision 2).
//
// Each layer's effects (ticket 21) are its own block, synthAFx .. synthCFx, as stored, even under
// GROUP (Tines Layer and Broken Chip store differing blocks; the user's decision 3), with their
// Morphs; GROUP, the GLOBAL flags and the FX layer focus besides, and SYNTH FOCUS and FX FOCUS. What
// they leave out is named: TO ROTARY.
//
// PIANO's layers A and B (two-pianos ticket 03) by the same rules: importPianoLayers.
//
// A section preset (patch-nav ticket 06; docs/references.md, "Section presets") sets one layer, as the
// Stage's load onto a single layer: importPreset.
//
// Values: a firmware value to the panel's: a knob's 0..127 byte as byte / 127 (the processor reads
// it back as lround(127 x)), a list as its index, a toggle 0 / 1. Orders that differ: VIBRATO's
// (firmware Off, On, Delay, Wheel, After Touch, Pedal; the panel's OFF, ON, WHEEL, DLY, PEDAL, A.T.:
// kVibModeToPanel); the oscillator's bank and (category, wave) to TYPE / CAT / WAVE by the
// firmware's indices (waves.h firmwareCat / firmwareWave, wave_bank.h, fm.h), never by panel
// position. Every other list is in the firmware's order already (filter.h, lfo.h, arp.h, the
// voice lists).

#pragma once

#include "../ns4/program.h"
#include "../synth/analog_section.h"
#include "../synth/oscillator.h"
#include "PanelBridge.h"
#include "PanelGesture.h"

#include <algorithm>
#include <bit>
#include <cstdint>
#include <functional>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace nordvst::panel {

struct ImportedValue {
    std::string id;   // a panel parameter
    float value;      // a level 0..1, a toggle 0 / 1, a list's index
};

struct ImportedMorph {
    std::string id;
    MorphSource source;
    float depth;   // -1..1, the control's travel
};

struct Imported {
    std::vector<ImportedValue> values;
    std::vector<ImportedMorph> morphs;     // every morph of the imported controls, 0 for none
    std::vector<std::string> notes;        // what the panel leaves out, for the display
    std::string refused;                   // a section preset's: why it is not to be written; else empty
};

// The Morphs an import sets, every one each time (0 for none): a firmware field's three deltas,
// the panel control, and the deltas' full scale (the knob's 0..127; OSC ENV AMT's -60..60 steps over
// 120). kMorphs are a layer's (synthA's, moved to the layer; `id` the part, panel::layeredId the
// layer's parameter), kFxMorphs a layer's effects' (PIANO's too), kLevelMorphs each SYNTH layer's
// LEVEL and kPianoLevelMorphs each PIANO layer's.
// A processor can hold every control's entry from its start, and write depths in place.
struct Morphed {
    ns4::Field wheel, aftertouch, pedal;
    const char* id;
    float scale;
};
consteval Morphed morphed(std::string_view key, const char* id, float scale) {
    const auto of = [&](std::string_view source) {
        for (const ns4::Field& f : ns4::kFields)
            if (std::string_view(f.key).starts_with(key) && std::string_view(f.key).substr(key.size()) == source) return f;
        throw "no such morph";
    };
    return {of(".morphWheel"), of(".morphAfterTouch"), of(".morphCtrlPedal"), id, scale};
}
inline constexpr Morphed kMorphs[] = {
    morphed("synthASound.oscCtrl", "synth.osc.ctrl", 127.0f),
    morphed("synthASound.oscEnvAmt", "synth.osc.env.amt", 2.0f * synth::osc_env_words::kFullSteps),
    morphed("synthASound.lfoRateClkDiv", "synth.lfo.rate", 127.0f),
    morphed("synthASound.lfoAmt", "synth.lfo.amount", 127.0f),
    morphed("synthASound.fltFreq", "synth.filter.freq", 127.0f),
    morphed("synthASound.fltRes", "synth.filter.res", 127.0f),
    morphed("synthASound.fltEnvAmt", "synth.filter.env", 127.0f),
    morphed("synthA.arpRateClkDiv", "synth.arp.rate", 127.0f),
    morphed("synthA.arpRange", "synth.arp.range", 127.0f),
};
// A layer's effects' (ticket 21; PIANO's, ticket 23), synthAFx's moved to the layer's block, `id` the
// unit's part: DELAY's TEMPO over its 14 bits
inline constexpr Morphed kFxMorphs[] = {
    morphed("synthAFx.fx1RateClkDiv", "mod1.rate", 127.0f),
    morphed("synthAFx.fx1Amt", "mod1.amount", 127.0f),
    morphed("synthAFx.fx2Rate", "mod2.rate", 127.0f),
    morphed("synthAFx.fx2Amt", "mod2.amount", 127.0f),
    morphed("synthAFx.ampMidFreq", "amp.freq", 127.0f),
    morphed("synthAFx.ampDrive", "amp.drive", 127.0f),
    morphed("synthAFx.dlyRateClkDiv", "delay.tempo", 16383.0f),
    morphed("synthAFx.dlyMix", "delay.mix", 127.0f),
    morphed("synthAFx.dlyFbkAmt", "delay.feedback", 127.0f),
    morphed("synthAFx.rvbAmt", "reverb.mix", 127.0f),
};
inline constexpr Morphed kLevelMorphs[3] = {
    morphed("synth.layerLevelSynA", "synth.a.level", 127.0f),
    morphed("synth.layerLevelSynB", "synth.b.level", 127.0f),
    morphed("synth.layerLevelSynC", "synth.c.level", 127.0f),
};
inline constexpr Morphed kPianoLevelMorphs[2] = {
    morphed("piano.layerLevelPnoA", "piano.a.level", 127.0f),
    morphed("piano.layerLevelPnoB", "piano.b.level", 127.0f),
};

// VIBRATO's firmware mode (kVibMode 0..5: Off, On, Delay, Wheel, After Touch, Pedal) as the panel's.
inline constexpr int kVibModeToPanel[6] = {synth::AnalogSection::kVibOff, synth::AnalogSection::kVibOn,
                                           synth::AnalogSection::kVibDly, synth::AnalogSection::kVibWheel,
                                           synth::AnalogSection::kVibAt,  synth::AnalogSection::kVibPedal};

namespace import_detail {

// The index of `name` in a panel list, -1 if it has none.
template <std::size_t N>
constexpr int indexOf(const char* const (&options)[N], std::string_view name) {
    for (std::size_t i = 0; i < N; ++i)
        if (name == options[i]) return int(i);
    return -1;
}

// The effects' lists the panel orders otherwise than the firmware (ticket 21), as the panel's names
// of the firmware's values. The firmware's names are its value-name lists in the OS image (v1.66,
// 0xC02CD030 .. 0xC02CD2F4; tools/ns4_import_fx_expect.py reads them out of it and writes the
// golden the import is held to):
// kAmpTypeNew: Clean, Twin Type I, Twin Type II, JC Type I, JC Type II, Small Speaker, Very Small
// Speaker, To Rotary, LP24, HP24, as AMP's type and VARIATION (TO ROTARY is not ported: OFF, the EQ
// alone);
struct AmpType {
    const char* panel;
    bool variation;
};
inline constexpr AmpType kAmpTypes[] = {{"OFF", false},   {"TWIN", false}, {"TWIN", true}, {"JC", false},
                                        {"JC", true},     {"SMALL", false}, {"SMALL", true}, {"OFF", false},
                                        {"LP", false},    {"HP", false}};
inline constexpr int kAmpToRotary = 7;
// kDlyFbFxType / 2: None, Ensemble, Vibe, Chorus, Flam, Space (each with its VARIATION);
inline constexpr const char* kDelayEffects[] = {"OFF", "ENS", "VIBE", "CHOR", "FLAM", "SPACE"};
// kDlyFbkFilt: Bypass, Low-pass, High-pass, Band-pass;
inline constexpr const char* kDelayFilters[] = {"OFF", "LP", "HP", "BP"};
// kRvbColor: Normal, Dark, Bright.
inline constexpr const char* kReverbColors[] = {"OFF", "DARK", "BRIGHT"};
consteval bool listsNamed() {
    for (const auto& a : kAmpTypes)
        if (indexOf(ksynth_amp_type_options, a.panel) < 0) return false;
    for (const char* n : kDelayEffects)
        if (indexOf(ksynth_delay_effects_options, n) < 0) return false;
    for (const char* n : kDelayFilters)
        if (indexOf(ksynth_delay_filter_options, n) < 0) return false;
    for (const char* n : kReverbColors)
        if (indexOf(ksynth_reverb_color_options, n) < 0) return false;
    return true;
}
static_assert(listsNamed(), "every name is one of the panel's");

// Layer `l`'s parameter `name`: `synth.b.attack`.
inline std::string layerId(int l, std::string_view name) {
    return layeredId("synth." + std::string(name), kSynthLayers[l]);
}

// Layer `l` loads silent: its LEVEL 0, under its controllers too (no Morph on it).
inline void silence(Imported& out, int l) {
    const auto level = layerId(l, "level");
    out.values.push_back({level, 0.0f});   // after any other LEVEL: the last one written wins
    for (auto& m : out.morphs)
        if (m.id == level) m.depth = 0.0f;
}

// The Morphs of `m` on parameter `id`, its fields read by `read`: each delta over its full scale, as
// a depth of the control's travel.
template <class Read>
inline void importMorph(const Morphed& m, const std::string& id, const Read& read, std::vector<ImportedMorph>& out) {
    out.push_back({id, MorphSource::wheel, float(read(m.wheel)) / m.scale});
    out.push_back({id, MorphSource::aftertouch, float(read(m.aftertouch)) / m.scale});
    out.push_back({id, MorphSource::pedal, float(read(m.pedal)) / m.scale});
}

// A layer's effects (ticket 21; PIANO's, ticket 23), its own block as stored: `get` reads a synthAFx
// field from the layer's block, `set` writes the layer's `<unit>.<name>`, `note` names what is left
// out. The type lists hold two firmware values a name, the second its VARIATION (kFx1Type, kFx2Type,
// kRvbType, kDlyFbFxType: the value-name lists of the OS image, see kAmpTypes); the other lists are
// found by name. PIANO's lists are SYNTH's (one generator, PanelLayout.h).
template <class Get, class Set, class Note>
inline void importFx(const Get& get, const Set& set, const Note& note) {
    using ns4::field;
    const auto knob = [](int v) { return float(v) / 127.0f; };
    const auto pair = [&](std::string_view name, int type) {   // a type list's index and VARIATION
        set(std::string(name) + ".type", float(type / 2));
        set(std::string(name) + ".variation", float(type & 1));
    };
    set("mod1.on", float(get(field("synthAFx.fx1Enable"))));
    pair("mod1", get(field("synthAFx.fx1Type")));
    set("mod1.rate", knob(get(field("synthAFx.fx1RateClkDiv"))));
    set("mod1.amount", knob(get(field("synthAFx.fx1Amt"))));
    set("mod1.mstclk", float(get(field("synthAFx.fx1ClkEnable"))));
    set("mod2.on", float(get(field("synthAFx.fx2Enable"))));
    pair("mod2", get(field("synthAFx.fx2Type")));
    set("mod2.rate", knob(get(field("synthAFx.fx2Rate"))));
    set("mod2.amount", knob(get(field("synthAFx.fx2Amt"))));
    set("amp.on", float(get(field("synthAFx.ampEnable"))));
    const auto& amp = kAmpTypes[std::clamp(get(field("synthAFx.ampTypeNew")), 0, int(std::size(kAmpTypes)) - 1)];
    set("amp.type", float(indexOf(ksynth_amp_type_options, amp.panel)));
    set("amp.variation", amp.variation ? 1.0f : 0.0f);
    if (get(field("synthAFx.ampEnable")) != 0 && get(field("synthAFx.ampTypeNew")) == kAmpToRotary)
        note("AMP TO ROTARY not ported: the EQ alone");
    set("amp.drive", knob(get(field("synthAFx.ampDrive"))));
    set("amp.freq", knob(get(field("synthAFx.ampMidFreq"))));
    constexpr float kCounts = 60.0f;   // BASS, MID, TREBLE -60..60 over the knob's travel
    set("amp.bass", (float(get(field("synthAFx.ampBass"))) + kCounts) / (2.0f * kCounts));
    set("amp.mid", (float(get(field("synthAFx.ampMid"))) + kCounts) / (2.0f * kCounts));
    set("amp.treble", (float(get(field("synthAFx.ampTreble"))) + kCounts) / (2.0f * kCounts));
    set("comp.on", float(get(field("synthAFx.cmpEnable"))));
    set("comp.amount", knob(get(field("synthAFx.cmpAmt"))));
    set("comp.fast", float(get(field("synthAFx.cmpResponse"))));
    set("delay.on", float(get(field("synthAFx.dlyEnable"))));
    set("delay.tempo", float(get(field("synthAFx.dlyRateClkDiv"))) / 16383.0f);
    set("delay.mix", knob(get(field("synthAFx.dlyMix"))));
    set("delay.feedback", knob(get(field("synthAFx.dlyFbkAmt"))));
    const int delayFx = get(field("synthAFx.dlyFbFxType"));
    set("delay.effects", float(indexOf(ksynth_delay_effects_options, kDelayEffects[std::clamp(delayFx / 2, 0, 5)])));
    set("delay.variation", float(delayFx & 1));
    set("delay.filter", float(indexOf(ksynth_delay_filter_options, kDelayFilters[std::clamp(get(field("synthAFx.dlyFbkFilt")), 0, 3)])));
    set("delay.pingpong", float(get(field("synthAFx.dlyFbkPingPong"))));
    set("delay.analog", float(get(field("synthAFx.dlyMode"))));
    set("delay.mstclk", float(get(field("synthAFx.dlyClkEnable"))));
    set("reverb.on", float(get(field("synthAFx.rvbEnable"))));
    pair("reverb", get(field("synthAFx.rvbType")));
    set("reverb.mix", knob(get(field("synthAFx.rvbAmt"))));
    set("reverb.color", float(indexOf(ksynth_reverb_color_options, kReverbColors[std::clamp(get(field("synthAFx.rvbColor")), 0, 2)])));
}

// A SYNTH layer's parameters no field of the Stage 4's gives (the Wave 2's, the SAMPLES filter): an import puts
// them at their defaults, or they would stay the sound's before it (stage_preset_test holds the list whole).
inline constexpr const char* kNotStage[] = {"ampenv.sustain", "ampenv.transient", "skipatk", "smpflt.on", "smpflt.type", "smpflt.freq",
                                            "smpflt.kbd", "smpflt.vel", "fenv.sustain", "fenv.inv", "osc.env.mode", "osc.dual",
                                            "osc.ctrl.wheel", "filter.freq.wheel", "lfo.amount.wheel"};

// What layer `from` of `p` holds of its own, its blocks (the layer's, its sound's, its effects'), into
// layer `l` of the panel; `played` when scene I lights it, which names what it leaves out. The section block's
// share (LEVEL, PAN, KB HOLD's common flag) is the caller's. Returns why the layer cannot sound, empty
// when it can.
inline std::string importLayer(const ns4::Program& p, int from, int l, bool played,
                               const std::function<bool(std::uint32_t, int)>& loadSample, Imported& out) {
    using ns4::field;
    const std::string letter = ksynth_focus_options[l];   // A, B, C
    const auto get = [&](const ns4::Field& f) { return p.get(ns4::ofLayer(f, from)); };
    const auto knob = [](int v) { return float(v) / 127.0f; };
    const auto set = [&](std::string_view name, float value) { out.values.push_back({layerId(l, name), value}); };
    const auto note = [&](std::string text) {
        if (played) out.notes.push_back(letter + ": " + std::move(text));
    };
    std::string silentWhy;

    set("on", played ? 1.0f : 0.0f);
    // the oscillator, or the sample
    const bool samples = get(field("synthA.mode")) == 0;
    set("mode", samples ? 0.0f : 1.0f);
    if (samples) {
        // a layer scene I does not play keeps the sample it holds: no decode for a sound unheard
        if (played && !loadSample(std::uint32_t(get(field("synthA.smpNameHash"))), l))
            silentWhy = "sample not in the library (or unreadable)";
    } else {
        const int bank = get(field("synthASound.oscBank")), cat = get(field("synthASound.oscCat")),
                  wave = get(field("synthASound.oscWave"));
        synth::WavePosition pos;
        if (synth::wavePosition({bank, cat, wave}, pos)) {
            set("osc.type", float(pos.type));
            set("osc.cat", float(pos.cat));
            set("osc.wave", float(pos.wave));
        } else {
            silentWhy = "wave bank " + std::to_string(bank) + " cat " + std::to_string(cat) + " wave "
                        + std::to_string(wave) + " not playable";
        }
    }
    set("osc.ctrl", knob(get(field("synthASound.oscCtrl"))));
    // the tunes from the field's minimum: the panel's lists start there (panel_params_test)
    set("osc.tune.coarse", float(get(field("synthASound.oscTuneCoarse")) - field("synthASound.oscTuneCoarse").min));
    set("osc.tune.fine", float(get(field("synthASound.oscTuneFine")) - field("synthASound.oscTuneFine").min));
    set("osc.env.attack", knob(get(field("synthASound.oscEnvAtk"))));
    set("osc.env.decay", knob(get(field("synthASound.oscEnvDcy"))));
    set("osc.env.release", knob(get(field("synthASound.oscEnvRls"))));
    constexpr float kEnvSteps = synth::osc_env_words::kFullSteps;   // ENV AMT -60..60 on the knob's travel
    set("osc.env.amt", (float(get(field("synthASound.oscEnvAmt"))) + kEnvSteps) / (2.0f * kEnvSteps));
    set("osc.env.pitch", float(get(field("synthASound.oscEnvDst"))));
    set("osc.env.vel", float(get(field("synthASound.oscEnvVel"))));
    set("unison", float(get(field("synthA.oscUnison"))));

    // the amp envelope, the filter and its envelope
    set("attack", knob(get(field("synthASound.ampEnvAtk"))));
    set("decay", knob(get(field("synthASound.ampEnvDcy"))));
    set("release", knob(get(field("synthASound.ampEnvRls"))));
    set("ampenv.vel", float(get(field("synthASound.ampEnvVel"))));
    set("filter.on", float(get(field("synthASound.fltEnable"))));
    set("filter.type", float(get(field("synthASound.fltType"))));
    set("filter.freq", knob(get(field("synthASound.fltFreq"))));
    set("filter.res", knob(get(field("synthASound.fltRes"))));
    set("filter.kbd", float(get(field("synthASound.fltKbdTrk"))));
    set("filter.env", knob(get(field("synthASound.fltEnvAmt"))));
    set("filter.vel", float(get(field("synthASound.fltEnvVel"))));
    set("fenv.attack", knob(get(field("synthASound.fltEnvAtk"))));
    set("fenv.decay", knob(get(field("synthASound.fltEnvDcy"))));
    set("fenv.release", knob(get(field("synthASound.fltEnvRls"))));
    set("filter.drive", float(get(field("synthASound.fltDrive"))));

    // the LFO
    set("lfo.wave", float(get(field("synthASound.lfoWave"))));
    set("lfo.dest", float(get(field("synthASound.lfoDst"))));
    set("lfo.rate", knob(get(field("synthASound.lfoRateClkDiv"))));
    set("lfo.amount", knob(get(field("synthASound.lfoAmt"))));
    set("lfo.mstclk", float(get(field("synthASound.lfoClkEnable"))));

    // VIBRATO, the voice, OCTAVE SHIFT
    set("vibrato", float(kVibModeToPanel[std::clamp(get(field("synthA.vibMode")), 0, 5)]));
    set("vibrato.rate", knob(get(field("synthASound.vibRate"))));
    set("vibrato.amount", float(get(field("synthASound.vibAmt"))) / float(synth::AnalogSection::kVibratoAmountMax));
    set("vibrato.delay", float(get(field("synthA.vibDly")) - 1));
    set("voice", float(get(field("synthA.voiceMode"))));
    set("voice.prio", float(get(field("synthA.voicePrio"))));
    set("glide", knob(get(field("synthA.glideRate"))));
    const int octave = get(field("synthA.octaveShift"));
    if (octave < -2 || octave > 2) note("OCTAVE SHIFT " + std::to_string(octave) + " past +-2: clamped");
    set("octave", float(std::clamp(octave, -2, 2) + 2));
    set("zone", float(get(field("synthA.kbZone"))));
    set("pedal.sustped", float(get(field("synthA.sustainEnable"))));
    set("pedal.pstick", float(get(field("synthA.pStickEnable"))));
    set("pedal.range", float(get(field("synthA.pitchStickRange"))));

    // the arpeggiator: no GATE mode, no stored pattern here
    const int arpMode = get(field("synthA.arpMode"));
    const bool gate = arpMode == 2;
    if (gate) note("ARP GATE mode not ported: the arpeggiator off");
    set("arp.run", get(field("synthA.arpRun")) != 0 && !gate ? 1.0f : 0.0f);
    set("arp.mode", gate ? 0.0f : float(arpMode));
    set("arp.dir", float(get(field("synthA.arpDir"))));
    set("arp.zigzag", float(get(field("synthA.arpZigZag"))));
    set("arp.kbsync", float(get(field("synthA.arpKbdSync"))));
    set("kb.exclude", get(field("synthA.kbdHoldEnableLayer")) == 0 ? 1.0f : 0.0f);
    set("arp.rate", knob(get(field("synthA.arpRateClkDiv"))));
    set("arp.range", knob(get(field("synthA.arpRange"))));
    set("arp.pattern", 0.0f);
    if (get(field("synthA.arpPtnEnable")) != 0) note("ARP pattern not ported: PATTERN off");
    set("arp.mstclk", float(get(field("synthA.arpClkEnable"))));

    importFx(get, set, note);
    for (const char* name : kNotStage) set(name, parameter(layerId(l, name))->defaultValue);

    for (const auto& m : kMorphs) importMorph(m, layeredId(m.id, kSynthLayers[l]), get, out.morphs);
    for (const auto& m : kFxMorphs) importMorph(m, layerId(l, m.id), get, out.morphs);
    return silentWhy;
}

// Layer `l`'s share of the section block: its LEVEL and PAN (-60..60 over the fader's travel), LEVEL's
// Morphs.
inline void importLayerMix(const ns4::Program& p, int l, Imported& out) {
    using ns4::field;
    static constexpr ns4::Field kLevels[3] = {field("synth.layerLevelSynA"), field("synth.layerLevelSynB"),
                                              field("synth.layerLevelSynC")};
    static constexpr ns4::Field kPans[3] = {field("synth.layerPanSynA"), field("synth.layerPanSynB"),
                                            field("synth.layerPanSynC")};
    const auto set = [&](std::string_view name, float value) { out.values.push_back({layerId(l, name), value}); };
    set("level", float(p.get(kLevels[l])) / 127.0f);
    constexpr float kPan = synth::AnalogSection::kPanSteps;
    set("pan", (float(p.get(kPans[l])) + kPan) / (2.0f * kPan));
    importMorph(kLevelMorphs[l], kLevelMorphs[l].id, [&](const ns4::Field& f) { return p.get(f); }, out.morphs);
}

// A section's layers on in scene I, a bit a layer: A when its enables light none, the section on or off
// (the firmware's view refresh 0xC00F8A50, nd-matrix-1 engine-routing.md section 7).
inline int litLayers(int enables) { return enables == 0 ? 1 : enables; }

// The layer a section's panel edits: the stored focus, or the first layer on when scene I has that one
// off (26 of the 554 factory programs with SYNTH on), ASSUMED.
inline int litFocus(int stored, int lit) {
    return !(lit >> stored & 1) ? ns4::firstLit(lit) : stored;
}

}  // namespace import_detail

// The SYNTH layers of `p`, as panel values: the section's ON, each layer's settings, and its ON as scene I
// has it, in a section off too: SYNTH ON then plays it. `loadSample(hash, layer)` loads the sound a SAMPLES
// layer names (ns4::soundHash of a file's stem) in that layer and says whether it could; without it, the
// layer loads silent.
inline Imported importSynthLayers(const ns4::Program& p,
                                  const std::function<bool(std::uint32_t, int)>& loadSample) {
    using ns4::field;
    Imported out;
    const bool section = p.get(field("common.sectionEnableSyn_I")) != 0;
    const int enabled = import_detail::litLayers(p.get(field("synth.layerEnableSyn_I")));
    out.values.push_back({kSynthSectionParameter, float(section)});
    for (int l = 0; l < int(std::size(kSynthLayers)); ++l) {
        const bool played = (enabled >> l & 1) != 0;
        const auto silentWhy = import_detail::importLayer(p, l, l, played, loadSample, out);
        import_detail::importLayerMix(p, l, out);
        if (silentWhy.empty()) continue;
        import_detail::silence(out, l);
        if (played)   // first: the display may cut the rest
            out.notes.insert(out.notes.begin(), std::string(ksynth_focus_options[l]) + ": " + silentWhy + ": silent");
    }
    out.values.push_back({kKbHoldParameter, float(p.get(field("synth.kbdHoldEnableCommon")))});
    // the effects' sharing and focus (ticket 21): GROUP, the GLOBAL flags of DELAY, COMP and REVERB,
    // the others' off (a program has none: ticket 23's), and the SYNTH layer FX FOCUS edits
    out.values.push_back({kSynthFxGroupParameter, float(p.get(field("synth.effectsSectionModeSyn")))});
    // FILTER's, the LFO's and the arpeggiator's GROUP (patch-nav ticket 18)
    static constexpr ns4::Field kGroups[] = {field("synth.multiLayerFlt"), field("synth.multiLayerLFO"), field("synth.multiLayerArp")};
    static_assert(std::size(kGroups) == std::size(kSynthGroupParameters));
    for (std::size_t g = 0; g < std::size(kGroups); ++g) out.values.push_back({kSynthGroupParameters[g], float(p.get(kGroups[g]))});
    for (const char* g : kFxGlobalParameters) out.values.push_back({g, 0.0f});
    out.values.push_back({"fx.on", float(p.get(field("common.fxEnable")))});   // LAYER EFFECTS ON
    out.values.push_back({"fx.global.delay", float(p.get(field("common.effectsDlyGlobal")))});
    out.values.push_back({"fx.global.comp", float(p.get(field("common.effectsCmpGlobal")))});
    out.values.push_back({"fx.global.reverb", float(p.get(field("common.effectsRvbGlobal")))});
    out.values.push_back({kSynthFxFocusParameter, float(p.get(field("synth.fxLayerFocusSyn")))});
    // the layer the panel edits and the section FX FOCUS lights, as the program stores them (ticket 23,
    // point 13: left to the last program, they showed a layer this one may not play; litFocus). The
    // ORGAN's FX FOCUS (no ORGAN here) gives SYNTH when it is on. FX FOCUS
    // also names the layer GLOBAL units take their settings from (fx::Rack::setGlobal): the program's.
    const int focus = std::min(p.get(field("synth.layerFocusSyn_I")), 2);
    out.values.push_back({kSynthFocusParameter, float(import_detail::litFocus(focus, enabled))});
    const int fxSection = p.get(field("common.fxSectionFocus"));   // 0 ORGAN, 1 PIANO, 2 SYNTH
    const bool fxSynth = fxSection == 2 || (fxSection == 0 && section);
    out.values.push_back({kFocusParameter, float(import_detail::indexOf(kfx_focus_options, fxSynth ? "SYNTH" : "PIANO"))});
    if (!section) out.notes.insert(out.notes.begin(), "SYNTH off in scene I: silent");
    return out;
}

namespace import_detail {

// The layers Layer Scene II lights, which nothing here plays (" PIANO A, SYNTH A C"), when they are another set
// than scene I's; empty for a scene II as a program comes with, dark or PIANO A alone. The ORGAN is not read.
inline std::string sceneTwo(const ns4::Program& p) {
    using ns4::field;
    const auto lit = [&](const ns4::Field& section, const ns4::Field& layers) { return p.get(section) != 0 ? litLayers(p.get(layers)) : 0; };
    const int piano = lit(field("common.sectionEnablePno_II"), field("piano.layerEnablePno_II"));
    const int synth = lit(field("common.sectionEnableSyn_II"), field("synth.layerEnableSyn_II"));
    const bool same = piano == lit(field("common.sectionEnablePno_I"), field("piano.layerEnablePno_I"))
                      && synth == lit(field("common.sectionEnableSyn_I"), field("synth.layerEnableSyn_I"));
    if (same || (piano <= 1 && synth == 0)) return {};
    std::string text;
    for (const auto& [name, layers] : {std::pair{"PIANO", piano}, std::pair{"SYNTH", synth}}) {
        if (layers == 0) continue;
        text += (text.empty() ? " " : ", ") + std::string(name);
        for (int l = 0; l < 3; ++l)
            if (layers >> l & 1) text += std::string(" ") + ksynth_focus_options[l];
    }
    return text;
}

}  // namespace import_detail

// KB ZONE's SPLIT and the split points (program state, ZoneTable.h), TRANSPOSE, and the Master Clock's
// tempo and Keyboard Sync. Each layer's zone code comes with the layer. A note names what scene II lights.
struct ImportedKeyboard : Imported {
    zones::Split split;
};

inline ImportedKeyboard importKeyboard(const ns4::Program& p) {
    using ns4::field;
    ImportedKeyboard out;
    if (const auto scene = import_detail::sceneTwo(p); !scene.empty()) out.notes.push_back("LAYER SCENE II not played:" + scene);
    out.values.push_back({"split.on", float(p.get(field("common.splitEnabled")))});
    out.values.push_back({"transp.on", float(p.get(field("common.transposeEnable")))});
    constexpr ns4::Field semitones = field("common.transposeValue");
    out.values.push_back({"transp.value", float(p.get(semitones) - semitones.min)});   // the list starts there
    constexpr ns4::Field tempo = field("common.masterClockRate");
    out.values.push_back({"clock.tempo", float(p.get(tempo) - tempo.min)});   // likewise
    out.values.push_back({"clock.kbs", float(p.get(field("common.masterClockKbdSync")))});
    out.split.point = {p.get(field("common.splitEnabledLow")) != 0, p.get(field("common.splitEnabledMid")) != 0,
                       p.get(field("common.splitEnabledHigh")) != 0};
    out.split.position = {p.get(field("common.splitPosLow")), p.get(field("common.splitPosMid")),
                          p.get(field("common.splitPosHigh"))};
    out.split.width = {p.get(field("common.splitWidthLow")), p.get(field("common.splitWidthMid")),
                       p.get(field("common.splitWidthHigh"))};
    return out;
}

namespace import_detail {

// PIANO layer `l`'s parameter `name`: `piano.b.touch`.
inline std::string pianoId(int l, std::string_view name) {
    return layeredId("piano." + std::string(name), kPianoLayers[l]);
}

// What PIANO layer `from` (0 A, 1 B) of `p` holds of its own, its blocks (the layer's, its effects'),
// into layer `l` of the panel, and its ON; `played` when scene I lights it, which names what it leaves out: an
// OCTAVE SHIFT past +-2, a Clav EQ timbre, the effects' gaps. The section block's share (LEVEL) is the
// caller's.
inline void importPianoLayer(const ns4::Program& p, int from, int l, bool played, Imported& out) {
    using ns4::field;
    const auto own = [&](const ns4::Field& f) { return p.get(ns4::ofLayer(f, from)); };
    const auto set = [&](std::string_view name, float value) { out.values.push_back({pianoId(l, name), value}); };
    const auto note = [&](const std::string& text) {
        if (played) out.notes.push_back("PIANO " + std::string(kpiano_focus_options[l]) + ": " + text);
    };
    set("on", played ? 1.0f : 0.0f);
    const int shift = own(field("pianoA.octaveShift"));
    set("octave", float(std::clamp(shift, -2, 2) + 2));
    if (shift < -2 || shift > 2) note("OCTAVE SHIFT " + std::to_string(shift) + " past +-2: clamped");
    set("touch", float(2 - own(field("pianoA.kbdTouch"))));   // 0 heavy, 1 medium, 2 light; the panel's LIGHT, MED, HEAVY
    set("zone", float(own(field("pianoA.kbZone"))));
    set("pedal.sustped", float(own(field("pianoA.sustainEnable"))));
    set("pedal.pstick", float(own(field("pianoA.pStickEnable"))));
    set("dyncomp", float(own(field("pianoA.dynComp"))));
    set("unison", float(own(field("pianoA.unison"))));
    // ACOUSTICS: bit 1 is SOFT RELEASE (the edit handler 0xC011A9B4), bit 0 STRING RES, not played here.
    set("acoustics.soft_rel", float(own(field("pianoA.acoustic")) >> 1 & 1));
    if (own(field("pianoA.acoustic")) & 1) note("STRING RES not played");
    // kEq past 5 is a Clav EQ combination: no lamp of the panel's, and no gain on the Clav either.
    const int timbre = own(field("pianoA.eq"));
    set("timbre", float(timbre <= 5 ? timbreSwap(timbre) : 0));
    if (timbre > 5) note("TIMBRE " + std::to_string(timbre) + " (Clav EQ): OFF kept");
    // its effects, pianoAFx or pianoBFx, as SYNTH's (ticket 23)
    const auto get = [&](const ns4::Field& f) { return p.get(ns4::ofPianoFx(f, from)); };
    importFx(get, set, note);
    for (const auto& m : kFxMorphs) importMorph(m, pianoId(l, m.id), get, out.morphs);
}

}  // namespace import_detail

// PIANO's layers of `p` as panel values: each layer's settings, effects and LEVEL (the stored 0..127
// over 127, with its Morphs), and its ON, with the section's, as SYNTH's; GROUP and the two focuses.
// `loadPiano(hash, layer)` loads the piano a played
// layer names (the ns4::soundHash of the .npno's stem; ns4p-import research 02: 768 of 768 program
// references resolve) in that layer and says whether it could; a layer off keeps the one it holds.
inline Imported importPianoLayers(const ns4::Program& p, const std::function<bool(std::uint32_t, int)>& loadPiano) {
    using ns4::field;
    static constexpr ns4::Field kLevels[2] = {field("piano.layerLevelPnoA"), field("piano.layerLevelPnoB")};
    Imported out;
    const int enabled = import_detail::litLayers(p.get(field("piano.layerEnablePno_I")));
    const bool section = p.get(field("common.sectionEnablePno_I")) != 0;
    out.values.push_back({kPianoSectionParameter, float(section)});
    for (int l = 0; l < int(std::size(kPianoLayers)); ++l) {
        const bool played = (enabled >> l & 1) != 0;
        const auto named = out.notes.size();
        import_detail::importPianoLayer(p, l, l, played, out);
        if (!section) out.notes.resize(named);   // off, it plays nothing that could lack a setting
        out.values.push_back({import_detail::pianoId(l, "level"), float(p.get(kLevels[l])) / 127.0f});
        import_detail::importMorph(kPianoLevelMorphs[l], kPianoLevelMorphs[l].id, [&](const ns4::Field& f) { return p.get(f); },
                                   out.morphs);
        if (played && !loadPiano(std::uint32_t(p.get(ns4::ofLayer(field("pianoA.nameHash"), l))), l))
            // first: the display may cut the rest
            out.notes.insert(out.notes.begin(), "PIANO " + std::string(kpiano_focus_options[l])
                                                    + ": piano not in the library (or unreadable): silent");
    }
    out.values.push_back({kPianoFocusParameter, float(import_detail::litFocus(p.get(field("piano.layerFocusPno_I")), enabled))});
    out.values.push_back({kPianoFxFocusParameter, float(p.get(field("piano.fxLayerFocusPno")))});
    out.values.push_back({kPianoFxGroupParameter, float(p.get(field("piano.effectsSectionModePno")))});
    return out;
}

// A section preset onto one layer, as the Stage loads it onto a single layer (docs/references.md,
// "Section presets"): the preset's layer ns4::sourceLayer names, its own blocks and not the section's,
// so the layer keeps its LEVEL and PAN. It goes onto layer `l` of its section (a `.ns4y` SYNTH A .. C,
// a `.ns4n` PIANO A or B) and turns it on, and its section (ASSUMED:
// heard at once). The section's GROUPs and every GLOBAL go off, as the firmware does after any preset (0xC0106DA8) and the user confirmed (2026-12-15), the other layers' settings
// staying as they are. `loadSample(hash, layer)` and `loadPiano(hash, layer)` load the sound the layer
// names and say whether they could; `refused` says why a preset cannot sound: nothing is to be written
// then, no sound was loaded. A note counts the other layers scene I lights, which stay out.
inline Imported importPreset(const ns4::Program& preset, int l,
                             const std::function<bool(std::uint32_t, int)>& loadSample,
                             const std::function<bool(std::uint32_t, int)>& loadPiano) {
    using ns4::field;
    const int from = ns4::sourceLayer(preset);
    const auto get = [&](const ns4::Field& f) { return preset.get(ns4::ofLayer(f, from)); };
    Imported out;
    out.values.push_back({preset.kind == ns4::PatchKind::synthPreset ? kSynthSectionParameter : kPianoSectionParameter, 1.0f});
    if (preset.kind == ns4::PatchKind::synthPreset) {
        out.refused = import_detail::importLayer(preset, from, l, true, loadSample, out);
        out.values.push_back({kSynthFxGroupParameter, 0.0f});
        for (const char* g : kSynthGroupParameters) out.values.push_back({g, 0.0f});
    } else {
        import_detail::importPianoLayer(preset, from, l, true, out);
        if (!loadPiano(std::uint32_t(get(field("pianoA.nameHash"))), l)) out.refused = "piano not in the library (or unreadable)";
        out.values.push_back({kPianoFxGroupParameter, 0.0f});
    }
    for (const char* g : kFxGlobalParameters) out.values.push_back({g, 0.0f});
    const int lit = preset.get(preset.kind == ns4::PatchKind::synthPreset ? field("synth.layerEnableSyn_I") : field("piano.layerEnablePno_I"));
    if (const int more = std::popcount(unsigned(lit)) - 1; more > 0)
        out.notes.insert(out.notes.begin(), "layer " + std::string(ksynth_focus_options[from]) + " alone: " + std::to_string(more) + " more left out");
    return out;
}

}  // namespace nordvst::panel
