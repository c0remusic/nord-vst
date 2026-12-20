#pragma once
// The register machine the two reverb routines' generated steps run on
// (spring_steps.h, rvbm_steps.h).
//
// From nd-matrix-1 crates/nord-core/src/fx/fw_rvb_core.rs, fw_leslie_core.rs,
// fw_leslie_ops.rs, fw_rvbm_ops.rs and fw_short_float.rs (PolyForm
// Noncommercial 1.0.0), on the number format nd-matrix-1's engine runs: its
// f32 path (fw_ext40.rs `impl Fp for f32`), where every float result is a
// single rounded and flushed to zero below the smallest normal.
//
// The FX routines run in SIMD mode: a data register is a pair (PEx, PEy). A
// register element is held here as its 32-bit word. nd-matrix-1 keeps a float
// result as a float and a loaded or integer result as a word; on the f32 path
// the two read the same (a float result is already flushed), except for the
// flags, which nd-matrix-1 takes from a word by its bits and from a float by
// its value. The generated steps take flags of integer results only, so the
// word view is exact.
//
// Memory is a few windows of the firmware's (or the port's own) addresses; a
// read outside every window gives 0 and a store there is dropped, as in
// nd-matrix-1. Every word carries the epoch it was written in, and a word of
// an older epoch reads as zero: clear() empties the memory in O(1), without
// the stores a clear of the reverb lines would take on the audio thread (the
// delay unit's "unwritten reads as zero", per word). The storage is
// allocated once, by allocate().

#include "fx/sharc.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <emmintrin.h>
#include <initializer_list>
#include <vector>

namespace nordvst::fx::rvb {

using P = std::array<std::uint32_t, 2>;   // [PEx, PEy]

inline P bc(std::uint32_t w) { return {w, w}; }

// A float result as the f32 path keeps it: rounded to single, flushed.
inline std::uint32_t word(float x) { return sharc::flushed(sharc::w(x)); }

// `Ii += Mm` honouring Li / Bi: the wrap is one buffer length, L = 0 a plain add.
//
// `wide` (the default, ASSUMED): on a circular buffer the address is 30 bits and Mm is signed at
// bit 29. The multi-tap reverb's tap words (reverb_words.h, the ARM's) carry their offset that
// way: +0x480 is 0xC0000480, -0x19BA is 0x3FFFE646, bits 31:30 the inverse of the sign. Taken as
// 32-bit offsets they leave the SDRAM line (0x08020000, 0x5000 words) for 0xC802.... / 0x4802....,
// which read zero here; only when the line's wrap brings one back in does a tap read the line, a
// pulse every 0x5000 calls (1.888 s at F), heard on Ithaca Pad (2026-12-18). The sharc-fx oracle
// and nd-matrix-1 take the 32-bit form, which no hardware capture settles; the user chose the
// 30-bit one, which wraps every tap in the line. `wide` false is the oracle's, for its goldens.
inline std::uint32_t dagNext(std::uint32_t i, std::uint32_t m, std::uint32_t l, std::uint32_t b, bool wide = true) {
    if (l == 0) return i + m;
    if (!wide) return sharc::Ring{b, l, nullptr, 0}.next(i, m);
    const std::uint32_t by = (m & 0x20000000u) != 0 ? m | 0xC0000000u : m & 0x3FFFFFFFu;
    return sharc::Ring{b, l, nullptr, 0}.next(i & 0x3FFFFFFFu, by);
}

// FPACK: an IEEE single to the 16-bit short float (sign 15, exponent 14..11,
// fraction 10..0).
inline std::uint32_t fpack(std::uint32_t x) {
    const std::uint32_t sign = (x >> 31) << 15;
    const std::uint32_t e = (x >> 23) & 0xFF, frac = x & 0x7FFFFF;
    const auto round = [](std::uint32_t value, std::uint32_t drop) {
        const std::uint32_t kept = value >> drop, rest = value & ((1u << drop) - 1), half = 1u << (drop - 1);
        return kept + std::uint32_t(rest > half || (rest == half && (kept & 1) == 1));
    };
    std::uint32_t magnitude = 0;
    if (e >= 136) return sign | 0x7FFF;
    if (e >= 121) magnitude = ((((e >> 7) & 1) << 3 | (e & 7)) << 11) + round(frac, 12);
    else if (e >= 110) magnitude = round(0x800000 | frac, 133 - e);
    return sign | std::min(magnitude, 0x7FFFu);
}

// FUNPACK: the short float in the low half of x to an IEEE single.
inline std::uint32_t funpack(std::uint32_t x) {
    const std::uint32_t sign = ((x >> 15) & 1) << 31, exp = (x >> 11) & 0xF, frac = x & 0x7FF;
    if (exp != 0) {
        const std::uint32_t msb = exp >> 3;
        const std::uint32_t e8 = (msb << 7) | (((1 - msb) * 0xF) << 3) | (exp & 7);
        return sign | (e8 << 23) | (frac << 12);
    }
    if (frac == 0) return sign;
    const std::uint32_t lead = std::uint32_t(std::countl_zero(frac)) - 21;
    return sign | ((120 - lead) << 23) | (((frac << (lead + 1)) & 0x7FF) << 12);
}

struct Flags { std::array<bool, 2> an, az; };

// The data, DAG and flag registers.
struct Registers {
    P rg[16] = {};
    std::uint32_t i[16] = {}, m[16] = {}, l[16] = {}, b[16] = {};
    std::array<bool, 2> an = {}, az = {};
};

class Machine : public Registers {
public:
    // The windows (base, words), zeroed. Allocates: off the audio thread.
    void allocate(std::initializer_list<std::array<std::uint32_t, 2>> windows) {
        assert(windows.size() <= window_.size());
        std::uint32_t total = 0;
        windows_ = 0;
        for (const auto& w : windows) {
            window_[windows_++] = {w[0], w[1], total};
            total += w[1];
        }
        mem_.assign(total, 0u);
        epochOf_.assign(total, 0u);
        epoch_ = 1;
    }

