// Nord Piano Library (.npno) reader.
//
// A port of tools/npno_decode.py, which is the specification and carries the
// layout and the evidence for it; tests/npno_golden_test.cpp holds this port
// to exactly what that decoder produces, stroke by stroke.
//
// The result is an nsmp::Instrument, so the Sample player plays it with two
// differences from a `.nsmp`, each carried by the data rather than by a branch
// on the format:
//   - zones name their stroke directly (`Zone::stroke`), because here several
//     velocity layers share one root key;
//   - key-off strokes go in `releaseZones`, which the player fires on note-off.

#ifndef NORDVST_NPNO_HPP
#define NORDVST_NPNO_HPP

#include "../nsmp/map.hpp"
#include "damper.hpp"
#include "keyup.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace nordvst::npno {

using nsmp::Bytes;

inline constexpr int kSampleRate = 35000;  // from nd-matrix-1; not measured here
inline constexpr std::size_t kPage = 1022;  // bytes per channel
inline constexpr std::size_t kOverlap = 64; // frames repeated from the page before
// More frames than one page can yield (every value one bit wide).
inline constexpr std::size_t kMaxPageFrames = kPage * 8;

// Offsets from the CNSP body start: 0x2C on 6.x files, 0x18 on 5.x.
inline constexpr std::size_t kKeyMap = 0x8C;
inline constexpr std::size_t kChannels = 0x61E;
inline constexpr std::size_t kStrokeCount = 0x620;
inline constexpr std::size_t kKeyCounts = 0x622;
inline constexpr std::size_t kTable = 0x72A;
inline constexpr std::size_t kRecord = 0x76;
// The level fields (npno/touch.hpp, keyup.hpp). nd-matrix-1 frames a record
// 8 bytes later than kTable does, so its +0x34 and +0x74 are these.
inline constexpr std::size_t kRecordLevel = 0x3C;
inline constexpr std::size_t kRecordThreshold = 0x7C;
inline constexpr std::size_t kKeyBytes1 = 0x10C;
inline constexpr std::size_t kKeyBytes2 = 0x38C;
inline constexpr std::size_t kKeyByte3 = 0x40C;
// The key-up voice (npno/keyup.hpp): a record's position step x and its Q23
// decay rate, and the per-note level trim T0.
inline constexpr std::size_t kRecordStep = 0x3B;
inline constexpr std::size_t kRecordRate = 0x3F;
inline constexpr std::size_t kKeyUpTrim = 0x28C;
// The sound's version word.
inline constexpr std::size_t kVersion = 0x16;
// 5.x only: the per-note index of the key-up's decay rate (fiveRecord).
inline constexpr std::size_t kKeyUpRate = 0x30C;
// The key-up damper (npno/damper.hpp): its per-note table index, the trim T1
// that SOFT RELEASE gives the key-up voice in T0's place, the byte that lets
// SOFT RELEASE act at all, the sound's damper family, and a record's index
// under SOFT RELEASE.
inline constexpr std::size_t kDamperIndex = 0x20C;
inline constexpr std::size_t kKeyUpTrimSoft = 0x5A2;
inline constexpr std::size_t kSoftRelease = 0x410;
inline constexpr std::size_t kDamperFamily = 0x49C;
inline constexpr std::size_t kRecordDamper = 0x7A;
inline constexpr std::size_t kRecordSoftDamper = 0x7B;
// The first note with no damper and no key-up stroke (the layer's +0x370, less 1: 0xC00A3D80).
inline constexpr std::size_t kUndamped = 0x40D;
// A sustain record's hold rates, u24 in Q23 every 4 bytes, from a semitone above its root down to 12
// under it: the held voice's F17 (npno/damper.hpp).
inline constexpr std::size_t kRecordHold = 0x3F;
// Its rate on the loop, u24 in Q23: F17 there (npno/damper.hpp).
inline constexpr std::size_t kRecordLoopRate = 0x37;
// The sound's class (nd-matrix-1's file byte 0x44): 4 Clav, 5 grand, 6
// upright, ... PIANO TIMBRE's mode follows it (npno/timbre.hpp).
inline constexpr std::size_t kSoundClass = 0x18;

inline constexpr int kSustain = 0;
inline constexpr int kDamper = 1;   // the extra first voice's strokes, never played (touch.hpp)
inline constexpr int kRelease = 2;

