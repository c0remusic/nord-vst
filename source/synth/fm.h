#pragma once
// FM-H and FM-I: the firmware FM oscillator of strip types 49..53, Core 2 stages 0x124269 (stage 1)
// and 0x12453F (stage 2), with the ARM generator of their band tables, written as direct C++
// (analog-port ticket 09).
//
// Ported from nd-matrix-1 crates/nord-core/src/synth/fw_fm/ (rev 88cceab, PolyForm Noncommercial
// 1.0.0), keeping the same operations in the same order:
//   stage 1     0x124269  stage1.rs fm_stage1: per pass, A -> B and C -> D, 4 samples each
//   stage 2     0x12453F  stage2.rs fm_stage2: per pass, A -> B -> C
//   shared      mod.rs fix, flt, sine_word (fw_sine_warps.rs sine_poly = shapes.h sinePoly),
//               sext7, curve, phases, mod_words, inc_word, mix, setup; fw_stages/laws.rs fade
//               (sub_osc.h fade)
//   generator   generator.rs fm_table_for, scale, partial_words: the 361 words the ARM strip apply
//               sends to DM(0xE0900 .. 0xE0A68) for (type, a4, a8)
//   voice       voice.rs inputs_for, position_word, pitch_term, FmVoice (select, set_note, render4)
// The per-type static words (inputs_for: ratios, ARM words, weights, gain) are generated from
// nd-matrix-1 into fm_tables.h. Written once on the sample type T: float, or FV for eight voices
// at once (lanes.h); the phase accumulators and the FIX / FLOAT words are u32 on float and IV on
// FV, with their own overloads here. Held to nd-matrix-1's Rust word for word, and to its
// Python-model goldens at its own tolerance (tests/synth_fm_test.cpp).
//
// Each stage computes two lanes x / y per voice (the SHARC's PEx / PEy) and mixes them; the
// voice plays lane 0, the x output, as nd-matrix-1's FmVoice does. render() keeps both lanes
// (the goldens); process() computes lane 0 alone, which every type's weights make word for word
// (xOnlyExact below), at a third of the cost.
//
// Stage interface, as unison.h's: process(out, dt, shape), 4 stage samples at 2F a call,
// dt = f / 2F. The pitch term is p0 = 2 dt (see Rate). `shape` is the stage's x, DM(I2-5): the
// shape word (see Provenance). setNote(lane, midi) sets the lane's position word W (the
// band-curve index, two semitones a curve slot; fractional notes allowed, the caller adds bend
// there). select(bank, category, wave) picks the wave: bank 1 FM-H (waves 0..24), bank 2 FM-I
// (0..60), category 0..4 = strip type 49 + category; it builds the band table (fmTableFor) into
// the stage, allocation-free but not cheap (about 260 pow / exp calls): call it on a wave
// change, not every block. A voice start is startLane(lane): the lane's accumulators to 0
// (nd-matrix-1's FmState::default); there are no float state words, so forEachState visits none.
//
// Rate. VERIFIED, nd-matrix-1 docs/research/synth-super-lp24-clips.md s7: the stage-A pitch word
// f = DM(0xC1F79) is note / F (0x3bc585c6 at MIDI 60, F = 43 402.34 Hz), every stage converts it
// with FIX(f r, DM(0xC1DF8) = 31) into a Q32 increment of f r / 2 cycles a stage sample, so the
// stages run at 2F. The FM stage reads the same word (fm-banks-1-2.md s6: p0 = DM(I2-29) =
// DM(0xC1F79), "same word as the SYNC stages"; I2 = 0xC1F96, the stage-A frame) and converts it
// the same way: a1 = FLOAT(FIX(p0 r, DM(I0-10) = 31), -31), operator increment FIX(e a1, 31),
// so an operator advances e r p0 / 2 cycles a stage sample. At 2F, with p0 = f / F, the carrier
// of e = r = 1 sounds at f. p0 = f / F = 2 dt (dt = f / 2F; doubling is exact), the firmware's
// word, not f / 2F. nd-matrix-1's voice.rs says one call renders four samples at F; at F the
// same words would sound an octave low: that note predates its own 2F finding. The goldens hold
// nd-matrix-1's calls with its own p0 words; the stage runs them at 2F.
//
// Provenance (nd-matrix-1's). VERIFIED: both stages (the listing interpreter equal to sharc-org,
// the Python models equal to it on 1240 of 1240 and 1040 of 1040 words; nd-matrix-1's Rust within
// 1e-3 of the 20 goldens, 6e-7 measured), the generator (30 of 30 variants bit exact in Python,
// nd-matrix-1's Rust within 1 ulp), the five tables (ARM run), partial_words (kOscWave handler,
// 5 categories x 86 waves), the P and ARM words (run), W = (midi - 60) 2^24 and its index
// (listing, run), p0 = f / F (poke sweep). ASSUMED: p0's closed form (the ARM interpolates a
// table, 24 steps an octave, within 1e-4 relative); W's clip at +-0x58000000 as a saturating
// pitch sum; curve words outside the table read 0 (unknown memory: slots below 0 of curve 0;
// W's clip holds the index to -44..44, slots -6..82, so a note reads them only below MIDI
// -16). x: nd-matrix-1 holds it at 0.2, the image's resting value (ASSUMED there). The address says more: DM(I2-5) of the
// stage-A frame I2 = 0xC1F96 is DM(0xC1F91), the shape word s5 that every other stage reads
// there and that the pass rewrites as clip(F5, 0.5) + 0.5 (synth-stage-models-6.md s1, run). So
// x is OSC CTRL's word, k / 127 as the other stages' (oscillator.h); process takes it
// as `shape` (0.2 gives nd-matrix-1's sound). The level is P[16] x the mix (0.25), as
// nd-matrix-1's FmVoice; no hardware FM clip validates level or timbre.

