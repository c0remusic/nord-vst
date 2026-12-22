#pragma once
// What the Blender rack's parts show and do (the plugin's panel since 2026-11-30):
// framework-free, like PanelGesture.h, so tests/rack_gesture_test.cpp can drive it.
//
// RackLayout.h (tools/emit_rack.py) places every part and names what it moves. Here,
// from the parameters' current values:
// - which parameter a part moves now: `@mod1.rate` is the layer FX FOCUS lights, and
//   the three dials under the SYNTH display follow the cap that has them
//   (kDialContexts), the amp envelope's when no cap is lit;
// - whether a lamp is lit, and which arrow of a selector;
// - what a press changes: a list of edits, each a parameter and its new raw value (a
//   list's option index, a toggle's 0 or 1), which the editor hands to the host.

#include "KnobTexts.h"
#include "PanelGesture.h"
#include "PanelLayout.h"
#include "RackLayout.h"
#include "../fx/delay.h"
#include "../fx/master_clock.h"
#include "../fx/mod1.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace nordvst::rack {

// The raw value of a parameter: a list's option index, a toggle's 0 or 1, a level 0..1.
using Values = std::function<float(std::string_view)>;

struct Edit {
    std::string param;
    float raw;
    bool operator==(const Edit&) const = default;
};

// A part's parameter for the focused layers (panel::focusedId).
[[nodiscard]] inline std::string resolved(const char* param, const panel::Focus& focus) {
    return param == nullptr ? std::string() : panel::focusedId(param, focus);
}

// The parts kDialContexts names for the three dials under the SYNTH display.
inline constexpr const char* kDialParts[3] = {"synth.attack", "synth.decay", "synth.release"};

// The cap that has the display's dials, or empty (the amp envelope's).
[[nodiscard]] inline std::string litCap(const Values& value) {
    for (const auto& c : panel::kDialContexts)
        if (value(c.cap) > 0.5f) return c.cap;
    return {};
}

// What dial 0..2 moves now; empty when it moves nothing in this context.
[[nodiscard]] inline std::string dialParam(int dial, std::string_view cap) {
    return std::string(panel::dialedId(kDialParts[dial], cap));
}

// The head of the pages `cap` belongs to (kDialPages): `synth.fenv` for `synth.w2.fenv`, "none"
// for the amp's (an empty cap); `cap` itself when it has no pages.
[[nodiscard]] inline std::string pageHead(std::string_view cap) {
    const std::string_view page = cap.empty() ? "none" : cap;
    for (const auto& p : panel::kDialPages)
        if (page == p.page) return p.head;
    return std::string(page);
}

// The page a press of cap `head` lights while `cap` is lit: the next of its pages when one of
// them is lit, else its first ("none": no cap).
[[nodiscard]] inline std::string_view nextPage(std::string_view head, std::string_view cap) {
    if (pageHead(cap) != head) return head;
    const std::string_view lit = cap.empty() ? "none" : cap;
    std::string_view first;
    bool take = false;
    for (const auto& p : panel::kDialPages) {
        if (head != p.head) continue;
        if (first.empty()) first = p.page;
        if (take) return p.page;
        take = lit == p.page;
    }
    return first;
}

[[nodiscard]] inline int optionIndex(std::string_view param, const char* name) {
    const auto* p = panel::parameter(param);
    if (p == nullptr || name == nullptr) return -1;
    for (int i = 0; i < p->optionCount; ++i)
        if (name == std::string_view(p->options[i])) return i;
    return -1;
}

// A KB ZONE lamp's zone, 0..3 (its option names "1".."4"), and the lamps the
// layer's code `p` lights under the program's split.
[[nodiscard]] inline int kbZoneLamp(const LampPart& lamp) { return lamp.options[0][0] - '1'; }
[[nodiscard]] inline int kbZoneLamps(const std::string& p, const Values& value, const panel::Focus& focus) {
    return zones::lamps(int(value(p) + 0.5f), focus.split, value("split.on") > 0.5f);
}

// A layer by its ON, `synth.c.on`: its section (kFocusLayers' order) and its place there; section -1 for
// any other id.
struct LayerAt {
    int section = -1, layer = 0;
};
[[nodiscard]] inline std::string onOf(LayerAt at) {
    return panel::layeredId(std::string(panel::kFocusLayers[at.section]) + ".on", panel::kLayerSections[at.section].layers[std::size_t(at.layer)]);
}
// A section's ON.
[[nodiscard]] inline const char* sectionOn(int section) { return section == 0 ? panel::kPianoSectionParameter : panel::kSynthSectionParameter; }
[[nodiscard]] inline LayerAt layerAt(std::string_view on) {
    for (int s = 0; s < int(std::size(panel::kLayerSections)); ++s)
        for (int l = 0; l < int(panel::kLayerSections[s].layers.size()); ++l)
            if (on == onOf({s, l})) return {s, l};
    return {};
}

// How many layers of a section play, none with its ON off: the focused one's lamp blinks when more than one.
[[nodiscard]] inline int layersOn(int section, const Values& value) {
    int on = 0;
    if (value(sectionOn(section)) <= 0.5f) return on;
    for (int l = 0; l < int(panel::kLayerSections[section].layers.size()); ++l) on += value(onOf({section, l})) > 0.5f;
    return on;
}
// Whether a lamp blinks now.
[[nodiscard]] inline bool blinking(const Values& value) {
    for (int s = 0; s < int(std::size(panel::kLayerSections)); ++s)
        if (layersOn(s, value) > 1) return true;
    return false;
}

