// PIANO TIMBRE as the firmware plays it: one gain per new note, no filter.
// Ported from nd-matrix-1 (crates/nord-core/src/piano/timbre_gain.rs;
// docs/research/piano-timbre-gain.md, decision D209).
//
// The kEq handler 0xC011EC2C turns the edit value into a timbre mode by the
// sound's class (file byte 0x44, npno::Header::soundClass). The voice-frame
// builder 0xC00AA520 turns modes 0x10..0x1A into the voice's gain word:
//
//   r2  = mode - 0x10, sl = r8 >> 3, r8 = the curve-6 internal velocity
//   n   = ((S[sl + 128 r2] * T1[key + 128 r2] + T2[key + 128 r2]) * 10) >> 16
//   amp = G[n] >> 2, unity 0x200000         (n floored at 0; the timbre only cuts)
//
// G[n] past one octave is G[n - 60 k] >> k, which is npno::levelQ23(n).
// VERIFIED there: the float word the ARM wrote for a new voice, 108 of 108
// (11 modes and none x keys 24, 60, 96 x velocities 30, 80, 127).
// tests/npno_timbre_test.cpp holds this port to the same 108 words.
//
// Not here, open in nd-matrix-1: the Clav class (4) maps every edit value to
// a mode without tables, so its rocker changes nothing; the extra -3 dB word
// mode 0x19 (SOFT on grands and uprights) also sends; the modes of a version 5
// electric piano, which has three settings rather than five (timbreCount; none
// is in our corpus); and the retarget of voices already sounding when TIMBRE moves.
// ASSUMED: the key is the played key (nd-matrix-1's assumption too), and r8
// does not follow KB TOUCH (the oracle was not run under another curve).

#ifndef NORDVST_NPNO_TIMBRE_HPP
#define NORDVST_NPNO_TIMBRE_HPP

#include "timbre_tables.hpp"
#include "touch.hpp"

#include <algorithm>
#include <cstdint>

namespace nordvst::npno {

// kEq, the firmware's edit value: 0 off, 1 soft, 2 mid, 3 bright, 4 dyno 1,
// 5 dyno 2 (6 and 7 are Clav EQ combinations).
inline constexpr int kTimbreModes = 11;
inline constexpr int kFirstTimbreMode = 0x10;

// The mode the firmware stores for `edit` on a sound of class `soundClass`,
// or -1 for a mode without gain tables.
inline int timbreMode(int soundClass, int edit) {
    switch (soundClass) {
    case 4: return -1;
    case 2:
    case 3: {
        const int r = edit % 6;
        return r >= 1 ? 0x12 + r : -1;
    }
    default:
        switch (edit & 3) {
        case 1: return soundClass == 5 || soundClass == 6 ? 0x19 : 0x10;
        case 2: return 0x11;
        case 3: return 0x12;
        default: return -1;
        }
    }
}

// How many settings TIMBRE has on a sound, OFF included: edit values 0 to one less, and a stored edit past
// them acts as its remainder. VERIFIED by run (OS v1.66, 2026-12-16, ten pianos loaded, its own key and LEDs;
// the choice is 0xC00B281C's): six on a version 6 electric piano (classes 2 and 3), four on any other but a
// Clav, whose eight are its EQ's rockers. Those are not played here: only OFF is left.
inline int timbreCount(int soundClass, bool five) {
    return soundClass == 4 ? 1 : (soundClass == 2 || soundClass == 3) && !five ? 6 : 4;
}

// The Q23 gain word of `mode` for `key` at MIDI `velocity`: unity 0x200000.
inline std::uint32_t timbreQ23(int mode, int key, int velocity) {
    const int r2 = mode - kFirstTimbreMode;
    if (r2 < 0 || r2 >= kTimbreModes) return 0x200000;
    using namespace timbre_tables;
    const int sl = std::min(kR8[std::size_t(std::clamp(velocity, 1, 127) - 1)] >> 3, 127);
    const auto idx = std::size_t(std::clamp(key, 0, 127) + 128 * r2);
    const std::int64_t raw =
        (std::int64_t(kS[std::size_t(sl + 128 * r2)]) * kT1[idx] + kT2[idx]) * 10;
    return levelQ23(int(raw >> 16)) >> 2;
}

// The same as a factor of the note's level, 1 with no timbre.
inline float timbreGain(int mode, int key, int velocity) {
    return float(timbreQ23(mode, key, velocity)) / float(0x200000);
}

}  // namespace nordvst::npno

#endif  // NORDVST_NPNO_TIMBRE_HPP
