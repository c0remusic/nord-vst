#pragma once
// PURE 0..5 (analog-port ticket 16): the ANALOG oscillator stages of the firmware strip, ORG core 2
// routines, written as direct C++ on plain floats in UNISON's two-lane form (osc_unison.h), level 0
// included: oscillator 1 of lane x alone at ratio 1 and weight 1.
//
// From nd-matrix-1's 40-bit models (tools/synth_wave_model.py, rev 88cceab, PolyForm Noncommercial
// 1.0.0), keeping their operations in their order on floats:
//   PURE 0 Sine      0x120CD0 (helper 0x12522E)  stage_sine, sine_helper
//   PURE 1 Triangle  0x121183 (helper 0x1251D4)  stage_triangle, helper
//   PURE 2 Saw       0x1215FB (helper 0x12501F)  stage_saw, saw_helper
//   PURE 3, 4, 5     0x121B99 (helper 0x1250C9)  stage_pulse, pulse_helper
// with sawDiff, fade, signedPhase of sub_osc.h and parabola, sinePoly, sineFade of shapes.h. Per
// oscillator the firmware samples phase + k inc, k = 1..4, inc = FIX(f r, 31) (r its ratio, f the
// pitch word, f / 2 = dt here); the port, phase + k dt r, k = 0..3, as every stage here.
//
// Each stage on the Raw / Scale split of shapes.h (PhaseStageT): `own` the oscillator's increment,
// `pitch` the pitch word over 2 (dt), the scale the lane's:
// - sine: sinePoly at the phase a quarter cycle on (the helper's x = (phase - 0xC0000000) 2^-30),
//   scaled by the sine fade of the pitch word f, not of f x ratio (VERIFIED: ticket 16's replay of
//   the oracle golden fails with the fade from f r1);
// - triangle: the parabola helper twice, half a cycle apart, its window 0.5 / f and its 4/3 f
//   from the pitch word, the second call's coefficient the first's times 4/3; scaled by the saw
//   fade of f (VERIFIED: the window from f r1 fails the replay, 2254 of 2304);
// - saw: the saw helper, fade(2 own) sawDiff(t, own), unit scale;
// - pulse: fade(2 own) (sawDiff(t) - sawDiff(t - w)), w the width in cycles (the firmware's offset
//   2W, W the pulse word in Q31 cycles: VERIFIED, the word not doubled fails the replay), unit scale.
// The scale of the mix, P[16], is the level table's (wave_level.h), the two-lane form's
// p16OverLevel0 the rest (osc_unison.h).
//
// The width (decision 5 of ticket 16, the user's): the firmware fixes W per type (DM(0xC15AE) =
// 0x40000000, 0x2AAAAAC0, 0x0CCCCCD0 for types 3, 4, 5; VERIFIED, the ARM's apply is its only
// writer and OSC CTRL never moves it). The port feeds W from nd-matrix-1's ENGINE law of OSC CTRL
// instead (pulseWidth below): a deliberate departure from the firmware, with the user's agreement.
//
// Provenance: the stages' equations VERIFIED (nd-matrix-1's models against the oracle, 2304 of 2304
// words and 1152 of 1152 phases on the UNISON level words, tools/ndm1_synth_pure_oracle.py); the
// port is held to the oracle's words and to the models' within its per-oscillator bound
// (tests/synth_pure_oracle_test.cpp, tests/synth_osc_unison_test.cpp): the float form is not the
// firmware's 40-bit registers and Q31 phases, so it is not word-identical. ASSUMED: the phases
// start at 0 when a voice starts; the level to (a, b) mapping (osc_unison.h).

#include "synth/lanes.h"
#include "synth/shapes.h"
#include "synth/sub_osc.h"

#include <bit>

