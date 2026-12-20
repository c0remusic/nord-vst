// Opening a Nord Wave 2 program (wave2-port ticket 92), source/plugin/Wave2Import.h. Framework-free.
//
// 1. A program built field by field: slots A and C lit, B dark, its lists through their panel names
//    (VOICE's Legato, VIBRATO's Delay 2, FX's Ring Mod, the EQ's Freq/Gain, REVERB's Cathedral, DELAY's
//    Chorus, the mod envelope Off), C's sample on layer B, the focus on C, a Wheel Morph carried and an
//    Impulse one counted.
// 2. Coverage: every parameter the Stage 4's import writes, of a layer and of the section, this one
//    writes too, or a Wave 2 program would leave the last sound's value standing.
// 3. The corpus under content/nw2p (skipped without it): every value names a parameter in its range,
//    every Morph depth in -1..1, and the layers come out as counted on the first three lit slots: 240
//    samples, 555 W2 ANALOG, 56 W2 WAVE TABLE, 97 W2 FM, none silent; 125 programs light a fourth
//    slot. Before wave2-port ticket 93: 98 on the saw alone, 554 silent; before ticket 94: 545 and
//    107 (Analog waves 41..43 silent); before ticket 96: 97 silent (FM).

#include "../source/plugin/Wave2Import.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {

namespace w = nordvst::nw2;
namespace panel = nordvst::panel;

int failures = 0;

