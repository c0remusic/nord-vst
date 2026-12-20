// Nord Sample Library (.nsmp / .nsmp3 / .nsmp4) reader.
//
// A port of tools/nsmp_decode.py, which is the specification: that decoder was
// verified three independent ways against two factory files, then run over the
// whole 235-file corpus. Every behaviour here that looks odd is load-bearing and
// carries the measurement that justified it; see docs/references.md for the
// full record.
//
// Dependency-free on purpose. The Sample section reads Nord's files directly
// (map ticket 09), so this has to work before any plugin framework exists, and
// staying standard-library-only is what lets the golden-file test run without
// a JUCE build.

#ifndef NORDVST_NSMP_HPP
#define NORDVST_NSMP_HPP

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace nordvst::nsmp {

using Bytes = std::span<const std::uint8_t>;

// Pascal's triangle rows with alternating signs, indexed by filter order. Order
// 0 is the empty row: a block that stores raw residuals with no prediction.
inline constexpr std::array<std::array<int, 7>, 8> kPredictor{{
    {}, {1}, {2, -1}, {3, -3, 1}, {4, -6, 4, -1}, {5, -10, 10, -5, 1},
    {6, -15, 20, -15, 6, -1}, {7, -21, 35, -35, 21, -7},
}};
inline constexpr std::array<int, 8> kPredictorLength{0, 1, 2, 3, 4, 5, 6, 7};

// Order 7's last coefficient does not fit the seven-wide rows above.
inline constexpr int kOrder7Tail = 1;

inline constexpr std::size_t kHistory = 32;  // circular, per channel

// --- little readers ---------------------------------------------------------

inline std::uint32_t u32be(Bytes b, std::size_t o) {
    return (std::uint32_t(b[o]) << 24) | (std::uint32_t(b[o + 1]) << 16)
         | (std::uint32_t(b[o + 2]) << 8) | std::uint32_t(b[o + 3]);
}
inline std::uint32_t u24be(Bytes b, std::size_t o) {
    return (std::uint32_t(b[o]) << 16) | (std::uint32_t(b[o + 1]) << 8)
         | std::uint32_t(b[o + 2]);
}
inline std::uint16_t u16be(Bytes b, std::size_t o) {
    return std::uint16_t((std::uint32_t(b[o]) << 8) | std::uint32_t(b[o + 1]));
}
inline std::uint16_t u16le(Bytes b, std::size_t o) {
    return std::uint16_t(std::uint32_t(b[o]) | (std::uint32_t(b[o + 1]) << 8));
}

// --- container --------------------------------------------------------------

struct Container {
    std::string tag;
    int version = 0;
    std::size_t body = 0;
    bool legacy = false;   // version < 300
    bool codec4 = false;   // version >= 400
    bool ok = false;
};

inline Container parseCbin(Bytes data) {
    Container c;
    if (data.size() < 0x2C) return c;
    if (data[0] != 'C' || data[1] != 'B' || data[2] != 'I' || data[3] != 'N')
        return c;
    c.tag.assign(reinterpret_cast<const char*>(data.data()) + 8, 4);
    c.version = u16le(data, 0x14);
    // Format 1 carries a CRC-32 and starts the body at 0x2C; format 0 has no
    // checksum and starts immediately.
    c.body = (data[4] == 1) ? 0x2C : 0x18;
    c.legacy = c.version < 300;
    c.codec4 = c.version >= 400;
    c.ok = true;
    return c;
}

struct Section {
    std::string tag;
    std::uint32_t version = 0;
    std::size_t offset = 0;
    std::size_t size = 0;
};

// Codec 3/4 frames are [tag u32 BE][version u32 BE][size u32 BE].
// Codec 1/2 frames are [tag u8x3][version u16][size u24].
inline std::vector<Section> walkSections(Bytes data, std::size_t start,
                                         std::size_t end, bool legacy) {
    std::vector<Section> out;
    std::size_t o = start;
    const std::size_t head = legacy ? 9u : 12u;
    while (o + head <= end) {
        Section s;
        std::size_t size = 0;
        if (legacy) {
            s.tag.assign(reinterpret_cast<const char*>(data.data()) + o, 3);
            s.version = u16be(data, o + 3);
            size = u24be(data, o + 5);
        } else {
            // The tag is left-padded with NULs on this side of the format.
            std::size_t first = o;
            while (first < o + 4 && data[first] == 0) ++first;
            s.tag.assign(reinterpret_cast<const char*>(data.data()) + first,
                         o + 4 - first);
            s.version = u32be(data, o + 4);
            size = u32be(data, o + 8);
        }
        if (o + head + size > end) break;
        s.offset = o + head;
        s.size = size;
        out.push_back(s);
        o += head + size;
    }
    return out;
}

// --- bitstream --------------------------------------------------------------

// MSB-first reader over a big-endian u32 word stream. A 64-bit accumulator is
// enough: the refill loop only runs while fewer than `width` bits are available
// and width never exceeds 16, so at most 48 bits are ever held.
class BitReader {
public:
    BitReader(const std::uint32_t* words, std::size_t count, std::size_t stride)
        : words_(words), count_(count), stride_(stride) {}

    std::int64_t readSigned(int width) {
        while (avail_ < width) {
            std::uint32_t next = 0;
            if (index_ < count_) {
                next = words_[index_ * stride_];
                ++index_;
            }
            acc_ = (acc_ << 32) | next;
            avail_ += 32;
        }
        const int shift = avail_ - width;
        auto v = std::int64_t((acc_ >> shift) & ((1ull << width) - 1));
        avail_ = shift;
        acc_ &= avail_ ? ((1ull << avail_) - 1) : 0ull;
        if (v >> (width - 1)) v -= (std::int64_t(1) << width);  // sign extend
        return v;
    }

private:
    const std::uint32_t* words_;
    std::size_t count_;
    std::size_t stride_;
    std::size_t index_ = 0;
    std::uint64_t acc_ = 0;
    int avail_ = 0;
};

// --- block header -----------------------------------------------------------

struct BlockHeader {
    int count = 0;
    int order = 0;
    int width = 0;
    bool linear = false;
    bool sentinel = false;
};

inline BlockHeader readBlockHeader(std::uint32_t word) {
    BlockHeader h;
    h.count = int(word & 0x3FFFu);
    h.order = int((word >> 14) & 0xFu);
    h.width = int((word >> 19) & 0xFu) + 1;
    h.linear = ((word >> 31) & 1u) != 0;
    h.sentinel = h.linear && h.width == 1 && h.order == 0;
    return h;
}

inline std::size_t blockWords(const BlockHeader& h, int channels, bool codec4) {
    const int perChannel = channels ? h.count / channels : h.count;
    if (codec4)
        return std::size_t((perChannel * h.width + 31) / 32) * std::size_t(channels);
    return std::size_t((h.count * h.width + 31) / 32);
}

struct WalkResult {
    int blocks = 0;
    long long samples = 0;
    std::size_t consumed = 0;
    bool ok = false;
};

// Walk the chain without decoding. Used to locate the audio start: the stroke
// header is 108–140 bytes and varies with an optional SampleUnison block, so a
// fixed offset is wrong for some strokes. A candidate is right when the whole
// chain parses and consumes essentially all remaining bytes.
inline WalkResult walkBlocks(Bytes body, int channels, bool codec4,
                             std::size_t offset) {
    WalkResult r;
    std::size_t o = offset;
    while (o + 4 <= body.size()) {
        const auto h = readBlockHeader(u32be(body, o));
        o += 4;
        if (h.sentinel) {
            r.consumed = o - offset;
            r.ok = true;
            return r;
        }
        if (h.order >= int(kPredictor.size())) return r;
        if (h.count == 0) continue;
        const int perChannel = channels ? h.count / channels : h.count;
        if (perChannel == 0) return r;
        const std::size_t words = blockWords(h, channels, codec4);
        if (o + words * 4 > body.size()) {
            // Streams end without a sentinel: a trailing header with no payload
            // left is the end of the data, not a misparse.
            if (body.size() - o <= 4) {
                r.consumed = body.size() - offset;
                r.ok = true;
                return r;
            }
            return r;
        }
        o += words * 4;
        ++r.blocks;
        r.samples += perChannel;
    }
    r.consumed = o - offset;
    r.ok = true;
    return r;
}

// --- region pointers --------------------------------------------------------

struct Regions {
    std::uint32_t start = 0, fastAttack = 0, loopStart = 0, end = 0;
    bool oneShot = false;
};

// They live at +0x12, +0x1b, +0x24 and +0x2d as u32 BE, nine bytes apart, and
// are cumulative across the whole file rather than stroke-relative: the start,
// where FAST ATK starts (not played here), the loop's start and the end, which is
// the loop's end too. A stroke whose loop starts at its end is a one-shot. The
// firmware's: the loader at 0xC01D9370..0xC01D93CC keeps the four, a voice loops
// from the third to the fourth (0xC01E0D54..0xC01E0E14) and FAST ATK reads the
// second (0xC01E1EF4) (bank0, by the listing).
//
// **Units are 32-bit words of the compressed stream, not samples.** OpenNord
// documents them as per-channel samples; measured over 1031 strokes the span
// matches the compressed word count at a median ratio of 1.0000, while the same
// span against decoded sample counts scatters from 0.081 to 0.868.
inline std::optional<Regions> readRegions(Bytes body) {
    if (body.size() < 0x31) return std::nullopt;
    Regions r;
    r.start = u32be(body, 0x12);
    r.fastAttack = u32be(body, 0x1B);
    r.loopStart = u32be(body, 0x24);
    r.end = u32be(body, 0x2D);
    if (!(r.start <= r.fastAttack && r.fastAttack <= r.loopStart && r.loopStart <= r.end))
        return std::nullopt;
    r.oneShot = (r.loopStart == r.end);
    return r;
}

// `end - start` is the stroke's compressed length in words, so the audio must
// begin that many words before the section ends. The seeded search settles the
// exact offset; this only has to land close.
inline std::ptrdiff_t audioStartSeed(std::size_t size, const Regions& r) {
    return std::ptrdiff_t(size) - std::ptrdiff_t(r.end - r.start) * 4 - 4;
}

// --- decode -----------------------------------------------------------------

// One decoded sample. Every Nord sample measured fits 14 bits (see kFullScale
// in player.hpp), so 16 are stored: a quarter of the memory of int64, which a
// whole piano file needs (EP9 Stockholm is 1.8 GB at int64). The predictor
// still runs in int64; only its output is narrowed, saturating so an
// overflowing misaligned probe still reads as too loud rather than wrapping.
using Sample = std::int16_t;

inline Sample toSample(std::int64_t v) {
    return Sample(std::clamp<std::int64_t>(v, INT16_MIN, INT16_MAX));
}

struct Decoded {
    std::vector<std::vector<Sample>> channels;
    int blocks = 0;
    // Word offset -> sample index, taken at every block boundary. The region
    // pointers are word offsets into this stream and a block holds a variable
    // number of samples at a variable bit width, so the correspondence can only
    // be recorded while decoding.
    std::map<std::size_t, std::size_t> marks;
};

namespace detail {

inline void emit(BitReader& reader, int width, int order,
                 std::array<std::int64_t, kHistory>& history, std::size_t& head,
                 std::vector<Sample>& out) {
    std::int64_t acc = reader.readSigned(width);
    const std::size_t h = head;
    const int taps = kPredictorLength[order];
    for (int k = 0; k < taps; ++k) {
        const int gain = (order == 7 && k == 6) ? kOrder7Tail : kPredictor[order][k];
        acc += std::int64_t(gain) * history[(h - 1 - std::size_t(k)) & (kHistory - 1)];
    }
    history[h] = acc;
    head = (h + 1) & (kHistory - 1);
    out.push_back(toSample(acc));
}

}  // namespace detail

inline Decoded decodeStream(Bytes body, int channels, bool codec4,
                            long long limitSamples = 0, bool wantMarks = false) {
    Decoded d;
    d.channels.assign(std::size_t(channels), {});
    // static_cast, not a functional cast: `history(std::size_t(channels))`
    // parses as a function declaration — the most vexing parse — and every
    // error after it is a cascade from that one line.
    std::vector<std::array<std::int64_t, kHistory>> history(
        static_cast<std::size_t>(channels));
    for (auto& slot : history) slot.fill(0);
    std::vector<std::size_t> head(static_cast<std::size_t>(channels), 0);
    if (wantMarks) d.marks[0] = 0;

    std::size_t o = 0;
    std::vector<std::uint32_t> words;
    while (o + 4 <= body.size()) {
        const auto h = readBlockHeader(u32be(body, o));
        o += 4;
        if (h.sentinel) break;
        if (h.count == 0) continue;  // codec 4 region marker
        if (h.order >= int(kPredictor.size())) break;
        const int perChannel = channels ? h.count / channels : h.count;
        if (perChannel == 0) continue;

        const std::size_t total = blockWords(h, channels, codec4);
        if (o + total * 4 > body.size()) break;
        words.resize(total);
        for (std::size_t i = 0; i < total; ++i) words[i] = u32be(body, o + i * 4);
        o += total * 4;

        if (codec4) {
            // Word w belongs to channel w % channels.
            const std::size_t perCh = total / std::size_t(channels);
            std::vector<BitReader> readers;
            readers.reserve(std::size_t(channels));
            for (int c = 0; c < channels; ++c)
                readers.emplace_back(words.data() + c, perCh, std::size_t(channels));
            for (int i = 0; i < perChannel; ++i)
                for (int c = 0; c < channels; ++c)
                    detail::emit(readers[std::size_t(c)], h.width, h.order,
                                 history[std::size_t(c)], head[std::size_t(c)],
                                 d.channels[std::size_t(c)]);
        } else {
            BitReader reader(words.data(), total, 1);
            for (int i = 0; i < h.count; ++i) {
                const auto c = std::size_t(i % channels);
                detail::emit(reader, h.width, h.order, history[c], head[c],
                             d.channels[c]);
            }
        }

        ++d.blocks;
        if (wantMarks) d.marks[o / 4] = d.channels[0].size();
        if (limitSamples) {
            long long total_out = 0;
            for (const auto& c : d.channels) total_out += (long long)c.size();
            if (total_out > limitSamples) break;
        }
    }
    return d;
}

// --- audio start ------------------------------------------------------------

namespace detail {

inline std::int64_t peakAmplitude(const Decoded& d) {
    std::int64_t amp = 0;
    for (const auto& c : d.channels)
        for (const std::int64_t v : c) amp = std::max(amp, v < 0 ? -v : v);
    return amp;
}

// Pick the offset nearest `seed` whose block chain consumes the section. No
// amplitude test: the region pointers already localise the start to a few
// bytes, so the structural test alone is decisive — and dropping the amplitude
// check is what lets this succeed on strokes whose `peak` field reads as
// garbage.
inline std::optional<std::size_t> searchNear(Bytes body, int channels,
                                             bool codec4, std::ptrdiff_t seed,
                                             std::ptrdiff_t window = 160) {
    std::optional<std::size_t> best;
    std::ptrdiff_t bestDistance = 0;
    const auto lo = std::max<std::ptrdiff_t>(0, seed - window);
    const auto hi = std::min<std::ptrdiff_t>(std::ptrdiff_t(body.size()), seed + window);
    for (std::ptrdiff_t off = lo; off < hi; ++off) {
        const auto r = walkBlocks(body, channels, codec4, std::size_t(off));
        if (!r.ok || r.blocks < 2) continue;
        const auto slack = std::ptrdiff_t(body.size()) - off - std::ptrdiff_t(r.consumed);
        if (slack < 0 || slack > 4) continue;
        const auto distance = off > seed ? off - seed : seed - off;
        if (!best || distance < bestDistance) {
            best = std::size_t(off);
            bestDistance = distance;
        }
    }
    return best;
}

}  // namespace detail

// Two tests decide a candidate, and the second is the one that matters: a
// structurally valid but misaligned start still parses, and only diverges once
// the predictor runs. The header's own `peak` field is the ground truth.
inline std::optional<std::size_t> findAudioStart(Bytes body, int channels,
                                                 bool codec4, std::uint32_t peak,
                                                 std::size_t base = 0x6C,
                                                 std::size_t span = 96) {
    std::optional<std::size_t> best;
    double bestError = 0;
    std::ptrdiff_t bestSlack = 0;
    for (std::size_t off = base; off < std::min(base + span, body.size()); ++off) {
        const auto r = walkBlocks(body, channels, codec4, off);
        if (!r.ok || r.blocks < 2 || r.samples < 64) continue;
        const auto slack = std::ptrdiff_t(body.size()) - std::ptrdiff_t(off)
                         - std::ptrdiff_t(r.consumed);
        if (slack < 0 || slack > 4) continue;

        const auto probe = decodeStream(body.subspan(off), channels, codec4, 4000);
        const auto amp = detail::peakAmplitude(probe);
        if (amp == 0) continue;
        if (peak && amp > 4 * std::int64_t(peak)) continue;

        const double err = peak ? double(amp > std::int64_t(peak)
                                         ? amp - std::int64_t(peak)
                                         : std::int64_t(peak) - amp) / double(peak)
                                : 0.0;
        // Python rounds the error to two places before comparing, so offsets
        // whose amplitudes agree to within 1% are separated by slack instead.
        const double rounded = double(std::int64_t(err * 100.0 + 0.5)) / 100.0;
        if (!best || rounded < bestError
            || (rounded == bestError && slack < bestSlack)) {
            best = off;
            bestError = rounded;
            bestSlack = slack;
        }
    }
    return best;
}

inline std::optional<std::size_t> findAudioStartSeeded(
    Bytes body, int channels, bool codec4, std::uint32_t peak,
    std::size_t base, std::optional<std::ptrdiff_t> seed) {
    if (seed) {
        if (auto hit = detail::searchNear(body, channels, codec4, *seed)) return hit;
    }
    return findAudioStart(body, channels, codec4, peak, base);
}

// Loop points land on block boundaries in every stroke measured — 744 of 744 —
// so this normally hits exactly; when it does not, the last boundary at or
// before the target is the honest answer, since rounding forward would place a
// loop past audio that has not been decoded yet.
inline std::optional<std::size_t> wordToSample(
    const std::map<std::size_t, std::size_t>& marks, std::size_t word) {
    if (marks.empty()) return std::nullopt;
    auto it = marks.upper_bound(word);
    if (it == marks.begin()) return std::nullopt;
    --it;
    return it->second;
}

// --- one stroke, end to end -------------------------------------------------

inline constexpr std::uint32_t kUnityLevel = 0x100000;   // 1 in the files' u24 levels
inline constexpr int kUnityExponent = 11;                // the stroke's exponent byte that adds none

struct Stroke {
    int index = 0;
    int rootKey = 0;
    int channels = 1;
    int sampleRate = 35002;
    std::uint32_t declaredPeak = 0;
    // Its level: the codec holds it normalised, this puts it back (Instrument::levelOf)
    std::uint32_t level = kUnityLevel;   // u24 at +0x09
    int exponent = kUnityExponent;       // the byte at +0x0C, 6 dB a step
    bool oneShot = false;
    // The loop is stored already faded: the frames before loopEnd equal those
    // before loopStart, so a plain wrap is exact.
    std::ptrdiff_t loopStart = -1;
    std::ptrdiff_t loopEnd = -1;
    // `.npno`: each page's first frame and its attenuation byte, in dB, which
    // the key-up of a voice on it takes (npno/keyup.hpp).
    struct Page { std::uint32_t start; std::uint8_t attenuation; };
    std::vector<Page> pages;
    Decoded audio;
    bool ok = false;

    // The attenuation of the page frame `position` is on.
    [[nodiscard]] int attenuationAt(double position) const {
        const auto after = std::upper_bound(pages.begin(), pages.end(), position,
                                            [](double at, const Page& p) { return at < double(p.start); });
        return after == pages.begin() ? 0 : std::prev(after)->attenuation;
    }
};

// A stroke's header, its audio not decoded (`ok` stays false).
inline Stroke strokeHeader(Bytes payload) {
    Stroke s;
    if (payload.size() < 0x10) return s;
    s.channels = payload[0x08] ? payload[0x08] : 1;
    s.rootKey = payload[0x05];
    s.level = u24be(payload, 0x09);
    s.exponent = payload[0x0C];
    s.declaredPeak = u24be(payload, 0x0D);
    // The u16 at 0x06 is documented as a constant "pitch base" of 0x88BA. It is
    // not constant: measured values run 33 501 to 35 597 across one file's
    // strokes. It is the per-stroke playback rate.
    const auto rate = u16be(payload, 0x06);
    s.sampleRate = rate ? rate : 35002;
    return s;
}

inline Stroke decodeStroke(Bytes payload, const Container& c, int index) {
    Stroke s = strokeHeader(payload);
    s.index = index;
    if (payload.size() < 0x10) return s;

    const auto regions = readRegions(payload);
    std::optional<std::ptrdiff_t> seed;
    if (regions) seed = audioStartSeed(payload.size(), *regions);

    const std::size_t base = c.legacy ? 0x60 : 0x6C;
    const auto start = findAudioStartSeeded(payload, s.channels, c.codec4,
                                            s.declaredPeak, base, seed);
    if (!start) return s;

    s.audio = decodeStream(payload.subspan(*start), s.channels, c.codec4, 0, true);
    if (s.audio.channels.empty() || s.audio.channels[0].empty()) return s;

    if (regions) {
        s.oneShot = regions->oneShot;
        if (!regions->oneShot) {
            const auto at = wordToSample(s.audio.marks, regions->loopStart - regions->start);
            const auto frames = s.audio.channels[0].size();
            if (at && *at < frames) {
                s.loopStart = std::ptrdiff_t(*at);
                s.loopEnd = std::ptrdiff_t(frames);
            }
        }
    }
    s.ok = true;
    return s;
}

}  // namespace nordvst::nsmp

#endif  // NORDVST_NSMP_HPP
