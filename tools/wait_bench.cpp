// How long a player waits (v1's criterion 2): a tool, not a test.
//
//   nordvst_wait_bench [--runs 10] [--vst3 <plugin.vst3>] [--program <file>] [--only <measure>] [--warm] [--profile]
//
// Each run is a process of its own, so "first" means the first in a host's session. Measured:
//   create    an instance, the first of the process and the second;
//   editor    its construction, and to the end of its first full paint on screen, opened twice;
//   parts     the window's two long waits apart: the headers of every program read, the graphics device;
//   recall    setStateInformation of a project with two pianos and three samples (others at each
//             run), then a key's first sound;
//   memory    private bytes of one instance and of four, holding such a project, then what one window
//             and a second add, and what stays once both are closed;
//   change    a click on LIST's down arrow, PAGE and BANK: to the display's paint of the new name, to
//             the sounds swapped in, and from there to a key's first sound (-1: none in 5 s, the
//             program has no sound here), blocks of 128 in real time;
//   first     with --program: an openLater of that program, to its sounds in and to the keys first heard,
//             struck again every 8 blocks, and the blocks the load spoiled meanwhile.
// With --vst3 the first four go through JUCE's VST3 host and the built plugin as well; a host does
// not see the plugin's paints, so there the editor is timed to its window attached.
//
// The table gives the median, the least and the worst, then each run's value. "This thread ran" is the
// processor time the calling thread had in the phase named: where it is far under the wait, the rest
// went to other threads, the disk, or other programs. How busy the machine was is printed per measure.
//
// Before each measure the content's files are put out of Windows' file cache (opening a file
// unbuffered purges it), as after a boot; --warm leaves them in.
//
// --profile samples the stacks of the process once a millisecond and prints, for each phase, the
// functions by the number of samples they were under; threads born during the phase are not seen.
// Its times are not to be quoted.

#define NOMINMAX
#include "../source/plugin/PluginEditor.h"
#include "../source/plugin/PluginProcessor.h"
#include "../source/plugin/RackLayout.h"
#include "../tests/temp_folder.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <windows.h>
#include <dbghelp.h>
#include <psapi.h>

namespace {

namespace rack = nordvst::rack;
constexpr double kRate = 48000.0;
constexpr int kBlock = 128;
constexpr float kHeard = 1.0e-4f;   // -80 dBFS
constexpr int kCacheGone = 7000;    // JUCE's image cache lets go after 5 s: a window opened later decodes its images again

double nowMs() { return juce::Time::getMillisecondCounterHiRes(); }
void pump(int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil(ms); }
void result(const std::string& what, double value) { std::printf("= %s\t%.3f\n", what.c_str(), value), std::fflush(stdout); }

// --- the sampling profiler ---------------------------------------------------

std::atomic<const char*> phase{nullptr};   // what is timed now; nullptr between two measures

// The processor time this thread has had, in ms: what a wait would be on a machine with nothing else to do,
// less the disk and the other threads waited for.
double ranMs() {
    FILETIME made, ended, kernel, user;
    GetThreadTimes(GetCurrentThread(), &made, &ended, &kernel, &user);
    const auto ticks = [](const FILETIME& f) { return double((ULONGLONG(f.dwHighDateTime) << 32) | f.dwLowDateTime); };
    return (ticks(kernel) + ticks(user)) / 10000.0;
}

struct Phase {
    explicit Phase(const char* name) : name_(name), ran_(ranMs()) { phase = name; }
    ~Phase() {
        phase = nullptr;
        result(std::string(name_) + ": this thread ran", ranMs() - ran_);
    }
private:
    const char* name_;
    double ran_;
};

// `work`, its time printed under `what`, and the processor time this thread had in it.
template <typename Work>
void timed(const char* what, Work work) {
    const double from = nowMs();
    {
        const Phase ph(what);
        work();
    }
    result(what, nowMs() - from);
}

class Profiler {
public:
    void start() {
        thread_ = std::jthread([this](std::stop_token stop) { run(stop); });
    }
    void report() {
        thread_.request_stop();
        thread_.join();
        SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
        SymInitialize(GetCurrentProcess(), nullptr, TRUE);
        for (const auto& [name, threads] : stacks_)
            for (const auto& [thread, samples] : threads) {
                std::map<std::string, int> under;
                for (const auto& stack : samples) {
                    std::set<std::string> seen;   // a recursion counts once
                    for (const auto at : stack) seen.insert(symbol(at));
                    for (const auto& s : seen) ++under[s];
                }
                std::vector<std::pair<int, std::string>> order;
                for (const auto& [s, n] : under) order.emplace_back(n, s);
                std::sort(order.rbegin(), order.rend());
                std::printf("\n%s, thread %lu: %zu samples while it ran\n", name.c_str(), thread, samples.size());
                for (std::size_t i = 0; i < std::min<std::size_t>(order.size(), 70); ++i)
                    std::printf("  %5d  %s\n", order[i].first, order[i].second.substr(0, 150).c_str());
            }
    }

private:
    static std::string symbol(DWORD64 at) {
        alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + 512] = {};
        auto* info = reinterpret_cast<SYMBOL_INFO*>(buffer);
        info->SizeOfStruct = sizeof(SYMBOL_INFO);
        info->MaxNameLen = 511;
        DWORD64 off = 0;
        return SymFromAddr(GetCurrentProcess(), at, &off, info) ? std::string(info->Name) : std::string("?");
    }