// Where choice `p` stands: its option's index; TIMBRE's, the setting the focused piano takes the stored one
// for (Focus::pianoTimbres), which is what it plays.
[[nodiscard]] inline int optionNow(const std::string& p, const Values& value, const panel::Focus& focus) {
    const int now = int(value(p) + 0.5f);
    return p.ends_with(".timbre") ? panel::timbreSwap(panel::timbreSwap(now) % focus.pianoTimbres) : now;
}

// Whether choice `p`, at option `now`, is on one of the lamp's options.
[[nodiscard]] inline bool onOption(const LampPart& lamp, const std::string& p, int now) {
    for (int i = 0; i < lamp.optionCount; ++i)
        if (optionIndex(p, lamp.options[i]) == now) return true;
    return false;
}

// Whether a `typed` lamp's word is the one its unit's TYPE gives VARIATION `p`: PED for WAH and PUMP, none
// for AMP's filters.
[[nodiscard]] inline bool typeNamesIt(const LampPart& lamp, const std::string& p, const Values& value) {
    const std::string type = p.substr(0, p.rfind('.')) + ".type";
    return onOption(lamp, type, int(value(type) + 0.5f));
}

// Whether MOD 1 `unit` (`synth.b.mod1`) plays a type the Master Clock moves. On another, MST CLK keeps its
// stored value and its lamp is dark, as the Stage 4's (OS v1.66's LED, run 2026-12-16).
[[nodiscard]] inline bool onClock(const std::string& unit, const Values& value) {
    return fx::Mod1::onClock(fx::Mod2::type(int(value(unit + ".type")), value(unit + ".variation") > 0.5f));
}
[[nodiscard]] inline bool idle(const std::string& p, const Values& value) {
    return p.ends_with(".mod1.mstclk") && !onClock(p.substr(0, p.rfind('.')), value);
}

[[nodiscard]] inline bool lit(const LampPart& lamp, const Values& value, const panel::Focus& focus) {
    const std::string p = resolved(lamp.param, focus);
    switch (lamp.kind) {
    case Lamp::none:
    case Lamp::action: return false;
    case Lamp::morph: return focus.glow && focus.glow(p) > 0.0f;
    case Lamp::on: return value(p) > 0.5f && !idle(p, value);
    case Lamp::typed: return value(p) > 0.5f && typeNamesIt(lamp, p, value);
    case Lamp::show:   // with an option, a level off 0 (from its first step of 127) while that toggle is on
        if (p.ends_with(".soft_rel") && !focus.pianoSoftRelease) return false;
        if (lamp.optionCount == 0) return value(p) > 0.5f;
        return value(p) >= 0.5f / 127.0f && value(resolved(lamp.options[0], focus)) > 0.5f;
    case Lamp::meter: return focus.compActive;
    case Lamp::layer:   // dark with its section's; the focused layer blinks only beside another one
        if (value(p) <= 0.5f || value(sectionOn(layerAt(p).section)) <= 0.5f) return false;
        return !focus.blinkDark || (p != panel::layeredId("synth.on", focus.synth) && p != panel::layeredId("piano.on", focus.piano))
               || layersOn(layerAt(p).section, value) < 2;
    case Lamp::fxlayer:   // FX FOCUS on its section, and GROUP lights every layer's, else the focused one's
        for (std::size_t s = 0; s < std::size(panel::kLayerSections); ++s) {
            if (p != panel::kLayerSections[s].fxFocus) continue;
            if (focus.fx != panel::kFocusLayers[s]) return false;
            if (value(panel::kLayerSections[s].fxGroup) > 0.5f) return true;
        }
        [[fallthrough]];
    case Lamp::option:
    case Lamp::pick:
    case Lamp::step:
    case Lamp::zone: return onOption(lamp, p, optionNow(p, value, focus));
    case Lamp::split: return zones::active(focus.split, value(p) > 0.5f)[std::size_t(kbZoneLamp(lamp))];
    case Lamp::kbzone:
        return (kbZoneLamps(p, value, focus) >> kbZoneLamp(lamp)) & 1;
    case Lamp::context: {
        return pageHead(litCap(value)) == lamp.param;   // the cap's own lamp, on any of its pages
    }
    case Lamp::follow: return focus.follow;
    case Lamp::list: return focus.list == lamp.param;
    case Lamp::page: return focus.page == lamp.param;
    }
    return false;
}

// How bright it is, 0 to 1: a Morph's follows it, any other is dark or full.
[[nodiscard]] inline float glow(const LampPart& lamp, const Values& value, const panel::Focus& focus) {
    if (lamp.kind == Lamp::morph) return focus.glow ? focus.glow(resolved(lamp.param, focus)) : 0.0f;
    return lit(lamp, value, focus) ? 1.0f : 0.0f;
}

