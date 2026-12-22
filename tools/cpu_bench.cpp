// What a program costs to play (v1's criterion 6, post-v1 ticket 14): a tool, not a test.
//
//   nordvst_cpu_bench [--seconds 4] [--pace] [--light] [--only TEXT] [--profile] [--out FILE.tsv] PATH...
//
// Each PATH is a program (`.ns4p`, `.nw2p`, `.nordprog`) or a folder of them. 48 kHz, blocks of 128. The
// phrase is a heavy player's: every half second an eight-note chord at velocity 100, both hands, the pedal
// down and lifted every two seconds, so the voices pile up. --light plays four-note chords and no pedal.
// One second of either goes unmeasured.
//
// Without --pace the blocks follow one another, to rank programs quickly; with it each starts on its time,
// as a host asks for them, so the caches cool and the workers sleep in between: quote those numbers, and those
// alone for blocks lost. A line per program:
//   name, layers (what sounds: piano, or the SYNTH layer's mode or OSC TYPE), units (the effects on;
//   one put GLOBAL runs once and comes last), voices (the most at once); ms a block, of the audio thread,
//   from call to return: mean, median, 99th percentile and worst; cpu (ms a block of every thread of the
//   process); lost (blocks longer than they play), dropped (by a load) and late (piano voices the disk
//   kept waiting); others (the share of the machine busy with other processes meanwhile, in %).
//
// --profile samples the stacks once a millisecond (stack_profiler.h), per program: which functions the time
// goes to. Its times are not to be quoted.

#define NOMINMAX
#include "../source/plugin/PluginProcessor.h"
#include "ns4/slot.h"
#include "stack_profiler.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <string>
#include <vector>

#include <intrin.h>
#include <windows.h>