    void run(std::stop_token stop) {
        // Windows documents no quick way to a process's own threads; this one has been there since Vista
        using NextThread = LONG(NTAPI*)(HANDLE, HANDLE, ACCESS_MASK, ULONG, ULONG, PHANDLE);
        const auto nextThread = reinterpret_cast<NextThread>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtGetNextThread"));
        if (nextThread == nullptr) return;
        const DWORD self = GetCurrentThreadId();
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
        timeBeginPeriod(1);
        // A thread stopped while it loads a library holds a lock the walk needs: after 20 ms it is let go,
        // and its walk thrown away.
        std::jthread rescue([this](std::stop_token done) {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
            for (int same = 0, last = 0; !done.stop_requested(); Sleep(5)) {
                const int walk = walking_;
                same = walk != 0 && walk == last ? same + 1 : 0;
                last = walk;
                if (same == 4) late_ = walk, ResumeThread(stopped_);
            }
        });
        const DWORD rescuer = GetThreadId(rescue.native_handle());
        // A thread that has not run since the last round is left alone: to stop it costs its turn on a
        // busy machine. Being stopped takes it some cycles too, fewer than these.
        constexpr ULONG64 kStopped = 200000;
        std::map<DWORD, ULONG64> ran;
        std::vector<HANDLE> threads;   // those there when the phase began: to stop one being made or ending can hang
        const char* sampled = nullptr;
        while (!stop.stop_requested()) {
            Sleep(1);
            const char* name = phase;
            if (name != sampled) {
                for (const HANDLE h : threads) CloseHandle(h);
                threads.clear();
                sampled = name;
                HANDLE next = nullptr;
                while (name != nullptr && nextThread(GetCurrentProcess(), threads.empty() ? nullptr : threads.back(),
                                                     THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, 0, 0, &next) >= 0)
                    threads.push_back(next), QueryThreadCycleTime(next, &ran[GetThreadId(next)]);
            }
            for (const HANDLE h : threads) {
                const DWORD id = GetThreadId(h);
                ULONG64 cycles = 0;
                QueryThreadCycleTime(h, &cycles);
                if (id == self || id == rescuer || cycles - std::exchange(ran[id], cycles) < kStopped) continue;
                stopped_ = h;
                if (SuspendThread(h) == DWORD(-1)) continue;
                walking_ = ++walks_;
                const int depth = walk(h);   // nothing that allocates while it is stopped
                walking_ = 0;
                ResumeThread(h);
                if (depth > 0) stacks_[name][id].emplace_back(frames_.begin(), frames_.begin() + depth);
            }
        }
        timeEndPeriod(1);
    }