// A level ladder is its layer's peak meter (the user's decision of 2026-12-15; the Stage 4's shows the
// fader's value, manual p. 39). Scale and fall are this project's choice, no firmware's: kLadderStepDb
// a segment, the top one lit from a step under full scale, and a fall of kLadderFallDb a second after
// an instant rise. A segment goes dark kLadderHoldDb under the level that lights it: a steady sound
// falls up to 0.9 dB between two blocks of 2048 frames at 44.1 kHz, and would blink it.
inline constexpr float kLadderStepDb = 5.0f, kLadderFallDb = 20.0f, kLadderHoldDb = 1.0f;
inline constexpr float kLadderSilenceDb = -100.0f;
// What a ladder of `count` segments lights at `db` (dBFS), `was` of them lit before.
[[nodiscard]] inline int ladderLit(float db, int count, int was = 0) {
    const auto at = [count](float level) {
        return int(std::clamp(std::floor(level / kLadderStepDb) + float(count + 1), 0.0f, float(count)));
    };
    return std::max(at(db), std::min(was, at(db + kLadderHoldDb)));
}
// The level held `seconds` after `held`, the highest sample since being `peak`: from kLadderSilenceDb
// to 0, so a clipped peak falls from the top at once.
[[nodiscard]] inline float ladderFall(float held, float peak, float seconds) {
    const float db = std::clamp(20.0f * std::log10(peak), kLadderSilenceDb, 0.0f);   // -inf at 0
    return std::max(db, held - kLadderFallDb * seconds);
}

// COMP's ACTIVE lights from 1 dB of reduction and stays lit kCompActiveHoldMs after the last, so that the
// frames between two audio blocks do not blink it. ASSUMED, both: the manual does not name the lamp, and neither its
// threshold nor a read-back from the DSP was found in nd-matrix-1's firmware notes.
inline constexpr float kCompActiveReduction = 1.0f - 0.8912509f;   // 1 - 10^(-1 / 20)
inline constexpr unsigned kCompActiveHoldMs = 100;

// PIANO SELECT's arrows: a piano's type is its file's, and no parameter holds it.
[[nodiscard]] inline bool pianoTypeArrow(const Arrow& arrow) { return std::string_view(kSelectors[arrow.selector].param) == "piano.select"; }

[[nodiscard]] inline bool arrowLit(const Arrow& arrow, const Values& value, const panel::Focus& focus) {
    if (pianoTypeArrow(arrow)) return focus.pianoType == arrow.option;
    const std::string p = resolved(kSelectors[arrow.selector].param, focus);
    return arrow.option != nullptr && optionIndex(p, arrow.option) == int(value(p) + 0.5f);
}

// The caps that give the display's dials to a context, once each.
[[nodiscard]] inline std::vector<std::string> dialCaps() {
    std::vector<std::string> caps;
    for (const auto& c : panel::kDialContexts)
        if (caps.empty() || caps.back() != c.cap) caps.emplace_back(c.cap);
    return caps;
}

// A press of layer `p`'s button (`p` its ON) focuses that layer: its section's controls edit it,
// and FX FOCUS follows onto it, as the Stage 4's FX FOCUS follows the last layer pressed (ticket 21,
// the user's decision 2), unless FOLLOW FOCUS is off (`follow`). The press leaves ON alone; the hardware
// turns a layer off by holding its button (manual p. 27, quoted second-hand), and the plugin flips ON on
// a hold (hold()). With its section off the press turns on too (wake()).
[[nodiscard]] inline std::vector<Edit> layerFocus(std::string_view p, bool follow) {
    const auto at = layerAt(p);
    if (at.section < 0) return {};
    const auto& s = panel::kLayerSections[at.section];
    if (!follow) return {{s.focus, float(at.layer)}};
    return {{s.focus, float(at.layer)}, {panel::kFocusParameter, float(at.section)}, {s.fxFocus, float(at.layer)}};
}

// Layer `at` turned on with its section, which was off: alone, whichever of its layers were set on, and focused
// (SYNTH's read off the firmware, OS v1.66, PIANO's ASSUMED: docs/references.md, "PIANO ON and SYNTH ON"). The
// section after its layers, so that no other one sounds on the way.
[[nodiscard]] inline std::vector<Edit> wake(LayerAt at, bool follow) {
    std::vector<Edit> edits;
    for (int l = 0; l < int(panel::kLayerSections[at.section].layers.size()); ++l) edits.push_back({onOf({at.section, l}), l == at.layer ? 1.0f : 0.0f});
    edits.push_back({sectionOn(at.section), 1.0f});
    for (const auto& e : layerFocus(onOf(at), follow)) edits.push_back(e);
    return edits;
}

// Whether pressing `button` does that: a layer's, its section off. Holding it on then flips nothing back.
[[nodiscard]] inline bool wakes(const ButtonPart& button, const Values& value) {
    return button.action == Button::layer && value(sectionOn(layerAt(button.param).section)) <= 0.5f;
}

// Lighting cap `on` (its context takes the display's dials) puts the others out, as the hardware's
// buttons do; "none" (the AMP's ENVELOPE) puts them all out.
[[nodiscard]] inline std::vector<Edit> lightCap(std::string_view on) {
    std::vector<Edit> edits;
    for (const auto& cap : dialCaps()) edits.push_back({cap, cap == on ? 1.0f : 0.0f});
    return edits;
}

// The ON of the unit GLOBAL flag `global` is of: `mod1.on` for `fx.global.mod1`.
[[nodiscard]] inline std::string unitOn(std::string_view global) {
    return std::string(global.substr(std::string_view("fx.global.").size())) + ".on";
}

// The GLOBAL flag of the unit whose ON `button` is (`mod1.on`: fx.global.mod1), or null.
[[nodiscard]] inline const char* globalOf(const ButtonPart& button) {
    if (button.action != Button::toggle || button.param == nullptr) return nullptr;
    for (const char* g : panel::kFxGlobalParameters)
        if (unitOn(g) == button.param) return g;
    return nullptr;
}

