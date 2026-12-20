// A .npno piano played from disk.
//
// npno.hpp decodes a whole piano into memory: 762 MB for the largest. This
// keeps only what a voice cannot wait for — the first `headPages` pages of
// every stroke a zone plays, and each sustain stroke's loop — and decodes the
// rest from the file, page by page with npno.hpp's own codec, on a thread of
// its own while the note plays, into one ring per voice. The choices and the
// measurements behind them: .scratch/piano-streaming/issues/
// 01-stream-npno-pianos-from-disk.md, section "Design".
//
// Threads. `open` and the destructor: any thread but the audio one. The
// StrokeStream calls (`frames`, `start`, `read`): the audio thread, through
// one nsmp::Player; they touch only atomics, the rings and what `open` built,
// so they never wait and never allocate. The streamer: its own thread, the
// only one that reads the file once `open` has returned.
//
// Per voice, a single-producer single-consumer hand-off:
//   - `start` publishes the stroke and a new generation;
//   - the streamer publishes how far it has written, tagged with the
//     generation it wrote for, so a voice never reads frames streamed for the
//     stroke its slot played before;
//   - `read` publishes the oldest frame the voice may still need, below which
//     the streamer may write again.

#ifndef NORDVST_NPNO_STREAM_HPP
#define NORDVST_NPNO_STREAM_HPP

#include "npno.hpp"
#include "../nsmp/player.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <system_error>
#include <thread>
#include <vector>

#ifdef _WIN32
// kernel32's own declaration, as synth/group_pool.h declares it, so the plugin's
// headers stay free of windows.h.
extern "C" __declspec(dllimport) int __stdcall SetThreadPriority(void* thread, int priority);
#endif

namespace nordvst::npno {

inline constexpr int kHeadPages = 4;
inline constexpr std::size_t kRingFrames = 32768;  // a power of two

class StreamedPiano final : public nsmp::StrokeStream {
public:
    // The piano in `path` with its heads and loops decoded and its streamer
    // running; null when the file is not a piano this reads, or when
    // `cancelled`, asked between strokes, says the caller no longer wants it.
    // Decodes every played stroke once, as loadInstrument does, on several
    // threads (each stroke on its own: the output does not depend on how
    // they are shared out), and keeps only its head and its loop.
    static std::unique_ptr<StreamedPiano> open(const std::filesystem::path& path,
                                               int headPages = kHeadPages,
                                               const std::function<bool()>& cancelled = {}) {
        std::vector<std::uint8_t> bytes;
        {
            std::ifstream in(path, std::ios::binary | std::ios::ate);
            const auto size = in.tellg();
            if (!in || size < 0) return nullptr;
            bytes.resize(std::size_t(size));
            in.seekg(0);
            if (!in.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(bytes.size()))) return nullptr;
        }
        const Bytes data(bytes);
        const auto h = parseHeader(data);
        if (!h.ok || headPages < 1) return nullptr;

        std::unique_ptr<StreamedPiano> p(new StreamedPiano);
        p->file_.open(path, std::ios::binary);
        if (!p->file_) return nullptr;
        p->inst_ = layout(h);
        p->channels_ = h.channels;
        p->strokes_.resize(h.records.size());
        const auto played = playedStrokes(p->inst_);

        const auto ch = std::size_t(h.channels);
        std::atomic<std::size_t> next{0};
        std::atomic<bool> stop{false};
        // Takes strokes off `next` until none is left, or the caller stops
        // wanting them. A stroke that throws (out of memory) fails the open,
        // on whichever thread it ran.
        const auto work = [&] {
            try {
                Page page;
                for (std::size_t n; (n = next++) < p->inst_.strokes.size();) {
                    if (stop || (cancelled && cancelled())) {
                        stop = true;
                        return;
                    }
                    decodeStroke(*p, p->inst_.strokes[n], data, h, played, headPages, page);
                }
            } catch (...) {
                stop = true;
            }
        };
        std::vector<std::thread> helpers;
        try {
            for (unsigned k = 1; k < std::thread::hardware_concurrency(); ++k) helpers.emplace_back(work);
        } catch (const std::system_error&) {
            // fewer helpers: the ones started and this thread still decode every stroke
        }
        work();
        for (auto& t : helpers) t.join();
        if (stop) return nullptr;