struct Record {
    int index = 0;
    int root = 0;
    int kind = 0;
    int velocityLow = 0;
    std::size_t offset = 0;
    std::uint32_t frames = 0;
    int pages = 0;
    std::array<std::array<std::int64_t, 4>, 2> history{};
    std::uint32_t loopStart = 0;
    std::uint32_t loopLength = 0;
    // The level fields as the firmware keeps them: a 6.x file's own, a 5.x file's converted (fiveRecord).
    int bound = 0;  // velocityLow in positions T
    int threshold = 0;
    int level = 0;
    int step = 0;
    std::uint32_t rate = 0;
    int damper = 0;
    int softDamper = 0;
    HoldRates holdRates{};
    std::uint32_t loopRate = 0;
};

struct Header {
    nsmp::Container container;
    bool five = false;  // the 5.x generation
    int channels = 1;
    int soundClass = -1;
    bool harpsichord() const { return soundClass == kHarpsichord; }
    std::array<std::uint8_t, 128> keyMap{};
    std::array<int, 128> keySum{};
    std::array<int, 128> keyUpTrim{};
    std::array<int, 128> keyUpTrimSoft{};
    std::array<int, 128> damperByte{};  // the per-note byte
    int undamped = 128;                 // the first note with no damper
    bool softRelease = false;
    int damperFamily = -1;
    std::vector<Record> records;
    bool ok = false;
};

// What the Stage 4's loader makes of a 5.x record's level fields, raw in `rec`, the ones a 6.x file
// holds ready (the record converter 0xC0020088, VERIFIED run: tests/npno_five_cases.inc; the byte wrap
// and the negative level, which no file has, read in disassembly only, and the rate's index, 67 at
// most in the corpus, held in the table here). `last` is the
// bound of the root's record of this kind before it, -1 for none; `rateIndex` the root's kKeyUpRate byte.
inline void fiveRecord(Record& rec, int& last, int soundClass, int rateIndex) {
    rec.bound = 5 * rec.velocityLow & 0xFF;
    rec.step = 5 * rec.step & 0xFF;
    rec.level = rec.level < 0 ? 0x7FFF : 10 * rec.level;
    rec.level -= 2 * (rec.kind == kRelease ? rec.step : rec.bound);
    // a harpsichord's notes fall by a quarter of the others' 2 X (touch.hpp)
    if (rec.kind != kRelease && soundClass == kHarpsichord) rec.level = int(rec.level + 7.5 * rec.velocityLow);
    rec.level = std::int16_t(rec.level);
    rec.threshold = last < 0 ? 0 : rec.bound - (rec.bound - last) / 2;
    last = rec.bound;
    if (rec.kind == kRelease) rec.rate = kDamperFactor[std::size_t(std::min(20 + rateIndex, 100))];
}

// How many bytes from the file's start parseHeader reads, for a body at `body` with `count` records:
// to the stroke table's end and past it, since the last record's threshold lies in the bytes after it.
inline std::size_t headerEnd(std::size_t body, int count) {
    return body + kTable + std::size_t(count) * kRecord + kRecordThreshold + 1 - kRecord;
}

