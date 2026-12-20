// The PIANO damper of a `.npno` sound: how a held voice falls once its key
// comes up, and what SOFT RELEASE changes. From the Stage 4's host ARM, OS
// v1.66 (bank0_CODE), read in disassembly and run in nd-matrix-1's ARM harness
// (2026-12-11; captures in tests/npno_damper_cases.inc).
//
// At key-up the ARM writes four fields of each held voice's SMP record
// (0xC003EDE4): F11 = 0, F12 = c, F14 = k, F16 = u. The SMP slew loop
// (nd-matrix-1 docs/research/smp-slew.md) then runs, once every second DSP
// frame,
//
//   gain *= F13 * F17;   u = max(c + u * k, 0);   F13 = u
//
// with F18 = 1 and F17 the held voice's rate word: ahead of its loop, from its
// sustain record's hold decay s (i16 at +0x44) and the pitch it plays at
// (nd-matrix-1 docs/research/piano-attack-oracle.md; holdRate below). The
// loop runs from note-on, not from key-up: F13 is 1 through the hold, so a
// held voice falls at F17 alone while its key is down (smp-slew.md s6, "Hold
// decay", VERIFIED; holdDamper below), and the key-up's write changes c, k, u
// of a voice already falling, on the same update clock.
//
// F17 is two rates. The note-on sends both (DM 0x9252B and 0x9252C, the SMP
// record's F+6 and F+7), and the SMP takes the first while the voice is past
// its loop's start, the second ahead of it (0x1C0A96..0x1C0AA1): the stroke's
// own sound decays up to there, and the loop, which repeats, has its decay from
// this rate alone. It is the sustain record's u24 at +0x37, Q23, sent as it is
// whatever the pitch, where the hold's is scaled by it (halved in its distance
// to 1 at ctx +0x48 == 2, 0xC00A8658: not modelled, what sets it is OPEN).
// EMPIRICAL: all 22,987 looped sustain records of the 82 pianos have it below 1,
// so every held or undamped note falls to silence; thirteen pianos hold at 1
// ahead of the loop on every key (Pearl Upright, EP9).
//
// Which c, k, u the voice gets follows the sound's family, file byte 0x4C8:
//
//   0  pianos, harpsichords, mallets, Ballad and Hybrid EP, DigiGrand 1:
//      c = 0, k = 1, u = D[b] / 2^23 (0xC00B6154), D the table at 0xC052B8C8.
//      b is the note's byte of the per-note table (file 0x238 + note). On a
//      sound whose file byte 0x43C is set it is the played sustain record's:
//      +0x7B under SOFT RELEASE (0xC003F358), else +0x7A on a grand, an
//      upright or an electric piano (class 1, 2, 3, 5 or 6: 0xC003EF84). A
//      sound with 0x43C clear ignores SOFT RELEASE altogether, key-up voice
//      included.
//   2  EP1..9, Wurlitzer, Clavinet: k = G[b] / 2^23, c = -F[b] / 2^23, u = 1
//      (0xC00B602C), the tables at 0xC02AE0EC + 0x68 and + 0x130, b the
//      per-note byte; a b past 49 takes family 0's table. SOFT RELEASE leaves
//      the damper as it is.
//   1  DX RubbaTines, DX7, DigiGrand 2, EGrand 3, Ital Harpsich 1B: u = 1 is
//      written, and 0xC00B61AC sends more that is not read here; under SOFT
//      RELEASE u = D[record +0x7B] instead (DX7). Not modelled: the player
//      keeps its own release for them.
//
// A note from the file's byte 0x439 (body +0x40D) up gets no write at all and
// no key-up voice, and goes on at F17 (Velvet from 89, Bright from 90, Felt XL
// from 92; 0xC003E314, 0xC003EBC8).
//
// Under SOFT RELEASE the key-up voice's level takes the trim T1 (file 0x5CE +
// min(note, 121)) for T0 (keyup.hpp, 0xC00A1E00's sixth argument).
//
// VERIFIED: c, k, u of the first held voice on 7 family 0 sounds and 3
// family 2 sounds (EP4, Wurlitzer 2, Clavinet), normal and soft, and T1
// (tests/npno_damper_test.cpp). F17 equals the firmware's on 262 of 272
// note-ons and is one step of d off on the rest: the cents law's per-key term
// (unison.hpp) is not in the pitch. The undamped notes, on all 272. VERIFIED
// by run too: the index of a main voice alone, on 108 key-ups of Astoria Grand
// XL, CP80 and Queen Upright, whose bytes differ (tests/npno_damper_index_cases.inc);
// the offset a voice's pair adds to it (0xC003F094) is 0 on the 272 and not
// modelled. EMPIRICAL: the family byte, over
// the 61 sounds of the 6.x corpus. ASSUMED: F18 = 1 after key-up, as the
// note-on writes it (smp-slew.md s6); the SMP's 40-bit arithmetic is float
// here; one update every second frame at the firmware's rate.
//
// The loop's rate: VERIFIED, it equals the ARM's word on 18 note-ons of three
// 6.x sounds, five of them off their root, and the record converter 0xC0020088
// keeps it as it is on every sustain record of the 22 5.x files. VERIFIED by run
// in nd-matrix-1 (smp-slew.md s3), and read here: the SMP takes it past F-8 - F-7.
// INFERRED: that is the file's loop start, F-8 and F-7 being what the position
// wraps at and by. ASSUMED: the rate changes at once, where the SMP's walk over
// its records may take 1.3 ms more.

