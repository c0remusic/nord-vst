// SYNTH UNISON in SAMPLES mode (nsmp/unison.hpp) against the voices the Stage 4's ARM starts, on
// the library files the firmware ran with (tools/ndm1_sample_unison_oracle.py).
//
// Per note-on (tests/sample_unison_cases.inc):
//   1. as many copies, each with the firmware's key, fine word and two gain words, bit for bit;
//      and the firmware's level (Instrument::levelOf; the firmware's word is 64 times it), bit for bit;
//   2. the zone of the copy's key has the root of the zone the firmware played;
//   3. its pitch: the increment Playback::incrementFor and the fine tune give, times the zone's
//      pitch word, over the played key's semitones, is one constant for every voice (the DSP's
//      step is inverse to the word), within kCents: the firmware truncates the stroke's rate to
//      1/3072 octave, 0.39 cent. That proves the root, the rate and the fine tune: the key's own
//      semitones are put in on both sides (the DSP adds them, ASSUMED equal temperament).
// Then mode 0's detune table, its 384 words.
// Known-bad, each must miss: the partner taken as the next root above (PIANO UNISON's rule), the
// loader's D == B exception left out, the top key not looked at, the one-voice byte not looked at,
// the main voice's level the same for every sound, the level without the key's row or without the
// stroke's exponent, the fine tune left out or the other way round,
// a zone that does not track the key taken as one that does, and the pitch taken from the row's first
// three bytes (how incrementFor read them until this test).
//
// Usage:
//     sample_unison_test <content/samples>

#include "../source/nsmp/player.hpp"
#include "../source/nsmp/unison.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

using namespace nordvst;

namespace {

struct Case {
    const char* sample;
    int unison, note, velocity, copy, key, root, fine;
    std::uint32_t left, right, word, level;
};

#include "sample_unison_cases.inc"

constexpr double kCents = 0.4;

int failures = 0;

void check(bool ok, const std::string& what) {
    if (!ok) {
        ++failures;
        std::printf("  FAIL  %s\n", what.c_str());
    }
}

// A file's map and what the pitch needs of its strokes, without their audio.
struct Sound {
    nsmp::Instrument inst;
    std::map<int, nsmp::Stroke> strokeOfRoot;   // their headers
};

Sound read(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in), {}};
    const nsmp::Bytes data(bytes);
    Sound out;
    std::vector<nsmp::Section> strokes;
    out.inst = nsmp::loadLayout(data, strokes);
    if (!out.inst.map.ok) return out;
    for (const auto& s : strokes) {
        const auto header = nsmp::strokeHeader(data.subspan(s.offset, s.size));
        out.strokeOfRoot.emplace(header.rootKey, header);
    }
    return out;
}