inline Header parseHeader(Bytes data) {
    Header h;
    h.container = nsmp::parseCbin(data);
    if (!h.container.ok || h.container.tag != "npno") return h;
    const std::size_t b = h.container.body;
    if (data.size() < b + kTable) return h;
    if (data[b] != 'C' || data[b + 1] != 'N' || data[b + 2] != 'S' || data[b + 3] != 'P')
        return h;
    h.five = nsmp::u16be(data, b + kVersion) <= 0x0450;   // 0xC00B8950: 0x0450 is version 5, 0x0464 6
    h.channels = nsmp::u16be(data, b + kChannels);
    if (h.channels != 1 && h.channels != 2) return h;

    // Expanding the per-key counts in key order is what assigns each record
    // its root; the record itself does not name it.
    const int count = nsmp::u16be(data, b + kStrokeCount);
    std::vector<int> roots;
    for (int key = 0; key < 128; ++key)
        for (int n = nsmp::u16be(data, b + kKeyCounts + 2 * std::size_t(key)); n > 0; --n)
            roots.push_back(key);
    if (int(roots.size()) != count) return h;
    if (data.size() < headerEnd(b, count)) return h;

    h.soundClass = data[b + kSoundClass];
    h.softRelease = data[b + kSoftRelease] != 0;
    h.damperFamily = data[b + kDamperFamily];
    h.undamped = data[b + kUndamped];
    const auto i8 = [&](std::size_t at) { return int(std::int8_t(data[at])); };
    const int trimUnit = h.five ? 2 : 1;   // 5.x: the loader halves the trims, toward 0 (0xC00B8D90)
    for (std::size_t note = 0; note < 128; ++note) {
        h.keyMap[note] = data[b + kKeyMap + note];
        h.keySum[note] = i8(b + kKeyBytes1 + note) + i8(b + kKeyBytes2 + note) + i8(b + kKeyByte3);
        h.keyUpTrim[note] = i8(b + kKeyUpTrim + note) / trimUnit;
        // T1 has 122 entries: the ARM reads it at min(note, 121).
        h.keyUpTrimSoft[note] = i8(b + kKeyUpTrimSoft + std::min<std::size_t>(note, 121)) / trimUnit;
        h.damperByte[note] = data[b + kDamperIndex + note];
    }
    h.records.reserve(std::size_t(count));
    std::array<int, 4> last{};   // fiveRecord's, per kind, of one root
    for (int i = 0; i < count; ++i) {
        const std::size_t r = b + kTable + std::size_t(i) * kRecord;
        Record rec;
        rec.index = i;
        rec.root = roots[std::size_t(i)];
        rec.kind = data[r + 0x0C];
        if (i == 0 || rec.root != roots[std::size_t(i) - 1]) last.fill(-1);
        rec.velocityLow = data[r + 0x0D];
        rec.offset = b + nsmp::u32be(data, r + 0x08);
        rec.frames = nsmp::u32be(data, r + 0x0E);
        rec.pages = nsmp::u16be(data, r + 0x12);
        for (std::size_t c = 0; c < 2; ++c)
            for (std::size_t k = 0; k < 4; ++k)
                rec.history[c][k] = std::int16_t(nsmp::u16be(data, r + 0x14 + 8 * c + 2 * k));
        rec.loopStart = nsmp::u32be(data, r + 0x24);
        rec.loopLength = nsmp::u32be(data, r + 0x28);
        rec.bound = rec.velocityLow;
        rec.threshold = data[r + kRecordThreshold];
        rec.level = std::int16_t(nsmp::u16be(data, r + kRecordLevel));
        rec.step = data[r + kRecordStep];
        rec.rate = nsmp::u24be(data, r + kRecordRate);
        rec.damper = data[r + kRecordDamper];
        rec.softDamper = data[r + kRecordSoftDamper];
        for (std::size_t k = 0; k < rec.holdRates.size(); ++k)
            rec.holdRates[k] = nsmp::u24be(data, r + kRecordHold + 4 * k);
        rec.loopRate = nsmp::u24be(data, r + kRecordLoopRate);
        if (h.five)
            fiveRecord(rec, last[std::size_t(rec.kind & 3)], h.soundClass, data[b + kKeyUpRate + std::size_t(rec.root)]);
        h.records.push_back(rec);
    }
    h.ok = true;
    return h;
}

// The same binomial predictor as NW1, over a flat history, newest last.
inline std::int64_t predict(int order, const std::array<std::int64_t, 4>& h) {
    std::int64_t acc = 0;
    for (int k = 0; k < order; ++k) acc += nsmp::kPredictor[std::size_t(order)][std::size_t(k)] * h[std::size_t(3 - k)];
    return acc;
}

// The predictor history one page hands the next, per channel, newest last.
using History = std::array<std::array<std::int64_t, 4>, 2>;
// One page's predictor output per channel, overlap included.
using Page = std::array<std::vector<std::int64_t>, 2>;