    // Every word reads zero again: a new epoch, no store.
    void clear() {
        if (++epoch_ == 0) {   // once in 2^32 clears
            std::fill(epochOf_.begin(), epochOf_.end(), 0u);
            epoch_ = 1;
        }
    }

    void resetRegisters() { static_cast<Registers&>(*this) = Registers{}; }

    std::uint32_t rd(std::uint32_t a) const {
        const int s = slot(a);
        return s >= 0 && epochOf_[std::size_t(s)] == epoch_ ? mem_[std::size_t(s)] : 0u;
    }
    void wr(std::uint32_t a, std::uint32_t w) {
        const int s = slot(a);
        if (s < 0) return;
        mem_[std::size_t(s)] = w;
        epochOf_[std::size_t(s)] = epoch_;
    }
    // A pair store: PEx at a, PEy at a + 1.
    void wr2(std::uint32_t a, P p) {
        wr(a, p[0]);
        wr(a + 1, p[1]);
    }

    // A register element the steps take as a count (the generated loops).
    static std::uint32_t uniform(std::uint32_t w) { return w; }

    P r(int n) const { return rg[n]; }
    P ld(std::uint32_t a) const { return {rd(a), rd(a + 1)}; }
    // A load through I1 or I9: the PEx word in both elements (BDCST).
    P ldb(std::uint32_t a) const { return bc(rd(a)); }

    std::uint32_t a(int k, int off) const { return i[k] + std::uint32_t(off); }
    std::uint32_t modi(int k, int mm) const { return dagNext(i[k], m[mm], l[k], b[k], wide); }
    std::uint32_t modimm(int k, std::uint32_t imm) const { return dagNext(i[k], imm, l[k], b[k], wide); }
    bool wide = true;   // dagNext's addressing; false the oracle's (its goldens). Not a register: kept by resetRegisters
    // `Ii + Mm` without wrap or write-back (the register pre-modify form).
    std::uint32_t plain(int k, int j) const { return i[k] + m[j]; }

