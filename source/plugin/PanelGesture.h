#pragma once
// What pressing or dragging a part of the panel does to the parameter behind it.
//
// Framework-free, like PanelBridge.h, and resolved from the generated table's own
// names, the way tools/emit_layout.py derives the parameters: a part whose id is a
// parameter moves it (a knob or fader drags, a cap toggles, a paddle steps); a part
// named after a list moves the list (`.select` steps on and wraps, `.up` / `.down`
// step and stop, a lamp picks its own option). Anything else is an output: the
// ladders and displays, and the lamp over a cap. The editor carries the result to
// the host as one gesture; nothing here knows JUCE. tests/panel_gesture_test.cpp.

#include "PanelLayout.h"
#include "ZoneTable.h"

#include <algorithm>
#include <cctype>
#include <functional>
#include <span>
#include <string>
#include <string_view>

namespace nordvst::panel {

enum class Action { none, drag, toggle, step, pick };

struct Gesture {
    Action action = Action::none;
    const Parameter* param = nullptr;
    int step = 0;        // Action::step: -1 or +1
    bool wrap = false;   // Action::step: past an end is the other end
    int option = 0;      // Action::pick: the option's index
};

// Mouse travel, in panel millimetres, that sweeps a knob or fader end to end:
// about a knob's height and a half, so a drag stays near the control it turns.
inline constexpr float kDragTravelMm = 30.0f;
inline constexpr float kFine = 0.1f;   // with a modifier held

[[nodiscard]] inline const Parameter* parameter(std::string_view id) {
    for (const auto& p : kParameters)
        if (id == p.id) return &p;
    return nullptr;
}

[[nodiscard]] inline const Opening* opening(std::string_view id) {
    for (const auto& o : kOpenings)
        if (id == o.id) return &o;
    return nullptr;
}

// The parameter id behind a part's id: the part itself, or for a block that edits
// the focused layer (kFocusedBlocks) the layer's own, `piano.a.mod2.rate` for
// `mod2.rate` while FX FOCUS lights PIANO and PIANO's FX layer focus is A.
[[nodiscard]] inline bool isFocused(std::string_view id) {
    const auto block = id.substr(0, id.find('.'));
    for (const char* b : kFocusedBlocks)
        if (block == b) return true;
    return false;
}
// A SYNTH part that edits the layer SYNTH FOCUS chooses (kSynthLayered), or one of its lamps:
// `synth.voice`, `synth.voice.mono` (ticket 19); a PIANO part PIANO FOCUS's (kPianoLayered).
template <std::size_t N>
[[nodiscard]] inline bool isPartOf(const char* const (&parts)[N], std::string_view id) {
    for (const std::string_view l : parts)
        if (id == l || (id.size() > l.size() && id.starts_with(l) && id[l.size()] == '.')) return true;
    return false;
}
[[nodiscard]] inline bool isSynthLayered(std::string_view id) { return isPartOf(kSynthLayered, id); }
[[nodiscard]] inline bool isPianoLayered(std::string_view id) { return isPartOf(kPianoLayered, id); }

// Part `part` of layer `layer` (`a`, `b`, `c`) of its section: `synth.b.filter.freq` for `synth.filter.freq`.
[[nodiscard]] inline std::string layeredId(std::string_view part, std::string_view layer) {
    const auto dot = part.find('.');
    return std::string(part.substr(0, dot + 1)) + std::string(layer) + std::string(part.substr(dot));
}

// Which GROUP of kSynthGroupParameters shares a SYNTH layer's parameter `name` (`filter.freq`), -1 for none:
// FILTER's has its envelope (what each shares read off the firmware, patch-nav ticket 18). What only this
// plugin has, the Wave 2's (`filter.freq.wheel`, `fenv.sustain`), goes with its knobs, ASSUMED.
enum SynthGroup { kFilterGroup, kLfoGroup, kArpGroup };
static_assert(std::size(kSynthGroupParameters) == kArpGroup + 1);
[[nodiscard]] inline int synthGroup(std::string_view name) {
    if (name.starts_with("filter.") || name.starts_with("fenv.")) return kFilterGroup;
    return name.starts_with("lfo.") ? kLfoGroup : name.starts_with("arp.") ? kArpGroup : -1;
}

// A section with layers: theirs, and its parameters (PanelLayout.h); in kFocusLayers' order, FX FOCUS's.
struct LayerSection {
    std::span<const char* const> layers;
    const char *focus, *fxFocus, *fxGroup;
};
inline constexpr LayerSection kLayerSections[] = {
    {kPianoLayers, kPianoFocusParameter, kPianoFxFocusParameter, kPianoFxGroupParameter},
    {kSynthLayers, kSynthFocusParameter, kSynthFxFocusParameter, kSynthFxGroupParameter}};
static_assert(std::size(kLayerSections) == std::size(kFocusLayers));

// The layers the focused parts edit, lower case: FX FOCUS's (`piano`, `synth`), SYNTH
// FOCUS's (`a`, `b`, `c`) and the FX layer focus's (`a`, `b`, `c`: the SYNTH layer whose
// effects FX FOCUS on SYNTH edits, ticket 21); PIANO's two (`a`, `b`), likewise.
struct Focus {
    std::string_view fx;
    std::string_view synth = "a";
    std::string_view fxSynth = "a";
    std::string_view piano = "a";
    std::string_view fxPiano = "a";
    // The program's split points, which the KB ZONE lamps read (they are program state, not a
    // parameter); the firmware's defaults until a program says otherwise.
    zones::Split split{};
    // The dark half of a blink, which a section's focused layer's lamp shows while another of its layers
    // is on too (RackGesture.h lit); the editor sets it from the clock.
    bool blinkDark = false;
    // The FX-focused layer's COMP reduces now, which the ACTIVE lamp shows (RackLayout.h Lamp::meter):
    // the audio measures it, and the editor sets it.
    bool compActive = false;
    // FOLLOW FOCUS: a layer's button takes FX FOCUS along. A setting; the editor sets it.
    bool follow = true;
    // The section the panel is on: FX FOCUS's (manual p. 48), or while FOLLOW FOCUS is off the one whose layer was
    // last chosen, which the editor sets.
    std::string_view section;
    // The list open on the MENU display, which the LIST lamps show (RackLayout.h Lamp::list):
    // "programs", "pianos", "samples", "presets.piano", "presets.synth", or empty; the editor sets it.
    std::string_view list{};
    // And the page open there, which its lamp shows (Lamp::page): "piano.info", or empty.
    std::string_view page{};
    // The pattern the SYNTH-focused layer's PATTERN was last on, which its lamp brings back: the firmware
    // holds the preset apart from its switch (kArpPtnPreset, kArpPtnEnable; pressed on OS v1.66), where
    // the panel has one list, OFF first. The editor sets it.
    int pattern = 1;
    // How bright a parameter's Morph lights its lamp, 0 for none (PanelBridge.h Morph::glow, RackLayout.h
    // Lamp::morph): a Morph is no parameter; the editor answers from the processor.
    std::function<float(const std::string&)> glow{};
    // The type of the piano in the layer PIANO FOCUS chooses, which PIANO SELECT's arrow shows: one of
    // PianoTypes.h's words, or empty for no piano; the editor reads it from the loaded piano.
    std::string_view pianoType{};
    // How many settings TIMBRE has on the piano PIANO FOCUS names, OFF included (npno::timbreCount).
    int pianoTimbres = 6;
    // And whether that piano takes SOFT RELEASE (npno::Header::softRelease).
    bool pianoSoftRelease = true;
    Focus(const char* fxLayer) : fx(fxLayer), section(fxLayer) {}
    Focus(std::string_view fxLayer, std::string_view synthLayer = "a", std::string_view fxSynthLayer = "a",
          std::string_view pianoLayer = "a", std::string_view fxPianoLayer = "a")
        : fx(fxLayer), synth(synthLayer), fxSynth(fxSynthLayer), piano(pianoLayer), fxPiano(fxPianoLayer), section(fxLayer) {}
};

// `mod2.rate` as `piano.b.mod2.rate` while FX FOCUS lights PIANO and PIANO's FX layer focus is B, as
// `synth.c.mod2.rate` while it lights SYNTH and SYNTH's is C; `synth.filter.freq` as `synth.b.filter.freq`
// while SYNTH FOCUS is B, `piano.touch` as `piano.b.touch` while PIANO FOCUS is; any other id as it is.
[[nodiscard]] inline std::string focusedId(std::string_view id, const Focus& focus) {
    if (isFocused(id))
        return layeredId(std::string(focus.fx) + "." + std::string(id), focus.fx == "synth" ? focus.fxSynth : focus.fxPiano);
    if (isSynthLayered(id)) return layeredId(id, focus.synth);
    if (isPianoLayered(id)) return layeredId(id, focus.piano);
    return std::string(id);
}

// TIMBRE: the panel lists OFF, BRIGHT, MID, SOFT, DYNO 1, DYNO 2; the firmware's kEq is 0 off, 1 soft,
// 2 mid, 3 bright, 4 dyno 1, 5 dyno 2. Swapping 1 and 3 maps either way.
inline int timbreSwap(int value) { return value == 1 || value == 3 ? 4 - value : value; }

// The index of the option of `list` named `name` (lower case, `_` for a space),
// or -1: how a lamp's or a picking cap's last name reads.
[[nodiscard]] inline int optionNamed(const Parameter& list, std::string_view name) {
    for (int i = 0; i < list.optionCount; ++i) {
        std::string option = list.options[i];
        std::replace(option.begin(), option.end(), ' ', '_');
        std::transform(option.begin(), option.end(), option.begin(),
                       [](unsigned char ch) { return char(std::tolower(ch)); });
        if (option == name) return i;
    }
    return -1;
}

// **Nord's encoding of a name with no lamp**: printed between two lamps, it is
// chosen when both light (DELAY's FLAM lights CHOR and VIBE, BP both filters).
// Whether the lamp of option `lamp` of `list` shows option `index`: its own, or a
// lampless neighbour whose other neighbour has a lamp too. `stem` is the list's
// part id, `delay.effects`, under which a lamp is `<stem>.<name>`.
[[nodiscard]] inline bool lampShows(std::string_view stem, const Parameter& list, int lamp, int index) {
    if (index == lamp) return true;
    if (index != lamp - 1 && index != lamp + 1) return false;
    const auto hasLamp = [&](int i) {
        if (i < 0 || i >= list.optionCount) return false;
        for (const auto& o : kOpenings) {
            const std::string_view id = o.id;
            if (o.kind == Kind::lamp && id.size() > stem.size() && id.starts_with(stem) && id[stem.size()] == '.'
                && optionNamed(list, id.substr(stem.size() + 1)) == i)
                return true;
        }
        return false;
    };
    return !hasLamp(index) && hasLamp(index - 1) && hasLamp(index + 1);
}

// The parameter a dial moves while a cap is on (kDialContexts): `synth.attack`
// moves `synth.osc.type` while WAVEFORM SELECT is lit. `litCap` is the cap that
// is on, or empty; any other id comes back as it is. A context's dial with no
// parameter (PITCH / SMP's third) comes back empty: it moves nothing.
[[nodiscard]] inline std::string_view dialedId(std::string_view id, std::string_view litCap) {
    for (const auto& c : kDialContexts)
        if (litCap == c.cap && id == c.dial) return c.param != nullptr ? c.param : std::string_view{};
    return id;
}

// What pressing `part` does; `along` is where, 0 at its top to 1 at its bottom,
// `focus` the layers FX FOCUS and SYNTH FOCUS choose, and `litCap` the cap that
// takes over the display's dials, if one is on (dialedId).
[[nodiscard]] inline Gesture gestureFor(const Opening& part, float along, const Focus& focus,
                                       std::string_view litCap = {}) {
    const std::string full = focusedId(dialedId(part.id, litCap), focus);
    std::string_view id = full;
    if (part.kind == Kind::display || part.kind == Kind::ladder) return {};
    if (part.kind != Kind::lamp) {
        if (const auto* p = parameter(id)) {
            switch (p->kind) {
            case ParamKind::level: return {Action::drag, p};
            case ParamKind::toggle: return {Action::toggle, p};
            case ParamKind::choice:
                // a knob turns through the list (a dial that picks WAVE); a paddle
                // steps, its upper half back
                if (part.kind == Kind::knob) return {Action::drag, p};
                return {Action::step, p, along < 0.5f ? -1 : 1, true};
            }
        }
    }
    // a cap that picks one name of a list: `fx.focus.piano.pick`
    const bool picks = id.ends_with(".pick");
    if (picks) id.remove_suffix(5);
    const auto cut = id.rfind('.');
    if (cut == std::string_view::npos) return {};
    const auto* list = parameter(id.substr(0, cut));
    if (list == nullptr || list->kind != ParamKind::choice) return {};
    const auto leaf = id.substr(cut + 1);
    if (part.kind == Kind::lamp || picks) {   // a lamp or a picking cap is one of the names
        const int option = optionNamed(*list, leaf);
        if (option < 0) return {};
        return {Action::pick, list, 0, false, option};
    }
    if (leaf == "select") return {Action::step, list, 1, true};
    if (leaf == "up") return {Action::step, list, 1, false};
    if (leaf == "down") return {Action::step, list, -1, false};
    return {};
}

// `index` moved by `step` among `count` options.
[[nodiscard]] inline int stepped(int index, int count, int step, bool wrap) {
    const int next = index + step;
    if (wrap) return (next % count + count) % count;
    return std::clamp(next, 0, count - 1);
}

// A level after a drag of `upMm` millimetres upward (negative: down).
[[nodiscard]] inline float dragged(float value, float upMm, bool fine) {
    return std::clamp(value + upMm / kDragTravelMm * (fine ? kFine : 1.0f), 0.0f, 1.0f);
}

}  // namespace nordvst::panel