        for (auto& slot : p->slots_)
            for (std::size_t c = 0; c < ch; ++c) slot.ring[c].assign(kRingFrames, 0);
        p->bytes_.resize(kPage * ch);
        for (std::size_t c = 0; c < ch; ++c) p->page_[c].reserve(kMaxPageFrames);
        p->streamer_ = std::thread([raw = p.get()] { raw->run(); });
#ifdef _WIN32
        // Above ordinary threads, below the host's audio. One spinning thread
        // per core at normal priority made a 64-voice burst at +250 us a page
        // go 64 of 64 late without it, 0 or 1 with it (see the ticket).
        SetThreadPriority(p->streamer_.native_handle(), 2);  // THREAD_PRIORITY_HIGHEST
#endif
        return p;
    }

    ~StreamedPiano() override {
        quit_ = true;
        if (streamer_.joinable()) streamer_.join();  // not started when `open` failed
    }

    StreamedPiano(const StreamedPiano&) = delete;
    StreamedPiano& operator=(const StreamedPiano&) = delete;

    // The strokes hold their heads; the zones are loadInstrument's.
    [[nodiscard]] const nsmp::Instrument& instrument() const { return inst_; }

    [[nodiscard]] std::size_t frames(int stroke) const override {
        return strokes_[std::size_t(stroke)].frames;
    }

    void start(std::size_t voice, int stroke) override {
        auto& s = slots_[voice];
        s.needed.store(strokes_[std::size_t(stroke)].headFrames, std::memory_order_relaxed);
        s.stroke.store(stroke, std::memory_order_relaxed);
        s.generation.store(++s.generationPlaying, std::memory_order_release);
    }

