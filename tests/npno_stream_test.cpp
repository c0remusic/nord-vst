// Holds the streamed piano (npno/stream.hpp) to the same piano decoded whole,
// word for word, and holds its audio-thread side to never waiting and never
// allocating. Piano-streaming ticket 01.
//
//   1. Identity: a held chord (through the head, the streamed span and the
//      loop) and fast repeated notes with their key-off strokes, rendered at
//      48 kHz in real time by a Player on the whole piano and by one on the
//      streamed piano: the two outputs must be equal float for float, with no
//      voice late. Known-bad first: the same render with the streamer stalled
//      must differ and count late voices, or the comparison is not looking at
//      the streamed frames. And offline (a bounce), rendered as fast as the
//      CPU goes, the voices wait for the streamer and the outputs still agree.
//   2. No allocation on the audio thread: operator new counts calls made while
//      the audio side runs (render, note-on, note-off). Known-bad first: one
//      allocation inside that span must be counted.
//   3. No waiting on the audio thread: with the streamer's disk 500 ms per
//      page, the slowest block still renders in a few milliseconds. Known-bad
//      first: a stream whose read takes a lock another thread holds must be
//      caught by the same timing.
//   4. Late voices under stress: every voice struck at once and held, the
//      disk slowed per page. Zero late at no delay and at 250 us a page (above
//      the worst unbuffered read measured on this machine, 229 us); counted,
//      not zero, at 2 ms a page.
//   5. Open: every played stroke's head, decoded on several threads, equals
//      the start of the whole decode.
//   6. A note before its stroke is decoded (post-v1 ticket 01): with the
//      decoders not started, a chord and its key-ups are silent, counted as early,
//      read no frame and allocate nothing; once they run, the strokes asked
//      for are decoded before the rest of the piano. Known-bad, seen once by
//      hand: the Player without its `ready` check counts no early note, and
//      decoders deaf to the notes' asking hear the chord only once all is in.
//
// Usage:
//     npno_stream_test <piano.npno>

#include "../source/npno/stream.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <new>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
// The renders run where a host runs its audio: above every ordinary thread, or a
// busy machine preempts the "audio thread" itself and the timings say nothing.
extern "C" __declspec(dllimport) void* __stdcall GetCurrentThread();
#endif

// --- allocations on the audio side ---------------------------------------------

namespace {
thread_local bool inAudio = false;
std::atomic<std::size_t> audioAllocations{0};
}  // namespace

