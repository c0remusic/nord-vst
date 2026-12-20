// Opening a Nord Stage 4 section preset (patch-nav ticket 06) sets the focused layer and no other.
//
// On the import (StageImport.h), every factory preset under content/ns4n and content/ns4y (never
// committed) onto every layer: the ids it writes are the target layer's, GROUP and the GLOBALs, and
// each value is the one a program import of the same blocks gives the preset's source layer.
// On the processor, a few presets (ANALOG, SAMPLES, one that lights layer B alone, a piano), each
// onto each focus, from a panel moved off its defaults with GROUP and every GLOBAL on: every
// parameter, every Morph and every loaded sound compared before and after. Only the focused layer's
// may move, GROUP and the GLOBALs going off; LEVEL, PAN and the other section stay.
// Then the refusals, which leave all of it alone, and openLater's way in.
//
// And a raw sample the player chooses (ticket 28): its own settings on the focused layer, the same way.
//
// Seen red with importStagePreset's target forced to layer A, and with its writes outside `loading_`
// (GROUP and GLOBAL then share them). Skips, and passes, without the corpus.

#include "../source/plugin/PluginProcessor.h"
#include "../source/plugin/StageImport.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace {

namespace ns4 = nordvst::ns4;
namespace panel = nordvst::panel;

int failures = 0;