#ifndef NORDVST_NPNO_DAMPER_HPP
#define NORDVST_NPNO_DAMPER_HPP

#include "../nsmp/map.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>

namespace nordvst::npno {

// -D, 0xC052B8C8: 101 Q23 factors, from 0.81 at 0 to 1 - 2^-22 at 100.
inline constexpr std::array<std::uint32_t, 101> kDamperFactor = {
    0x67dfc1, 0x6a42a0, 0x6c6ee2, 0x6e683a, 0x70325e, 0x71d0f0, 0x734777, 0x749951,
    0x75c9b0, 0x76db92, 0x77d1c4, 0x78aede, 0x797544, 0x7a272a, 0x7ac693, 0x7b5554,
    0x7bd51c, 0x7c476e, 0x7cadaa, 0x7d090e, 0x7d5abb, 0x7da3b3, 0x7de4df, 0x7e1f12,
    0x7e5307, 0x7e8167, 0x7eaacb, 0x7ecfba, 0x7ef0ad, 0x7f0e13, 0x7f284c, 0x7f3faf,
    0x7f548b, 0x7f6725, 0x7f77bc, 0x7f8686, 0x7f93b7, 0x7f9f79, 0x7fa9f4, 0x7fb34d,
    0x7fbba2, 0x7fc310, 0x7fc9af, 0x7fcf96, 0x7fd4d9, 0x7fd989, 0x7fddb7, 0x7fe171,
    0x7fe4c4, 0x7fe7ba, 0x7fea5d, 0x7fecb7, 0x7feed0, 0x7ff0ae, 0x7ff259, 0x7ff3d5,
    0x7ff527, 0x7ff655, 0x7ff762, 0x7ff852, 0x7ff928, 0x7ff9e6, 0x7ffa90, 0x7ffb27,
    0x7ffbae, 0x7ffc26, 0x7ffc91, 0x7ffcf1, 0x7ffd46, 0x7ffd92, 0x7ffdd5, 0x7ffe12,
    0x7ffe47, 0x7ffe77, 0x7ffea2, 0x7ffec8, 0x7ffeea, 0x7fff08, 0x7fff23, 0x7fff3b,
    0x7fff50, 0x7fff63, 0x7fff74, 0x7fff83, 0x7fff91, 0x7fff9d, 0x7fffa8, 0x7fffb1,
    0x7fffba, 0x7fffc1, 0x7fffc8, 0x7fffce, 0x7fffd3, 0x7fffd8, 0x7fffdd, 0x7fffe0,
    0x7fffe4, 0x7fffe7, 0x7fffe9, 0x7fffec, 0x7fffee,
};

// G, 0xC02AE0EC + 0x68: family 2's k, Q23.
inline constexpr std::array<std::uint32_t, 50> kEpGrowth = {
    0xa18b43, 0x9db2db, 0x97d10b, 0x959a58, 0x921d7e, 0x8f80e2, 0x8d815c, 0x8be855, 0x8a1158, 0x88ad27,
    0x8744b1, 0x8672a7, 0x856484, 0x849942, 0x83fb89, 0x8369e6, 0x82e68e, 0x827411, 0x821d19, 0x81c8fa,
    0x81827f, 0x814794, 0x811398, 0x80e972, 0x80c4d2, 0x80a433, 0x808938, 0x8072f9, 0x80600c, 0x804fba,
    0x80424d, 0x8036cb, 0x802d53, 0x80254c, 0x801eb9, 0x801936, 0x80149b, 0x8010d1, 0x800dbb, 0x800b2d,
    0x800912, 0x800759, 0x8005f2, 0x8004ce, 0x8003e0, 0x80031f, 0x800284, 0x800205, 0x80019f, 0x80014d,
};

// F, 0xC02AE0EC + 0x130: family 2's -c, Q23.
inline constexpr std::array<std::uint32_t, 50> kEpFall = {
    0x21bac0, 0x1ddce7, 0x17f2c3, 0x15b8ed, 0x123724, 0x0f96d5, 0x0d947b, 0x0bf931, 0x0a1f99, 0x08b970,
    0x074efb, 0x067bc8, 0x056c27, 0x049fc4, 0x04012c, 0x036ebb, 0x02eaaa, 0x02778a, 0x022018, 0x01cb81,
    0x0184a2, 0x014964, 0x01151e, 0x00eabc, 0x00c5e9, 0x00a51c, 0x0089fb, 0x00739c, 0x006094, 0x00502b,
    0x0042ab, 0x003718, 0x002d93, 0x002581, 0x001ee5, 0x00195a, 0x0014b8, 0x0010e8, 0x000dcf, 0x000b3d,
    0x00091f, 0x000763, 0x0005fb, 0x0004d5, 0x0003e6, 0x000324, 0x000287, 0x000208, 0x0001a1, 0x00014f,
};

inline constexpr int kTableFamily = 0;
inline constexpr int kEpFamily = 2;

// A held voice from its note-on: the SMP's fields and its place between two
// updates. The defaults are the hold's (c = 0, k = 1, u = 1: F13 stays 1).
struct Damper {
    float c = 0.0f;
    float k = 1.0f;
    float u = 1.0f;     // F16
    float rate = 1.0f;  // F17 ahead of the loop
    float loopRate = 1.0f;  // F17 on it
    float held = 1.0f;  // F13: the hold's 1 until the first update after key-up
    double phase = 0.0;
    float fallen = 1.0f;  // the product of every factor since note-on

