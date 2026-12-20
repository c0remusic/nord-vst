#pragma once
// SYNC waves 1..8: the ANALOG oscillator stages of the firmware strip, Core 2 routines, with their
// ratio table, written as direct C++.
//
// Ported from nd-matrix-1 crates/nord-core/src/synth/ (rev 88cceab, PolyForm Noncommercial 1.0.0),
// keeping the same operations in the same order on plain floats:
//   SYNC 1        0x1226DD  fw_sync1.rs sync1_core (helper 0x1251D4 twice, sine 0x12522E), high pass
//   SYNC 2        0x122A32  fw_sync.rs sync2_core, a hard-sync saw pair
//   SYNC 3, 4, 5  0x122C5C  fw_sync3.rs sync3_core, square edges and the pulse word, high pass
//                           (SYNC 4, 5: synth_stage_sync3.py on their pulse words)
//   SYNC 6        0x1239BE  fw_sync6.rs sync6_core
//   SYNC 7        0x123C7C  fw_sync6.rs sync7_core
//   SYNC 8        0x123FE9  fw_sync6.rs sync8_core
//   the ratio     DM(0xB074C..)  fw_sync_table.rs SYNC_TABLE, fw_sync.rs sync_ratio
// with fade, signedPhase and wrap1 of sub_osc.h, sinePoly, cube and PhaseStageT / SetupStageT / HighPassT of
// shapes.h (the phase step of fw_stages/mod.rs, the high pass of fw_sine_hp.rs OutputHighPass, as
// FwStageState::sample applies it to SYNC 1 and 3). Written once on the sample type T: float, or
// FV for eight voices at once (lanes.h); the table read is the only FV overload (two gathers of
// the same words). The one-lane form, UNISON OFF, is held to nd-matrix-1's output word for word and
// to its Python-model grids at its own tolerances (tests/synth_sync_test.cpp); the two-lane form of
// UNISON 1..3 to the Python models (tests/synth_osc_unison_test.cpp).
//
// The shape word s5 indexes the table: the sync ratio h = SYNC_TABLE(128 s5), linear between
// entries, 1 at s5 = 0 rising about 2^(i / 32) to 16 at s5 = 1. Each stage multiplies the phase by
// h (the slave), so OSC CTRL sweeps the slave from unison to four octaves up. Above s5 = 1 the
// table restarts at 0.092 and falls to 1e-6 (entries 129..257, as read from the image).
//
// Each core takes (t, dt, iSy, shape) as the shapes.h cores do; none reads dt. No stage needs an
// input beyond (dt, shape): the slave ratio comes from the shape word alone. Rate: 2F, 4 samples a
// call, iSy = dt = f / 2F, as nd-matrix-1's golden tests call these cores.
//
// Provenance (nd-matrix-1's): every stage VERIFIED by its Python model against the oracle (SYNC 2
// 960 of 960 words, SYNC 3..5 960 of 960, SYNC 1, 6, 7, 8 320 of 320 each); the table derived
// from the oracle's memory after boot; the index FEXT(FIX(s5, 30), 23:8), 128 steps per unit of
// s5, VERIFIED (listing 0x24549C..0x2454B0); the pulse word of SYNC 3, 4 and 5 the ARM writes per
// type, VERIFIED (nd-matrix-1's ARM run, synth-p-words.csv), SYNC 4 and 5 held to the Python model
// on their words (golden/synth_sync_pulse_py.h). ASSUMED: the shape word follows OSC CTRL; SYNC 1's
// ratio word is 1; the phases start at 0 when a voice starts (oscillator 2's and lane y's too).

#include "synth/lanes.h"
#include "synth/shapes.h"
#include "synth/sharc40.h"
#include "synth/sub_osc.h"

#include <immintrin.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <type_traits>

