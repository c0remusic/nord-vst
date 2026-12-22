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
// StrokeStream calls (`ready`, `frames`, `start`, `read`): the audio thread,
// through one nsmp::Player; they touch only atomics, the rings and what `open`
// and the decoders built, so they never wait and never allocate. The decoders:
// threads of their own, which decode the played strokes once `open` has
// returned (post-v1 ticket 01), each stroke published by its `ready_` flag,
// which the Player asks before it touches the stroke. The streamer: its own
// thread, which reads only strokes a voice has started, so ready ones.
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
#include <array>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <system_error>
#include <thread>
#include <utility>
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
    // The piano in `path`, playable at once: its header read and its streamer
    // running, while threads of its own decode every played stroke in the
    // background, as loadInstrument does, keeping only its head and its loop.
    // Each stroke is decoded on its own, so the result does not depend on the
    // order: a stroke a note asks for before it is ready (`ready`) goes next,
    // else a velocity layer of every key at a time (below). Null when
    // the file is not a piano this reads. Without `decoding` (a test seam) no
    // stroke is decoded until `startDecoding`.
    static std::unique_ptr<StreamedPiano> open(const std::filesystem::path& path,
                                               int headPages = kHeadPages, bool decoding = true) {
        if (headPages < 1) return nullptr;
        std::unique_ptr<StreamedPiano> p(new StreamedPiano);
        p->file_.open(path, std::ios::binary);
        const auto header = readHeader(p->file_);
        const auto h = parseHeader(Bytes(header));
        if (!h.ok) return nullptr;
        p->inst_ = layout(h);
        p->channels_ = h.channels;
        p->records_ = h.records;
        p->headPages_ = headPages;
        p->path_ = path;
        const std::size_t n = h.records.size();
        p->strokes_.resize(n);
        p->ready_ = std::vector<std::atomic<bool>>(n);
        p->wanted_ = std::vector<std::atomic<bool>>(n);
        p->claimed_ = std::vector<std::atomic<bool>>(n);

        // The order with no note asking: each key's sustain strokes in the
        // file's order, a layer across the keyboard at a time (the file holds
        // them by velocity bound, the loudest first: npno/touch.hpp); then its
        // key-up ones.
        const auto played = playedStrokes(p->inst_);
        std::vector<std::array<int, 4>> order;   // kind is key-up, rank in its key, key, stroke
        std::array<std::array<int, 2>, 128> rank{};
        for (const auto& rec : h.records)
            if (played[std::size_t(rec.index)] && rec.root < 128) {
                const int upper = rec.kind == kRelease;
                order.push_back({upper, rank[std::size_t(rec.root)][std::size_t(upper)]++, rec.root, rec.index});
            }
        std::sort(order.begin(), order.end());
        for (const auto& o : order) p->order_.push_back(o[3]);

        const auto ch = std::size_t(h.channels);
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
        if (decoding && !p->startDecoding()) return nullptr;
        return p;
    }

    // The decoders started, once; false when not one could be.
    bool startDecoding() {
        try {
            for (unsigned k = 0; k < std::max(2u, std::thread::hardware_concurrency()) - 1; ++k)
                decoders_.emplace_back([this] { decode(); });
        } catch (const std::system_error&) {
            // fewer decoders: those started decode every stroke
        }
        return !decoders_.empty();
    }

    ~StreamedPiano() override {
        quit_ = true;
        for (auto& t : decoders_) t.join();          // each stops after the stroke it is on
        if (streamer_.joinable()) streamer_.join();  // not started when `open` failed
    }

    // Whether `stroke`'s head and loop are decoded. One that is not is asked
    // for, to be decoded next; offline (`setOffline`) this waits for it, up
    // to 2 s. The audio thread: no lock, no allocation.
    bool ready(int stroke) override {
        if (stroke < 0 || std::size_t(stroke) >= ready_.size()) return false;
        const auto i = std::size_t(stroke);
        if (ready_[i].load(std::memory_order_acquire)) return true;
        wanted_[i].store(true, std::memory_order_relaxed);
        if (offline_.load(std::memory_order_relaxed))
            for (const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
                 std::chrono::steady_clock::now() < until;) {
                std::this_thread::yield();
                if (ready_[i].load(std::memory_order_acquire)) return true;
            }
        early_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    // Notes refused because their stroke was not decoded yet.
    [[nodiscard]] std::size_t earlyNotes() const { return early_.load(std::memory_order_relaxed); }
    // The played strokes decoded so far, of `played()`; whether all are, and
    // waiting for it, decoding beside the decoders (not on the audio thread).
    [[nodiscard]] std::size_t decoded() const { return strokesDone_.load(std::memory_order_acquire); }
    [[nodiscard]] std::size_t played() const { return order_.size(); }
    [[nodiscard]] bool loaded() const { return decoded() == played(); }
    void waitLoaded() {
        decode();
        while (!loaded()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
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
    // The bytes from the file's start to the end of its stroke table, all
    // parseHeader reads; empty when the file is shorter.
    static std::vector<std::uint8_t> readHeader(std::ifstream& in) {
        std::vector<std::uint8_t> bytes;
        const auto upTo = [&](std::size_t size) {
            bytes.resize(size);
            in.seekg(0);
            return bool(in.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(size)));
        };
        if (!upTo(0x2C)) return {};
        const auto c = nsmp::parseCbin(Bytes(bytes));
        if (!c.ok || !upTo(c.body + kTable)) return {};
        if (!upTo(headerEnd(c.body, nsmp::u16be(Bytes(bytes), c.body + kStrokeCount)))) return {};
        return bytes;
    }

    // The decoders' loop: a stroke at a time, until none is left or the
    // piano goes. A stroke that throws (out of memory) stays silent.
    void decode() {
        std::ifstream file(path_, std::ios::binary);
        std::vector<std::uint8_t> bytes;
        Page page;
        while (!quit_) {
            const int n = claim();
            if (n < 0) return;
            try {
                decodeStroke(inst_.strokes[std::size_t(n)], file, bytes, page);
            } catch (...) {
                file.clear();
            }
            ready_[std::size_t(n)].store(true, std::memory_order_release);
            strokesDone_.fetch_add(1, std::memory_order_release);
        }
    }

    // The next stroke to decode, claimed by this decoder: one a note asked
    // for, else the next of `order_`; -1 when none is left.
    int claim() {
        for (std::size_t i = 0; i < wanted_.size(); ++i)
            if (wanted_[i].load(std::memory_order_relaxed) && !claimed_[i].load(std::memory_order_relaxed)
                && !claimed_[i].exchange(true))
                return int(i);
        for (std::size_t k; (k = next_++) < order_.size();)
            if (!claimed_[std::size_t(order_[k])].exchange(true)) return order_[k];
        return -1;
    }

    // One played stroke `s`, read from `file` and decoded whole: its head
    // into `s`, its loop and where the streamer resumes into this piano's own
    // record of it. Touches only what belongs to `s`, so strokes decode in
    // parallel; `bytes` and `page` are the decoder's own.
    void decodeStroke(nsmp::Stroke& s, std::ifstream& file, std::vector<std::uint8_t>& bytes, Page& page) {
        const auto ch = std::size_t(channels_);
        const auto i = std::size_t(s.index);
        auto rec = records_[i];
        bytes.resize(std::size_t(rec.pages) * kPage * ch);
        file.seekg(std::streamoff(rec.offset));
        if (!file.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(bytes.size()))) {
            file.clear();
            return;
        }
        const std::size_t offset = std::exchange(rec.offset, 0);   // `rec` now reads `bytes`, the record alone
        const Bytes data(bytes);
        const auto whole = decodeRecord(data, channels_, rec);
        if (!decodedWhole(whole, rec)) return;

        // The head, and the history the page after it starts from. The
        // whole decode above has already checked these pages.
        auto& st = strokes_[i];
        st.frames = rec.frames;
        st.offset = offset;
        st.hist = rec.history;
        st.resumePage = std::min(headPages_, rec.pages);
        std::size_t head = 0;
        for (int q = 0; q < st.resumePage; ++q) {
            decodePage(data.data() + std::size_t(q) * kPage * ch, channels_, st.hist, page);
            head += page[0].size() - (q ? kOverlap : 0);
        }
        st.headFrames = std::min<std::size_t>(head, rec.frames);
        // A loop stays resident from the frame before it to the stroke's
        // end, so every frame its Hermite reads can touch is here, however
        // short the loop (2 MB past the loops on the largest piano); a
        // one-shot stroke streams to its end.
        st.tailStart = s.oneShot ? rec.frames : std::size_t(std::max<std::ptrdiff_t>(s.loopStart - 1, 0));
        st.tail.resize(ch);
        s.pages = pageAttenuations(data, channels_, rec);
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
    // the decoders': what they read, set by `open`, and per stroke whether it is decoded (written
    // by them), asked for (by the audio thread) and taken by one of them
    std::filesystem::path path_;
    std::vector<Record> records_;
    int headPages_ = kHeadPages;
    std::vector<int> order_;
    std::atomic<std::size_t> next_{0};   // into order_
    std::vector<std::atomic<bool>> ready_, wanted_, claimed_;
    std::atomic<std::size_t> strokesDone_{0}, early_{0};
    std::vector<std::thread> decoders_;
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
