#pragma once
// What every firmware routine port shares: the context the routines keep their
// state in, and the SHARC's float operations where they differ from the CPU's.
//
// From nd-matrix-1 crates/nord-core/src/fx/fw_pe.rs and fw_pe_ops.rs
// (PolyForm Noncommercial 1.0.0), whose semantics are VERIFIED there against
// the SHARC oracle. Callers run with denormals flushed (DAZ/FTZ): the SHARC
// reads a zero exponent field as zero, and so does the CPU then.

#include <bit>
#include <cmath>
#include <cstdint>

namespace nordvst::fx::sharc {

// A routine's context words, c[-0x20] .. c[0x2A]; index = kOrigin + offset.
// The routines take a pointer at c[0].
inline constexpr int kContextWords = 0x4B;
inline constexpr int kOrigin = 0x20;

inline float f(std::uint32_t w) { return std::bit_cast<float>(w); }
inline std::uint32_t w(float x) { return std::bit_cast<std::uint32_t>(x); }

// A float word as the SHARC reads it: a zero exponent field reads as zero.
// Without a branch: the exponent of a routine's data is unpredictable, and the
// mispredicted branch cost SPRING 31 % of its time and the multi-tap 20 %.
inline std::uint32_t flushed(std::uint32_t word) { return word & (0u - std::uint32_t((word & 0x7F800000u) != 0)); }
inline float value(std::uint32_t word) { return f(flushed(word)); }

// The firmware's frame rate: every word of every routine is per frame at F
// (VERIFIED in nd-matrix-1, dsp-frame-rate.md).
inline constexpr double kFirmwareRateHz = 43402.34375;

// `Rn = FIX Fx BY scale`: round to nearest even; out of range gives all ones. A double holds a
// 40-bit register exactly (the synth LFO's, synth/lfo.h); a float promotes to it exactly.
inline std::uint32_t fixBy(double x, int scale) {
    if (x == 0.0) return 0;
    const double r = std::nearbyint(std::ldexp(x, scale));
    if (!(r >= -2147483648.0 && r < 2147483648.0)) return 0xFFFFFFFFu;
    return std::uint32_t(std::int64_t(r));
}

// |FLOAT word BY -31|: a phase word as a position in [0, 1].
inline float phaseMagnitude(std::uint32_t word) {
    const float p = float(double(std::int32_t(word)) * 0x1p-31);
    return p < 0.0f ? -p : p;
}

// RECIPS seed fraction by the 7 most significant bits of the input fraction
// (VERIFIED against the oracle in nd-matrix-1, fw_pe_ops.rs).
inline constexpr std::uint8_t kRecipsSeed[128] = {
    0xFF, 0xFC, 0xF8, 0xF4, 0xF0, 0xEC, 0xE8, 0xE4, 0xE0, 0xDE, 0xDA, 0xD6, 0xD4, 0xD0, 0xCC, 0xCA,
    0xC6, 0xC2, 0xC0, 0xBC, 0xBA, 0xB6, 0xB4, 0xB2, 0xAE, 0xAC, 0xA8, 0xA6, 0xA4, 0xA0, 0x9E, 0x9C,
    0x98, 0x96, 0x94, 0x92, 0x8E, 0x8C, 0x8A, 0x88, 0x86, 0x82, 0x80, 0x7E, 0x7C, 0x7A, 0x78, 0x76,
    0x74, 0x72, 0x70, 0x6E, 0x6C, 0x6A, 0x68, 0x66, 0x64, 0x62, 0x60, 0x5E, 0x5C, 0x5A, 0x58, 0x56,
    0x54, 0x52, 0x50, 0x50, 0x4E, 0x4C, 0x4A, 0x48, 0x46, 0x46, 0x44, 0x42, 0x40, 0x3E, 0x3E, 0x3C,
    0x3A, 0x38, 0x38, 0x36, 0x34, 0x32, 0x32, 0x30, 0x2E, 0x2E, 0x2C, 0x2A, 0x28, 0x28, 0x26, 0x24,
    0x24, 0x22, 0x20, 0x20, 0x1E, 0x1E, 0x1C, 0x1A, 0x1A, 0x18, 0x18, 0x16, 0x14, 0x14, 0x12, 0x12,
    0x10, 0x0E, 0x0E, 0x0C, 0x0C, 0x0A, 0x0A, 0x08, 0x08, 0x06, 0x06, 0x04, 0x04, 0x02, 0x02, 0x00,
};

// `Fn = RECIPS Fx`: the seed of 1/x, 8 bits of fraction.
inline float recips(float x) {
    if (x == 0.0f)
        return std::bit_cast<float>(0x7F800000u);
    const std::uint32_t bits = w(x);
    const int e = int((bits >> 23) & 0xFF) - 127;
    if (e > 125)
        return 0.0f;
    const float seed = float(kRecipsSeed[(bits >> 16) & 0x7F]);
    float mag = 1.0f + seed / 256.0f;
    // 2^(-e-1), exact in float for the exponents a normal input can have
    mag *= std::bit_cast<float>(std::uint32_t(127 - e - 1) << 23);
    return x < 0.0f ? -mag : mag;
}

// n / d the routine's way: the RECIPS seed, then two Newton steps.
inline float divide(float n, float d) {
    float r = recips(d);
    float t = r * d;
    float q = r * n;
    r = 2.0f - t;
    t = r * t;
    q = r * q;
    r = 2.0f - t;
    return r * q;
}

// A circular buffer as the DAGs address it: `words` words from `base`, a
// post-modify wrapping once by its length; `memory` holds the word at `address`.
struct Ring {
    std::uint32_t base, words;
    std::uint32_t* memory;
    std::uint32_t address;

