// Plays the plugin for a long time as a host does (v1's criteria 6, 7 and 8): a tool, not a test.
//
//   nordvst_host_soak [--seed N] [--minutes 30] [--chapter 3] [--lockstep | --pace]
//                     [--past-voices] [--skip bypass,editor,open,automation,transport,transpose,recall] [--plant WHAT]
//
// NordVstProcessor at 48 kHz in blocks of 128, the audio on a thread of its own and the loads, the
// editor and the project's saves on the message thread. The seed gives every note, pedal, automation
// lane, TRANSPOSE, tempo, transport jump, bypass, load and editor opening, each at its block. At the end of each
// chapter every key and pedal goes up and the plugin must fall silent with no voice left; then the
// state goes into a fresh instance, which must hold the same parameters and sounds and play the same
// phrase as the instance it came from.
//
// It stops, exit 1, with the seed, the block and the last actions, on: a sample that is not finite, a
// voice left or a sound that never ends, a note let go while its key is down, a project that comes back
// different, a crash, or no block for two minutes. Every action and note is also written as it happens,
// to a file in the temp folder that a failure keeps and names.
//
// - By default the audio runs as fast as it can, at most a second ahead of the message thread's next
//   action. Each chapter's events fall on the same blocks from its start at every run, but a load ends
//   when it ends: a replay plays the same events, not the same samples.
// - --lockstep holds the audio while the message thread acts, a load's whole length included: the
//   same seed gives the same samples, as the printed hash shows. No load overtakes another there.
// - --pace plays in real time at the highest priority, the only mode whose late voices, missed
//   deadlines and worst own time mean anything: the other two declare an offline render, where the
//   piano's voices wait for the disk, spinning.
//
// Automation and bypass reach the processor as JUCE's VST3 wrapper gives them (juce_audio_plugin_
// client_VST3.cpp): a parameter's last point of the block, on the audio thread; and, the plugin
// returning no bypass parameter of its own, processBlockBypassed for the host's bypass.
//
// --past-voices notes a voice that does not end and plays on, to reach what lies past a known one; the
// run still ends on FAILED, exit 1.
//
// --skip leaves a kind of event out and the others where they were. The plugin reads no host tempo yet.
//
// --plant puts a fault in by hand, which must stop the run: `nan` (a sample of the output), `lost` (a
// key the host never pressed, in the middle of a chapter), `note` (a note no key asked for),
// `early.piano` and `early.synth` (a note let go under its key), `piano.a`, `piano.b` and `synth.a` (a key never
// released at its end, on that layer), `voice` (one that never ends), `echo` (a sound every 1.4 s),
// `parameter` and `sound` (the fresh instance's, before and after the parameters are compared), `crash`
// (the message thread), `throw` (the audio thread), `hang` (the message thread).

#include "../source/plugin/PluginEditor.h"
#include "../source/plugin/PluginProcessor.h"
#include "../tests/temp_folder.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <bitset>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <csignal>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <set>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

#define NOMINMAX
#include <windows.h>
#include <intrin.h>

namespace {

// --- What the processor keeps to itself -------------------------------------------------------
// Read only, on the audio thread between two blocks. An explicit instantiation may name a private
// member, so nothing in the plugin has to change.
template <class Tag, typename Tag::Type M>
struct Expose {
    friend typename Tag::Type member(Tag) { return M; }
};
using Section = nordvst::synth::AnalogSection;
using Player = nordvst::nsmp::Player;
using KeyNotes = nordvst::synth::KeyNotes;
#define EXPOSE(Name, Of, ...)                  \
    struct Name {                              \
        using Type = __VA_ARGS__;              \
        friend Type member(Name);              \
    };                                         \
    template struct Expose<Name, &Of>
EXPOSE(Synth, NordVstProcessor::synth_, nordvst::synth::SynthLayers NordVstProcessor::*);
EXPOSE(Arps, NordVstProcessor::arp_, std::array<nordvst::synth::Arpeggiator, 3> NordVstProcessor::*);
EXPOSE(SynthKeys, NordVstProcessor::synthKeys_, std::array<KeyNotes, 3> NordVstProcessor::*);
EXPOSE(Sounds, KeyNotes::sounds_, std::array<bool, 128> KeyNotes::*);
EXPOSE(Swap, NordVstProcessor::swap_, std::mutex NordVstProcessor::*);
EXPOSE(PianoVoices, Player::voices_, std::array<nordvst::nsmp::VoiceState, nordvst::nsmp::kMaxVoices> Player::*);
EXPOSE(Keys, Section::keys_, nordvst::synth::KeyState Section::*);
EXPOSE(Active, Section::active, bool (Section::*)(int) const);
EXPOSE(Level, Section::level, int (Section::*)(int) const);
EXPOSE(Hold, Section::hold, nordvst::synth::VoicePool::Hold (Section::*)(int) const);
#undef EXPOSE
// A PIANO layer's type is private too, so its members one by one.
const Player& pianoPlayer(const NordVstProcessor&, std::size_t layer);
const KeyNotes& pianoKeys(const NordVstProcessor&, std::size_t layer);
const nordvst::npno::StreamedPiano* pianoStream(const NordVstProcessor&, std::size_t layer);
template <auto M>
struct ExposePianos {
    friend const Player& pianoPlayer(const NordVstProcessor& p, std::size_t l) { return (p.*M)[l].player; }
    friend const KeyNotes& pianoKeys(const NordVstProcessor& p, std::size_t l) { return (p.*M)[l].keys; }
    friend const nordvst::npno::StreamedPiano* pianoStream(const NordVstProcessor& p, std::size_t l) { return (p.*M)[l].piano.get(); }
};
template struct ExposePianos<&NordVstProcessor::pianos_>;
// and a SYNTH section's slots
int synthNote(const Section&, int voice);
template <auto M>
struct ExposeSlots {
    friend int synthNote(const Section& s, int i) { return (s.*M)[std::size_t(i)].note; }
};
template struct ExposeSlots<&Section::voices_>;

constexpr int kBlock = 128;
constexpr double kRate = 48000.0;
constexpr float kSilence = 1.0e-5f;   // -100 dBFS
constexpr int kSynthLayers = nordvst::synth::SynthLayers::kLayers;
constexpr std::size_t kPianoLayers = std::size(nordvst::panel::kPianoLayers);
constexpr std::array<const char*, 5> kLayers{"piano.a", "piano.b", "synth.a", "synth.b", "synth.c"};
// PIANO ON or SYNTH ON, which a layer needs besides its own.
juce::String sectionOf(const juce::String& layer) {
    return layer.startsWith("piano") ? nordvst::panel::kPianoSectionParameter : nordvst::panel::kSynthSectionParameter;
}

std::int64_t blocksOf(double seconds) { return std::int64_t(seconds * kRate / kBlock); }
double dB(double x) { return 20.0 * std::log10(std::max(x, 1.0e-9)); }

struct Options {
    std::uint64_t seed = std::random_device{}();
    double minutes = 30.0, chapter = 3.0;
    bool lockstep = false, pace = false, pastVoices = false;
    std::string plant;
    std::set<std::string> skip;
    std::string replay() const {
        char text[120];
        std::snprintf(text, sizeof text, "--seed %llu --minutes %g --chapter %g", (unsigned long long)seed, minutes, chapter);
        std::string s = text + std::string(lockstep ? " --lockstep" : pace ? " --pace" : "");
        if (pastVoices) s += " --past-voices";
        for (const auto& k : skip) s += (k == *skip.begin() ? " --skip " : ",") + k;
        return plant.empty() ? s : s + " --plant " + plant;
    }
    bool runs(const char* what) const { return skip.count(what) == 0; }
};

// A chapter's draws for one kind of event, its own stream: skipping another kind moves none of them,
// and a chapter plays the same whatever the one before it did.
enum class Draws : unsigned { order, music, transport, bypass, automation, open, editor, save, recall, transpose };
struct Random {
    std::mt19937_64 engine;
    Random(std::uint64_t seed, int chapter, Draws what) {
        std::seed_seq words{unsigned(seed), unsigned(seed >> 32), unsigned(chapter), unsigned(what)};
        engine.seed(words);
    }
    double unit() { return double(engine() >> 11) * 0x1p-53; }
    double between(double a, double b) { return a + (b - a) * unit(); }
    int below(int n) { return int(engine() % std::uint64_t(n)); }
    bool chance(double p) { return unit() < p; }
    template <class C>
    const auto& of(const C& c) { return c[std::size_t(below(int(c.size())))]; }
};

// The run's words: printed, written to the actions' file as they come, the last ones kept for a failure.
class Journal {
public:
    explicit Journal(const std::filesystem::path& file) : file_(file) {}
    void action(std::int64_t block, const std::string& what) {
        const std::lock_guard<std::mutex> lock(mutex_);
        last_.push_back(std::to_string(block) + "  " + what);
        if (last_.size() > 40) last_.pop_front();
        write(last_.back());
    }
    // A block's keys and controllers: in the file alone.
    void midi(std::int64_t block, const juce::MidiBuffer& events) {
        if (events.isEmpty()) return;
        std::string line = std::to_string(block) + " ";
        for (const auto e : events) line += " " + std::to_string(e.samplePosition) + ":" + e.getMessage().getDescription().toStdString();
        const std::lock_guard<std::mutex> lock(mutex_);
        write(line);
    }
    // Without the lock when a crash may hold it.
    void printLast(bool crashed) {
        std::unique_lock<std::mutex> lock(mutex_, std::defer_lock);
        if (!crashed) lock.lock();
        std::printf("  the last actions, by block:\n");
        for (const auto& l : last_) std::printf("    %s\n", l.c_str());
        std::fflush(stdout);
    }

private:
    void write(const std::string& line) { file_ << line << std::endl; }   // flushed: a crash comes unannounced