// Choice `p` a step on, round to its first option after the last; nothing when it has none.
[[nodiscard]] inline std::vector<Edit> stepOn(const std::string& p, const Values& value) {
    const auto* spec = panel::parameter(p);
    if (spec == nullptr || spec->optionCount == 0) return {};
    return {{p, float(panel::stepped(int(value(p) + 0.5f), spec->optionCount, 1, true))}};
}

// MORPH ASSIGN's keys, in MorphSource's order (PanelBridge.h): bit i of a set of sources is key i's.
// `name` is the firmware's, of its MORPH ... ASSIGN screens.
struct MorphKey { const char* param; const char* name; };
inline constexpr MorphKey kMorphKeys[] = {{"morph.wheel", "Wheel"}, {"morph.at", "A.Touch"}, {"morph.ctrlped", "Pedal"}};

// The sources whose key is lit, which a click on CLEAR MORPH clears (the Stage 4's Shift + a key
// clears one; a mouse has the words under the three).
[[nodiscard]] inline int litMorphs(const Values& value) {
    int sources = 0;
    for (int i = 0; i < int(std::size(kMorphKeys)); ++i) sources |= int(value(kMorphKeys[i].param) > 0.5f) << i;
    return sources;
}

// The edits that leave source `one` (a set of one, or 0) alone lit: the firmware assigns one at a time.
[[nodiscard]] inline std::vector<Edit> lightMorph(int one, const Values& value) {
    std::vector<Edit> edits;
    const int now = litMorphs(value);
    for (int i = 0; i < int(std::size(kMorphKeys)); ++i)
        if ((now ^ one) >> i & 1) edits.push_back({kMorphKeys[i].param, float(one >> i & 1)});
    return edits;
}

// The source of MORPH ASSIGN key `button`, as a set of one; none for any other button.
[[nodiscard]] inline int morphKey(const ButtonPart& button) {
    if (button.param == nullptr) return 0;
    for (int i = 0; i < int(std::size(kMorphKeys)); ++i)
        if (button.param == std::string_view(kMorphKeys[i].param)) return 1 << i;
    return 0;
}

// Whether `button` is one of OCTAVE SHIFT's, whose Shift function is KB ZONE (manual pp. 23, 27).
[[nodiscard]] inline bool octaveKey(const ButtonPart& button) { return button.action == Button::down || button.action == Button::up; }

// What pressing `button` changes; `shift` held, a unit's ON flips its GLOBAL instead (Shift + ON, manual
// p. 48), DELAY's TAP/SET its ANALOG, and OCTAVE SHIFT's keys step KB ZONE. With SPLIT off the first such press
// turns it on and leaves the zone (OS v1.66, run 2026-12-17).
[[nodiscard]] inline std::vector<Edit> press(const ButtonPart& button, const Values& value, const panel::Focus& focus,
                                             bool shift = false) {
    if (const char* g = shift ? globalOf(button) : nullptr) return {{g, value(g) > 0.5f ? 0.0f : 1.0f}};
    const std::string p = resolved(button.param, focus);
    if (shift && octaveKey(button)) {
        if (value("split.on") <= 0.5f) return {{"split.on", 1.0f}};
        const std::string zone = p.substr(0, p.rfind('.')) + ".zone";
        return {{zone, float(zones::stepped(int(value(zone) + 0.5f), focus.split, button.action == Button::up ? 1 : -1))}};
    }
    const auto* spec = panel::parameter(p);
    const int count = spec != nullptr ? spec->optionCount : 0;
    const int now = int(value(p) + 0.5f);
    switch (button.action) {
    case Button::none:
    case Button::pageBack:
    case Button::pageOn:
    case Button::clock:
    case Button::list:
    case Button::pianotype:
    case Button::follow:
    case Button::store: return {};
    case Button::tap:
        if (!shift) return {};
        [[fallthrough]];
    case Button::toggle: return {{p, value(p) > 0.5f ? 0.0f : 1.0f}};
    case Button::layer: return wakes(button, value) ? wake(layerAt(p), focus.follow) : layerFocus(p, focus.follow);
    case Button::step: {
        if (p.ends_with(".timbre")) {   // in the firmware's order, over what the piano has
            if (focus.pianoTimbres < 2) return {};
            return {{p, float(panel::timbreSwap((panel::timbreSwap(optionNow(p, value, focus)) + 1) % focus.pianoTimbres))}};
        }
        auto edits = button.param2 != nullptr ? lightCap(button.param2) : std::vector<Edit>{};
        for (const auto& e : stepOn(p, value)) edits.push_back(e);
        return edits;
    }
    case Button::down: return {{p, float(now > 0 ? now - 1 : 0)}};
    case Button::up: return {{p, float(now + 1 < count ? now + 1 : now)}};
    case Button::pick: {
        const int option = optionIndex(p, button.option);
        // FX FOCUS's key on its section already, FOLLOW FOCUS off: the next layer's effects, whether it is on or
        // not; a GROUP has one set of them (0xC0178600, OS v1.66, run 2026-12-22)
        if (!focus.follow && p == panel::kFocusParameter && option == now) {
            const auto& s = panel::kLayerSections[option];
            if (value(s.fxGroup) > 0.5f) return {};
            return stepOn(s.fxFocus, value);
        }
        return {{p, float(option)}};
    }
    case Button::count: {
        const std::string q = resolved(button.param2, focus);
        const int bits = ((value(p) > 0.5f) ? 1 : 0) | ((value(q) > 0.5f) ? 2 : 0);
        // ACOUSTICS' key steps over SOFT REL on a piano that takes none
        const int next = focus.pianoSoftRelease ? (bits + 1) % 4 : (bits & 2) ^ 2;
        return {{p, float(next & 1)}, {q, float((next >> 1) & 1)}};
    }
    case Button::context: return lightCap(nextPage(p, litCap(value)));   // pressed again: its next page
    }
    return {};
}

