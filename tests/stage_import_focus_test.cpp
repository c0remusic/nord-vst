// Which layer a Stage program's panel shows (ticket 23, point 13), on programs built field by field:
// the import writes SYNTH FOCUS and FX FOCUS from the program, so the SYNTH controls and their lamps
// show a layer the program plays, not the one the last program left focused. Framework-free, no corpus.
//
// The program stores both: synth.layerFocusSyn_I and common.fxSectionFocus (0 ORGAN, 1 PIANO, 2 SYNTH).
// Of the 554 factory programs with SYNTH on, 528 store a focus on a layer scene I plays; 26 a layer it
// does not (A alone on, focus B): those focus the first layer played (ASSUMED: what the hardware
// shows then is not read). The 10 with SYNTH on and the ORGAN focused (no ORGAN here) focus SYNTH.
//
// Seen red on the known-bad input, the import before point 13: neither focus written.

#include "../source/plugin/StageImport.h"

#include <cstdio>
#include <map>
#include <string>

namespace {

namespace ns4 = nordvst::ns4;
namespace panel = nordvst::panel;

int failures = 0;

void check(bool ok, const std::string& what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

// The value the import writes to `id` (the last one, as in the processor), -1 for none.
float imported(const ns4::Program& p, const std::string& id) {
    float found = -1.0f;
    for (const auto& v : panel::importSynthLayers(p, [](std::uint32_t, int) { return false; }).values)
        if (v.id == id) found = v.value;
    return found;
}

// SYNTH on or off, with the layers `enabled` (bit 0 A), the stored layer focus `focus` (0 A), and the
// stored FX section focus `section`.
ns4::Program program(int enabled, int focus, int section, bool synth = true) {
    using ns4::field;
    ns4::Program p;
    p.set(field("common.sectionEnableSyn_I"), synth ? 1 : 0);
    p.set(field("synth.layerEnableSyn_I"), enabled);
    p.set(field("synth.layerFocusSyn_I"), focus);
    p.set(field("common.fxSectionFocus"), section);
    return p;
}

}  // namespace

int main() {
    std::printf("Stage program focus\n");
    const char* f = panel::kSynthFocusParameter;
    check(imported(program(0b011, 1, 2), f) == 1.0f, "A and B on, B focused: SYNTH FOCUS on B, as stored");
    check(imported(program(0b100, 2, 2), f) == 2.0f, "C alone on and focused: SYNTH FOCUS on C");
    check(imported(program(0b001, 1, 2), f) == 0.0f, "A alone on, B stored: SYNTH FOCUS on A, the layer played");
    check(imported(program(0b110, 0, 2), f) == 1.0f, "B and C on, A stored: the first layer played, B");

    const char* x = panel::kFocusParameter;   // PIANO 0, SYNTH 1
    check(imported(program(1, 0, 1), x) == 0.0f, "the PIANO section focused: FX FOCUS on PIANO");
    check(imported(program(1, 0, 2), x) == 1.0f, "the SYNTH section focused: FX FOCUS on SYNTH");
    check(imported(program(1, 0, 0), x) == 1.0f, "the ORGAN focused, SYNTH on: FX FOCUS on SYNTH");
    check(imported(program(0, 0, 0, false), x) == 0.0f, "the ORGAN focused, SYNTH off: FX FOCUS on PIANO");

    // the section's switch apart from its layers' ON, which a section off keeps; none stored is A
    for (const bool section : {false, true}) {
        const auto p = program(0b110, 1, 2, section), none = program(0, 0, 2, section);
        const std::string what = section ? "a section on: " : "a section off: ";
        check(imported(p, "synth.section.on") == float(section) && imported(p, "synth.a.on") == 0.0f && imported(p, "synth.b.on") == 1.0f
                  && imported(p, "synth.c.on") == 1.0f, "SYNTH, " + what + "its switch, with B and C on as stored");
        check(imported(none, "synth.a.on") == 1.0f && imported(none, "synth.b.on") == 0.0f, "SYNTH, " + what + "no layer stored on is A");
        ns4::Program q;
        q.set(ns4::field("common.sectionEnablePno_I"), section);
        q.set(ns4::field("piano.layerEnablePno_I"), 0b10);
        std::map<std::string, float> piano;
        for (const auto& v : panel::importPianoLayers(q, [](std::uint32_t, int) { return false; }).values) piano[v.id] = v.value;
        check(piano.at("piano.section.on") == float(section) && piano.at("piano.a.on") == 0.0f && piano.at("piano.b.on") == 1.0f, "PIANO, " + what + "its switch, with B on as stored");
    }

    // KB HOLD, the section's, with each layer's EXCLUDE, and KB SYNC (patch-nav ticket 20)
    ns4::Program h = program(0b111, 0, 2);
    h.set(ns4::field("synthA.kbdHoldEnableLayer"), 1);
    h.set(ns4::field("synthB.kbdHoldEnableLayer"), 0);
    h.set(ns4::field("synthC.arpKbdSync"), 1);
    check(imported(h, "synth.kb.hold") == 0.0f, "the section's hold off: KB HOLD off");
    h.set(ns4::field("synth.kbdHoldEnableCommon"), 1);
    check(imported(h, "synth.kb.hold") == 1.0f && imported(h, "synth.a.kb.exclude") == 0.0f
              && imported(h, "synth.b.kb.exclude") == 1.0f,
          "it on and B's own off: KB HOLD on, EXCLUDE on B and not on A");
    check(imported(h, "synth.a.arp.kbsync") == 0.0f && imported(h, "synth.c.arp.kbsync") == 1.0f, "KB SYNC, each layer's");

    // the three GROUPs, each its own flag (patch-nav ticket 18)
    for (const auto& [flag, id] : {std::pair{ns4::field("synth.multiLayerFlt"), "synth.filter.group"},
                                   {ns4::field("synth.multiLayerLFO"), "synth.lfo.group"},
                                   {ns4::field("synth.multiLayerArp"), "synth.arp.group"}}) {
        ns4::Program g = program(0b111, 0, 2);
        g.set(flag, 1);
        float on = 0.0f;
        for (const char* other : panel::kSynthGroupParameters) on += imported(g, other);
        check(imported(g, id) == 1.0f && on == 1.0f, std::string("a program's flag puts on ") + id + " alone");
    }

    // LAYER EFFECTS ON, the program's (patch-nav ticket 26); on in every factory program
    for (const int on : {0, 1}) {
        h.set(ns4::field("common.fxEnable"), on);
        check(imported(h, "fx.on") == float(on), on ? "fxEnable 1: LAYER EFFECTS ON" : "fxEnable 0: off");
    }

    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