    int walk(HANDLE thread) {
        CONTEXT c{};
        c.ContextFlags = CONTEXT_FULL;
        if (!GetThreadContext(thread, &c)) return 0;
        int n = 0;
        while (n < int(frames_.size()) && c.Rip != 0) {
            frames_[std::size_t(n++)] = c.Rip;
            DWORD64 base = 0;
            const auto* f = RtlLookupFunctionEntry(c.Rip, &base, nullptr);
            if (late_ == walks_) return 0;
            if (f == nullptr) {   // a leaf
                SIZE_T got = 0;
                DWORD64 back = 0;
                if (n > 1 || !ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(c.Rsp), &back, 8, &got)) break;
                c.Rip = back, c.Rsp += 8;
                continue;
            }
            void* handler = nullptr;
            DWORD64 frame = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, const_cast<PRUNTIME_FUNCTION>(f), &c, &handler, &frame, nullptr);
        }
        return n;
    }

    std::array<DWORD64, 96> frames_{};
    std::atomic<HANDLE> stopped_{nullptr};
    std::atomic<int> walking_{0}, late_{0};   // the walk under way, 0 for none; the last one let go
    int walks_ = 0;
    std::map<std::string, std::map<DWORD, std::vector<std::vector<DWORD64>>>> stacks_;
    std::jthread thread_;
};

// --- the machine --------------------------------------------------------------

bool cold = true;

// The content's files out of the file cache: one opened with FILE_FLAG_NO_BUFFERING is purged from it.
void chill() {
    if (!cold) return;
    const auto content = NordVstProcessor::availableSamples().getReference(0).getParentDirectory().getParentDirectory();
    for (const char* dir : {"samples", "piano", "ns4p", "ns4n", "ns4y", "programs", "firmware", "wave2", "rack"})
        for (const auto& e : juce::RangedDirectoryIterator(content.getChildFile(dir), true, "*", juce::File::findFiles)) {
            const HANDLE h = CreateFileW(e.getFile().getFullPathName().toWideCharPointer(), GENERIC_READ,
                                         FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING, nullptr);
            if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
        }
}

double privateMb() {
    PROCESS_MEMORY_COUNTERS_EX m{};
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m), sizeof m);
    return double(m.PrivateUsage) / 1048576.0;
}

// --- the plugin ----------------------------------------------------------------

struct TimedEditor : NordVstEditor {
    using NordVstEditor::NordVstEditor;
    struct Paint { double from, to; bool whole; };
    std::vector<Paint> paints;
    void paint(juce::Graphics& g) override {
        const double from = nowMs();
        const bool whole = g.getClipBounds().contains(getLocalBounds());
        NordVstEditor::paint(g);
        paints.push_back({from, nowMs(), whole});
    }
    // Pumps messages until a paint that began at or after `since` is done; when it ended, 0 for none in 30 s.
    double paintedAfter(double since, bool whole) {
        for (const double limit = nowMs() + 30000.0; nowMs() < limit; pump(1))
            for (const auto& p : paints)
                if (p.from >= since && (p.whole || !whole)) return p.to;
        return 0.0;
    }
    void show() {
        addToDesktop(juce::ComponentPeer::windowHasTitleBar);
        setTopLeftPosition(40, 60);
        setVisible(true);
    }
};

juce::MouseEvent press(juce::Component& on, juce::Point<float> at) {
    const auto now = juce::Time::getCurrentTime();
    return {juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys(),
            juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
            juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX,
            juce::MouseInputSource::defaultTiltY, &on, &on, now, at, now, 1, false};
}
void click(juce::Component& on, juce::Point<float> at) {
    const auto e = press(on, at);
    on.mouseDown(e);
    on.mouseUp(e);
}

// Keys an octave apart: a program split over the keyboard sounds under one of them.
juce::MidiBuffer keys(bool down) {
    juce::MidiBuffer midi;
    for (const int key : {36, 48, 60, 72}) midi.addEvent(down ? juce::MidiMessage::noteOn(1, key, juce::uint8(100)) : juce::MidiMessage::noteOff(1, key), 0);
    return midi;
}

// How long the keys take to be heard, in ms of blocks played one after the other; -1 for 5 s of nothing.
double firstSound(juce::AudioProcessor& p) {
    juce::AudioBuffer<float> out(2, kBlock);
    for (int b = 0; b < int(5.0 * kRate) / kBlock; ++b) {
        auto midi = b == 0 ? keys(true) : juce::MidiBuffer();
        out.clear();
        p.processBlock(out, midi);
        if (out.getMagnitude(0, kBlock) >= kHeard) return 1000.0 * (b + 1) * kBlock / kRate;
    }
    return -1.0;
}

