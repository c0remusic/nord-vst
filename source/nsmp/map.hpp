// The `map` section of a Nord Sample Library file: the keyboard layout.
//
// A port of the layout logic in tools/nsmp_to_sfz.py, deduced from bytes across
// a 235-file corpus rather than from documentation. Three arrangements are
// known and the version field does not select between them — see `parseMap`.

#ifndef NORDVST_NSMP_MAP_HPP
#define NORDVST_NSMP_MAP_HPP

#include "nsmp.hpp"
#include "../npno/keyup.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <future>
#include <numeric>
#include <optional>
#include <system_error>
#include <thread>
#include <vector>

namespace nordvst::nsmp {

inline constexpr std::size_t kNotes = 128;
inline constexpr std::size_t kPrefix = 6;      // global level and detune
inline constexpr std::size_t kZoneHeader = 32; // codec 4 only
inline constexpr std::size_t kPad = 2;         // 6 on 45 codec 4 files (detail::readOneVoice)

// One sampled region: a root key, the span of keys it covers, and the velocity
// window it answers to.
struct Zone {
    int index = 0;
    int rootKey = 0;
    int keyLow = 0;
    int keyHigh = 0;
    int globalId = 0;
    int velocityLow = 0;
    int velocityHigh = 127;
    // False: every key plays the stroke at its recorded pitch (codec 4, record byte 3 at 1).
    bool tracksKey = true;
    // Index of the stroke this zone plays, set by the loader; -1 when none.
    // `.nsmp` joins by root, `.npno` by record, since its velocity layers
    // share one root.
    int stroke = -1;
    // `.npno`: the stroke record's level offset (npno/touch.hpp).
    int level = 0;
    // Its velocity bound (npno/keyup.hpp), its damper index, under SOFT RELEASE the second,
    // its hold rates, the held voice's F17 by the note, and the loop's, Q23 (npno/damper.hpp).
    int bound = 0;
    int damper = 0;
    int softDamper = 0;
    npno::HoldRates holdRates{};
    std::uint32_t loopRate = 0;
};

// One MIDI note's row.
struct NoteRow {
    std::uint32_t level = kUnityLevel;   // its first three bytes, u24 (Instrument::levelOf)
    std::array<int, 4> partners{};   // codec 4: SYNTH UNISON's neighbour keys (unison.hpp)
};

// The codec 4 header after the rows, what SYNTH UNISON takes of it (unison.hpp).
struct UnisonHeader {
    bool neighbours = false;   // the copies play neighbour zones (mode 1)
    int topKey = 0;            // no partner above it
    bool oneVoice = false;     // the sound plays as under OFF at every setting
    struct Setting {           // UNISON 1, 2, 3
        int fine = 0;                       // the detune, x 25 in Q16 semitones
        float strong = 0.0f, weak = 0.0f;   // the pan's two gains, equal-power
        float level = 0.0f;                 // the centred voice's, under 3
    };
    std::array<Setting, 3> settings{};
};

struct MapLayout {
    const char* name = "";
    std::size_t rowWidth = 0;
    std::size_t notesAt = kPrefix;
    std::size_t zonesAt = 0;
    std::size_t recordWidth = 0;
};

struct MapSection {
    MapLayout layout;
    std::vector<Zone> zones;
    std::vector<NoteRow> notes;
    std::optional<UnisonHeader> unison;   // codec 4
    std::uint32_t level = kUnityLevel;   // the prefix's first three bytes, u24 (Instrument::levelOf)
    int detune = 0;   // the prefix's signed tail, the whole sound's fine tune in 1/256 semitone
    bool ok = false;
};

namespace detail {

inline std::vector<MapLayout> mapCandidates(bool codec4) {
    if (codec4)
        return {MapLayout{"codec4", 10, kPrefix, kPrefix + kNotes * 10 + kZoneHeader, 16}};
    // Both codec 3 variants replace codec 4's 32-byte zone-table header with a
    // single count byte. 205 of 233 factory files take the 11-byte record, 28
    // take the 16-byte one, and the section version does not distinguish them.
    return {
        MapLayout{"codec3/rec11", 6, kPrefix, kPrefix + kNotes * 6 + 1, 11},
        MapLayout{"codec3/rec16", 6, kPrefix, kPrefix + kNotes * 6 + 1, 16},
    };
}

inline std::vector<Zone> readZones(Bytes payload, const MapLayout& layout,
                                   std::size_t count, bool codec4) {
    std::vector<Zone> zones;
    zones.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t at = layout.zonesAt + i * layout.recordWidth;
        if (at + layout.recordWidth > payload.size()) return {};
        const auto* z = payload.data() + at;
        Zone zone;
        zone.index = int(i);
        zone.rootKey = z[0];
        zone.keyHigh = z[1];
        const bool wide = layout.recordWidth >= 16;
        // An 11-byte record carries no low key: zones tile upward, so the low
        // edge is the previous zone's high plus one. Filled below, once the
        // zones are in root order — which is the only place that knows it.
        zone.keyLow = wide ? z[2] : -1;
        zone.globalId = wide ? z[11] : z[8];
        zone.velocityLow = wide ? z[14] : 0;
        zone.velocityHigh = wide ? z[15] : 127;
        // loaded at 0xC01D8B70, read by the pitch block at 0xC01E14D0; not known on codec 3
        zone.tracksKey = !(codec4 && z[3] == 1);
        zones.push_back(zone);
    }
    return zones;
}

inline void fillLowKeys(std::vector<Zone>& zones) {
    std::vector<Zone*> ordered;
    ordered.reserve(zones.size());
    for (auto& z : zones) ordered.push_back(&z);
    std::sort(ordered.begin(), ordered.end(),
              [](const Zone* a, const Zone* b) { return a->rootKey < b->rootKey; });
    int previousHigh = -1;
    for (auto* z : ordered) {
        if (z->keyLow < 0) z->keyLow = previousHigh + 1;
        previousHigh = z->keyHigh;
    }
}

inline std::vector<NoteRow> readNotes(Bytes payload, const MapLayout& layout) {
    std::vector<NoteRow> rows;
    rows.reserve(kNotes);
    for (std::size_t n = 0; n < kNotes; ++n) {
        const std::size_t at = layout.notesAt + n * layout.rowWidth;
        if (at + layout.rowWidth > payload.size()) break;
        NoteRow row;
        row.level = u24be(payload, at);
        if (layout.rowWidth >= 10)
            for (std::size_t i = 0; i < row.partners.size(); ++i)
                row.partners[i] = payload[at + 6 + i];
        rows.push_back(row);
    }
    return rows;
}

// The codec 4 header at `at` (parser 0xC01D85B8 .. 0xC01D8980): mode, top key, three u16
// detunes, two bytes, three pans, four bytes, three u24 levels. A pan's share is half its byte
// over 100 plus a half, its gains the roots of the share and of the rest. The parser's values,
// not its operations: it takes the roots with pow and passes a level through decibels.
inline UnisonHeader readUnison(Bytes payload, std::size_t at) {
    UnisonHeader h;
    h.neighbours = payload[at] != 0;
    h.topKey = payload[at + 1];
    for (std::size_t i = 0; i < h.settings.size(); ++i) {
        auto& s = h.settings[i];
        s.fine = u16be(payload, at + 2 + 2 * i);
        // capped: no library pan is over 100, and the firmware's root of a negative rest is NaN
        const float share = std::min(float(payload[at + 10 + i] >> 1) / 100.0f + 0.5f, 1.0f);
        s.strong = float(std::sqrt(double(share)));
        s.weak = float(std::sqrt(double(1.0f - share)));
        s.level = float(u24be(payload, at + 17 + 3 * i)) / float(kUnityLevel);
    }
    return h;
}

// What follows the zone records at `at` (0xC01D95EC .. 0xC01D9644): past 3 bytes, a u32 that is
// not zero has a byte after it, 1 on a sound without UNISON. 45 library files have it, 2 at 1.
inline bool readOneVoice(Bytes payload, std::size_t at) {
    return at + 4 < payload.size()
           && (payload[at] | payload[at + 1] | payload[at + 2] | payload[at + 3]) != 0 && payload[at + 4] == 1;
}

}  // namespace detail