    // Playback::read, with frames from the head, the resident loop or the
    // ring. A frame the streamer has not written yet ends the voice and is counted: in real time the voice neither waits nor
    // plays what the ring held before. Offline (`setOffline`) it waits for
    // the frame, up to 2 s.
    bool read(std::size_t voice, double position, float& l, float& r) override {
        if (readNow(voice, position, l, r)) return true;
        if (offline_.load(std::memory_order_relaxed))
            for (const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
                 std::chrono::steady_clock::now() < until;) {
                std::this_thread::yield();
                if (readNow(voice, position, l, r)) return true;
            }
        late_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    // Voices ended because a frame was not ready.
    [[nodiscard]] std::size_t lateVoices() const { return late_.load(std::memory_order_relaxed); }

    // A host rendering faster than real time (a bounce): `read` may then wait
    // for the streamer, since nothing is listening live.
    void setOffline(bool offline) { offline_ = offline; }

    // Test seams: a disk this much slower per page, and a streamer that stops.
    void setReadDelay(std::chrono::microseconds delay) { readDelay_ = delay.count(); }
    void setStalled(bool stalled) { stalled_ = stalled; }

private:
    // One played stroke `s`, decoded whole from `data`: its head into `s`,
    // its loop and where the streamer resumes into `p`'s own record of it.
    // Touches only what belongs to `s`, so strokes decode in parallel.
    static void decodeStroke(StreamedPiano& p, nsmp::Stroke& s, const Bytes& data, const Header& h,
                             const std::vector<bool>& played, int headPages, Page& page) {
        const auto ch = std::size_t(h.channels);
        const auto i = std::size_t(s.index);
        const auto& rec = h.records[i];
        if (!played[i]) return;
        const auto whole = decodeRecord(data, h.channels, rec);
        if (!decodedWhole(whole, rec)) return;

        // The head, and the history the page after it starts from. The
        // whole decode above has already checked these pages.
        auto& st = p.strokes_[i];
        st.frames = rec.frames;
        st.offset = rec.offset;
        st.hist = rec.history;
        st.resumePage = std::min(headPages, rec.pages);
        std::size_t head = 0;
        for (int q = 0; q < st.resumePage; ++q) {
            decodePage(data.data() + rec.offset + std::size_t(q) * kPage * ch, h.channels, st.hist, page);
            head += page[0].size() - (q ? kOverlap : 0);
        }
        st.headFrames = std::min<std::size_t>(head, rec.frames);
        // A loop stays resident from the frame before it to the stroke's
        // end, so every frame its Hermite reads can touch is here, however
        // short the loop (2 MB past the loops on the largest piano); a
        // one-shot stroke streams to its end.
        st.tailStart = s.oneShot ? rec.frames : std::size_t(std::max<std::ptrdiff_t>(s.loopStart - 1, 0));
        st.tail.resize(ch);
        s.pages = pageAttenuations(data, h.channels, rec);
        s.audio.channels.resize(ch);
        for (std::size_t c = 0; c < ch; ++c) {
            s.audio.channels[c].assign(whole[c].begin(), whole[c].begin() + std::ptrdiff_t(st.headFrames));
            st.tail[c].assign(whole[c].begin() + std::ptrdiff_t(st.tailStart), whole[c].end());
        }
        s.ok = true;
    }

    // `read` without waiting: false when a frame is not ready yet.
    bool readNow(std::size_t voice, double position, float& l, float& r) {
        auto& s = slots_[voice];
        const auto stroke = std::size_t(s.stroke.load(std::memory_order_relaxed));
        const auto& st = strokes_[stroke];
        const auto& head = inst_.strokes[stroke].audio.channels;
        const std::uint64_t w = s.written.load(std::memory_order_acquire);
        const std::size_t ready = std::uint32_t(w >> 32) == s.generationPlaying
            ? std::size_t(w & 0xFFFFFFFFu) : st.headFrames;
        const auto n = std::ptrdiff_t(st.frames);
        const auto i = std::ptrdiff_t(position);
        const bool stereo = head.size() > 1;
        const auto loop = inst_.strokes[stroke].loopEnd - inst_.strokes[stroke].loopStart;
        // Both channels from `at(c, k)`, frame k of channel c, which Playback::frameAt folds.
        auto both = [&](auto&& at) {
            l = nsmp::Playback::hermite([&](std::ptrdiff_t k) { return at(0, k); }, position);
            r = stereo ? nsmp::Playback::hermite([&](std::ptrdiff_t k) { return at(1, k); }, position) : l;
        };
        // The four frames Hermite reads, [i - 1, i + 2], mostly fall in one
        // region: read it directly, with only the clamp that region can need.
        // The values are the general lookup's, so the output is too.
        const auto headEnd = std::ptrdiff_t(st.headFrames), tailStart = std::ptrdiff_t(st.tailStart);
        if (i + 2 < headEnd) {
            both([&](std::size_t c, std::ptrdiff_t k) {
                return double(head[c][std::size_t(std::max<std::ptrdiff_t>(k, 0))]);
            });
        } else if (i - 1 >= tailStart) {
            both([&](std::size_t c, std::ptrdiff_t k) {
                return double(st.tail[c][std::size_t(nsmp::Playback::frameAt(k, n, loop) - tailStart)]);
            });
        } else if (i - 1 >= headEnd && i + 2 < std::min(tailStart, std::ptrdiff_t(ready))) {
            both([&](std::size_t c, std::ptrdiff_t k) {
                return double(s.ring[c][std::size_t(k) & (kRingFrames - 1)]);
            });
        } else {
            bool late = false;
            both([&](std::size_t c, std::ptrdiff_t k) -> double {
                const auto u = std::size_t(nsmp::Playback::frameAt(k, n, loop));
                if (u < st.headFrames) return double(head[c][u]);
                if (u >= st.tailStart) return double(st.tail[c][u - st.tailStart]);
                if (u < ready) return double(s.ring[c][u & (kRingFrames - 1)]);
                late = true;
                return 0.0;
            });
            if (late) return false;
        }
        s.needed.store(std::size_t(std::max<std::ptrdiff_t>(i - 1, 0)), std::memory_order_release);
        return true;
    }

    // What a played stroke keeps besides its head, which is in `inst_`.
    struct Stroke {
        std::size_t frames = 0;
        std::size_t headFrames = 0;
        std::size_t tailStart = 0;  // resident from here; the streamer writes [headFrames, tailStart)
        std::vector<std::vector<nsmp::Sample>> tail;
        std::size_t offset = 0;     // of the stroke's first page in the file
        int resumePage = 0;         // the first page after the head
        History hist{};             // the predictor history that page starts from
    };

    struct Slot {
        // written by the audio thread
        std::atomic<std::uint32_t> generation{0};
        std::atomic<int> stroke{-1};
        std::atomic<std::size_t> needed{0};      // the oldest frame the voice may still read
        std::uint32_t generationPlaying = 0;     // the audio thread's own copy
        // written by the streamer
        std::atomic<std::uint64_t> written{0};   // generation << 32 | end of the frames streamed
        std::uint32_t generationFilling = 0;
        const Stroke* source = nullptr;
        int page = 0;
        History hist{};
        std::size_t next = 0;
        std::array<std::vector<nsmp::Sample>, 2> ring;
    };

    StreamedPiano() = default;

    void run() {
        while (!quit_) {
            bool worked = false;
            if (!stalled_)
                for (auto& s : slots_) worked = fill(s) || worked;
            if (!worked) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

    // One page into `s`'s ring, if its voice needs one and there is room;
    // true when it wrote.
    bool fill(Slot& s) {
        const auto g = s.generation.load(std::memory_order_acquire);
        if (g != s.generationFilling) {
            s.generationFilling = g;
            s.source = &strokes_[std::size_t(s.stroke.load(std::memory_order_relaxed))];
            s.page = s.source->resumePage;
            s.hist = s.source->hist;
            s.next = s.source->headFrames;
        }
        const Stroke* src = s.source;
        if (!src || s.next >= src->tailStart) return false;
        if (s.next + kMaxPageFrames > s.needed.load(std::memory_order_acquire) + kRingFrames)
            return false;

        // A busy wait: a sleep this short lasts a whole timer tick on Windows,
        // and a yield hands a loaded machine's quantum to any ready thread.
        if (const auto delay = readDelay_.load(); delay > 0)
            for (const auto until = std::chrono::steady_clock::now() + std::chrono::microseconds(delay);
                 std::chrono::steady_clock::now() < until;) {
            }
        const std::size_t size = kPage * std::size_t(channels_);
        file_.seekg(std::streamoff(src->offset + std::size_t(s.page) * size));
        file_.read(reinterpret_cast<char*>(bytes_.data()), std::streamsize(size));
        // The file was whole when `open` decoded it; one that changed since
        // stops this voice's stream, and the voice ends late.
        if (!file_ || !decodePage(bytes_.data(), channels_, s.hist, page_)) {
            file_.clear();
            s.source = nullptr;
            return false;
        }
        const std::size_t count = std::min(page_[0].size() - kOverlap, src->tailStart - s.next);
        for (std::size_t c = 0; c < std::size_t(channels_); ++c)
            for (std::size_t k = 0; k < count; ++k)
                s.ring[c][(s.next + k) & (kRingFrames - 1)] = nsmp::toSample(page_[c][kOverlap + k]);
        s.next += count;
        ++s.page;
        s.written.store(std::uint64_t(g) << 32 | s.next, std::memory_order_release);
        return true;
    }

    nsmp::Instrument inst_;
    int channels_ = 1;
    std::vector<Stroke> strokes_;
    std::array<Slot, nsmp::kMaxVoices> slots_;
    std::atomic<std::size_t> late_{0};
    std::atomic<bool> offline_{false};
    // the streamer's
    std::ifstream file_;
    std::vector<std::uint8_t> bytes_;
    Page page_;
    std::atomic<long long> readDelay_{0};
    std::atomic<bool> stalled_{false};
    std::atomic<bool> quit_{false};
    std::thread streamer_;
};

}  // namespace nordvst::npno

#endif  // NORDVST_NPNO_STREAM_HPP