namespace {

// The voices are private: read by explicit instantiation, as host_soak.cpp does.
struct Voices { int now = 0; std::size_t late = 0; };
Voices voicesOf(const NordVstProcessor&);
int fxFocusOf(const NordVstProcessor&);
template <auto Pianos, auto Synth, auto FxFocus>
struct Expose {
    friend Voices voicesOf(const NordVstProcessor& p) {
        Voices v;
        for (const auto& l : p.*Pianos) {
            v.now += int(l.player.activeVoices());
            if (l.piano) v.late += l.piano->lateVoices() + l.piano->earlyNotes();
        }
        for (int l = 0; l < 3; ++l) v.now += (p.*Synth)[l].activeVoices();
        return v;
    }
    friend int fxFocusOf(const NordVstProcessor& p) { return (p.*FxFocus)(); }
};
template struct Expose<&NordVstProcessor::pianos_, &NordVstProcessor::synth_, &NordVstProcessor::fxFocusedLayer>;

constexpr double kRate = 48000.0;
constexpr int kBlock = 128;
constexpr double kPeriod = 1000.0 * kBlock / kRate;   // ms a block plays

double nowMs() { return juce::Time::getMillisecondCounterHiRes(); }

// Asleep, as a host's thread is: a spin would keep the core awake and count as the plugin's time.
void waitUntil(double at) {
    static const HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    LARGE_INTEGER in;
    in.QuadPart = -LONGLONG((at - nowMs()) * 1e4);   // 100 ns units, from now
    if (in.QuadPart < 0 && SetWaitableTimer(timer, &in, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(timer, INFINITE);
}

// The machine's and this process's time since the last call.
struct Meter {
    double others = 0.0;   // % of every core, other processes
    double cpu = 0.0;      // ms of this process, every thread

    void read() {
        FILETIME i, k, u, made, ended, pk, pu;
        GetSystemTimes(&i, &k, &u);
        GetProcessTimes(GetCurrentProcess(), &made, &ended, &pk, &pu);
        const auto all = [](const FILETIME& f) { return double((ULONGLONG(f.dwHighDateTime) << 32) | f.dwLowDateTime); };
        ULONG64 cycles = 0;
        QueryProcessCycleTime(GetCurrentProcess(), &cycles);
        const double idle = all(i), total = all(k) + all(u), own = all(pk) + all(pu), at = nowMs();
        const auto clock = __rdtsc();   // what the cycles above count
        others = total > total_ ? 100.0 * (1.0 - (idle - idle_ + own - own_) / (total - total_)) : 0.0;
        cpu = double(cycles - cycles_) * (at - at_) / double(clock - clock_);
        idle_ = idle, total_ = total, own_ = own, at_ = at, cycles_ = cycles, clock_ = clock;
    }

private:
    double idle_ = 0.0, total_ = 0.0, own_ = 0.0, at_ = 0.0;
    ULONG64 cycles_ = 0, clock_ = 0;
};

bool on(NordVstProcessor& p, const juce::String& id) {
    const auto* v = p.state().getRawParameterValue(id);
    jassert(v != nullptr);
    return v->load() > 0.5f;
}

// What sounds and through which effects.
std::pair<std::string, std::string> describe(NordVstProcessor& p) {
    std::string layers, units;
    const auto addUnits = [&](const juce::String& id, bool global) {
        for (const char* unit : {"mod1", "mod2", "amp", "comp", "delay", "reverb"})
            if (on(p, "fx.on") && on(p, juce::String("fx.global.") + unit) == global && on(p, id + "." + unit + ".on"))
                units += (units.empty() ? "" : "+") + std::string(unit) + (global ? "(global)" : "");
    };
    const auto add = [&](const juce::String& id, const std::string& what) {
        layers += (layers.empty() ? "" : "+") + what;
        addUnits(id, false);
    };
    if (on(p, nordvst::panel::kPianoSectionParameter))
        for (int l = 0; l < int(std::size(nordvst::panel::kPianoLayers)); ++l)
            if (const auto id = juce::String("piano.") + nordvst::panel::kPianoLayers[l]; on(p, id + ".on") && p.pianoName(l).isNotEmpty())
                add(id, "piano");
    if (on(p, nordvst::panel::kSynthSectionParameter))
        for (int l = 0; l < int(std::size(nordvst::panel::kSynthLayers)); ++l)
            if (const auto id = juce::String("synth.") + nordvst::panel::kSynthLayers[l]; on(p, id + ".on")) {
                const int type = int(p.state().getRawParameterValue(id + ".osc.type")->load());
                add(id, on(p, id + ".mode") ? nordvst::panel::ksynth_osc_type_options[type] : "SAMPLES");
            }
    const int focus = fxFocusOf(p), pianos = int(std::size(nordvst::panel::kPianoLayers));
    addUnits(focus < pianos ? juce::String("piano.") + nordvst::panel::kPianoLayers[focus]
                            : juce::String("synth.") + nordvst::panel::kSynthLayers[focus - pianos], true);
    return {layers.empty() ? "none" : layers, units.empty() ? "none" : units};
}

// The phrase's events of `block`.
void phrase(int block, bool light, juce::MidiBuffer& midi) {
    constexpr int kBeat = int(0.5 * kRate / kBlock);
    static constexpr std::array<int, 8> kChord{36, 43, 48, 52, 60, 64, 67, 72};
    static constexpr std::array<int, 4> kSteps{0, 5, -4, 3};
    if (block % kBeat != 0) return;
    const int beat = block / kBeat;
    const auto chord = [&](int b, bool down) {
        for (std::size_t k = light ? kChord.size() / 2 : 0; k < kChord.size(); ++k) {
            const int note = kChord[k] + kSteps[std::size_t(b % 4)];
            midi.addEvent(down ? juce::MidiMessage::noteOn(1, note, juce::uint8(100)) : juce::MidiMessage::noteOff(1, note), 0);
        }
    };
    if (beat > 0) chord(beat - 1, false);
    if (!light && beat % 4 == 0) {
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 64, 0), 0);
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 1);
    }
    chord(beat, true);
}