// ALL FX OFF: every unit off in the layer FX FOCUS lights; in every layer of its section while its
// GROUP is on, and a GLOBAL unit's in every layer. Knobs, GROUP and GLOBAL stay (read off the firmware,
// OS v1.66, 2026-12-15; .scratch/patch-nav/issues/16). Each layer is named, though the processor shares an
// edit under GROUP and GLOBAL: a program loads its layers as stored, and where the focused one's unit
// is off already, nothing changes and nothing is shared.
[[nodiscard]] inline std::vector<Edit> allFxOff(const Values& value, const panel::Focus& focus) {
    std::vector<Edit> edits;
    for (const char* g : panel::kFxGlobalParameters) {
        const std::string on = unitOn(g);
        const bool global = value(g) > 0.5f;
        for (std::size_t s = 0; s < std::size(panel::kLayerSections); ++s) {
            const std::string_view section = panel::kFocusLayers[s];
            if (!global && section != focus.fx) continue;
            if (!global && value(panel::kLayerSections[s].fxGroup) <= 0.5f) {
                edits.push_back({panel::focusedId(on, focus), 0.0f});
                continue;
            }
            for (const char* l : panel::kLayerSections[s].layers)
                edits.push_back({panel::layeredId(std::string(section) + "." + on, l), 0.0f});
        }
    }
    return edits;
}

// FOLLOW FOCUS turned on: in each section the effects shown go to the layer its panel is on, and FX FOCUS to a
// section that is on. None with both off, where the key does nothing (0xC0178600, OS v1.66, run 2026-12-22).
[[nodiscard]] inline std::vector<Edit> followed(const Values& value) {
    const auto on = [&](int s) { return value(sectionOn(s)) > 0.5f; };
    int section = int(value(panel::kFocusParameter) + 0.5f);
    for (int s = 0; s < int(std::size(panel::kLayerSections)) && !on(section); ++s) section = s;
    if (!on(section)) return {};
    std::vector<Edit> edits{{panel::kFocusParameter, float(section)}};
    for (const auto& s : panel::kLayerSections) edits.push_back({s.fxFocus, value(s.focus)});
    return edits;
}

// How long a button is held before hold() acts, in milliseconds.
inline constexpr int kHoldMs = 500;

// The page holding `button` down opens on the MENU display: SPLIT's KEYBOARD SPLIT and TRANSP's TRANSPOSE
// (manual pp. 39, 40); none for any other button.
[[nodiscard]] inline std::string_view heldPage(const ButtonPart& button) {
    const std::string_view param = button.param != nullptr ? button.param : "";
    return param == "split.on" ? "split" : param == "transp.on" ? "transpose" : "";
}

// What holding `button` down kHoldMs changes: a PIANO or SYNTH layer's button flips its ON; SPLIT's and
// TRANSP's, whose press flipped it, leaves it on, with its page to set it; nothing for any other button.
[[nodiscard]] inline std::vector<Edit> hold(const ButtonPart& button, const Values& value, const panel::Focus& focus) {
    if (!heldPage(button).empty()) return {{button.param, 1.0f}};
    if (button.action != Button::layer) return {};
    const std::string p = resolved(button.param, focus);
    return {{p, value(p) > 0.5f ? 0.0f : 1.0f}};
}

// Holding a lamp, or its name: PSTICK/RNG's, the list of its ranges (manual p. 28) with PSTICK left on, as
// SPLIT's key. The Stage 4 holds Shift + the layer's key, which here turns the layer on or off.
[[nodiscard]] inline std::string_view heldPage(const LampPart& lamp) {
    return lamp.kind == Lamp::on && lamp.param == std::string_view("synth.pedal.pstick") ? "bend" : "";
}
[[nodiscard]] inline std::vector<Edit> hold(const LampPart& lamp, const Values&, const panel::Focus& focus) {
    return heldPage(lamp).empty() ? std::vector<Edit>{} : std::vector<Edit>{{resolved(lamp.param, focus), 1.0f}};
}