    std::mutex mutex_;
    std::deque<std::string> last_;
    std::ofstream file_;
};

// What the two threads share.
struct Run {
    const Options options;
    const std::filesystem::path folder;
    Journal journal;
    NordVstProcessor* processor = nullptr;
    std::atomic<std::int64_t> block{0};       // the one the audio thread renders, or will
    std::atomic<std::int64_t> permitted{0};   // and the first it must wait before
    std::atomic<std::int64_t> chapterStart{0};
    std::atomic<int> chapter{0};
    std::atomic<std::uint64_t> pulse{0};      // the message thread's, for the watchdog
    std::atomic<bool> failed{false};
    int noted = 0;                            // voices that did not end, under --past-voices

    Run(Options o, std::filesystem::path f) : options(std::move(o)), folder(f), journal(f / "actions.log") {}

    // The first failure alone: a second would be the first one's doing.
    void fail(const std::string& what) {
        if (failed.exchange(true)) return;
        report(what, false);
    }
    void report(const std::string& what, bool crashed) {
        const auto at = block.load();
        std::printf("\nSTOPPED: %s\n  block %lld (%.1f s), chapter %d's %lld, of %s\n", what.c_str(), (long long)at,
                    double(at) * kBlock / kRate, chapter + 1, (long long)(at - chapterStart), options.replay().c_str());
        journal.printLast(crashed);
        const auto kept = std::filesystem::path(folder) += ".log";
        std::error_code error;
        std::filesystem::copy_file(folder / "actions.log", kept, error);
        std::printf("  every action and note: %s\n", (error ? folder / "actions.log" : kept).string().c_str());
        std::fflush(stdout);
    }
    std::mutex openedMutex;
    std::string opened = "a fresh instance";
};

Run* running = nullptr;
DWORD messageThread = 0;

LONG WINAPI onCrash(EXCEPTION_POINTERS* e) {
    char what[64];
    std::snprintf(what, sizeof what, "crash, exception %08lX at %p", e->ExceptionRecord->ExceptionCode,
                  e->ExceptionRecord->ExceptionAddress);
    if (running != nullptr) running->report(what, true);
    std::printf("  %s\n%s\n", GetCurrentThreadId() == messageThread ? "on the message thread" : "on another thread",
                juce::SystemStats::getStackBacktrace().toRawUTF8());
    std::fflush(stdout);
    std::_Exit(1);
}

// An exception nothing catches on a thread ends in abort, which the filter above never sees.
void onAbort(int) {
    if (running != nullptr) running->report("abort (an uncaught exception, or a terminate)", true);
    std::printf("  %s\n", juce::SystemStats::getStackBacktrace().toRawUTF8());
    std::fflush(stdout);
    std::_Exit(1);
}

// --- The host's audio thread ------------------------------------------------------------------

struct Transport : juce::AudioPlayHead {
    double bpm = 120.0, beat = 0.0;
    std::int64_t sample = 0;
    bool playing = true;
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo p;
        p.setBpm(bpm);
        p.setTimeSignature(TimeSignature{4, 4});
        p.setTimeInSamples(sample);
        p.setTimeInSeconds(double(sample) / kRate);
        p.setPpqPosition(beat);
        p.setPpqPositionOfLastBarStart(std::floor(beat / 4.0) * 4.0);
        p.setIsPlaying(playing);
        return p;
    }
    void advance() {
        if (!playing) return;
        sample += kBlock;
        beat += kBlock / kRate * bpm / 60.0;
    }
};

