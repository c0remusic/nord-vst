// Plays every factory program, every piano and every sample as a player would (v1's criterion 4): a
// tool, not a test. It measures and judges nothing: tools/program_sweep.py reads what it writes.
//
//   nordvst_program_sweep programs|pianos|samples OUT.tsv [--slice I/N] [--only TEXT]
//                         [--done FILE.tsv] [--brief] [--set ID=VALUE] [--plant WHAT]
//
// 48 kHz, blocks of 128, an offline render. Each note starts from PANIC, so from silence, every
// controller at 0. For each item, on keys 21 to 108 by 3:
//
// - velocity 120, held 1.5 s at least and until it sounds (8 s at most), then let go and played until
//   no voice is left and the output has been under -100 dBFS for 0.5 s (1.5 with a DELAY on: its longest is
//   1.416), 10 s at most. The key that ends worst then gets 130 s: RELEASE at 127 takes 111;
// - velocities 30 and 80, over the stretch that was measured at 120: 0.5 s, or 0.5 s past the first sound;
// - a program's velocity 120 again with the wheel, the pressure and the control pedal up; and, for a key
//   silent at 0, each of the three alone. A piano or a sample has no Morph;
// - four four-note chords at velocity 100, held 2 s.
//
// A piano plays alone in layer A and a sample alone in SYNTH A, every other control at its default but
// AMP ENV VELOCITY, at 2 for a sample: its default, OFF, plays every velocity alike.
//
// The lines, tab-separated, levels in dBFS (-180 for silence):
//   ITEM kind name loaded organ note   (organ: scene I plays that section, which the plugin has not)
//   P id value                        a parameter
//   S layer name                      the sound a layer holds
//   M id wheel pressure pedal         a Morph's depths
//   Z layer gain...                   KB ZONE's gain on each key
//   N key velocity first rms peak layer...   `first` ms (-1: silent); `m120` with the controllers up
//   A key source peak                 a silent key with one controller up
//   E key limit seconds before last voices    the last sound after the release; the peaks of the last two
//                                     seconds played and the voices left when the limit came first
//   C root peak                       a chord
//   X what                            what the sweep itself cannot have
//   DONE seconds
//
// --done leaves out what FILE already has to its DONE line, to go on from a run that stopped. --brief plays
// neither velocities 30 and 80 nor the chords: what is silent and what never ends, in less time.
//
// --set writes a parameter once each item is loaded: synth.kb.hold=0 shows what else never ends where KB
// HOLD keeps the keys.
//
// --plant puts a fault in, which program_sweep.py must name: `flat` (every velocity 100), `stuck` (no key-up),
// `loud` (the output eight times). --set LAYER.level=0 plants a layer, or an item, that is silent.

#include "../source/ns4/program.h"
#include "../source/plugin/PluginProcessor.h"
#include "../source/plugin/ZoneTable.h"
#include "../tests/temp_folder.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace {

// The voices are private: read by explicit instantiation, as host_soak.cpp does.
int pianoVoices(const NordVstProcessor&, std::size_t layer);
int synthVoices(const NordVstProcessor&, int layer);
float zoneGain(const NordVstProcessor&, const juce::String& zone, bool split, int key);
template <auto Pianos, auto Synth, auto Zone>
struct Expose {
    friend int pianoVoices(const NordVstProcessor& p, std::size_t l) { return int((p.*Pianos)[l].player.activeVoices()); }
    friend int synthVoices(const NordVstProcessor& p, int l) { return (p.*Synth)[l].activeVoices(); }
    friend float zoneGain(const NordVstProcessor& p, const juce::String& zone, bool split, int key) {
        return (p.*Zone)(const_cast<NordVstProcessor&>(p).state().getRawParameterValue(zone), p.split(), split, key);
    }
};
template struct Expose<&NordVstProcessor::pianos_, &NordVstProcessor::synth_, &NordVstProcessor::zoneGain>;