#include "synth/fm_tables.h"
#include "synth/fm_unison_tables.h"
#include "synth/lanes.h"
#include "synth/shapes.h"
#include "synth/sub_osc.h"

#include <immintrin.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>

namespace nordvst::synth {

namespace fm {
inline constexpr int kTableWords = 361;   // DM(0xE0900 .. 0xE0A68)
inline constexpr int kFirstType = 49, kLastType = 53;
// mod.rs CURVE_BASE - TABLE_BASE: the slot of index 0 is 0xE0926 - 0xE0900.
inline constexpr int kSlot0 = 0xE0926 - 0xE0900;
// sext7 reaches -64: slots down to kSlot0 - 64 = -26, which read 0 (mod.rs curve). The table
// keeps that many zero words in front, so every read is an index; the highest read is
// kSlot0 + 63 + 2 x 129 + 1 = 360, inside the table.
inline constexpr int kPad = 64 - kSlot0;
static_assert(kSlot0 + 63 + 2 * 129 + 1 < kTableWords);
inline constexpr int kIncScale = 31;     // DM(I0-10)
inline constexpr float kIncCeil = std::bit_cast<float>(0x3F7FBE77u);  // mod.rs INC_CEIL
inline constexpr float kXDefault = 0.2f;  // voice.rs X_DEFAULT (ASSUMED there)
inline constexpr double kFsy = fx::sharc::kFirmwareRateHz;  // voice.rs F_SY
inline constexpr double kWPerSemitone = 16777216.0;
inline constexpr std::int64_t kWClip = 0x58000000;

// voice.rs inputs_for: the static words of a type, as fm_tables.h holds them.
struct Words {
    float ratio[2][2];  // P[-32], P[-31]; P[-30], P[-29]: the two passes, lane x / y
    float arm[12];      // DM(I1-29 .. I1-18): arm[o + 29] is DM(I1 + o)
    float weights[8];   // P[-16 .. -9]: w0, w1 of each pass
    float gain[2];      // P[16], P[17]
};
constexpr Words wordsFromBits(const std::uint32_t (&b)[26]) {
    Words s{};
    for (int i = 0; i < 4; ++i) s.ratio[i / 2][i % 2] = std::bit_cast<float>(b[i]);
    for (int i = 0; i < 12; ++i) s.arm[i] = std::bit_cast<float>(b[4 + i]);
    for (int i = 0; i < 8; ++i) s.weights[i] = std::bit_cast<float>(b[16 + i]);
    for (int i = 0; i < 2; ++i) s.gain[i] = std::bit_cast<float>(b[24 + i]);
    return s;
}
inline constexpr Words kTypeWords[5] = {
    wordsFromBits(fm_words::kTypeWordBits[0]), wordsFromBits(fm_words::kTypeWordBits[1]),
    wordsFromBits(fm_words::kTypeWordBits[2]), wordsFromBits(fm_words::kTypeWordBits[3]),
    wordsFromBits(fm_words::kTypeWordBits[4])};

// The same at UNISON levels 1..3 (fm_unison_tables.h): [type - 49][level - 1].
template <std::size_t... T>
constexpr auto levelWords(std::index_sequence<T...>) {
    return std::array<std::array<Words, 3>, sizeof...(T)>{
        std::array<Words, 3>{wordsFromBits(fm_words::kLevelWordBits[T][0]), wordsFromBits(fm_words::kLevelWordBits[T][1]),
                             wordsFromBits(fm_words::kLevelWordBits[T][2])}...};
}
inline constexpr auto kLevelWords = levelWords(std::make_index_sequence<5>{});

// A band table (table.rs FmTable) as floats, kPad zero words in front: w[kPad + k] is
// DM(0xE0900 + k).
struct Table {
    float w[kPad + kTableWords] = {};
    static Table fromBits(const std::uint32_t* words) {
        Table t;
        for (int k = 0; k < kTableWords; ++k) t.w[kPad + k] = std::bit_cast<float>(words[k]);
        return t;
    }
    std::uint32_t word(int k) const { return std::bit_cast<std::uint32_t>(w[kPad + k]); }
};

// mod.rs sine_word: the helper 0x12522E on x = word 2^-30.
template <class T, class W>
T sineWord(W w) {
    return sinePoly(flt<-30>(w));
}

inline std::uint32_t shl5(std::uint32_t a) { return a << 5; }
inline IV shl5(IV a) { return {_mm256_slli_epi32(a.v, 5)}; }

// The fraction of W, `FDEP R0 BY 6:25`: (W & 0x1FFFFFF) << 6, as a word.
inline std::uint32_t fracWord(std::uint32_t w) { return (w & 0x01FFFFFFu) << 6; }
inline IV fracWord(IV w) { return {_mm256_slli_epi32(_mm256_and_si256(w.v, _mm256_set1_epi32(0x01FFFFFF)), 6)}; }

// The table index of curve word (row, d) at W's slot kSlot0 + sext7(W) (`FEXT R BY 25:7 (SE)`).
inline int slotIndex(std::uint32_t w) { return kPad + kSlot0 + (std::int32_t(w) >> 25); }
inline __m256i slotIndex(IV w) {
    return _mm256_add_epi32(_mm256_srai_epi32(w.v, 25), _mm256_set1_epi32(kPad + kSlot0));
}
inline float curveAt(const Table& t, int index, int off) { return t.w[index + off]; }
inline FV curveAt(const Table& t, __m256i index, int off) {
    return FV(_mm256_i32gather_ps(t.w + off, index, 4));
}

template <class T>
T lerp(T lo, T hi, T f) {
    return lo + (hi - lo) * f;
}

// mod.rs inc_word: FIX(min(e a, ceiling), 31).
template <class T>
auto incWord(float e, T a) {
    return fix<31>(minv(e * a, T(kIncCeil)));
}

// stage1.rs / stage2.rs depth: clip((r x^2 + c) h, |limit|).
template <class T>
T depth(float r, float c, T x2, T h, T limit) {
    const T l = absv(limit);
    return clampv((r * x2 + c) * h, -l, l);
}

// What a stage reads per voice: the pitch term p0 = DM(I2-29), the position word W = DM(I2-31)
// and the depth source x = DM(I2-5), each lane x / y (a voice gives both lanes the same words).
template <class T>
struct In {
    using W = typename PhaseWordOf<T>::type;
    T p0[2];
    W pos[2];
    T x[2];
};

// mod.rs Setup / setup: the pass increment scales and the curve lerps.
template <class T>
struct Setup {
    T a1[2], a2[2];  // FLOAT(FIX(p0 ratio, 31), -31) of each pass
    T a0;            // lane 0 lerp of curve 0
    T a1Curve;       // lane 1 lerp of curve 1
    T b[2];          // curve 2, lane 0 forward, lane 1 reversed
};

template <class T>
Setup<T> setup(const Words& s, const In<T>& in, const Table& t) {
    static_assert(kIncScale == 31);
    Setup<T> o;
    for (int l = 0; l < 2; ++l) {
        o.a1[l] = flt<-31>(fix<31>(in.p0[l] * s.ratio[0][l]));
        o.a2[l] = flt<-31>(fix<31>(in.p0[l] * s.ratio[1][l]));
    }
    const T f0 = flt<-31>(fracWord(in.pos[0]));
    const T f1 = flt<-31>(fracWord(in.pos[1]));
    const auto slot = slotIndex(in.pos[0]);
    const auto c = [&](int row, int d) { return curveAt(t, slot, 129 * row + d); };
    o.a0 = lerp(c(0, 0), c(0, 1), f0);
    o.a1Curve = lerp(c(1, 0), c(1, 1), f1);
    o.b[0] = lerp(c(2, 0), c(2, 1), f0);
    o.b[1] = lerp(c(2, 1), c(2, 0), f1);
    return o;
}

// mod.rs phases: acc + (k + 1) inc, k = 0..3, wrapping; the accumulator moves to the last.
template <class W>
void phases(W& acc, W inc, W (&ph)[4]) {
    W p = acc;
    for (int k = 0; k < 4; ++k) ph[k] = p = add(p, inc);
    acc = p;
}

// mod.rs mod_words: FIX(s depth, 26) << 5.
template <class T, class W>
void modWords(const T (&s)[4], T d, W (&out)[4]) {
    for (int k = 0; k < 4; ++k) out[k] = shl5(fix<26>(s[k] * d));
}

// mod.rs mix: buf_k = (out_k w0 + buf_k) + swap(out_k w1).
template <class T>
void mix(T (&buf)[4][2], const T (&out)[4][2], const float* w) {
    for (int k = 0; k < 4; ++k) {
        const T top0 = out[k][0] * w[0] + buf[k][0], top1 = out[k][1] * w[1] + buf[k][1];
        const T bot0 = out[k][0] * w[2], bot1 = out[k][1] * w[3];
        buf[k][0] = top0 + bot1;
        buf[k][1] = top1 + bot0;
    }
}

// Lane 0 alone (XOnly), word for word. Lane 0's sum is ((o0 w[0] + 0) + o1 w[3]) in pass 0,
// then (o0' w[4] + b) + o1' w[7] in pass 1, times P[16]; o1, o0', o1' are lane y and pass 1,
// finite (sines times finite gains). With w[0] = 1 and w[3], w[4], w[7] zero, every added term
// is a signed zero: top = o0 w[0] + (+0) is o0, or +0 when o0 is zero, and +0 plus any zero is
// +0. So lane 0 is (o0 + 0) P[16], whatever lane y and pass 1 give, and they are skipped (their
// accumulators then stand still: a stage driven this way gives lane 0 only). Every type's words
// hold the condition.
constexpr bool xOnlyExact(const Words& s) {
    return s.weights[0] == 1.0f && s.weights[3] == 0.0f && s.weights[4] == 0.0f && s.weights[7] == 0.0f;
}
static_assert(xOnlyExact(kTypeWords[0]) && xOnlyExact(kTypeWords[1]) && xOnlyExact(kTypeWords[2]) &&
              xOnlyExact(kTypeWords[3]) && xOnlyExact(kTypeWords[4]));

// Both lanes, pass 0 alone (OnePass), word for word on lane 0, on words with w[4] = w[7] = 0
// (UNISON 1's, every type; w[0], w[3] are not 1 and 0 there, so lane y stays). Lane 0's sum
// after pass 0 is b = (o0 w[0] + 0) + o1 w[3], buf from +0. b is never -0: x + (+0) is -0 for no
// x, and a sum one of whose addends is not -0 is not -0 (round to nearest). Pass 1 adds
// (o0' w[4] + b) + o1' w[7] = (z + b) + z', z and z' signed zeros (o0', o1' finite): b itself
// when b is not zero, and +0 when b is +0 (any zero plus +0 is +0). With b = -0 it would not
// hold (+0 + -0 is +0), which is why the start from +0 matters. Lane y's sum takes pass 1's
// (w[5], w[6] are not zero): OnePass leaves buf[k][1] off, so only lane 0 is read. Pass 1's
// accumulators still advance by their increments (no sines), so a level changed during a note
// finds them where the full stage has them.
constexpr bool onePassExact(const Words& s) { return s.weights[4] == 0.0f && s.weights[7] == 0.0f; }
static_assert(onePassExact(kLevelWords[0][0]) && onePassExact(kLevelWords[1][0]) && onePassExact(kLevelWords[2][0]) &&
              onePassExact(kLevelWords[3][0]) && onePassExact(kLevelWords[4][0]));

// OnePass: pass 1's accumulators of the slots in `slots` (bit i: slot i, whose increment word is
// arm[i]), both lanes, advanced as the pass advances them; the sines are not computed.
template <class T, class W>
void advancePass1(W (&acc)[2][4][2], const Words& s, const Setup<T>& su, unsigned slots) {
    for (int l = 0; l < 2; ++l)
        for (int i = 0; i < 4; ++i)
            if (slots >> i & 1u) {
                W ph[4];
                phases(acc[1][i][l], incWord(s.arm[i], su.a2[l]), ph);
            }
}

// stage1.rs fm_stage1: four samples of both lanes (buf[k][lane]); acc[pass][slot][lane] advance.
// XOnly: lane 0 alone (xOnlyExact). OnePass: both lanes, pass 1's accumulators advanced only
// (onePassExact).
template <bool XOnly, bool OnePass = false, class T, class W>
void stage1(W (&acc)[2][4][2], const Words& s, const In<T>& in, const Table& t, T (&buf)[4][2]) {
    const Setup<T> su = setup(s, in, t);
    const float e0[2] = {s.arm[0], s.arm[1]}, e1[2] = {s.arm[2], s.arm[3]}, w19[2] = {s.arm[10], s.arm[11]};
    T g2[2], g3[2], x2[2];
    for (int l = 0; l < 2; ++l) {
        g2[l] = fade(e0[l] * su.a1[l]);
        g3[l] = fade(e1[l] * su.a1[l]);
        x2[l] = in.x[l] * in.x[l];
    }
    const T f2[2] = {su.a0 * g2[0], su.a0 * g2[1]};
    const T gg[2] = {g3[0] * w19[0], g3[1] * w19[1]};  // G0, G1
    T mA[2], mC[2];
    for (int l = 0; l < 2; ++l) {
        mA[l] = depth(s.arm[7], s.arm[4], x2[l], f2[0], su.a1Curve);
        mC[l] = depth(s.arm[8], s.arm[5], x2[l], f2[1], su.b[0]);
    }
    for (int k = 0; k < 4; ++k) buf[k][0] = buf[k][1] = T(0.0f);
    if constexpr (OnePass) advancePass1(acc, s, su, 0b1111);
    for (int it = 0; it < (XOnly || OnePass ? 1 : 2); ++it) {
        const T* a = it == 0 ? su.a1 : su.a2;
        T out[4][2];
        for (int l = 0; l < (XOnly ? 1 : 2); ++l) {
            W(&c)[4][2] = acc[it];
            W phA[4], phB[4], phC[4], phD[4], pmA[4], pmC[4];
            T sA[4], sC[4];
            phases(c[0][l], incWord(s.arm[0], a[l]), phA);
            for (int k = 0; k < 4; ++k) sA[k] = sineWord<T>(phA[k]);
            modWords(sA, mA[l], pmA);
            phases(c[2][l], incWord(s.arm[2], a[l]), phB);
            phases(c[1][l], incWord(s.arm[1], a[l]), phC);
            for (int k = 0; k < 4; ++k) sC[k] = sineWord<T>(phC[k]);
            modWords(sC, mC[l], pmC);
            phases(c[3][l], incWord(s.arm[3], a[l]), phD);
            for (int k = 0; k < 4; ++k) {
                const T sB = sineWord<T>(add(phB[k], pmA[k]));
                const T sD = sineWord<T>(add(phD[k], pmC[k]));
                out[k][l] = sD * gg[1] + sB * gg[0];
            }
        }
        if constexpr (XOnly) {
            for (int k = 0; k < 4; ++k) buf[k][0] = out[k][0] + 0.0f;  // xOnlyExact
        } else {
            mix(buf, out, s.weights + 4 * it);
        }
    }
    for (int k = 0; k < 4; ++k) {
        buf[k][0] = buf[k][0] * s.gain[0];
        buf[k][1] = buf[k][1] * s.gain[1];
    }
}

// stage2.rs fm_stage2: as stage1, the chain A -> B -> C; slot 1 is not used.
template <bool XOnly, bool OnePass = false, class T, class W>
void stage2(W (&acc)[2][4][2], const Words& s, const In<T>& in, const Table& t, T (&buf)[4][2]) {
    const Setup<T> su = setup(s, in, t);
    T g0[2], g1[2], g2[2], x2[2], mA[2], mC[2], gainC[2];
    for (int l = 0; l < 2; ++l) {
        g0[l] = fade(s.arm[0] * su.a1[l]);
        g1[l] = fade(s.arm[2] * su.a1[l]);
        g2[l] = fade(s.arm[3] * su.a1[l]);
        x2[l] = in.x[l] * in.x[l];
    }
    for (int l = 0; l < 2; ++l) {
        mA[l] = depth(s.arm[7], s.arm[4], x2[l], su.a0 * g0[l], su.a1Curve);
        mC[l] = depth(s.arm[9], s.arm[6], x2[l], su.a0 * g1[l], su.b[l]);
        gainC[l] = s.arm[11] * g2[l];
    }
    for (int k = 0; k < 4; ++k) buf[k][0] = buf[k][1] = T(0.0f);
    if constexpr (OnePass) advancePass1(acc, s, su, 0b1101);
    for (int it = 0; it < (XOnly || OnePass ? 1 : 2); ++it) {
        const T* a = it == 0 ? su.a1 : su.a2;
        T out[4][2];
        for (int l = 0; l < (XOnly ? 1 : 2); ++l) {
            W(&c)[4][2] = acc[it];
            W phA[4], phB[4], phC[4], pmA[4], pmC[4];
            T sA[4], sB[4];
            phases(c[0][l], incWord(s.arm[0], a[l]), phA);
            for (int k = 0; k < 4; ++k) sA[k] = sineWord<T>(phA[k]);
            modWords(sA, mA[l], pmA);
            phases(c[2][l], incWord(s.arm[2], a[l]), phB);
            for (int k = 0; k < 4; ++k) sB[k] = sineWord<T>(add(phB[k], pmA[k]));
            modWords(sB, mC[l], pmC);
            phases(c[3][l], incWord(s.arm[3], a[l]), phC);
            for (int k = 0; k < 4; ++k) out[k][l] = sineWord<T>(add(phC[k], pmC[k])) * gainC[l];
        }
        if constexpr (XOnly) {
            for (int k = 0; k < 4; ++k) buf[k][0] = out[k][0] + 0.0f;  // xOnlyExact
        } else {
            mix(buf, out, s.weights + 4 * it);
        }
    }
    for (int k = 0; k < 4; ++k) {
        buf[k][0] = buf[k][0] * s.gain[0];
        buf[k][1] = buf[k][1] * s.gain[1];
    }
}

// ---- generator.rs: the band tables ----

inline constexpr float kTwoPi = std::bit_cast<float>(0x40C90FDBu);
inline constexpr float kOffset = std::bit_cast<float>(0x3ED3DDF7u);
inline constexpr float kClip = std::bit_cast<float>(0x3E6BEF0Fu);
inline constexpr float kA8 = std::bit_cast<float>(0x34010204u);
inline constexpr float kLn2Over12 = std::bit_cast<float>(0x3D6C9820u);
inline constexpr double kFadeTop = std::bit_cast<double>(0x3FE61E6968000000ull);
inline constexpr double kFadeGain = std::bit_cast<double>(0x40015C5D6A142504ull);
// VERIFIED there (run, firmware table 0xC02F9E88 + 44 t): c18, c1c, c20, c24, c28 per type.
inline constexpr std::uint32_t kGenWords[5][5] = {
    {0x0, 0x41500000, 0x3F800000, 0x3F800000, 0x3F800000},
    {0x3EC7AE14, 0x0, 0x3F800000, 0x3F800000, 0x3F800000},
    {0x3EC7AE14, 0x0, 0x3F800000, 0x40400000, 0x3F800000},
    {0x3D75C28F, 0x0, 0x3F800000, 0x3F800000, 0x3F800000},
    {0x0, 0x3FE48E8A, 0x3F800000, 0x3F800000, 0x3F800000},
};

// generator.rs scale: Sc from strip +0xA4, +0xA8.
inline float scale(std::uint32_t a4, std::uint32_t a8) {
    const std::int32_t s = std::int32_t(a8);
    if (a4 == 0) return (float(s) * kA8) * 127.0f;
    const std::int32_t n = std::int32_t(a8 + 0x8000u) >> 16;  // wrapping_add, then >> on i32
    return float(std::exp(double((float(n) - 12.0f) * kLn2Over12)));
}

// generator.rs fade.
inline float genFade(float t) {
    if (t > kClip) return 1.0f;
    if (t < -kClip) return 0.0f;
    return float(double(t + kClip) * kFadeGain);
}

// generator.rs pos: max(0, v) through double.
inline float genPos(float v) { return float(std::fmax(double(v), 0.0)); }

// generator.rs partial_words: strip (+0xA4, +0xA8) of an FM wave; false for none. Bank 1 (FM-H)
// waves 0..24, bank 2 (FM-I) waves 0..60.
inline bool partialWords(int bank, int wave, std::uint32_t& a4, std::uint32_t& a8) {
    if (bank == 1 && wave == 0) {
        a4 = 0, a8 = 0x8000;
    } else if (bank == 1 && wave >= 1 && wave <= 24) {
        a4 = 0, a8 = std::uint32_t(wave) << 16;
    } else if (bank == 2 && wave >= 0 && wave <= 60) {
        a4 = 1, a8 = std::uint32_t(wave) << 16;
    } else {
        return false;
    }
    return true;
}

// generator.rs fm_table_for: the table of strip type `ty` (49..53) for (a4, a8) into `out`;
// false for another type. Allocation-free; about 260 pow / exp calls, not for every block.
inline bool tableFor(int ty, std::uint32_t a4, std::uint32_t a8, Table& out) {
    if (ty < kFirstType || ty > kLastType) return false;
    constexpr int kN = 129, kSkip = 26;
    const auto& gw = kGenWords[ty - kFirstType];
    const float c18 = std::bit_cast<float>(gw[0]), c1c = std::bit_cast<float>(gw[1]);
    const float c20 = std::bit_cast<float>(gw[2]), c24 = std::bit_cast<float>(gw[3]);
    const float c28 = std::bit_cast<float>(gw[4]);
    const float sc = scale(a4, a8);
    const float c30 = ty >= 50 && ty <= 52 ? 0.75f : 1.5f;
    for (int k = 0; k < kPad; ++k) out.w[k] = 0.0f;
    for (int j = 0; j < kN; ++j) {
        const double e = double(float(-132 + 2 * j) / 12.0f);
        float c0 = float(1.0 + e * -0.2);
        if (c0 < 0.0f) c0 = 0.0f;
        if (ty == 49) c0 = c0 / sc;
        else if (ty == 52) c0 = float(double(c0) / (double(sc) * 0.1 + 0.9));
        const float x = float(std::pow(2.0, e) * pow2(-7));
        const float r = sc * x;
        const float sl = x * c24;
        const float sb = 1.5f - x * c28;
        const float g = genFade(float(kFadeTop - double(r)));
        const float k = r * kTwoPi;
        const float c1 = genPos((c30 - sl) / k - kOffset);
        float den;
        if (ty == 49 || ty == 53) {
            den = x * c20 * kTwoPi;
        } else {
            const float m = float(std::fmin(double(c1), double((c18 + c1c) * c0 * g)));
            den = (m + kOffset) * k + sl;
        }
        const float c2 = genPos(sb / den - kOffset);
        if (j >= kSkip) out.w[kPad + j - kSkip] = c0;
        out.w[kPad + kN - kSkip + j] = c1;
        out.w[kPad + 2 * kN - kSkip + j] = c2;
    }
    return true;
}

// voice.rs position_word: W of `semi` semitones above MIDI 60, semi 2^24 clipped to +-0x58000000.
inline std::uint32_t positionWord(float semi) {
    const double r = std::round(double(semi) * kWPerSemitone);
    const std::int64_t v = std::isnan(r) ? 0 : std::int64_t(std::clamp(r, -9.2e18, 9.2e18));
    return std::uint32_t(std::int32_t(std::clamp<std::int64_t>(v, -kWClip, kWClip)));
}

// voice.rs pitch_term: p0 = f / F of a (fractional) MIDI note, the firmware's word.
inline float pitchTerm(float midi) {
    const double f = 440.0 * std::exp2((double(midi) - 69.0) / 12.0);
    return float(f / kFsy);
}

// FM-H: 5 groups `Harmonic A..E`, items the partials 0.5, 1 .. 24; FM-I: `Inharmonic A..E`, items
// `wave - 12` semitones (nd-matrix-1 docs/research/synth-wave-categories.md s1, VERIFIED there).
inline constexpr int kWaves[2] = {25, 61};
inline constexpr const char* kCategoryNames[2][5] = {
    {"Harmonic A", "Harmonic B", "Harmonic C", "Harmonic D", "Harmonic E"},
    {"Inharmonic A", "Inharmonic B", "Inharmonic C", "Inharmonic D", "Inharmonic E"}};
// The display's item value: FM-H wave w the partial (0.5 for w = 0, else w), FM-I wave w the
// semitones w - 12.
inline constexpr int kCategories = 5;   // per bank: types 49..53
// The display's name of wave `wave` of `bank`: FM-H the partial (0.5 for wave 0), FM-I the
// semitones wave - 12.
inline std::string waveName(int bank, int wave) {
    if (bank == 1) return wave == 0 ? std::string("partial 0.5") : "partial " + std::to_string(wave);
    const int st = wave - 12;
    return (st > 0 ? "+" : "") + std::to_string(st) + " st";
}
}  // namespace fm

// One FM oscillator: the stage of the selected type on its band table, one voice per lane.
template <class T>
struct FmStageT {
    using W = typename PhaseWordOf<T>::type;
    int type = 49;
    const fm::Words* words = &fm::kTypeWords[0];
    const fm::Words* levelWords = nullptr;   // UNISON's level row (select), none at level 0
    fm::Table table;
    W acc[2][4][2] = {};  // phase accumulators [pass][slot][lane x / y]
    W pos = {};           // W of each voice (setNote)