struct Voices {
    std::array<int, kPianoLayers> piano{};
    std::array<int, std::size_t(kSynthLayers)> synth{};
    int all() const {
        int n = 0;
        for (int v : piano) n += v;
        for (int v : synth) n += v;
        return n;
    }
    static Voices of(const NordVstProcessor& p) {
        Voices v;
        for (std::size_t l = 0; l < kPianoLayers; ++l) v.piano[l] = int(pianoPlayer(p, l).activeVoices());
        for (int l = 0; l < kSynthLayers; ++l) v.synth[std::size_t(l)] = (p.*member(Synth{}))[l].activeVoices();
        return v;
    }
    std::string text() const {
        std::string s = "PIANO A " + std::to_string(piano[0]) + ", B " + std::to_string(piano[1]);
        for (std::size_t l = 0; l < synth.size(); ++l) s += std::string(", SYNTH ") + char('A' + l) + " " + std::to_string(synth[l]);
        return s;
    }
    // What holds the sound: each voice, or only those not released, with a SYNTH one's amp envelope's
    // byte; and the keys a SYNTH layer or its arpeggiator takes for down, which may sound nothing now.
    static std::string held(const NordVstProcessor& p, bool only) {
        std::string s;
        for (int l = 0; l < kSynthLayers; ++l)
            for (int k = 0; k < 128; ++k) {
                if (((p.*member(Synth{}))[l].*member(Keys{})).down(k)) s += std::string("; ") + char('A' + l) + " key " + std::to_string(k) + " down";
                if ((p.*member(Arps{}))[std::size_t(l)].pool().down(k))
                    s += std::string("; ") + char('A' + l) + " arpeggiator key " + std::to_string(k) + " down";
            }
        for (std::size_t l = 0; l < kPianoLayers; ++l)
            for (const auto& v : pianoPlayer(p, l).*member(PianoVoices{}))
                if (v.active && !(only && (v.releasing || v.note < 0)))   // a key-off stroke is no key's
{
                        s += std::string("; PIANO ") + char('A' + l) + " note " + std::to_string(v.note) + (v.releasing || v.note < 0 ? " released" : " held");
                    if (v.damper) {
                        const double perSecond = nordvst::fx::sharc::kFirmwareRateHz / 2.0 * dB(double(v.damper->held) * v.damper->rate);
                        s += " at " + std::to_string(dB(v.damper->fallen)) + " dB, " + std::to_string(perSecond) + " dB a second";
                    }
                }
        for (int l = 0; l < kSynthLayers; ++l) {
            const Section& section = (p.*member(Synth{}))[l];
            for (int i = 0; i < 2 * nordvst::synth::VoicePool::kSlots; ++i) {
                if (!(section.*member(Active{}))(i)) continue;
                if (only && (section.*member(Hold{}))(i) == nordvst::synth::VoicePool::Hold::released) continue;
                static constexpr const char* kHolds[] = {"released", "held by the pedal", "held by a key"};
                s += std::string("; ") + char('A' + l) + " voice " + std::to_string(i) + " "
                     + kHolds[int((section.*member(Hold{}))(i))] + " at " + std::to_string((section.*member(Level{}))(i));
            }
        }
        return s;
    }
    // A key the plugin takes for down and the host let go of; or a note that sounds with no key of its own,
    // KB HOLD's and the pedal's aside. Empty for none. The keys are the host's, the notes what TRANSPOSE and
    // OCTAVE made of them at the key-down (KeyNotes): of two keys on one note, the first up ends it.
    static std::string stray(const NordVstProcessor& p, const std::array<bool, 128>& down, bool hold) {
        const auto keys = [&](const KeyNotes& notes, auto held) -> std::string {
            std::array<bool, 128> owned{};
            for (int k = 0; k < 128; ++k) {
                const int note = notes.at(k);
                if (note < 0) continue;
                if (!down[std::size_t(k)]) return "key " + std::to_string(k) + " on note " + std::to_string(note);
                owned[std::size_t(note)] = true;
            }
            const auto& sounds = notes.*member(Sounds{});
            for (int n = 0; n < 128; ++n)
                if ((sounds[std::size_t(n)] && !owned[std::size_t(n)]) || (!sounds[std::size_t(n)] && held(n)))
                    return "note " + std::to_string(n);
            return {};
        };
        for (std::size_t l = 0; l < kPianoLayers; ++l) {
            const auto& voices = pianoPlayer(p, l).*member(PianoVoices{});
            const auto s = keys(pianoKeys(p, l), [&](int n) {
                return std::any_of(voices.begin(), voices.end(), [n](const auto& v) { return v.active && !v.releasing && !v.sustained && v.note == n; });
            });
            if (!s.empty()) return std::string("PIANO ") + char('A' + l) + "'s " + s;
        }
        for (int l = 0; l < kSynthLayers; ++l) {
            const auto s = keys((p.*member(SynthKeys{}))[std::size_t(l)], [&](int n) {
                return !hold && (((p.*member(Synth{}))[l].*member(Keys{})).down(n) || (p.*member(Arps{}))[std::size_t(l)].pool().down(n));
            });
            if (!s.empty()) return std::string("SYNTH ") + char('A' + l) + "'s " + s;
        }
        return {};
    }
};

// A voice let go while its key is still down, by none of the rules that may: the key-up of the first of two
// keys on its note, its layer's arpeggiator, MONO and LEGATO, a change of `rules`, and KB HOLD's chord let go by
// a new one that has the note. A stolen voice has lost its note, so it is not taken for one.
class EarlyEnds {
public:
    explicit EarlyEnds(NordVstProcessor& p) : p_(p) {
        for (std::size_t l = 0; l < kLayers.size(); ++l) {
            const bool synth = l >= kPianoLayers;
            for (const char* name : synth ? std::vector{".on", ".voice", ".arp.run", ".mode"} : std::vector{".on"})
                layers_[l].rules.push_back(p.state().getRawParameterValue(juce::String(kLayers[l]) + name));
            layers_[l].rules.push_back(p.state().getRawParameterValue(sectionOf(kLayers[l])));
            layers_[l].held.assign(synth ? 2 * nordvst::synth::VoicePool::kSlots : nordvst::nsmp::kMaxVoices, -1);
        }
    }

    // The block's events, before it: the key-ups and the keys struck. Those of a dropped block play in the next one.
    void before(const juce::MidiBuffer& events) {
        for (const auto e : events) {
            const auto m = e.getMessage();
            if (m.isNoteOn()) struck_.set(std::size_t(m.getNoteNumber()));
            if (!m.isNoteOff()) continue;
            for (std::size_t l = 0; l < kLayers.size(); ++l)
                if (const int note = keys(l).at(m.getNoteNumber()); note >= 0) layers_[l].lifted.set(std::size_t(note));
        }
    }

    // After the block: the first such voice, or nothing.
    std::string after(bool dropped) {
        std::string found;
        for (std::size_t l = 0; l < kLayers.size(); ++l) {
            Layer& layer = layers_[l];
            std::vector<float> now;
            for (const auto* r : layer.rules) now.push_back(r->load());
            const bool synth = l >= kPianoLayers;
            layer.steady = now == layer.was ? layer.steady + !dropped : 0;
            layer.was = now;
            // one written while a block renders, as a load does, acts in the next that plays
            const bool judged = layer.steady >= 2 && !(synth && (now[1] > 0.5f || now[2] > 0.5f));   // POLY, RUN off
            for (int k = 0; struck_.any() && k < 128; ++k)
                if (const int note = keys(l).at(k); struck_[std::size_t(k)] && note >= 0) layer.lifted.set(std::size_t(note));
            const auto& sounds = keys(l).*member(Sounds{});
            for (std::size_t i = 0; i < layer.held.size(); ++i) {
                const auto [note, held] = voice(l, i);
                const int had = layer.held[i];
                if (judged && had >= 0 && note == had && !held && sounds[std::size_t(note)] && !layer.lifted[std::size_t(note)] && found.empty())
                    found = std::string(synth ? "SYNTH " : "PIANO ") + char('A' + (synth ? l - kPianoLayers : l)) + "'s note " + std::to_string(note);
                layer.held[i] = held ? note : -1;
            }
            if (!dropped) layer.lifted.reset();
        }
        if (!dropped) struck_.reset();
        return found;
    }

private:
    struct Layer {
        std::vector<std::atomic<float>*> rules;   // ON, a SYNTH layer's VOICE, RUN and MODE, the section's ON
        std::vector<float> was;                   // their values a block before, none at first
        int steady = 0;                           // the blocks played since they last changed
        std::vector<int> held;                    // the note a key holds each voice by, or -1
        std::bitset<128> lifted;
    };

    const KeyNotes& keys(std::size_t l) const {
        return l < kPianoLayers ? pianoKeys(p_, l) : (p_.*member(SynthKeys{}))[l - kPianoLayers];
    }
    // Voice `i`'s note, -1 for none, and whether a key holds it.
    std::pair<int, bool> voice(std::size_t l, std::size_t i) const {
        if (l < kPianoLayers) {
            const auto& v = (pianoPlayer(p_, l).*member(PianoVoices{}))[i];
            return {v.active ? v.note : -1, v.active && v.note >= 0 && !v.releasing && !v.sustained};
        }
        const Section& section = (p_.*member(Synth{}))[int(l - kPianoLayers)];
        if (!(section.*member(Active{}))(int(i))) return {-1, false};
        return {synthNote(section, int(i)), (section.*member(Hold{}))(int(i)) == nordvst::synth::VoicePool::Hold::key};
    }

    NordVstProcessor& p_;
    std::bitset<128> struck_;   // the keys of the block's note-ons
    std::array<Layer, kLayers.size()> layers_;
};

class AudioThread {
public:
    struct Peak {
        float value = 0.0f;
        std::int64_t block = 0;
        int keys = 0;
        Voices voices;
    };

    explicit AudioThread(Run& run) : run_(run), early_(*run.processor) {
        for (auto* p : run.processor->getParameters()) parameters_.push_back(p);
        std::shuffle(parameters_.begin(), parameters_.end(), Random(run.options.seed, 0, Draws::order).engine);
        kbHold_ = run.processor->state().getRawParameterValue(nordvst::panel::kKbHoldParameter);
        const auto c0 = __rdtsc();
        const auto t0 = std::chrono::steady_clock::now();
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        cyclesPerUs_ = double(__rdtsc() - c0)
                       / std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
    }