// What clicking a lamp changes: a Shift function's lamp flips its toggle, a lamp that
// names an option picks it.
[[nodiscard]] inline std::vector<Edit> click(const LampPart& lamp, const Values& value, const panel::Focus& focus) {
    const std::string p = resolved(lamp.param, focus);
    if (lamp.kind == Lamp::typed) return typeNamesIt(lamp, p, value) ? std::vector<Edit>{{p, value(p) > 0.5f ? 0.0f : 1.0f}} : std::vector<Edit>{};
    if (lamp.kind == Lamp::on) {
        if (idle(p, value)) return {};
        const bool on = value(p) > 0.5f;
        auto edits = !on && lamp.optionCount > 0 ? lightCap(lamp.options[0]) : std::vector<Edit>{};
        const bool pattern = lamp.param == std::string_view("synth.arp.pattern");
        edits.push_back({p, on ? 0.0f : pattern ? float(focus.pattern) : 1.0f});
        return edits;
    }
    if (lamp.kind == Lamp::action && lamp.param == std::string_view("fx.off")) return allFxOff(value, focus);
    if (lamp.kind == Lamp::step) return stepOn(p, value);
    if (lamp.kind == Lamp::context) return lightCap(nextPage(lamp.param, litCap(value)));   // as its cap's press
    if (lamp.kind == Lamp::pick) return {{p, float(optionIndex(p, lamp.options[0]))}};
    if (lamp.kind == Lamp::zone) return {{p, lit(lamp, value, focus) ? 0.0f : float(optionIndex(p, lamp.options[0]))}};
    if (lamp.kind == Lamp::kbzone) {
        // ASSUMED gesture, beside the Stage 4's own (Shift + OCTAVE SHIFT's keys, press()):
        // zone u alone, the code covering only zone u with all points active; the only lit lamp
        // clicked again gives the whole keyboard. With SPLIT off the lamps are dark and a click
        // changes nothing it could show.
        if (value("split.on") <= 0.5f) return {};
        const int u = kbZoneLamp(lamp);
        const bool alone = kbZoneLamps(p, value, focus) == (1 << u);
        return {{p, float(alone ? zones::kWholeKeyboard : zones::aloneCode(u))}};
    }
    return {};
}

// Where a fader's cap stands: its parameter's level along its travel, or where it is
// drawn when it moves nothing.
[[nodiscard]] inline float faderY(const Fader& f, const Values& value, const panel::Focus& focus) {
    return f.param != nullptr ? f.bottom - value(resolved(f.param, focus)) * (f.bottom - f.top) : f.y;
}

// What the MENU display names while a knob or a fader turns, under the program, as the Stage 4's Program
// display does for every control (manual p. 12, "parameter hints"): the firmware's name and text for its
// place (KnobTexts.h), or its subdivision of the Master Clock while its MST CLK is lit (manual pp. 36, 51).
// OCTAVE SHIFT and GLOBAL at each press of their keys. Nothing for a display's dial, whose page shows its value.
inline constexpr unsigned kHintMs = 1500;   // how long it stays after the last move; ASSUMED: the Stage 4's was not timed
struct Hint {
    std::string label, value;
    std::optional<int> slider{};   // the value again on a slider of -6 to +6, OCTAVE SHIFT's
    bool operator==(const Hint&) const = default;
};
[[nodiscard]] inline std::optional<Hint> knobHint(const std::string& param, const Values& value) {
    namespace law = fx::clock_law;
    const std::string unit = param.substr(0, param.rfind('.') + 1);
    const auto clocked = [&] { return value(unit + "mstclk") > 0.5f; };
    const auto at = [&](int top) { return int(std::lround(value(param) * float(top))); };
    if (param.starts_with("fx.global.")) {   // the firmware's words (OS v1.66, run 2026-12-16); it has no GLOBAL on the first three
        constexpr const char* kUnits[] = {"Mod 1", "Mod 2", "Amp", "Compressor", "Delay", "Reverb"};   // kFxGlobalParameters' order
        static_assert(std::size(kUnits) == std::size(panel::kFxGlobalParameters));
        const auto* found = std::find(std::begin(panel::kFxGlobalParameters), std::end(panel::kFxGlobalParameters), param);
        return Hint{std::string(kUnits[found - std::begin(panel::kFxGlobalParameters)]) + " Global", value(param) > 0.5f ? "On" : "Off"};
    }
    if (param.ends_with(".octave")) {
        const int by = int(value(param) + 0.5f) - 2;   // the list is -2 to +2
        return Hint{"Octave Shift", (by > 0 ? "+" : "") + std::to_string(by), by};
    }
    if (param.ends_with(".delay.tempo")) {
        const int v = at(fx::delay_law::kMaxRate);
        return Hint{"Delay Tempo", clocked() ? fx::delay_law::kDivisionNames[fx::delay_law::division(v)]
                                             : std::to_string(std::lround(fx::delay_law::index(v))) + " ms"};
    }
    if (param.ends_with(".arp.rate") && clocked())
        return Hint{"Arpeggiator Rate", law::kArpNames[law::division(at(127), law::kArpDivisions)]};
    if (param.ends_with(".lfo.rate") && clocked())
        return Hint{"LFO Rate", law::kNames[law::division(at(127), law::kLfoDivisions)]};
    if (param.ends_with(".mod1.rate") && clocked() && onClock(param.substr(0, param.rfind('.')), value))
        return Hint{"Mod 1 Rate", law::kNames[law::division(at(127), law::kMod1Divisions)]};
    // KnobTexts.h names a control by the end of our id, with a setting that makes it another one
    const auto is = [&](const char* list, const char* option) { return int(value(unit + list) + 0.5f) == optionIndex(unit + list, option); };
    std::string name = param;
    if (param.ends_with(".filter.res") && is("type", "LP+HP")) name += "/LP+HP";
    else if (param.ends_with(".lfo.amount") && is("dest", "PITCH")) name += "/PITCH";
    else if (param.ends_with(".amp.mid") && (is("type", "LP") || is("type", "HP"))) name += "/LP24 HP24";
    for (const auto& k : knobs::kKnobs)
        if (name.ends_with(k.param)) return Hint{k.name, k.texts[std::size_t(at(int(k.texts.size()) - 1))]};
    // ASSUMED: the Stage's MASTER LEVEL is no parameter and has no text; the 0 to 10 printed around it
    if (param == "master.level") return Hint{"Master Level", knobs::kZeroToTen[std::size_t(at(127))]};
    return std::nullopt;
}

