// What pressing or dragging each part of the panel does, against the
// generated table: every opening either names what it moves or is declared
// an output, and the steps, picks and drags land where the panel says.
//
// Framework-free, like panel_bridge_test: the decisions live in
// source/plugin/PanelGesture.h, and the editor only carries them to the host.

#include "../source/plugin/PanelGesture.h"

#include <cmath>
#include <cstring>
#include <iostream>
#include <string>

namespace {

using namespace nordvst::panel;

int failures = 0;

void check(bool ok, const std::string& what) {
    if (ok) return;
    std::cerr << "  FAIL  " << what << "\n";
    ++failures;
}

const Opening& part(const char* id) {
    if (const auto* o = opening(id)) return *o;
    std::cerr << "  no opening " << id << "\n";
    std::exit(1);
}

// Every opening is accounted for: it moves a parameter, or it is one of the
// declared outputs and editor-owned caps.
void everyPartIsAccountedFor() {
    int moving = 0;
    for (const auto& o : kOpenings) {
        const auto g = gestureFor(o, 0.25f, "piano");
        if (g.action != Action::none) {
            check(g.param != nullptr, std::string(o.id) + ": an action with no parameter");
            ++moving;
            continue;
        }
        const bool output = o.kind == Kind::display || o.kind == Kind::ladder;
        const bool indicator = o.kind == Kind::lamp
                               && std::strcmp(std::strrchr(o.id, '.'), ".lamp") == 0;
        const bool editorOwned = std::strncmp(o.id, "program.", 8) == 0;
        check(output || indicator || editorOwned, std::string(o.id) + ": does nothing");
    }
    check(moving > 100, "most of the panel moves something (" + std::to_string(moving) + ")");
}

void knobsAndFadersDrag() {
    for (const char* id : {"master.level", "synth.filter.freq", "piano.a.level"}) {
        const auto g = gestureFor(part(id), 0.5f, "piano");
        check(g.action == Action::drag, std::string(id) + " drags");
    }
    check(dragged(0.5f, 10.0f, false) > 0.5f, "up raises");
    check(dragged(0.5f, -10.0f, false) < 0.5f, "down lowers");
    check(dragged(0.9f, 1000.0f, false) == 1.0f, "held at the top");
    check(dragged(0.1f, -1000.0f, false) == 0.0f, "held at the bottom");
    check(std::fabs(dragged(0.0f, kDragTravelMm, false) - 1.0f) < 1.0e-6f, "one travel is the whole range");
    const float coarse = dragged(0.5f, 5.0f, false) - 0.5f, fine = dragged(0.5f, 5.0f, true) - 0.5f;
    check(std::fabs(fine * 10.0f - coarse) < 1.0e-5f, "fine is a tenth");
}

void capsToggle() {
    const auto g = gestureFor(part("split.on"), 0.5f, "piano");
    check(g.action == Action::toggle && std::strcmp(g.param->id, "split.on") == 0, "SPLIT toggles itself");
    check(gestureFor(part("preset.piano.lamp"), 0.5f, "piano").action == Action::none, "a cap's lamp is an indicator");
}

void listsStepAndPick() {
    // .select steps one on and wraps, OFF included
    const auto sel = gestureFor(part("piano.zone.select"), 0.5f, "piano");
    check(sel.action == Action::step && sel.step == 1 && sel.wrap, "a .select cap steps on, wrapping");
    check(stepped(3, 4, 1, true) == 0, "past the last is the first");
    // OCTAVE's two caps move and stop
    const auto up = gestureFor(part("piano.octave.up"), 0.5f, "piano");
    const auto down = gestureFor(part("piano.octave.down"), 0.5f, "piano");
    check(up.action == Action::step && up.step == 1 && !up.wrap, "OCTAVE up");
    check(down.action == Action::step && down.step == -1 && !down.wrap, "OCTAVE down");
    check(stepped(4, 5, 1, false) == 4 && stepped(0, 5, -1, false) == 0, "OCTAVE stops at its ends");
    check(std::strcmp(up.param->id, "piano.a.octave") == 0, "OCTAVE's caps move piano.octave");
    // a lamp picks its own option
    const auto lamp = gestureFor(part("piano.unison.2"), 0.5f, "piano");
    check(lamp.action == Action::pick && std::strcmp(lamp.param->id, "piano.a.unison") == 0
              && std::strcmp(lamp.param->options[lamp.option], "2") == 0,
          "UNISON's 2 lamp picks 2");
    // the paddle: the upper half steps back, the lower on, both wrapping
    const auto top = gestureFor(part("piano.select"), 0.2f, "piano");
    const auto bottom = gestureFor(part("piano.select"), 0.8f, "piano");
    check(top.action == Action::step && top.step == -1 && top.wrap, "paddle top steps back");
    check(bottom.action == Action::step && bottom.step == 1 && bottom.wrap, "paddle bottom steps on");
}

// MOD 2's parts edit the layer FX FOCUS lights; its caps pick the layer.
void focusPicksTheLayer() {
    const auto rate = gestureFor(part("mod2.rate"), 0.5f, "synth");
    check(rate.action == Action::drag && std::strcmp(rate.param->id, "synth.a.mod2.rate") == 0,
          "MOD 2 RATE moves the focused layer's rate (SYNTH: the FX layer focus's, A by default)");
    const auto type = gestureFor(part("mod2.type.select"), 0.5f, "piano");
    check(type.action == Action::step && std::strcmp(type.param->id, "piano.a.mod2.type") == 0
              && type.wrap, "MOD 2's selector steps piano.a.mod2.type");
    const auto spin = gestureFor(part("mod2.type.spin"), 0.5f, "piano");
    check(spin.action == Action::pick && spin.option == 5, "the SPIN arrow is the sixth type");
    const auto variation = gestureFor(part("mod2.variation"), 0.5f, "synth");
    check(variation.action == Action::toggle && std::strcmp(variation.param->id, "synth.a.mod2.variation") == 0,
          "VARIATION toggles the focused layer's");
    const auto pick = gestureFor(part("fx.focus.synth.pick"), 0.5f, "piano");
    check(pick.action == Action::pick && std::strcmp(pick.param->id, "fx.focus") == 0 && pick.option == 1,
          "the SYNTH cap picks SYNTH");
    check(gestureFor(part("fx.focus.piano"), 0.5f, "synth").action == Action::pick, "FOCUS's lamp is its option");
    check(gestureFor(part("master.level"), 0.5f, "synth").param == parameter("master.level"),
          "a part outside the focused blocks ignores the focus");
    // the processor reads kFx2Type as 2 x the type's index + VARIATION, so the
    // list must run in the firmware's order
    const char* order[] = {"PHAS", "FLANG", "CHOR", "VIBE", "ENS", "SPIN"};
    for (const char* layer : {"piano.b.mod2.type", "synth.a.mod2.type", "synth.c.mod2.type"}) {
        const auto* list = parameter(layer);
        check(list != nullptr && list->optionCount == 6, std::string(layer) + " has six types");
        for (int i = 0; list != nullptr && i < 6; ++i)
            check(std::strcmp(list->options[i], order[i]) == 0, std::string(layer) + " runs in kFx2Type order");
    }
}

}  // namespace

