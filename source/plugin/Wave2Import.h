// A Nord Wave 2 program's slots as the SYNTH section's layers (wave2-port ticket 92).
//
// Framework-free, like StageImport.h, whose Imported it gives: the processor writes it into its tree
// (PluginProcessor.cpp importWave2Program).
//
// The user's decisions (2026-12-18):
// 1. Slots onto layers: the slots the program lights (MultiCommon kSlotEnable, bit 0 A) in their order
//    go to SYNTH A, B, C, then the slots it leaves dark, for the layers left; a fourth lit slot is not
//    played, and named. SYNTH ON, PIANO OFF.
// 2. Each slot's effects onto its layer's, the Stage 4's units, type for type: FX on MOD 1 (Tremolo,
//    Pan, Ring Mod) or MOD 2 (Phaser, Chorus, Ensemble, Vibe), the EQ on AMP with no amp model,
//    DELAY and REVERB; COMP off. What has no unit here is left off and named.
// 3. Morphs: Wheel, After Touch and Pedal onto the panel's, on the controls that hold one; Impulse
//    and Velocity, and the Morphs of controls without one here, left out and counted.
//
// The oscillator: bank 0 (Analog) wave N is OSC TYPE W2 ANALOG at N's place in kW2Analog (wave2-port
// ticket 93), bank 1 (FM) wave W is W2 FM category W / 64 at W % 64, or its last (ticket 96), bank 2 (WAVE TABLES)
// wave W is W2 WAVE TABLE W, bank 4 a sample, the ns4::soundHash of its stem (278 of the 278 lit sample
// slots of the corpus resolve in content/samples). The other waves have no stage in the plugin's voice:
// the layer loads silent and named (StageImport.h decision 2: no stand-in): bank 0 waves 6, 11, 12 and
// 32 (the firmware's own silent routine) and 45..60.
//
// The value lists, as the OS image registers their names (v1.24, the registration code from
// 0xC00FEE68, each list's names in the order of its values):
//   kVoiceMode Poly, Legato, Mono; kVibratoMode Off, Delay 1, Delay 2, Delay 3, Wheel, After Touch;
//   kOscEnvDst Off, Osc Ctrl, Osc Pitch; kOscEnvMode with kOscEnvVel Decay, Velocity + Dec, Release,
//   Velocity + Rel (AD, AR); kLFODst Off, Osc Ctrl, Osc Pitch, Filter; kLFOWave Triangle, Saw, Neg Saw,
//   Square, S/H; kFltType LP12, LP24, Mini Moog, LP+HP, BP24, HP24; kFltKbdTrk Off, 1/3, 2/3, 1;
//   kArpMode Arpeg, Poly, Gate; kArpPattern Up, Down, Up/Down, Random; kFxType Tremolo, Pan, Ring Mod,
//   Phaser, Chorus, Ensemble, Vibe; kEqType Treb/Bass, Freq/Gain; kDlyFbkFx None, Vibe, Chorus,
//   Ensemble; kDlyFbkFilt Bypass, LP, HP, BP; kDlyFbkDeep Normal, Deep; kDlyMode Normal, Analog;
//   kRvbType Booth, Room, Stage, Hall, Cathedral; kRvbColor Normal, Dark, Bright.
// The lists that read as the Stage 4's (LFO, filter, KBD TRK, arpeggiator mode, delay filter, reverb
// colour, PSTICK RANGE 0..9, TRANSPOSE, Master Clock) are taken as they stand.
//
// ASSUMED, by name and not by sound: each effect type is the Stage unit's of that name, VARIATION off;
// DELAY's Deep is its VARIATION; the EQ's Treb/Bass sets TREBLE and BASS (MID 0), Freq/Gain MID and
// FREQ (TREBLE and BASS 0), the mid frequency's -60..60 laid on FREQ's travel; the EQ's DRIVE on
// AMP's. VIBRATO's Delay 1..3 are DLY at its default time; the Wave 2's vibrato RATE (0..60, every
// program of the corpus at its default 35) is not read: RATE stays at its default.

#pragma once

#include "../nw2/program.h"
#include "StageImport.h"

#include <algorithm>
#include <bit>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace nordvst::panel {