constexpr int kBlock = 128, kLowest = nordvst::zones::kLowestKey, kHighest = nordvst::zones::kHighestKey, kStep = 3;
constexpr double kRate = 48000.0;
constexpr float kQuiet = 1.0e-5f, kHeard = 1.0e-4f;   // -100 dBFS ends a sound, -80 is one
constexpr int kLayers = NordVstProcessor::kMeteredLayers;
constexpr std::array<const char*, kLayers> kLayerIds{"piano.a", "piano.b", "synth.a", "synth.b", "synth.c"};

int blocksOf(double seconds) { return int(std::ceil(seconds * kRate / kBlock)); }
double secondsOf(int blocks) { return blocks * kBlock / kRate; }
double dB(double x) { return 20.0 * std::log10(std::max(x, 1.0e-9)); }

struct Block {
    float peak = 0.0f;
    double energy = 0.0;
};

std::string nameOf(const std::string& kind, const juce::File& file) {
    return (kind == "programs" ? NordVstProcessor::programKey(file) : file.getFileNameWithoutExtension()).toStdString();
}

// The items `path` has to their DONE line.
std::set<std::string> finished(const std::string& path) {
    std::set<std::string> names;
    std::ifstream in(path);
    std::string item;
    for (std::string line; std::getline(in, line);) {
        if (line.starts_with("ITEM\t")) {
            const auto at = line.find('\t', 5) + 1;
            item = line.substr(at, line.find('\t', at) - at);
        } else if (line.starts_with("DONE\t")) names.insert(item);
    }
    return names;
}

class Sweep {
public:
    Sweep(NordVstProcessor& p, std::FILE* out, std::string plant, std::vector<std::pair<std::string, float>> fixed, bool brief)
        : p_(p), out_(out), plant_(std::move(plant)), fixed_(std::move(fixed)), brief_(brief) {}

    void play(const std::string& kind, const juce::File& file) {
        const auto started = std::chrono::steady_clock::now();
        const bool loaded = kind == "programs" ? p_.importStageProgram(file)
                          : kind == "pianos"   ? p_.loadPiano(file, 0)
                                               : p_.loadSample(file, 0);
        for (const auto& [id, value] : fixed_) set(id, value);
        describe(kind, file, loaded);
        const auto any = [&](const char* name) {
            return std::any_of(kLayerIds.begin(), kLayerIds.end(), [&](const char* layer) {
                const auto* v = p_.state().getRawParameterValue(juce::String(layer) + name);   // PIANO has no RUN
                return v != nullptr && v->load() > 0.5f;
            });
        };
        delay_ = any(".delay.on");
        arp_ = any(".arp.run");
        if (loaded) notes(kind == "programs");
        std::fprintf(out_, "DONE\t%.1f\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count());
        std::fflush(out_);
    }

    void set(const juce::String& id, float value) {
        auto& parameter = *p_.state().getParameter(id);
        parameter.setValueNotifyingHost(parameter.convertTo0to1(value));
    }

private:
    Block render() {
        p_.processBlock(buffer_, midi_);
        midi_.clear();
        if (plant_ == "loud") buffer_.applyGain(8.0f);
        Block b;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < kBlock; ++i) {
                const float x = buffer_.getSample(c, i);
                b.peak = std::max(b.peak, std::fabs(x));
                b.energy += double(x) * x;
            }
        return b;
    }

    int voices() const {
        int n = 0;
        for (std::size_t l = 0; l < 2; ++l) n += pianoVoices(p_, l);
        for (int l = 0; l < 3; ++l) n += synthVoices(p_, l);
        return n;
    }

    void panic() {
        set("plugin.panic", 0.0f), set("plugin.panic", 1.0f);   // asked for by its going on
        render();
        for (int b = blocksOf(0.2); b > 0 && render().peak >= kQuiet; --b) {}
        if (voices() > 0) std::fprintf(out_, "X\t%d voices left by PANIC\n", voices());
        for (int l = 0; l < kLayers; ++l) (void)p_.takeLayerPeak(l);
    }