    std::uint32_t next(std::uint32_t at, std::uint32_t by) const {
        const std::uint32_t n = at + by;
        if (std::int32_t(by) >= 0) return n >= base + words ? n - words : n;
        return n < base ? n + words : n;
    }
    std::uint32_t& operator[](std::uint32_t at) const { return memory[at - address]; }
    // A ring split in two halves, `second` words apart, each followed by a copy
    // of its first pair: a read past a half's end sees its start.
    void guardPairs(std::uint32_t second) const {
        const std::uint32_t halves[2] = {base, base + second};
        for (const std::uint32_t half : halves) {
            (*this)[half + words] = (*this)[half];
            (*this)[half + words + 1] = (*this)[half + 1];
        }
    }
};

// The one-pole smoothing the routines apply once per call, towards a target.
inline constexpr float kSmoothing = std::bit_cast<float>(0x3f7da3c2u);
inline float smooth(float state, float target, float k) { return target + (state - target) * k; }
inline float smooth(float state, float target) { return smooth(state, target, kSmoothing); }

// The odd polynomial the LFOs shape a triangle with: (x a + x^3 b) + x^5 c.
inline float oddPoly(float x, float a, float b, float c) {
    const float x2 = x * x, x3 = x * x2, x5 = x2 * x3;
    return (x * a + x3 * b) + x5 * c;
}

// A tap of a ring split in two halves `second` words apart (ENS, SPIN, CHOR):
// the left lane reads the second half `left` words on from the write position,
// the right the first `right` words on, each interpolated between two frames,
// for both frames of a block: y[frame][lane].
struct HalfTap {
    std::uint32_t left, right;
    float l0, l1, r0, r1;
    void read(const Ring& word, std::uint32_t write, std::uint32_t second, float y[2][2]) const {
        const std::uint32_t a = word.next(write, left) + second, b = word.next(write, right);
        for (int i = 0; i < 2; ++i) {
            y[i][0] = l0 * f(word[a + i]) + l1 * f(word[a + i + 1]);
            y[i][1] = r0 * f(word[b + i]) + r1 * f(word[b + i + 1]);
        }
    }
};

// SPIN and CHOR write each channel to its half, a pair per frame, right then
// left: the word after each frame's is the next one's to overwrite.
inline std::uint32_t writeHalves(const Ring& word, std::uint32_t at, std::uint32_t second, float l, float r) {
    word[at + second] = w(l);
    word[at + second + 1] = w(r);
    word[at] = w(r);
    word[at + 1] = w(l);
    return word.next(at, 1);
}

inline float clip(float x, float bound) {
    const float b = bound < 0.0f ? -bound : bound;
    return x < -b ? -b : (x > b ? b : x);
}

// One all-pass stage of PHAS 1 and VIBE: states s and t, coefficients p and q;
// PHAS 1 clips the state it keeps to +-1.
template <bool Clipped>
inline float allpass(float& s, float& t, float x, float p, float q) {
    const float u = t + s * p;
    const float y = (x - u) - s * q;
    t = u;
    float held = y * p + s;
    if constexpr (Clipped) held = clip(held, 1.0f);
    s = held;
    return (u + y) - q * held;
}

// A first-order section of VIBE and CHOR's variation: y = s + g x, and the state
// y p - g x, or g x - y p (Minus).
template <bool Minus>
inline float section(float& s, float g, float x, float p) {
    const float a = g * x;
    const float y = s + a;
    s = Minus ? a - y * p : y * p - a;
    return y;
}

} // namespace nordvst::fx::sharc