namespace nordvst::synth {

namespace sync_words {
// fw_sync_table.rs SYNC_TABLE: 258 words of the ORG core 2 image at DM(0xB074C).
inline constexpr std::uint32_t kTable[258] = {
    0x3f800000, 0x3f82d33c, 0x3f85b670, 0x3f88a9f4, 0x3f8bae25, 0x3f8ec360, 0x3f91ea08, 0x3f95227d,
    0x3f986d25, 0x3f9bca66, 0x3f9f3aa9, 0x3fa2be5a, 0x3fa655e6, 0x3faa01bf, 0x3fadc255, 0x3fb1981f,
    0x3fb58395, 0x3fb98530, 0x3fbd9d6f, 0x3fc1ccd0, 0x3fc613d7, 0x3fca7309, 0x3fceeaef, 0x3fd37c14,
    0x3fd82708, 0x3fdcec5b, 0x3fe1cca3, 0x3fe6c878, 0x3febe076, 0x3ff1153c, 0x3ff6676c, 0x3ffbd7ae,
    0x4000b354, 0x40038a87, 0x400671c5, 0x4009696c, 0x400c71d7, 0x400f8b64, 0x4012b676, 0x4015f36e,
    0x401942b3, 0x401ca4aa, 0x402019bf, 0x4023a25c, 0x40273ef1, 0x402aefee, 0x402eb5c6, 0x403290f0,
    0x403681e3, 0x403a891c, 0x403ea717, 0x4042dc55, 0x4047295a, 0x404b8eac, 0x40500cd5, 0x4054a460,
    0x405955de, 0x405e21e0, 0x406308fd, 0x40680bcd, 0x406d2aee, 0x40726700, 0x4077c0a4, 0x407d3884,
    0x408167a5, 0x408442d2, 0x40872e22, 0x408a29f1, 0x408d369b, 0x40905481, 0x40938402, 0x4096c584,
    0x409a196b, 0x409d8020, 0x40a0fa0d, 0x40a4879e, 0x40a82942, 0x40abdf6b, 0x40afaa8c, 0x40b38b1d,
    0x40b78196, 0x40bb8e73, 0x40bfb233, 0x40c3ed57, 0x40c84062, 0x40ccabdd, 0x40d13051, 0x40d5ce4b,
    0x40da865c, 0x40df5917, 0x40e44712, 0x40e950e8, 0x40ee7736, 0x40f3ba9c, 0x40f91bc0, 0x40fe9b49,
    0x41021cf1, 0x4104fc1f, 0x4107eb86, 0x410aeb83, 0x410dfc73, 0x41111eb7, 0x411452af, 0x411798c0,
    0x411af151, 0x411e5cca, 0x4121db95, 0x41256e21, 0x412914db, 0x412cd037, 0x4130a0a9, 0x413486a9,
    0x413882af, 0x413c9539, 0x4140bec5, 0x4144ffd7, 0x414958f1, 0x414dca9d, 0x41525565, 0x4156f9d8,
    0x415bb885, 0x41609202, 0x416586e5, 0x416a97ca, 0x416fc54f, 0x41751015, 0x417a78c2, 0x41800000,
    0x41800000, 0x3dbcbf3f, 0x3d9b0a10, 0x3d7fe87d, 0x3d542767, 0x3d30a333, 0x3d13abe1, 0x3cf7e188,
    0x3cd0d433, 0x3cb0902b, 0x3c95cc65, 0x3c7f0650, 0x3c59c65a, 0x3c3a88fd, 0x3c203f45, 0x3c0a0dd5,
    0x3bee84d8, 0x3bce96e6, 0x3bb3636f, 0x3b9c26a7, 0x3b883ed3, 0x3b6e4c79, 0x3b50dba5, 0x3b377247,
    0x3b2175db, 0x3b0e6533, 0x3afba67f, 0x3adec923, 0x3ac597a4, 0x3aaf8f7a, 0x3a9c4092, 0x3a8b4d50,
    0x3a78c853, 0x3a5e8155, 0x3a474ede, 0x3a32cc45, 0x3a20a1a0, 0x3a1083c6, 0x3a023249, 0x39eae840,
    0x39d43099, 0x39bfea66, 0x39adcbd5, 0x399d947a, 0x398f0bf7, 0x398200a0, 0x396c8f09, 0x395778cd,
    0x394478c0, 0x39335684, 0x3923dc68, 0x3915df7a, 0x39093776, 0x38fb7d8f, 0x38e6b52b, 0x38d3cff6,
    0x38c2a85b, 0x38b308ab, 0x38a4d0af, 0x3897dad2, 0x388c06de, 0x388139fc, 0x386eb2a5, 0x385c9ed1,
    0x384c1846, 0x383cf411, 0x382f073f, 0x38224712, 0x38168898, 0x380bc113, 0x3801db0c, 0x37f16c94,
    0x37e09023, 0x37d10b4a, 0x37c2b318, 0x37b5878b, 0x37a94838, 0x379df51d, 0x379378c3, 0x3789d328,
    0x3780d959, 0x3770ebba, 0x37617c5c, 0x375339a3, 0x3745cdaa, 0x37396363, 0x372dfacf, 0x37233e08,
    0x37192d0d, 0x370ff2d1, 0x3707396f, 0x36fe57b4, 0x36ef3e3b, 0x36e12676, 0x36d3ba7c, 0x36c7a61c,
    0x36bbe7a2, 0x36b12ada, 0x36a719df, 0x369db4b1, 0x3694fb4f, 0x368c97d3, 0x3684e024, 0x367afcb5,
    0x366d90bc, 0x3660d08f, 0x3654bc2f, 0x3649539b, 0x363e96d4, 0x363485d9, 0x362b20aa, 0x3621bb7c,
    0x3619ade6, 0x3611a050, 0x360a3e87, 0x3603888b, 0x35f9a51d, 0x35ed90bc, 0x35e17c5c, 0x35d567fb,
    0x35cc02cd, 0x35c14605, 0x35b7e0d7, 0x35afd341, 0x35a66e13, 0x359e607d, 0x3597aa81, 0x358f9ceb,
    0x3588e6ee, 0x358637bd,
};
// fw_sync.rs STEPS and the index clamp 255.999_99 (the float 256 - 2^-16): the highest reads
// are entries 255 and 256; entry 257 is never reached.
inline constexpr float kSteps = 128.0f;
inline constexpr float kTop = 255.99999f;
static_assert(kTop == 256.0f - 0x1p-16f);
// The pulse word DM(0xC15AE) the ARM writes per type (nd-matrix-1's synth-p-words.csv, p_index
// -236, VERIFIED by run there): SYNC 3 (type 30) 0x40000000, fw_sync3.rs PULSE_WORD; SYNC 4 and 5
// (types 31, 32) 0x55555580 and 0x73333300. Each is exact as a float.
inline constexpr std::uint32_t kPulseSquare = 0x40000000, kPulse33 = 0x55555580, kPulse10 = 0x73333300;
// The word as the stage reads it, a signed fraction: 0.5, 0.6667, 0.9.
inline constexpr float pulseOf(std::uint32_t word) { return float(std::int32_t(word)) / 2147483648.0f; }
}  // namespace sync_words

// FIX(-1 / h, 31), the phase by which SYNC 2 shifts its block A: the RECIPS seed and the stage's two
// Newton steps in 40 bits (synth_wave_model.py recip_refined). D is a double, or four.
template <class D>
D negativeReciprocal(D seed, D h, D two, D minus) {
    namespace r = sharc40;
    const D sx = r::mul(seed, h), e1 = r::add(two, r::mul(minus, sx)), n2 = r::mul(e1, seed);
    return r::mul(minus, r::mul(r::add(two, r::mul(minus, r::mul(e1, sx))), n2));
}
inline std::uint32_t reciprocalWord(float h) {
    const double v = std::nearbyint(negativeReciprocal(double(fx::sharc::recips(h)), double(h), 2.0, -1.0) * 0x1p31);
    return std::uint32_t(std::int32_t(std::clamp(v, -0x1p31, 0x1p31 - 1.0)));
}
inline IV reciprocalWord(FV h) {
    const FV seed = FV::from([&](int k) { return fx::sharc::recips(h.lane(k)); });
    const auto half = [](__m128 s, __m128 x) {   // out of range, below -1: 0x80000000, the clamp's
        const __m256d v = negativeReciprocal(_mm256_cvtps_pd(s), _mm256_cvtps_pd(x), _mm256_set1_pd(2.0), _mm256_set1_pd(-1.0));
        return _mm256_cvtpd_epi32(_mm256_mul_pd(v, _mm256_set1_pd(0x1p31)));
    };
    return {_mm256_set_m128i(half(_mm256_extractf128_ps(seed.v, 1), _mm256_extractf128_ps(h.v, 1)),
                             half(_mm256_castps256_ps128(seed.v), _mm256_castps256_ps128(h.v)))};
}

// fw_sync.rs sync_ratio: h of the shape word, the table at 128 s5, linear between entries lo and hi.
// stored() is h as SYNC 2..5 hold it: formed in 40 bits, then through a 32-bit word that drops the
// register's low bits, where ratio() rounds to nearest at each step as the Rust does.
template <class T>
struct SyncStep {
    T lo, hi, c;
    T ratio() const { return lo + (hi - lo) * c; }
    T stored() const {
        namespace r = sharc40;
        if constexpr (std::is_same_v<T, float>) {
            return r::store(r::add(r::mul(r::add(double(hi), -double(lo)), double(c)), double(lo)));
        } else {
            const auto half = [](__m128 l, __m128 h, __m128 f) {
                const __m256d a = _mm256_cvtps_pd(l);
                return r::store(r::add(r::mul(r::add(_mm256_cvtps_pd(h), _mm256_sub_pd(_mm256_setzero_pd(), a)), _mm256_cvtps_pd(f)), a));
            };
            const auto top = [](const T& x) { return _mm256_extractf128_ps(x.v, 1); };
            const auto low = [](const T& x) { return _mm256_castps256_ps128(x.v); };
            return T(_mm256_set_m128(half(top(lo), top(hi), top(c)), half(low(lo), low(hi), low(c))));
        }
    }
};
inline SyncStep<float> syncStep(float shape) {
    using namespace sync_words;
    const float x = clampv(shape * kSteps, 0.0f, kTop);
    const int i = std::isnan(x) ? 0 : int(x);  // Rust's `as usize`: NaN reads entry 0
    const float c = x - float(i);
    return {fx::sharc::f(kTable[i]), fx::sharc::f(kTable[i + 1]), c};
}

// The same per lane: the two entries are gathers of the same words.
inline SyncStep<FV> syncStep(FV shape) {
    using namespace sync_words;
    const FV x = clampv(shape * kSteps, FV(0.0f), FV(kTop));
    // a NaN lane converts to INT_MIN: held to 0, as Rust's `as usize` and the scalar read it
    const __m256i i = _mm256_max_epi32(_mm256_cvttps_epi32(x.v), _mm256_setzero_si256());
    const FV c = x - FV(_mm256_cvtepi32_ps(i));
    const int* table = reinterpret_cast<const int*>(kTable);
    const FV lo(_mm256_castsi256_ps(_mm256_i32gather_epi32(table, i, 4)));
    const FV hi(_mm256_castsi256_ps(_mm256_i32gather_epi32(table + 1, i, 4)));
    return {lo, hi, c};
}

template <class T>
T syncRatio(T shape) {
    return syncStep(shape).ratio();
}


// f32::rem_euclid(1): r = x % 1, plus 1 when negative. x % 1 is x - trunc(x), exactly (the
// difference is a float's fractional part, representable; the sign of a zero is not kept, and
// every use adds 0.5 to the result's product).
template <class T>
T remEuclid1(T x) {
    const T r = x - truncv(x);
    return select(r < 0.0f, r + 1.0f, r);
}

// fw_sync.rs parabola: (1 - min(1, |x| r))^2.
template <class T>
T syncParabola(T x, T r) {
    const T d = 1.0f - minv(absv(x) * r, T(1.0f));
    return d * d;
}

// fw_sync3.rs / fw_sync6.rs edge: sg - copysign(u^2, sg), sg = sgn(d), u = 1 - min(1, |d q|),
// d = |x| - c (VERIFIED, listing 0x245B5E..0x245BD4: the sign register enters the difference).
template <class T>
T syncEdge(T absX, T c, T q) {
    const T d = absX - c;
    const T u = 1.0f - minv(absv(d * q), T(1.0f));
    const T sg = select(d < 0.0f, T(-1.0f), T(1.0f));
    return sg - copysignv(u * u, sg);
}

// The slave phase as the stages form it: x m (UUF, the upper word of the unsigned product), m the
// ratio as FIX(h, 25), so the slave cycles in the top 7 bits and their fraction below; unsigned
// words under 2^29 here.
inline std::uint32_t slaveCycles(std::uint32_t x, std::uint32_t m) {
    return std::uint32_t((std::uint64_t(x) * m) >> 32);
}
inline IV slaveCycles(IV x, IV m) {
    const __m256i even = _mm256_srli_epi64(_mm256_mul_epu32(x.v, m.v), 32);
    const __m256i odd = _mm256_mul_epu32(_mm256_srli_epi64(x.v, 32), _mm256_srli_epi64(m.v, 32));
    return {_mm256_blend_epi32(even, odd, 0xAA)};
}
// That word held to `limit` (CLIP), and its fraction as a Q32 phase (ASHIFT by 7), `offset` on.
inline std::uint32_t held(std::uint32_t y, std::uint32_t limit) { return std::min(y, limit); }
inline IV held(IV y, IV limit) { return {_mm256_min_epu32(y.v, limit.v)}; }
inline std::uint32_t slavePhase(std::uint32_t y, std::uint32_t offset) { return (y << 7) + offset; }
inline IV slavePhase(IV y, std::uint32_t offset) {
    return {_mm256_add_epi32(_mm256_slli_epi32(y.v, 7), _mm256_set1_epi32(int(offset)))};
}

// SYNC 2..5 as a lane's setup, built once a call from its oscillator 1 increment `lane`, the pitch
// word and the shape word, and one oscillator's output on it, twice: raw(t) at a float phase, as
// nd-matrix-1's Rust (UNISON OFF), and raw(x) at the firmware's Q32 phase word, as its Python models
// (synth_stage_sync.py, synth_stage_sync3.py). Their edges rise by up to 0.5 / dt a cycle of the
// phase and h multiplies it, so a float phase is up to 1.9e-4 off the firmware's (testPhaseWords).

// SYNC 2 (0x122A32), "Saw": a band-limited saw at the master phase minus the slave saw, the slave
// phase t h stopped after trunc(h) cycles; level -g.
template <class T>
struct Sync2Setup {
    using W = typename PhaseWordOf<T>::type;
    T h, g, ih, frac, fracStored, r7, q, back;
    W ratio, limit, shift;