    // Plays up to block `end`, then lets every key go and waits for silence.
    void chapter(std::int64_t end) {
        if (run_.options.pace) SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
        due_ = std::chrono::steady_clock::now();
        run_.processor->setPlayHead(&transport_);
        const auto draws = [&](Draws what) { return Random(run_.options.seed, run_.chapter, what); };
        random_ = draws(Draws::music), transportDraws_ = draws(Draws::transport);
        bypassDraws_ = draws(Draws::bypass), laneDraws_ = draws(Draws::automation);
        transposeDraws_ = draws(Draws::transpose);
        transport_ = Transport();
        nextChord_ = run_.block * kBlock;
        bypassEnd_ = 0;
        while (run_.block < end && !run_.failed) {
            waitForPermission();   // before this block's events: the message thread may be writing what they read
            music();
            if (run_.options.runs("automation")) automate();
            const auto planted = [&](const char* what) { return run_.block == end - 100 && run_.options.plant == what; };
            if (planted("throw")) throw std::runtime_error("planted");
            if (planted("lost")) plantKey("synth.a", 8);   // and the host knows nothing of it
            if (planted("note")) {
                active_.clear();
                write(*run_.processor->state().getParameter(nordvst::panel::kKbHoldParameter), 0.0f);
                (run_.processor->*member(Synth{}))[0].noteOn(8, 100);
            }
            if (run_.options.plant.starts_with("early.")) plantEarly(end);
            render(planted("nan"));
        }
        if (!run_.failed) settle();
        run_.processor->setPlayHead(nullptr);
    }

    void print() const {
        const auto line = [](const char* what, std::vector<float> us) {
            if (us.empty()) return;
            std::sort(us.begin(), us.end());
            const auto at = [&](double q) { return us[std::min(us.size() - 1, std::size_t(q * double(us.size())))]; };
            std::printf("  %-34s median %6.0f us, 99th centile %6.0f, worst %6.0f, of %.0f\n", what, at(0.5), at(0.99),
                        us.back(), kBlock / kRate * 1.0e6);
        };
        std::printf("\n%zu blocks\n", own_.size());
        line("the audio thread's own time", own_);
        line("on the clock", clock_);
        std::printf("  worst of its own at block %lld; %lld blocks past their time on the clock\n", (long long)worstAt_,
                    (long long)overruns_);
        std::printf("  blocks dropped under a load %u, late piano voices %zu%s\n", run_.processor->blocksDropped(), late_,
                    run_.options.pace ? "" : " (offline: they wait for the disk)");
        std::printf("  parameters automated %zu of %zu, %d lanes; most voices at once %d\n",
                    std::min(parameters_.size(), std::size_t(lanes_)), parameters_.size(), lanes_, mostVoices_);
        std::vector<std::pair<std::string, Peak>> peaks(peaks_.begin(), peaks_.end());
        std::sort(peaks.begin(), peaks.end(), [](const auto& a, const auto& b) { return a.second.value > b.second.value; });
        std::printf("  output's peak, the five loudest cases:\n");
        for (std::size_t i = 0; i < std::min<std::size_t>(5, peaks.size()); ++i) {
            const auto& [name, p] = peaks[i];
            std::printf("    %+6.1f dBFS  block %lld, %d keys, %s: %s\n", dB(p.value), (long long)p.block, p.keys,
                        p.voices.text().c_str(), name.c_str());
        }
        std::printf("  hash of the output %016llx\n", (unsigned long long)hash_);
    }

private:
    struct Lane {
        juce::AudioProcessorParameter* parameter;
        float from, to;
        std::int64_t start, length;
    };

    void act(const std::string& what) { run_.journal.action(run_.block, what); }

    // As the wrapper's setValueAndNotifyIfChanged.
    static void write(juce::AudioProcessorParameter& p, float value) {
        if (p.getValue() == value) return;
        p.setValue(value);
        p.sendValueChangedMessageToListeners(value);
    }

    // Chords on the beat, sometimes a bass or a run of notes, under a pedal that comes and goes; the
    // wheel, the pressure and the pedal of the Morphs; tempo changes, stops and jumps.
    void music() {
        const std::int64_t now = run_.block * kBlock;
        if (run_.options.runs("transport") && transportDraws_.chance(1.0 / double(blocksOf(12.0)))) transportMoves(now);
        if (run_.options.runs("bypass") && !bypassed_ && bypassDraws_.chance(1.0 / double(blocksOf(40.0)))) {
            bypassed_ = true;
            bypassEnd_ = run_.block + blocksOf(bypassDraws_.between(0.2, 4.0));
            act("host bypass on");
        }
        if (bypassed_ && run_.block >= bypassEnd_) {
            bypassed_ = false;
            act("host bypass off");
        }
        // TRANSPOSE moved or switched under the keys, as its page does
        if (run_.options.runs("transpose") && transposeDraws_.chance(1.0 / double(blocksOf(2.0)))) {
            auto &on = *run_.processor->state().getParameter("transp.on"), &value = *run_.processor->state().getParameter("transp.value");
            write(on, transposeDraws_.chance(0.75) ? 1.0f : 0.0f);
            write(value, float(transposeDraws_.unit()));
            act("TRANSPOSE " + (on.getValue() > 0.5f ? value.getCurrentValueAsText().toStdString() : std::string("off")));
        }
        if (transport_.playing)
            while (nextChord_ < now + kBlock) {
                chord(std::max(now, nextChord_));
                static constexpr std::array<double, 6> kBeats{0.5, 1.0, 1.0, 2.0, 2.0, 4.0};
                nextChord_ = std::max(now, nextChord_) + std::int64_t(random_.of(kBeats) * 60.0 / transport_.bpm * kRate);
            }
        if (random_.chance(1.0 / double(blocksOf(3.0)))) {
            pedal_ = !pedal_;
            midi_.addEvent(juce::MidiMessage::controllerEvent(1, 64, pedal_ ? 127 : 0), random_.below(kBlock));
            act(pedal_ ? "pedal down" : "pedal up");
        }
        if (random_.chance(0.02)) {
            const int at = random_.below(kBlock), value = random_.below(128);
            const int which = random_.below(3);
            midi_.addEvent(which == 0   ? juce::MidiMessage::controllerEvent(1, 1, value)
                           : which == 1 ? juce::MidiMessage::channelPressureChange(1, value)
                                        : juce::MidiMessage::controllerEvent(1, 11, value), at);
        }
        while (!pending_.empty() && pending_.begin()->first < now + kBlock) {
            const auto& [at, message] = *pending_.begin();
            midi_.addEvent(message, int(std::clamp<std::int64_t>(at - now, 0, kBlock - 1)));
            keyDown_[std::size_t(message.getNoteNumber())] = message.isNoteOn();
            pending_.erase(pending_.begin());
        }
    }

    void chord(std::int64_t at) {
        static const std::vector<std::vector<int>> kShapes{{0, 4, 7}, {0, 3, 7}, {0, 4, 7, 11}, {0, 3, 7, 10}, {0, 5, 7, 14},
                                                           {-12, 0, 4, 7, 12, 16}, {0}, {-24, -12}, {0, 2, 4, 5, 7, 9, 11, 12, 14, 16}};
        const auto& shape = random_.of(kShapes);
        const int root = 36 + random_.below(48), velocity = 20 + random_.below(108);
        const double length = random_.between(0.05, 1.5) * 60.0 / transport_.bpm * (random_.chance(0.1) ? 8.0 : 1.0);
        const bool run = random_.chance(0.15);
        double strum = 0.0;
        for (int step : shape) {
            const int key = root + step;
            if (key < 0 || key > 127) continue;
            const auto on = at + std::int64_t(strum * kRate), off = on + std::max<std::int64_t>(1, std::int64_t(length * kRate));
            strum += run ? 0.1 : random_.between(0.0, 0.008);
            if (on <= busyUntil_[std::size_t(key)]) continue;   // the key is down, or will be
            busyUntil_[std::size_t(key)] = off;
            pending_.emplace(on, juce::MidiMessage::noteOn(1, key, std::uint8_t(velocity)));
            pending_.emplace(off, juce::MidiMessage::noteOff(1, key));
        }
    }

