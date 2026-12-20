// A Stage program's PIANO effects and GLOBAL flags (ticket 23), on programs built field by field: the
// PIANO layer's effects are read from the block of the layer it plays, pianoAFx or pianoBFx, as SYNTH's
// are, every PIANO effect parameter written (none left from the last program), with their Morphs;
// the import writes every GLOBAL flag, those a program cannot hold off. Framework-free, no corpus.
//
// Seen red on the known-bad input, the import before ticket 23: no `piano.<unit>.*` written.

#include "../source/plugin/StageImport.h"

#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <string_view>

namespace {

namespace ns4 = nordvst::ns4;
namespace panel = nordvst::panel;

int failures = 0;

void check(bool ok, const std::string& what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

std::map<std::string, float> valuesOf(const std::vector<panel::ImportedValue>& values) {
    std::map<std::string, float> m;
    for (const auto& v : values) m[v.id] = v.value;   // the last one written wins, as in the processor
    return m;
}

// The value written to `id`, -1 for none.
float at(const std::map<std::string, float>& values, const std::string& id) {
    const auto found = values.find(id);
    return found == values.end() ? -1.0f : found->second;
}

// A program with the PIANO section on, layer `layer` (1 A, 2 B) lit, and that layer's effects block set:
// MOD 1 on, kFx1Type 3 (TREM with VARIATION), AMOUNT 90 with a wheel Morph of 50, AMP JC Type I, DELAY
// on, REVERB DRY WET 100. The other layer's block holds other values.
ns4::Program program(int layer) {
    using ns4::field;
    ns4::Program p;
    p.set(field("common.sectionEnablePno_I"), 1);
    p.set(field("piano.layerEnablePno_I"), layer);
    const int b = layer == 2 ? 1 : 0;
    const auto set = [&](const ns4::Field& f, int v) { p.set(ns4::ofPianoFx(f, b), v); };
    const auto other = [&](const ns4::Field& f, int v) { p.set(ns4::ofPianoFx(f, 1 - b), v); };
    set(field("synthAFx.fx1Enable"), 1);
    set(field("synthAFx.fx1Type"), 3);
    set(field("synthAFx.fx1Amt"), 90);
    set(field("synthAFx.fx1Amt.morphWheel"), 50);
    set(field("synthAFx.ampTypeNew"), 3);
    set(field("synthAFx.dlyEnable"), 1);
    set(field("synthAFx.dlyClkEnable"), 1);
    set(field("synthAFx.fx1ClkEnable"), 1);
    set(field("synthAFx.rvbAmt"), 100);
    other(field("synthAFx.fx1Enable"), 0);
    other(field("synthAFx.fx1Type"), 10);
    other(field("synthAFx.rvbAmt"), 7);
    return p;
}

}  // namespace

int main() {
    std::printf("PIANO effects and GLOBAL flags\n");
    // pianoAFx and pianoBFx hold synthAFx's layout: every field at the same bits (ns4::ofPianoFx)
    int fields = 0, misplaced = 0;
    for (const ns4::Field& f : ns4::kFields) {
        const std::string_view key = f.key;
        if (!key.starts_with("synthAFx.")) continue;
        ++fields;
        for (int layer = 0; layer < 2; ++layer) {
            const ns4::Field g = ns4::ofPianoFx(f, layer);
            const std::string piano = std::string(layer == 0 ? "pianoAFx." : "pianoBFx.") + std::string(key.substr(9));
            bool found = false;
            for (const ns4::Field& h : ns4::kFields)
                found = found || (piano == h.key && h.block == g.block && h.bit == g.bit && h.width == g.width && h.enc == g.enc);
            misplaced += !found;
        }
    }
    check(fields > 50 && misplaced == 0,
          "every synthAFx field is at the same bits in pianoAFx and pianoBFx (" + std::to_string(fields) + " fields)");

    // every PIANO effect parameter the panel has is written
    const auto loads = [](std::uint32_t, int) { return true; };
    const auto a = panel::importPianoLayers(program(1), loads);
    const auto va = valuesOf(a.values);
    int params = 0, unwritten = 0;
    for (const auto& p : panel::kParameters) {
        const std::string id = p.id;
        bool effect = false;
        for (const char* l : panel::kPianoLayers)
            for (const char* unit : panel::kFocusedBlocks)
                effect = effect || id.starts_with(panel::layeredId("piano." + std::string(unit) + ".", l));
        if (!effect) continue;
        ++params;
        if (va.count(id) == 0) {
            std::printf("    not written: %s\n", id.c_str());
            ++unwritten;
        }
    }
    check(params > 60 && unwritten == 0, "every PIANO effect parameter is written (" + std::to_string(params) + ")");

    // the values, from the block of the layer the piano plays
    const auto typeName = [](const auto& options, float index) {
        return index >= 0.0f && index < float(std::size(options)) ? std::string(options[int(index)]) : std::string();
    };
    check(at(va, "piano.a.mod1.on") == 1.0f && at(va, "piano.a.mod1.type") == 1.0f && at(va, "piano.a.mod1.variation") == 1.0f
              && typeName(panel::kpiano_mod1_type_options, at(va, "piano.a.mod1.type")) == "TREM",
          "layer A: MOD 1 on, TREM with VARIATION (kFx1Type 3)");
    check(typeName(panel::kpiano_amp_type_options, at(va, "piano.a.amp.type")) == "JC" && at(va, "piano.a.amp.variation") == 0.0f,
          "AMP JC Type I");
    check(at(va, "piano.a.delay.on") == 1.0f && std::abs(at(va, "piano.a.reverb.mix") - 100.0f / 127.0f) < 1.0e-6f,
          "DELAY on, REVERB DRY WET 100");
    check(at(va, "piano.a.delay.mstclk") == 1.0f && at(va, "piano.a.mod1.mstclk") == 1.0f, "DELAY's MST CLK and MOD 1's");
    bool named = false;
    for (const auto& n : a.notes) named = named || n.find("MST CLK") != std::string::npos;
    check(!named, "and no note says it is left out");
    bool morph = false;
    for (const auto& m : a.morphs)
        morph = morph || (m.id == "piano.a.mod1.amount" && m.source == panel::MorphSource::wheel
                          && std::abs(m.depth - 50.0f / 127.0f) < 1.0e-6f);
    check(morph && a.morphs.size() == 2 * 3 * (std::size(panel::kFxMorphs) + 1),
          "MOD 1 AMOUNT's wheel Morph, every Morph of both layers set");
    const auto vb = valuesOf(panel::importPianoLayers(program(2), loads).values);
    check(at(vb, "piano.b.mod1.on") == 1.0f && at(vb, "piano.b.mod1.type") == 1.0f && std::abs(at(vb, "piano.b.reverb.mix") - 100.0f / 127.0f) < 1.0e-6f,
          "layer B: its own block, pianoBFx");
    const auto off = valuesOf(panel::importPianoLayers(ns4::Program{}, loads).values);
    check(at(off, "piano.a.mod1.on") == 0.0f && at(off, "piano.a.delay.on") == 0.0f && at(off, "piano.a.delay.mstclk") == 0.0f
              && at(off, "piano.a.mod1.mstclk") == 0.0f,
          "calibration: a blank program writes the effects off, not left as they were");

    // the Master Clock's tempo, as the panel's list names it
    ns4::Program c;
    for (const int bpm : {30, 126, 240}) {
        c.set(ns4::field("common.masterClockRate"), bpm);
        c.set(ns4::field("common.masterClockKbdSync"), bpm == 30 ? 1 : 2);
        check(at(valuesOf(panel::importKeyboard(c).values), "clock.kbs") == (bpm == 30 ? 1.0f : 2.0f), "its Keyboard Sync, by the firmware's order");
        const float tempo = at(valuesOf(panel::importKeyboard(c).values), "clock.tempo");
        check(typeName(panel::kclock_tempo_options, tempo) == std::to_string(bpm), "the Master Clock at " + std::to_string(bpm) + " bpm");
    }

    // TRANSPOSE, off and +1 in a blank program as the firmware's defaults are not written there
    for (const int by : {-6, 1, 6}) {
        c.set(ns4::field("common.transposeEnable"), by == 1 ? 0 : 1);
        c.set(ns4::field("common.transposeValue"), by);
        const auto keys = valuesOf(panel::importKeyboard(c).values);
        check(at(keys, "transp.on") == (by == 1 ? 0.0f : 1.0f)
                  && typeName(panel::ktransp_value_options, at(keys, "transp.value")) == (by > 0 ? "+" : "") + std::to_string(by),
              "TRANSPOSE " + std::to_string(by) + ", its switch " + (by == 1 ? "off" : "on"));
    }

    // the arpeggiator's MST CLK and the LFO's, each layer's own
    ns4::Program m;
    m.set(ns4::ofLayer(ns4::field("synthASound.lfoClkEnable"), 2), 1);
    m.set(ns4::ofLayer(ns4::field("synthA.arpClkEnable"), 1), 1);
    const auto synth = panel::importSynthLayers(m, [](std::uint32_t, int) { return false; });
    const auto vm = valuesOf(synth.values);
    check(at(vm, "synth.a.arp.mstclk") == 0.0f && at(vm, "synth.b.arp.mstclk") == 1.0f && at(vm, "synth.c.arp.mstclk") == 0.0f,
          "ARP MST CLK, layer B's alone");
    check(at(vm, "synth.a.lfo.mstclk") == 0.0f && at(vm, "synth.b.lfo.mstclk") == 0.0f && at(vm, "synth.c.lfo.mstclk") == 1.0f,
          "LFO MST CLK, layer C's alone");

    // GLOBAL: the program's DELAY, COMP and REVERB flags, and the others' off
    ns4::Program g;
    g.set(ns4::field("common.effectsDlyGlobal"), 1);
    g.set(ns4::field("common.effectsRvbGlobal"), 1);
    const auto vg = valuesOf(panel::importSynthLayers(g, [](std::uint32_t, int) { return false; }).values);
    check(at(vg, "fx.global.delay") == 1.0f && at(vg, "fx.global.comp") == 0.0f && at(vg, "fx.global.reverb") == 1.0f,
          "the program's GLOBAL DELAY, COMP and REVERB");
    check(at(vg, "fx.global.mod1") == 0.0f && at(vg, "fx.global.mod2") == 0.0f && at(vg, "fx.global.amp") == 0.0f,
          "GLOBAL MOD 1, MOD 2 and AMP written off: a program holds none");

    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