    int selected[3] = {};   // bank, category, wave of `table`

    FmStageT() { select(1, 0, 1); }

    // FmVoice::select: bank 1 (FM-H) or 2 (FM-I), category 0..4, the bank's wave; builds the
    // table (not real time). False, and nothing changes, for a wave that is not in the bank.
    // `unison`: UNISON's level 0..3, its words the type's level row (fm_unison_tables.h).
    bool select(int bank, int category, int wave, int unison = 0) {
        if (selected[0] == bank && selected[1] == category && selected[2] == wave) {
            levelWords = unison > 0 ? &fm::kLevelWords[std::size_t(category)][std::size_t(unison - 1)] : nullptr;
            return true;
        }
        std::uint32_t a4 = 0, a8 = 0;
        if (category < 0 || category > 4 || !fm::partialWords(bank, wave, a4, a8)) return false;
        selected[0] = bank;
        selected[1] = category;
        selected[2] = wave;
        type = fm::kFirstType + category;
        words = &fm::kTypeWords[category];
        levelWords = unison > 0 ? &fm::kLevelWords[std::size_t(category)][std::size_t(unison - 1)] : nullptr;
        fm::tableFor(type, a4, a8, table);
        return true;
    }

    // FmVoice::set_note's W: the voice on `lane` plays MIDI `midi` (fractional allowed).
    void setNote(int lane, float midi) { setWord(pos, lane, fm::positionWord(midi - 60.0f)); }