    // A host that stops or jumps lets its notes go first.
    void transportMoves(std::int64_t now) {
        const int which = transportDraws_.below(3);
        if (which == 0 && transport_.playing) {
            transport_.bpm = transportDraws_.between(50.0, 190.0);
            act("tempo " + std::to_string(transport_.bpm));
            return;
        }
        keysUp();
        if (which == 1) transport_.playing = !transport_.playing;
        else transport_.playing = true;
        if (which == 2) {
            transport_.beat = 4.0 * transportDraws_.below(400);
            transport_.sample = std::int64_t(transport_.beat * 60.0 / transport_.bpm * kRate);
        }
        nextChord_ = now;
        act(which == 2 ? "transport to beat " + std::to_string(transport_.beat) : transport_.playing ? "transport on" : "transport stopped");
    }

    // A key down on `layer` that no key-up follows: the layer and its section on, its zone the whole
    // keyboard, no KB HOLD, TRANSPOSE at its highest, and no automation to undo them.
    void plantKey(const juce::String& layer, int key) {
        active_.clear();
        write(*run_.processor->state().getParameter(nordvst::panel::kKbHoldParameter), 0.0f);
        auto& zone = *run_.processor->state().getParameter(layer + ".zone");
        write(zone, zone.getDefaultValue());
        for (const auto& id : {juce::String("transp.on"), juce::String("transp.value"), layer + ".on", sectionOf(layer)})
            write(*run_.processor->state().getParameter(id), 1.0f);
        midi_.addEvent(juce::MidiMessage::noteOn(1, key, 0.8f), 0);
    }

    // A key the host holds, and 50 blocks later its note let go inside the layer.
    void plantEarly(std::int64_t end) {
        NordVstProcessor& p = *run_.processor;
        const bool piano = run_.options.plant == "early.piano";
        const int key = piano ? 60 : 8;
        if (run_.block == end - 100) {
            for (const char* id : {"synth.a.arp.run", "synth.a.voice"}) write(*p.state().getParameter(id), 0.0f);
            plantKey(piano ? "piano.a" : "synth.a", key);
            keyDown_[key] = true;
        } else if (run_.block == end - 50) {
            if (piano) const_cast<Player&>(pianoPlayer(p, 0)).noteOff(pianoKeys(p, 0).at(key));
            else (p.*member(Synth{}))[0].noteOff((p.*member(SynthKeys{}))[0].at(key));
        }
    }

    void keysUp() {
        pending_.clear();
        busyUntil_.fill(-1);
        for (std::size_t k = 0; k < keyDown_.size(); ++k)
            if (std::exchange(keyDown_[k], false)) midi_.addEvent(juce::MidiMessage::noteOff(1, int(k)), 0);
    }

    // Lanes of a parameter at a time, each from where it stands to a value and back, every parameter in
    // turn. A list or a switch steps, a knob ramps.
    void automate() {
        // every parameter about two and a half times over the run
        if (laneDraws_.chance(double(parameters_.size()) * 2.5 / double(blocksOf(run_.options.minutes * 60.0)))) {
            auto* p = parameters_[std::size_t(lanes_) % parameters_.size()];
            ++lanes_;
            if (std::none_of(active_.begin(), active_.end(), [&](const Lane& l) { return l.parameter == p; })) {
                active_.push_back({p, p->getValue(), float(laneDraws_.unit()), run_.block, blocksOf(laneDraws_.between(0.1, 6.0))});
                act("automation of " + p->getName(64).toStdString() + " " + std::to_string(p->getValue()) + " to "
                    + std::to_string(active_.back().to) + " and back in " + std::to_string(active_.back().length) + " blocks");
            }
        }
        for (const Lane& l : active_) {
            const double t = double(run_.block - l.start) / double(l.length);
            const double shape = l.parameter->isDiscrete() || l.parameter->isBoolean() ? 1.0 : 1.0 - std::fabs(2.0 * t - 1.0);
            write(*l.parameter, t >= 1.0 ? l.from : float(l.from + (l.to - l.from) * shape));
        }
        std::erase_if(active_, [&](const Lane& l) { return run_.block - l.start >= l.length; });
    }

    // Every key and pedal up, as a host that stops: no voice may stay, and the sound must end.
    void settle() {
        act("the chapter's end: every key and pedal up");
        for (const Lane& l : active_) write(*l.parameter, l.from);
        active_.clear();
        bypassed_ = false;
        // KB HOLD keeps its keys by design
        write(*run_.processor->state().getParameter(nordvst::panel::kKbHoldParameter), 0.0f);
        const bool stuck = std::find(kLayers.begin(), kLayers.end(), run_.options.plant) != kLayers.end();
        if (stuck) {
            for (const char* layer : kLayers)
                write(*run_.processor->state().getParameter(juce::String(layer) + ".on"), 0.0f);   // that one alone
            plantKey(run_.options.plant, 60);
        }
        keysUp();
        if (stuck) keyDown_[60] = true;   // left to this check
        pedal_ = false;
        for (int cc : {64, 1, 11}) midi_.addEvent(juce::MidiMessage::controllerEvent(1, cc, 0), 0);
        midi_.addEvent(juce::MidiMessage::channelPressureChange(1, 0), 0);
        const auto until = [&](double seconds, auto done) {
            for (const auto end = run_.block + blocksOf(seconds); run_.block < end && !run_.failed;) {
                waitForPermission();
                render(false);
                if (done()) return true;
            }
            return run_.failed.load();
        };
        const auto from = run_.block.load();
        const auto voices = [&] {
            auto v = Voices::of(*run_.processor);
            v.piano[0] += run_.options.plant == "voice";
            return v;
        };
        const auto left = [&](double seconds, const char* what) {
            run_.fail(std::string(what) + " " + std::to_string(int(seconds)) + " s after every key and pedal went up: "
                      + voices().text() + ", the block's peak " + std::to_string(dB(blockPeak_)) + " dBFS"
                      + Voices::held(*run_.processor, false));
        };
        if (!until(kLetsGo, [&] { return Voices::held(*run_.processor, true).empty(); })) return left(kLetsGo, "a key or a voice still held");
        if (!until(kVoicesEnd, [&] { return voices().all() == 0; })) {
            if (!run_.options.pastVoices) return left(kVoicesEnd, "voices left");
            ++run_.noted;
            const auto what = std::to_string(voices().all()) + " voices not ended at block " + std::to_string(run_.block) + ", its peak "
                              + std::to_string(dB(blockPeak_)) + " dBFS: " + voices().text();
            act(what);
            std::printf("  %s\n", what.c_str());
            return;   // the silence check means nothing under them
        }
        const auto ended = run_.block.load();
        int quiet = 0;
        const auto loud = [&] { return blockPeak_ >= kSilence || (run_.options.plant == "echo" && run_.block % blocksOf(1.4) == 0); };
        if (!until(kTailEnds, [&] { return (quiet = loud() ? 0 : quiet + 1) > blocksOf(kQuiet); }))
            return run_.fail("no silence " + std::to_string(int(kTailEnds)) + " s after the last voice: the block's peak "
                             + std::to_string(dB(blockPeak_)) + " dBFS");
        act("silent: the voices ended after " + std::to_string(double(ended - from) * kBlock / kRate) + " s, the tail "
            + std::to_string(double(run_.block - ended) * kBlock / kRate) + " s later");
    }

    void waitForPermission() {
        while (run_.block >= run_.permitted && !run_.failed) std::this_thread::yield();
    }

