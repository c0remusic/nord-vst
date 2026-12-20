// PIANO UNISON as the firmware plays it: a second voice, both detuned and
// panned apart. No DSP: the ARM key event only starts and words voices.
//
// The handler of edit 0x15D (0xC011EEC0) stores the setting per core
// (0xC0599954). With it non-zero, the key event (0xC00BC960, 0xC00BCEB0)
// runs the voice frame 0xC00AD5CC twice, mode 1 then mode 2:
//   - mode 1 is the note as without UNISON, its pitch raised by
//     T[key + 128 U] cents;
//   - mode 2 is the main voice of the key map's next root above the note's
//     (the note's own root at the top): that root's stroke at the note's
//     position, its level taken with the root key's key sum, played at the
//     note's pitch lowered by T[key + 128 U] cents.
// The cents law 0xC00A1C60 adds T for mode 1 and subtracts it for mode 2;
// T is the table 0xC02A1208, int32 per key and setting (VERIFIED, dumped).
// The pan words of the voice records (+19, +20: the left and right bus
// gains, docs/research/smp-voice.md in nd-matrix-1) go from 0x70000000 each
// to 0x5A000000 / 0x26000000 for mode 1 and the mirror for mode 2.
// VERIFIED against the ARM harness (NS4 OS v1.66) on Velvet Grand Med 6.1,
// EP4 Mk5 80s Lrg 6.1 and Black Upright Med 6.1: tests/npno_unison_test.cpp.
// The key-up voice does not change.
//
// Both frames get the same key and velocity arguments (0xC00BCEB0), so
// PIANO TIMBRE's gain is the played key's for both (INFERRED: the harness ran
// with TIMBRE off).
//
// Not here: the cents law's per-key term (a signed byte per key of the
// sound, read at the note for mode 1 and at the second root for mode 2),
// which the player does not apply to any note. ASSUMED: on a stereo stroke
// (Velvet's and Black Upright's), the left gain scales the stroke's left
// channel and the right gain its right; the capture shows one pan-worded
// record per voice and was not traced further.

#ifndef NORDVST_NPNO_UNISON_HPP
#define NORDVST_NPNO_UNISON_HPP

#include "../nsmp/map.hpp"

namespace nordvst::npno {

inline constexpr int kUnisonSettings = 4;  // OFF, 1, 2, 3

// Mode 2's voice for a note played from `zone` at `position` (the zones' axis,
// the KB TOUCH position): the zone of the lowest
// root above `zone`'s, `zone` itself at the top, and the key whose key sum
// levels it, that root's. Player and test both take the key from here.
struct UnisonVoice {
    const nsmp::Zone* zone = nullptr;
    int levelKey = 0;
};

inline UnisonVoice unisonVoice(const nsmp::Instrument& inst, const nsmp::Zone& zone, int position) {
    const nsmp::Zone* above = nullptr;
    for (const auto& z : inst.map.zones)
        if (z.rootKey > zone.rootKey && (!above || z.rootKey < above->rootKey)) above = &z;
    const nsmp::Zone* second = above ? inst.zoneFor(above->keyLow, position) : &zone;
    return {second, second ? second->rootKey : 0};
}

// T[key + 128 setting] of 0xC02A1208, in cents.
inline int unisonCents(int setting, int key) {
    switch (setting) {
    case 1: return 1;
    case 2: return 2;
    case 3: return key < 33 ? 5 : key < 51 ? 4 : 3;
    default: return 0;
    }
}

// The pan words' top bytes: 0x70 each without UNISON, so these are the
// voice's bus gains relative to the voice the player plays without it.
inline constexpr float kUnisonNear = float(0x5A) / float(0x70);
inline constexpr float kUnisonFar = float(0x26) / float(0x70);

}  // namespace nordvst::npno

#endif  // NORDVST_NPNO_UNISON_HPP