    void key(int note, int velocity) {
        if (velocity > 0) midi_.addEvent(juce::MidiMessage::noteOn(1, note, juce::uint8(plant_ == "flat" ? 100 : velocity)), 0);
        else if (plant_ != "stuck") midi_.addEvent(juce::MidiMessage::noteOff(1, note), 0);
    }

    // 0 the wheel, 1 the pressure, 2 the control pedal
    void control(int source) {
        midi_.addEvent(source == 1 ? juce::MidiMessage::channelPressureChange(1, 127)
                                   : juce::MidiMessage::controllerEvent(1, source == 0 ? 1 : 11, 127), 0);
    }

    struct Heard {
        int first = -1;   // the first sound's block
        float peak = 0.0f;
        std::vector<Block> blocks;
    };

    // A key from PANIC, with these controllers up, until 0.5 s past the first sound: `least` blocks at least,
    // `most` at most, and no longer than 0.5 s where no voice started and no arpeggiator may start one.
    Heard strike(int note, int velocity, int least, int most, std::initializer_list<int> controls = {}) {
        panic();
        for (int source : controls) control(source);
        key(note, velocity);
        Heard h;
        const int half = blocksOf(0.5);
        for (int b = 0; b < most && (b < least || h.first < 0 || b < h.first + half); ++b) {
            if (b >= half && h.first < 0 && !arp_ && voices() == 0) break;
            h.blocks.push_back(render());
            h.peak = std::max(h.peak, h.blocks.back().peak);
            if (h.first < 0 && h.blocks.back().peak >= kHeard) h.first = b;
        }
        return h;
    }

    void note(int key, const char* velocity, const Heard& h, int window) {
        double energy = 0.0;
        for (int b = 0; b < std::min(window, int(h.blocks.size())); ++b) energy += h.blocks[std::size_t(b)].energy;
        std::fprintf(out_, "N\t%d\t%s\t%.0f\t%.2f\t%.2f", key, velocity, h.first < 0 ? -1.0 : 1000.0 * secondsOf(h.first),
                     dB(std::sqrt(energy / (2.0 * kBlock * window))), dB(h.peak));
        for (int l = 0; l < kLayers; ++l) std::fprintf(out_, "\t%.1f", dB(p_.takeLayerPeak(l)));
        std::fprintf(out_, "\n");
    }

    // After the key-up, until it has ended or `limit` seconds. The seconds it lasted, and past the limit those it
    // still has to fall to silence at its last rate: a voice left silent, or a sound that does not fall, has the most.
    double end(int key, double limit) {
        this->key(key, 0);
        int b = 0, last = 0, left = 0;
        std::vector<float> peaks;
        const int most = blocksOf(limit), gap = blocksOf(delay_ ? 1.5 : 0.5);
        for (; b < most; ++b) {
            peaks.push_back(render().peak);
            if (peaks.back() >= kQuiet) last = b + 1;
            left = voices();
            if (left == 0 && b - last >= gap) break;
        }
        const auto loudest = [&](int from, int to) {
            float x = 0.0f;
            for (int i = std::max(0, from); i < to; ++i) x = std::max(x, peaks[std::size_t(i)]);
            return x;
        };
        const int second = blocksOf(1.0), size = int(peaks.size());
        const bool cut = b == most;
        const float before = cut ? loudest(size - 2 * second, size - second) : 0.0f, now = cut ? loudest(size - second, size) : 0.0f;
        std::fprintf(out_, "E\t%d\t%.0f\t%.2f\t%.1f\t%.1f\t%d\n", key, limit, secondsOf(last), dB(before), dB(now), cut ? left : 0);
        if (!cut) return secondsOf(last);
        return limit + (now < kQuiet ? 1.0e6 : (dB(now) - dB(kQuiet)) / std::max(dB(before) - dB(now), 1.0e-4));
    }