void play(NordVstProcessor& p, const juce::File& file, double seconds, bool pace, bool light, bool profile, std::FILE* out) {
    if (!p.loadProgram(file)) {
        std::fprintf(out, "%s\tnot read\n", file.getFileName().toRawUTF8());
        return;
    }
    p.state().getParameter("plugin.panic")->setValueNotifyingHost(0.0f);
    p.state().getParameter("plugin.panic")->setValueNotifyingHost(1.0f);
    const auto [layers, units] = describe(p);
    const int warm = int(kRate / kBlock), blocks = int(seconds * kRate / kBlock);
    juce::AudioBuffer<float> buffer(2, kBlock);
    std::vector<double> took;
    took.reserve(std::size_t(blocks));
    int most = 0;
    double due = nowMs();
    const auto render = [&](int block) {
        juce::MidiBuffer midi;
        phrase(block, light, midi);
        const double from = nowMs();
        p.processBlock(buffer, midi);
        const double ms = nowMs() - from;
        // from its own time, not from the last one's end: a block that ran long shortens the next one's wait
        due = std::max(due + kPeriod, from);
        if (pace) waitUntil(due);
        return ms;
    };
    Profiler profiler;
    if (profile) profiler.start();
    for (int block = 0; block < warm; ++block) render(block);
    const auto dropped = p.blocksDropped();
    const auto late = voicesOf(p).late;
    Meter meter;
    meter.read();
    phase = "playing";
    for (int block = warm; block < warm + blocks; ++block) {
        took.push_back(render(block));
        most = std::max(most, voicesOf(p).now);
    }
    phase = nullptr;
    meter.read();
    const auto lost = std::count_if(took.begin(), took.end(), [](double ms) { return ms > kPeriod; });
    double mean = 0.0;
    for (const double ms : took) mean += ms / double(took.size());
    std::sort(took.begin(), took.end());
    std::fprintf(out, "%s\t%s\t%s\t%d\t%.3f\t%.3f\t%.3f\t%.3f\t%.3f\t%d\t%u\t%zu\t%.0f\n",
                 (file.getParentDirectory().getParentDirectory().getFileName() + "/" + file.getParentDirectory().getFileName() + "/"
                  + file.getFileNameWithoutExtension()).toRawUTF8(),
                 layers.c_str(), units.c_str(), most, mean, took[took.size() / 2], took[took.size() * 99 / 100], took.back(),
                 meter.cpu / double(took.size()), int(lost), p.blocksDropped() - dropped, voicesOf(p).late - late, meter.others);
    std::fflush(out);
    if (profile) profiler.report();
}

}  // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    double seconds = 4.0;
    bool pace = false, light = false, profile = false;
    juce::String only, path;
    std::vector<juce::File> files;
    for (int i = 1; i < argc; ++i) {
        const juce::String a = juce::CharPointer_UTF8(argv[i]);
        if (a == "--seconds" && i + 1 < argc) seconds = std::max(0.1, juce::String(argv[++i]).getDoubleValue());
        else if (a == "--only" && i + 1 < argc) only = argv[++i];
        else if (a == "--out" && i + 1 < argc) path = argv[++i];
        else if (a == "--pace") pace = true;
        else if (a == "--light") light = true;
        else if (a == "--profile") profile = true;
        else if (const auto f = juce::File::getCurrentWorkingDirectory().getChildFile(a); f.isDirectory())
            for (const auto& e : f.findChildFiles(juce::File::findFiles, true)) {
                if (nordvst::ns4::patchKind(e.getFullPathName().toWideCharPointer()) == nordvst::ns4::PatchKind::program) files.push_back(e);
            }
        else files.push_back(f);
    }
    std::erase_if(files, [&](const juce::File& f) { return !f.existsAsFile() || !f.getFileName().contains(only); });
    std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) { return a.getFullPathName() < b.getFullPathName(); });
    std::FILE* out = path.isEmpty() ? stdout : std::fopen(path.toRawUTF8(), "wb");
    if (files.empty() || out == nullptr) {
        std::printf("nordvst_cpu_bench [--seconds 4] [--pace] [--light] [--only TEXT] [--profile] [--out FILE.tsv] PATH...\n");
        return 2;
    }
    std::fprintf(out, "program\tlayers\tunits\tvoices\tmean\tmedian\tp99\tworst\tcpu\tlost\tdropped\tlate\tothers\n");
    NordVstProcessor p;
    p.setRateAndBufferSizeDetails(kRate, kBlock);
    p.prepareToPlay(kRate, kBlock);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    for (const auto& f : files) play(p, f, seconds, pace, light, profile, out);
    if (out != stdout) std::fclose(out);
    return 0;
}