namespace wave2_detail {

using import_detail::importMorph;
using import_detail::indexOf;
using import_detail::layerId;
using nw2::field;

// kFxType's units and the panel's names.
struct FxType {
    bool mod2;
    const char* panel;
};
inline constexpr FxType kFxTypes[] = {{false, "TREM"}, {false, "APAN"}, {false, "RM"},  {true, "PHAS"},
                                      {true, "CHOR"},  {true, "ENS"},   {true, "VIBE"}};
inline constexpr const char* kDelayEffects[] = {"OFF", "VIBE", "CHOR", "ENS"};      // kDlyFbkFx
inline constexpr const char* kDelayFilters[] = {"OFF", "LP", "HP", "BP"};           // kDlyFbkFilt
inline constexpr const char* kReverbTypes[] = {"BOOTH", "ROOM", "STAGE", "HALL", "CATH"};
inline constexpr const char* kReverbColors[] = {"OFF", "DARK", "BRIGHT"};
// kVoiceMode to the panel's OFF, MONO, LEGATO; kVibratoMode to its VIBRATO.
inline constexpr int kVoiceToPanel[3] = {0, 2, 1};
inline constexpr int kVibToPanel[6] = {synth::AnalogSection::kVibOff, synth::AnalogSection::kVibDly,
                                       synth::AnalogSection::kVibDly, synth::AnalogSection::kVibDly,
                                       synth::AnalogSection::kVibWheel, synth::AnalogSection::kVibAt};
consteval bool listsNamed() {
    for (const auto& t : kFxTypes)
        if (indexOf(t.mod2 ? ksynth_mod2_type_options : ksynth_mod1_type_options, t.panel) < 0) return false;
    for (const char* n : kDelayEffects)
        if (indexOf(ksynth_delay_effects_options, n) < 0) return false;
    for (const char* n : kDelayFilters)
        if (indexOf(ksynth_delay_filter_options, n) < 0) return false;
    for (const char* n : kReverbTypes)
        if (indexOf(ksynth_reverb_type_options, n) < 0) return false;
    for (const char* n : kReverbColors)
        if (indexOf(ksynth_reverb_color_options, n) < 0) return false;
    return std::size(ksynth_voice_options) == 3 && std::size(ksynth_arp_dir_options) == 4;
}
static_assert(listsNamed(), "every name is one of the panel's");

inline constexpr int kAnalogBank = 0, kFmBank = 1, kTableBank = 2, kSampleBank = 4;

// The Morphs a slot's field carries onto a panel control: its Wheel, After Touch and Pedal deltas.
consteval Morphed w2Morphed(std::string_view key, const char* id, float scale) {
    const auto of = [&](std::string_view source) {
        for (const nw2::Field& f : nw2::kFields)
            if (std::string_view(f.key).starts_with(key) && std::string_view(f.key).substr(key.size()) == source) return f;
        throw "no such morph";
    };
    return {of(".morphWheel"), of(".morphAfterTouch"), of(".morphPedal"), id, scale};
}
// kMorphs' controls, in its order (slot A's fields, moved to the slot).
inline constexpr Morphed kSlotMorphs[] = {
    w2Morphed("slotACommon.oscCtrl", "synth.osc.ctrl", 127.0f),
    w2Morphed("slotACommon.oscEnvAmt", "synth.osc.env.amt", 2.0f * synth::osc_env_words::kFullSteps),
    w2Morphed("slotALfo.lfoRateClkDiv", "synth.lfo.rate", 127.0f),
    w2Morphed("slotALfo.lfoAmt", "synth.lfo.amount", 127.0f),
    w2Morphed("slotAFilter.fltFreq", "synth.filter.freq", 127.0f),
    w2Morphed("slotAFilter.fltRes", "synth.filter.res", 127.0f),
    w2Morphed("slotAFilter.fltEnvAmt", "synth.filter.env", 127.0f),
    w2Morphed("slotAArp.arpRateClkDiv", "synth.arp.rate", 127.0f),
    w2Morphed("slotAArp.arpRange", "synth.arp.range", 127.0f),
};
consteval bool sameControls() {
    if (std::size(kSlotMorphs) != std::size(kMorphs)) return false;
    for (std::size_t i = 0; i < std::size(kMorphs); ++i)
        if (std::string_view(kSlotMorphs[i].id) != kMorphs[i].id) return false;
    return true;
}
static_assert(sameControls());
// The effects' controls that have a field here (the others of kFxMorphs get 0); FX's go to its unit.
inline constexpr Morphed kFxRate = w2Morphed("slotAFx.fxRateClkDiv", "rate", 127.0f);
inline constexpr Morphed kFxAmount = w2Morphed("slotAFx.fxAmt", "amount", 127.0f);
inline constexpr Morphed kEffectMorphs[] = {
    w2Morphed("slotAEq.eqDrive", "amp.drive", 127.0f),
    w2Morphed("slotADelay.dlyRateClkDiv", "delay.tempo", 16383.0f),
    w2Morphed("slotADelay.dlyMix", "delay.mix", 127.0f),
    w2Morphed("slotADelay.dlyFbkAmt", "delay.feedback", 127.0f),
    w2Morphed("slotAReverb.rvbAmt", "reverb.mix", 127.0f),
};
// Each slot's LEVEL, its Morphs, and its PAN, in MultiCommon.
inline constexpr nw2::Field kSlotLevels[4] = {field("common.slotLevelA"), field("common.slotLevelB"), field("common.slotLevelC"),
                                              field("common.slotLevelD")};
inline constexpr Morphed kSlotLevelMorphs[4] = {
    w2Morphed("common.slotLevelA", "level", 127.0f), w2Morphed("common.slotLevelB", "level", 127.0f),
    w2Morphed("common.slotLevelC", "level", 127.0f), w2Morphed("common.slotLevelD", "level", 127.0f)};
inline constexpr nw2::Field kSlotPans[4] = {field("common.slotPanA"), field("common.slotPanB"), field("common.slotPanC"),
                                            field("common.slotPanD")};

// Whether `f` is a Wheel, After Touch or Pedal delta the import carries.
inline bool carried(const nw2::Field& f) {
    const auto in = [&](const Morphed& m) {
        return std::string_view(m.wheel.key) == f.key || std::string_view(m.aftertouch.key) == f.key
               || std::string_view(m.pedal.key) == f.key;
    };
    return std::any_of(std::begin(kSlotMorphs), std::end(kSlotMorphs), in) || in(kFxRate) || in(kFxAmount)
           || std::any_of(std::begin(kEffectMorphs), std::end(kEffectMorphs), in);
}

// Slot `slot` of `p` into layer `l`; `played` when the program lights it, which names what it leaves
// out. Returns why the layer cannot sound, empty when it can. The layer's LEVEL and PAN are the caller's.
inline std::string importSlot(const nw2::Program& p, int slot, int l, bool played,
                              const std::function<bool(std::uint32_t, int)>& loadSample, Imported& out) {
    const std::string letter = ksynth_focus_options[l];
    const auto get = [&](const nw2::Field& f) { return p.get(nw2::ofSlot(f, slot)); };
    const auto knob = [](int v) { return float(v) / 127.0f; };
    const auto set = [&](std::string_view name, float value) { out.values.push_back({layerId(l, name), value}); };
    const auto byDefault = [&](std::string_view name) { set(name, parameter(layerId(l, name))->defaultValue); };
    const auto note = [&](std::string text) {
        if (played) out.notes.push_back(letter + ": " + std::move(text));
    };
    std::string silentWhy;

    set("on", played ? 1.0f : 0.0f);
    // the oscillator, or the sample
    const int bank = get(field("slotACommon.oscBank")), wave = get(field("slotACommon.oscWave"));
    set("mode", bank == kSampleBank ? 0.0f : 1.0f);
    if (bank == kSampleBank) {
        if (played && !loadSample(std::uint32_t(get(field("slotACommon.smpNameHash"))), l))
            silentWhy = "sample not in the library (or unreadable)";
    } else if (const auto* analog = std::find(std::begin(synth::kW2Analog), std::end(synth::kW2Analog), wave);
               (bank == kAnalogBank && analog != std::end(synth::kW2Analog)) || (bank == kTableBank && wave < synth::w2::kWaveTables)) {
        set("osc.type", float(synth::kTypeW2));
        set("osc.cat", bank == kAnalogBank ? 0.0f : 1.0f);
        set("osc.wave", float(bank == kAnalogBank ? analog - std::begin(synth::kW2Analog) : wave));
    } else if (bank == kFmBank && wave >= 0 && wave < synth::w2::kBank1Waves) {
        // its object's category; a place past the object's distinct waves has its last's words (ticket 96)
        const int object = wave / synth::w2::kFmObjectWaves;
        set("osc.type", float(synth::kTypeW2));
        set("osc.cat", float(synth::kW2FmCat + object));
        set("osc.wave", float(std::min(wave % synth::w2::kFmObjectWaves, synth::fm::kWaves[object / synth::fm::kCategories] - 1)));
    } else {
        static constexpr const char* kBanks[] = {"Analog", "FM", "Wave Tables", "bank 3"};
        silentWhy = std::string(kBanks[std::clamp(bank, 0, 3)]) + " wave " + std::to_string(wave)
                    + (bank == kAnalogBank && wave < synth::w2::kBank0Waves ? ": the firmware's silent routine" : " not ported");
    }
    set("osc.ctrl", knob(get(field("slotACommon.oscCtrl"))));
    set("osc.ctrl.wheel", float(get(field("slotACommon.oscWhlDir"))));
    set("osc.dual", float(get(field("slotACommon.oscDualMode"))));
    set("osc.tune.coarse", float(get(field("slotACommon.oscTuneCoarse")) - field("slotACommon.oscTuneCoarse").min));
    set("osc.tune.fine", float(get(field("slotACommon.oscTuneFine")) - field("slotACommon.oscTuneFine").min));
    // the mod envelope: AD or AR, onto OSC CTRL or the pitch; Off is no amount
    const int envDst = get(field("slotACommon.oscEnvDst"));
    constexpr float kEnvSteps = synth::osc_env_words::kFullSteps;
    const int envAmt = envDst == 0 ? 0 : get(field("slotACommon.oscEnvAmt"));
    set("osc.env.mode", float(synth::VoiceAdrs::kOscEnvAd + get(field("slotACommon.oscEnvMode"))));
    set("osc.env.attack", knob(get(field("slotACommon.oscEnvAtk"))));
    set("osc.env.decay", knob(get(field("slotACommon.oscEnvDcy"))));
    byDefault("osc.env.release");
    set("osc.env.amt", (float(envAmt) + kEnvSteps) / (2.0f * kEnvSteps));
    set("osc.env.pitch", envDst == 2 ? 1.0f : 0.0f);
    set("osc.env.vel", float(get(field("slotACommon.oscEnvVel"))));
    byDefault("unison");
    set("skipatk", float(get(field("slotACommon.smpFastAtk"))));

    // the amp envelope, the filter and its envelope (SUSTAIN's lists: OFF, then 0..127)
    set("attack", knob(get(field("slotAAmpEnv.ampEnvAtk"))));
    set("decay", knob(get(field("slotAAmpEnv.ampEnvDcy"))));
    set("release", knob(get(field("slotAAmpEnv.ampEnvRls"))));
    set("ampenv.sustain", float(get(field("slotAAmpEnv.ampEnvSus")) + 1));
    set("ampenv.transient", float(get(field("slotAAmpEnv.ampEnvAtkFast"))));
    set("ampenv.vel", float(get(field("slotAAmpEnv.ampEnvVel"))));
    set("filter.on", float(get(field("slotAFilter.fltEnable"))));
    set("filter.type", float(get(field("slotAFilter.fltType"))));
    set("filter.freq", knob(get(field("slotAFilter.fltFreq"))));
    set("filter.freq.wheel", float(get(field("slotAFilter.fltWhlDir"))));
    set("filter.res", knob(get(field("slotAFilter.fltRes"))));
    set("filter.kbd", float(get(field("slotAFilter.fltKbdTrk"))));
    set("filter.env", knob(get(field("slotAFilter.fltEnvAmt"))));
    set("filter.vel", float(get(field("slotAFilter.fltEnvVel"))));
    set("filter.drive", float(get(field("slotAFilter.fltDrive"))));
    set("fenv.attack", knob(get(field("slotAFilter.fltEnvAtk"))));
    set("fenv.decay", knob(get(field("slotAFilter.fltEnvDcy"))));
    set("fenv.sustain", float(get(field("slotAFilter.fltEnvSus")) + 1));
    set("fenv.release", knob(get(field("slotAFilter.fltEnvRls"))));
    set("fenv.inv", float(get(field("slotAFilter.fltEnvInv"))));
    for (const char* name : {"smpflt.on", "smpflt.type", "smpflt.freq", "smpflt.kbd", "smpflt.vel"}) byDefault(name);

    // the LFO
    set("lfo.wave", float(get(field("slotALfo.lfoWave"))));
    set("lfo.dest", float(get(field("slotALfo.lfoDst"))));
    set("lfo.rate", knob(get(field("slotALfo.lfoRateClkDiv"))));
    set("lfo.amount", knob(get(field("slotALfo.lfoAmt"))));
    set("lfo.amount.wheel", float(get(field("slotALfo.lfoWhlDir"))));
    set("lfo.mstclk", float(get(field("slotALfo.lfoClkEnable"))));

    // VIBRATO, the voice, OCTAVE SHIFT, the keyboard
    const int vib = std::clamp(get(field("slotACommon.vibratoMode")), 0, 5);
    set("vibrato", float(kVibToPanel[vib]));
    byDefault("vibrato.rate");
    set("vibrato.amount", float(get(field("slotAVibrato.vibratoAmount"))) / float(synth::AnalogSection::kVibratoAmountMax));
    byDefault("vibrato.delay");
    set("voice", float(kVoiceToPanel[std::clamp(get(field("slotACommon.voiceMode")), 0, 2)]));
    byDefault("voice.prio");
    set("glide", knob(get(field("slotACommon.glideRate"))));
    const int octave = get(field("slotACommon.octaveShift"));
    if (octave < -2 || octave > 2) note("OCTAVE SHIFT " + std::to_string(octave) + " past +-2: clamped");
    set("octave", float(std::clamp(octave, -2, 2) + 2));
    byDefault("zone");
    set("pedal.sustped", float(get(field("slotACommon.sustainEnable"))));
    set("pedal.pstick", float(get(field("slotACommon.pitchStickEnable"))));
    set("pedal.range", float(p.get(field("common.pitchStickRange"))));
    set("kb.exclude", get(field("slotACommon.kbdHoldEnable")) == 0 ? 1.0f : 0.0f);

    // the arpeggiator: no GATE mode here (StageImport.h)
    const int arpMode = get(field("slotAArp.arpMode"));
    const bool gate = arpMode == 2;
    if (gate) note("ARP GATE mode not ported: the arpeggiator off");
    set("arp.run", get(field("slotAArp.arpRun")) != 0 && !gate ? 1.0f : 0.0f);
    set("arp.mode", gate ? 0.0f : float(arpMode));
    set("arp.dir", float(get(field("slotAArp.arpPattern"))));
    set("arp.zigzag", float(get(field("slotAArp.arpZigZag"))));
    set("arp.kbsync", float(get(field("slotAArp.arpKbdSync"))));
    set("arp.rate", knob(get(field("slotAArp.arpRateClkDiv"))));
    set("arp.range", knob(get(field("slotAArp.arpRange"))));
    set("arp.pattern", 0.0f);
    set("arp.mstclk", float(get(field("slotAArp.arpClkEnable"))));

    // the effects: FX on its MOD unit, the other off; the EQ on AMP; COMP off
    const auto& fx = kFxTypes[std::clamp(get(field("slotAFx.fxType")), 0, int(std::size(kFxTypes)) - 1)];
    const bool fxOn = get(field("slotAFx.fxEnable")) != 0;
    const std::string unit = fx.mod2 ? "mod2" : "mod1", other = fx.mod2 ? "mod1" : "mod2";
    set(unit + ".on", fxOn ? 1.0f : 0.0f);
    set(unit + ".type", float(indexOf(fx.mod2 ? ksynth_mod2_type_options : ksynth_mod1_type_options, fx.panel)));
    set(unit + ".variation", 0.0f);
    set(unit + ".rate", knob(get(field("slotAFx.fxRateClkDiv"))));
    set(unit + ".amount", knob(get(field("slotAFx.fxAmt"))));
    const bool fxClock = get(field("slotAFx.fxClkEnable")) != 0;
    set("mod1.mstclk", !fx.mod2 && fxClock ? 1.0f : 0.0f);
    if (fx.mod2 && fxClock && fxOn) note("FX MST CLK on MOD 2 not ported: its RATE free");
    set(other + ".on", 0.0f);
    for (const char* name : {".type", ".variation", ".rate", ".amount"}) byDefault(other + name);
    const bool eqOn = get(field("slotAEq.eqEnable")) != 0, midBand = get(field("slotAEq.eqType")) != 0;
    const auto band = [&](const nw2::Field& f, bool used) {   // -60..60 over the knob's travel, 0 when unused
        return (float(used ? get(f) : 0) + 60.0f) / 120.0f;
    };
    set("amp.on", eqOn ? 1.0f : 0.0f);
    set("amp.type", float(indexOf(ksynth_amp_type_options, "OFF")));
    set("amp.variation", 0.0f);
    set("amp.treble", band(field("slotAEq.eqTreble"), !midBand));
    set("amp.bass", band(field("slotAEq.eqBass"), !midBand));
    set("amp.mid", band(field("slotAEq.eqMidGain"), midBand));
    set("amp.freq", (float(get(field("slotAEq.eqMidFreq"))) + 60.0f) / 120.0f);
    set("amp.drive", knob(get(field("slotAEq.eqDrive"))));
    set("comp.on", 0.0f);
    byDefault("comp.amount");
    byDefault("comp.fast");
    set("delay.on", float(get(field("slotADelay.dlyEnable"))));
    set("delay.tempo", float(get(field("slotADelay.dlyRateClkDiv"))) / 16383.0f);
    set("delay.mix", knob(get(field("slotADelay.dlyMix"))));
    set("delay.feedback", knob(get(field("slotADelay.dlyFbkAmt"))));
    set("delay.effects", float(indexOf(ksynth_delay_effects_options, kDelayEffects[std::clamp(get(field("slotADelay.dlyFbkFx")), 0, 3)])));
    set("delay.variation", float(get(field("slotADelay.dlyFbkDeep"))));
    set("delay.filter", float(indexOf(ksynth_delay_filter_options, kDelayFilters[std::clamp(get(field("slotADelay.dlyFbkFilt")), 0, 3)])));
    set("delay.pingpong", float(get(field("slotADelay.dlyFbkPingPong"))));
    set("delay.analog", float(get(field("slotADelay.dlyMode"))));
    set("delay.mstclk", float(get(field("slotADelay.dlyClkEnable"))));
    set("reverb.on", float(get(field("slotAReverb.rvbEnable"))));
    set("reverb.type", float(indexOf(ksynth_reverb_type_options, kReverbTypes[std::clamp(get(field("slotAReverb.rvbType")), 0, 4)])));
    set("reverb.variation", 0.0f);
    set("reverb.mix", knob(get(field("slotAReverb.rvbAmt"))));
    set("reverb.color", float(indexOf(ksynth_reverb_color_options, kReverbColors[std::clamp(get(field("slotAReverb.rvbColor")), 0, 2)])));
    if (get(field("slotAReverb.rvbModulate")) != 0 && get(field("slotAReverb.rvbEnable")) != 0) note("REVERB MODULATE not ported");

    // the Morphs: every control's, 0 where the slot has none
    for (std::size_t i = 0; i < std::size(kMorphs); ++i)
        importMorph(kSlotMorphs[i], layeredId(kMorphs[i].id, kSynthLayers[l]), get, out.morphs);
    const auto zero = [](const nw2::Field&) { return 0; };
    for (const auto& m : kFxMorphs) {
        const std::string id = m.id;
        const auto own = std::find_if(std::begin(kEffectMorphs), std::end(kEffectMorphs), [&](const Morphed& e) { return id == e.id; });
        if (own != std::end(kEffectMorphs)) importMorph(*own, layerId(l, id), get, out.morphs);
        else if (id == unit + "." + kFxRate.id) importMorph(kFxRate, layerId(l, id), get, out.morphs);
        else if (id == unit + "." + kFxAmount.id) importMorph(kFxAmount, layerId(l, id), get, out.morphs);
        else importMorph(m, layerId(l, id), zero, out.morphs);
    }
    int dropped = 0;   // Impulse, Velocity, and the deltas of controls without a Morph here
    for (const nw2::Field& f : nw2::kFields)
        if (std::string_view(f.key).starts_with("slotA") && std::string_view(f.key).find(".morph") != std::string_view::npos
            && !carried(f) && get(f) != 0)
            ++dropped;
    if (dropped > 0) note(std::to_string(dropped) + " MORPH" + (dropped > 1 ? "s" : "") + " not ported");
    return silentWhy;
}

}  // namespace wave2_detail