void* operator new(std::size_t n) {
    if (inAudio) audioAllocations.fetch_add(1);
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {

using namespace nordvst;
using Clock = std::chrono::steady_clock;

constexpr double kRate = 48000.0;
constexpr std::size_t kBlock = 512;

struct Event {
    double at;  // seconds
    int note;
    int velocity;  // 0: note-off
};

struct Render {
    std::vector<float> left, right;
    double worstBlockMs = 0.0;
    double meanBlockMs = 0.0;
};

// `events` into `player` over `seconds`, a block at a time, each block no
// earlier than its time when `paced`: the streamer gets the time it gets in a
// host. Everything the audio thread would do runs inside `inAudio`.
Render render(nsmp::Player& player, const std::vector<Event>& events, double seconds, bool paced) {
    Render out;
    const auto total = std::size_t(seconds * kRate);
    out.left.assign(total + kBlock, 0.0f);
    out.right.assign(total + kBlock, 0.0f);
    std::size_t next = 0;
    const auto t0 = Clock::now();
    for (std::size_t at = 0; at < total; at += kBlock) {
        if (paced)
            std::this_thread::sleep_until(t0 + std::chrono::duration<double>(double(at) / kRate));
        const auto b0 = Clock::now();
        inAudio = true;
        while (next < events.size() && events[next].at * kRate < double(at + kBlock)) {
            const auto& e = events[next++];
            if (e.velocity > 0) player.noteOn(e.note, e.velocity);
            else player.noteOff(e.note);
        }
        player.render(out.left.data() + at, out.right.data() + at, kBlock);
        inAudio = false;
        const double ms = std::chrono::duration<double, std::milli>(Clock::now() - b0).count();
        out.worstBlockMs = std::max(out.worstBlockMs, ms);
        out.meanBlockMs += ms;
    }
    out.meanBlockMs /= double((total + kBlock - 1) / kBlock);
    return out;
}

// A chord held 8 s — through the head, the streamed span and into the loop —
// and, from 1 s, one key struck every 60 ms for 2 s, released 40 ms after each
// strike so its key-off strokes play, at changing velocities.
std::vector<Event> scenario() {
    std::vector<Event> e;
    for (int note : {48, 52, 55, 60, 64, 67}) e.push_back({0.0, note, 90});
    for (int k = 0; k < 33; ++k) {
        const double t = 1.0 + 0.06 * k;
        e.push_back({t, 72, 40 + (k * 17) % 81});
        e.push_back({t + 0.04, 72, 0});
    }
    for (int note : {48, 52, 55, 60, 64, 67}) e.push_back({8.0, note, 0});
    std::stable_sort(e.begin(), e.end(), [](const Event& a, const Event& b) { return a.at < b.at; });
    return e;
}

// Where two renders first differ, or -1.
long long firstDifference(const Render& a, const Render& b) {
    for (std::size_t i = 0; i < a.left.size(); ++i)
        if (std::memcmp(&a.left[i], &b.left[i], sizeof(float)) != 0
            || std::memcmp(&a.right[i], &b.right[i], sizeof(float)) != 0)
            return (long long)i;
    return -1;
}

// A stream that takes a lock before every read: what the timing check must
// catch when another thread holds it.
struct LockingStream final : nsmp::StrokeStream {
    nsmp::StrokeStream& inner;
    std::mutex& lock;
    LockingStream(nsmp::StrokeStream& s, std::mutex& m) : inner(s), lock(m) {}
    bool ready(int stroke) override { return inner.ready(stroke); }
    std::size_t frames(int stroke) const override { return inner.frames(stroke); }
    void start(std::size_t voice, int stroke) override { inner.start(voice, stroke); }
    bool read(std::size_t voice, double position, float& l, float& r) override {
        std::lock_guard<std::mutex> guard(lock);
        return inner.read(voice, position, l, r);
    }
};

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: npno_stream_test <piano.npno>\n");
        return 2;
    }
#ifdef _WIN32
    SetThreadPriority(GetCurrentThread(), 15);  // THREAD_PRIORITY_TIME_CRITICAL
#endif
    int failures = 0;
    auto fail = [&](const std::string& what) {
        std::fprintf(stderr, "FAIL  %s\n", what.c_str());
        ++failures;
    };

    std::vector<std::uint8_t> bytes;
    {
        std::ifstream in(argv[1], std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    const auto whole = npno::loadInstrument(npno::Bytes(bytes));
    bytes = {};
    // --- 6. a note before its stroke is decoded ------------------------------------
    {
        auto early = npno::StreamedPiano::open(argv[1], npno::kHeadPages, false);
        if (!early) {
            std::fprintf(stderr, "cannot load %s\n", argv[1]);
            return 2;
        }
        nsmp::Player p;
        p.prepare(kRate, kBlock);
        p.setInstrument(&early->instrument(), early.get());
        std::vector<Event> chord;
        for (int note : {48, 52, 55, 60, 64, 67}) chord.push_back({0.0, note, 1});
        for (int note : {48, 52, 55, 60, 64, 67}) chord.push_back({0.05, note, 0});
        audioAllocations = 0;
        const auto r = render(p, chord, 0.2, true);
        const bool silent = std::all_of(r.left.begin(), r.left.end(), [](float x) { return x == 0.0f; })
                            && std::all_of(r.right.begin(), r.right.end(), [](float x) { return x == 0.0f; });
        std::printf("decoders not started: chord %s, %zu early notes, %zu late voices, %zu allocations on the audio side\n",
                    silent ? "silent" : "heard", early->earlyNotes(), early->lateVoices(), audioAllocations.load());
        if (!silent) fail("a chord sounded before any stroke was decoded");
        if (early->earlyNotes() == 0) fail("notes before their strokes were not counted as early");
        if (early->lateVoices()) fail("a voice read a stroke not decoded yet");
        if (audioAllocations.load()) fail("the audio side allocated");

        // Struck again every millisecond once the decoders run, until no note of it is early: the
        // decoders took its strokes first, so few others are decoded by then. In the order alone,
        // loudest layers first, a chord at velocity 1 waits for most of the piano.
        if (!early->startDecoding()) {
            std::fprintf(stderr, "no decoder started\n");
            return 2;
        }
        const auto from = Clock::now();
        std::size_t then = 0;
        bool heard = false;
        while (!early->loaded()) {
            const auto before = early->earlyNotes();
            const auto again = render(p, chord, 0.002, false);
            if (early->earlyNotes() == before) {
                then = early->decoded();
                heard = std::any_of(again.left.begin(), again.left.end(), [](float x) { return x != 0.0f; });
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        const double ms = std::chrono::duration<double, std::milli>(Clock::now() - from).count();
        early->waitLoaded();
        const double all = std::chrono::duration<double, std::milli>(Clock::now() - from).count();
        std::printf("decoders running: whole chord %s after %.0f ms, %zu of %zu strokes decoded then; whole piano "
                    "in after %.0f ms\n", heard ? "heard" : "not heard", ms, then, early->played(), all);
        if (!heard || then * 4 > early->played()) fail("the strokes a chord asked for were not decoded first");
    }

    auto piano = npno::StreamedPiano::open(argv[1]);
    if (!whole.ok || !piano || !piano->instrument().ok) {
        std::fprintf(stderr, "cannot load %s\n", argv[1]);
        return 2;
    }
    piano->waitLoaded();

    // --- 5. heads decoded in parallel ------------------------------------------------
    {
        std::size_t heads = 0, bad = 0;
        const auto& got = piano->instrument().strokes;
        for (std::size_t i = 0; i < got.size(); ++i) {
            if (!got[i].ok) continue;
            ++heads;
            for (std::size_t c = 0; c < got[i].audio.channels.size(); ++c) {
                const auto& head = got[i].audio.channels[c];
                const auto& all = whole.strokes[i].audio.channels[c];
                bad += head.size() > all.size() || !std::equal(head.begin(), head.end(), all.begin());
            }
        }
        std::printf("heads: %zu played strokes, %zu differ from the whole decode\n", heads, bad);
        if (heads == 0 || bad) fail("a streamed head departs from the whole decode");
    }

    auto player = [&](bool streamed, nsmp::StrokeStream* stream = nullptr) {
        auto p = std::make_unique<nsmp::Player>();
        p->prepare(kRate, kBlock);
        if (streamed) p->setInstrument(&piano->instrument(), stream ? stream : piano.get());
        else p->setInstrument(&whole);
        return p;
    };

    // --- 2. allocation counter, known-bad first ---------------------------------
    inAudio = true;
    { std::vector<int> v(1); }
    inAudio = false;
    if (audioAllocations.exchange(0) != 1) fail("an allocation on the audio side was not counted");

    // --- 1. identity, known-bad first ---------------------------------------
    const auto events = scenario();
    const auto reference = render(*player(false), events, 9.0, false);
    {
        piano->setStalled(true);
        const auto late0 = piano->lateVoices();
        const auto bad = render(*player(true), events, 1.0, true);
        piano->setStalled(false);
        Render cut = reference;
        cut.left.resize(bad.left.size());
        cut.right.resize(bad.right.size());
        const auto at = firstDifference(cut, bad);
        const auto late = piano->lateVoices() - late0;
        std::printf("stalled streamer: first difference at frame %lld, %zu late voices\n", at, late);
        if (at < 0 || late == 0) fail("a stalled streamer went unnoticed by the comparison");
    }
    {
        const auto late0 = piano->lateVoices();
        audioAllocations = 0;
        const auto got = render(*player(true), events, 9.0, true);
        const auto at = firstDifference(reference, got);
        const auto late = piano->lateVoices() - late0;
        std::printf("held chord and repeated notes: first difference %lld, %zu late voices, "
                    "%zu allocations on the audio side, slowest block %.3f ms\n",
                    at, late, audioAllocations.load(), got.worstBlockMs);
        if (at >= 0) fail("streamed render differs from the whole piano at frame " + std::to_string(at));
        if (late) fail("voices late in normal conditions");
        if (audioAllocations.load()) fail("the audio side allocated");
    }
    {
        // Offline, as fast as the CPU goes: the voices wait for the streamer
        // and the render is still the whole piano's. Without `setOffline` the
        // same render ends voices late (the stalled run above).
        piano->setOffline(true);
        const auto late0 = piano->lateVoices();
        const auto got = render(*player(true), events, 9.0, false);
        piano->setOffline(false);
        const auto at = firstDifference(reference, got);
        std::printf("offline, unpaced: first difference %lld, %zu late voices\n", at,
                    piano->lateVoices() - late0);
        if (at >= 0 || piano->lateVoices() != late0) fail("an offline render differs from the whole piano");
    }

    // --- 3. no waiting, known-bad first -------------------------------------------
    // Every voice struck at once and held, so each reaches the end of its head.
    std::vector<Event> all;
    for (int k = 0; k < int(nsmp::kMaxVoices); ++k) all.push_back({0.0, 36 + k, 100});
    {
        std::mutex lock;
        LockingStream locking(*piano, lock);
        std::atomic<bool> holding{false};
        std::thread holder([&] {
            std::lock_guard<std::mutex> guard(lock);
            holding = true;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        });
        while (!holding) std::this_thread::yield();
        const auto r = render(*player(true, &locking), all, 0.5, true);
        holder.join();
        std::printf("locking stream: slowest block %.1f ms\n", r.worstBlockMs);
        if (r.worstBlockMs < 50.0) fail("a read waiting on a lock was not seen by the timing");
    }
    {
        piano->setReadDelay(std::chrono::milliseconds(500));
        audioAllocations = 0;
        const auto r = render(*player(true), all, 1.0, true);
        piano->setReadDelay(std::chrono::microseconds(0));
        std::printf("disk at 500 ms a page: slowest block %.3f ms, %zu allocations on the audio side\n",
                    r.worstBlockMs, audioAllocations.load());
        if (r.worstBlockMs > 5.0) fail("a block waited on the streamer");
        if (audioAllocations.load()) fail("the audio side allocated");
        // let the streamer finish the page it is sleeping on
        std::this_thread::sleep_for(std::chrono::milliseconds(600));
    }

    // --- 4. late voices under stress ------------------------------------------------
    {
        const auto r = render(*player(false), all, 3.0, true);
        std::printf("%zu voices held 3 s, whole piano: block %.3f ms mean, %.3f ms slowest\n",
                    nsmp::kMaxVoices, r.meanBlockMs, r.worstBlockMs);
    }
    for (const int delay : {0, 250, 2000}) {
        piano->setReadDelay(std::chrono::microseconds(delay));
        const auto late0 = piano->lateVoices();
        const auto r = render(*player(true), all, 3.0, true);
        const auto late = piano->lateVoices() - late0;
        std::printf("%zu voices held 3 s, disk +%d us a page: %zu late voices, block %.3f ms mean, "
                    "%.3f ms slowest\n",
                    nsmp::kMaxVoices, delay, late, r.meanBlockMs, r.worstBlockMs);
        if (delay <= 250 && late) fail("voices late at " + std::to_string(delay) + " us a page");
        if (delay > 250 && !late) fail("no voice late at 2 ms a page: the counter is not counting");
    }
    piano->setReadDelay(std::chrono::microseconds(0));

    std::printf("%s\n", failures ? "FAIL" : "ok");
    return failures ? 1 : 0;
}