    void render(bool plantNan) {
        NordVstProcessor& p = *run_.processor;
        if (run_.options.pace) {
            due_ += std::chrono::nanoseconds(std::int64_t(kBlock / kRate * 1.0e9));
            std::this_thread::sleep_until(due_ - std::chrono::microseconds(500));
            while (std::chrono::steady_clock::now() < due_) _mm_pause();
            if (std::chrono::steady_clock::now() - due_ > std::chrono::milliseconds(50)) due_ = std::chrono::steady_clock::now();
        }
        run_.journal.midi(run_.block, midi_);
        early_.before(midi_);
        ULONG64 c0 = 0, c1 = 0;
        const auto t0 = std::chrono::steady_clock::now();
        QueryThreadCycleTime(GetCurrentThread(), &c0);
        {
            const juce::ScopedLock lock(p.getCallbackLock());
            p.setNonRealtime(!run_.options.pace);
            if (bypassed_) p.processBlockBypassed(buffer_, midi_);
            else p.processBlock(buffer_, midi_);
        }
        QueryThreadCycleTime(GetCurrentThread(), &c1);
        const double clock = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
        const double own = double(c1 - c0) / cyclesPerUs_;
        if (own_.empty() || own > worst_) worst_ = own, worstAt_ = run_.block;
        own_.push_back(float(own));
        clock_.push_back(float(clock));
        overruns_ += clock > kBlock / kRate * 1.0e6;
        midi_.clear();
        if (plantNan) buffer_.setSample(1, 77, std::nanf(""));
        check();
        transport_.advance();
        run_.block.fetch_add(1);
    }

    void check() {
        blockPeak_ = 0.0f;
        for (int c = 0; c < buffer_.getNumChannels(); ++c)
            for (int i = 0; i < kBlock; ++i) {
                const float x = buffer_.getSample(c, i);
                hash_ = (hash_ ^ std::bit_cast<std::uint32_t>(x)) * 1099511628211ull;
                if (!std::isfinite(x))
                    return run_.fail("a sample that is not finite, channel " + std::to_string(c) + ", frame " + std::to_string(i));
                blockPeak_ = std::max(blockPeak_, std::fabs(x));
            }
        const NordVstProcessor& p = *run_.processor;
        const auto voices = Voices::of(p);
        mostVoices_ = std::max(mostVoices_, voices.all());
        if (blockPeak_ > 0.25f) {
            const std::lock_guard<std::mutex> lock(run_.openedMutex);
            auto& peak = peaks_[run_.opened];
            if (blockPeak_ > peak.value)
                peak = {blockPeak_, run_.block, int(std::count(keyDown_.begin(), keyDown_.end(), true)), voices};
        }
        const auto stray = Voices::stray(p, keyDown_, *kbHold_ > 0.5f);
        if ((strayBlocks_ = stray.empty() ? 0 : strayBlocks_ + 1) > kStray)
            return run_.fail("still held " + std::to_string(kStray) + " blocks after the host let go: " + stray);
        const auto dropped = p.blocksDropped();
        const bool silent = std::exchange(dropped_, dropped) != dropped;
        if (silent) act("block dropped under a load");
        if (const auto early = early_.after(silent); !early.empty()) return run_.fail("let go with its key still down: " + early);
        // each loaded piano counts its own late voices, from 0
        if (std::unique_lock<std::mutex> lock(run_.processor->*member(Swap{}), std::try_to_lock); lock.owns_lock()) {
            for (std::size_t l = 0; l < kPianoLayers; ++l) {
                const auto* piano = pianoStream(p, l);
                const std::size_t count = piano != nullptr ? piano->lateVoices() : 0;
                std::size_t& seen = lateSeen_[piano];
                if (count > seen) {
                    late_ += count - seen;
                    act("late piano voices: " + std::to_string(count - seen));
                }
                seen = count;
            }
        }
    }

    // Seconds. RELEASE at 127 takes 111 s to fall to the level where a voice stops (adr_tables.h's
    // coefficient 0x3F7FFFB0 a pass, 21.7 k passes a second, kIdle 1e-5).
    static constexpr double kLetsGo = 2.0, kVoicesEnd = 120.0, kTailEnds = 60.0;
    static constexpr double kQuiet = 2.0;   // past DELAY's longest time, 1.416 s: the gap between two repeats is no end
    static constexpr int kStray = 40;       // blocks; a dropped block's key-up and a load's KB HOLD come a little late

    Run& run_;
    Random random_{0, 0, Draws::music}, transportDraws_ = random_, bypassDraws_ = random_, laneDraws_ = random_, transposeDraws_ = random_;
    Transport transport_;
    std::atomic<float>* kbHold_ = nullptr;
    EarlyEnds early_;
    int strayBlocks_ = 0;
    juce::AudioBuffer<float> buffer_{2, kBlock};
    juce::MidiBuffer midi_;
    std::multimap<std::int64_t, juce::MidiMessage> pending_;   // by sample
    std::array<std::int64_t, 128> busyUntil_ = [] { std::array<std::int64_t, 128> a; a.fill(-1); return a; }();
    std::array<bool, 128> keyDown_{};
    std::int64_t nextChord_ = 0, bypassEnd_ = 0;
    bool pedal_ = false, bypassed_ = false;
    std::vector<juce::AudioProcessorParameter*> parameters_;   // in the order they are automated
    std::vector<Lane> active_;
    int lanes_ = 0;

    std::chrono::steady_clock::time_point due_;
    double cyclesPerUs_ = 1.0, worst_ = 0.0;
    std::vector<float> own_, clock_;
    std::int64_t worstAt_ = 0, overruns_ = 0;
    float blockPeak_ = 0.0f;
    int mostVoices_ = 0;
    std::uint64_t hash_ = 1469598103934665603ull;
    std::map<std::string, Peak> peaks_;
    std::map<const void*, std::size_t> lateSeen_;
    std::size_t late_ = 0;
    std::uint32_t dropped_ = 0;
};

// --- The host's message thread ----------------------------------------------------------------

class MessageThread {
public:
    explicit MessageThread(Run& run) : run_(run) {
        for (const auto& source : NordVstProcessor::scanPatches(juce::File(run.folder.wstring().c_str())))
            for (std::size_t kind = 0; kind < source.grids.size(); ++kind)
                for (const auto& bank : source.grids[kind])
                    for (const auto& file : bank)
                        if (!file.empty()) patches_[kind].push_back(juce::File(file.wstring().c_str()));
        for (const auto& f : NordVstProcessor::availableSamples()) samples_.push_back(f);
        for (const auto& f : NordVstProcessor::availablePianos()) pianos_.push_back(f);
    }
    bool hasContent() const { return !patches_[0].empty() && !samples_.empty() && !pianos_.empty(); }
    void printContent() const {
        std::printf("%zu programs, %zu piano and %zu synth presets, %zu samples, %zu pianos\n", patches_[0].size(),
                    patches_[1].size(), patches_[2].size(), samples_.size(), pianos_.size());
    }

    // A chapter's actions on blocks `from` .. `end`, each made when the audio gets there, and then the
    // audio's settling.
    void chapter(std::int64_t from, std::int64_t end, const std::atomic<bool>& audioDone) {
        plan(from, end);
        const std::int64_t lead = run_.options.lockstep ? 0 : blocksOf(1.0);
        for (const auto& [at, act] : plan_) {
            run_.permitted = run_.options.pace ? std::numeric_limits<std::int64_t>::max() : at + lead;
            waitUntil([&, at = at] { return run_.block >= at; });
            if (run_.failed) break;
            act();
            run_.pulse.fetch_add(1);
        }
        plan_.clear();
        waitUntil([&] { return !run_.processor->opening(); });
        run_.permitted = std::numeric_limits<std::int64_t>::max();
        waitUntil([&] { return audioDone.load(); }, true);
        if (editor_) closeEditor();   // a failure left it open
    }

