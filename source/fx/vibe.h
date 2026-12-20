#pragma once
// VIBE: the Mod 2 vibrato of the Nord Stage 4 (kFx2Type 6 and its variation 7),
// written as direct C++ from the firmware routine 0x123C84, with the laws of
// nd-matrix-1's stage.
//
// Ported from nd-matrix-1 crates/nord-core/src/fx/fw_vibe.rs and
// fw_vibe_stage.rs (PolyForm Noncommercial 1.0.0), the same way as the other
// Mod 2 routines: its operations in its order, on plain floats, held to
// nd-matrix-1's golden vectors at 1e-4 (tests/golden/vibe_golden.h).
//
// Once per call the routine advances a phase, reads the left lane at it and the
// right at c[-3] further on, and shapes each into a modulation: a parabola,
// clipped, times the depth c[-2], giving the coefficients of three all-pass
// stages. Per frame both lanes go through those stages; per block of two frames
// the result is written to a stereo ring and read back at the tap c[-32], and
// the tap (wet) and the stage output (dry) each go through two first-order
// sections before they are added, the wet times c[-5 .. -4].
//
// The laws are closed forms (nd-matrix-1, VERIFIED at the 44 captured values):
// the depth is v / 128, the phase increment 0x3200 + 512 floor(v^2 / 4). Type 7
// runs with type 6's words (EMPIRICAL there).

#include "fx/sharc.h"

#include <cmath>
#include <cstdint>

namespace nordvst::fx {


// The laws: c[-2] from kFx2Amt, c[-23] from kFx2Rate, the increment rescaled by
// F / fs.
inline std::uint32_t vibeDepth(int amount) {
    return amount >= 127 ? 0x3F7FFFFEu : sharc::w(float(amount) / 128.0f);
}
inline std::uint32_t vibeIncrement(int rate, double phaseScale) {
    const auto v = std::uint32_t(rate);
    return std::uint32_t(std::round(double(0x3200u + 512u * ((v * v) >> 2)) * phaseScale));
}
// The tap c[-32] (-600 words, 300 DSP frames in the row) at the host rate, kept to pairs.
inline std::uint32_t vibeTap(std::int32_t firmwareTap, double phaseScale) {
    return std::uint32_t(std::int32_t(std::round(double(firmwareTap) / phaseScale / 2.0)) * 2);
}

// The words the laws write, and the tap at the host rate (fw_vibe_stage.rs).
inline void vibeLaws(std::uint32_t* c, int rate, int amount, double phaseScale) {
    c[-23] = vibeIncrement(rate, phaseScale);
    c[-2] = vibeDepth(amount);
}
inline void vibeBase(std::uint32_t* c, double phaseScale) { c[-32] = vibeTap(std::int32_t(c[-32]), phaseScale); }

// The routine reads two pairs from its tap on without wrapping; the ring it
// runs in is the firmware's while those reads stay in it, else `grown`.
inline constexpr std::uint32_t kVibeRingWords = 0x400;   // L6
inline constexpr std::uint32_t kVibeReadPast = 4;
inline std::uint32_t vibeRingWords(std::uint32_t tap, std::uint32_t grown) {
    return std::uint32_t(-std::int32_t(tap)) + kVibeReadPast <= kVibeRingWords ? kVibeRingWords : grown;
}

// One call on `count` stereo frames, [l0, r0, l1, r1, ...], in place; `c`
// points at c[0] of the context. `phase` is where c[-22] points (the live
// install points it at c[-25]). The ring words are addresses in the context
// (c[-31] the start, c[-30] the write position); `ring` holds the word at
// `ringAddress`, and `ringWords` of them from c[-31] on are the ring (the
// firmware's 0x400, more where the rescaled tap would not fit). `count` must
// be even.
inline void vibe(std::uint32_t* c, const std::uint32_t* phase, std::uint32_t* ring,
                 std::uint32_t ringAddress, std::uint32_t ringWords, float* frames, int count) {
    using namespace sharc;
    c[20] = std::uint32_t(count / 2);   // the block count word the ARM writes

    // ---- once per call: the modulation, and the stages' coefficients ----
    c[-25] = c[-24] = c[-25] + c[-23];
    const std::uint32_t at[2] = {phase[0], phase[0] + c[-3]};
    const float depth = f(c[-2]);
    float p[2], q[2];
    for (int k = 0; k < 2; ++k) {
        const float x = phaseMagnitude(at[k]);   // squared below: the sign does not matter
        const float parabola = clip((x * x) * f(c[3]), 1.0f);
        const float m = ((parabola + parabola) - 1.0f) * depth;
        p[k] = f(c[0]) + m * f(c[-1]);
        q[k] = f(c[1]) * m + f(c[2]);
        c[16 + k] = w(p[k]);
        c[18 + k] = w(q[k]);
    }

    // ---- once per frame: three all-pass stages per lane, states c[4 + 4j + k], c[6 + 4j + k] ----
    for (int k = 0; k < 2; ++k) {
        float s[3], t[3];
        for (int j = 0; j < 3; ++j) {
            s[j] = f(c[4 + 4 * j + k]);
            t[j] = f(c[6 + 4 * j + k]);
        }
        for (int n = 0; n < count; ++n) {
            float y = frames[2 * n + k];
            for (int j = 0; j < 3; ++j) y = allpass<false>(s[j], t[j], y, p[k], q[k]);
            frames[2 * n + k] = y;
        }
        for (int j = 0; j < 3; ++j) {
            c[4 + 4 * j + k] = w(s[j]);
            c[6 + 4 * j + k] = w(t[j]);
        }
    }

    // ---- once per block of two frames: the ring and the sections ----
    const Ring word{c[-31], ringWords, ring, ringAddress};
    const std::uint32_t tap = c[-32];
    const float in = f(c[-21]), poleA = f(c[-19]), inB = f(c[-20]), poleB = f(c[-18]);
    const float dryIn = f(c[-9]), poleC = f(c[-8]), dryInD = f(c[-13]), poleD = f(c[-12]);
    const float wet[2] = {f(c[-5]), f(c[-4])};
    std::uint32_t write = c[-30];
    float sa[2] = {f(c[-17]), f(c[-16])}, sb[2] = {f(c[-15]), f(c[-14])};
    float sc[2] = {f(c[-7]), f(c[-6])}, sd[2] = {f(c[-11]), f(c[-10])};
    for (int n = 0; n < count; n += 2) {
        float* frame = frames + 2 * n;
        for (int i = 0; i < 2; ++i) {
            word[write] = w(frame[2 * i]);
            word[write + 1] = w(frame[2 * i + 1]);
            write = word.next(write, 2);
        }
        // The second frame's pair is read on without wrapping: at the ring's
        // end it is the two words after it, which the routine never writes.
        const std::uint32_t from = word.next(write, tap);
        for (int k = 0; k < 2; ++k)
            for (int i = 0; i < 2; ++i) {
                const float x = frame[2 * i + k];
                // the wet path through A then B, the dry one through C and D
                const float v = section<true>(sb[k], inB, section<false>(sa[k], in, f(word[from + 2 * i + k]), poleA), poleB);
                const float zc = section<true>(sc[k], dryIn, x, poleC);
                const float zd = section<false>(sd[k], dryInD, x, poleD);
                frame[2 * i + k] = v * wet[k] + (zd + zc);
            }
    }
    c[-30] = c[-29] = write;
    for (int k = 0; k < 2; ++k) {
        c[-17 + k] = w(sa[k]);
        c[-15 + k] = w(sb[k]);
        c[-7 + k] = w(sc[k]);
        c[-11 + k] = w(sd[k]);
    }
}

} // namespace nordvst::fx