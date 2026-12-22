#pragma once
// SUB OSC wave 0, "Square Saw": the ANALOG oscillator stage of the firmware strip, Core 2 routine
// 0x12179A, written as direct C++.
//
// Ported from nd-matrix-1 crates/nord-core/src/synth/fw_sub.rs (sub_core), with the helpers it
// calls from fw_stages/laws.rs (fade, saw_diff), fw_shape.rs (signed_phase), hw_saw.rs (SAW_A,
// SAW_B, SAW_C), the phase step of fw_stages/mod.rs (SubOsc) and phase_wrap.rs (wrap_pos)
// (rev 88cceab, PolyForm Noncommercial 1.0.0), keeping the same operations in the same order on
// plain floats. Written once on the sample type T: float, or FV for eight voices at once
// (lanes.h), which runs the same operations lane by lane. Held to nd-matrix-1's output word for
// word and to its Python-model grid at its own tolerance, 3e-5 (tests/synth_stages_test.cpp).
//
// The phase u advances dt / 2 per sample: the pulse helper 0x1250C9 (a square, level s5) runs on
// u, the saw helper 0x12501F (level 1 - s5) on 2u, so the saw sounds at the pitch and the square
// an octave below. The sum is scaled by 1 - 0.3 s5.
//
// Rate: the stage runs at 2F (86 804.6875 Hz), 4 samples per call. dt = f / 2F cycles per stage
// sample. The fades take i_sy, the increment per stage sample, which at 2F is dt itself: this is
// how nd-matrix-1's own golden test calls sub_core, and research 08 s3.2 (nd-matrix-1's render
// passes f / F instead, twice the firmware's increment at 2F).
//
// Provenance (nd-matrix-1's): the stage VERIFIED by its Python model, 320 of 320 oracle words;
// SUB_MIX 0x3E99999A VERIFIED (listing 0x243084); SAW_A, SAW_B, SAW_C VERIFIED (helper prologue
// 0x125023..0x12502E). ASSUMED here: the phase starts at 0 when a voice starts (nd-matrix-1's
// default state; the firmware's reset at key-on is not traced).

#include "fx/sharc.h"
#include "synth/lanes.h"
#include "synth/osc_unison.h"

#include <cmath>

namespace nordvst::synth {

// hw_saw.rs: the saw helper's fade words A = 0x3EB0F34D, B = 0x3DEBEF11, C = 0x408AE2EA.
inline constexpr float kSawA = 0.34560624f;
inline constexpr float kSawB = 0.11520208f;
inline constexpr float kSawC = 4.3401995f;
// fw_sub.rs SUB_MIX: the level 1 - 0.3 s5.
inline constexpr float kSubMix = 0.3f;  // 0x3E99999A

// High-pitch fade g = C (B + clip(A - a, +-B)), a = 2 i_sy.
template <class T>
T fade(T a) {
    return kSawC * (kSawB + clipv(kSawA - a, kSawB));
}

// fw_shape.rs signed_phase: 2 (p mod 1) folded to -1 .. 1. The floor is lanes.h floorPhase:
// exact for these phases (0 .. 2.5), and inline where MSVC's std::floor is a CRT call.
template <class T>
T signedPhase(T p) {
    const T q = p - floorPhase(p);
    return 2.0f * select(q >= 0.5f, q - 1.0f, q);
}

// The inline band-limited saw, copysign(w^2, xo) - xo, for phase p (cycles) and increment dt.
template <class T>
T sawDiff(T p, T dt) {
    const T xf = signedPhase(p);
    const T xo = signedPhase(p + 0.5f);
    const T w = 1.0f - minv(absv(xf) * 0.25f / maxv(dt, T(1e-6f)), T(1.0f));
    return copysignv(w * w, xo) - xo;
}

// One sample from the sub phase u.
template <class T>
T subCore(T u, T dt, T iSy, T s5) {
    const T saw = (1.0f - s5) * fade(2.0f * iSy) * sawDiff(2.0f * u, dt);
    const T pulse = s5 * fade(iSy) * (sawDiff(u, 0.5f * dt) - sawDiff(u + 0.5f, 0.5f * dt));
    return (saw + pulse) * (1.0f - kSubMix * s5);
}

// phase_wrap.rs wrap_pos(x, 1).
inline float wrap1(float x) {
    if (x >= 0.0f && x < 1.0f) return x;
    if (x >= 1.0f && x < 2.0f) return x - 1.0f;
    return std::fmod(x, 1.0f);
}

// The same, per lane: 0 .. 2 in the register, any other lane (never, for a pitch) by the scalar,
// out of line so that the register's path inlines into the stages' loops (MSVC kept the whole
// function a call, sixteen a call of a two-lane stage).
#if defined(_MSC_VER)
__declspec(noinline)
#else
__attribute__((noinline))
#endif
inline FV wrap1Lanes(FV x) {
    for (int k = 0; k < FV::kWidth; ++k) x.setLane(k, wrap1(x.lane(k)));
    return x;
}
inline FV wrap1(FV x) {
    if (all(x >= 0.0f && x < 2.0f)) return select(x >= 1.0f, x - 1.0f, x);
    return wrap1Lanes(x);
}

}  // namespace nordvst::synth