    // The project saved and opened in a fresh instance: as the chapter left it, then the same phrase on
    // both with every layer made audible, then every control at random. The phrase prepares the engine
    // again, as a host that restarts: a run with --skip recall keeps one engine from end to end.
    void recall() {
        act("the project into a fresh instance");
        NordVstProcessor& old = *run_.processor;
        const auto owner = std::make_unique<NordVstProcessor>();
        NordVstProcessor& fresh = *owner;
        fresh.setPatchFolder(old.patchFolder());
        fresh.setRateAndBufferSizeDetails(kRate, kBlock);
        juce::MemoryBlock saved;
        old.getStateInformation(saved);
        fresh.setStateInformation(saved.getData(), int(saved.getSize()));
        if (run_.options.plant == "parameter") fresh.getParameters()[7]->setValueNotifyingHost(1.0f - fresh.getParameters()[7]->getValue());
        if (!same(old, fresh)) return;

        for (auto* p : {&old, &fresh}) {
            const auto set = [&](const juce::String& id, float value) {
                auto& parameter = *p->state().getParameter(id);
                parameter.setValueNotifyingHost(parameter.convertTo0to1(value));
            };
            set("plugin.bypass", 0.0f), set("master.level", 0.5f), set("split.on", 0.0f);
            set("piano.a.octave", 2.0f), set("piano.b.octave", 2.0f);
            for (const char* layer : kLayers)
                switchOn(*p, layer), set(juce::String(layer) + ".level", 0.7f);
            // ARP's RANDOM goes on from where its generators are, seeded once as the firmware's at boot
            // (arp.h): the instance that played and the fresh one draw other notes, so it plays UP here
            for (const char* dir : {"synth.a.arp.dir", "synth.b.arp.dir", "synth.c.arp.dir"})
                if (p->state().getRawParameterValue(dir)->load() == 3.0f) set(dir, 0.0f);
        }
        if (run_.options.plant == "sound") fresh.state().getParameter("master.level")->setValueNotifyingHost(0.3f);
        compare(phrase(old), phrase(fresh));
        if (run_.failed) return;

        Random draws(run_.options.seed, run_.chapter, Draws::recall);
        for (auto* p : old.getParameters()) p->setValueNotifyingHost(float(draws.unit()));
        juce::MemoryBlock random;
        old.getStateInformation(random);
        fresh.setStateInformation(random.getData(), int(random.getSize()));
        if (!same(old, fresh)) return;
        // and back, on the instance that plays
        old.setStateInformation(saved.getData(), int(saved.getSize()));

        // a save made in the middle of the chapter names the same sounds, split and Morphs once opened
        if (midPlay_.isEmpty()) return;
        fresh.setStateInformation(midPlay_.getData(), int(midPlay_.getSize()));
        sameWords(words(juce::ValueTree::readFromData(midPlay_.getData(), midPlay_.getSize())), words(fresh.stateTree()));
    }

private:
    void act(const std::string& what) { run_.journal.action(run_.block, what); }

    template <class Until>
    void waitUntil(Until until, bool evenFailed = false) {
        auto seen = run_.block.load();
        auto since = std::chrono::steady_clock::now();
        while (!until() && (evenFailed || !run_.failed)) {
            juce::MessageManager::getInstance()->runDispatchLoopUntil(1);
            run_.pulse.fetch_add(1);
            if (const auto now = run_.block.load(); now != seen) seen = now, since = std::chrono::steady_clock::now();
            if (std::chrono::steady_clock::now() - since > std::chrono::seconds(120)) {
                run_.fail("no block for two minutes (a load that does not end, or the audio thread stuck)");
                std::_Exit(1);   // the audio thread cannot be joined
            }
        }
    }

    void plan(std::int64_t from, std::int64_t end) {
        const auto at = [&](std::int64_t b, std::function<void()> f) {
            if (b < end) plan_.emplace(b, std::move(f));
        };
        const auto draws = [&](Draws what) { return Random(run_.options.seed, run_.chapter, what); };
        Random open = draws(Draws::open), editor = draws(Draws::editor), save = draws(Draws::save);
        if (run_.options.runs("open"))
            for (auto b = from + blocksOf(0.5); b < end; b += blocksOf(open.chance(0.2) ? open.between(0.02, 0.6) : open.between(2.0, 22.0))) {
                // which file, and the layer it goes to, now: a replay draws them in the same order
                const double kind = open.unit();
                const int which = open.below(int(kPianoLayers) * kSynthLayers);
                const bool piano = (kind >= 0.6 && kind < 0.7) || kind >= 0.93;
                const int layer = which % (piano ? int(kPianoLayers) : kSynthLayers);
                const auto file = kind < 0.6 ? open.of(patches_[0]) : kind < 0.7 ? open.of(patches_[1])
                                : kind < 0.8 ? open.of(patches_[2]) : kind < 0.93 ? open.of(samples_) : open.of(pianos_);
                at(b, [this, file, layer] {
                    this->open(file, layer);
                    if (run_.options.lockstep) waitUntil([&] { return !run_.processor->opening(); });
                });
                if (open.chance(0.5)) at(b + blocksOf(open.between(0.5, 3.0)), [this] { everyLayerOn(); });
            }
        if (run_.options.runs("editor"))
            for (auto b = from + blocksOf(editor.between(2.0, 20.0)); b < end; b += blocksOf(editor.between(20.0, 60.0))) {
                const auto close = std::min(end - 1, b + blocksOf(editor.between(0.1, 15.0)));
                at(b, [this] {
                    act("editor opened");
                    editor_.reset(run_.processor->createEditorAndMakeActive());
                });
                for (auto p = b + 1; p < close; p += blocksOf(0.5))
                    at(p, [this] { editor_->createComponentSnapshot(editor_->getLocalBounds(), true, 1.0f); });
                at(close, [this] { closeEditor(); });
                b = close;
            }
        for (auto b = from + blocksOf(save.between(5.0, 40.0)); b < end; b += blocksOf(save.between(15.0, 60.0)))
            at(b, [this] {
                act("the project saved while it plays");
                midPlay_.reset();
                run_.processor->getStateInformation(midPlay_);
            });
        if (run_.options.plant == "hang") at(end - 50, [] { std::this_thread::sleep_for(std::chrono::hours(1)); });
        if (run_.options.plant == "crash") at(end - 50, [] { *static_cast<volatile int*>(nullptr) = 1; });
    }

    void open(const juce::File& file, int layer) {
        const auto name = file.getFileName().toStdString();
        act("open " + file.getParentDirectory().getFileName().toStdString() + "/" + name + " (layer " + char('A' + layer) + ")");
        run_.processor->openLater(file, [this, name](bool ok) {
            act((ok ? "opened " : "REFUSED ") + name);
            const std::lock_guard<std::mutex> lock(run_.openedMutex);
            run_.opened = name;
        }, layer);
    }

    // As the wrapper does: the processor is told first.
    void closeEditor() {
        act("editor closed");
        run_.processor->editorBeingDeleted(editor_.get());
        editor_.reset();
    }

    void everyLayerOn() {
        act("every layer on");
        for (const char* layer : kLayers) switchOn(*run_.processor, layer);
    }

    static void switchOn(NordVstProcessor& p, const juce::String& layer) {
        for (const auto& id : {layer + ".on", sectionOf(layer)}) p.state().getParameter(id)->setValueNotifyingHost(1.0f);
    }