// Blocks in real time on a thread of the highest priority; the keys pressed on request.
class Audio {
public:
    explicit Audio(juce::AudioProcessor& p) : thread_([this, &p](std::stop_token stop) { run(p, stop); }) {}
    // The keys pressed: when the first block heard was played; 0 for 5 s of nothing. Then released, to silence.
    double play() {
        heard_ = 0.0;
        want_ = 1;
        for (const double limit = nowMs() + 5000.0; heard_ == 0.0 && nowMs() < limit;) juce::Thread::sleep(1);
        const double at = heard_;
        want_ = 2;
        for (const double limit = nowMs() + 20000.0; nowMs() < limit && (want_ != 0 || quiet_ < 100);) pump(10);
        return at;
    }

private:
    void run(juce::AudioProcessor& p, std::stop_token stop) {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
        timeBeginPeriod(1);
        juce::AudioBuffer<float> out(2, kBlock);
        double next = nowMs();
        while (!stop.stop_requested()) {
            const int want = want_.exchange(0);
            auto midi = want != 0 ? keys(want == 1) : juce::MidiBuffer();
            if (want == 1) playing_ = true;
            out.clear();
            p.processBlock(out, midi);
            const float peak = out.getMagnitude(0, kBlock);
            quiet_ = peak < 0.1f * kHeard ? quiet_ + 1 : 0;
            if (playing_ && peak >= kHeard) heard_ = nowMs(), playing_ = false;
            next += 1000.0 * kBlock / kRate;
            while (nowMs() < next) Sleep(next - nowMs() > 2.0 ? 1 : 0);
        }
        timeEndPeriod(1);
    }
    std::atomic<int> want_{0}, quiet_{0};
    std::atomic<double> heard_{0.0};
    bool playing_ = false;
    std::jthread thread_;
};

// Two pianos and three samples, others at each run, every layer on.
void fillProject(NordVstProcessor& p, int run) {
    const auto pianos = NordVstProcessor::availablePianos();
    const auto samples = NordVstProcessor::availableSamples();
    for (int l = 0; l < 2; ++l) p.loadPiano(pianos[(run * 7 + l * 41) % pianos.size()], l);
    for (int l = 0; l < 3; ++l) p.loadSample(samples[(run * 71 + l * 272) % samples.size()], l);
    for (const char* id : {"piano.a.on", "piano.b.on", "synth.a.on", "synth.b.on", "synth.c.on"}) p.state().getParameter(id)->setValueNotifyingHost(1.0f);
    for (const char* id : {"synth.a.mode", "synth.b.mode", "synth.c.mode"}) p.state().getParameter(id)->setValueNotifyingHost(0.0f);
}

juce::MemoryBlock read(const juce::File& f) {
    juce::MemoryBlock b;
    f.loadFileAsData(b);
    return b;
}

// --- one run of each -------------------------------------------------------------

void create() {
    chill();
    std::unique_ptr<NordVstProcessor> first, second;
    timed("create, first", [&] { first = std::make_unique<NordVstProcessor>(); });
    timed("create, second", [&] { second = std::make_unique<NordVstProcessor>(); });
}

void editor() {
    NordVstProcessor p;
    p.prepareToPlay(kRate, kBlock);
    chill();
    for (const std::string which : {"first", "second"}) {
        const double from = nowMs();
        std::unique_ptr<TimedEditor> e;
        timed(which == "first" ? "editor first, constructed" : "editor second, constructed", [&] { e = std::make_unique<TimedEditor>(p); });
        double painted = 0.0;
        {
            const Phase ph(which == "first" ? "editor first, to the paint" : "editor second, to the paint");
            e->show();
            painted = e->paintedAfter(from, true);
        }
        if (painted == 0.0) return (void)std::printf("editor %s: not painted in 30 s\n", which.c_str());
        result("editor " + which + ", painted", painted - from);
        result("editor " + which + ", that paint alone", e->paints.front().to - e->paints.front().from);
        {
            const Phase ph(which == "first" ? "editor first, the heads" : "editor second, the heads");
            pump(6000);
        }
        // each batch of heads read repaints the whole window; nothing else does on a still panel
        double last = 0.0;
        for (const auto& paint : e->paints)
            if (paint.whole) last = paint.to;
        result("editor " + which + ", the categories read", last - from);
        e.reset();
        pump(kCacheGone);
    }
}