    void notes(bool morphs) {
        const int least = blocksOf(0.5);
        double worst = -1.0;
        int worstKey = 60;
        for (int k = kLowest; k <= kHighest; k += kStep) {
            const Heard top = strike(k, 120, blocksOf(1.5), blocksOf(8.0));
            const int window = std::max(0, top.first) + least;
            note(k, "120", top, window);
            if (const double e = end(k, 10.0); e > worst) worst = e, worstKey = k;
            if (!brief_)
                for (int v : {30, 80}) note(k, std::to_string(v).c_str(), strike(k, v, window, window), window);
            if (!morphs) continue;
            note(k, "m120", strike(k, 120, window, blocksOf(2.0), {0, 1, 2}), window);
            for (int s = 0; top.first < 0 && s < 3; ++s)
                std::fprintf(out_, "A\t%d\t%d\t%.1f\n", k, s, dB(strike(k, 120, least, blocksOf(2.0), {s}).peak));
        }
        if (worst >= 10.0) {   // the limit came first
            panic();
            key(worstKey, 120);
            for (int b = blocksOf(1.5); b > 0; --b) render();
            end(worstKey, 130.0);
        }
        if (!brief_) for (int root : {36, 48, 60, 72}) {
            panic();
            for (int step : {0, 4, 7, 11}) key(root + step, 100);
            float peak = 0.0f;
            for (int b = blocksOf(2.0); b > 0; --b) peak = std::max(peak, render().peak);
            std::fprintf(out_, "C\t%d\t%.2f\n", root, dB(peak));
        }
        panic();
    }

    void describe(const std::string& kind, const juce::File& file, bool loaded) {
        int organ = 0;
        juce::MemoryBlock raw;
        if (kind == "programs" && file.loadFileAsData(raw))
            if (const auto read = nordvst::ns4::read({static_cast<const std::uint8_t*>(raw.getData()), raw.getSize()}); read.program)
                organ = read.program->get(nordvst::ns4::field("common.sectionEnableOrg_I"));
        std::fprintf(out_, "ITEM\t%s\t%s\t%d\t%d\t%s\n", kind.c_str(), nameOf(kind, file).c_str(), loaded, organ,
                     p_.importNote().replace("\n", " | ").toRawUTF8());
        for (auto* parameter : p_.getParameters())
            if (const auto* r = dynamic_cast<juce::RangedAudioParameter*>(parameter); r != nullptr)
                std::fprintf(out_, "P\t%s\t%g\n", r->paramID.toRawUTF8(), r->convertFrom0to1(r->getValue()));
        const auto state = p_.stateTree();
        for (const auto& morph : state.getChildWithName(NordVstProcessor::kMorphsChild)) {
            std::fprintf(out_, "M\t%s", morph.getProperty("id").toString().toRawUTF8());
            for (int i = 0; i < morph.getNumProperties(); ++i)
                if (morph.getPropertyName(i) != juce::Identifier("id")) std::fprintf(out_, "\t%.3f", double(morph.getProperty(morph.getPropertyName(i))));
            std::fprintf(out_, "\n");
        }
        const bool split = p_.state().getRawParameterValue("split.on")->load() > 0.5f;
        for (int l = 0; l < kLayers; ++l) {
            std::fprintf(out_, "S\t%s\t%s\n", kLayerIds[std::size_t(l)], (l < 2 ? p_.pianoName(l) : p_.loadedName(l - 2)).toRawUTF8());
            std::fprintf(out_, "Z\t%s", kLayerIds[std::size_t(l)]);
            for (int k = kLowest; k <= kHighest; k += kStep) std::fprintf(out_, "\t%.2f", double(zoneGain(p_, juce::String(kLayerIds[std::size_t(l)]) + ".zone", split, k)));
            std::fprintf(out_, "\n");
        }
    }

    NordVstProcessor& p_;
    std::FILE* out_;
    std::string plant_;
    std::vector<std::pair<std::string, float>> fixed_;   // --set
    bool brief_;
    bool delay_ = false, arp_ = false;   // on in some layer
    juce::AudioBuffer<float> buffer_{2, kBlock};
    juce::MidiBuffer midi_;
};

}  // namespace