// A name with no lamp lights the two either side of it, and only it: DELAY's
// FLAM lights CHOR and VIBE, BP both filters; OFF, at an end, lights nothing.
void lamplessNamesLightTheirNeighbours() {
    const auto* effects = parameter("piano.a.delay.effects");   // OFF CHOR FLAM VIBE SPACE ENS
    const auto* filter = parameter("piano.a.delay.filter");     // OFF HP BP LP
    if (effects == nullptr || filter == nullptr) {
        check(false, "the DELAY lists exist");
        return;
    }
    check(lampShows("delay.effects", *effects, 1, 2) && lampShows("delay.effects", *effects, 3, 2),
          "FLAM lights CHOR and VIBE");
    check(lampShows("delay.effects", *effects, 3, 4) && lampShows("delay.effects", *effects, 5, 4),
          "SPACE lights VIBE and ENS");
    check(lampShows("delay.filter", *filter, 1, 2) && lampShows("delay.filter", *filter, 3, 2),
          "BP lights HP and LP");
    // the known-bad ones: a name with its own lamp, an end, a name two away
    check(!lampShows("delay.effects", *effects, 1, 3), "VIBE does not light CHOR");
    check(!lampShows("delay.effects", *effects, 1, 0), "OFF lights nothing");
    check(!lampShows("delay.effects", *effects, 5, 2), "FLAM does not light ENS");
}