void parts() {
    const juce::File none;
    chill();
    timed("parts, every program's header", [&] { NordVstProcessor::scanPatches(none); });
    timed("parts, every program's header again", [&] { NordVstProcessor::scanPatches(none); });
    timed("parts, the graphics device", [] { const juce::Image first(juce::Image::ARGB, 8, 8, true); });
}

void recall(const juce::File& state) {
    const auto block = read(state);
    NordVstProcessor p;
    p.prepareToPlay(kRate, kBlock);
    chill();
    timed("recall, state set", [&] { p.setStateInformation(block.getData(), int(block.getSize())); });
    result("recall, a key's first sound after it", firstSound(p));
}

void memory(const juce::File& state) {
    const auto block = read(state);
    const double before = privateMb();
    std::vector<std::unique_ptr<NordVstProcessor>> all;
    const auto add = [&] { all.push_back(std::make_unique<NordVstProcessor>()), all.back()->prepareToPlay(kRate, kBlock); };
    add();
    result("memory, an instance as it opens", privateMb() - before);
    NordVstProcessor& p = *all.front();
    p.setStateInformation(block.getData(), int(block.getSize()));
    const double one = privateMb();
    result("memory, one with the project", one - before);
    for (int l = 0; l < 2; ++l) p.clearPiano(l);
    result("memory, freed with its two pianos", one - privateMb());   // what the recent piano keeps is not in it
    p.setStateInformation(block.getData(), int(block.getSize()));
    const double again = privateMb();
    for (int i = 0; i < 3; ++i) {
        add();
        all.back()->setStateInformation(block.getData(), int(block.getSize()));
    }
    const double four = privateMb();
    result("memory, four with the project", four - before);
    result("memory, each further one", (four - again) / 3.0);
    const juce::Image device(juce::Image::ARGB, 8, 8, true);   // the first image makes JUCE's Direct3D devices
    result("memory, the graphics device", privateMb() - four);
    std::vector<std::unique_ptr<TimedEditor>> open;
    for (const char* what : {"memory, a window and its device", "memory, with a second window beside it"}) {
        open.push_back(std::make_unique<TimedEditor>(*all[open.size()]));
        open.back()->show();
        open.back()->paintedAfter(0.0, true);
        pump(kCacheGone);
        result(what, privateMb() - four);
    }
    open.clear();
    pump(kCacheGone);
    result("memory, left by both windows once closed", privateMb() - four);
}

void change(int run, const juce::File& patches) {
    NordVstProcessor p;
    p.setPatchFolder(patches);
    p.prepareToPlay(kRate, kBlock);
    const auto library = NordVstProcessor::scanPatches(patches);
    std::vector<juce::File> programs;
    for (const auto& bank : library[0].of(nordvst::ns4::PatchKind::program))
        for (const auto& slot : bank)
            if (!slot.empty()) programs.emplace_back(slot.wstring().c_str());
    p.loadProgram(programs[std::size_t(run * 37) % programs.size()]);
    TimedEditor e(p);
    e.show();
    e.paintedAfter(0.0, true);
    pump(4000);   // the heads read
    Audio audio(p);
    // the rack keeps its proportions in the window, which the screen may have made lower than it asked
    const float w = float(e.getWidth()), h = float(e.getHeight()), k = std::min(w / rack::kRackWidth, h / rack::kRackHeight);
    const juce::Point<float> corner((w - k * rack::kRackWidth) / 2, (h - k * rack::kRackHeight) / 2);
    const auto onwards = [&](bool bank) {   // PAGE's right key, or BANK's right arrow printed under it
        for (const auto& a : rack::kKeyArrows)
            if (a.shift == bank && rack::kButtons[a.button].action == rack::Button::pageOn) return corner + juce::Point<float>(a.x * k, a.y * k);
        return juce::Point<float>();
    };
    click(e, e.menuParts().list.getCentre());   // the programs' list stays open: PAGE and BANK walk it
    for (const std::string how : {"LIST", "PAGE", "BANK"}) {
        pump(500);
        chill();
        const auto at = how == "LIST" ? e.menuParts().down.getCentre() : onwards(how == "BANK");
        e.paints.clear();
        const double from = nowMs();
        double named = 0.0, landed = 0.0;
        {
            const Phase ph("change");
            click(e, at);
            if (!p.opening()) return (void)std::printf("the %s click opened nothing\n", how.c_str());
            while (p.opening() && nowMs() - from < 60000.0) {
                pump(1);
                if (named == 0.0 && !e.paints.empty()) named = e.paints.front().to;
            }
            landed = nowMs();
        }
        if (named == 0.0) named = e.paintedAfter(from, false);
        const double heard = audio.play();
        result(how + ", the name on screen", named - from);
        result(how + ", the sounds in", landed - from);
        result(how + ", a key pressed then is heard after", heard != 0.0 ? heard - landed : -1.0);
        std::printf("  %s: %s, pianos '%s' '%s', samples '%s' '%s' '%s'\n", how.c_str(), p.programFile().getFileName().toRawUTF8(),
                    p.pianoName(0).toRawUTF8(), p.pianoName(1).toRawUTF8(), p.loadedName(0).toRawUTF8(), p.loadedName(1).toRawUTF8(), p.loadedName(2).toRawUTF8());
    }
}

