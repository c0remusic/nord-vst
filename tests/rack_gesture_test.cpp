// The Blender rack's parts (RackLayout.h) and what they show and do (RackGesture.h):
// every part bound to a parameter names one the plugin has, in both FX FOCUS layers;
// presses step, stop, count and take the display's dials as the hardware's buttons
// do; lamps light on their options. Each rule is checked against a known-bad case.

#include "../source/plugin/Places.h"
#include "../source/plugin/RackGesture.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace r = nordvst::rack;
namespace p = nordvst::panel;

int failures = 0;

void check(bool ok, const std::string& what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

// A parameter set the test can write: raw values by id, 0 when unset.
struct State {
    std::map<std::string, float> raw;
    r::Values values() const {
        return [this](std::string_view id) {
            const auto it = raw.find(std::string(id));
            return it != raw.end() ? it->second : 0.0f;
        };
    }
    void apply(const std::vector<r::Edit>& edits) {
        for (const auto& e : edits) raw[e.param] = e.raw;
    }
};

const r::ButtonPart& button(const char* param) {
    for (const auto& b : r::kButtons)
        if (b.param != nullptr && std::string(b.param) == param) return b;
    std::printf("no button for %s\n", param);
    std::abort();
}

}  // namespace

int main() {
    std::printf("Rack parts\n");
    // the display's menus (patch-nav, 2026-12-15): the arpeggiator's MENU turns two pages, VIBRATO's
    // opens its three dials, the LFO's WAVEFORM steps its wave and shows it, one page at a time
    {
        State s;
        const auto caps = [&] {
            int lit = 0;
            for (const auto& c : r::dialCaps()) lit += s.raw[c] > 0.5f;
            return lit;
        };
        s.apply(r::press(button("synth.arp.menu"), s.values(), "synth"));
        check(r::litCap(s.values()) == "synth.arp.menu" && r::dialParam(1, "synth.arp.menu") == "synth.arp.dir"
                  && r::dialParam(0, "synth.arp.menu").empty(), "the arpeggiator's MENU: DIRECTION under the middle dial, nothing under the left");
        s.apply(r::press(button("synth.arp.menu"), s.values(), "synth"));
        check(r::litCap(s.values()) == "synth.arp.menu2" && r::dialParam(2, "synth.arp.menu2") == "synth.arp.pattern", "again: the PATTERN's preset");
        s.apply(r::press(button("synth.vib.menu"), s.values(), "synth"));
        check(r::litCap(s.values()) == "synth.vib.menu" && caps() == 1 && r::dialParam(0, "synth.vib.menu") == "synth.vibrato.rate",
              "VIBRATO's MENU: RATE, the arpeggiator's put out");
        s.apply(r::press(button("synth.lfo.wave"), s.values(), p::Focus("synth", "b")));
        check(r::litCap(s.values()) == "synth.lfo.menu" && caps() == 1 && s.raw["synth.b.lfo.wave"] == 1.0f && s.raw["synth.a.lfo.wave"] == 0.0f,
              "the LFO's WAVEFORM: the focused layer's wave steps and its page shows");
        // WAVEFORM SELECT on a SAMPLES layer: the dials step the sample, and leave the oscillator alone
        s.apply(r::press(button("synth.waveform"), s.values(), p::Focus("synth", "b")));
        const auto dial = [&](int d) {
            for (const auto& e : r::kEncoders)
                if (e.kind == r::Encoder::dial && e.dial == d) return r::hit(e.x, e.y, s.values(), p::Focus("synth", "b"));
            return r::Target{};
        };
        check(dial(0).command == r::Command::sampleInfo && dial(0).drag.empty() && dial(1).command == r::Command::sampleGroup
                  && dial(2).command == r::Command::sampleStep && dial(2).drag.empty(), "SAMPLE LIBRARY: the sample's info, CAT and SAMPLE, no oscillator parameter dragged");
        s.raw["synth.b.mode"] = 1.0f;
        check(dial(2).command == r::Command::none && dial(2).drag == "synth.b.osc.wave", "the same dial on an ANALOG layer drags WAVE");
    }
    // every binding names a parameter the plugin has, in both layers
    int missing = 0, bound = 0;
    const auto known = [&](const char* param, const char* where) {
        if (param == nullptr) return;
        for (const char* layer : {"piano", "synth"}) {
            const auto id = r::resolved(param, layer);
            ++bound;
            if (p::parameter(id) == nullptr) {
                std::printf("    %s: no parameter %s\n", where, id.c_str());
                ++missing;
            }
        }
    };
    for (const auto& k : r::kKnobs) known(k.param, k.id);
    for (const auto& f : r::kFaders) known(f.param, f.id);
    for (const auto& b : r::kButtons)
        if (b.param != nullptr && b.action != r::Button::context && b.action != r::Button::list) {
            known(b.param, b.id);
            known(b.param2, b.id);
        }
    for (const auto& l : r::kLamps)
        if (l.kind != r::Lamp::context && l.kind != r::Lamp::list && l.kind != r::Lamp::page && l.kind != r::Lamp::action) {
            known(l.param, l.id);
            if (l.kind == r::Lamp::show) known(l.options[0], l.id);   // the toggle a level's needs
        }
    for (const auto& s : r::kSelectors) known(s.param, s.id);
    // every option a lamp, a button or an arrow names is one of its list
    int badOptions = 0;
    for (const auto& l : r::kLamps)
        // the first checked above; on's is a cap, split's a point
        for (int i = 0; l.kind != r::Lamp::show && l.kind != r::Lamp::on && l.kind != r::Lamp::split && i < l.optionCount; ++i)
            badOptions += r::optionIndex(r::resolved(l.kind != r::Lamp::typed ? l.param : l.param == std::string_view("amp.variation") ? "amp.type" : "mod1.type", "synth"), l.options[i]) < 0;
    for (const auto& a : r::kArrows)
        if (a.option != nullptr) badOptions += r::optionIndex(r::resolved(r::kSelectors[a.selector].param, "synth"), a.option) < 0;
    for (const auto& b : r::kButtons)
        if (b.action == r::Button::pick) badOptions += r::optionIndex(b.param, b.option) < 0;
    std::printf("    %d bindings, %d missing parameters, %d unknown options\n", bound, missing, badOptions);
    check(missing == 0 && bound > 100, "every part bound names a parameter the plugin has, in both layers");
    check(badOptions == 0, "every option a part names is one of its list");
    check(p::parameter(r::resolved("mod1.nope", "piano")) == nullptr, "calibration: a made-up binding is missing");

    // presses
    State s;
    const auto& unison = button("piano.unison");
    for (int i = 0; i < 4; ++i) s.apply(r::press(unison, s.values(), "piano"));
    check(s.raw["piano.a.unison"] == 0.0f, "a list's button steps on and wraps (UNISON, four presses)");
    const auto& down = button("piano.octave");
    s.raw["piano.a.octave"] = 1.0f;
    s.apply(r::press(down, s.values(), "piano"));
    s.apply(r::press(down, s.values(), "piano"));
    check(s.raw["piano.a.octave"] == 0.0f, "OCTAVE down stops at its end");
    // TIMBRE on what each kind of piano has, in the Stage 4's order; the lamps on the keys' steps and on a stored setting
    // that the piano lacks (OS v1.66, run 2026-12-16)
    const auto timbres = [&](const State& at, const p::Focus& focus) {
        std::string on;
        for (const auto& [id, name] : {std::pair{"piano/SOFT", "S"}, std::pair{"piano/MID", "M"}, std::pair{"piano/TIMBRE", "B"}})
            for (const auto& l : r::kLamps)
                if (l.id == std::string_view(id) && r::lit(l, at.values(), focus)) on += name;
        return on.empty() ? std::string("-") : on;
    };
    struct Kind { const char* name; int settings; const char *keys, *stored; };   // stored: OFF, BRIGHT, MID, SOFT, DYNO 1, DYNO 2
    for (const auto& k : {Kind{"an electric piano", 6, "S M B MB SM - S", "- B M S MB SM"}, Kind{"a grand", 4, "S M B - S M B", "- B M S - S"},
                          Kind{"a Clav", 1, "- - - - - - -", "- - - - - -"}}) {
        p::Focus focus("piano");
        focus.pianoTimbres = k.settings;
        State t;
        std::string keys, stored;
        for (int i = 0; i < 7; ++i) {
            t.apply(r::press(button("piano.timbre"), t.values(), focus));
            keys += (i ? " " : "") + timbres(t, focus);
        }
        for (int i = 0; i < 6; ++i) {
            t.raw["piano.a.timbre"] = float(i);
            stored += (i ? " " : "") + timbres(t, focus);
        }
        check(keys == k.keys, std::string("TIMBRE's key on ") + k.name + ": " + keys);
        check(stored == k.stored, std::string("TIMBRE stored, on ") + k.name + ": " + stored);
    }
    const auto& acoustics = button("piano.acoustics.soft_rel");
    int seen = 0;
    for (int i = 0; i < 4; ++i) {
        s.apply(r::press(acoustics, s.values(), "piano"));
        seen |= 1 << int(s.raw["piano.a.acoustics.soft_rel"] + 2 * s.raw["piano.a.acoustics.string_res"]);
    }
    check(seen == 0xF, "ACOUSTICS counts through its two switches");
    {   // on a piano that takes no SOFT RELEASE (OS v1.66, run 2026-12-16): its lamp dark, its key steps over it
        p::Focus none("piano");
        none.pianoSoftRelease = false;
        State a;
        a.raw["piano.a.acoustics.soft_rel"] = 1.0f;
        const auto& soft = *std::find_if(std::begin(r::kLamps), std::end(r::kLamps), [](const auto& l) { return l.id == std::string_view("piano/SOFT REL 2"); });
        check(!r::lit(soft, a.values(), none) && r::lit(soft, a.values(), "piano"), "SOFT REL stored: dark on a piano without it, lit on one with it");
        std::string states;
        for (int i = 0; i < 4; ++i) {
            a.apply(r::press(acoustics, a.values(), none));
            states += std::to_string(int(a.raw["piano.a.acoustics.soft_rel"] + 2 * a.raw["piano.a.acoustics.string_res"]));
        }
        check(states == "2020", "ACOUSTICS' key there: STRING RES, off: " + states);
    }
    const auto& waveform = button("synth.waveform");
    const auto& fenv = button("synth.fenv");
    s.apply(r::press(waveform, s.values(), "synth"));
    s.apply(r::press(fenv, s.values(), "synth"));
    check(r::litCap(s.values()) == "synth.fenv" && s.raw["synth.waveform"] == 0.0f,
          "a context's button takes the dials and puts the other caps out");
    check(r::dialParam(0, r::litCap(s.values())) == "synth.fenv.attack", "the first dial moves the filter's ATTACK");
    s.apply(r::press(button("none"), s.values(), "synth"));
    check(r::litCap(s.values()).empty() && r::dialParam(2, "") == "synth.release",
          "the AMP's ENVELOPE puts every cap out: the dials are the amp envelope's");
    s.raw["synth.filter.edit"] = 1.0f;
    check(r::dialParam(2, r::litCap(s.values())) == "synth.filter.drive", "FILTER TYPE's third dial moves DRIVE (ticket 20)");
    s.raw["synth.filter.edit"] = 0.0f;
    s.apply(r::press(button("synth.pitch"), s.values(), "synth"));
    check(r::litCap(s.values()) == "synth.pitch" && r::dialParam(0, "synth.pitch") == "synth.osc.tune.coarse"
              && r::dialParam(1, "synth.pitch") == "synth.osc.tune.fine",
          "PITCH / SMP gives the first two dials PITCH and FINE (ticket 24)");
    check(r::dialParam(2, "synth.pitch").empty(), "PITCH / SMP's third dial moves nothing, not the amp's RELEASE");
    s.apply(r::press(button("none"), s.values(), "synth"));

    // the Wave 2's pages (emit_layout.py DIALED_PAGES): a second press of a lit cap turns the page
    s.apply(r::press(button("none"), s.values(), "synth"));
    check(r::litCap(s.values()) == "synth.w2.amp" && r::dialParam(0, "synth.w2.amp") == "synth.ampenv.sustain"
              && r::dialParam(1, "synth.w2.amp") == "synth.ampenv.transient" && r::dialParam(2, "synth.w2.amp") == "synth.skipatk",
          "AMP's ENVELOPE pressed again: SUSTAIN, TRANSIENT, SKIP ATK");
    s.apply(r::press(button("none"), s.values(), "synth"));
    check(r::litCap(s.values()).empty(), "and again: back to the amp's times");
    s.apply(r::press(fenv, s.values(), "synth"));
    s.apply(r::press(fenv, s.values(), "synth"));
    check(r::litCap(s.values()) == "synth.w2.fenv" && r::dialParam(0, "synth.w2.fenv") == "synth.fenv.sustain"
              && r::dialParam(1, "synth.w2.fenv") == "synth.fenv.inv",
          "FILTER ENVELOPE pressed twice: SUSTAIN, INV ENV");
    s.apply(r::press(waveform, s.values(), "synth"));
    check(r::litCap(s.values()) == "synth.waveform", "another cap from a page lights that cap's first page");
    s.apply(r::press(waveform, s.values(), "synth"));
    check(r::litCap(s.values()) == "synth.w2.osc" && r::dialParam(0, "synth.w2.osc") == "synth.osc.dual"
              && r::dialParam(1, "synth.w2.osc").empty() && r::dialParam(2, "synth.w2.osc").empty(),
          "WAVEFORM pressed twice: DUAL, the other dials move nothing");
    const auto* dual = p::parameter(p::focusedId(r::dialParam(0, "synth.w2.osc"), p::Focus("synth", "b")));
    check(dual != nullptr && std::string(dual->id) == "synth.b.osc.dual" && dual->optionCount == 4,
          "the dial's parameter is the host's, the focused layer's, 0..3");
    s.apply(r::press(button("synth.osc.env"), s.values(), "synth"));
    s.apply(r::press(button("synth.osc.env"), s.values(), "synth"));
    check(r::dialParam(0, r::litCap(s.values())) == "synth.osc.env.mode", "OSC ENVELOPE pressed twice: MODE");
    const auto& filterType = button("synth.filter.edit");
    std::vector<std::string> pages;
    for (int i = 0; i < 4; ++i) {
        s.apply(r::press(filterType, s.values(), "synth"));
        pages.push_back(r::litCap(s.values()));
    }
    check(pages == std::vector<std::string>{"synth.filter.edit", "synth.w2.smpflt", "synth.w2.smpflt2", "synth.filter.edit"},
          "FILTER TYPE turns through the sample filter's two pages and back");
    check(r::dialParam(2, "synth.w2.smpflt") == "synth.smpflt.freq" && r::dialParam(1, "synth.w2.smpflt2") == "synth.smpflt.vel"
              && r::dialParam(2, "synth.w2.smpflt2").empty(),
          "the sample filter's pages: FREQ third, VEL on the second page, its third dial moves nothing");
    s.apply(r::press(button("none"), s.values(), "synth"));

    // lamps
    const auto lamp = [](const char* param, const char* option) -> const r::LampPart& {
        for (const auto& l : r::kLamps)
            if (l.param != nullptr && std::string(l.param) == param
                && (option == nullptr || (l.optionCount > 0 && std::string(l.options[0]) == option)))
                return l;
        std::printf("no lamp for %s\n", param);
        std::abort();
    };
    s.apply(r::press(button("none"), s.values(), "synth"));   // the amp's second page
    check(r::litCap(s.values()) == "synth.w2.amp" && r::lit(lamp("none", nullptr), s.values(), "synth"),
          "the AMP lamp stays lit on its second page");
    s.apply(r::press(button("synth.fenv"), s.values(), "synth"));
    check(!r::lit(lamp("none", nullptr), s.values(), "synth"), "calibration: a FILTER ENVELOPE page puts it out");
    s.apply(r::press(button("none"), s.values(), "synth"));
    s.raw["piano.a.unison"] = 3.0f;   // "3": both lamps
    check(r::lit(lamp("piano.unison", "2"), s.values(), "piano") && r::lit(lamp("piano.unison", "1"), s.values(), "piano"),
          "UNISON 3 lights both lamps");
    s.raw["piano.a.unison"] = 1.0f;
    check(!r::lit(lamp("piano.unison", "2"), s.values(), "piano"), "calibration: UNISON 1 leaves the 2 lamp dark");
    s.raw["synth.a.mod1.on"] = 1.0f;
    check(r::lit(lamp("mod1.on", nullptr), s.values(), "synth") && !r::lit(lamp("mod1.on", nullptr), s.values(), "piano"),
          "a LAYER EFFECTS lamp follows the layer FX FOCUS lights");
    check(!r::lit(lamp("mod1.on", nullptr), s.values(), {"synth", "a", "b"}),
          "and the SYNTH layer the FX layer focus names (ticket 21)");

    // a SYNTH layer's button (the Stage 4's layer button): a press focuses its layer, for the SYNTH
    // controls and FX FOCUS both (ticket 21), and leaves its ON alone; holding it flips ON
    State f;
    f.raw[p::kFocusParameter] = 0.0f;   // PIANO, both sections on
    f.raw["piano.section.on"] = f.raw["synth.section.on"] = 1.0f;
    f.apply(r::press(button("synth.c.on"), f.values(), "piano"));
    check(f.raw["synth.c.on"] == 0.0f && f.raw[p::kSynthFocusParameter] == 2.0f && f.raw[p::kFocusParameter] == 1.0f
              && f.raw[p::kSynthFxFocusParameter] == 2.0f,
          "pressing layer C's button focuses C, SYNTH FX FOCUS on C too, and leaves C off");
    f.apply(r::hold(button("synth.c.on"), f.values(), "synth"));
    check(f.raw["synth.c.on"] == 1.0f && f.raw[p::kSynthFocusParameter] == 2.0f, "holding it turns C on");
    f.apply(r::press(button("synth.b.on"), f.values(), "synth"));
    check(f.raw[p::kSynthFocusParameter] == 1.0f && f.raw[p::kSynthFxFocusParameter] == 1.0f && f.raw["synth.c.on"] == 1.0f,
          "pressing B moves both focuses to B, C stays on");
    f.apply(r::hold(button("synth.c.on"), f.values(), "synth"));
    check(f.raw["synth.c.on"] == 0.0f, "holding C again turns it off");
    f.apply(r::press(button("synth.kb.hold"), f.values(), "synth"));
    check(f.raw[p::kSynthFocusParameter] == 1.0f && f.raw[p::kSynthFxFocusParameter] == 1.0f,
          "calibration: KB HOLD's button leaves both focuses alone");
    check(r::hold(button("synth.kb.hold"), f.values(), "synth").empty(), "calibration: holding another button does nothing more");
    // PIANO's A and B, likewise (two-pianos ticket 04): SYNTH's focuses stay
    f.raw["piano.a.on"] = 1.0f;
    f.apply(r::press(button("piano.b.on"), f.values(), "synth"));
    check(f.raw["piano.b.on"] == 0.0f && f.raw["piano.a.on"] == 1.0f && f.raw[p::kPianoFocusParameter] == 1.0f
              && f.raw[p::kFocusParameter] == 0.0f && f.raw[p::kPianoFxFocusParameter] == 1.0f
              && f.raw[p::kSynthFocusParameter] == 1.0f && f.raw[p::kSynthFxFocusParameter] == 1.0f,
          "pressing PIANO B focuses it and its effects, leaves both ON and SYNTH's focuses alone");
    f.apply(r::hold(button("piano.b.on"), f.values(), "piano"));
    check(f.raw["piano.b.on"] == 1.0f && f.raw["piano.a.on"] == 1.0f, "holding it lights B beside A");
    f.apply(r::hold(button("piano.b.on"), f.values(), "piano"));
    check(f.raw["piano.b.on"] == 0.0f, "holding it again puts it out");

    // presses at a part's own pixels (hit), as the editor hands them
    const auto at = [](const char* id, auto& list) {
        for (const auto& part : list)
            if (std::string(part.id) == id) return &part;
        std::printf("no part %s\n", id);
        std::abort();
        return &list[0];
    };
    const auto* osc = at("synth/OSC CTRL", r::kKnobs);
    // a SYNTH part moves the layer SYNTH FOCUS chooses, A by default (ticket 19)
    check(r::hit(osc->x, osc->y, s.values(), "synth").drag == "synth.a.osc.ctrl", "a click on OSC CTRL drags it");
    check(r::hit(osc->x, osc->y, s.values(), {"synth", "b"}).drag == "synth.b.osc.ctrl",
          "and layer B's with SYNTH FOCUS on B");
    const auto& pitch = lamp("synth.osc.env.pitch", nullptr);
    s.apply(r::hit(pitch.x, pitch.y, s.values(), "synth").edits);
    check(s.raw["synth.a.osc.env.pitch"] == 1.0f, "a click on ENV TO PITCH's lamp flips it");
    const auto* dial = &r::kEncoders[1];
    s.raw["synth.fenv"] = 1.0f;
    check(r::hit(dial->x, dial->y, s.values(), "synth").drag == "synth.a.fenv.attack",
          "the first dial under the display drags the context's parameter");
    s.raw["synth.fenv"] = 0.0f;
    check(r::hit(dial->x, dial->y, s.values(), "synth").drag == "synth.a.attack", "and the amp envelope's with no cap lit");
    const auto* dial2 = &r::kEncoders[2];
    s.raw["synth.w2.fenv"] = 1.0f;
    const auto inv = r::hit(dial2->x, dial2->y, s.values(), "synth");
    check(inv.drag.empty() && inv.edits.size() == 1 && inv.edits[0].param == "synth.a.fenv.inv" && inv.edits[0].raw == 1.0f,
          "a switch on a page's dial (INV ENV) flips on the press");
    check(r::hit(dial->x, dial->y, s.values(), "synth").drag == "synth.a.fenv.sustain",
          "calibration: a list on the same page (SUSTAIN) still drags");
    s.raw["synth.w2.fenv"] = 0.0f;
    for (const int b : {43, 44})
        for (const bool shift : {false, true}) {
            const auto& key = r::kButtons[b];
            const auto t = r::hit((key.x0 + key.x1) / 2, (key.y0 + key.y1) / 2, s.values(), "synth", shift);
            check(t.command == (shift ? r::Command::programBank : r::Command::programPage) && t.step == (b == 43 ? -1 : 1) && t.button == &key,
                  std::string(shift ? "Shift + " : "") + (b == 43 ? "the left key: a " : "the right key: a ") + (shift ? "bank" : "page") + (b == 43 ? " back" : " on"));
            // the printed arrows, without Shift: PAGE's over the keys, BANK's under them
            const float x = b == 43 ? 1060.0f : 1242.0f, y = shift ? 2180.0f : 2045.0f;
            check(r::hit(x, y, s.values(), "synth") == t, std::string(shift ? "BANK's " : "PAGE's ") + (b == 43 ? "◄: the same" : "►: the same"));
        }
    check(r::hit(-10.0f, -10.0f, s.values(), "synth").drag.empty(), "calibration: a press outside every part does nothing");

    // KB ZONE: the four lamps show the zones the layer's code covers under the split points (the
    // firmware's default, Mid alone, joins zones 1-2 and 3-4); dark with SPLIT off. A click puts the
    // layer on that zone alone, and the only lit lamp clicked again back on the whole keyboard (5).
    const auto& z1 = lamp("synth.zone", "1");
    const auto& z2 = lamp("synth.zone", "2");
    const auto& z4 = lamp("synth.zone", "4");
    s.raw["split.on"] = 1.0f;
    s.apply(r::click(z1, s.values(), "synth"));
    check(s.raw["synth.a.zone"] == 0.0f && r::lit(z1, s.values(), "synth") && r::lit(z2, s.values(), "synth")
              && !r::lit(z4, s.values(), "synth"),
          "zone 1's lamp puts layer A on code 0, which Mid alone stretches over zones 1-2");
    nordvst::panel::Focus allPoints("synth");
    allPoints.split.point = {true, true, true};
    check(r::lit(z1, s.values(), allPoints) && !r::lit(z2, s.values(), allPoints), "with all three points, code 0 is zone 1");
    s.apply(r::click(z1, s.values(), allPoints));
    check(s.raw["synth.a.zone"] == 5.0f, "the only lit lamp clicked again gives the whole keyboard");
    s.raw["split.on"] = 0.0f;
    check(!r::lit(z1, s.values(), "synth"), "SPLIT off: the zone lamps are dark");

    // Shift + OCTAVE SHIFT's keys step the focused layer's KB ZONE as the Stage 4's (OS v1.66, one press of each from every
    // stored code, run 2026-12-17): row n - 1, n split points; only that layer's zone moves, OCTAVE SHIFT stays
    {
        constexpr int kUps[3][12] = {{5, 5, 5, 5, 5, 6, 6, 7, 8, 9, 10, 11}, {1, 2, 5, 5, 5, 6, 9, 9, 9, 10, 10, 11}, {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 10, 11}};
        constexpr int kDowns[3][12] = {{0, 1, 2, 3, 4, 0, 5, 5, 5, 5, 5, 5}, {0, 0, 1, 1, 1, 2, 5, 5, 5, 6, 9, 9}, {0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 9}};
        const auto shifted = [](State& at, const p::Focus& focus, const char* section, r::Button way) {
            for (const auto& b : r::kButtons)
                if (b.action == way && b.param == std::string(section) + ".octave")
                    at.apply(r::hit((b.x0 + b.x1) / 2, (b.y0 + b.y1) / 2, at.values(), focus, true).edits);
        };
        const char* const layers[] = {"piano.a", "piano.b", "synth.a", "synth.b", "synth.c"};
        for (const std::string layer : layers) {
            const std::string section = layer.substr(0, 5), letter = layer.substr(6), first = "a";
            p::Focus focus(section, section == "synth" ? letter : first, first, section == "piano" ? letter : first);   // it keeps views
            int wrong = 0, others = 0;
            for (int mask = 1; mask < 8; ++mask) {
                focus.split.point = {(mask & 1) != 0, (mask & 2) != 0, (mask & 4) != 0};
                const int row = std::popcount(unsigned(mask)) - 1;
                for (int code = 0; code < 12; ++code)
                    for (const auto way : {r::Button::up, r::Button::down}) {
                        State z;
                        z.raw["split.on"] = 1.0f;
                        for (const std::string any : layers) z.raw[any + ".zone"] = float(code), z.raw[any + ".octave"] = 3.0f;
                        shifted(z, focus, section.c_str(), way);
                        wrong += z.raw[layer + ".zone"] != float((way == r::Button::up ? kUps : kDowns)[row][code]);
                        for (const std::string any : layers) others += (any != layer && z.raw[any + ".zone"] != float(code)) || z.raw[any + ".octave"] != 3.0f;
                    }
            }
            check(wrong == 0 && others == 0, layer + ": Shift + OCTAVE SHIFT, " + std::to_string(wrong) + " of 168 zones off the firmware's, " + std::to_string(others) + " other settings moved");
            // SPLIT off: the first press turns it on and leaves the zone; the next one steps
            State off;
            off.raw[layer + ".zone"] = 5.0f;
            shifted(off, focus, section.c_str(), r::Button::up);
            const bool turned = off.raw["split.on"] == 1.0f && off.raw[layer + ".zone"] == 5.0f;
            shifted(off, focus, section.c_str(), r::Button::up);
            check(turned && off.raw[layer + ".zone"] == 6.0f, layer + ": SPLIT off, the first press turns it on, the second steps the zone");
        }
    }

    // GLOBAL (ticket 23): each unit's GLOBAL lamp shows its flag and a click flips it (a Shift
    // function's lamp); Shift + the unit's ON flips it too
    State g;
    for (const char* unit : {"mod1", "mod2", "amp", "delay", "comp", "reverb"}) {
        const std::string flag = std::string("fx.global.") + unit;
        const auto& light = lamp(flag.c_str(), nullptr);
        const bool dark = !r::lit(light, g.values(), "synth");
        g.apply(r::hit(light.x, light.y, g.values(), "synth").edits);
        check(dark && g.raw[flag] == 1.0f && r::lit(light, g.values(), "piano"),
              flag + ": its lamp, dark, clicked: the flag on and the lamp lit, whatever FX FOCUS lights");
    }
    for (const char* unit : {"mod1", "mod2", "amp", "delay", "comp", "reverb"}) {
        const std::string flag = std::string("fx.global.") + unit, on = std::string(unit) + ".on";
        const auto& cap = button(on.c_str());
        const float cx = (cap.x0 + cap.x1) / 2, cy = (cap.y0 + cap.y1) / 2;
        State h;
        h.apply(r::hit(cx, cy, h.values(), "synth", true).edits);
        const bool flipped = h.raw[flag] == 1.0f && h.raw["synth.a." + on] == 0.0f;
        h.apply(r::hit(cx, cy, h.values(), "synth").edits);
        check(flipped && h.raw["synth.a." + on] == 1.0f && h.raw[flag] == 1.0f,
              "Shift + " + on + " flips " + flag + "; without Shift it flips the layer's ON");
    }
    State k;
    k.apply(r::hit((button("synth.kb.hold").x0 + button("synth.kb.hold").x1) / 2,
                   (button("synth.kb.hold").y0 + button("synth.kb.hold").y1) / 2, k.values(), "synth", true)
                .edits);
    check(k.raw["synth.kb.hold"] == 1.0f, "calibration: Shift on a cap that is no unit's ON presses it as it is");
    // EXCLUDE and KB SYNC (patch-nav ticket 20): the focused layer's, from the lamp or its words
    k.raw[p::kSynthFocusParameter] = 1.0f;   // B
    for (const char* name : {"kb.exclude", "arp.kbsync"}) {
        const std::string part = std::string("synth.") + name, own = std::string("synth.b.") + name;
        const auto& light = lamp(part.c_str(), nullptr);
        const bool dark = !r::lit(light, k.values(), p::Focus("synth", "b"));
        k.apply(r::hit(light.x, light.y, k.values(), p::Focus("synth", "b")).edits);
        const bool flipped = k.raw[own] == 1.0f && k.raw["synth.a." + std::string(name)] == 0.0f;
        check(dark && flipped && r::lit(light, k.values(), p::Focus("synth", "b")) && !r::lit(light, k.values(), p::Focus("synth", "a")),
              own + ": its lamp clicked turns it on for the focused layer alone");
        k.apply(r::hit(light.label[2] - 2.0f, (light.label[1] + light.label[3]) / 2, k.values(), p::Focus("synth", "b")).edits);
        check(k.raw[own] == 0.0f, own + ": a click on its words turns it off");
    }

    // the FX layer lamps A, B, C (ticket 23): with FX FOCUS on SYNTH, the FX layer focus's alone, all
    // three under GROUP (manual p. 48); dark with FX FOCUS on PIANO
    const auto& fxA = lamp(p::kSynthFxFocusParameter, "A");
    const auto& fxB = lamp(p::kSynthFxFocusParameter, "B");
    const auto& fxC = lamp(p::kSynthFxFocusParameter, "C");
    State x;
    x.raw[p::kSynthFxFocusParameter] = 1.0f;   // B
    check(!r::lit(fxA, x.values(), "synth") && r::lit(fxB, x.values(), "synth") && !r::lit(fxC, x.values(), "synth"),
          "FX layer focus on B lights B alone");
    check(!r::lit(fxB, x.values(), "piano"), "FX FOCUS on PIANO: the SYNTH layer lamps dark");
    x.raw[p::kSynthFxGroupParameter] = 1.0f;
    check(r::lit(fxA, x.values(), "synth") && r::lit(fxB, x.values(), "synth") && r::lit(fxC, x.values(), "synth"),
          "GROUP on: all three lit");
    // PIANO's A and B, over its own FX FOCUS, the same (two-pianos ticket 04)
    const auto& fxPianoA = lamp(p::kPianoFxFocusParameter, "A");
    const auto& fxPianoB = lamp(p::kPianoFxFocusParameter, "B");
    x.raw[p::kPianoFxFocusParameter] = 1.0f;
    check(!r::lit(fxPianoA, x.values(), "piano") && r::lit(fxPianoB, x.values(), "piano"),
          "PIANO's FX layer focus on B lights B alone, whatever SYNTH's GROUP");
    check(!r::lit(fxPianoB, x.values(), "synth"), "FX FOCUS on SYNTH: PIANO's layer lamps dark");
    x.raw[p::kPianoFxGroupParameter] = 1.0f;
    check(r::lit(fxPianoA, x.values(), "piano") && r::lit(fxPianoB, x.values(), "piano"), "PIANO's GROUP on: both lit");

    // which layers play (ticket 23, point 13): a section's ON lamp is lit while any of its layers is
    // on (the plugin folds the section's ON into its layers'); the SYNTH layer lamps show each ON, and
    // with more than one layer on the focused one blinks (manual p. 27: "the focused Layer is
    // indicated by a blinking LED above the Layer button")
    const auto byId = [](const char* id) -> const r::LampPart& {
        for (const auto& l : r::kLamps)
            if (std::string(l.id) == id) return l;
        std::printf("no lamp %s\n", id);
        std::abort();
    };
    const auto& pianoOn = byId("piano/ON");
    const auto& synthOn = byId("synth/ON");
    State on;
    on.raw["synth.c.on"] = 1.0f;
    // a section's key flips its switch and lamp, and leaves its layers' ON (manual pp. 23, 27)
    check(!r::lit(pianoOn, on.values(), "synth") && !r::lit(synthOn, on.values(), "synth"), "both sections off, SYNTH C on: both ON lamps dark");
    on.apply(r::press(button("synth.section.on"), on.values(), "synth"));
    check(!r::lit(pianoOn, on.values(), "synth") && r::lit(synthOn, on.values(), "synth") && on.raw["synth.c.on"] == 1.0f, "SYNTH ON pressed: SYNTH's lamp alone, C still on");
    on.apply(r::press(button("piano.section.on"), on.values(), "synth"));
    on.apply(r::press(button("synth.section.on"), on.values(), "synth"));
    check(r::lit(pianoOn, on.values(), "synth") && !r::lit(synthOn, on.values(), "synth") && on.raw["synth.c.on"] == 1.0f, "PIANO ON, then SYNTH ON again: SYNTH off, C still on");
    // the MENU display's square of a layer (Places.h): lit when it plays; a click turns it on, or off
    namespace places = nordvst::places;
    const int placeC = places::index(false, 2);
    check(!places::lit(placeC, on.values()), "SYNTH off, C on: C's square dark");
    on.apply(places::toggled(placeC, on.values(), "synth"));
    check(places::lit(placeC, on.values()) && on.raw["synth.section.on"] == 1.0f && on.raw["synth.c.on"] == 1.0f, "clicked: SYNTH on with it");
    on.apply(places::toggled(placeC, on.values(), "synth"));
    check(!places::lit(placeC, on.values()) && on.raw["synth.section.on"] == 1.0f && on.raw["synth.c.on"] == 0.0f, "clicked again: C off, SYNTH still on");
    on.raw["synth.c.on"] = 1.0f;
    const auto& layerA = lamp("synth.a.on", nullptr);
    const auto& layerC = lamp("synth.c.on", nullptr);
    // a section off (read off the firmware: docs/references.md): its layers' lamps are dark whatever they are
    // set to, and a layer's key, like its square, turns the section on with that layer alone
    {
        State off;
        off.raw["synth.a.on"] = off.raw["synth.c.on"] = off.raw["piano.b.on"] = off.raw["piano.section.on"] = 1.0f;
        const auto stays = [&](const State& s) { return s.raw.at("piano.b.on") == 1.0f && s.raw.at("piano.section.on") == 1.0f; };
        check(!r::lit(layerA, off.values(), "synth") && !r::lit(layerC, off.values(), "synth") && !r::blinking(off.values()), "SYNTH off, A and C on: their lamps dark, none blinks");
        check(r::lit(lamp("piano.b.on", nullptr), off.values(), "synth"), "and PIANO B's, its section on, lit");
        auto pressed = off, clicked = off, chosen = off;
        check(r::wakes(button("synth.b.on"), off.values()) && !r::wakes(button("piano.a.on"), off.values()) && !r::wakes(button("synth.section.on"), off.values()),
              "B's key wakes SYNTH; PIANO, on, has nothing to wake");
        const auto edits = r::press(button("synth.b.on"), off.values(), "piano");
        pressed.apply(edits);
        const auto at = [&](std::string_view id) { return std::find_if(edits.begin(), edits.end(), [&](const auto& e) { return e.param == id; }); };
        check(at("synth.a.on") < at("synth.section.on") && at("synth.b.on") < at("synth.section.on") && at("synth.c.on") < at("synth.section.on"), "the section after its layers");
        check(pressed.raw["synth.section.on"] == 1.0f && pressed.raw["synth.a.on"] == 0.0f && pressed.raw["synth.b.on"] == 1.0f && pressed.raw["synth.c.on"] == 0.0f
                  && pressed.raw[p::kSynthFocusParameter] == 1.0f && pressed.raw[p::kFocusParameter] == 1.0f && stays(pressed),
              "B pressed, SYNTH off: SYNTH on with B alone, focused; PIANO as it was");
        clicked.apply(places::toggled(placeC, off.values(), "synth"));
        check(clicked.raw["synth.section.on"] == 1.0f && clicked.raw["synth.a.on"] == 0.0f && clicked.raw["synth.c.on"] == 1.0f && clicked.raw[p::kSynthFocusParameter] == 2.0f && stays(clicked), "C's square clicked, SYNTH off: SYNTH on with C alone, focused");
        chosen.apply(places::choose(placeC, "synth"));
        check(chosen.raw["synth.section.on"] == 0.0f && chosen.raw["synth.a.on"] == 1.0f && chosen.raw[p::kSynthFocusParameter] == 2.0f, "C chosen on the MENU display: the focus alone");
    }
    // FOLLOW FOCUS off: a layer's key, its square and its row on the MENU display leave the effects shown where they
    // are, FX FOCUS's key pressed again goes to the next layer, and turned on they join the panel (OS v1.66, run)
    {
        const auto keyAt = [&](const char* id, const State& s, const p::Focus& f, bool shift = false) {
            const auto& b = *at(id, r::kButtons);
            return r::hit((b.x0 + b.x1) / 2, (b.y0 + b.y1) / 2, s.values(), f, shift);
        };
        State s;
        s.raw["piano.section.on"] = s.raw["piano.b.on"] = s.raw["synth.c.on"] = 1.0f;
        p::Focus alone("piano");
        alone.follow = false, alone.section = "synth";
        const auto shown = [](State& x) { return std::array{x.raw[p::kFocusParameter], x.raw[p::kPianoFxFocusParameter], x.raw[p::kSynthFxFocusParameter]}; };
        const auto before = shown(s);
        s.apply(r::press(button("piano.b.on"), s.values(), alone));
        check(s.raw[p::kPianoFocusParameter] == 1.0f && shown(s) == before, "FOLLOW FOCUS off, PIANO B's key: the panel alone goes to it");
        s.apply(r::press(button("synth.b.on"), s.values(), alone));
        check(s.raw["synth.section.on"] == 1.0f && s.raw[p::kSynthFocusParameter] == 1.0f && shown(s) == before, "a key that wakes SYNTH, likewise");
        s.apply(places::choose(placeC, alone));
        check(s.raw[p::kSynthFocusParameter] == 2.0f && shown(s) == before, "and C's row");
        s.raw["synth.section.on"] = 0.0f;
        s.apply(places::toggled(placeC, s.values(), alone));
        check(s.raw["synth.section.on"] == 1.0f && shown(s) == before, "and its square");
        check(places::chosen(alone) == places::index(false, 0) && places::chosen(p::Focus("piano")) == places::index(true, 0), "the MENU display's row is of the section last chosen");

        const auto fxKey = [&](const p::Focus& f) { s.apply(keyAt("layer/B", s, f).edits); };   // SYNTH
        fxKey(alone);
        const bool there = shown(s) == std::array{1.0f, 0.0f, 0.0f};
        fxKey(alone);
        const bool next = shown(s) == std::array{1.0f, 0.0f, 1.0f};
        fxKey(alone), fxKey(alone);
        check(there && next && shown(s) == std::array{1.0f, 0.0f, 0.0f}, "FX FOCUS's key: its section, then each layer in turn");
        s.raw["synth.fx.group"] = 1.0f;
        fxKey(alone);
        s.raw["synth.fx.group"] = 0.0f;
        fxKey("synth");
        check(shown(s) == std::array{1.0f, 0.0f, 0.0f}, "nothing under GROUP, nor with FOLLOW FOCUS on");

        const char* follow = "layer/ALL FX OFF";
        const auto off = keyAt(follow, s, "synth"), back = keyAt(follow, s, alone);
        check(off.command == r::Command::followFx && off.edits.empty() && back.command == r::Command::followFx, "its key turns it off as it stands, and on");
        auto joined = s;
        joined.apply(back.edits);
        check(shown(joined) == std::array{1.0f, 1.0f, 2.0f}, "on again, the effects shown are those of the panel's layers");
        joined = s;
        joined.raw["synth.section.on"] = 0.0f;
        joined.apply(keyAt(follow, joined, alone).edits);
        check(shown(joined) == std::array{0.0f, 1.0f, 2.0f}, "of the section that is on");
        joined.raw["piano.section.on"] = 0.0f;
        check(keyAt(follow, joined, alone).command == r::Command::none && keyAt(follow, joined, alone).edits.empty(), "with neither on it stays off");
        const auto& all = byId("layer/ALL FX OFF");
        const auto shifted = keyAt(follow, s, alone, true);
        check(shifted.command == r::Command::none && !shifted.edits.empty() && shifted.edits == r::click(all, s.values(), alone), "Shift + the key: ALL FX OFF");
    }
    p::Focus focusC("synth", "c"), focusCDark("synth", "c");
    focusCDark.blinkDark = true;
    check(r::lit(layerC, on.values(), focusCDark), "C alone on and focused: its lamp steady, no blink");
    on.raw["synth.a.on"] = 1.0f;
    check(r::lit(layerC, on.values(), focusC) && !r::lit(layerC, on.values(), focusCDark)
              && r::lit(layerA, on.values(), focusCDark),
          "A and C on, C focused: C's lamp blinks, A's stays lit");
    check(!r::lit(lamp("synth.b.on", nullptr), on.values(), focusC), "calibration: B off stays dark");
    // PIANO's, beside its own other layer alone
    const auto& pianoA = lamp("piano.a.on", nullptr);
    const auto& pianoB = lamp("piano.b.on", nullptr);
    p::Focus pianoBDark("piano", "c", "a", "b");
    pianoBDark.blinkDark = true;
    on.raw["piano.b.on"] = 1.0f;
    check(r::lit(pianoB, on.values(), pianoBDark), "PIANO B alone on and focused, SYNTH A and C on: steady");
    on.raw["piano.a.on"] = 1.0f;
    check(!r::lit(pianoB, on.values(), pianoBDark) && r::lit(pianoA, on.values(), pianoBDark),
          "PIANO A and B on, B focused: B's lamp blinks, A's stays lit");

    // each function turned on, its lamps lit, and off again, its lamps dark (ticket 23: "d'autres leds qui
    // ne s'allument pas quand la fonction est active"). The lamps are named by their place in kLamps, and
    // what each option lights is read off the words printed beside them: a name between two lamps lights
    // both. For the layer the focus names; another layer's lamps stay as they were.
    {
        using Lit = std::vector<int>;
        struct Function { const char* param; std::vector<std::pair<const char*, Lit>> options; };   // the first option is off
        const auto toggle = [](const char* param, int i) { return Function{param, {{nullptr, {}}, {nullptr, {i}}}}; };
        const std::vector<Function> functions = {
            toggle("piano.section.on", 4), toggle("synth.section.on", 33), toggle("piano.a.on", 0), toggle("piano.b.on", 1), toggle("piano.acoustics.soft_rel", 10),
            {"piano.touch", {{"MED", {7}}, {"HEAVY", {13}}, {"LIGHT", {7, 13}}}},
            {"piano.unison", {{"OFF", {}}, {"1", {12}}, {"2", {11}}, {"3", {11, 12}}}},
            {"piano.dyncomp", {{"OFF", {}}, {"1", {15}}, {"2", {14}}, {"3", {14, 15}}}},
            {"piano.timbre", {{"OFF", {}}, {"BRIGHT", {17}}, {"MID", {18}}, {"SOFT", {19}}, {"DYNO 1", {17, 18}}, {"DYNO 2", {18, 19}}}},
            {"synth.mode", {{"SAMPLES", {37}}, {"ANALOG", {30}}}}, {"synth.arp.mode", {{"ARP", {34}}, {"POLY", {40}}}},
            {"synth.voice", {{"OFF", {}}, {"MONO", {47}}, {"LEGATO", {48}}}},
            {"synth.voice.prio", {{"LAST", {}}, {"LO", {53}}, {"HI", {54}}}},
            // VIBRATO: WHL, DLY, ON from the top, A.T. printed between the first two, PED the last two
            {"synth.vibrato", {{"OFF", {}}, {"WHEEL", {49}}, {"AT", {49, 50}}, {"DLY", {50}}, {"PEDAL", {50, 51}}, {"ON", {51}}}},
            {"synth.lfo.dest", {{"OFF", {}}, {"PITCH", {64}}, {"OSC CTRL", {65}}, {"FILTER", {64, 65}}}},
            {"synth.ampenv.vel", {{"OFF", {}}, {"1", {79}}, {"2", {80}}, {"3", {79, 80}}}},
            {"synth.unison", {{"OFF", {}}, {"1", {82}}, {"2", {81}}, {"3", {81, 82}}}},
            {"synth.filter.vel", {{"OFF", {}}, {"ON", {75}}}}, toggle("synth.filter.on", 32), toggle("synth.kb.hold", 55),
            toggle("synth.arp.run", 56), toggle("synth.osc.env.pitch", 67), toggle("synth.osc.env.vel", 70),
            {"delay.effects", {{"OFF", {}}, {"CHOR", {130}}, {"VIBE", {131}}, {"ENS", {132}}, {"FLAM", {130, 131}}, {"SPACE", {131, 132}}}},
            {"delay.filter", {{"OFF", {}}, {"HP", {136}}, {"LP", {115}}, {"BP", {115, 136}}}},
            {"reverb.color", {{"OFF", {}}, {"BRIGHT", {146}}, {"DARK", {147}}}},
            toggle("mod1.on", 112), toggle("mod2.on", 113), toggle("amp.on", 114), toggle("delay.on", 116),
            toggle("reverb.on", 117), toggle("comp.on", 144), toggle("mod1.variation", 122), toggle("mod2.variation", 125),
            toggle("amp.variation", 129), toggle("delay.variation", 137), toggle("delay.pingpong", 138),
            toggle("delay.analog", 139), toggle("comp.fast", 143), toggle("reverb.variation", 148),
            toggle("plugin.bypass", 106), toggle("split.on", 88), toggle("fx.on", 118), toggle("piano.fx.group", 154), toggle("synth.fx.group", 155),
            toggle("synth.filter.group", 73), toggle("synth.lfo.group", 60), toggle("synth.arp.group", 44),
        };
        for (const p::Focus& focus : {p::Focus("synth", "b", "b"), p::Focus("piano", "c", "c")})
            for (const auto& f : functions) {
                const std::string id = r::resolved(f.param, focus);
                const bool choice = f.options[0].first != nullptr;
                State x;
                x.raw["piano.section.on"] = 1.0f;   // a layer's lamp is dark without it
                if (f.param == std::string_view("amp.variation")) x.raw[r::resolved("amp.type", focus)] = float(r::optionIndex("synth.a.amp.type", "TWIN"));
                std::string wrong;
                const auto sees = [&](std::size_t o) {
                    const auto& [name, lit] = f.options[o];
                    x.raw[id] = choice ? float(r::optionIndex(id, name)) : float(o);
                    for (const auto& [other, lamps] : f.options)
                        for (const int i : lamps)
                            if (r::lit(r::kLamps[i], x.values(), focus) != (std::find(lit.begin(), lit.end(), i) != lit.end()))
                                wrong += std::string(" ") + (choice ? name : o != 0 ? "on" : "off") + ":" + std::to_string(i);
                };
                for (std::size_t o = 0; o < f.options.size(); ++o) sees(o);
                if (!choice) {   // the processor reads a toggle above a half; a host may hand it a fraction
                    x.raw[id] = 0.3f;
                    if (r::lit(r::kLamps[f.options[1].second[0]], x.values(), focus)) wrong += " lit at 0.3";
                }
                sees(0);   // and off again
                check(wrong.empty() && p::parameter(id) != nullptr, id + ": its lamps say what is on" + wrong);
                const std::string away = r::resolved(f.param, p::Focus("synth", "a", "a"));
                if (away == id || choice) continue;
                x.raw[id] = 1.0f;
                check(!r::lit(r::kLamps[f.options[1].second[0]], x.values(), p::Focus("synth", "a", "a")), id + ": dark with layer A focused");
            }
        // STRING RES and PED NOISE play nothing yet: dark whatever the program says, and a click leaves its value
        for (const auto& [id, param] : {std::pair{"piano/SOFT REL", "string_res"}, std::pair{"piano/KB TOUCH", "ped_noise"}}) {
            State n;
            const p::Focus piano("piano", "a", "a");
            const std::string raw = std::string("piano.a.acoustics.") + param;
            n.raw[raw] = 1.0f;
            const auto& l = byId(id);
            check(r::resolved(l.param, piano) == raw && !r::lit(l, n.values(), piano) && r::hit(l.x, l.y, n.values(), piano).edits.empty(),
                  raw + ": dark while on, and a click changes nothing");
        }
        // LAYER EFFECTS ON's key flips its switch
        State fxKey;
        fxKey.apply(r::press(button("fx.on"), fxKey.values(), "synth"));
        check(fxKey.raw["fx.on"] == 1.0f, "LAYER EFFECTS ON's key turns it on");
        fxKey.apply(r::press(button("fx.on"), fxKey.values(), "synth"));
        check(fxKey.raw["fx.on"] == 0.0f, "and off");
        // FILTER ON's key switches the focused layer's filter and its lamp with it
        State k;
        k.raw["synth.b.filter.on"] = 1.0f;
        const p::Focus onB("synth", "b", "b");
        k.apply(r::press(button("synth.filter.on"), k.values(), onB));
        const bool out = k.raw["synth.b.filter.on"] == 0.0f && !r::lit(byId("synth/FILTER"), k.values(), onB);
        k.apply(r::press(button("synth.filter.on"), k.values(), onB));
        check(out && r::lit(byId("synth/FILTER"), k.values(), onB) && k.raw.count("synth.a.filter.on") == 0, "FILTER ON's key: layer B's filter off, then on, its lamp with it");
        p::Focus alone("piano");
        alone.follow = false;
        check(r::lit(byId("layer/FOCUS"), k.values(), "piano") && r::lit(byId("layer/FOCUS"), k.values(), "synth") && !r::lit(byId("layer/FOCUS"), k.values(), alone),
              "FOLLOW FOCUS's lamp is lit while it is on, on either section");
        // MOD 1's one VARIATION is PED for WAH and PUMP: that lamp or VARIATION's, and a click on the other
        // changes nothing (manual p. 49, patch-nav ticket 23)
        for (const char* type : {"APAN", "TREM", "RM", "AWAH", "WAH", "PUMP"}) {
            State m;
            m.raw["synth.b.mod1.type"] = float(r::optionIndex("synth.b.mod1.type", type));
            const bool ped = type == std::string_view("WAH") || type == std::string_view("PUMP");
            const auto& its = r::kLamps[ped ? 156 : 122];
            const auto& other = r::kLamps[ped ? 122 : 156];
            const r::Target nothing{.part = {r::PartKind::lamp, ped ? 122 : 156}};   // the lamp, and no edit
            const auto click = [&](const r::LampPart& l) { m.apply(r::hit(l.x, l.y, m.values(), onB).edits); };
            const auto shows = [&](bool on) { return r::lit(its, m.values(), onB) == on && !r::lit(other, m.values(), onB); };
            bool ok = shows(false) && r::hit(other.x, other.y, m.values(), onB) == nothing;
            click(its);
            ok = ok && m.raw["synth.b.mod1.variation"] == 1.0f && shows(true);
            ok = ok && r::hit(other.x, other.y, m.values(), onB) == nothing;
            click(its);
            check(ok && shows(false), std::string(type) + (ped ? ": PED's lamp, not VARIATION's" : ": VARIATION's lamp, not PED's"));
        }
        // MOD 1's MST CLK and AMP's VARIATION, stored on: lit on the types they act on and clicked off there; dark on the
        // others, where a click leaves them (OS v1.66's LEDs, run 2026-12-16)
        {
            const auto lights = [&](const char* id, const std::string& param, const std::string& type, bool ped) {
                const auto& l = byId(id);
                const auto* spec = p::parameter(type);
                std::string on;
                for (int i = 0; i < spec->optionCount; ++i) {
                    State m;
                    m.raw[type] = float(i), m.raw[param] = 1.0f;
                    if (ped) m.raw["synth.b.mod1.variation"] = 1.0f;
                    const bool lit = r::lit(l, m.values(), onB);
                    if (lit) on += (on.empty() ? "" : " ") + std::string(spec->options[i]);
                    m.apply(r::hit(l.x, l.y, m.values(), onB).edits);
                    check(m.raw[param] == (lit ? 0.0f : 1.0f), param + " on " + spec->options[i] + (lit ? ": a click turns it off" : ": a click leaves it"));
                }
                return on;
            };
            const auto clock = lights("layer/MST CLK", "synth.b.mod1.mstclk", "synth.b.mod1.type", false);
            const auto pedal = lights("layer/MST CLK", "synth.b.mod1.mstclk", "synth.b.mod1.type", true);
            const auto amp = lights("layer/TWIN", "synth.b.amp.variation", "synth.b.amp.type", false);
            check(clock == "APAN TREM WAH PUMP", "MOD 1's MST CLK lights on: " + clock);
            check(pedal == "APAN TREM", "and with VARIATION, WAH's and PUMP's pedal: " + pedal);
            check(amp == "SMALL JC TWIN", "AMP's VARIATION lights on: " + amp);
        }
        // COMP's ACTIVE is lit by what the audio measures, not by a parameter
        p::Focus reducing("synth", "b", "b");
        const bool idle = r::lit(byId("layer/ACTIVE"), k.values(), reducing);
        reducing.compActive = true;
        check(!idle && r::lit(byId("layer/ACTIVE"), k.values(), reducing), "COMP's ACTIVE follows the reduction");
        // DRIVE's own lamp, "the overdrive is active" (manual p. 51): AMP on and DRIVE off its stop
        const auto& drive = byId("layer/ON 7");
        const p::Focus b("synth", "b", "b");
        State x;
        const auto now = [&](float on, float knob) {
            x.raw["synth.b.amp.on"] = on, x.raw["synth.b.amp.drive"] = knob;
            return r::lit(drive, x.values(), b);
        };
        check(now(1.0f, 1.0f / 127.0f) && now(1.0f, 1.0f), "AMP on, DRIVE at its first step or its last: DRIVE's lamp lit");
        check(!now(1.0f, 0.0f) && !now(0.0f, 1.0f) && !now(1.0f, 0.3f / 127.0f), "dark at DRIVE 0, and with AMP off");
        check(now(1.0f, 1.0f) && !r::lit(drive, x.values(), "piano"), "and with FX FOCUS on another layer");
        check(r::hit(drive.x, drive.y, x.values(), b).edits.empty(), "a click on it changes nothing");
    }

    // the LED ladders, peak meters of 12 segments, 5 dB each: the bottom one from -60 dBFS, the top
    // one from -5; the processor's layers (takeLayerPeak) are theirs in this order
    const char* metered[] = {"piano.a.level", "piano.b.level", "synth.a.level", "synth.b.level", "synth.c.level"};
    check(std::size(r::kLadders) == std::size(metered), "a ladder a layer");
    for (std::size_t i = 0; i < std::size(metered); ++i)
        check(std::string(r::kFaders[r::kLadders[i].fader].param) == metered[i], std::string("the ladder of ") + metered[i]);
    check(r::ladderLit(-100.0f, 12) == 0 && r::ladderLit(-60.1f, 12) == 0, "silence lights none");
    check(r::ladderLit(-60.0f, 12) == 1 && r::ladderLit(-32.0f, 12) == 6, "-60 dBFS lights one, -32 six");
    check(r::ladderLit(-5.1f, 12) == 11 && r::ladderLit(-5.0f, 12) == 12 && r::ladderLit(0.0f, 12) == 12,
          "the top segment from -5 dBFS");
    check(r::ladderLit(-35.9f, 12, 6) == 6 && r::ladderLit(-35.9f, 12) == 5 && r::ladderLit(-36.1f, 12, 6) == 5,
          "a lit segment goes dark 1 dB under the level that lights it");
    check(r::ladderFall(-100.0f, 0.1f, 1.0f) == -20.0f, "a peak of 0.1 rises to -20 dBFS at once");
    check(r::ladderFall(-20.0f, 0.0f, 0.5f) == -30.0f, "and falls 20 dB a second in silence");
    check(r::ladderFall(-20.0f, 0.05f, 0.1f) == -22.0f, "a lower peak does not cut the fall");
    check(r::ladderFall(-100.0f, 4.0f, 0.0f) == 0.0f, "a clipped peak stops at full scale");
    check(r::ladderFall(-100.0f, 0.0f, 0.0f) == r::kLadderSilenceDb, "no sample at all is silence");

    // the panel's Shift functions (patch-nav ticket 13): a click on a lamp or on its words
    {
        State x;
        const p::Focus b("synth", "b");
        const auto clickWords = [&](const char* id) {
            const auto& l = byId(id);
            const auto t = r::hit((l.label[0] + l.label[2]) / 2, (l.label[1] + l.label[3]) / 2, x.values(), b);
            x.apply(t.edits);
            return t.command == r::Command::list ? std::string(t.list) : std::string("none");
        };
        const auto& pan = byId("synth/PAN▼ 2");
        clickWords(pan.id);
        check(r::litCap(x.values()) == "synth.panning.menu" && r::lit(pan, x.values(), b)
                  && p::focusedId(r::dialParam(0, "synth.panning.menu"), b) == "synth.b.pan", "PAN: the left dial moves the focused layer's");
        clickWords(pan.id);
        check(r::litCap(x.values()).empty() && !r::lit(pan, x.values(), b), "PAN again: the dials are the amp envelope's");

        const auto &v1 = byId("synth/1"), &v2 = byId("synth/2");
        std::string steps;
        for (int i = 0; i < 4; ++i) {
            clickWords(v1.id);
            steps += r::lit(v1, x.values(), b) ? '1' : '-';
            steps += r::lit(v2, x.values(), b) ? '2' : '-';
        }
        check(steps == "1--212--", "AMP's VELOCITY steps 1, 2, both, off: " + steps);
        // FILTER's and OSC's go on and off (Shift + ENVELOPE pressed five times on the firmware, OS v1.66)
        for (const auto& [name, id] : {std::pair{"synth/VELOCITY 2", "synth.b.filter.vel"}, {"synth/VELOCITY", "synth.b.osc.env.vel"}}) {
            std::string states;
            for (int i = 0; i < 4; ++i) {
                clickWords(name);
                const bool lit = r::lit(byId(name), x.values(), b);
                states += lit == (x.raw[id] == 1.0f) ? (lit ? '1' : '0') : '?';
            }
            check(states == "1010", std::string(id) + " goes on and off: " + states);
        }

        const auto& pattern = byId("synth/VOICE");
        clickWords(pattern.id);
        check(x.raw["synth.b.arp.pattern"] == 1.0f && r::lit(pattern, x.values(), b) && r::litCap(x.values()) == "synth.arp.menu2",
              "PATTERN: on, its page shown");
        x.raw["synth.b.arp.pattern"] = 7.0f;
        clickWords(pattern.id);
        check(x.raw["synth.b.arp.pattern"] == 0.0f && !r::lit(pattern, x.values(), b), "PATTERN again: off");
        auto kept = b;
        kept.pattern = 7;
        const auto on = r::click(pattern, x.values(), kept);
        check(!on.empty() && on.back() == r::Edit{"synth.b.arp.pattern", 7.0f}, "and on: the pattern it was on");

        clickWords("layer/SECTION 2");
        check(x.raw["synth.fx.group"] == 1.0f && x.raw["piano.fx.group"] == 0.0f, "SECTION groups the SYNTH layers' effects");
        clickWords("layer/SECTION");
        check(x.raw["piano.fx.group"] == 1.0f, "PIANO's SECTION, PIANO's");
        // FILTER's, the LFO's and the arpeggiator's (patch-nav ticket 18)
        for (const auto& [lamp, id] : {std::pair{"synth/SECTION 2", "synth.filter.group"}, {"synth/SECTION", "synth.lfo.group"}, {"synth/VIBRATO", "synth.arp.group"}}) {
            clickWords(lamp);
            check(x.raw[id] == 1.0f, std::string("its SECTION puts on ") + id);
        }

        check(clickWords("menu/LIST") == "programs" && clickWords("piano/LIST") == "pianos"
                  && clickWords("synth/LIST 2") == "samples" && clickWords("synth/LIST 3") == "samples",
              "the four LIST ask for their list");
        for (const auto& k : r::kButtons)
            if (k.action == r::Button::clock) {
                const auto key = r::hit((k.x0 + k.x1) / 2, (k.y0 + k.y1) / 2, x.values(), b);
                const auto& lamp = byId("menu/TAP/SET▼");
                const auto over = r::hit(lamp.x, lamp.y, x.values(), b);
                check(key.command == r::Command::page && key.page == "clock" && key.edits.empty() && over.page == "clock",
                      "TAP/SET and its lamp ask for the MASTER CLOCK page");
                p::Focus paged = b;
                paged.page = "clock";
                check(r::lit(lamp, x.values(), paged) && !r::lit(lamp, x.values(), b), "the lamp is lit while it shows");
            }
        for (const auto& k : r::kButtons)
            if (k.action == r::Button::tap) {
                const auto pressed = [&](bool shift) { return r::hit((k.x0 + k.x1) / 2, (k.y0 + k.y1) / 2, x.values(), p::Focus("synth", "a", "b"), shift); };
                check(k.id == std::string_view("layer/ANALOG") && pressed(false).command == r::Command::delayTap && pressed(false).edits.empty(),
                      "DELAY's TAP/SET asks for a tap, and flips nothing");
                const auto shifted = pressed(true);
                check(shifted.command == r::Command::none && shifted.edits == std::vector<r::Edit>{{"synth.b.delay.analog", 1.0f}}, "with Shift, for ANALOG");
            }
        x.raw["synth.b.mode"] = 1.0f;
        check(clickWords("synth/LIST 2") == "none", "no samples to list on an ANALOG layer");
        p::Focus listing = b;
        listing.list = "pianos";
        check(r::lit(byId("piano/LIST"), x.values(), listing) && !r::lit(byId("menu/LIST"), x.values(), listing)
                  && !r::lit(byId("piano/LIST"), x.values(), b), "the open list's lamp alone is lit");

        // MST CLK: each section's own, of the layer its controls edit
        p::Focus effects = b;
        effects.fx = "synth";
        effects.fxSynth = "b";
        for (const auto& [lamp, param] : {std::pair{"synth/MST CLK", "synth.b.arp.mstclk"}, std::pair{"synth/MST CLK 2", "synth.b.lfo.mstclk"},
                                          std::pair{"layer/MST CLK 2", "synth.b.delay.mstclk"},
                                          std::pair{"layer/MST CLK", "synth.b.mod1.mstclk"}}) {
            const auto& l = byId(lamp);
            x.apply(r::hit((l.label[0] + l.label[2]) / 2, (l.label[1] + l.label[3]) / 2, x.values(), effects).edits);
            check(x.raw[param] == 1.0f && r::lit(l, x.values(), effects), std::string(lamp) + " lights " + param);
        }

        // PIANO SELECT: the key and the arrows ask for a piano and move no parameter; the arrow lit is the
        // loaded piano's type, whatever the parameter says
        for (const auto& k : r::kButtons)
            if (k.action == r::Button::pianotype) {
                const auto t = r::hit((k.x0 + k.x1) / 2, (k.y0 + k.y1) / 2, x.values(), b);
                check(t.command == r::Command::pianoType && t.pianoType.empty() && t.edits.empty(), "TYPE asks for the next type");
            }
        p::Focus typed = b;
        typed.pianoType = "CLAV";
        x.raw["piano.a.select"] = x.raw["piano.b.select"] = 0.0f;
        int asked = 0, shown = 0;
        for (const auto& a : r::kArrows)
            if (r::pianoTypeArrow(a)) {
                const auto t = r::hit(a.x, a.y, x.values(), typed);
                asked += t.command == r::Command::pianoType && t.pianoType == a.option && t.edits.empty();
                shown += r::arrowLit(a, x.values(), typed) == (std::string_view(a.option) == "CLAV") && !r::arrowLit(a, x.values(), b);
            }
        check(asked == 6 && shown == 6, "each arrow asks for its type, and only the loaded piano's is lit");

        listing.page = "piano.info";
        check(r::lit(byId("piano/INFO"), x.values(), listing) && !r::lit(byId("piano/INFO"), x.values(), b), "INFO's lamp lights while its page is open");

        // the words of every clickable lamp: the same as the lamp, and clear of every other lamp's
        int words = 0, bad = 0;
        x.raw["synth.b.mode"] = 0.0f;
        for (const auto& l : r::kLamps) {
            if (l.label[2] == 0.0f) continue;
            ++words;
            if (l.kind == r::Lamp::typed) {   // FX FOCUS is on A
                const std::string own = r::resolved(l.param, b), type = own.substr(0, own.rfind('.')) + ".type";
                x.raw[type] = float(r::optionIndex(type, l.options[0]));
            }
            const auto at = r::hit(l.x, l.y, x.values(), b);
            bool ok = at.command != r::Command::none || !at.edits.empty();
            for (const float px : {l.label[0], l.label[2]})
                for (const float py : {l.label[1], l.label[3]}) ok = ok && at == r::hit(px, py, x.values(), b);
            for (const auto& o : r::kLamps)
                if (&o != &l && (o.param != l.param || o.kind == r::Lamp::typed)) ok = ok && !r::onLabel(l, o.x, o.y);
            if (!ok) ++bad, std::printf("    %s\n", l.id);
        }
        check(words == 53 && bad == 0, "53 lamps answer on their words, each its own");
        // STORE AS (patch-nav ticket 24): its lamp, and Shift + STORE; STORE alone stores
        const auto as = r::hit(byId("menu/STORE AS...").x, byId("menu/STORE AS...").y, x.values(), b);
        check(as.command == r::Command::page && as.page == "store.as", "STORE AS's lamp opens its page");
        for (const auto& k : r::kButtons)
            if (k.action == r::Button::store) {
                const auto shifted = r::hit((k.x0 + k.x1) / 2, (k.y0 + k.y1) / 2, x.values(), b, true);
                check(shifted.command == as.command && shifted.page == as.page, "and so does Shift + STORE");
                check(r::hit((k.x0 + k.x1) / 2, (k.y0 + k.y1) / 2, x.values(), b).command == r::Command::programStore, "STORE alone stores");
            }
        check(r::hit(537.0f, 440.0f, x.values(), b).edits.empty(), "calibration: below PED NOISE's words, nothing");
    }

    // the Morphs (patch-nav ticket 17): a knob's lamp, for the focused layers; CLEAR MORPH's sources
    {
        State x;
        p::Focus b("synth", "b", "c");
        b.glow = [](const std::string& id) { return id == "synth.b.filter.freq" ? 0.15f : id == "synth.c.delay.mix" ? 1.0f : 0.0f; };
        std::string lit;
        int morphs = 0;
        p::Focus a = b;
        a.synth = a.fxSynth = "a";
        for (const auto& l : r::kLamps) {
            if (l.kind != r::Lamp::morph) continue;
            ++morphs;
            const std::string param = l.param;
            if (r::lit(l, x.values(), b)) lit += param + " ";
            check(r::glow(l, x.values(), b) == b.glow(r::resolved(l.param, b)), param + ": as bright as its Morph");
            check(!r::lit(l, x.values(), a), param + ": layer A has no Morph, its lamp is dark");
            check(std::string(l.sprite).starts_with("lamp_green"), param + ": its lamp is green");
            const auto away = [&](const r::Knob& k) { return std::hypot(k.x - l.x, k.y - l.y); };
            const auto& knob = *std::min_element(std::begin(r::kKnobs), std::end(r::kKnobs), [&](const auto& m, const auto& n) { return away(m) < away(n); });
            check(knob.param != nullptr && knob.param == param, param + ": its lamp is by its knob");
        }
        check(morphs == 19 && lit == "synth.filter.freq delay.mix ", "the lamps of the two knobs a Morph moves, of 19: " + lit);

        const auto& clear = byId("menu/CLEAR MORPH");
        const auto at = [&](bool shift) {
            const auto& key = button("morph.at");
            return r::hit((key.x0 + key.x1) / 2, (key.y0 + key.y1) / 2, x.values(), b, shift);
        };
        const auto words = [&] { return r::hit((clear.label[0] + clear.label[2]) / 2, (clear.label[1] + clear.label[3]) / 2, x.values(), b); };
        check(at(true).command == r::Command::clearMorph && at(true).morphs == 2 && at(true).edits.empty(), "Shift + A.T. clears A.T.'s, and leaves its key");
        const auto pressed = [&] { return at(false); };
        check(pressed().command == r::Command::morph && pressed().edits == std::vector<r::Edit>{{"morph.at", 1.0f}}, "without Shift: it lights, to assign");
        x.raw["morph.wheel"] = 1.0f;
        x.apply(pressed().edits);
        check(r::litMorphs(x.values()) == 2, "alone: WHEEL goes out");
        x.apply(pressed().edits);
        check(r::litMorphs(x.values()) == 0, "and out again");
        x.raw["synth.b.filter.freq"] = 0.0f;
        const auto start = r::knobHint("synth.b.filter.freq", x.values()), both = r::morphHint("synth.b.filter.freq", x.values(), 1.0f);
        x.raw["synth.b.filter.freq"] = 1.0f;
        const auto end = r::knobHint("synth.b.filter.freq", x.values());
        check(both->label == start->label && both->value == start->value + "|" + end->value && start->value != end->value, "a Morph being set: " + both->label + " " + both->value);
        check(words().command == r::Command::clearMorph && words().morphs == 0, "CLEAR MORPH with no key lit names no source");
        x.raw["morph.wheel"] = x.raw["morph.ctrlped"] = 1.0f;
        check(words().morphs == 5, "with WHEEL and CTRLPED lit, those two");
    }

    // the split's three lamps and its hold (patch-nav ticket 22)
    {
        State x;
        p::Focus f("synth");
        f.split.point = {true, false, true};
        const auto lamps = [&] {
            std::string lit;
            for (const char* id : {"menu/ON/SET▼ 2", "menu/ON/SET▼", "menu/ON/SET▼ 3"}) lit += r::lit(byId(id), x.values(), f) ? '1' : '0';
            return lit;
        };
        check(lamps() == "000", "SPLIT off: its three lamps dark");
        x.raw["split.on"] = 1.0f;
        check(lamps() == "101", "Low and High in use: the two outer lamps");
        x.raw["split.on"] = 0.0f;
        x.apply(r::hold(button("split.on"), x.values(), f));
        check(x.raw["split.on"] == 1.0f && r::heldPage(button("split.on")) == "split", "SPLIT held leaves it on, with its page");
        x.apply(r::hold(button("transp.on"), x.values(), f));
        check(x.raw["transp.on"] == 1.0f && r::heldPage(button("transp.on")) == "transpose", "TRANSP held leaves it on, with its page");
        check(r::heldPage(button("fx.on")).empty(), "another toggle's key has none");
        // PSTICK/RNG's lamp (manual p. 28), which its press flipped: the focused layer's alone
        x.apply(r::hold(byId("synth/PSTICK/RNG▼"), x.values(), p::Focus("synth", "c")));
        check(x.raw["synth.c.pedal.pstick"] == 1.0f && x.raw.count("synth.a.pedal.pstick") == 0, "PSTICK/RNG held leaves it on");
        check(r::heldPage(byId("synth/PSTICK/RNG▼")) == "bend", "with its page");
        check(r::heldPage(byId("synth/SUSTPED")).empty() && r::hold(byId("synth/SUSTPED"), x.values(), f).empty()
                  && r::heldPage(byId("piano/PSTICK")).empty(), "another lamp has none, nor has PIANO's, always 2 semitones");
        // TRANSP's press turns it on or off, and asks for its page
        const auto& key = button("transp.on");
        for (const float was : {0.0f, 1.0f}) {
            x.raw["transp.on"] = was;
            const auto t = r::hit((key.x0 + key.x1) / 2, (key.y0 + key.y1) / 2, x.values(), f, false);
            x.apply(t.edits);
            check(t.command == r::Command::page && t.page == "transpose" && x.raw["transp.on"] == 1.0f - was, "TRANSP pressed: its page asked for, and turned");
        }
    }

    // ALL FX OFF (patch-nav ticket 16): the layers the firmware writes, GROUP and GLOBAL counted
    {
        const auto off = [&](const p::Focus& f, std::initializer_list<const char*> lit) {
            State x;
            for (const char* id : lit) x.raw[id] = 1.0f;
            std::map<std::string, int> per;   // layer: how many of its units go off
            for (const auto& e : r::click(byId("layer/ALL FX OFF"), x.values(), f)) {
                check(e.raw == 0.0f && e.param.ends_with(".on") && p::parameter(e.param) != nullptr, e.param + " off");
                ++per[e.param.substr(0, 7)];   // `piano.a`, `synth.a`
            }
            std::string said;
            for (const auto& [layer, n] : per) said += layer + ":" + std::to_string(n) + " ";
            return said;
        };
        const p::Focus piano("piano", "a", "b", "a", "b"), synth("synth", "a", "b", "a", "b");
        check(off(piano, {}) == "piano.b:6 ", "FX FOCUS on PIANO: the six units of its FX layer focus");
        check(off(synth, {}) == "synth.b:6 ", "on SYNTH: the FX layer focus's six, not SYNTH FOCUS's");
        check(off(synth, {"synth.fx.group"}) == "synth.a:6 synth.b:6 synth.c:6 ", "GROUP: the three SYNTH layers");
        check(off(piano, {"synth.fx.group"}) == "piano.b:6 ", "SYNTH's GROUP leaves PIANO's layers apart");
        check(off(piano, {"piano.fx.group"}) == "piano.a:6 piano.b:6 " && off(synth, {"piano.fx.group"}) == "synth.b:6 ",
              "PIANO's GROUP: its two layers, and no SYNTH one");
        check(off(piano, {"fx.global.delay"}) == "piano.a:1 piano.b:6 synth.a:1 synth.b:1 synth.c:1 ",
              "a GLOBAL DELAY goes off in every layer");
        const auto& init = byId("synth/INIT");
        check(r::hit(init.x, init.y, State{}.values(), synth).command == r::Command::soundInit, "SOUND INIT's lamp asks for it");
    }

    // what the display names while TEMPO turns: the subdivision, once its own layer's MST CLK is lit
    {
        State s;
        const auto hint = [&](const std::string& param) { return r::knobHint(param, s.values()); };
        s.raw["synth.b.delay.tempo"] = 41.0f * 128.0f / 16383.0f;
        s.raw["synth.a.delay.mstclk"] = 1.0f;
        const float turned = std::exchange(s.raw["synth.b.delay.tempo"], 0.0f);
        check(hint("synth.b.delay.tempo") == r::Hint{"Delay Tempo", "1500 ms"}, "TEMPO free, its time, another layer's MST CLK lit or not");
        s.raw["synth.b.delay.tempo"] = 1.0f;
        check(hint("synth.b.delay.tempo") == r::Hint{"Delay Tempo", "20 ms"}, "down to 20 ms");
        s.raw["synth.b.delay.tempo"] = turned;
        s.raw["synth.b.delay.mstclk"] = 1.0f;
        check(hint("synth.b.delay.tempo") == r::Hint{"Delay Tempo", "1/8D"}, "TEMPO under MST CLK: 1/8D");
        check(hint("synth.a.delay.tempo") == r::Hint{"Delay Tempo", "1/2"}, "its left end, 1/2");
        s.raw["synth.b.delay.tempo"] = 1.0f;
        check(hint("synth.b.delay.tempo") == r::Hint{"Delay Tempo", "1/64"}, "its right end, 1/64");
        s.raw["synth.b.delay.mix"] = 63.0f / 127.0f;
        check(hint("synth.b.delay.mix") == r::Hint{"Delay Mix", "4.9"}, "its DRY/WET, 0 to 10");
        s.raw["synth.b.arp.rate"] = 90.0f / 127.0f;
        check(hint("synth.b.arp.rate") == r::Hint{"Arpeggiator Rate", "266 bpm"}, "the arpeggiator's RATE free: its tempo");
        s.raw["synth.b.arp.mstclk"] = 1.0f;
        check(hint("synth.b.arp.rate") == r::Hint{"Arpeggiator Rate", "1/16"}, "RATE 90 under MST CLK: 1/16");
        s.raw["synth.b.lfo.rate"] = 90.0f / 127.0f, s.raw["synth.b.lfo.mstclk"] = 1.0f;
        check(hint("synth.b.lfo.rate") == r::Hint{"LFO Rate", "1/8T"}, "the LFO's, its own list: 1/8T");
        s.raw["piano.a.mod1.rate"] = 73.0f / 127.0f, s.raw["piano.a.mod1.mstclk"] = 1.0f, s.raw["piano.a.mod1.type"] = 5.0f;
        check(hint("piano.a.mod1.rate") == r::Hint{"Mod 1 Rate", "1/4"}, "MOD 1's PUMP: 1/4");
        s.raw["piano.a.mod1.type"] = 2.0f;
        check(hint("piano.a.mod1.rate") == r::Hint{"Mod 1 Rate", "5.7"}, "RM, which the clock does not move: 0 to 10");
        s.raw["piano.a.mod1.type"] = 4.0f;
        check(hint("piano.a.mod1.rate").has_value(), "WAH: its subdivision");
        s.raw["piano.a.mod1.variation"] = 1.0f;
        check(hint("piano.a.mod1.rate") == r::Hint{"Mod 1 Rate", "5.7"}, "WAH VARIATION, the pedal's: 0 to 10");
        // GLOBAL by its lamp, its word and Shift + ON: the same words, on then off; a plain ON's none
        std::string globals;
        for (const auto& l : r::kLamps) {
            if (l.param == nullptr || !std::string_view(l.param).starts_with("fx.global.")) continue;
            const std::string id = l.param;
            const auto& on = button(r::unitOn(id).c_str());
            std::string said[3];
            for (int way = 0; way < 3; ++way)
                for (int i = 0; i < 2; ++i) {
                    const auto edits = way == 0 ? r::hit(l.x, l.y, s.values(), "synth").edits
                                     : way == 1 ? r::hit((l.label[0] + l.label[2]) / 2, (l.label[1] + l.label[3]) / 2, s.values(), "synth").edits
                                                : r::press(on, s.values(), "synth", true);
                    s.apply(edits);
                    const auto h = edits.empty() ? std::nullopt : hint(edits.front().param);
                    said[way] += (h && !h->slider ? h->label + ": " + h->value : "?") + (i == 0 ? ", " : "");
                }
            check(said[0] == said[1] && said[0] == said[2], id + ": lamp, word and Shift + ON say the same: " + said[0] + " / " + said[1] + " / " + said[2]);
            globals += said[0] + "\n";
            const auto plain = r::press(on, s.values(), "synth");
            check(!plain.empty() && !hint(plain.front().param), id + ": a plain ON says nothing");
        }
        for (const char* unit : {"Mod 1", "Mod 2", "Amp", "Compressor", "Delay", "Reverb"})
            check(globals.find(std::string(unit) + " Global: On, " + unit + " Global: Off\n") != std::string::npos, std::string(unit) + " Global, On then Off");
        // OCTAVE SHIFT's keys: the firmware's words and its slider
        const p::Focus onB("synth", "b", "b", "b");
        s.raw["piano.b.octave"] = s.raw["synth.b.octave"] = 2.0f;
        for (const char* section : {"piano", "synth"}) {
            const std::string own = std::string(section) + ".b.octave";
            std::string said;
            for (const auto action : {r::Button::up, r::Button::down, r::Button::down, r::Button::down}) {
                for (const auto& b : r::kButtons)
                    if (b.action == action && b.param == std::string(section) + ".octave") s.apply(r::press(b, s.values(), onB));
                const auto h = hint(own);
                said += h && h->label == "Octave Shift" && h->slider && h->value == (*h->slider > 0 ? "+" : "") + std::to_string(*h->slider) ? h->value + " " : "? ";
            }
            check(said == "+1 0 -1 -2 ", own + ", up once then down three times: " + said);
        }
    }
    // every knob and fader of the panel says its name and value, at both ends
    {
        State s;
        const auto hint = [&](const std::string& param) { return r::knobHint(param, s.values()); };
        std::vector<std::string> params;
        for (const auto& k : r::kKnobs)
            if (k.param != nullptr)
                for (const p::Focus& f : {p::Focus{"piano", "a", "a", "b", "b"}, p::Focus{"synth", "c", "b"}}) params.push_back(r::resolved(k.param, f));
        for (const auto& f : r::kFaders)
            if (f.param != nullptr) params.push_back(r::resolved(f.param, "synth"));
        std::string silent;
        for (const auto& param : params)
            for (const float end : {0.0f, 1.0f}) {
                s.raw[param] = end;
                if (const auto h = hint(param); !h || h->label.empty() || h->value.empty()) silent += param + " ";
            }
        check(silent.empty() && params.size() > 50, "every knob and fader shows its value: " + silent);
        check(!hint("synth.a.osc.env.attack"), "known-bad: a display's dial, whose page shows it, has none");
        // the editor asks for a press's edits too: no switch nor list answers, but OCTAVE SHIFT and the GLOBALs
        std::string loud;
        for (const auto& param : p::kParameters) {
            const std::string id = param.id;
            if (param.kind != p::ParamKind::level && !id.ends_with(".octave") && !id.starts_with("fx.global.") && hint(id)) loud += id + " ";
        }
        check(loud.empty(), "no switch or list shows as a knob: " + loud);

        s.raw["piano.b.level"] = 0.0f, s.raw["synth.c.level"] = 100.0f / 127.0f, s.raw["synth.b.filter.freq"] = 64.0f / 127.0f;
        check(hint("piano.b.level") == r::Hint{"Level Piano B", "Off"} && hint("synth.c.level") == r::Hint{"Level Synth C", "-4.2 dB"}
                  && hint("synth.b.filter.freq") == r::Hint{"Filter Frequency", "554 Hz"}, "the faders in dB, FREQ in Hz");
        // the controls a setting makes another: RES/FREQ HP, LFO MOD AMT, the amp's MID
        s.raw["synth.b.filter.res"] = s.raw["synth.b.lfo.amount"] = 1.0f, s.raw["synth.b.amp.mid"] = 0.5f;
        s.raw["synth.b.filter.type"] = 1.0f, s.raw["synth.b.lfo.dest"] = 1.0f, s.raw["synth.b.amp.type"] = 3.0f;
        check(hint("synth.b.filter.res") == r::Hint{"Filter Resonance", "10.0"} && hint("synth.b.lfo.amount") == r::Hint{"LFO Amount", "10.0"}
                  && hint("synth.b.amp.mid") == r::Hint{"EQ Middle", " 0.0 dB"}, "RESONANCE, the LFO on OSC CTRL, TWIN's MID");
        s.raw["synth.b.filter.type"] = 3.0f, s.raw["synth.b.lfo.dest"] = 2.0f, s.raw["synth.b.amp.type"] = 4.0f;
        check(hint("synth.b.filter.res") == r::Hint{"HP Frequency", "32 kHz"} && hint("synth.b.lfo.amount") == r::Hint{"LFO Amount", "48.0 semi"}
                  && hint("synth.b.amp.mid") == r::Hint{"Filter Resonance", "5.0"}, "LP+HP's frequency, the LFO on PITCH, LP's resonance");
    }

    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