void check(bool ok, const std::string& what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

std::vector<std::uint8_t> bytesOf(const juce::File& file) {
    juce::MemoryBlock raw;
    file.loadFileAsData(raw);
    const auto* d = static_cast<const std::uint8_t*>(raw.getData());
    return {d, d + raw.getSize()};
}

// The panel's state as text by name: each parameter's value, each Morph's depth, the loaded sounds,
// the split and the program.
using State = std::map<std::string, std::string>;

std::vector<std::string> morphIds() {
    std::vector<std::string> ids;
    for (const char* layer : panel::kSynthLayers) {
        for (const auto& m : panel::kMorphs) ids.push_back(panel::layeredId(m.id, layer));
        for (const auto& m : panel::kFxMorphs) ids.push_back(panel::layeredId("synth." + std::string(m.id), layer));
    }
    for (const char* layer : panel::kPianoLayers)
        for (const auto& m : panel::kFxMorphs) ids.push_back(panel::layeredId("piano." + std::string(m.id), layer));
    for (const auto& m : panel::kLevelMorphs) ids.push_back(m.id);
    for (const auto& m : panel::kPianoLevelMorphs) ids.push_back(m.id);
    return ids;
}

constexpr panel::MorphSource kSources[] = {panel::MorphSource::wheel, panel::MorphSource::aftertouch,
                                           panel::MorphSource::pedal};

State stateOf(NordVstProcessor& p) {
    State s;
    for (auto* param : p.getParameters())
        s[static_cast<juce::AudioProcessorParameterWithID*>(param)->paramID.toStdString()] = std::to_string(param->getValue());
    for (const auto& id : morphIds())
        for (const auto source : kSources)
            s["morph " + id + " " + std::to_string(int(source))] = std::to_string(p.morphDepth(source, id));
    for (int l = 0; l < 3; ++l) s["sample " + std::string(panel::kSynthLayers[l])] = p.loadedName(l).toStdString();
    for (int l = 0; l < 2; ++l) s["piano " + std::string(panel::kPianoLayers[l])] = p.pianoName(l).toStdString();
    s["the program"] = p.programName().toStdString();
    s["the split"] = std::to_string(nordvst::zones::pack(p.split()));
    return s;
}

void set(NordVstProcessor& p, const std::string& id, float value) {
    auto* param = p.state().getParameter(id);
    param->setValueNotifyingHost(param->convertTo0to1(value));
}

float get(NordVstProcessor& p, const std::string& id) { return p.state().getRawParameterValue(id)->load(); }

// Every parameter and Morph off its default, each its own way; each GROUP and every GLOBAL on. `focus`
// is SYNTH FOCUS, and PIANO FOCUS but for C.
void disturb(NordVstProcessor& p, int focus) {
    juce::Random random(6);
    for (const char* group : {panel::kSynthFxGroupParameter, panel::kPianoFxGroupParameter}) set(p, group, 0.0f);
    for (const char* group : panel::kSynthGroupParameters) set(p, group, 0.0f);
    for (const char* g : panel::kFxGlobalParameters) set(p, g, 0.0f);
    for (auto* param : p.getParameters()) param->setValueNotifyingHost(0.1f + 0.8f * random.nextFloat());
    for (const auto& id : morphIds())
        for (const auto source : kSources) p.setMorphDepth(source, id, random.nextFloat() - 0.5f);
    set(p, panel::kSynthFocusParameter, float(focus));
    set(p, panel::kPianoFocusParameter, float(focus % 2));
    for (const char* group : {panel::kSynthFxGroupParameter, panel::kPianoFxGroupParameter}) set(p, group, 1.0f);
    for (const char* group : panel::kSynthGroupParameters) set(p, group, 1.0f);
    for (const char* g : panel::kFxGlobalParameters) set(p, g, 1.0f);
}

// The names whose value differs.
std::vector<std::string> changed(const State& before, const State& after) {
    std::vector<std::string> names;
    for (const auto& [name, value] : before)
        if (after.at(name) != value) names.push_back(name);
    return names;
}

bool isGlobal(const std::string& name) {
    for (const char* g : panel::kFxGlobalParameters)
        if (name == g) return true;
    return false;
}

// One of `section`'s GROUPs: its effects', and SYNTH's FILTER, LFO and arpeggiator's.
bool isGroup(const std::string& name, const char* fxGroup) {
    if (name == fxGroup) return true;
    for (const char* g : panel::kSynthGroupParameters)
        if (name == g) return fxGroup == std::string_view(panel::kSynthFxGroupParameter);
    return false;
}

// A preset's section.
struct Section {
    const char* name;    // of its parameters, `synth`
    const char* sound;   // of its sounds in State
    int layers;
    const char* group;
};
constexpr Section kSynth{"synth", "sample ", 3, panel::kSynthFxGroupParameter};
constexpr Section kPiano{"piano", "piano ", 2, panel::kPianoFxGroupParameter};
const Section& sectionOf(const ns4::Program& preset) { return preset.kind == ns4::PatchKind::synthPreset ? kSynth : kPiano; }

// Layer `l`'s prefix: `synth.b.`.
std::string prefixOf(const Section& section, int l) { return panel::layeredId(std::string(section.name) + ".", panel::kSynthLayers[l]); }

// Whether `name` is `section`'s ON, which a preset turns on.
bool isSectionOn(const std::string& name, const Section& section) { return name == std::string(section.name) + ".section.on"; }

// What a preset may write: layer `layer`'s of its section, without what the section block holds (LEVEL,
// PAN and LEVEL's Morphs); the section's ON, its GROUP and the GLOBALs.
bool allowed(std::string name, const Section& section, int layer) {
    if (isSectionOn(name, section) || isGlobal(name) || isGroup(name, section.group) || name == section.sound + std::string(panel::kSynthLayers[layer])) return true;
    if (name.starts_with("morph ")) name = name.substr(6, name.size() - 8);
    const auto prefix = prefixOf(section, layer);
    return name.starts_with(prefix) && name != prefix + "level" && name != prefix + "pan";
}

int outside(const std::vector<std::string>& names, const Section& section, int layer, const std::string& what) {
    int n = 0;
    for (const auto& name : names)
        if (!allowed(name, section, layer) && ++n <= 5) std::printf("    %s: %s moved\n", what.c_str(), name.c_str());
    return n;
}

// The last value an import writes to `id`; -1 for none.
float valueOf(const panel::Imported& imported, const std::string& id) {
    float found = -1.0f;
    for (const auto& v : imported.values)
        if (v.id == id) found = v.value;
    return found;
}

bool anySound(std::uint32_t, int) { return true; }

// Every preset through the import alone.
void importAll(const juce::File& content) {
    std::set<std::string> refused;   // SUB OSC 1 and 2, SYNC 0, SHAPE SINE 6: not ported (docs/synth-spec.md)
    int presets = 0, strays = 0, differing = 0, fromB = 0, kept = 0, wrongNote = 0;
    int several[2] = {};   // the presets of more than one layer: PIANO's, SYNTH's
    for (const char* tag : {"ns4n", "ns4y"})
        for (const auto& entry : juce::RangedDirectoryIterator(content.getChildFile(tag), true, juce::String("*.") + tag)) {
            const auto what = entry.getFile().getFileNameWithoutExtension().toStdString();
            const auto read = ns4::read(bytesOf(entry.getFile()));
            if (!read.program) continue;
            ++presets;
            const int from = ns4::sourceLayer(*read.program);
            fromB += from == 1;
            // the same blocks as a program that plays the source layer alone
            ns4::Program program = *read.program;
            program.set(ns4::field("common.sectionEnableSyn_I"), 1);
            program.set(ns4::field("common.sectionEnablePno_I"), 1);
            program.set(ns4::field("synth.layerEnableSyn_I"), 1 << from);
            program.set(ns4::field("piano.layerEnablePno_I"), 1 << from);
            const bool synth = read.program->kind == ns4::PatchKind::synthPreset;
            const auto whole = synth ? panel::importSynthLayers(program, anySound) : panel::importPianoLayers(program, anySound);
            const auto& section = sectionOf(*read.program);
            for (int target = 0; target < section.layers; ++target) {
                const auto preset = panel::importPreset(*read.program, target, anySound, anySound);
                if (!preset.refused.empty()) refused.insert(what);
                // the layers it lights but for the one it loads, said in its note
                const int more = std::popcount(unsigned(read.program->get(synth ? ns4::field("synth.layerEnableSyn_I") : ns4::field("piano.layerEnablePno_I")))) - 1;
                std::string note;
                for (const auto& n : preset.notes)
                    if (n.find("left out") != std::string::npos) note += n;
                if (target == 0) several[synth] += more > 0;
                const std::string want = more > 0 ? "layer " + std::string(1, char('A' + from)) + " alone: " + std::to_string(more) + " more left out" : "";
                if (note != want && ++wrongNote <= 5) std::printf("    %s: '%s', '%s' wanted\n", what.c_str(), note.c_str(), want.c_str());
                std::vector<std::string> ids;
                for (const auto& v : preset.values) ids.push_back(v.id);
                for (const auto& m : preset.morphs) ids.push_back("morph " + m.id + " " + std::to_string(int(m.source)));
                strays += outside(ids, section, target, what);
                // nothing of the sound before it: each of the layer's parameters, but for LEVEL and PAN, and in
                // SAMPLES the wave, which is not heard
                if (synth && preset.refused.empty())
                    for (const std::string id : panel::kSynthLayered) {
                        const bool sampled = read.program->get(ns4::ofLayer(ns4::field("synthA.mode"), from)) == 0;
                        if (id == "synth.level" || id == "synth.pan" || (sampled && (id == "synth.osc.type" || id == "synth.osc.cat" || id == "synth.osc.wave"))) continue;
                        if (valueOf(preset, panel::layeredId(id, panel::kSynthLayers[target])) == -1.0f && ++kept <= 5)
                            std::printf("    %s: %s is the sound before's\n", what.c_str(), id.c_str());
                    }
                // each value against the program's source layer
                const auto mine = [&](const std::string& id) {
                    return prefixOf(section, from) + id.substr(prefixOf(section, target).size());
                };
                for (const auto& v : preset.values) {
                    if (isSectionOn(v.id, section) || isGlobal(v.id) || isGroup(v.id, section.group)) continue;
                    const float want = valueOf(whole, mine(v.id));
                    if (v.value != want && ++differing <= 5)
                        std::printf("    %s: %s is %g, the program's %g\n", what.c_str(), v.id.c_str(), v.value, want);
                }
                for (const auto& m : preset.morphs) {
                    const auto id = mine(m.id);
                    bool found = false;
                    for (const auto& w : whole.morphs) found = found || (w.id == id && w.source == m.source && w.depth == m.depth);
                    differing += !found;
                }
            }
        }
    check(presets == 480, std::to_string(presets) + " factory presets read");
    check(refused == std::set<std::string>{"BroStep LdBass", "Dist Sub Whl", "House Keys 1", "Sub Sine Atk Bs", "Sub Sine Pad"},
          std::to_string(refused.size()) + " refused, the five of a wave the panel lacks");
    check(strays == 0, "on every layer, a preset writes that layer's ids, its section's ON, GROUP and the GLOBALs alone");
    check(kept == 0, "and all the layer's: nothing of the sound before it stays");
    check(differing == 0, "each value and Morph is the source layer's, as a program's import reads it");
    check(wrongNote == 0 && several[1] == 127 && several[0] == 23, std::to_string(several[1]) + " SYNTH and " + std::to_string(several[0]) + " PIANO presets of several layers say how many are left out");
    check(fromB == 2, "two presets light B alone and load from it");
}

// What the plugin does not play of a factory program, said: STRING RES on a piano scene I plays, and a Layer
// Scene II that lights other layers. Not a scene II left as it comes, dark or PIANO A alone (329 of the 384, ORGAN
// aside): no one set it. The counts are tools/ns4_decode.py's.
void saysLeftOut(const juce::File& content) {
    int strings = 0, scenes = 0, programs = 0;
    for (const auto& entry : juce::RangedDirectoryIterator(content.getChildFile("ns4p/revk"), true, "*.ns4p")) {
        const auto read = ns4::read(bytesOf(entry.getFile()));
        if (!read.program) continue;
        ++programs;
        const auto has = [](const std::vector<std::string>& notes, const char* text) {
            return std::any_of(notes.begin(), notes.end(), [&](const auto& n) { return n.find(text) != std::string::npos; });
        };
        strings += has(panel::importPianoLayers(*read.program, anySound).notes, "STRING RES not played");
        scenes += has(panel::importKeyboard(*read.program).notes, "LAYER SCENE II not played");
    }
    check(strings == 110 && scenes == 44, std::to_string(programs) + " factory programs: " + std::to_string(strings) + " say STRING RES, " + std::to_string(scenes) + " their scene II");
    ns4::Program p;
    p.set(ns4::field("common.sectionEnableSyn_I"), 1), p.set(ns4::field("synth.layerEnableSyn_I"), 1);
    p.set(ns4::field("common.sectionEnablePno_II"), 1), p.set(ns4::field("piano.layerEnablePno_II"), 2);
    p.set(ns4::field("common.sectionEnableSyn_II"), 1), p.set(ns4::field("synth.layerEnableSyn_II"), 5);
    const auto notes = panel::importKeyboard(p).notes;
    check(notes == std::vector<std::string>{"LAYER SCENE II not played: PIANO B, SYNTH A C"}, "the layers it lights: " + (notes.empty() ? std::string("none") : notes.front()));
}

// `file` onto each focus, the whole state compared.
void loadOnto(NordVstProcessor& p, const juce::File& file, const char* what) {
    const bool synth = file.hasFileExtension("ns4y");
    const auto read = ns4::read(bytesOf(file));
    const auto& section = sectionOf(*read.program);
    for (int focus = 0; focus < section.layers; ++focus) {
        const std::string name = std::string(what) + " onto " + char('A' + focus);
        disturb(p, focus);
        const auto before = stateOf(p);
        const bool opened = p.importStagePreset(file);
        const auto after = stateOf(p);
        const auto names = changed(before, after);
        check(opened && outside(names, section, focus, name) == 0 && names.size() > 20,
              name + ": " + std::to_string(names.size()) + " of " + std::to_string(before.size()) + " moved, all its own"
                  + (opened ? "" : " (" + p.importNote().toStdString() + ")"));
        // what landed is the import's
        const auto imported = panel::importPreset(*read.program, focus, anySound, anySound);
        int wrong = 0;
        for (const auto& v : imported.values) wrong += std::abs(get(p, v.id) - valueOf(imported, v.id)) > 1e-4f;
        for (const auto& m : imported.morphs) wrong += std::abs(p.morphDepth(m.source, m.id) - m.depth) > 1e-6f;
        const int from = ns4::sourceLayer(*read.program);
        const auto hash = std::uint32_t(read.program->get(
            ns4::ofLayer(synth ? ns4::field("synthA.smpNameHash") : ns4::field("pianoA.nameHash"), from)));
        const bool sounds = !synth || read.program->get(ns4::ofLayer(ns4::field("synthA.mode"), from)) == 0;
        const auto loaded = synth ? p.loadedName(focus) : p.pianoName(focus);
        check(wrong == 0 && (!sounds || ns4::soundHash(loaded.toStdString()) == hash),
              name + ": the layer holds the preset" + (sounds ? ", its sound " + loaded.toStdString() : ""));
        // GROUP is off in the sharing too: an edit of the layer stays in it
        const auto still = stateOf(p);
        set(p, prefixOf(section, focus) + "mod1.rate", 0.987f);
        check(changed(still, stateOf(p)).size() == 1, name + ": an effect moved after it moves alone");
        for (const char* g : panel::kSynthGroupParameters)
            check(get(p, g) == (synth ? 0.0f : 1.0f), name + ": " + g + (synth ? " off" : ", SYNTH's, stays"));
    }
}

// `data` as a file of `extension`, opened: refused, with the state as it was.
void refuses(NordVstProcessor& p, std::vector<std::uint8_t> data, const char* extension, const char* note) {
    const auto crc = ns4::crc32(std::span(data).subspan(ns4::kBodyOffset));
    for (int b = 0; b < 4; ++b) data[std::size_t(ns4::kCrcOffset + b)] = std::uint8_t(crc >> (8 * b));
    const juce::TemporaryFile temporary(extension);
    temporary.getFile().replaceWithData(data.data(), data.size());
    disturb(p, 1);
    const auto before = stateOf(p);
    const bool opened = p.importStagePreset(temporary.getFile());
    check(!opened && changed(before, stateOf(p)).empty() && p.importNote().contains(note),
          std::string("refused, nothing moved: ") + p.importNote().toStdString());
}

void open(NordVstProcessor& p, const juce::File& file) {
    bool done = false;
    p.openLater(file, [&](bool) { done = true; });
    for (int i = 0; i < 600 && !done; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    check(done, "opened: " + file.getFileName().toStdString());
}

// A raw sample's settings. The 4.x values are OS v1.66's, read off a run of each file chosen on the
// panel (2026-12-16); the 3.x ones are INFERRED (nsmp/map.hpp parseSty).
void rawSamples(NordVstProcessor& p, const juce::File& content) {
    struct Row {
        const char* file;
        int release, velocity, rate;
    };
    static constexpr Row kRows[] = {
        {"101 Bass 1_SH101 CL 4.1.nsmp4", 30, 0, 43},        {"16 Violins Mellotron_M400 4.1.nsmp4", 34, 2, 64},
        {"2 Violins_M400 4.1.nsmp4", 0, 1, 68},              {"3 Violins Chamberlin_MMaster 4.1.nsmp4", 30, 3, 64},
        {"Aha Pad_NW2 RW 4.1.nsmp4", 49, 2, 22},             {"Ana Classic 1_G2 CL 4.1.nsmp4", 49, 2, 74},
        {"Analog Brass 1_Mini CL 4.1.nsmp4", 30, 1, 74},     {"ARP Quadra Str 8_ 4.13.nsmp4", 40, 1, 74},
        {"Basic Square_NW2 CL 4.1.nsmp4", 30, 3, 74},        {"BB muted upright forte.nsmp4", 35, 3, 74},
        {"C-Organ Chamberlin_M25 4.1.nsmp4", 30, 0, 43},     {"ChamberStr Leg HiVib_KH 4.1.nsmp4", 40, 2, 74},
        {"SymphStr Leg Soft Amb_ProjectSAM 4.1.nsmp4", 49, 2, 64}, {"12-Violin Legato_SO 3.1.nsmp3", 35, 2, 74},
    };
    const auto folder = content.getChildFile("samples");
    int wrong = 0;
    for (const auto& r : kRows) {
        std::vector<nordvst::nsmp::Section> strokes;
        const auto bytes = bytesOf(folder.getChildFile(r.file));
        const auto own = nordvst::nsmp::loadLayout(bytes, strokes).own;
        if (own && own->release == r.release && own->velocity == r.velocity && own->vibratoRate.value_or(74) == r.rate) continue;
        ++wrong;
        std::printf("    %s: release %d velocity %d rate %d\n", r.file, own ? own->release : -1, own ? own->velocity : -1, own ? own->vibratoRate.value_or(74) : -1);
    }
    check(wrong == 0, std::to_string(std::size(kRows)) + " samples' own settings, " + std::to_string(wrong) + " wrong");

    // what the run left as it was, with the effects, the level and the arpeggiator
    const auto stays = [](const std::string& name) {
        static constexpr std::string_view kStay[] = {"octave", "zone", "kb.exclude", "voice", "voice.prio", "glide", "vibrato", "vibrato.delay", "unison", "level", "pan",
                                                     "pedal.sustped", "pedal.pstick", "pedal.range", "osc.type", "osc.cat", "osc.wave"};
        const auto part = name.substr(std::string_view("synth.b.").size());
        return part.starts_with("arp.") || part.starts_with("mod1.") || part.starts_with("mod2.") || part.starts_with("amp.") || part.starts_with("comp.") || part.starts_with("delay.")
               || part.starts_with("reverb.") || std::find(std::begin(kStay), std::end(kStay), part) != std::end(kStay);
    };
    const auto mayMove = [&](std::string name) {
        if (name == panel::kSynthGroupParameters[panel::kFilterGroup] || name == panel::kSynthGroupParameters[panel::kLfoGroup] || name == "sample b"
            || name == panel::kSynthSectionParameter) return true;   // a sound opened turns its section on
        if (name.starts_with("morph ")) name = name.substr(6, name.size() - 8);
        return name.starts_with("synth.b.") && !stays(name);
    };
    for (const auto* r : {&kRows[1], &kRows[4], &kRows[13]}) {
        const std::string what = r->file;
        disturb(p, 1);
        set(p, "synth.b.mode", 1.0f);
        const auto before = stateOf(p);
        open(p, folder.getChildFile(r->file));
        const auto after = stateOf(p);
        int strays = 0, morphs = 0;
        for (const auto& name : changed(before, after))
            if (!mayMove(name) && ++strays <= 5) std::printf("    %s moved\n", name.c_str());
        check(strays == 0, what + ": nothing else moves, on its layer or the others");
        for (const auto& [name, value] : after)
            if (name.starts_with("morph synth.b.") && mayMove(name)) morphs += std::stof(value) != 0.0f;
        check(morphs == 0, "the Morphs of its sound go");
        const auto is = [&](const char* part, float want) {
            const float got = get(p, std::string("synth.b.") + part);
            check(std::abs(got - want) < 1e-4f, what + ": " + part + " " + std::to_string(got) + ", " + std::to_string(want) + " wanted");
        };
        is("attack", 0.0f), is("decay", 1.0f), is("release", float(r->release) / 127.0f), is("ampenv.vel", float(r->velocity));
        is("vibrato.rate", float(r->rate) / 127.0f), is("filter.on", 0.0f), is("filter.freq", 1.0f), is("smpflt.on", 0.0f);
        is("lfo.amount", 0.0f), is("osc.env.amt", 0.5f), is("skipatk", 0.0f), is("mode", 0.0f), is("on", 1.0f);
        check(get(p, panel::kSynthGroupParameters[panel::kFilterGroup]) == 0.0f && get(p, panel::kSynthGroupParameters[panel::kLfoGroup]) == 0.0f
                  && get(p, panel::kSynthGroupParameters[3 - panel::kFilterGroup - panel::kLfoGroup]) == 1.0f,
              "FILTER's and the LFO's GROUP off, the arpeggiator's on");
    }

    // the same sample again: nothing; another, or the same from ANALOG: its settings
    const auto first = folder.getChildFile(kRows[1].file);
    open(p, first);
    set(p, "synth.b.filter.freq", 0.25f), set(p, "synth.b.release", 0.75f);
    auto edited = stateOf(p);
    open(p, first);
    check(changed(edited, stateOf(p)).empty(), "the sample the layer plays, chosen again: the edits stay");
    set(p, "synth.b.mode", 1.0f);
    open(p, first);
    check(get(p, "synth.b.filter.freq") == 1.0f, "from ANALOG: its settings");

    // a project, as a saved program: the edits it holds
    open(p, folder.getChildFile(kRows[0].file));
    set(p, "synth.b.filter.freq", 0.25f), set(p, "synth.b.release", 0.75f), set(p, "synth.b.filter.on", 1.0f);
    edited = stateOf(p);
    juce::MemoryBlock saved;
    p.getStateInformation(saved);
    open(p, first);
    p.setStateInformation(saved.getData(), int(saved.getSize()));
    check(p.loadedName(1) == juce::String(kRows[0].file).upToLastOccurrenceOf(".", false, false) && get(p, "synth.b.filter.freq") == get(p, "synth.b.release") / 3.0f
              && get(p, "synth.b.filter.on") == 1.0f,
          "a project brings back its sample with its edits, not the sample's settings");
}

}  // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI juce;
    if (argc != 2) {
        std::printf("usage: stage_preset_test <content>\n");
        return 2;
    }
    const juce::File content{juce::String(argv[1])};
    const auto synths = content.getChildFile("ns4y/revk"), pianos = content.getChildFile("ns4n/revk");
    if (!synths.isDirectory() || !pianos.isDirectory()) {
        std::printf("SKIP: no factory presets under %s (docs/references.md)\n", argv[1]);
        return 0;
    }
    std::printf("Stage section presets\n");
    importAll(content);
    saysLeftOut(content);

    // the first factory preset of each shape
    juce::File analog, samples, fromB, piano, unported;
    auto files = synths.findChildFiles(juce::File::findFiles, true, "*.ns4y");
    files.sort();
    for (const auto& f : files) {
        if (f.getFileNameWithoutExtension() == "Sub Sine Pad") unported = f;
        const auto read = ns4::read(bytesOf(f));
        if (!read.program) continue;
        const int from = ns4::sourceLayer(*read.program);
        const bool sampled = read.program->get(ns4::ofLayer(ns4::field("synthA.mode"), from)) == 0;
        auto& shape = from == 1 ? fromB : sampled ? samples : analog;
        if (shape == juce::File()) shape = f;
    }
    auto pianoFiles = pianos.findChildFiles(juce::File::findFiles, true, "*.ns4n");
    pianoFiles.sort();
    if (!pianoFiles.isEmpty()) piano = pianoFiles[0];

    const auto owner = std::make_unique<NordVstProcessor>();   // too large for the stack
    NordVstProcessor& p = *owner;
    loadOnto(p, analog, "an ANALOG preset");
    loadOnto(p, samples, "a SAMPLES preset");
    loadOnto(p, fromB, "a preset of layer B");
    loadOnto(p, piano, "a piano preset");

    // it lights its layer, as a SYNTH preset does, and leaves the other's lamp
    set(p, panel::kPianoFocusParameter, 1.0f);
    for (const char* id : {"piano.a.on", "piano.b.on", "piano.section.on"}) set(p, id, 0.0f);
    p.importStagePreset(piano);
    check(get(p, "piano.a.on") == 0.0f && get(p, "piano.b.on") == 1.0f && get(p, "piano.section.on") == 1.0f,
          "PIANO off and dark, the focus on B: B lights alone, and the section with it");

    // what the Stage 4 lacks goes to its default, from a factory program too, on all three layers
    {
        static constexpr const char* kOwn[] = {"smpflt.on", "ampenv.sustain", "fenv.sustain", "ampenv.transient", "skipatk", "fenv.inv",
                                               "osc.env.mode", "osc.dual", "osc.ctrl.wheel", "filter.freq.wheel", "lfo.amount.wheel"};
        const auto off = [&](int l) {
            int wrong = 0;
            for (const char* name : kOwn) {
                const auto id = prefixOf(kSynth, l) + name;
                wrong += get(p, id) != panel::parameter(id)->defaultValue;
            }
            return wrong;
        };
        disturb(p, 1);
        for (const char* name : kOwn)
            for (int l = 0; l < 3; ++l) {
                const auto* spec = panel::parameter(prefixOf(kSynth, l) + name);
                set(p, spec->id, spec->defaultValue == 0.0f ? 1.0f : 0.0f);
            }
        check(off(0) == int(std::size(kOwn)) && off(1) == int(std::size(kOwn)), "calibration: the settings the Stage 4 lacks, off their defaults");
        p.importStagePreset(analog);
        check(off(1) == 0 && off(0) == int(std::size(kOwn)), "a SYNTH preset: at their defaults on its layer, the others' as they were");
        auto factory = content.getChildFile("ns4p/revk").findChildFiles(juce::File::findFiles, true, "*.ns4p");
        factory.sort();
        check(!factory.isEmpty() && p.loadProgram(factory[0]) && off(0) + off(1) + off(2) == 0, "a factory program: on the three layers");
    }

    // refusals: a sound the library lacks, a program under a preset's name
    const auto renamed = [](const juce::File& f, const ns4::Field& hash) {   // its sound's hash, changed
        auto data = bytesOf(f);
        auto program = *ns4::read(data).program;
        const auto& kind = ns4::fileKind(program.kind);
        program.set(hash, 1);
        const auto chain = program.bytes.begin() + ns4::kBodyOffset + ns4::kBlocks[kind.firstBlock].offset;
        std::copy(chain, chain + std::ptrdiff_t(data.size() - ns4::kChainOffset), data.begin() + ns4::kChainOffset);
        return data;
    };
    refuses(p, renamed(samples, ns4::field("synthA.smpNameHash")), ".ns4y", "sample not in the library");
    refuses(p, renamed(piano, ns4::field("pianoA.nameHash")), ".ns4n", "piano not in the library");
    refuses(p, bytesOf(unported), ".ns4y", "not playable");
    auto broken = bytesOf(analog);
    broken[ns4::kChainOffset] += 1;
    refuses(p, broken, ".ns4y", "block chain broken");
    auto programs = content.getChildFile("ns4p/revk").findChildFiles(juce::File::findFiles, true, "*.ns4p");
    if (!programs.isEmpty()) {
        programs.sort();
        refuses(p, bytesOf(programs[0]), ".ns4y", "not a section preset");
    }

    // the panel's way in: decoded on the worker, then the same load
    disturb(p, 2);
    const auto before = stateOf(p);
    bool done = false, opened = false;
    p.openLater(samples, [&](bool ok) { done = true, opened = ok; });
    for (int i = 0; i < 600 && !done; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    const auto names = changed(before, stateOf(p));
    check(opened && names.size() > 20 && outside(names, kSynth, 2, "openLater") == 0, "openLater opens it onto the focused layer");

    rawSamples(p, content);

    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