    bool same(NordVstProcessor& old, NordVstProcessor& fresh) {
        // a switch or a list at the step it stands for: JUCE keeps the host's raw position between two
        const auto at = [](juce::AudioProcessorParameter* p) {
            const auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p);
            return ranged == nullptr ? p->getValue() : ranged->convertTo0to1(ranged->convertFrom0to1(p->getValue()));
        };
        for (int i = 0; i < old.getParameters().size(); ++i) {
            auto *a = old.getParameters()[i], *b = fresh.getParameters()[i];
            if (std::fabs(at(a) - at(b)) <= 1.0e-6f) continue;
            run_.fail("the project comes back with " + a->getName(64).toStdString() + " at " + std::to_string(at(b)) + ", saved at "
                      + std::to_string(at(a)));
            return false;
        }
        return sameWords(words(old.stateTree()), words(fresh.stateTree()));
    }

    bool sameWords(const std::set<std::string>& before, const std::set<std::string>& after) {
        for (const auto& w : before)
            if (after.count(w) == 0) return run_.fail("the project comes back without " + w), false;
        if (before.size() != after.size()) return run_.fail("the project comes back with more than was saved"), false;
        return true;
    }

    // A state's properties and its Morphs, a word each: the sounds, the split points, the program's name. The parameters' children are compared before.
    static std::set<std::string> words(const juce::ValueTree& tree) {
        std::set<std::string> out;
        const auto add = [&](const juce::ValueTree& t, const std::string& prefix) {
            for (int i = 0; i < t.getNumProperties(); ++i)
                out.insert(prefix + t.getPropertyName(i).toString().toStdString() + " = "
                           + t.getProperty(t.getPropertyName(i)).toString().toStdString());
        };
        add(tree, "");
        for (const auto& morph : tree.getChildWithName(NordVstProcessor::kMorphsChild))
            add(morph, "the Morph of " + morph.getProperty("id").toString().toStdString() + ", ");
        return out;
    }

    // Four chords of a second, from a prepare, as a host that starts its engine.
    static std::vector<float> phrase(NordVstProcessor& p) {
        p.setNonRealtime(true);
        p.prepareToPlay(kRate, kBlock);
        std::vector<float> out;
        juce::AudioBuffer<float> buffer(2, kBlock);
        for (int root : {36, 48, 60, 72})
            for (std::int64_t b = 0; b < blocksOf(1.0); ++b) {
                juce::MidiBuffer midi;
                for (int step : {0, 4, 7, 11}) {
                    if (b == 0) midi.addEvent(juce::MidiMessage::noteOn(1, root + step, 0.7f), 0);
                    if (b == blocksOf(0.6)) midi.addEvent(juce::MidiMessage::noteOff(1, root + step), 0);
                }
                p.processBlock(buffer, midi);
                for (int c = 0; c < 2; ++c) out.insert(out.end(), buffer.getReadPointer(c), buffer.getReadPointer(c) + kBlock);
            }
        return out;
    }

    void compare(const std::vector<float>& a, const std::vector<float>& b) {
        std::size_t off = 0;
        double ea = 0.0, eb = 0.0, ed = 0.0;
        for (std::size_t i = 0; i < a.size(); ++i) {
            off += std::bit_cast<std::uint32_t>(a[i]) != std::bit_cast<std::uint32_t>(b[i]);
            ea += double(a[i]) * a[i], eb += double(b[i]) * b[i], ed += (double(a[i]) - b[i]) * (double(a[i]) - b[i]);
        }
        const double n = double(a.size());
        char text[200];
        std::snprintf(text, sizeof text, "the phrase: %zu of %zu samples differ, %.1f dBFS against %.1f, the difference %.1f", off,
                      a.size(), dB(std::sqrt(ea / n)), dB(std::sqrt(eb / n)), dB(std::sqrt(ed / n)));
        act(text);
        if (off > 0) return run_.fail(text);
        if (std::max(ea, eb) == 0.0) return run_.fail("the phrase played after the save is silent: it compares nothing");
        std::printf("  %s\n", text);
        std::fflush(stdout);
    }

    Run& run_;
    juce::MemoryBlock midPlay_;   // the last save made while playing
    std::array<std::vector<juce::File>, nordvst::ns4::kPatchKinds> patches_;
    std::vector<juce::File> samples_, pianos_;
    std::multimap<std::int64_t, std::function<void()>> plan_;   // by block
    std::unique_ptr<juce::AudioProcessorEditor> editor_;
};

bool parse(int argc, char** argv, Options& o) {
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        const auto value = [&] { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
        if (a == "--seed") o.seed = std::strtoull(value().c_str(), nullptr, 10);
        else if (a == "--minutes") o.minutes = std::atof(value().c_str());
        else if (a == "--chapter") o.chapter = std::atof(value().c_str());
        else if (a == "--lockstep") o.lockstep = true;
        else if (a == "--pace") o.pace = true;
        else if (a == "--past-voices") o.pastVoices = true;
        else if (a == "--plant") o.plant = value();
        else if (a == "--skip")
            for (const auto& s : juce::StringArray::fromTokens(juce::String(value()), ",", "")) o.skip.insert(s.toStdString());
        else return false;
    }
    if (o.plant.starts_with("piano.")) o.skip.insert("open");   // it stays the one loaded
    static const std::set<std::string> kPlants{"", "nan", "lost", "note", "early.piano", "early.synth", "piano.a", "piano.b", "synth.a", "voice", "echo", "parameter", "sound", "crash", "throw", "hang"};
    static const std::set<std::string> kSkips{"bypass", "editor", "open", "automation", "transport", "transpose", "recall"};
    return std::includes(kSkips.begin(), kSkips.end(), o.skip.begin(), o.skip.end()) && o.minutes > 0.0 && o.chapter > 0.0 && !(o.lockstep && o.pace) && kPlants.count(o.plant) == 1;
}

}  // namespace

int main(int argc, char** argv) {
    Options options;
    if (!parse(argc, argv, options)) {
        std::printf("nordvst_host_soak [--seed N] [--minutes 30] [--chapter 3] [--lockstep | --pace] [--past-voices] [--skip a,b] [--plant what]\n");
        return 2;
    }
    const TempFolder temp("nordvst_host_soak");
    std::filesystem::create_directories(temp.path);
    juce::ScopedJuceInitialiser_GUI gui;
    Run run(options, temp.path);
    running = &run;
    messageThread = GetCurrentThreadId();
    SetUnhandledExceptionFilter(onCrash);
    std::signal(SIGABRT, onAbort);
    // the message thread stuck in a load, a save or the editor cannot say so itself
    std::jthread watchdog([&run](std::stop_token stop) {
        std::uint64_t seen = 0;
        for (int still = 0; !stop.stop_requested(); std::this_thread::sleep_for(std::chrono::milliseconds(100))) {
            still = run.pulse == seen ? still + 1 : 0;
            seen = run.pulse;
            if (still < 1800) continue;
            run.report("the message thread stuck for three minutes", true);
            std::_Exit(1);
        }
    });
    std::printf("%s\n", options.replay().c_str());

    auto processor = std::make_unique<NordVstProcessor>();
    run.processor = processor.get();
    processor->setPatchFolder(juce::File(temp.path.wstring().c_str()));
    processor->setRateAndBufferSizeDetails(kRate, kBlock);
    processor->setNonRealtime(!options.pace);
    processor->prepareToPlay(kRate, kBlock);
    if (options.plant.starts_with("piano.") && !NordVstProcessor::availablePianos().isEmpty())
        processor->loadPiano(NordVstProcessor::availablePianos()[0], options.plant == "piano.b" ? 1 : 0);

    MessageThread messages(run);
    if (!messages.hasContent()) {
        std::printf("no programs, samples or pianos in the content folder\n");
        return 2;
    }
    messages.printContent();
    AudioThread audio(run);

    const auto started = std::chrono::steady_clock::now();
    const int chapters = std::max(1, int(std::lround(options.minutes / options.chapter)));
    for (int c = 0; c < chapters && !run.failed; ++c) {
        const auto from = run.block.load(), end = from + blocksOf(options.minutes * 60.0 / chapters);
        run.permitted = from;
        run.chapter = c, run.chapterStart = from;
        std::atomic<bool> done{false};
        std::thread thread([&] {
            audio.chapter(end);
            done = true;
        });
        messages.chapter(from, end, done);
        thread.join();
        if (!run.failed && options.runs("recall")) messages.recall();
        run.pulse.fetch_add(1);
        std::printf("chapter %d of %d: block %lld, %.0f s on the clock\n", c + 1, chapters, (long long)run.block.load(),
                    std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count());
        std::fflush(stdout);
    }
    audio.print();
    const bool bad = run.failed || run.noted > 0;
    std::printf(bad ? "FAILED\n" : "PASS\n");
    return bad ? 1 : 0;
}