    Sync2Setup(T, T pitch, T shape) {
        const T f = maxv(2.0f * pitch, T(1e-9f));
        const SyncStep<T> step = syncStep(shape);
        h = step.ratio();
        g = fade(f * h);
        ih = truncv(h);
        frac = h - ih;
        r7 = 0.5f / f;
        q = r7 / h;
        back = 0.5f / h;
        const T stored = step.stored(), whole = truncv(stored);
        fracStored = stored - whole;
        ratio = fix<25>(stored), limit = fix<25>(whole), shift = reciprocalWord(stored);
    }
    // block A, the phase shifted by -1 / 2h cycles, multiplied by h and stopped after ih cycles;
    // block B, the slave saw u; the master's edge on x
    T mix(T a, T u, T x, T tail) const {
        const T d = u - copysignv(syncParabola(a, q), u);
        return copysignv(syncParabola(x, r7), x) * -tail - d;
    }
    T raw(T t) const {
        return mix(signedPhase(minv(remEuclid1(t - back) * h, ih) + 0.5f), signedPhase(t * h + 0.5f), signedPhase(t),
                   frac);
    }
    T raw(W x) const {
        constexpr std::uint32_t kHalf = 0x80000000u;
        return mix(flt<-31>(slavePhase(held(slaveCycles(add(x, shift), ratio), limit), kHalf)),
                   flt<-31>(slavePhase(slaveCycles(x, ratio), kHalf)), flt<-31>(x), fracStored);
    }
    T scaled(T y) const { return y * -g; }
};

// SYNC 3..5 (0x122C5C), "Square", "Pulse 33", "Pulse 10", before the output high pass: square
// edges of the slave phase (offset by the type's pulse word) and of the master phase, blended.
template <class T, std::uint32_t PulseWord = sync_words::kPulseSquare>
struct Sync3Setup {
    using W = typename PhaseWordOf<T>::type;
    static constexpr float kPulse = sync_words::pulseOf(PulseWord);
    T h, w1, c1, q, c2, q2, g, gh, ratio;
    W slave;