// From an openLater of `program`, as a LIST step makes it without the window, to the keys first heard once
// its sounds are in, in real time on a thread of the highest priority. The keys are struck again every 8 blocks
// until heard, so a stroke still loading at one strike is heard at a later one. Then 3 s more, to count the
// blocks the loading spoiled: dropped by the swap lock, or rendered slower than they play.
void first(const juce::File& program) {
    NordVstProcessor p;
    p.prepareToPlay(kRate, kBlock);
    pump(500);
    if (cold)   // the whole sound folder, its piano folder included, out of Windows' file cache
        for (const auto& e : juce::RangedDirectoryIterator(NordVstProcessor::defaultPatchFolder(), true, "*", juce::File::findFiles)) {
            const HANDLE h = CreateFileW(e.getFile().getFullPathName().toWideCharPointer(), GENERIC_READ,
                                         FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING, nullptr);
            if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
        }
    constexpr double period = 1000.0 * kBlock / kRate;
    std::atomic<double> in{0.0}, heard{0.0}, slowest{0.0};
    std::atomic<int> slow{0};
    const auto dropped = p.blocksDropped();
    std::jthread audio([&](std::stop_token stop) {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
        timeBeginPeriod(1);
        juce::AudioBuffer<float> out(2, kBlock);
        double next = nowMs();
        for (int block = 0; !stop.stop_requested(); ++block) {
            juce::MidiBuffer midi;
            if (in != 0.0 && heard == 0.0 && block % 8 == 0) {
                midi = keys(false);
                midi.addEvents(keys(true), 0, -1, 0);
            }
            out.clear();
            const double t0 = nowMs();
            p.processBlock(out, midi);
            const double took = nowMs() - t0;
            slowest = std::max(slowest.load(), took);
            if (took > period) ++slow;
            if (in != 0.0 && heard == 0.0 && out.getMagnitude(0, kBlock) >= kHeard) heard = nowMs();
            next += period;
            while (nowMs() < next) Sleep(next - nowMs() > 2.0 ? 1 : 0);
        }
        timeEndPeriod(1);
    });
    const double from = nowMs();
    p.openLater(program, [&](bool) { in = nowMs(); });
    while (heard == 0.0 && nowMs() - from < 20000.0) pump(1);
    const double end = nowMs() + 3000.0;
    while (nowMs() < end) pump(10);
    audio.request_stop();
    audio.join();
    result("sounds in", in != 0.0 ? in - from : -1.0);
    result("first heard", heard != 0.0 ? heard - from : -1.0);
    result("blocks dropped", double(p.blocksDropped() - dropped));
    result("blocks slower than they play", double(slow.load()));
    result("slowest block", slowest);
    std::printf("  %s: pianos '%s' '%s', samples '%s' '%s' '%s'\n", program.getFileName().toRawUTF8(), p.pianoName(0).toRawUTF8(),
                p.pianoName(1).toRawUTF8(), p.loadedName(0).toRawUTF8(), p.loadedName(1).toRawUTF8(), p.loadedName(2).toRawUTF8());
}