int main(int argc, char** argv) {
    std::string kind, path, only, plant, from;
    std::vector<std::pair<std::string, float>> fixed;
    std::set<std::string> already;
    bool brief = false;
    int slice = 0, slices = 1;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--slice" && i + 1 < argc) std::sscanf(argv[++i], "%d/%d", &slice, &slices);
        else if (a == "--only" && i + 1 < argc) only = argv[++i];
        else if (a == "--plant" && i + 1 < argc) plant = argv[++i];
        else if (a == "--done" && i + 1 < argc) already = finished(from = argv[++i]);
        else if (a == "--brief") brief = true;
        else if (a == "--set" && i + 1 < argc) {
            const std::string pair = argv[++i];
            fixed.emplace_back(pair.substr(0, pair.find('=')), std::strtof(pair.substr(pair.find('=') + 1).c_str(), nullptr));
        }
        else if (a.starts_with("--")) kind = "?";
        else (kind.empty() ? kind : path) = a;
    }
    if ((kind != "programs" && kind != "pianos" && kind != "samples") || path.empty() || path == from || slice < 0 || slice >= slices) {
        std::printf("nordvst_program_sweep programs|pianos|samples OUT.tsv [--slice I/N] [--only TEXT] [--done FILE.tsv] [--brief] [--set ID=VALUE] [--plant WHAT]\n");
        return 2;
    }
    const TempFolder temp("nordvst_program_sweep");   // no patch of the user's in the list
    std::filesystem::create_directories(temp.path);
    juce::ScopedJuceInitialiser_GUI gui;
    std::vector<juce::File> files;
    if (kind == "programs") {
        for (const auto& source : NordVstProcessor::scanPatches(juce::File(temp.path.wstring().c_str())))
            for (const auto& bank : source.of(nordvst::ns4::PatchKind::program))
                for (const auto& file : bank)
                    if (!file.empty()) files.emplace_back(file.wstring().c_str());
    } else {
        for (const auto& f : kind == "pianos" ? NordVstProcessor::availablePianos() : NordVstProcessor::availableSamples()) files.push_back(f);
    }
    std::FILE* out = std::fopen(path.c_str(), "wb");
    if (files.empty() || out == nullptr) {
        std::printf("no %s in the content folder, or %s cannot be written\n", kind.c_str(), path.c_str());
        return 2;
    }
    NordVstProcessor processor;
    processor.setPatchFolder(juce::File(temp.path.wstring().c_str()));
    processor.setRateAndBufferSizeDetails(kRate, kBlock);
    processor.setNonRealtime(true);
    processor.prepareToPlay(kRate, kBlock);
    for (const auto& [id, value] : fixed)
        if (processor.state().getParameter(id) == nullptr) {
            std::printf("no parameter %s\n", id.c_str());
            return 2;
        }
    Sweep sweep(processor, out, plant, fixed, brief);
    if (kind != "programs") {
        for (const char* layer : kLayerIds) sweep.set(juce::String(layer) + ".on", 0.0f);
        sweep.set(kind == "pianos" ? "piano.a.on" : "synth.a.on", 1.0f);
        sweep.set("synth.a.ampenv.vel", 2.0f);
    }
    std::erase_if(files, [&](const juce::File& f) { return already.count(nameOf(kind, f)) > 0; });
    int done = 0;
    for (std::size_t i = std::size_t(slice); i < files.size(); i += std::size_t(slices)) {
        if (!only.empty() && !files[i].getFileName().contains(only)) continue;
        sweep.play(kind, files[i]);
        std::printf("%d of %zu: %s\n", ++done, (files.size() + std::size_t(slices) - 1 - std::size_t(slice)) / std::size_t(slices),
                    files[i].getFileName().toRawUTF8());
        std::fflush(stdout);
    }
    std::fclose(out);
    return done > 0 ? 0 : 2;
}