    // The gain's factor over `updates` more SMP updates, a fraction of one per
    // output sample, the stroke being past its loop's start or not (`looping`).
    float advance(double updates, bool looping) {
        float factor = 1.0f;
        for (phase += updates; phase >= 1.0; phase -= 1.0) {
            factor *= held * (looping ? loopRate : rate);
            u = std::max(c + u * k, 0.0f);
            held = u;
        }
        fallen *= factor;
        return factor;
    }
};

// F17 of a held voice on a sustain record of hold decay `hold`, played
// `semitones` above the record's root: 1 - 2 round(-hold 2^(semitones / 12)) / 2^24.
inline float holdRate(int hold, int semitones) {
    const long d = 2 * std::lround(-double(hold) * std::exp2(double(semitones) / 12.0));
    return float(1.0 - double(d) / 16777216.0);
}

// A Q23 word as the float the SMP gets.
inline float q23(std::uint32_t word) { return float(word) / 8388608.0f; }

// A voice held on `zone` for `note`, from its note-on: F17 alone, the loop's as the file has it.
inline Damper holdDamper(const nsmp::Zone& zone, int note) {
    Damper d;
    d.rate = holdRate(zone.hold, note - zone.rootKey);
    d.loopRate = q23(zone.loopRate);
    return d;
}

// The damper a key-up gives a held voice on `zone`, the zone it was started
// from, for `note`; none where the family is not read (family 1, or none).
inline std::optional<Damper> keyUpDamper(const nsmp::Instrument& inst, const nsmp::Zone& zone, int note, bool soft) {
    if (note < 0 || note > 127) return std::nullopt;
    if (inst.damperFamily != kTableFamily && inst.damperFamily != kEpFamily) return std::nullopt;
    Damper d = holdDamper(zone, note);
    const int index = inst.damperIndex[std::size_t(note)];
    if (index < 0) return d;
    if (inst.damperFamily == kEpFamily && index < int(kEpGrowth.size())) {
        d.k = q23(kEpGrowth[std::size_t(index)]);
        d.c = -q23(kEpFall[std::size_t(index)]);
        return d;
    }
    const bool piano = (inst.soundClass >= 1 && inst.soundClass <= 3) || inst.soundClass == 5 || inst.soundClass == 6;
    int b = index;
    if (inst.damperFamily == kTableFamily && inst.softRelease) {
        if (soft) b = zone.softDamper;
        else if (piano) b = zone.damper;
    }
    d.u = q23(kDamperFactor[std::size_t(std::min(b, 100))]);
    return d;
}

}  // namespace nordvst::npno

#endif  // NORDVST_NPNO_DAMPER_HPP