// WAVEFORM SELECT takes over the three dials under the SYNTH display (analog-port
// ticket 05): lit, they turn TYPE / CAT / WAVE through their lists; dark, the envelope.
// The oscillator's ENVELOPE takes them the same way (ticket 06).
void waveformTakesTheDials() {
    // the parameters are layer A's, which SYNTH FOCUS chooses by default (ticket 19)
    const char* dials[] = {"synth.attack", "synth.decay", "synth.release"};
    const char* own[] = {"synth.a.attack", "synth.a.decay", "synth.a.release"};
    const char* waves[] = {"synth.a.osc.type", "synth.a.osc.cat", "synth.a.osc.wave"};
    for (int i = 0; i < 3; ++i) {
        const auto lit = gestureFor(part(dials[i]), 0.5f, "piano", "synth.waveform");
        const auto dark = gestureFor(part(dials[i]), 0.5f, "piano");
        check(lit.action == Action::drag && std::strcmp(lit.param->id, waves[i]) == 0,
              std::string(dials[i]) + " turns " + waves[i] + " with WAVEFORM lit");
        check(dark.action == Action::drag && std::strcmp(dark.param->id, own[i]) == 0,
              std::string(dials[i]) + " is itself with WAVEFORM dark");
    }
    // calibration: a part the cap does not take over keeps its parameter
    const auto res = gestureFor(part("synth.filter.res"), 0.5f, "piano", "synth.waveform");
    check(std::strcmp(res.param->id, "synth.a.filter.res") == 0, "a dial outside the context stays itself");
    const auto other = gestureFor(part("synth.attack"), 0.5f, "piano", "synth.other");
    check(std::strcmp(other.param->id, "synth.a.attack") == 0, "an unknown cap takes no dial");
    // the oscillator's ENVELOPE takes the same dials for its own times (ticket 06)
    const char* times[] = {"synth.a.osc.env.attack", "synth.a.osc.env.decay", "synth.a.osc.env.release"};
    for (int i = 0; i < 3; ++i) {
        const auto env = gestureFor(part(dials[i]), 0.5f, "piano", "synth.osc.env");
        check(env.action == Action::drag && std::strcmp(env.param->id, times[i]) == 0,
              std::string(dials[i]) + " turns " + times[i] + " with ENVELOPE lit");
    }
    check(gestureFor(part("synth.waveform"), 0.5f, "piano").action == Action::toggle, "WAVEFORM toggles");
}

// SYNTH FOCUS (ticket 19): a SYNTH part edits the focused layer's parameter, a dial its context's
// on that layer; KB ZONE stays the section's and the effects FX FOCUS's.
void synthFocusPicksTheLayer() {
    const auto b = gestureFor(part("synth.filter.freq"), 0.5f, Focus("piano", "b"));
    check(b.action == Action::drag && std::strcmp(b.param->id, "synth.b.filter.freq") == 0,
          "FREQ edits layer B while SYNTH FOCUS is B");
    const auto c = gestureFor(part("synth.attack"), 0.5f, Focus("piano", "c"), "synth.waveform");
    check(c.action == Action::drag && std::strcmp(c.param->id, "synth.c.osc.type") == 0,
          "a dial turns layer C's TYPE with WAVEFORM lit and SYNTH FOCUS on C");
    check(focusedId("synth.zone", Focus("piano", "b")) == "synth.b.zone", "KB ZONE is SYNTH FOCUS's layer's");
    check(focusedId("mod2.rate", Focus("synth", "b")) == "synth.a.mod2.rate", "the effects follow FX FOCUS, not SYNTH FOCUS");
    // ticket 21: FX FOCUS on SYNTH edits the layer the FX layer focus names; on PIANO, PIANO's
    check(focusedId("mod2.rate", Focus("synth", "a", "c")) == "synth.c.mod2.rate", "the effects follow the FX layer focus");
    check(focusedId("reverb.on", Focus("piano", "a", "c")) == "piano.a.reverb.on", "FX FOCUS on PIANO edits PIANO's");
    // two-pianos ticket 02: PIANO's parts follow PIANO FOCUS, its effects PIANO's FX layer focus
    const Focus both("piano", "a", "c", "b", "a");
    check(focusedId("piano.touch", both) == "piano.b.touch" && focusedId("piano.zone.2", both) == "piano.b.zone.2",
          "KB TOUCH and KB ZONE's lamps are PIANO FOCUS's layer's");
    check(focusedId("mod2.rate", both) == "piano.a.mod2.rate"
              && focusedId("mod2.rate", Focus("piano", "a", "c", "a", "b")) == "piano.b.mod2.rate",
          "PIANO's effects follow its FX layer focus, not PIANO FOCUS");
    check(focusedId("piano.a.level", both) == "piano.a.level", "calibration: a fader is its own layer's");
    const auto delay = gestureFor(part("delay.tempo"), 0.5f, Focus("synth", "a", "b"));
    check(delay.action == Action::drag && std::strcmp(delay.param->id, "synth.b.delay.tempo") == 0,
          "TEMPO drags layer B's while the FX layer focus is B");
    check(focusedId("synth.voice.mono", Focus("piano", "c")) == "synth.c.voice.mono", "a layered part's lamp follows it");
}

int main() {
    everyPartIsAccountedFor();
    synthFocusPicksTheLayer();
    waveformTakesTheDials();
    lamplessNamesLightTheirNeighbours();
    knobsAndFadersDrag();
    capsToggle();
    listsStepAndPick();
    focusPicksTheLayer();
    if (failures) {
        std::cerr << failures << " failed\n";
        return 1;
    }
    std::cout << "panel gestures: all cases pass\n";
    return 0;
}