double cents(double ratio) { return 1200.0 * std::log2(ratio); }

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: sample_unison_test <content/samples>\n");
        return 2;
    }
    std::map<std::string, Sound> sounds;
    int rootAbove = 0, noException = 0, noTop = 0, noFlag = 0, oneLevel = 0, noFine = 0, flipped = 0, rowPitch = 0,
        tracked = 0, noRow = 0, noExponent = 0;
    double worst = 0.0;
    std::size_t notes = 0;
    for (std::size_t i = 0; i < std::size(kCases);) {
        const Case& first = kCases[i];
        std::size_t end = i + 1;
        while (end < std::size(kCases) && kCases[end].copy > 0) ++end;
        const int count = int(end - i);
        const Case* voices = kCases + i;
        i = end;
        ++notes;

        auto [it, fresh] = sounds.try_emplace(first.sample);
        if (fresh) it->second = read(std::string(argv[1]) + "/" + first.sample);
        const auto& inst = it->second.inst;
        const std::string at = std::string(first.sample) + " U" + std::to_string(first.unison) + " n"
                               + std::to_string(first.note) + " v" + std::to_string(first.velocity);
        if (!inst.map.ok) {
            check(false, at + ": the file does not load");
            continue;
        }
        const auto copies = nsmp::unisonCopies(inst.map, first.note, first.unison);
        check(copies.count == count, at + ": " + std::to_string(copies.count) + " copies, firmware " + std::to_string(count));
        for (int c = 0; c < std::min(count, copies.count); ++c) {
            const Case& want = voices[c];
            const auto& got = copies.copy[std::size_t(c)];
            const std::string voice = at + " copy " + std::to_string(c);
            check(got.key == want.key, voice + ": key " + std::to_string(got.key) + ", firmware " + std::to_string(want.key));
            check(got.fine == want.fine, voice + ": fine " + std::to_string(got.fine) + ", firmware " + std::to_string(want.fine));
            check(std::bit_cast<std::uint32_t>(got.left) == want.left && std::bit_cast<std::uint32_t>(got.right) == want.right,
                  voice + ": gains " + std::to_string(got.left) + " / " + std::to_string(got.right) + ", firmware "
                      + std::to_string(std::bit_cast<float>(want.left)) + " / " + std::to_string(std::bit_cast<float>(want.right)));
            const auto* zone = inst.zoneFor(got.key, want.velocity);
            check(zone != nullptr && zone->rootKey == want.root, voice + ": root " + std::to_string(zone ? zone->rootKey : -1)
                                                                     + ", firmware " + std::to_string(want.root));
            if (zone == nullptr) continue;

            // the constant: the word at key 60 of a stroke at the firmware's rate (nd-matrix-1
            // synth-sample-kernel-rule.md section 7), 0x3C458580
            constexpr double kSyRate = fx::sharc::kFirmwareRateHz;
            const double unity = double(std::bit_cast<float>(0x3C458580u));
            const nsmp::Stroke& stroke = it->second.strokeOfRoot.at(zone->rootKey);
            const float level = inst.levelOf(got.key, stroke);
            const float word = std::bit_cast<float>(want.level) / 64.0f;   // a power of two: exact
            check(level == word, voice + ": level " + std::to_string(level) + ", firmware " + std::to_string(word));
            noRow += inst.levelOf(128, stroke) != word;
            auto flat = stroke;
            flat.exponent = nsmp::kUnityExponent;
            noExponent += inst.levelOf(got.key, flat) != word;
            const double increment = nsmp::Playback::incrementFor(want.note, *zone, stroke, kSyRate);
            const double firmware = std::exp2((want.note - 60) / 12.0) * unity / double(std::bit_cast<float>(want.word));
            const double off = std::abs(cents(increment * got.ratio() / firmware));
            worst = std::max(worst, off);
            check(off < kCents, voice + ": pitch " + std::to_string(off) + " cents off the firmware's");
            flipped += std::abs(cents(increment / got.ratio() / firmware)) >= kCents;
            noFine += std::abs(cents(increment / firmware)) >= kCents;
            auto root = *zone;
            root.tracksKey = true;
            tracked += !zone->tracksKey
                       && std::abs(cents(nsmp::Playback::incrementFor(want.note, root, stroke, kSyRate) * got.ratio() / firmware)) >= kCents;
            // known-bad: the row's level as a pitch ratio
            const double row = double(it->second.inst.map.notes[std::size_t(want.note)].level) / nsmp::kUnityLevel
                               * stroke.sampleRate / kSyRate;
            rowPitch += std::abs(cents(row * got.ratio() / firmware)) >= kCents;
        }

        // the plausible wrong readings, on the first partner
        if (first.unison == 0 || !inst.map.unison->neighbours) continue;
        const auto& header = *inst.map.unison;
        const auto& bytes = inst.map.notes[std::size_t(first.note)].partners;
        noTop += count == 1 && first.note > header.topKey && nsmp::unisonPartners(first.note, bytes).count > 0;
        auto other = inst.map;
        other.unison->oneVoice = false;
        noFlag += nsmp::unisonCopies(other, first.note, first.unison).count != count;
        other.unison->settings[2].level = 0.50120258f;   // Kalimba's, 191 files'
        oneLevel += count == 3
                    && std::bit_cast<std::uint32_t>(nsmp::unisonCopies(other, first.note, first.unison).copy[0].left) != voices[0].left;
        if (count < 2) continue;
        int above = 128;
        for (const auto& z : inst.map.zones)
            if (z.rootKey > first.root) above = std::min(above, z.rootKey);
        rootAbove += above != voices[1].root;
        auto plain = bytes;
        plain[2] = plain[3] = -1;   // C and D unread
        noException += nsmp::unisonPartners(first.note, plain).first != voices[1].key;
    }
    for (int u = 1; u < nsmp::kUnisonSettings; ++u)
        for (int k = 0; k < 128; ++k)
            check(nsmp::unisonSpread(k, u) == kSpread[u - 1][k],
                  "spread U" + std::to_string(u) + " key " + std::to_string(k) + ": " + std::to_string(nsmp::unisonSpread(k, u))
                      + ", firmware " + std::to_string(kSpread[u - 1][k]));

    std::printf("sample_unison: %zu voices of %zu notes on %zu sounds, pitch within %.3f cents\n", std::size(kCases), notes,
                sounds.size(), worst);
    std::printf("  known-bad misses: next root above %d, no D == B exception %d, no top key %d, no one-voice byte %d, "
                "one level %d, no fine %d, fine the other way %d, pitch from the row %d, every zone tracked %d, "
                "level without the row %d, without the exponent %d\n",
                rootAbove, noException, noTop, noFlag, oneLevel, noFine, flipped, rowPitch, tracked, noRow, noExponent);
    check(rootAbove > 0 && noException > 0 && noTop > 0 && noFlag > 0 && oneLevel > 0 && noFine > 0 && flipped > 0
              && rowPitch > 0 && tracked > 0 && noRow > 0 && noExponent > 0,
          "known-bad: a wrong reading matches every case");
    if (failures) {
        std::printf("%d failures\n", failures);
        return 1;
    }
    std::printf("all tests passed\n");
    return 0;
}