    Sync3Setup(T lane, T, T shape) {
        const T a = maxv(2.0f * lane, T(1e-9f));
        const SyncStep<T> step = syncStep(shape);
        h = step.ratio();
        const T ah = a * h;
        const T e = 1.0f - minv(4.0f * ah, T(1.0f));
        const float r = 2.0f * (kPulse - 0.5f);
        w1 = minv(maxv(T(r), -e), e);
        c1 = 0.5f + 0.5f * w1;
        q = maxv(0.5f / ah, T(2.0f));
        c2 = 0.5f - 0.5f * (1.0f - minv(4.0f * a, T(1.0f)));
        q2 = maxv(0.5f / a, T(2.0f));
        ratio = (1.0f - absv(r)) / maxv(1.0f - absv(w1), T(1e-6f));
        g = fade(a), gh = fade(ah);
        slave = fix<25>(step.stored());
    }
    T mix(T y, T x) const {
        const T ta = syncEdge(absv(y), c1, q), tb = syncEdge(absv(x), c2, q2);
        const T v = 0.5f * tb + 0.5f;
        return (v * (ta - 1.0f) + 1.0f) + w1;
    }
    T raw(T t) const { return mix(signedPhase(t * h + 0.5f * kPulse), signedPhase(t)); }
    T raw(W x) const { return mix(flt<-31>(slavePhase(slaveCycles(x, slave), PulseWord)), flt<-31>(x)); }
    T scaled(T y) const { return y * g * gh * ratio; }
};

template <class T>
T sync2Core(T t, T, T iSy, T shape) {
    const Sync2Setup<T> s(iSy, iSy, shape);
    return s.scaled(s.raw(t));
}
template <class T, std::uint32_t PulseWord = sync_words::kPulseSquare>
T sync3Core(T t, T, T iSy, T shape) {
    const Sync3Setup<T, PulseWord> s(iSy, iSy, shape);
    return s.scaled(s.raw(t));
}

// A Q32 phase word and the float phase it is, both ways: phaseOf 0 .. 1, 1 reading 0.
inline std::uint32_t wordOf(float t) { return fix<32>(t >= 0.5f ? t - 1.0f : t); }
inline IV wordOf(FV t) { return fix<32>(select(t >= 0.5f, t - 1.0f, t)); }
template <class T, class W>
T phaseOf(W x) {
    const T t = flt<-32>(x), up = select(t < 0.0f, t + 1.0f, t);
    return select(up >= 1.0f, T(0.0f), up);
}
// The word, unless the float phase moved without it (UNISON OFF, a voice start): then that phase's.
// ASSUMED harmless: the firmware runs its words always, at OFF too.
inline void follow(std::uint32_t& x, float t) {
    if (phaseOf<float>(x) != t) x = wordOf(t);
}
inline void follow(IV& x, FV t) {
    const __m256i same = _mm256_castps_si256(_mm256_cmp_ps(phaseOf<FV>(x).v, t.v, _CMP_EQ_OQ));
    x.v = _mm256_blendv_epi8(wordOf(t).v, x.v, same);
}

// The stage of SYNC 2..5 on its Setup: SetupStageT's two forms, the two-lane one on the firmware's
// phase words.
template <class T, class Setup>
struct SyncWordStageT {
    using W = typename PhaseWordOf<T>::type;
    T t = 0.0f;  // phase, cycles: oscillator 1 of lane x
    // UNISON, Q32 words: that phase (follow), oscillator 1 of lane y, oscillator 2 of lanes x and y, 0 at
    // a voice start (ASSUMED)
    W x{}, y{}, x2{}, y2{};