// --- through the VST3 ---------------------------------------------------------------

struct Host {
    juce::VST3PluginFormat format;
    std::unique_ptr<juce::AudioPluginInstance> make(const juce::File& description) {
        juce::PluginDescription d;
        d.loadFromXml(*juce::parseXML(description));
        juce::String error;
        auto p = format.createInstanceFromDescription(d, kRate, kBlock, error);
        if (p == nullptr) std::printf("no instance: %s\n", error.toRawUTF8());
        else p->enableAllBuses(), p->prepareToPlay(kRate, kBlock);
        return p;
    }
    // The plugin's own state in the shape JUCE's host takes: the component's, in base 64.
    static juce::MemoryBlock wrapped(const juce::MemoryBlock& state) {
        juce::XmlElement xml("VST3PluginState");
        xml.createNewChildElement("IComponent")->addTextElement(state.toBase64Encoding());
        juce::MemoryBlock out;
        juce::AudioProcessor::copyXmlToBinary(xml, out);
        return out;
    }
};

void hosted(const juce::File& description, const juce::File& state) {
    Host host;
    const auto block = Host::wrapped(read(state));
    const double before = privateMb();
    chill();
    std::unique_ptr<juce::AudioPluginInstance> one;
    timed("VST3 create, first", [&] { one = host.make(description); });
    if (one == nullptr) return;
    chill();
    timed("VST3 recall, state set", [&] { one->setStateInformation(block.getData(), int(block.getSize())); });
    result("VST3 recall, a key's first sound after it", firstSound(*one));
    result("VST3 memory, one with the project", privateMb() - before);
    std::vector<std::unique_ptr<juce::AudioPluginInstance>> more;
    timed("VST3 create, second", [&] { more.push_back(host.make(description)); });
    while (more.size() < 3) more.push_back(host.make(description));
    for (auto& p : more) p->setStateInformation(block.getData(), int(block.getSize()));
    const double four = privateMb();
    result("VST3 memory, four with the project", four - before);
    chill();
    for (const std::string which : {"first", "second"}) {
        const double from = nowMs();
        std::unique_ptr<juce::AudioProcessorEditor> e;
        timed(which == "first" ? "VST3 editor first, created" : "VST3 editor second, created", [&] { e.reset(one->createEditorIfNeeded()); });
        e->addToDesktop(juce::ComponentPeer::windowHasTitleBar);
        e->setVisible(true);
        result("VST3 editor " + which + ", attached", nowMs() - from);
        pump(6000);
        if (which == "first") result("VST3 memory, its window open", privateMb() - four);
        e.reset();
        pump(kCacheGone);
    }
}

// --- every run ------------------------------------------------------------------------

// The share of every core busy since the last call, this tool's own work in it.
double busy() {
    static ULONGLONG idle0 = 0, total0 = 0;
    FILETIME i, k, u;
    GetSystemTimes(&i, &k, &u);
    const auto all = [](const FILETIME& f) { return (ULONGLONG(f.dwHighDateTime) << 32) | f.dwLowDateTime; };
    const ULONGLONG idle = all(i), total = all(k) + all(u);
    const double share = total == total0 ? 0.0 : 100.0 * (1.0 - double(idle - idle0) / double(total - total0));
    idle0 = idle, total0 = total;
    return share;
}

