#pragma once
// FLANG: the Mod 2 flanger of the Nord Stage 4 (kFx2Type 2 and its variation
// 3), written as direct C++ from the firmware routine 0x12348D.
//
// Ported from nd-matrix-1 crates/nord-core/src/fx/fw_flang.rs (PolyForm
// Noncommercial 1.0.0), the same way as PHAS 0 and 1: the routine's operations
// in its order, on plain floats. nd-matrix-1 holds its own port to the golden
// vectors at 1e-4 (f32 against the firmware's 40-bit registers through a
// feedback path), and so is this one (tests/golden/flang_golden.h).
//
// Once per call the routine advances a phase, smooths the delay pair c[-16..-15]
// into c[-14..-13] and the feedback gains c[-31..-30] towards c[-32], and turns
// the phase into a delay per lane: c[-13] + 2 c[-14] m, m the phase's distance
// from 0 (left) or one of the two from the right phase (c[-3] picks). Then, per
// frame, it writes the input plus feedback to a stereo ring and reads one tap per
// lane, interpolated between two frames.

#include "fx/sharc.h"

#include <bit>
#include <cstdint>

namespace nordvst::fx {

// The firmware ring's length in words (L6): 512 stereo frames, interleaved.
inline constexpr std::uint32_t kFlangRingWords = 0x400;

// One call on `count` stereo frames, [l0, r0, l1, r1, ...], in place; `c`
// points at c[0] of the context. `phase` is where c[-17] points: the pair the
// routine reads its phase from (the live install points it at c[-19]). The ring
// words are addresses in the context (c[-25] the start, c[-26] the write
// position); `ring` holds the word at `ringAddress`, and `ringWords` of them
// from c[-25] on are the ring (the firmware's kFlangRingWords; more at a host
// rate whose delays, rescaled, would not fit). `count` must be even.
inline void flang(std::uint32_t* c, const std::uint32_t* phase, std::uint32_t* ring,
                  std::uint32_t ringAddress, std::uint32_t ringWords, float* frames, int count) {
    using namespace sharc;
    c[2] = std::uint32_t(count / 2);   // the block count word the ARM writes

    // ---- once per call ----
    c[-19] = c[-18] = c[-19] + c[-20];
    for (int k = 0; k < 2; ++k) {
        const float target = f(c[-16 + k]);
        c[-14 + k] = w(smooth(f(c[-14 + k]), target));
    }
    const float swing = f(c[-14]) + f(c[-14]), centre = f(c[-13]);
    const float left = phaseMagnitude(phase[0]), right = phaseMagnitude(phase[1]);
    const float m[2] = {c[-3] != 0 ? right : left, c[-3] != 0 ? 1.0f - right : right};
    const float span = f(c[-4]);
    const float c32 = f(c[-32]);
    float gain[2], frac[2], rest[2];
    std::uint32_t step[2];
    for (int k = 0; k < 2; ++k) {
        gain[k] = smooth(f(c[-31 + k]), c32);
        c[-31 + k] = w(gain[k]);
        const float delay = swing * m[k] + centre;
        const auto whole = std::int32_t(delay);
        frac[k] = delay - float(whole);
        rest[k] = span - frac[k];
        step[k] = std::uint32_t(whole) + std::uint32_t(whole);   // in words: two per frame
    }
    // The routine leaves its per-lane words in the context, as the ARM sees them.
    c[-10] = step[0];
    c[-9] = step[1];
    c[-8] = w(frac[0]);
    c[-7] = w(rest[0]);
    c[-6] = w(frac[1]);
    c[-5] = w(rest[1]);

    // ---- once per frame ----
    const Ring word{c[-25], ringWords, ring, ringAddress};
    const float c29 = f(c[-29]), c22 = f(c[-22]), c21 = f(c[-21]);
    std::uint32_t write = c[-26];
    float feedback[2] = {f(c[-12]), f(c[-11])};
    for (int n = 0; n < count; ++n) {
        float* frame = frames + 2 * n;
        word[write] = w(frame[0] * c29 + feedback[0]);
        word[write + 1] = w(frame[1] * c29 + feedback[1]);
        write = word.next(write, 2);
        // Left reads the even words of two frames, right the odd ones.
        const std::uint32_t a = word.next(write, step[0]), a2 = word.next(a, 2);
        const std::uint32_t b = word.next(write, step[1]), b2 = word.next(b, 2);
        const float tap[2] = {frac[0] * f(word[a]) + rest[0] * f(word[a2]),
                              frac[1] * f(word[b + 1]) + rest[1] * f(word[b2 + 1])};
        for (int k = 0; k < 2; ++k) {
            feedback[k] = tap[k] * gain[k];
            frame[k] = frame[k] * c21 + tap[k] * c22;
        }
    }
    c[-27] = c[-26] = write;
    c[-12] = w(feedback[0]);
    c[-11] = w(feedback[1]);
}

} // namespace nordvst::fx