    template <class F>
    void forEachState(F f) {
        f(t);
        f(x);
        f(y);
        f(x2);
        f(y2);
    }

    void process(T out[4], T dt, T shape, const OscUnisonWords* uni = nullptr, T* outY = nullptr) {
        if (uni != nullptr) return processLanes(out, outY, dt, shape, *uni);
        const Setup s(dt, dt, shape);
        for (int i = 0; i < 4; ++i) {
            out[i] = s.scaled(s.raw(t));
            t = wrap1(t + dt);
        }
    }

    void processLanes(T out[4], T* outY, T dt, T shape, const OscUnisonWords& w) {
        follow(x, t);
        const T d1x = dt * w.r1x, d1y = dt * w.r1y;
        const W sx1 = fix<32>(d1x), sy1 = fix<32>(d1y), sx2 = fix<32>(dt * w.r2x), sy2 = fix<32>(dt * w.r2y);
        const Setup sx(d1x, dt, shape), sy(d1y, dt, shape);
        for (int i = 0; i < 4; ++i) {
            const T o1x = sx.raw(x), o1y = sy.raw(y), o2x = sx.raw(x2), o2y = sy.raw(y2);
            out[i] = sx.scaled(mixLanes(w.x, o1x, o1y, o2x, o2y)) * w.p16OverLevel0;
            if (outY != nullptr) outY[i] = sy.scaled(mixLanes(w.y, o1y, o1x, o2y, o2x)) * w.p16OverLevel0;
            x = add(x, sx1), y = add(y, sy1), x2 = add(x2, sx2), y2 = add(y2, sy2);
        }
        t = phaseOf<T>(x);
    }
};

// fw_sync6.rs constants: (h, g1, g2, q, q2, c2, k) of SYNC 6 and 8.
template <class T>
struct Sync68 {
    T h, g1, g2, q, q2, c2, k;

