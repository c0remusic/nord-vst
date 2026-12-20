#pragma once
// The oscillator envelope of the ANALOG panel: its ADR chain, and the ENV AMT laws that send its
// level to OSC CTRL or, with ENV TO PITCH, to the pitch.
//
// Ported from nd-matrix-1 crates/nord-core/src/synth_osc_env_word.rs (osc_env_dsp_word,
// osc_env_pitch_semitones) and synth_tables.rs (LFO_PITCH_SEMITONES), rev 88cceab, PolyForm
// Noncommercial 1.0.0, keeping the same operations in the same order; the chain is adr.h's.
// Held to nd-matrix-1's output word for word, to the ARM words it was checked on and to its
// oracle pitch rows at its own tolerances (tests/synth_sync_test.cpp).
//
// Per voice, once a pass (one call of 4 stage samples at 2F, as the amp and filter chains):
//
//   level = OscAdr::pass(gate) x velocityFactor(key byte, kOscEnvVel)   (filter.h)
//   ENV TO PITCH off: the shape word gets  oscEnvWord(ENV AMT, false) x level
//   ENV TO PITCH on:  the pitch moves by   oscEnvPitchSemitones(ENV AMT, level) semitones
//
// ENV AMT is the firmware edit Edt_Syn_kOscEnvAmt in steps, -60..60 (the panel's -10..10),
// fractions kept; kOscEnvVel, kOscEnvDst (ENV TO PITCH) and kOscEnvAtk / Dcy / Rls are the
// firmware's edit names too (research 02), not symbols of this plugin yet.
//
// Provenance (nd-matrix-1's tags):
// - the word: the ARM setter 0xC01C61F0 to common word 12, selector 2 (Osc Ctrl) x / 60, selector
//   1 (Pitch) sign(x) T(127 |x| / 60) / 48 on the taper table at 0xC02CA2C0: VERIFIED (242 + 242
//   static rows within 1e-3 steps, 27 of 27 morph rows; morph-fw-osc-env-dst.md).
// - pitch = 48 x word x level semitones, positive up: VERIFIED (D217, oracle FFT peaks, 46 rows
//   within 0.03 st; layers A, B, C). With kOscEnvVel on the level is scaled by G / 128, the
//   filter envelope's factor: VERIFIED on pitch (D222, 6 of 6 key bytes within 0.002 st). That
//   it scales the OSC CTRL route the same way is ASSUMED (measured on pitch only).
// - the OSC CTRL route: the pass block 0x24D24C adds strip word 20 (1.0) x word x level to the
//   wave position word 0.5 + clip(...); the clip and how OSC CTRL enters it are not traced, so
//   adding the term to the knob's shape word is ASSUMED.
// - the chain: the strip's third ADR chain (F + 6), rate index = knob - 64 on strip words 32..34
//   (VERIFIED run, as the other two); it steps on the same settled tables and its decay ends as
//   theirs (VERIFIED run, adr.h).

#include "synth/adr.h"

#include <algorithm>
#include <cmath>

namespace nordvst::synth {

// The osc chain: the filter chain's records on the kOscEnvAtk /
// Dcy / Rls knobs 0..127. noteOn builds `rec` for AdrLanes::start, pass steps the scalar chain.
using OscAdr = FilterAdr;

namespace osc_env_words {
// synth_tables.rs LFO_PITCH_SEMITONES: the pitch amount taper, bank0_CODE.bin @0x2CA2C0, 0..48
// semitones (VERIFIED, max err 5e-7: values rounded to 6 decimals there).
inline constexpr float kPitchTaper[128] = {
    0.0f, 0.00026f, 0.00149f, 0.00412f, 0.00845f, 0.01476f, 0.02329f, 0.03424f, 0.0478f, 0.06417f, 0.08351f,
    0.10598f, 0.13173f, 0.16091f, 0.19367f, 0.23012f, 0.27042f, 0.31467f, 0.36301f, 0.41554f, 0.5f, 0.53368f,
    0.5995f, 0.66996f, 0.74518f, 0.82524f, 0.91026f, 1.0f, 1.09554f, 1.19599f, 1.30177f, 1.41298f, 1.5297f,
    1.65203f, 1.78004f, 1.91382f, 2.0f, 2.19906f, 2.35067f, 2.50838f, 2.67228f, 2.84244f, 3.0f, 3.20187f,
    3.39128f, 3.58726f, 3.78989f, 4.0f, 4.25f, 4.5f, 4.75f, 5.0f, 5.25f, 5.5f, 5.75f, 6.0f, 6.25f, 6.5f, 6.75f,
    7.0f, 7.33333f, 7.66666f, 8.0f, 8.33333f, 8.66666f, 9.0f, 9.33333f, 9.66666f, 10.0f, 10.55555f, 11.0f,
    11.33333f, 11.66666f, 12.0f, 12.5f, 13.0f, 13.33333f, 13.66666f, 14.0f, 14.5f, 15.0f, 15.5f, 16.0f, 16.5f,
    17.0f, 17.5f, 18.0f, 18.5f, 19.0f, 20.0f, 20.5f, 21.0f, 21.5f, 22.0f, 22.5f, 23.0f, 24.0f, 24.5f, 25.0f, 26.0f,
    26.5f, 27.0f, 28.0f, 28.5f, 29.0f, 30.0f, 30.5f, 31.0f, 32.0f, 33.0f, 33.5f, 34.0f, 35.0f, 36.0f, 37.0f, 37.5f,
    38.0f, 39.0f, 40.0f, 41.0f, 42.0f, 42.5f, 43.0f, 44.0f, 45.0f, 46.0f, 47.0f, 48.0f,
};
// synth_osc_env_word.rs OSC_ENV_FULL_STEPS, PITCH_WORD_SEMITONES.
inline constexpr float kFullSteps = 60.0f;
inline constexpr float kWordSemitones = 48.0f;
}  // namespace osc_env_words

// osc_env_dsp_word: the common word 12 the ARM writes for ENV AMT `steps` (clamped to -60..60).
// Off ENV TO PITCH, steps / 60, a shape word offset at full level; on, the semitone depth / 48.
inline float oscEnvWord(float steps, bool toPitch) {
    using namespace osc_env_words;
    const float u = std::clamp(steps / kFullSteps, -1.0f, 1.0f);
    if (!toPitch) return u;
    const float pos = std::fabs(u) * 127.0f;
    const int i = std::isnan(pos) ? 0 : int(pos);  // Rust's `as usize`: NaN reads entry 0
    float semitones;
    if (i >= 127) {
        semitones = kPitchTaper[127];
    } else {
        const float lo = kPitchTaper[i];
        semitones = lo + (kPitchTaper[i + 1] - lo) * (pos - float(i));
    }
    return std::copysign(semitones, u) / kWordSemitones;
}

// osc_env_pitch_semitones: the pitch excursion in semitones under ENV TO PITCH for ENV AMT `steps`
// at the chain level `level` (0..1, velocity factor included), 48 x word x level; negative lowers.
template <class T>
T oscEnvPitchSemitones(float steps, T level) {
    return osc_env_words::kWordSemitones * oscEnvWord(steps, true) * level;
}

}  // namespace nordvst::synth