// Choose the layout the bytes actually support.
//
// The test is **root-key agreement**: the set of root keys in the zone table
// must equal the set read from the `stk` section headers. That is far stronger
// than a length check — a wrong split can coincidentally predict the right
// section size, but it will not reproduce fifteen specific root notes — and it
// is what lets a new variant be accepted on evidence rather than on a version
// number.
inline MapSection parseMap(Bytes payload, const std::vector<int>& strokeRoots,
                           bool codec4) {
    MapSection out;
    std::vector<int> want = strokeRoots;
    std::sort(want.begin(), want.end());

    for (const auto& layout : detail::mapCandidates(codec4)) {
        if (layout.zonesAt + strokeRoots.size() * layout.recordWidth > payload.size())
            continue;
        auto zones = detail::readZones(payload, layout, strokeRoots.size(), codec4);
        if (zones.empty()) continue;

        std::vector<int> got;
        got.reserve(zones.size());
        for (const auto& z : zones) got.push_back(z.rootKey);
        std::sort(got.begin(), got.end());
        if (got != want) continue;

        detail::fillLowKeys(zones);
        out.layout = layout;
        out.zones = std::move(zones);
        out.notes = detail::readNotes(payload, layout);
        out.level = u24be(payload, 0);
        out.detune = std::int32_t(u24be(payload, 3) << 8) >> 8;
        if (codec4) {
            out.unison = detail::readUnison(payload, layout.zonesAt - kZoneHeader);
            out.unison->oneVoice = detail::readOneVoice(payload, layout.zonesAt + strokeRoots.size() * layout.recordWidth);
        }
        out.ok = true;
        return out;
    }
    return out;  // ok == false: refuse rather than guess
}