    Sync68(T iSy, T shape, bool wave8) {
        const T a = maxv(2.0f * iSy, T(1e-9f));
        h = wave8 ? 2.0f * syncRatio(0.75f * shape) : syncRatio(shape);
        const T ah = a * h;
        // VERIFIED (listing 0x2474A0): SYNC 8 loads R1 = 0, so c2 is 0.5 and k is 1
        c2 = wave8 ? T(0.5f) : 0.5f - 0.5f * (1.0f - minv(4.0f * a, T(1.0f)));
        q = maxv(0.5f / ah, T(2.0f));
        q2 = maxv(0.5f / a, T(2.0f));
        g1 = fade(ah);
        g2 = fade(a);
        k = c2 / (1.0f - c2);
    }
};

// UNISON's two-lane form (osc_unison.h, SetupStageT): each core split, as nd-matrix-1's Python
// models compute it, into a lane's setup (built once a call from the lane's oscillator 1
// increment `lane`, the pitch word `pitch` and the shape word), one oscillator's output raw(t,
// own) on it (its phase t, its own increment `own`) and the lane's scale. SYNC 1
// (synth_stage_sync1.py) takes every law from the pitch word; SYNC 6, 7, 8 (synth_stage_sync6.py,
// synth_stage_sync7.py) from the lane's oscillator 1 (inc1), SYNC 8's master edge two of the
// oscillator's own increments back. SYNC 2 (from the pitch word) and SYNC 3..5 (from inc1) are above,
// on phase words.
template <class T>
struct Sync1Setup {
    T h, r7, k1, k1b, g;