int parent(int runs, const juce::File& vst3, const juce::File& program, const juce::String& only, bool profile) {
    const auto library = NordVstProcessor::scanPatches({});
    if (NordVstProcessor::availableSamples().isEmpty() || NordVstProcessor::availablePianos().isEmpty() || library.empty())
        return std::printf("content/samples, content/piano and the factory programs are needed\n"), 1;
    const TempFolder temp("nordvst_wait_bench");
    const juce::File folder(temp.path.wstring().c_str());
    folder.createDirectory();
    juce::File description;
    if (vst3 != juce::File()) {
        juce::OwnedArray<juce::PluginDescription> found;
        juce::VST3PluginFormat().findAllTypesForFile(found, vst3.getFullPathName());
        if (found.isEmpty()) return std::printf("no plugin in %s\n", vst3.getFullPathName().toRawUTF8()), 1;
        description = folder.getChildFile("plugin.xml");
        found.getFirst()->createXml()->writeTo(description);
    }
    std::vector<std::string> order;
    std::map<std::string, std::vector<double>> all;
    busy();
    for (const juce::String what : {"create", "editor", "parts", "recall", "memory", "change", "first", "hosted"}) {
        if ((what == "hosted" && description == juce::File()) || (what == "first" && program == juce::File())
            || (only.isNotEmpty() && only != what))
            continue;
        std::vector<double> load;
        for (int run = 0; run < runs; ++run) {
            const auto state = what == "first" ? program : folder.getChildFile("project" + juce::String(run));
            if (!state.existsAsFile()) {
                NordVstProcessor p;
                fillProject(p, run);
                juce::MemoryBlock block;
                p.getStateInformation(block);
                state.replaceWithData(block.getData(), block.getSize());
            }
            busy();
            juce::ChildProcess child;
            juce::StringArray args{juce::File::getSpecialLocation(juce::File::currentExecutableFile).getFullPathName(),
                                   "--child", what, juce::String(run), state.getFullPathName(), description.getFullPathName()};
            if (!cold) args.add("--warm");
            if (profile) args.add("--profile");
            child.start(args);
            const auto said = child.readAllProcessOutput();
            load.push_back(busy());
            for (const auto& line : juce::StringArray::fromLines(said)) {
                if (!line.startsWith("= ")) {
                    if (line.isNotEmpty()) std::printf("%s\n", line.toRawUTF8());
                    continue;
                }
                const auto name = line.substring(2).upToFirstOccurrenceOf("\t", false, false).toStdString();
                if (!all.contains(name)) order.push_back(name);
                all[name].push_back(line.fromFirstOccurrenceOf("\t", false, false).getDoubleValue());
            }
            if (child.getExitCode() != 0) std::printf("%s, run %d: exit %u\n", what.toRawUTF8(), run, unsigned(child.getExitCode()));
        }
        std::sort(load.begin(), load.end());
        std::printf("%s: the machine %.0f %% busy, %.0f at most\n", what.toRawUTF8(), load[load.size() / 2], load.back());
        std::fflush(stdout);
    }
    if (order.empty()) return std::printf("nothing measured\n"), 1;
    std::printf("\n%-50s %5s %10s %10s %10s\n", "ms, MB for the memory", "runs", "median", "least", "worst");
    for (const auto& name : order) {
        auto v = all[name];
        std::string each;
        for (const double x : v) each += " " + juce::String(x, 1).toStdString();
        std::sort(v.begin(), v.end());
        const double median = 0.5 * (v[(v.size() - 1) / 2] + v[v.size() / 2]);
        std::printf("%-50s %5zu %10.1f %10.1f %10.1f  %s\n", name.c_str(), v.size(), median, v.front(), v.back(), each.c_str());
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    juce::StringArray args(argv + 1, argc - 1);
    cold = !args.contains("--warm");
    const bool profile = args.contains("--profile");
    const auto option = [&](const char* name) { const int i = args.indexOf(name); return i >= 0 ? args[i + 1] : juce::String(); };
    if (args[0] != "--child") {
        const auto vst3 = option("--vst3");
        return parent(option("--runs").isEmpty() ? 10 : std::max(1, option("--runs").getIntValue()),
                      vst3.isEmpty() ? juce::File() : juce::File::getCurrentWorkingDirectory().getChildFile(vst3),
                      option("--program").isEmpty() ? juce::File() : juce::File::getCurrentWorkingDirectory().getChildFile(option("--program")),
                      option("--only"), profile);
    }
    Profiler profiler;
    if (profile) profiler.start();
    const auto what = args[1];
    const int run = args[2].getIntValue();
    const juce::File state(args[3]);
    if (what == "create") create();
    else if (what == "editor") editor();
    else if (what == "parts") parts();
    else if (what == "recall") recall(state);
    else if (what == "memory") memory(state);
    else if (what == "change") change(run, state.getParentDirectory().getChildFile("patches"));
    else if (what == "first") first(state);
    else hosted(juce::File(args[4]), state);
    if (profile) profiler.report();
    std::fflush(stdout);
    return 0;
}