// --- a whole file -----------------------------------------------------------

// The amp attack of a sample's softest notes, along the keyboard, as ATTACK knob values (0..127): at key 36 and
// below, at key 60, and at key 84 and above; all 0, every velocity has ATTACK's own. VERIFIED (run of OS v1.66's
// ARM, from the file to its table at 0xC01BBE4C, every entry: tools/ns4_sample_attack_oracle.py). What else that
// table does is not ported (docs/references.md).
struct SoftAttack {
    int low = 0, mid = 0, high = 0;

    // The rate index (synth/adr.h attackIndex) for `note`, OCTAVE SHIFT's octaves in it.
    [[nodiscard]] int index(int note) const {
        const int from = std::clamp(note, 36, 84) - 60;
        return (24 * mid + from * (from < 0 ? mid - low : high - mid)) / 24 - 64;
    }
};

// What a sample sets on the layer it is put on, from its `sty` section, in the steps of the panel's
// parameters (patch-nav ticket 28).
struct OwnSettings {
    int release = 0;                  // AMP ENV RELEASE, 0..127
    int velocity = 0;                 // AMP ENV VELOCITY, 0..3
    std::optional<int> vibratoRate;   // 0..127; none where the file gives none
    SoftAttack softAttack;            // not a parameter: read at each note-on
};

inline std::optional<OwnSettings> parseSty(Bytes b, std::uint32_t version) {
    OwnSettings own;
    if (version == 17 && b.size() >= 92) {
        // VERIFIED: OS v1.66's 0xC01106AC, run on 12 files and on 17 patched copies of one, every value equal
        own.release = std::max({b[79], b[80], b[81]});
        if (b[90] == 0) own.velocity = b[3] <= 3 ? b[3] : 0;
        else own.velocity = b[3] > 3 ? 0 : b[3] > 1 ? 3 : b[3] == 1 ? 2 : b[4] == 6 ? 0 : 1;
        if (b[7] != 0) own.vibratoRate = (b[7] - 1) * 127 / 126;
        // a byte over 127, which no library file has, is held there: the plugin's own guard
        const auto knob = [&](std::size_t at) { return std::min<int>(b[at], 127); };
        if (b[88] != 0) own.softAttack = {knob(82), knob(83), knob(84)};
        return own;
    }
    if (version == 7 && b.size() == 24) {
        // INFERRED: the Stage 4 refuses a 3.x file. Over the 46 sounds of the library in both formats, byte 3 is
        // the 4.x RELEASE on 21 (shuffled, 10 at most in 300 draws), byte 4 in thirds of 127 its VELOCITY on 29
        // (24 at most); no byte follows the vibrato's rate.
        own.release = std::min<int>(b[3], 127);
        own.velocity = std::min((b[4] * 3 + 63) / 127, 3);
        return own;
    }
    return std::nullopt;
}