// Decodes the page at `at` (kPage * channels bytes) into `page`, and moves
// `hist` on to what the next page starts from. False when it is malformed.
// A page's first kOverlap frames repeat the end of the page before; the page
// after the first one contributes only the frames after them.
inline bool decodePage(const std::uint8_t* at, int channels, History& hist, Page& page) {
    const auto ch = std::size_t(channels);
    const std::size_t size = kPage * ch;
    const int order = at[1] >> 5;
    const int width = at[1] & 0x0F;
    if (order > 4 || width == 0) return false;

    auto h = hist;
    for (auto& g : page) g.clear();
    std::uint64_t buf = 0;
    int avail = 0;
    const std::uint64_t mask = (1ull << width) - 1;
    const std::int64_t sign = std::int64_t(1) << (width - 1);
    for (std::size_t k = 2; k < size; k += 2) {
        buf |= std::uint64_t((unsigned(at[k]) << 8) | at[k + 1]) << avail;
        avail += 16;
        while (avail >= width * channels) {
            for (std::size_t c = 0; c < ch; ++c) {
                auto v = std::int64_t(buf & mask);
                buf >>= width;
                avail -= width;
                if (v & sign) v -= std::int64_t(1) << width;
                const std::int64_t y = predict(order, h[c]) + v;
                h[c] = {h[c][1], h[c][2], h[c][3], y};
                page[c].push_back(y);
            }
        }
    }
    if (page[0].size() < kOverlap + 4) return false;
    const std::size_t tail = page[0].size() - kOverlap;
    for (std::size_t c = 0; c < ch; ++c)
        for (std::size_t k = 0; k < 4; ++k) hist[c][k] = page[c][tail - 4 + k];
    return true;
}

// One vector per channel, `frames` long. Empty when a page is malformed or runs
// past the file: a stroke that cannot be decoded whole is not decoded at all.
// The predictor runs in int64 over each page; only the output is narrowed.
inline std::vector<std::vector<nsmp::Sample>> decodeRecord(Bytes data, int channels,
                                                           const Record& rec) {
    const auto ch = std::size_t(channels);
    const std::size_t size = kPage * ch;
    std::vector<std::vector<nsmp::Sample>> out(ch);
    for (auto& o : out) o.reserve(rec.frames + kMaxPageFrames);
    Page page;
    auto hist = rec.history;

    for (int p = 0; p < rec.pages; ++p) {
        const std::size_t at = rec.offset + std::size_t(p) * size;
        if (at + size > data.size()) return {};
        if (!decodePage(data.data() + at, channels, hist, page)) return {};
        for (std::size_t c = 0; c < ch; ++c) {
            const std::size_t from = p ? kOverlap : 0;
            for (std::size_t k = from; k < page[c].size(); ++k)
                out[c].push_back(nsmp::toSample(page[c][k]));
        }
    }
    for (auto& o : out)
        if (o.size() > rec.frames) o.resize(rec.frames);
    return out;
}

// Where each page of `rec` starts and its attenuation byte, from the page
// heads alone; for a record decodeRecord has read whole.
inline std::vector<nsmp::Stroke::Page> pageAttenuations(Bytes data, int channels, const Record& rec) {
    const std::size_t size = kPage * std::size_t(channels);
    std::vector<nsmp::Stroke::Page> pages;
    pages.reserve(std::size_t(rec.pages));
    std::size_t start = 0;
    for (int p = 0; p < rec.pages; ++p) {
        const auto* head = data.data() + rec.offset + std::size_t(p) * size;
        pages.push_back({std::uint32_t(start), head[0]});
        start += (size - 2) * 8 / (std::size_t(head[1] & 0x0F) * std::size_t(channels)) - (p ? kOverlap : 0);
    }
    return pages;
}

// The records of `kind` as position tables (npno/keyup.hpp), per
// root by velocity bound.
inline PositionTables positionTables(const Header& h, int kind) {
    PositionTables tables;
    for (const auto& rec : h.records)
        if (rec.kind == kind && rec.root < 128)
            tables[std::size_t(rec.root)].push_back(
                {rec.threshold, rec.bound, rec.step, rec.level, rec.rate, rec.index, rec.damper, rec.softDamper,
                 rec.holdRates, rec.loopRate});
    for (auto& table : tables)
        std::stable_sort(table.begin(), table.end(),
                         [](const auto& a, const auto& b) { return a.velocityLow < b.velocityLow; });
    return tables;
}

