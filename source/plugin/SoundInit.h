#pragma once
// SOUND INIT (Shift + WAVEFORM, manual p. 37): what it writes in a SYNTH layer. Read off the firmware
// (OS v1.66, its key pressed on the running image, 2026-12-15; .scratch/patch-nav/issues/16): the
// layer's sound block back to the registry's defaults (ns4::Field::def) and its Morphs to none, OSC
// UNISON and PAN with it; kSoundKept is what the press left as it was.
//
// The defaults pass through the import's mapping, so a program of defaults is all this states. What
// only this plugin has (the W2 oscillator's controls, the SAMPLES filter) takes its own default,
// ASSUMED: no firmware names it.
//
// And what a raw sample the player chooses writes (manual p. 28, SAMPLE PRESETS): the same block from
// the defaults, with the sample's own settings (patch-nav ticket 28).

#include "StageImport.h"
#include "../nsmp/map.hpp"

#include <algorithm>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace nordvst::panel {

// A layer's parameters SOUND INIT leaves alone, besides its effects and its arpeggiator.
inline constexpr std::string_view kSoundKept[] = {"on", "mode", "osc.type", "osc.cat", "osc.wave", "level", "octave", "zone",
                                                  "kb.exclude", "voice", "voice.prio", "glide", "vibrato", "vibrato.delay",
                                                  "pedal.sustped", "pedal.pstick", "pedal.range"};

// Whether SOUND INIT writes the layer's parameter `name` (`filter.freq`).
[[nodiscard]] inline bool soundInits(std::string_view name) {
    return !isFocused(name) && !name.starts_with("arp.")
           && std::find(std::begin(kSoundKept), std::end(kSoundKept), name) == std::end(kSoundKept);
}

// Layer `l`'s sound block as a program of the defaults and of `settings` holds it, its Morphs to none.
[[nodiscard]] inline Imported soundBlock(int l, std::initializer_list<std::pair<ns4::Field, int>> settings, bool groupsOff) {
    ns4::Program p;
    for (const auto& f : ns4::kFields) p.set(f, f.def);
    for (const auto& [field, value] : settings) p.set(ns4::ofLayer(field, l), value);
    Imported defaults;
    import_detail::importLayer(p, l, l, false, {}, defaults);   // unplayed: it loads no sample
    Imported out;
    if (groupsOff)
        for (int g : {kFilterGroup, kLfoGroup}) out.values.push_back({kSynthGroupParameters[g], 0.0f});
    for (const std::string_view part : kSynthLayered) {
        if (!soundInits(part.substr(std::string_view("synth.").size()))) continue;
        const auto id = layeredId(part, kSynthLayers[l]);
        const auto v = std::find_if(defaults.values.begin(), defaults.values.end(), [&](const auto& d) { return d.id == id; });
        out.values.push_back({id, v != defaults.values.end() ? v->value : parameter(id)->defaultValue});
    }
    const auto layer = import_detail::layerId(l, "").size();   // `synth.b.`
    for (const auto& m : defaults.morphs)
        if (soundInits(std::string_view(m.id).substr(layer))) out.morphs.push_back(m);
    return out;
}

// What SOUND INIT writes in layer `l`; `fm` when the layer plays an FM wave in ANALOG mode, which the
// firmware starts otherwise: the filter off, a short release, an oscillator envelope. In ANALOG FILTER's
// and the LFO's GROUP go off too; in SAMPLES they stay (the same run).
[[nodiscard]] inline Imported soundInit(int l, bool analog, bool fm) {
    if (!fm) return soundBlock(l, {}, analog);
    return soundBlock(l, {{ns4::field("synthASound.ampEnvRls"), 5}, {ns4::field("synthASound.fltEnable"), 0},
                          {ns4::field("synthASound.oscEnvRls"), 30}, {ns4::field("synthASound.oscEnvAmt"), 20}}, analog);
}

// What a sample with the settings `own` writes in layer `l` (OS v1.66, run, 2026-12-16): the filter off, no LFO, its
// envelope and vibrato rate; FILTER's and the LFO's GROUP off, the other layers as they were. OSC UNISON and
// PAN stay, which SOUND INIT writes.
[[nodiscard]] inline Imported sampleSettings(int l, const nsmp::OwnSettings& own) {
    using ns4::field;
    constexpr auto rate = field("synthASound.vibRate");
    auto out = soundBlock(l, {{field("synthASound.fltEnable"), 0}, {field("synthASound.lfoAmt"), 0},
                              {field("synthASound.ampEnvAtk"), 0},
                              {field("synthASound.ampEnvRls"), own.release}, {field("synthASound.ampEnvVel"), own.velocity},
                              {rate, own.vibratoRate.value_or(rate.def)}}, true);
    std::erase_if(out.values, [&](const auto& v) { return v.id == import_detail::layerId(l, "unison") || v.id == import_detail::layerId(l, "pan"); });
    return out;
}

}  // namespace nordvst::panel
