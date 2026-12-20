// SYNTH UNISON in SAMPLES mode, as the Stage 4's ARM plays it (OS v1.66): which keys' zones a
// note sounds, and each voice's fine tune and gains. No DSP: the ARM only starts and words voices.
//
// The `\0map` section (version 0x15, the one the loader asks for) carries all of it:
//   - each key's row has four key bytes A, B, C, D at +6: the neighbours whose zones its copies
//     play. The loader (0xC01D7DFC .. 0xC01D8064) sorts them into two partner keys and their
//     number n (unisonPartners). Its fourth product, m, is only read by the sounds that change
//     zone from strike to strike (below).
//   - the 32-byte header after the rows (parser 0xC01D85B8 .. 0xC01D8A5C) has the mode, the top
//     key, and for UNISON 1, 2 and 3 a detune, a pan and the main voice's level (UnisonHeader).
// Setting edit 0x12C rewrites the layer's tables (0xC01E5404 .. 0xC01E57B4); the voice update
// 0xC01E00AC reads a row of them per voice: the copy's key, its fine tune (voice + 0x74) and its
// two gains (voice + 0x7C, + 0x80).
//
//   mode 1 (neighbours):  n is 0 above the top key.
//     OFF      one voice at unity
//     1, 2, 3  n = 0: one voice, (strong, weak)
//              n > 0: the note (strong, weak) up by the detune, its first partner (weak, strong) down
//     3, n = 2: the note at the level, centred and in tune, then the first partner (strong, weak)
//              up and the second (weak, strong) down
//   mode 0 (one zone a key):  no partner, no header value read.
//     OFF      one voice at 1.3 on both sides
//     1, 2, 3  two voices on the note's own zone, 0.36 / 0.93 and its mirror, up and down by
//              the table 0xC02FB354[key + 128 setting]
// A sound whose map ends with the one-voice byte plays as under OFF at every setting
// (map + 0x278, read at 0xC01E5494 and 0xC01E560C).
// Every fine word also has the map prefix's detune, x 256 (0xC01E0BF8). It raises the pitch: the
// pitch block (0xC01E14B8) subtracts it from the exponent of a word the DSP's step is inverse to.
//
// VERIFIED: every key, fine word, gain and root of tests/sample_unison_cases.inc, bit for bit,
// on 29 sounds run in the ARM harness (tools/ndm1_sample_unison_oracle.py), and mode 0's table
// over its 384 words (tests/sample_unison_test.cpp).
// ASSUMED: the two gains are the left and the right channel's (no read of them was reached: it is
// past the harness's DSP acknowledge), as PIANO UNISON's pan words are (npno/unison.hpp); a copy
// sounds at the played note's pitch, whatever its zone (the key enters on the DSP side).
//
// Not here (docs/references.md, "SYNTH UNISON in SAMPLES"): header byte 29, which changes the
// copies' order from strike to strike; a map whose first A byte is 0xFF (none in the library);
// codec 3, whose map has neither partners nor header: it plays one voice.

#ifndef NORDVST_NSMP_UNISON_HPP
#define NORDVST_NSMP_UNISON_HPP

#include "map.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>

namespace nordvst::nsmp {

inline constexpr int kUnisonSettings = 4;   // OFF, 1, 2, 3

// A key's two partner keys and how many of them its copies may play (0xC01D7DFC .. 0xC01D8064).
struct UnisonPartners {
    int first = 0, second = 0;
    int count = 0;
};

inline UnisonPartners unisonPartners(int key, const std::array<int, 4>& bytes) {
    const auto [a, b, c, d] = bytes;
    UnisonPartners p;
    if (b == key) p = {a, b, a != key ? 1 : 0};
    else if (a == key) p = {b, a, 1};
    else p = {a, b, 2};
    if (d == b && a != c) p.first = d, p.second = a;
    return p;
}

// One voice of a note: the key whose zone it plays, its fine tune in Q16 semitones and its gains.
struct UnisonCopy {
    int key = 0;
    int fine = 0;
    float left = 1.0f, right = 1.0f;

    // The fine tune as a pitch ratio.
    double ratio() const { return std::exp2(double(fine) / (12.0 * 65536.0)); }
};

struct UnisonCopies {
    static constexpr int kMax = 3;
    std::array<UnisonCopy, kMax> copy{};
    int count = 1;
};

// Mode 0's detune, 0xC02FB354[key + 128 setting]: 1024 at key 40 under 1 and at 60 under 2, 1536
// at 60 under 3, halving every 20 keys, 2560 at most.
inline int unisonSpread(int key, int setting) {
    const double at = setting == 1 ? 1024.0 * std::exp2((40 - key) / 20.0)
                    : setting == 2 ? 1024.0 * std::exp2((60 - key) / 20.0)
                                   : 1536.0 * std::exp2((60 - key) / 20.0);
    return int(std::min(2560.0, std::round(at)));
}

// The voices `key` sounds under `setting` (0 OFF .. 3), the note's own first.
inline UnisonCopies unisonCopies(const MapSection& map, int key, int setting) {
    UnisonCopies out;
    const int tune = 256 * map.detune;
    out.copy[0] = {.key = key, .fine = tune};
    if (!map.unison || key < 0 || std::size_t(key) >= map.notes.size()) return out;
    const UnisonHeader& h = *map.unison;
    if (h.oneVoice) setting = 0;
    auto& [main, one, two] = out.copy;

    if (!h.neighbours) {
        constexpr float kAlone = std::bit_cast<float>(0x3FA66666u);   // 1.3 (0xC01E5970)
        constexpr float kWeak = std::bit_cast<float>(0x3EB89AAAu);    // 0.3606 (0xC02FC500)
        constexpr float kStrong = std::bit_cast<float>(0x3F6EC7EBu);  // 0.9327 (0xC02FC504)
        if (setting == 0) {
            main.left = main.right = kAlone;
            return out;
        }
        const int fine = unisonSpread(key, setting);
        main = {key, tune + fine, kWeak, kStrong};
        one = {key, tune - fine, kStrong, kWeak};
        out.count = 2;
        return out;
    }

    if (setting == 0) return out;
    const UnisonHeader::Setting& s = h.settings[std::size_t(setting - 1)];
    const UnisonPartners p = unisonPartners(key, map.notes[std::size_t(key)].partners);
    const int n = key > h.topKey ? 0 : p.count;
    const int fine = 25 * s.fine;                          // 0xC01E21A4, 0xC01E21AC
    if (n == 0) {
        main = {key, tune, s.strong, s.weak};
    } else if (n == 2 && setting == 3) {
        main = {key, tune, s.level, s.level};
        one = {p.first, tune + fine, s.strong, s.weak};
        two = {p.second, tune - fine, s.weak, s.strong};
        out.count = 3;
    } else {
        main = {key, tune + fine, s.strong, s.weak};
        one = {p.first, tune - fine, s.weak, s.strong};
        out.count = 2;
    }
    return out;
}

}  // namespace nordvst::nsmp

#endif  // NORDVST_NSMP_UNISON_HPP