// The text of control `param`'s place `at` (0 to 1); empty for one knobHint does not name.
[[nodiscard]] inline std::string textAt(const std::string& param, const Values& value, float at) {
    const auto hint = knobHint(param, [&](std::string_view id) { return id == param ? at : value(id); });
    return hint ? hint->value : std::string();
}

// The same for a Morph being set: the control's place and its Morph's `end` (0 to 1), "start|end" as the
// firmware's (0xC00E2934, OS v1.66, read 2026-12-22).
[[nodiscard]] inline std::optional<Hint> morphHint(const std::string& param, const Values& value, float end) {
    auto hint = knobHint(param, value);
    if (hint) hint->value += "|" + textAt(param, value, end);
    return hint;
}

// What the program browser and the stepping encoders ask the editor to do: they move
// no parameter (a program is a file).
enum class Command { none, programPage, programBank, programStore, pianoStep, programStep, sampleStep, sampleGroup, list, morph, clearMorph, soundInit, page, sampleInfo, pianoType, splitMid, delayTap, followFx };

// Whether the layer SYNTH FOCUS chooses plays ANALOG rather than SAMPLES.
[[nodiscard]] inline bool synthAnalog(const Values& value, const panel::Focus& focus) {
    return value(resolved("synth.mode", focus)) > 0.5f;
}

// Whether the SYNTH display shows the focused layer's sample (SAMPLE LIBRARY) rather than its
// oscillator's wave: WAVEFORM SELECT on a SAMPLES layer (manual p. 28).
[[nodiscard]] inline bool samplePage(const Values& value, const panel::Focus& focus) {
    return litCap(value) == "synth.waveform" && !synthAnalog(value, focus);
}

// Which part of RackLayout.h a point is on: its table and its place there.
enum class PartKind { none, knob, fader, button, arrow, lamp, encoder };
struct PartAt {
    PartKind kind = PartKind::none;
    int index = 0;
    bool operator==(const PartAt&) const = default;
};

// What a press at rack pixel (x, y) does: drag a parameter, change some (edits), or
// ask for a command; `button` is the button pressed, drawn going down.
struct Target {
    std::string drag;
    std::vector<Edit> edits;
    Command command = Command::none;
    int step = 1;              // Command::programPage, programBank: forward, or -1
    const ButtonPart* button = nullptr;
    std::string_view list{};   // Command::list: the one to open, or close (Focus::list's names)
    std::string_view page{};   // Command::page: likewise (Focus::page's names)
    int morphs = 0;            // Command::clearMorph: the sources, a bit each (kMorphKeys); none lit is 0
    std::string_view pianoType{};   // Command::pianoType: the type to load a piano of (Focus::pianoType's words), empty for the next
    PartAt part{};             // the part under the press, which HoverText.h names
    bool operator==(const Target&) const = default;
};

// Hit areas, in rack pixels, as the design's demo.html has them.
inline constexpr float kFaderHalfWidth = 48.0f, kFaderHalfHeight = 40.0f;
inline constexpr float kArrowHalfWidth = 14.0f, kArrowHalfHeight = 20.0f, kLampHalf = 16.0f;
// The room around a lamp's words that still hits them: a line of text is 17 pixels high.
inline constexpr float kLabelPadX = 6.0f, kLabelPadY = 9.0f;
[[nodiscard]] inline bool onLabel(const LampPart& l, float x, float y) {
    return l.label[2] > 0.0f && x >= l.label[0] - kLabelPadX && x <= l.label[2] + kLabelPadX && y >= l.label[1] - kLabelPadY
           && y <= l.label[3] + kLabelPadY;
}