    Sync1Setup(T, T pitch, T shape) {
        using namespace shape_words;
        h = syncRatio(shape);
        const T fh = maxv(2.0f * pitch, T(1e-9f)) * h;
        r7 = 0.5f / fh;
        k1 = fh * kFourThirds;
        k1b = k1 * kFourThirds;
        g = fade(fh);
    }
    // fw_sync1.rs: helper(p) - helper(p + 0.5), the helper 0x1251D4 xo^2 - w^3 k (xo =
    // signedPhase(p + 0.5), w = 1 - min(1, |signedPhase(p)| r7), shapes.h cube), windowed by
    // 0.5 - 0.5 sine(t). Each signedPhase once: signedPhase(t) is the slave phase's and the
    // window's, signedPhase(p + 0.5) helper 1's xo and helper 2's w (four for six).
    T raw(T t, T) const {
        // the slave phase: the firmware's signed fractional product (SSFR) of the phase word and
        // FIX(h, 25), so the phase as a signed fraction, t - 1 from t = 0.5 on (0.5
        // signedPhase(t), exact), times h. VERIFIED: nd-matrix-1's recorded oracle cases
        // (synth-stage-oracle-cases-rest.json 0x1226dd, phases 0.46 .. 0.98) are 48 of 48 words
        // its Python model, 7 of 48 with t h. nd-matrix-1's Rust (fw_sync1.rs) reads t h: its
        // grid never reaches t = 0.5.
        const T st = signedPhase(t);
        const T p = 0.5f * st * h;
        const T p2 = p + 0.5f;
        const T sp2 = signedPhase(p2), sp3 = signedPhase(p2 + 0.5f);
        const T w1 = 1.0f - minv(absv(signedPhase(p)) * r7, T(1.0f));   // helper(p)'s cube, k1
        const T w2 = 1.0f - minv(absv(sp2) * r7, T(1.0f));              // helper(p2)'s, k1b
        const T d = (sp2 * sp2 - w1 * w1 * w1 * k1) - (sp3 * sp3 - w2 * w2 * w2 * k1b);
        return (0.5f - 0.5f * sinePoly(2.0f * st)) * d;
    }
    T scale() const { return g; }
};
// SYNC 6 and 8: Sync68 on the lane's increment.
template <class T, bool Wave8>
struct Sync68Setup {
    Sync68<T> s;