    // ---- float operations, per element
    static P fadd(P x, P y) { return out(_mm_add_ps(in(x), in(y))); }
    static P fsub(P x, P y) { return out(_mm_sub_ps(in(x), in(y))); }
    static P fmul(P x, P y) { return out(_mm_mul_ps(in(x), in(y))); }
    static P favg(P x, P y) { return out(_mm_mul_ps(_mm_add_ps(in(x), in(y)), _mm_set1_ps(0.5f))); }
    // PASS: the value as a float, no rounding.
    static P fpass(P x) { return {word(sharc::value(x[0])), word(sharc::value(x[1]))}; }
    static P fabs(P x) { return {word(std::fabs(sharc::value(x[0]))), word(std::fabs(sharc::value(x[1])))}; }
    // FLOAT Rx BY scale.
    static P ffloat(P x, P s) {
        P y;
        for (int c = 0; c < 2; ++c) y[c] = word(float(std::ldexp(double(std::int32_t(x[c])), std::int32_t(s[c]))));
        return y;
    }
    // TRUNC Fx: all ones out of range.
    static P ftrunc(P x) {
        P y;
        for (int c = 0; c < 2; ++c) {
            const double v = std::trunc(double(sharc::value(x[c])));
            y[c] = v >= -2147483648.0 && v < 2147483648.0 ? std::uint32_t(std::int32_t(v)) : 0xFFFFFFFFu;
        }
        return y;
    }
    static P swap(P x) { return {x[1], x[0]}; }

    // ---- integer and shifter operations, on the words
    static P iadd(P x, P y) { return {x[0] + y[0], x[1] + y[1]}; }
    static P isub(P x, P y) { return {x[0] - y[0], x[1] - y[1]}; }
    static P ipass(P x) { return x; }
    // BTGL Rx BY bit.
    static P ibtgl(P x, P bit) { return {x[0] ^ (1u << (bit[0] & 31)), x[1] ^ (1u << (bit[1] & 31))}; }
    // FEXT: len bits at pos, sign extended when se is not zero.
    static P fext_p(P x, P pos, P len, P se) {
        P y;
        for (int c = 0; c < 2; ++c) {
            std::uint32_t v = pos[c] < 32 ? x[c] >> pos[c] : 0u;
            v &= mask(len[c]);
            if (se[c] != 0 && len[c] > 0 && pos[c] + len[c] <= 32 && ((v >> (len[c] - 1)) & 1) == 1) v |= ~mask(len[c]);
            y[c] = v;
        }
        return y;
    }
    // Rn = Rm OR FDEP Rx BY pos:len.
    static P fdep_or(P old, P x, P pos, P len) {
        P y;
        for (int c = 0; c < 2; ++c)
            y[c] = old[c] | std::uint32_t(std::uint64_t(x[c] & mask(len[c])) << std::min(pos[c], 63u));
        return y;
    }
    static P fpack_p(P x) { return {fpack(x[0]), fpack(x[1])}; }
    static P funpack_p(P x) { return {funpack(x[0]), funpack(x[1])}; }

    // (AN, AZ) of an integer result: by sign and by zero.
    static Flags flags(P x) {
        return {{(x[0] & 0x80000000u) != 0, (x[1] & 0x80000000u) != 0}, {x[0] == 0, x[1] == 0}};
    }
    // IF NE: the new value where the last result was not zero.
    P cond_ne(P old, P now) const { return {az[0] ? old[0] : now[0], az[1] ? old[1] : now[1]}; }

private:
    // A pair into the low two lanes of an SSE register, each element read as
    // sharc::value reads it; and a result out, each element flushed as word()
    // keeps it. Both elements in one instruction, each the scalar operation's
    // IEEE single result: the same words.
    static __m128 flush(__m128 v) {
        const __m128i bits = _mm_castps_si128(v);
        const __m128i zeroExp = _mm_cmpeq_epi32(_mm_and_si128(bits, _mm_set1_epi32(0x7F800000)), _mm_setzero_si128());
        return _mm_castsi128_ps(_mm_andnot_si128(zeroExp, bits));
    }
    static __m128 in(P x) { return flush(_mm_castsi128_ps(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(x.data())))); }
    static P out(__m128 v) {
        P y;
        _mm_storel_epi64(reinterpret_cast<__m128i*>(y.data()), _mm_castps_si128(flush(v)));
        return y;
    }

    static std::uint32_t mask(std::uint32_t len) { return len >= 32 ? 0xFFFFFFFFu : (1u << len) - 1; }

    int slot(std::uint32_t a) const {
        for (int k = 0; k < windows_; ++k) {
            const std::uint32_t d = a - window_[k].base;
            if (d < window_[k].words) return int(window_[k].at + d);
        }
        return -1;
    }

    struct Window { std::uint32_t base, words, at; };
    std::array<Window, 5> window_ = {};
    int windows_ = 0;
    std::vector<std::uint32_t> mem_, epochOf_;
    std::uint32_t epoch_ = 1;
};

} // namespace nordvst::fx::rvb