struct Instrument {
    Container container;
    MapSection map;
    std::optional<OwnSettings> own;   // `.nsmp3` and `.nsmp4`
    std::vector<Stroke> strokes;
    // Key-off strokes, played when a key comes up. Empty for `.nsmp`. On a
    // `.npno`, one zone per record, which `keyUp` picks from.
    std::vector<Zone> releaseZones;
    // `.npno`: each root's key-up records, and each note's level trim,
    // without and with SOFT RELEASE (npno/keyup.hpp).
    npno::PositionTables keyUp;
    std::array<int, 128> keyUpTrim{};
    std::array<int, 128> keyUpTrimSoft{};
    // `.npno`: `map.zones` span velocity positions T rather than MIDI
    // velocities, and a note's level takes its key sum (npno/touch.hpp).
    bool touchPositions = false;
    bool five = false;   // `.npno` 5.x: its own key-up lookup (npno/keyup.hpp), and DYN COMP OFF
    std::array<int, 128> keySum{};
    int soundClass = -1;  // PIANO TIMBRE's family (npno/timbre.hpp)
    [[nodiscard]] bool harpsichord() const { return soundClass == npno::kHarpsichord; }
    // `.npno` key-up damper (npno/damper.hpp): its family, each note's
    // table index (-1, undamped), and whether SOFT RELEASE acts on the sound.
    int damperFamily = -1;
    std::array<int, 128> damperIndex{};
    bool softRelease = false;
    bool ok = false;

    // The zone's stroke if it can play: decoded, with audio; none otherwise.
    [[nodiscard]] const Stroke* strokeFor(const Zone& zone) const {
        if (zone.stroke < 0 || std::size_t(zone.stroke) >= strokes.size()) return nullptr;
        const auto& s = strokes[std::size_t(zone.stroke)];
        return s.ok && !s.audio.channels.empty() ? &s : nullptr;
    }

    // The level `stroke` plays at on `key`, 1 for a sample as stored: the sound's, the key's and the
    // stroke's, as the Stage 4's ARM multiplies them (OS v1.66: the rows at 0xC01D7F34 when the
    // sound loads, the stroke at 0xC01E5EEC into a word per key, which the note-on reads, 0xC01E0BE8). VERIFIED, bit for bit, on
    // tests/sample_unison_cases.inc. The ARM's word is 64 times it: the SY chip multiplies its ring,
    // which holds the sample / 8192 x 2^-6, by that word.
    // ASSUMED, of files the Stage 4 refuses (it asks for map version 0x15, codec 4's): the bytes mean
    // the same on codec 3; versions 1 and 2 play at 1. The plugin's own: a level at 0 counts as
    // unity (a stroke's, its exponent too). The ARM tests none of the three, so there the sound would
    // be silent; no library file has one.
    [[nodiscard]] float levelOf(int key, const Stroke& stroke) const {
        if (container.legacy) return 1.0f;
        const auto set = [](std::uint32_t level) { return level != 0 ? level : kUnityLevel; };
        const std::uint32_t row = std::size_t(key) < map.notes.size() ? map.notes[std::size_t(key)].level : kUnityLevel;
        const auto note = std::int64_t(std::uint64_t(set(map.level)) * set(row) >> 23 << 3);
        const auto q23 = std::min<std::int64_t>(note * set(stroke.level) >> 23 << 1, 0x7FFFFF);
        return std::ldexp(float(q23), (stroke.level != 0 ? stroke.exponent : kUnityExponent) - kUnityExponent - 18);
    }

    // A stroke that can play has two channels.
    [[nodiscard]] bool stereo() const {
        for (const auto& s : strokes)
            if (s.ok && s.audio.channels.size() > 1) return true;
        return false;
    }

    // The zone a note falls in at a given velocity. Zones tile the keyboard, so
    // the first containing zone is the answer.
    [[nodiscard]] const Zone* zoneFor(int note, int velocity) const {
        return find(map.zones, note, velocity);
    }

    // The key-up record the firmware plays for `note` (`.npno`), its held
    // voice fallen to `a` (npno/keyup.hpp); nullptr where the root has none.
    [[nodiscard]] const npno::PositionStroke* keyUpFor(int note, const npno::HeldVoice& held, int a) const {
        if (damperIndex[std::size_t(note)] < 0) return nullptr;   // no damper there (npno/damper.hpp)
        const auto& table = keyUp[std::size_t(held.root)];
        const int offset = npno::keyUpOffset(keySum[std::size_t(note)]);
        return harpsichord() ? npno::harpsichordKeyUp(table, a, offset)
                             : npno::keyUpStroke(table, held.position, held.fine, a, offset, five);
    }

