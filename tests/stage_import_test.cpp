// Opening a Nord Stage 4 program (analog-port tickets 15, 19): every factory program under content/ns4p
// (never committed) loads through loadProgram, and each SYNTH layer it plays shows the wave and
// VIBRATO mode tests/golden/ns4p_import.tsv names, from nd-matrix-1's walk of the firmware's wave tree
// and the firmware's mode order (tools/ns4_import_expect.py), not from the plugin's tables. A layer
// the import loads silent must name a wave the panel truly lacks. The RevK programs are then played:
// a note sounds on every layer the import plays, each played alone, and none on a silent one; and
// the layers of a program played together are the sum of each played alone (ticket 19).
// Each played layer's effects show the types tests/golden/ns4p_import_fx.tsv names, from the
// firmware's value-name lists in its OS image (tools/ns4_import_fx_expect.py), with the program's
// GROUP, GLOBAL flags and FX layer focus (ticket 21).
//
// Calibrated by hand (the commits say how): the VIBRATO table unapplied, or WAVE taken as the
// panel's position, fails the names; layer A released by the note-on of another layer fails the
// sum (worst 303 times the peak). Ticket 21: MOD 1's type read as its firmware value (no pairing)
// fails the effects' names.
// Skips, and passes, without the corpus.
//
// With `<part> <parts>` after the files, a run takes every parts-th program of the list from the
// part-th, so that the parts, run side by side, cover the list between them; what does not go by the
// list (the bundles, the named programs, the program list) is part 0's.

#include "../source/plugin/PluginProcessor.h"
#include "../source/plugin/StageImport.h"
#include "temp_folder.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

bool same(const juce::String& a, const std::string& b) { return a.equalsIgnoreCase(juce::String(b)); }

// A layer's effects as the golden names them: option/VARIATION for a type, the option alone for
// DELAY's FILTER and REVERB's COLOR, then GROUP, the GLOBAL flags and the FX layer focus.
std::string fxRow(NordVstProcessor& p, const juce::String& layer) {
    const auto text = [&](const juce::String& param) {
        return p.state().getParameter(param)->getCurrentValueAsText().toStdString();
    };
    const auto raw = [&](const juce::String& param) {
        return std::to_string(int(std::lround(p.state().getRawParameterValue(param)->load())));
    };
    const juce::String l = "synth." + layer + ".";
    std::string row;
    for (const char* unit : {"mod1", "mod2", "amp"})
        row += text(l + unit + ".type") + "/" + raw(l + unit + ".variation") + "\t";
    row += text(l + "delay.effects") + "/" + raw(l + "delay.variation") + "\t" + text(l + "delay.filter") + "\t";
    row += text(l + "reverb.type") + "/" + raw(l + "reverb.variation") + "\t" + text(l + "reverb.color") + "\t";
    namespace panel = nordvst::panel;
    row += raw(panel::kSynthFxGroupParameter) + "\t";
    for (const char* g : {"fx.global.delay", "fx.global.comp", "fx.global.reverb"}) row += raw(g);   // the golden's
    return row + "\t" + text(panel::kSynthFxFocusParameter);
}

// Layer `layer`'s (a, b, c) parameter `name`: `synth.b.vibrato`.
juce::String id(const std::string& layer, const char* name) { return "synth." + juce::String(layer) + "." + name; }

int choice(NordVstProcessor& p, const juce::String& param) {
    return int(std::lround(p.state().getRawParameterValue(param)->load()));
}

void setOn(NordVstProcessor& p, const std::string& layer, bool on) {
    p.state().getParameter(id(layer, "on"))->setValueNotifyingHost(on ? 1.0f : 0.0f);
}

// The panel has a wave of this type, category and name (any position).
bool panelHas(const std::string& type, const std::string& category, const std::string& wave) {
    namespace sy = nordvst::synth;
    for (int w = 0; w < sy::kSelectableWaves; ++w) {
        const auto n = sy::waveNames(w);
        if (same(n.type, type) && same(n.category, category) && same(juce::String(n.wave), wave)) return true;
    }
    return false;
}

