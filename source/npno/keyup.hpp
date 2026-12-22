// The PIANO key-up voice of a `.npno` sound: which key-up stroke a key
// coming up plays, its level and its decay. From the Stage 4's host ARM, OS
// v1.66 (bank0_CODE), read in disassembly and run in nd-matrix-1's ARM harness
// (2026-12-10; captures in tests/npno_keyup_cases.inc).
//
// At note-on each held voice keeps a position: the main voice's is
// max(T, bound of its sustain record at T), T the KB TOUCH position
// (npno/touch.hpp), the extra first voice's the X byte (+0x3B) of that record;
// both keep the fine word levelX(T, DYN COMP) - T (0xC00A2A54, 0xC00A2130,
// 0xC00AA64C). At key-up the ARM takes the held voice whose `a` is smallest and
// looks the key-up stroke up from that voice's position (0xC00A22B0):
//
//   j  = find(E2, pos)
//   r  = min(a + fp - fine, 249); r = r >= 0 ? r - x[j] : -x[j]
//   p  = min(r >= 0 ? pos + r : pos, 249)
//   then p, p + 5, p + 10 ... up to 249: the first find(E2, p) whose bound is
//   not below pos, else the last one tried
//
// where a 5.x sound (version 5, 0xC00A2450) takes pos as clamp(pos + fp, 0, 249) up to p, not for the
// walk's bound; with find the last record whose threshold is not above p (0xC00A24B0), and
// fp = -((60 - keySum) / 2) truncated toward zero. Its level word is
// levelQ23(h + 2 max(a - s, 0) - 2 T0[note]) (0xC00A2580, 0xC00A1E00), h the
// record's level, T0 the note's trim and s half of what DYN COMP moved the
// note's X by (0xC00AA6AC); its decay is the record's rate word, one step every
// second DSP frame (0xC00A864C, the SMP record's F17).
//
// `a` says how far the held voice has fallen: the ARM reads the voice's level
// byte L back from the SMP (DM 0x92772, 0xC00B6B34) and takes
// a = 5 clamp(-L, 1, 96) (0xC003A98C). The SMP keeps L in dB
// (0x1C06EC..0x1C0777): the voice's gain, TIMBRE's and its fall since note-on
// included, less the attenuation byte that heads the stroke page it is reading
// (0x1C0C9F..0x1C0CA9; one dB a step, table 0x941AC). A key-up after a long
// hold is so as much softer, and picks a softer stroke: 2a is ten steps of
// 0.1 dB.
//
// layout() (npno.hpp) keeps each root's key-up records in the instrument's
// `keyUp`; the player looks one up as the key comes up.
//
// VERIFIED by run, on three 5.x sounds (tests/npno_five_cases.inc): the loader's records and trims
// (npno.hpp, fiveRecord), 135 lookups and levels on them, 45 of them a harpsichord's.
// VERIFIED by run: the lookup on 113 distinct captured (pos, fine, a) rows, the
// main voice's position and fine on 274 notes, 20 distinct level words and 28
// decay words (Astoria Grand XL 6.1, Felt Upright XL 6.2), and 19 key-up
// lookups under DYN COMP OFF and 3, fine word included: all at the a = 5 of a
// harness with no SMP. The lookup and level for a given position, fine word,
// share s and a = 5 .. 480, on the ARM's own routines (270 rows,
// tests/npno_keyup_live_cases.inc), and L for a given gain and attenuation on
// the SMP's own image (114 rows, tests/npno_meter_cases.inc).
// VERIFIED by disassembly only: s itself, a from L, and the page head's byte as
// the attenuation.
// That the main voice wins the key-up follows: the extra first voice sounds at
// gain 0 (npno/touch.hpp), so its L is the lowest, -96. (Once the main voice is
// as low the first listed wins, the extra one; not modelled, 96 dB down.)
// Not modelled: the ctx
// +0x48 == 2 halving of the rate; the lookup's branch on note state +0x18 and
// +0x1C (0xC00A22E4), which takes the key sum of another note.
// ASSUMED: a key-up inside a KB ZONE crossfade takes its note's fade gain, and
// L leaves that gain out; the ARM run of the fade (plugin/PluginProcessor.cpp)
// did not play a key-up. Two strikes of one key under the pedal are one key-up,
// from the less fallen of the two. The meter is this sample's, and the page the
// one at the playback position: the hardware reads L from a ring of 57 frames
// and changes page when the SMP refills one, a little earlier.

#ifndef NORDVST_NPNO_KEYUP_HPP
#define NORDVST_NPNO_KEYUP_HPP

#include "../fx/sharc.h"
#include "touch.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <vector>