// The instrument `h` describes, its strokes without audio (none `ok` yet):
// what loadInstrument and the streamed piano (stream.hpp) both fill.
inline nsmp::Instrument layout(const Header& h) {
    nsmp::Instrument inst;
    inst.container = h.container;

    // The key map sends each MIDI note to a root; a root's zone spans every
    // note sent to it.
    std::array<int, 128> low{}, high{};
    low.fill(-1);
    high.fill(-1);
    for (int note = 0; note < 128; ++note) {
        const int root = h.keyMap[std::size_t(note)];
        if (root >= 128) continue;
        if (low[std::size_t(root)] < 0) low[std::size_t(root)] = note;
        high[std::size_t(root)] = note;
    }

    inst.strokes.reserve(h.records.size());
    for (const auto& rec : h.records) {
        nsmp::Stroke s;
        s.index = rec.index;
        s.rootKey = rec.root;
        s.channels = h.channels;
        s.sampleRate = kSampleRate;
        if (rec.kind == kSustain && rec.loopLength > 0
            && std::size_t(rec.loopStart) + rec.loopLength <= rec.frames) {
            s.loopStart = std::ptrdiff_t(rec.loopStart);
            s.loopEnd = std::ptrdiff_t(rec.loopStart + rec.loopLength);
        } else {
            s.oneShot = true;
        }
        inst.strokes.push_back(std::move(s));
    }

    // The firmware's pick (npno/touch.hpp), the root's last sustain
    // stroke whose threshold is not above T, else its first; each run of T
    // one stroke wins is a zone.
    inst.touchPositions = true;
    inst.five = h.five;
    inst.keySum = h.keySum;
    inst.soundClass = h.soundClass;
    inst.softRelease = h.softRelease;
    inst.damperFamily = h.damperFamily;
    const auto sustain = positionTables(h, kSustain);
    inst.keyUp = positionTables(h, kRelease);
    inst.keyUpTrim = h.keyUpTrim;
    inst.keyUpTrimSoft = h.keyUpTrimSoft;
    for (int note = 0; note < 128; ++note)
        inst.damperIndex[std::size_t(note)] = note < h.undamped ? h.damperByte[std::size_t(note)] : -1;
    for (int root = 0; root < 128; ++root) {
        if (low[std::size_t(root)] < 0) continue;
        nsmp::Zone z;
        z.rootKey = root;
        z.keyLow = low[std::size_t(root)];
        z.keyHigh = high[std::size_t(root)];
        // A key-up record is a zone for the player's lookup (npno/keyup.hpp) to start.
        for (auto& rec : inst.keyUp[std::size_t(root)]) {
            z.index = z.stroke = rec.stroke;
            rec.zone = int(inst.releaseZones.size());
            inst.releaseZones.push_back(z);
        }
        // Each run of positions 0..255 that one sustain record wins is a zone.
        const auto& table = sustain[std::size_t(root)];
        if (table.empty()) continue;
        for (int from = 0; from < 256;) {
            const std::size_t pick = find(table, from);
            int to = from;
            while (to + 1 < 256 && find(table, to + 1) == pick) ++to;
            const PositionStroke& rec = table[pick];
            z.index = z.stroke = rec.stroke;
            z.velocityLow = from;
            z.velocityHigh = to;
            z.level = rec.level;
            z.bound = rec.velocityLow;
            z.damper = rec.damper;
            z.softDamper = rec.softDamper;
            z.holdRates = rec.holdRates;
            z.loopRate = rec.loopRate;
            inst.map.zones.push_back(z);
            from = to + 1;
        }
    }

    inst.map.ok = true;
    inst.ok = true;
    return inst;
}

// Per stroke, whether a zone plays it. The damper strokes (kind 1) have none.
inline std::vector<bool> playedStrokes(const nsmp::Instrument& inst) {
    std::vector<bool> played(inst.strokes.size());
    for (const auto* zones : {&inst.map.zones, &inst.releaseZones})
        for (const auto& z : *zones) played[std::size_t(z.stroke)] = true;
    return played;
}

// A stroke decoded whole is playable; one with no audio is not, since the
// player indexes into it.
inline bool decodedWhole(const std::vector<std::vector<nsmp::Sample>>& audio, const Record& rec) {
    return rec.frames > 0 && !audio.empty() && audio[0].size() == rec.frames;
}

// Stroke `s` of layout()'s, decoded whole.
inline void loadStroke(nsmp::Stroke& s, Bytes data, const Header& h) {
    const auto& rec = h.records[std::size_t(s.index)];
    s.audio.channels = decodeRecord(data, h.channels, rec);
    s.ok = decodedWhole(s.audio.channels, rec);
    if (s.ok) s.pages = pageAttenuations(data, h.channels, rec);
}

inline nsmp::Instrument loadInstrument(Bytes data) {
    const auto h = parseHeader(data);
    if (!h.ok) return {};
    auto inst = layout(h);
    for (auto& s : inst.strokes) loadStroke(s, data, h);
    return inst;
}

}  // namespace nordvst::npno

#endif  // NORDVST_NPNO_HPP