// The slots of `p` as the SYNTH section's layers, as panel values (the header's decisions). `loadSample(hash,
// layer)` loads the sample a SAMPLES slot names in that layer and says whether it could.
inline Imported importWave2(const nw2::Program& p, const std::function<bool(std::uint32_t, int)>& loadSample) {
    using nw2::field;
    Imported out;
    const int enabled = p.get(field("common.slotEnable"));
    std::vector<int> order;   // the slots, lit first
    for (const bool lit : {true, false})
        for (int s = 0; s < nw2::kSlots; ++s)
            if (((enabled >> s & 1) != 0) == lit) order.push_back(s);
    out.values.push_back({kSynthSectionParameter, 1.0f});
    out.values.push_back({kPianoSectionParameter, 0.0f});
    int focus = -1;
    for (int l = 0; l < int(std::size(kSynthLayers)); ++l) {
        const int slot = order[std::size_t(l)];
        const bool played = (enabled >> slot & 1) != 0;
        const auto silentWhy = wave2_detail::importSlot(p, slot, l, played, loadSample, out);
        out.values.push_back({import_detail::layerId(l, "level"), float(p.get(wave2_detail::kSlotLevels[slot])) / 127.0f});
        constexpr float kPan = synth::AnalogSection::kPanSteps;
        out.values.push_back({import_detail::layerId(l, "pan"), (float(p.get(wave2_detail::kSlotPans[slot])) + kPan) / (2.0f * kPan)});
        import_detail::importMorph(wave2_detail::kSlotLevelMorphs[slot], import_detail::layerId(l, "level"),
                                   [&](const nw2::Field& f) { return p.get(f); }, out.morphs);
        if (slot == p.get(field("common.slotFocus"))) focus = l;
        if (silentWhy.empty()) continue;
        import_detail::silence(out, l);
        if (played) out.notes.insert(out.notes.begin(), std::string(ksynth_focus_options[l]) + ": " + silentWhy + ": silent");
    }
    const int lit = std::popcount(unsigned(enabled & 0xF));
    if (lit > int(std::size(kSynthLayers)))
        out.notes.insert(out.notes.begin(), std::string(1, char('A' + order[3])) + ": a fourth slot, not played");
    // the section's groups, the GLOBAL flags, the focuses: the program's focused slot when a layer holds it
    out.values.push_back({kKbHoldParameter, float(p.get(field("common.kbdHold")))});
    out.values.push_back({kSynthFxGroupParameter, 0.0f});
    for (const char* g : kSynthGroupParameters) out.values.push_back({g, 0.0f});
    for (const char* g : kFxGlobalParameters) out.values.push_back({g, 0.0f});
    out.values.push_back({"fx.on", 1.0f});
    if (focus < 0) focus = 0;
    out.values.push_back({kSynthFxFocusParameter, float(focus)});
    out.values.push_back({kSynthFocusParameter, float(focus)});
    out.values.push_back({kFocusParameter, float(import_detail::indexOf(kfx_focus_options, "SYNTH"))});
    // the keyboard: no split (the Wave 2's is not read), TRANSPOSE and the Master Clock
    out.values.push_back({"split.on", 0.0f});
    if (p.get(field("common.splEnable")) != 0) out.notes.push_back("KB SPLIT not read: the whole keyboard");
    out.values.push_back({"transp.on", float(p.get(field("common.transposeEnable")))});
    constexpr nw2::Field semitones = field("common.transposeValue");
    out.values.push_back({"transp.value", float(p.get(semitones) - semitones.min)});
    constexpr nw2::Field tempo = field("common.mstClkRate");
    out.values.push_back({"clock.tempo", float(p.get(tempo) - tempo.min)});
    out.values.push_back({"clock.kbs", float(p.get(field("common.mstClkKBS")))});
    return out;
}

}  // namespace nordvst::panel
