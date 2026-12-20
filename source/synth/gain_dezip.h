#pragma once
// The voice gain de-zipper: one pole per frame of F toward the gain target, s' = t + 0.979 (s - t).
//
// Ported from nd-matrix-1 crates/nord-core/src/synth/gain_dezip.rs (SY_GAIN_POLE,
// SynthVoice::smoothed_gain) (rev 88cceab, PolyForm Noncommercial 1.0.0), with the firmware pole
// at F and not nd-matrix-1's gain_pole_for(fs) rescaling. Held to nd-matrix-1's output word for
// word and to the oracle slew at its own tolerance, 2e-6 (tests/synth_stages_test.cpp).
//
// Provenance (nd-matrix-1's): the pole 0.979 VERIFIED (image b[10] = 0x3F7A9FBE, the SY1SY2 ISR
// loop 0x1C06E8..0x1C070B over the voice records, oracle slew of 80 frames); that the ANALOG voice
// passes through it ASSUMED (ticket 09), since the loop runs over the SAMPLES voice records. The
// target is latched by the caller; nd-matrix-1 latches it at a 24 kHz ARM tick, ASSUMED, not
// ported here.

#include "fx/sharc.h"

namespace nordvst::synth {

inline constexpr float kGainPole = 0.979f;  // 0x3F7A9FBE

struct GainDezip {
    float state = 0.0f;

    // One frame of F toward `target`; returns the gain applied to that frame.
    float process(float target) { return state = fx::sharc::smooth(state, target, kGainPole); }
};

}  // namespace nordvst::synth