namespace nordvst::synth {

namespace pure_words {
// synth_wave_model.py FOUR_THIRDS: the helper 0x1251D4's 4/3, 0x3FAAAA8F (VERIFIED, image word).
inline constexpr float kFourThirds = std::bit_cast<float>(0x3FAAAA8Fu);
// nd-matrix-1 synth_params.rs pulse_base_width (the ENGINE's): PURE 3 Square, 4 Pulse 33, 5 Pulse 10.
inline constexpr float kPulseBase[3] = {0.5f, 0.33f, 0.10f};
}  // namespace pure_words

// PURE 0 (0x120CD0): the sine helper's sample, the pitch word's fade the scale.
template <class T>
T pureSineRaw(T t, T, T, T, T) {
    return sinePoly(2.0f * signedPhase(t + 0.25f));
}
template <class T>
T pureSineScale(T, T pitch, T) {
    return sineFade(2.0f * pitch);
}

// PURE 1 (0x121183): the parabola helper on the phase and half a cycle on, both on the pitch word.
template <class T>
T pureTriangleRaw(T t, T, T, T pitch, T) {
    const T inc = maxv(pitch, T(1e-6f));
    const T k1 = pure_words::kFourThirds * 2.0f * inc;
    return parabola(t, inc, k1) - parabola(t + 0.5f, inc, pure_words::kFourThirds * k1);
}
template <class T>
T pureTriangleScale(T, T pitch, T) {
    return fade(2.0f * pitch);
}

// PURE 2 (0x1215FB): the saw helper on the oscillator's own increment.
template <class T>
T pureSawRaw(T t, T, T own, T, T) {
    return fade(2.0f * own) * sawDiff(t, own);
}

// PURE 3..5 (0x121B99): the pulse helper, `width` w cycles between its two saws.
template <class T>
T purePulseRaw(T t, T, T own, T, T width) {
    return fade(2.0f * own) * (sawDiff(t, own) - sawDiff(t - width, own));
}

// The pulse width w of PURE 3 + `type` (0..2) for OSC CTRL `ctrl`: nd-matrix-1's ENGINE law, not
// the firmware's (the header), word for word nd-matrix-1's (synth_params.rs
// pulse_base_width, set_osc_ctrl, apply_oscillator's clamp of the knob): b - 0.9 b c, at least
// 0.02, held to 0.05 .. 0.95, c the knob clamped to 0..1.
template <class T>
T pulseWidth(int type, T ctrl) {
    const T b(pure_words::kPulseBase[type]);
    const T c = clampv(ctrl, T(0.0f), T(1.0f));
    // / 0.5 as x 2: exact, the same words (MSVC keeps an intrinsic divide)
    return clampv(maxv(b - c * 0.45f * b * 2.0f, T(0.02f)), T(0.05f), T(0.95f));
}

template <class T>
T pureSineCore(T t, T dt, T iSy, T shape) {
    return oneLane<T, pureSineRaw<T>, pureSineScale<T>>(t, dt, iSy, shape);
}
template <class T>
T pureTriangleCore(T t, T dt, T iSy, T shape) {
    return oneLane<T, pureTriangleRaw<T>, pureTriangleScale<T>>(t, dt, iSy, shape);
}
template <class T>
T pureSawCore(T t, T dt, T iSy, T shape) {
    return oneLane<T, pureSawRaw<T>, unitScale<T>>(t, dt, iSy, shape);
}
template <class T>
T purePulseCore(T t, T dt, T iSy, T width) {
    return oneLane<T, purePulseRaw<T>, unitScale<T>>(t, dt, iSy, width);
}

// The stages, each its two-lane form (PhaseStageT). The pulse's shape word is the width w
// (pulseWidth): one stage for the three types, as the firmware's one routine.
template <class T> using Pure0T = PhaseStageT<T, pureSineCore<T>, pureSineRaw<T>, pureSineScale<T>>;
template <class T> using Pure1T = PhaseStageT<T, pureTriangleCore<T>, pureTriangleRaw<T>, pureTriangleScale<T>>;
template <class T> using Pure2T = PhaseStageT<T, pureSawCore<T>, pureSawRaw<T>, unitScale<T>>;
template <class T> using PurePulseT = PhaseStageT<T, purePulseCore<T>, purePulseRaw<T>, unitScale<T>>;

}  // namespace nordvst::synth