// A note held for `kBlocks` blocks, both channels one after the other.
std::vector<float> playNote(NordVstProcessor& p, int kBlocks = 40, int key = 60) {
    constexpr int kFrames = 512;
    p.prepareToPlay(48000.0, kFrames);   // every voice and tail of the last program gone
    juce::AudioBuffer<float> buffer(2, kFrames);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, key, 0.8f), 0);
    std::vector<float> out(std::size_t(2 * kFrames * kBlocks));
    for (int block = 0; block < kBlocks; ++block) {
        buffer.clear();
        p.processBlock(buffer, midi);
        midi.clear();
        for (int ch = 0; ch < 2; ++ch)
            std::copy_n(buffer.getReadPointer(ch), kFrames,
                        out.begin() + std::ptrdiff_t((ch * kBlocks + block) * kFrames));
    }
    return out;
}

float peakOf(const std::vector<float>& x) {
    float peak = 0.0f;
    for (float v : x) peak = std::max(peak, std::abs(v));
    return peak;
}

}  // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI juce;
    if (argc != 4 && argc != 6) {
        std::printf("usage: stage_import_test <content/ns4p> <tests/golden/ns4p_import.tsv> "
                    "<tests/golden/ns4p_import_fx.tsv> [<part> <parts>]\n");
        return 2;
    }
    const int part = argc == 6 ? std::atoi(argv[4]) : 0, parts = argc == 6 ? std::atoi(argv[5]) : 1;
    if (part < 0 || part >= parts) {
        std::printf("part %d of %d: no such part\n", part, parts);
        return 2;
    }
    {   // the firmware's name of every Stage 4 wave places back on that wave, and no other name places
        // (W2's waves, from kFirstW2, are the Wave 2's: the Stage has no name for them)
        namespace sy = nordvst::synth;
        int back = 0;
        for (int w = 0; w < sy::kFirstW2; ++w) {
            sy::WavePosition pos;
            back += sy::wavePosition(sy::firmwareWaveOf(w), pos) && sy::selectedWave(pos.type, pos.cat, pos.wave) == w;
        }
        sy::WavePosition pos;
        check(back == sy::kFirstW2 && !sy::wavePosition({0, 0, 99}, pos) && !sy::wavePosition({4, 0, 0}, pos)
                  && !sy::wavePosition({1, sy::fm::kCategories, 0}, pos),
              "wavePosition inverts firmwareWaveOf on every Stage 4 wave and refuses the others");
    }
    const juce::File root{juce::String(argv[1])};
    if (!root.isDirectory()) {
        std::printf("SKIP: no corpus at %s\n", argv[1]);
        return failures == 0 ? 0 : 1;
    }
    const auto owner = std::make_unique<NordVstProcessor>();
    NordVstProcessor& p = *owner;
    std::map<std::string, std::string> fxGolden;   // "path\tlayer": the rest of the row
    {
        std::ifstream fx(argv[3]);
        for (std::string row; std::getline(fx, row);) {
            if (row.empty() || row[0] == '#') continue;
            if (row.back() == '\r') row.pop_back();
            const auto second = row.find('\t', row.find('\t') + 1);
            fxGolden[row.substr(0, second)] = row.substr(second + 1);
        }
    }
    int fxRows = 0, fxNamed = 0;
    std::string firstFxMiss;
    std::ifstream golden(argv[2]);
    std::string line, last;
    int listed = 0, programs = 0, loaded = 0, rows = 0, named = 0, silentRight = 0, silent = 0, played = 0, sounded = 0,
        quiet = 0, quietSilent = 0, oscSilent = 0, unheard = 0, onW2 = 0;
    std::string firstMiss;
    std::map<std::string, std::vector<std::string>> together;   // RevK programs: the layers judged playing
    std::map<std::string, bool> spoilt;                          // RevK programs with a layer not judged
    std::map<std::string, bool> noisy;                           // programs with a layer on a noise wave
    std::set<std::string> others;                                // the programs the other parts take
    while (std::getline(golden, line)) {
        if (line.empty() || line[0] == '#') continue;
        if (line.back() == '\r') line.pop_back();
        std::istringstream row(line);
        std::string col[7];
        for (auto& c : col) std::getline(row, c, '\t');
        const bool first = col[0] != last;
        last = col[0];
        listed += first;
        if ((listed - 1) % parts != part) {
            others.insert(col[0]);
            continue;
        }
        programs += first;
        ++rows;
        if (!p.loadProgram(root.getChildFile(juce::String(col[0])))) continue;
        p.state().getParameter("piano.section.on")->setValueNotifyingHost(0.0f);   // SYNTH alone in the renders below
        loaded += first;
        for (const char* l : {"a", "b", "c"}) onW2 += choice(p, id(l, "osc.type")) == nordvst::synth::kTypeW2;
        const std::string layer = col[1] == "-" ? "a" : std::string(1, char(std::tolower(col[1][0])));
        // loaded silent (a wave or sample the plugin lacks, or no layer), as the display says; a layer
        // whose own LEVEL is 0 plays, unheard
        const auto note = p.importNote();
        // (a layer's lines start with its letter; with no layer, any line)
        const juce::String prefix = col[1] == "-" ? juce::String() : juce::String(col[1]) + ": ";
        bool isSilent = false;
        for (const auto& l : juce::StringArray::fromLines(note))
            isSilent = isSilent || (l.startsWith(prefix) && l.endsWith(": silent"));
        // LEVEL 0, or 1 (-84 dB: a level the program's Morph raises, Danceflr Peak MW's layer B)
        const bool levelZero = p.state().getRawParameterValue(id(layer, "level"))->load() < 1.5f / 127.0f;
        silent += isSilent;
        // the names: VIBRATO always, the wave on an oscillator layer the panel plays
        bool ok = col[1] == "-" || same(p.state().getParameter(id(layer, "vibrato"))->getCurrentValueAsText(), col[6]);
        if (col[1] != "-")
            ok = ok && p.state().getRawParameterValue(id(layer, "on"))->load() > 0.5f;   // its ON lit
        if (col[2] == "ANALOG") {
            if (isSilent) {
                ++oscSilent;
                silentRight += !panelHas(col[3], col[4], col[5]);
            } else {
                namespace sy = nordvst::synth;
                const int wave = sy::selectedWave(choice(p, id(layer, "osc.type")), choice(p, id(layer, "osc.cat")),
                                                  choice(p, id(layer, "osc.wave")));
                const auto n = sy::waveNames(wave);
                ok = ok && same(n.type, col[3]) && same(n.category, col[4]) && same(juce::String(n.wave), col[5]);
                if (sy::noiseStepsOf(wave) > 0) noisy[col[0]] = true;
            }
        }
        named += ok;
        if (!ok && firstMiss.empty()) firstMiss = line;
        // the effects, by name
        if (col[1] != "-") {
            ++fxRows;
            const auto want = fxGolden.find(col[0] + "\t" + col[1]);
            const auto have = fxRow(p, juce::String(layer));
            const bool fxOk = want != fxGolden.end() && want->second == have;
            fxNamed += fxOk;
            if (!fxOk && firstFxMiss.empty())
                firstFxMiss = col[0] + " " + col[1] + ": " + have + " for "
                              + (want == fxGolden.end() ? std::string("no row") : want->second);
        }
        // the sound, on the RevK programs: this layer alone
        if (col[0].rfind("revk/", 0) == 0) {
            for (const char* other : {"a", "b", "c"})
                if (other != layer) setOn(p, other, false);
            // C4, or on a split program the first C the layer's KB ZONE reaches
            const auto zone = nordvst::zones::range(choice(p, id(layer, "zone")), p.split(),
                                                    p.state().getRawParameterValue("split.on")->load() > 0.5f);
            int key = 60;
            for (const int c : {60, 48, 72, 36, 84, 24, 96})
                if (zone.gain(c) > 0.0f) { key = c; break; }
            float peak = peakOf(playNote(p, 40, key));
            // a slow attack or an arpeggiator's first step past that window: four seconds
            if (!isSilent && peak <= 1.0e-4f) peak = peakOf(playNote(p, 400, key));
            if (isSilent) {
                ++quietSilent;
                quiet += peak == 0.0f;
                spoilt[col[0]] = true;
            } else if (levelZero) {
                ++unheard;   // its own LEVEL 0 or 1
                spoilt[col[0]] = true;
            } else {
                ++played;
                sounded += peak > 1.0e-4f;
                if (peak <= 1.0e-4f) std::printf("  quiet: %s %s (peak %g)\n", col[0].c_str(), col[1].c_str(), double(peak));
                together[col[0]].push_back(layer);
            }
        }
    }
    std::printf("stage programs: %d of %d listed (%d layer rows), %d loaded, %d rows named as the firmware names them, "
                "%d loaded silent\n", programs, listed, rows, loaded, named, silent);
    std::printf("  RevK played alone: %d of %d layers sound; %d of %d silent ones stay silent; %d not judged (LEVEL 0 "
                "or 1)\n", sounded, played, quiet, quietSilent, unheard);
    if (!firstMiss.empty()) std::printf("  first miss: %s\n", firstMiss.c_str());
    check(listed == 768 && programs == (listed - part + parts - 1) / parts && loaded == programs,
          "every factory program loads");
    std::printf("  layers on OSC TYPE W2 after an import: %d\n", onW2);
    check(onW2 == 0, "a Stage 4 program import never selects W2 (wave2-port ticket 88)");
    check(named == rows, "every played layer's wave, VIBRATO and ON are the firmware's, by name");
    // a golden row of no listed program is wanted here, so it fails every part
    const auto fxWanted = std::count_if(fxGolden.begin(), fxGolden.end(), [&](const auto& row) {
        return others.count(row.first.substr(0, row.first.find('\t'))) == 0;
    });
    std::printf("  effects: %d of %d played layers named as the firmware's lists name them (%d golden rows)\n", fxNamed,
                fxRows, int(fxWanted));
    if (!firstFxMiss.empty()) std::printf("  first effects miss: %s\n", firstFxMiss.c_str());
    check(fxRows == int(fxWanted) && fxNamed == fxRows,
          "every played layer's effects, GROUP, GLOBAL and FX focus are the firmware's, by name");
    std::printf("  oscillator layers loaded silent: %d, %d of them on a wave the panel lacks\n", oscSilent, silentRight);
    check(silentRight == oscSilent, "an oscillator layer loads silent only on a wave the panel lacks");
    check(played > 0 && sounded == played, "a note sounds on every layer the import plays");
    check(quiet == quietSilent, "and none on a layer it loads silent");

    // Ticket 19: two and three layers of a RevK program played together are the sum of each layer
    // played alone (the shared pool steals nothing on one key; the rack's resampling is linear, so
    // the sum differs by rounding only). Programs with a layer silent or not judged are left out,
    // and so are those with a layer on a noise wave: the layers' noise voices share their core's
    // stream (misc.h NoiseStreams, ticket 16), so a layer alone draws other words than with the others.
    // Each render on a fresh processor: an arpeggiator's RANDOM is seeded once, at construction, as
    // the firmware's at boot, so a second render of one would walk other notes.
    // Under GLOBAL REVERB the layers share one reverb, run on their sum together and on each layer
    // alone apart: linear, but its register rounding builds up in its feedback, so REVERB is
    // switched off there. Measured on Cute Orchestra (RevK F, three layers, STAGE): 1.05e-4 of the
    // peak with it, 1.2e-4 and 9.9e-5 at half and quarter LEVEL (rounding: the same share at any
    // level, no saturation), 4.5e-7 with REVERB off.
    int pairs = 0, triples = 0, held = 0, noise = 0;
    float worst = 0.0f;
    std::string worstName;
    for (const auto& [path, layers] : together) {
        if (layers.size() < 2 || spoilt.count(path) != 0) continue;
        if (noisy.count(path) != 0) {
            ++noise;
            continue;
        }
        (layers.size() == 2 ? pairs : triples) += 1;
        const auto render = [&, &path = path](const std::string& alone) {
            const auto fresh = std::make_unique<NordVstProcessor>();
            fresh->loadProgram(root.getChildFile(juce::String(path)));
            fresh->state().getParameter("piano.section.on")->setValueNotifyingHost(0.0f);   // the layers' sum is SYNTH's
            // a GLOBAL unit runs on the layers' sum (ticket 23): off, so the layers stay apart
            for (const char* flag : nordvst::panel::kFxGlobalParameters) {
                if (choice(*fresh, flag) == 0) continue;
                const auto unit = juce::String(flag).fromLastOccurrenceOf(".", false, false);
                for (const char* other : {"a", "b", "c"})
                    fresh->state().getParameter(id(other, (unit + ".on").toRawUTF8()))->setValueNotifyingHost(0.0f);
            }
            for (const char* other : {"a", "b", "c"})
                if (!alone.empty() && other != alone) setOn(*fresh, other, false);
            return playNote(*fresh);
        };
        const auto all = render({});
        std::vector<float> sum(all.size(), 0.0f);
        for (const auto& alone : layers) {
            const auto part = render(alone);
            for (std::size_t i = 0; i < sum.size(); ++i) sum[i] += part[i];
        }
        float diff = 0.0f;
        for (std::size_t i = 0; i < sum.size(); ++i) diff = std::max(diff, std::abs(all[i] - sum[i]));
        const float relative = diff / std::max(peakOf(all), 1.0e-9f);
        held += relative < 1.0e-4f;
        if (relative >= worst) {
            worst = relative;
            worstName = path;
        }
    }
    std::printf("  RevK layers together against the sum of each alone: %d two-layer and %d three-layer programs, "
                "worst %g of the peak (%s); %d left out for a noise layer\n", pairs, triples, double(worst),
                worstName.c_str(), noise);
    check(pairs > 0 && triples > 0 && held == pairs + triples,
          "two and three layers together are each layer's own render, to 1e-4 of the peak");
    if (part != 0) {
        std::printf("%s\n", failures == 0 ? "PASS" : "FAILED");
        return failures == 0 ? 0 : 1;
    }
    // The sound bundles' programs (content/programs keeps a copy of what tools/ns4pbundle_extract.py
    // writes to the patch folder; their pianos and samples are in content/piano and content/samples):
    // each opens, and finds the sample every SAMPLES layer it plays names, and the piano its scene
    // I PIANO layers name (the loaded piano's stem hashes to the layer's nameHash). Calibrated by
    // hand: one bundle's .nsmp4 renamed away gives its programs "sample not in the library".
    if (const auto bundles = root.getParentDirectory().getChildFile("programs"); bundles.isDirectory()) {
        int opened = 0, total = 0, unfound = 0, pianoRight = 0, pianoOff = 0;
        for (const auto& entry : juce::RangedDirectoryIterator(bundles, true, "*.ns4p")) {
            ++total;
            opened += p.loadProgram(entry.getFile());
            unfound += p.importNote().contains("sample not in the library");
            juce::MemoryBlock raw;
            entry.getFile().loadFileAsData(raw);
            const auto read = nordvst::ns4::read({static_cast<const std::uint8_t*>(raw.getData()), raw.getSize()});
            namespace ns4 = nordvst::ns4;
            bool right = true, lit = false;
            for (int l = 0; l < 2; ++l) {
                if (p.state().getRawParameterValue(l == 0 ? "piano.a.on" : "piano.b.on")->load() <= 0.5f) continue;
                lit = true;
                right = right && read.program
                        && ns4::soundHash(p.pianoName(l).toStdString())
                               == std::uint32_t(read.program->get(ns4::ofLayer(ns4::field("pianoA.nameHash"), l)));
            }
            (lit ? pianoRight : pianoOff) += right;
        }
        std::printf("  sound bundles: %d of %d programs open, %d with a sample not found; piano right on %d, "
                    "PIANO off on %d\n", opened, total, unfound, pianoRight, pianoOff);
        check(total > 0 && opened == total && unfound == 0, "every bundle program opens and finds its samples");
        check(pianoRight + pianoOff == total && pianoRight > 0, "every bundle program loads the piano it names");
    }
    // KB TOUCH: the two programs nd-matrix-1 recalled through the firmware (piano-touch-curves.md
    // s4a) land on the panel's HEAVY and LIGHT (LIGHT, MED, HEAVY = 0, 1, 2).
    for (const auto& [name, want] : {std::pair{"Pearl Upright", 2}, std::pair{"Shimmer Upright", 0}}) {
        const auto file = root.getChildFile("revk/Bank A").getChildFile(juce::String(name) + ".ns4p");
        check(p.loadProgram(file) && choice(p, "piano.a.touch") == want,
              std::string(name) + " imports KB TOUCH " + std::to_string(want) + ", not "
                  + std::to_string(choice(p, "piano.a.touch")));
    }
    // KB ZONE: SPLIT, the split points and each layer's zone code as stored (tools/ns4_decode.py dump):
    // M Lead Pad Split has Mid alone at setting 4 (C4) and SYNTH A, B, C on codes 4, 6, 9; B3 Praise
    // Split has Mid at setting 3 (F3)
    {
        const auto bank = root.getChildFile("revk/Bank A");
        check(p.loadProgram(bank.getChildFile("M Lead Pad Split.ns4p"))
                  && p.state().getRawParameterValue("split.on")->load() == 1.0f
                  && choice(p, "synth.a.zone") == 4 && choice(p, "synth.b.zone") == 6 && choice(p, "synth.c.zone") == 9,
              "M Lead Pad Split imports SPLIT on and the SYNTH codes 4, 6, 9");
        const auto s = p.split();
        check(!s.point[0] && s.point[1] && !s.point[2] && s.position[1] == 4 && s.width[1] == 0,
              "M Lead Pad Split imports Mid alone at setting 4");
        check(p.loadProgram(bank.getChildFile("B3 Praise Split.ns4p")) && p.split().position[1] == 3,
              "B3 Praise Split imports Mid at setting 3");
    }
    // TIMBRE: kEq read off the files (tools/ns4_decode.py dump), on the panel's OFF, BRIGHT, MID, SOFT
    // (0..3): Pearl Upright 0 off, Classic Wurly 3 bright, Shimmer Upright 1 soft, and Stereo Wah Clav's
    // Clav EQ 6, which the panel has no lamp for, OFF and named.
    for (const auto& [name, want] : {std::pair{"Pearl Upright", 0}, std::pair{"Classic Wurly", 1},
                                     std::pair{"Shimmer Upright", 3}, std::pair{"Stereo Wah Clav", 0}}) {
        const auto file = root.getChildFile("revk/Bank A").getChildFile(juce::String(name) + ".ns4p");
        check(p.loadProgram(file) && choice(p, "piano.a.timbre") == want,
              std::string(name) + " imports TIMBRE " + std::to_string(want) + ", not "
                  + std::to_string(choice(p, "piano.a.timbre")));
    }
    check(p.importNote().contains("PIANO A: TIMBRE 6 (Clav EQ)"), "a Clav EQ timbre is named");
    // The program list holds the factory: every RevK program under the content the plugin finds is in
    // the library's first source, Usine (patch-nav ticket 03; before it, availablePrograms read the
    // ns4p folder, seen failing at 0 listed).
    {
        // a patch folder of the test's own: nothing is written in the user's Documents
        const TempFolder temp("nordvst_stage_import_patches");
        const juce::File patches(temp.path.wstring().c_str());
        const auto library = NordVstProcessor::scanPatches(patches);   // creates none (program_store)
        int total = 0, found = 0;
        for (const auto& entry : juce::RangedDirectoryIterator(root.getChildFile("revk"), true, "*.ns4p")) {
            ++total;
            const auto at = nordvst::ns4::find(library, std::filesystem::path(entry.getFile().getFullPathName().toWideCharPointer()));
            found += at && at->source == 0 && library[0].name == "Usine";
        }
        std::printf("  program list: %d of %d factory programs in Usine\n", found, total);
        check(total > 0 && found == total, "the program list holds every factory program");
    }
    std::printf("%s\n", failures == 0 ? "PASS" : "FAILED");
    return failures == 0 ? 0 : 1;
}