    Sync68Setup(T lane, T, T shape) : s(lane, shape, Wave8) {}
    T raw(T t, T own) const {
        const T ta = syncEdge(absv(signedPhase(t * s.h)), T(0.5f), s.q);
        if constexpr (Wave8) {
            const T tb = syncEdge(absv(signedPhase(t + 0.25f - 2.0f * own)), s.c2, s.q2);
            return (ta * s.g1 + 1.0f) * (0.5f * tb + 0.5f) - (1.0f - 0.5f * s.k);
        } else {
            const T tb = syncEdge(absv(signedPhase(t)), s.c2, s.q2);
            const T p = (ta * s.g1 + 1.0f) * (0.5f * tb + 0.5f);
            return p * (signedPhase(t + 0.5f) * s.g2 - 1.0f) + (1.0f - 0.5f * s.k);
        }
    }
    // SYNC 6: -0.5 g2 (as SYNC 7); SYNC 8: g2
    T scale() const { return Wave8 ? s.g2 : -0.5f * s.g2; }
};
// fw_sync6.rs sync7_core's setup on the lane's increment: (h, c2, q, q3, q2, g1, g2, g3).
template <class T>
struct Sync7Setup {
    T h, c2, q, q3, q2, g1, g2, g3;

    Sync7Setup(T lane, T, T shape) {
        const T a = maxv(2.0f * lane, T(1e-9f));
        h = 2.0f * syncRatio(shape);
        const T ah = a * h;
        const T ah4 = 0.25f * ah;
        c2 = 0.5f - 0.5f * (1.0f - minv(4.0f * a, T(1.0f)));
        q = maxv(0.5f / ah, T(2.0f)), q3 = maxv(0.5f / ah4, T(2.0f)), q2 = maxv(0.5f / a, T(2.0f));
        g1 = fade(ah), g2 = fade(a), g3 = fade(ah4);
    }
    T raw(T t, T) const {
        const T aK = syncEdge(absv(signedPhase(t * h)), T(0.5f), q) * g1 + 1.0f;
        const T bK = syncEdge(absv(signedPhase(t * h * 0.25f + 0.25f)), T(0.5f), q3) * g3 + 1.0f;
        const T tc = syncEdge(absv(signedPhase(t)), c2, q2);
        const T p = aK * bK * (0.25f * tc + 0.25f);
        return p * (signedPhase(t + 0.5f) * g2 - 1.0f) + (1.0f - c2 / (2.0f * (1.0f - c2)));
    }
    T scale() const { return -0.5f * g2; }
};

// SYNC 1 (0x1226DD), "Triangle", before its output high pass: two parabola helpers on the slave
// phase, windowed by 0.5 - 0.5 sine(t), scaled by the saw fade of f h.
template <class T>
T sync1Core(T t, T dt, T iSy, T shape) {
    return setupCore<T, Sync1Setup<T>>(t, dt, iSy, shape);
}
// SYNC 6 (0x1239BE), "Chop Saw 1": the slave edge times the master edge, on a saw-like ramp.
template <class T>
T sync6Core(T t, T dt, T iSy, T shape) {
    return setupCore<T, Sync68Setup<T, false>>(t, dt, iSy, shape);
}
// SYNC 8 (0x123FE9), "Chop Square": the table at 0.75 s5, the ratio doubled, the master edge a
// quarter cycle less two increments later.
template <class T>
T sync8Core(T t, T dt, T iSy, T shape) {
    return setupCore<T, Sync68Setup<T, true>>(t, dt, iSy, shape);
}
// SYNC 7 (0x123C7C), "Chop Saw 2": three stacked edges (the doubled ratio, a quarter of it a
// quarter cycle on, the master), on the SYNC 6 ramp.
template <class T>
T sync7Core(T t, T dt, T iSy, T shape) {
    return setupCore<T, Sync7Setup<T>>(t, dt, iSy, shape);
}

template <class T> using Sync1T = HighPassT<T, SetupStageT<T, Sync1Setup<T>>>;
template <class T> using Sync2T = SyncWordStageT<T, Sync2Setup<T>>;
template <class T, std::uint32_t PulseWord = sync_words::kPulseSquare>
using Sync3T = HighPassT<T, SyncWordStageT<T, Sync3Setup<T, PulseWord>>>;
template <class T> using Sync4T = Sync3T<T, sync_words::kPulse33>;  // Pulse 33
template <class T> using Sync5T = Sync3T<T, sync_words::kPulse10>;  // Pulse 10
template <class T> using Sync6T = SetupStageT<T, Sync68Setup<T, false>>;
template <class T> using Sync7T = SetupStageT<T, Sync7Setup<T>>;
template <class T> using Sync8T = SetupStageT<T, Sync68Setup<T, true>>;

}  // namespace nordvst::synth