    // That record's level, Q23; `soft`, under SOFT RELEASE.
    [[nodiscard]] std::uint32_t keyUpLevel(int note, const npno::HeldVoice& held, int a,
                                           const npno::PositionStroke& rec, bool soft) const {
        return npno::keyUpQ23(rec.level, a, held.dynShare, (soft ? keyUpTrimSoft : keyUpTrim)[std::size_t(note)]);
    }

    [[nodiscard]] const Zone* releaseZoneFor(int note, int velocity) const {
        return find(releaseZones, note, velocity);
    }

private:
    static const Zone* find(const std::vector<Zone>& zones, int note, int velocity) {
        for (const auto& z : zones)
            if (note >= z.keyLow && note <= z.keyHigh
                && velocity >= z.velocityLow && velocity <= z.velocityHigh)
                return &z;
        return nullptr;
    }
};

// The file's keyboard map, no stroke decoded: `map` is ok when it read. The sections of the
// strokes go to `strokeSections`.
inline Instrument loadLayout(Bytes data, std::vector<Section>& strokeSections) {
    Instrument inst;
    inst.container = parseCbin(data);
    if (!inst.container.ok) return inst;

    const auto sections = walkSections(data, inst.container.body, data.size(),
                                       inst.container.legacy);
    std::optional<Section> mapSection;
    for (const auto& s : sections) {
        if (s.tag == "stk") strokeSections.push_back(s);
        else if (s.tag == "map" && !mapSection) mapSection = s;
        else if (s.tag == "sty") inst.own = parseSty(data.subspan(s.offset, s.size), s.version);
    }
    if (strokeSections.empty() || !mapSection) return inst;

    std::vector<int> roots;
    roots.reserve(strokeSections.size());
    for (const auto& s : strokeSections) roots.push_back(data[s.offset + 0x05]);

    inst.map = parseMap(data.subspan(mapSection->offset, mapSection->size), roots,
                        inst.container.codec4);
    return inst;
}

inline Instrument loadInstrument(Bytes data) {
    std::vector<Section> strokeSections;
    Instrument inst = loadLayout(data, strokeSections);
    if (!inst.map.ok) return inst;

    // The strokes decode apart, each into its own slot, on every core and the largest first: a load
    // takes about its largest stroke, or its share of the whole, rather than the sum (post-v1
    // ticket 01: over 400 ms on one core for the slowest sound of the library).
    inst.strokes.resize(strokeSections.size());
    std::vector<std::size_t> order(strokeSections.size());
    std::iota(order.begin(), order.end(), std::size_t(0));
    std::sort(order.begin(), order.end(),
              [&](std::size_t a, std::size_t b) { return strokeSections[a].size > strokeSections[b].size; });
    std::atomic<std::size_t> next{0};
    const auto decode = [&] {
        for (std::size_t n = next++; n < order.size(); n = next++) {
            const auto i = order[n];
            const auto& s = strokeSections[i];
            inst.strokes[i] = decodeStroke(data.subspan(s.offset, s.size), inst.container, int(i));
        }
    };
    // A helper's future waits for it when destroyed and throws what it threw from get(): whatever
    // fails, every helper is done before this returns or throws.
    std::vector<std::future<void>> helpers;
    const auto threads = std::min<std::size_t>(std::max(1u, std::thread::hardware_concurrency()), order.size());
    try {
        for (std::size_t t = 1; t < threads; ++t) helpers.push_back(std::async(std::launch::async, decode));
    } catch (const std::system_error&) {}   // no more threads: the ones made, and this one, do the rest
    decode();
    for (auto& h : helpers) h.get();
    // Zones are keyed by root, and every stroke carries its own root, so this
    // is the join between the keyboard layout and the audio: the first good
    // stroke on the zone's root.
    for (auto& z : inst.map.zones)
        for (const auto& s : inst.strokes)
            if (s.ok && s.rootKey == z.rootKey) {
                z.stroke = s.index;
                break;
            }
    inst.ok = true;
    return inst;
}

}  // namespace nordvst::nsmp

#endif  // NORDVST_NSMP_MAP_HPP