void check(bool ok, const std::string& what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

// The value the import writes to `id` (the last one, as in the processor), -1 for none.
float valueOf(const panel::Imported& in, const std::string& id) {
    float v = -1.0f;
    for (const auto& x : in.values)
        if (x.id == id) v = x.value;
    return v;
}
float depthOf(const panel::Imported& in, const std::string& id, panel::MorphSource source) {
    float v = -2.0f;
    for (const auto& m : in.morphs)
        if (m.id == id && m.source == source) v = m.depth;
    return v;
}
bool noted(const panel::Imported& in, const std::string& part) {
    for (const auto& n : in.notes)
        if (n.find(part) != std::string::npos) return true;
    return false;
}

// Writes `value` into `f` of `p` (of slot `slot` for a slotA field).
void put(w::Program& p, const w::Field& field, int value, int slot = 0) {
    const w::Field f = std::string_view(field.key).starts_with("slotA") ? w::ofSlot(field, slot) : field;
    const auto raw = std::uint32_t(f.enc == w::Enc::Offset ? value - f.min : value);
    const std::size_t s = std::size_t(w::kBodyOffset + w::kBlocks[f.block].offset + 1) * 8 + std::size_t(f.bit);
    for (int i = 0; i < f.width; ++i) {
        const std::size_t b = s + std::size_t(i);
        const auto mask = std::uint8_t(1u << (7 - (b & 7)));
        p.bytes[b >> 3] = std::uint8_t((raw >> (f.width - 1 - i)) & 1u ? p.bytes[b >> 3] | mask : p.bytes[b >> 3] & ~mask);
    }
}

void built() {
    std::printf("a program built field by field\n");
    using w::field;
    w::Program p;
    for (const w::Field& f : w::kFields) put(p, f, f.def);   // every field at its default
    put(p, field("common.slotEnable"), 0b0101);
    put(p, field("common.slotFocus"), 2);
    put(p, field("slotACommon.oscBank"), 0);
    put(p, field("slotACommon.oscWave"), 13);
    put(p, field("slotACommon.voiceMode"), 1);
    put(p, field("slotACommon.vibratoMode"), 2);
    put(p, field("slotACommon.oscEnvDst"), 0);
    put(p, field("slotACommon.oscEnvAmt"), 40);
    put(p, field("slotACommon.oscCtrl.morphImpulse"), 5);
    put(p, field("slotAAmpEnv.ampEnvSus"), 100);
    put(p, field("slotAFx.fxEnable"), 1);
    put(p, field("slotAFx.fxType"), 2);
    put(p, field("slotAEq.eqEnable"), 1);
    put(p, field("slotAEq.eqType"), 1);
    put(p, field("slotAEq.eqMidGain"), 30);
    put(p, field("slotAEq.eqTreble"), 50);
    put(p, field("slotAReverb.rvbType"), 4);
    put(p, field("slotADelay.dlyFbkFx"), 2);
    put(p, field("slotAFilter.fltFreq.morphWheel"), 64);
    put(p, field("slotACommon.oscBank"), 4, 2);
    put(p, field("slotACommon.smpNameHash"), 0x12345678, 2);
    put(p, field("slotACommon.oscBank"), 1, 1);   // B: FM wave 300, dark
    put(p, field("slotACommon.oscWave"), 300, 1);

    std::vector<std::pair<std::uint32_t, int>> loads;
    const auto in = panel::importWave2(p, [&](std::uint32_t hash, int layer) {
        loads.emplace_back(hash, layer);
        return true;
    });
    const auto near = [](float a, float b) { return std::abs(a - b) < 1e-6f; };
    check(valueOf(in, "synth.a.on") == 1.0f && valueOf(in, "synth.b.on") == 1.0f && valueOf(in, "synth.c.on") == 0.0f,
          "A and C lit go to A and B; B dark to C, off");
    namespace sy = nordvst::synth;
    check(valueOf(in, "synth.a.osc.type") == float(sy::kTypeW2) && valueOf(in, "synth.a.osc.cat") == 0.0f
              && sy::w2AnalogWave(sy::selectedWave(sy::kTypeW2, 0, int(valueOf(in, "synth.a.osc.wave")))) == 13,
          "bank 0 wave 13 is W2 ANALOG's wave 13");
    check(loads.size() == 1 && loads[0] == std::pair{std::uint32_t(0x12345678), 1} && valueOf(in, "synth.b.mode") == 0.0f,
          "C's sample loads on layer B, SAMPLES");
    check(valueOf(in, "synth.c.osc.type") == float(sy::kTypeW2) && valueOf(in, "synth.c.osc.cat") == float(sy::kW2FmCat + 4)
              && valueOf(in, "synth.c.osc.wave") == 24.0f
              && sy::w2FmWave(sy::selectedWave(sy::kTypeW2, int(valueOf(in, "synth.c.osc.cat")), int(valueOf(in, "synth.c.osc.wave")))) == 280,
          "bank 1 wave 300 is W2 FM E Harmonic (object 4) at its last, partial 24 (wave 280, the same words)");
    check(valueOf(in, "synth.c.level") > 0.0f && !noted(in, "FM wave"), "the dark slot's FM wave is not silenced, and unnamed");
    check(valueOf(in, "synth.a.voice") == 2.0f, "Legato is the panel's LEGATO");
    check(valueOf(in, "synth.a.vibrato") == float(nordvst::synth::AnalogSection::kVibDly), "Delay 2 is DLY");
    check(near(valueOf(in, "synth.a.osc.env.amt"), 0.5f), "the mod envelope Off: no amount");
    check(valueOf(in, "synth.a.ampenv.sustain") == 101.0f, "SUSTAIN 100 past the list's OFF");
    check(valueOf(in, "synth.a.mod1.on") == 1.0f && valueOf(in, "synth.a.mod1.type") == 2.0f && valueOf(in, "synth.a.mod2.on") == 0.0f,
          "Ring Mod on MOD 1 (RM), MOD 2 off");
    check(near(valueOf(in, "synth.a.amp.mid"), 0.75f) && near(valueOf(in, "synth.a.amp.treble"), 0.5f),
          "Freq/Gain: MID +30, TREBLE 0");
    check(valueOf(in, "synth.a.reverb.type") == 5.0f, "Cathedral is CATH");
    check(valueOf(in, "synth.a.delay.effects") == float(panel::import_detail::indexOf(panel::ksynth_delay_effects_options, "CHOR")),
          "DELAY's Chorus is CHOR");
    check(near(depthOf(in, "synth.a.filter.freq", panel::MorphSource::wheel), 64.0f / 127.0f), "FREQ's Wheel Morph");
    check(depthOf(in, "synth.a.mod1.rate", panel::MorphSource::wheel) == 0.0f, "an unset Morph: 0");
    check(noted(in, "A: 1 MORPH not ported"), "the Impulse Morph counted");
    check(valueOf(in, "synth.focus") == 1.0f && valueOf(in, "synth.fx.focus") == 1.0f, "the focus on C: layer B");
    check(valueOf(in, "piano.section.on") == 0.0f && valueOf(in, "synth.section.on") == 1.0f, "PIANO off, SYNTH on");
}

void coverage() {
    std::printf("coverage against the Stage 4's import\n");
    nordvst::ns4::Program stage;
    const auto none = [](std::uint32_t, int) { return true; };
    auto stageOut = panel::importSynthLayers(stage, none);
    const auto keyboard = panel::importKeyboard(stage);
    stageOut.values.insert(stageOut.values.end(), keyboard.values.begin(), keyboard.values.end());
    w::Program wave2;
    const auto ours = panel::importWave2(wave2, none);
    std::set<std::string> written, missing;
    for (const auto& v : ours.values) written.insert(v.id);
    for (const auto& v : stageOut.values)
        if (!written.count(v.id)) missing.insert(v.id);
    std::string list;
    for (const auto& id : missing) list += " " + id;
    check(missing.empty(), std::to_string(missing.size()) + " parameters the Stage's import writes and this does not:" + list);
    std::set<std::string> morphed;
    for (const auto& m : ours.morphs) morphed.insert(m.id);
    int lacking = 0;
    for (const auto& m : stageOut.morphs) lacking += morphed.count(m.id) ? 0 : 1;
    check(lacking == 0, std::to_string(lacking) + " Morphs the Stage's import writes and this does not");
}

void corpus(const std::filesystem::path& root) {
    std::printf("the corpus\n");
    if (!std::filesystem::is_directory(root)) {
        std::printf("SKIP: no Wave 2 programs under %s\n", root.string().c_str());
        return;
    }
    int programs = 0, samples = 0, analog = 0, tables = 0, fm = 0, silent = 0, fourth = 0, badValues = 0, badMorphs = 0;
    std::map<std::string, int> reasons;   // why each silent played layer is silent
    std::string firstBad;
    for (const auto& e : std::filesystem::recursive_directory_iterator(root)) {
        if (e.path().extension() != ".nw2p") continue;
        std::ifstream f(e.path(), std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(f), {}};
        const auto p = w::read(bytes);
        if (!p) continue;
        ++programs;
        const auto in = panel::importWave2(*p, [&](std::uint32_t, int) {
            ++samples;
            return true;
        });
        for (const auto& v : in.values) {
            const auto* par = panel::parameter(v.id);
            const bool ok = par != nullptr
                            && (par->kind == panel::ParamKind::level ? v.value >= 0.0f && v.value <= 1.0f
                                : par->kind == panel::ParamKind::toggle
                                    ? v.value == 0.0f || v.value == 1.0f
                                    : v.value >= 0.0f && v.value < float(par->optionCount) && v.value == std::floor(v.value));
            if (!ok && firstBad.empty()) firstBad = v.id + " = " + std::to_string(v.value);
            badValues += ok ? 0 : 1;
        }
        for (const auto& m : in.morphs) badMorphs += panel::parameter(m.id) && std::abs(m.depth) <= 1.0f ? 0 : 1;
        for (int l = 0; l < 3; ++l) {
            const std::string at = std::string("synth.") + panel::kSynthLayers[l] + ".";
            if (valueOf(in, at + "on") != 1.0f) continue;
            const std::string letter = std::string(panel::ksynth_focus_options[l]) + ": ";
            const auto why = std::find_if(in.notes.begin(), in.notes.end(), [&](const std::string& n) {
                return n.starts_with(letter) && n.ends_with(": silent");
            });
            if (why != in.notes.end()) {
                ++silent;
                ++reasons[why->substr(letter.size())];
            }
            else if (valueOf(in, at + "mode") == 1.0f)
                (valueOf(in, at + "osc.cat") == 0.0f ? analog : valueOf(in, at + "osc.cat") == 1.0f ? tables : fm) += 1;
        }
        fourth += noted(in, "a fourth slot") ? 1 : 0;
    }
    check(programs == 400, std::to_string(programs) + " programs read");
    check(badValues == 0, std::to_string(badValues) + " values not a parameter's in range" + (firstBad.empty() ? "" : ": " + firstBad));
    check(badMorphs == 0, std::to_string(badMorphs) + " Morphs not a parameter's in -1..1");
    check(samples == 240, std::to_string(samples) + " samples loaded on played layers (240)");
    check(analog == 555, std::to_string(analog) + " layers on W2 ANALOG (555)");
    check(tables == 56, std::to_string(tables) + " layers on W2 WAVE TABLE (56)");
    for (const auto& [why, n] : reasons) std::printf("    %4d  %s\n", n, why.c_str());
    check(fm == 97, std::to_string(fm) + " layers on W2 FM (97)");
    check(silent == 0, std::to_string(silent) + " played layers silent (0)");
    check(fourth == 125, std::to_string(fourth) + " programs with a fourth slot named (125)");
}

}  // namespace

int main(int argc, char** argv) {
    built();
    coverage();
    corpus(argc > 1 ? argv[1] : "");
    std::printf("%s\n", failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