namespace nordvst::npno {

// The SMP's level byte of a voice at `gain` (1 is full) on a page `attenuation`
// dB down, in dB, -96 for silence: the top 16 bits of the quarter-scale Q31
// gain, two bits up, then 6 dB a bit and the rest from its table DM 0xE3A14
// (0x1C0714), whose 32 entries the last line gives.
inline int meterLevel(double gain, int attenuation) {
    const double page = std::pow(10.0, -double(attenuation) / 20.0);
    const auto x = std::uint32_t(0.25 * gain * page * 32768.0) << 2;
    if (x == 0) return -96;
    const int bits = int(std::bit_width(x));
    const int mantissa = int((x << 6) >> bits);  // 32 .. 63
    return 6 * (bits - 16) + int(std::floor(20.0 * std::log10((mantissa + 0.5) / 32.0)));
}

// `a` of a held voice at that level. A harpsichord's stops at -43 dB, from where it is 270, 240 or
// 210 by the key-up's own velocity (T above 150, 76 .. 150, below: 0xC003AA7C, read in disassembly).
// The plugin reads no key-up velocity and takes the middle one, a key-up velocity of 64 at MED
// (ASSUMED); the pedal's lift takes 270 there (0xC003EBD8, INFERRED), not modelled.
inline int heldA(int meter, bool harpsichord) {
    if (harpsichord && meter <= -43) return 240;
    return 5 * std::clamp(-meter, 1, 96);
}

// A sustain record's hold rates, Q23, one a semitone (damper.hpp).
using HoldRates = std::array<std::uint32_t, 14>;

// One record of a root's position table, by velocity bound (the loader's
// table at layer +0x378). The file's threshold byte is the bound's midpoint
// with the one below, rounded up, on every record of the corpus.
struct PositionStroke {
    int threshold = 0;       // record +0x7C: the lowest position that picks it
    int velocityLow = 0;     // record +0x0D
    int step = 0;            // record +0x3B
    int level = 0;           // record +0x3C
    std::uint32_t rate = 0;  // record +0x3F, Q23
    int stroke = -1;         // its record index
    int damper = 0;          // record +0x7A: the damper index (damper.hpp)
    int softDamper = 0;      // record +0x7B: under SOFT RELEASE
    HoldRates holdRates{};   // record +0x3F, 4 bytes apart (damper.hpp)
    std::uint32_t loopRate = 0;  // record +0x37: the loop's rate, Q23 (damper.hpp)
    int zone = -1;           // key-up records: their zone in the instrument's `releaseZones`
};
using PositionTables = std::array<std::vector<PositionStroke>, 128>;

// The last entry whose threshold is not above `p`, the first when none is.
inline std::size_t find(const std::vector<PositionStroke>& table, int p) {
    std::size_t j = 0;
    for (std::size_t k = 1; k < table.size() && table[k].threshold <= p; ++k) j = k;
    return j;
}

inline int keyUpOffset(int keySum) { return -((60 - keySum) / 2); }

// What a held voice keeps of its note-on for its key-up: the root whose key-up
// records it takes, its position and fine word, and DYN COMP's share of its
// level (0xC00AA6AC), which the key-up's level gives back.
struct HeldVoice {
    int root = 0;
    int position = 0;
    int fine = 0;
    int dynShare = 0;
};

// The held voice of a note at KB TOUCH position T, on a sustain record of `root`
// and velocity bound `bound`.
inline HeldVoice heldVoice(int root, int bound, int position, int dynComp) {
    const int x = levelX(position, dynComp);
    return {root, std::max(position, bound), x - position, (x - levelX(position, 0)) / 2};
}

// Where the lookup starts: the held position moved by a + fp - fine less the
// step of the record found at it.
inline int keyUpStart(const std::vector<PositionStroke>& keyUp, int position, int fine, int a, int offset) {
    const int step = keyUp[find(keyUp, position)].step;
    int r = std::min(a + offset - fine, 249);
    r = r >= 0 ? r - step : -step;
    return std::min(r >= 0 ? position + r : position, 249);
}

// The key-up record for a held voice's position and fine word; `five`, of a 5.x sound.
inline const PositionStroke* keyUpStroke(const std::vector<PositionStroke>& keyUp, int position, int fine, int a,
                                         int offset, bool five) {
    if (keyUp.empty()) return nullptr;
    const int from = five ? std::clamp(position + offset, 0, 249) : position;
    for (int p = keyUpStart(keyUp, from, fine, a, offset);; p += 5) {
        const std::size_t j = find(keyUp, p);
        if (keyUp[j].velocityLow >= position || p + 5 > 249) return &keyUp[j];
    }
}

// A harpsichord's: looked up from how far the voice has fallen, whatever its velocity (0xC00A2334).
inline const PositionStroke* harpsichordKeyUp(const std::vector<PositionStroke>& keyUp, int a, int offset) {
    return keyUp.empty() ? nullptr : &keyUp[find(keyUp, std::clamp(a + offset, 0, 249))];
}

// The key-up voice's level word for record level `level` on a note of trim `trim`.
inline std::uint32_t keyUpQ23(int level, int a, int dynShare, int trim) {
    return levelQ23(level + 2 * std::max(a - dynShare, 0) - 2 * trim);
}

// The decay per output sample of a Q23 rate word, one step every second DSP
// frame; a word past 1.0 holds rather than grows.
inline float keyUpFall(std::uint32_t rate, double outputRate) {
    return float(std::pow(std::min(double(rate) / 8388608.0, 1.0), fx::sharc::kFirmwareRateHz / 2.0 / outputRate));
}

}  // namespace nordvst::npno

#endif  // NORDVST_NPNO_KEYUP_HPP