    template <class F>
    void forEachState(F) {}  // no float state words: the accumulators are integer

    // FmState::default on one lane.
    void startLane(int lane) {
        for (auto& pass : acc)
            for (auto& slot : pass)
                for (W& w : slot) setWord(w, lane, 0u);
    }

    // FmVoice::render4: four samples of the stage inputs `in`, both lanes (XOnly false) or lane 0
    // alone (fm::xOnlyExact; lane y and pass 1 then stand still, so keep to one form per stage);
    // OnePass: lane 0 right, pass 1 not mixed (fm::onePassExact; its accumulators still move).
    template <bool XOnly = false, bool OnePass = false>
    void render(T (&buf)[4][2], const fm::In<T>& in, const fm::Words& w) {
        if (type == 49 || type == 53)
            fm::stage1<XOnly, OnePass>(acc, w, in, table, buf);
        else
            fm::stage2<XOnly, OnePass>(acc, w, in, table, buf);
    }

    // Four stage samples at 2F, lane 0 (the x output): p0 = 2 dt, x = shape, W from setNote. At
    // UNISON 1..3 the type's level words (select) on both lanes and passes, as the firmware runs
    // them: lane 0 alone is exact on level 0's words only. Lane y and pass 1 stand still while
    // level 0 plays lane 0 alone, so a level raised during a note resumes them from where they
    // stood (ASSUMED harmless: the firmware runs them always). UNISON 1's words add pass 1 to
    // lane 0 as signed zeros: there pass 0 alone is mixed (fm::onePassExact). With `outY` at
    // UNISON 1..3, lane 1 (the y output) into it (ticket 17): both passes, as lane 1 takes pass 1
    // at every level.
    void process(T out[4], T dt, T shape, T* outY = nullptr) {
        const T p0 = 2.0f * dt;
        const fm::In<T> in{{p0, p0}, {pos, pos}, {shape, shape}};
        T buf[4][2];
        if (levelWords != nullptr && outY == nullptr && fm::onePassExact(*levelWords))
            render<false, true>(buf, in, *levelWords);
        else if (levelWords != nullptr)
            render<false>(buf, in, *levelWords);
        else
            render<true>(buf, in, *words);
        for (int k = 0; k < 4; ++k) out[k] = buf[k][0];
        if (outY != nullptr && levelWords != nullptr)
            for (int k = 0; k < 4; ++k) outY[k] = buf[k][1];
    }
};

}  // namespace nordvst::synth