// The part under (x, y), in demo.html's order: knobs, faders, buttons, arrows, lamps,
// encoders.
[[nodiscard]] inline Target hit(float x, float y, const Values& value, const panel::Focus& focus,
                                bool shift = false) {
    const auto within = [&](float px, float py, float r) { return (x - px) * (x - px) + (y - py) * (y - py) <= r * r; };
    const auto near = [&](float px, float py, float rx, float ry) { return std::abs(x - px) <= rx && std::abs(y - py) <= ry; };
    Target t;
    for (const auto& k : kKnobs)
        if (within(k.x, k.y, k.radius)) {
            t.part = {PartKind::knob, int(&k - kKnobs)};
            t.drag = resolved(k.param, focus);
            return t;
        }
    for (const auto& f : kFaders)
        if (near(f.x, faderY(f, value, focus), kFaderHalfWidth, kFaderHalfHeight)) {
            t.part = {PartKind::fader, int(&f - kFaders)};
            t.drag = resolved(f.param, focus);
            return t;
        }
    for (const auto& a : kKeyArrows)   // ◄ ► of PAGE and BANK: a press of the key between them
        if (near(a.x, a.y, kArrowHalfWidth, kArrowHalfHeight)) {
            const auto& b = kButtons[a.button];
            return hit((b.x0 + b.x1) / 2, (b.y0 + b.y1) / 2, value, focus, a.shift);
        }
    for (const auto& b : kButtons)
        if (x >= b.x0 && x <= b.x1 && y >= b.y0 && y <= b.y1) {
            t.button = &b;
            t.part = {PartKind::button, int(&b - kButtons)};
            if (b.action == Button::pageBack || b.action == Button::pageOn) {   // Shift: by a bank (manual p. 41)
                t.command = shift ? Command::programBank : Command::programPage;
                t.step = b.action == Button::pageOn ? 1 : -1;
                return t;
            }
            if (const int source = morphKey(b)) {   // Shift clears its Morphs (manual p. 39)
                t.command = shift ? Command::clearMorph : Command::morph;
                if (shift) t.morphs = source;
                else t.edits = lightMorph(litMorphs(value) & source ? 0 : source, value);
                return t;
            }
            if (b.action == Button::follow) {
                if (shift) {
                    t.edits = allFxOff(value, focus);
                    return t;
                }
                if (!focus.follow) t.edits = followed(value);
                if (focus.follow || !t.edits.empty()) t.command = Command::followFx;
                return t;
            }
            if (shift && b.action == Button::store) {   // STORE AS (manual p. 41)
                t.command = Command::page;
                t.page = "store.as";
                return t;
            }
            t.command = b.action == Button::store   ? Command::programStore
                        : b.action == Button::list  ? Command::list
                        : b.action == Button::clock ? Command::page
                        : b.action == Button::pianotype ? Command::pianoType
                        : b.action == Button::tap && !shift ? Command::delayTap
                                                    : Command::none;
            if (b.action == Button::list) t.list = b.param;
            if (b.action == Button::clock) t.page = "clock";
            if (heldPage(b) == "transpose") t.command = Command::page, t.page = "transpose";   // its press too: turned on, it opens it
            t.edits = press(b, value, focus, shift);
            if (shift && octaveKey(b) && focus.split.point == std::array{false, false, false}) {   // the firmware gives the split Mid first
                t.command = Command::splitMid;
                if (value("split.on") > 0.5f) t.edits.clear();
            }
            return t;
        }
    for (const auto& a : kArrows)
        if (near(a.x, a.y, kArrowHalfWidth, kArrowHalfHeight)) {
            t.part = {PartKind::arrow, int(&a - kArrows)};
            if (pianoTypeArrow(a)) {
                t.command = Command::pianoType, t.pianoType = a.option;
                return t;
            }
            const auto p = resolved(kSelectors[a.selector].param, focus);
            if (a.option != nullptr) t.edits = {{p, float(optionIndex(p, a.option))}};
            return t;
        }
    for (const auto& l : kLamps)
        if (near(l.x, l.y, kLampHalf, kLampHalf) || onLabel(l, x, y)) {
            t.part = {PartKind::lamp, int(&l - kLamps)};
            t.edits = click(l, value, focus);
            // an ANALOG layer has no samples to list
            if (l.kind == Lamp::list && !(l.param == std::string_view("samples") && synthAnalog(value, focus))) t.command = Command::list, t.list = l.param;
            if (l.kind == Lamp::action && l.param == std::string_view("morph.clear")) t.command = Command::clearMorph, t.morphs = litMorphs(value);
            if (l.kind == Lamp::action && l.param == std::string_view("sound.init")) t.command = Command::soundInit;
            if (l.kind == Lamp::page) t.command = Command::page, t.page = l.param;
            return t;
        }
    for (const auto& e : kEncoders)
        if (within(e.x, e.y, e.radius)) {
            t.part = {PartKind::encoder, int(&e - kEncoders)};
            if (e.kind == Encoder::dial && samplePage(value, focus)) {   // the sample's info (Shift + this dial, manual p. 28), CAT and SAMPLE
                t.command = e.dial == 1 ? Command::sampleGroup : e.dial == 2 ? Command::sampleStep : Command::sampleInfo;
            } else if (e.kind == Encoder::dial) {
                // a switch a page gives the dial (SKIP ATK, INV ENV...) flips on the press; anything else drags
                const std::string p = panel::focusedId(dialParam(e.dial, litCap(value)), focus);
                const auto* spec = panel::parameter(p);
                if (spec != nullptr && spec->kind == panel::ParamKind::toggle) t.edits = {{p, value(p) > 0.5f ? 0.0f : 1.0f}};
                else t.drag = p;
            }
            if (e.kind == Encoder::pianoStep) t.command = Command::pianoStep;
            if (e.kind == Encoder::programStep) t.command = Command::programStep;
            return t;
        }
    for (const auto& f : kFaders)   // its slot, off the cap: named, and nothing to take hold of
        if (std::abs(x - f.x) <= kFaderHalfWidth && y >= f.top - kFaderHalfHeight && y <= f.bottom + kFaderHalfHeight)
            t.part = {PartKind::fader, int(&f - kFaders)};
    return t;
}

// The parameter the mouse's wheel turns at rack pixel (x, y), empty for none: what a press there would
// drag, and a fader's over its whole slot, since its cap leaves the mouse as it moves.
[[nodiscard]] inline std::string wheeled(float x, float y, const Values& value, const panel::Focus& focus) {
    const auto t = hit(x, y, value, focus);
    return t.part.kind == PartKind::fader ? resolved(kFaders[t.part.index].param, focus) : t.drag;
}

// What a notch of the wheel moves a knob or a fader by, in the firmware's 127 steps, and with Shift one of
// them. ASSUMED: about JUCE's own Slider, 32 notches end to end; the Stage 4 has no wheel.
inline constexpr float kWheelSteps = 4.0f;

// And a list of `count` options, by whole ones: one, but as far as a knob on a long list (SUSTAIN's 129).
[[nodiscard]] constexpr int wheelOptions(int count, bool shift) {
    return shift ? 1 : std::max(1, int(kWheelSteps * float(count - 1) / 127.0f));
}

}  // namespace nordvst::rack
