#pragma once
// PURE 6 (white noise) and MISC 0..2: the ANALOG oscillator stages of the firmware strip, Core 2
// routines, written as direct C++.
//
// Ported from nd-matrix-1 crates/nord-core/src/synth/ (rev 88cceab, PolyForm Noncommercial 1.0.0),
// keeping the same operations in the same order on plain floats and u32 words:
//   PURE 6   0x121FD8  fw_stages/laws.rs noise_step, noise_sample (the LCG)
//   MISC 0   0x122030  fw_misc.rs pink_sample, then fw_sine_hp.rs OutputHighPass
//   MISC 1   0x122151  fw_misc.rs lowpass_sample
//   MISC 2   0x122417  fw_misc.rs fm_core, fm_ratio, then the high pass
// with fade, signedPhase and wrap1 of sub_osc.h, sinePoly and the high-pass word of shapes.h,
// syncRatio of sync.h, and the step of fw_stages/mod.rs FwStageState::sample. Written once on the
// sample type T: float, or FV for eight voices at once (lanes.h); the generator's word is a u32 on
// float and an IV on FV (the overloads below run the same integer operations lane by lane). Held
// to nd-matrix-1's output word for word and to its Python-model goldens at its own tolerances
// (tests/synth_engine_test.cpp).
//
// The generator: s <- s * 0x0BB38435 + 0x3619636B (mod 2^32). PURE 6 and MISC 0 read it as the
// memory word s 2^-31 (truncated to 24 significant bits); MISC 0's second draw and MISC 1 read the
// register value s 2^-31 (rounded).
//
// The stream (analog-port ticket 16, VERIFIED by trace in the oracle): one generator for each
// synth core at two absolute words, lane x's DM(0xB2EF9) and lane y's DM(0xB2EFA), never reset at a
// note-on, shared by every layer's voices on the core (VERIFIED: the layer trace, 350 links, 0
// breaks). A voice's core is its slot / 16 (ticket 19's table), each core with its own boot words
// (kNoiseBoot). On a core, every voice playing a noise wave steps both words each call, in voice
// record order (record = slot % 16, INFERRED), 4 steps a call for PURE 6 and MISC 1, 8 for MISC 0,
// whatever its layer, so voices sounding together play consecutive blocks of one stream. Here:
// NoiseStreams, one for the instrument, each voice given its words for a chunk of calls before the
// voices render (NoiseLanesT::set, by jump-ahead, noiseJump) and its jump past the other voices'
// steps after each call (endCall), so a serial and a threaded render give the same words. Other
// routines of the core draw from it too (INFERRED), not ported.
//
// UNISON (ticket 16): one oscillator a lane, each on its own generator word, mixed by common_mix
// (mixLanes on oscillator 1, as MISC 2); level 0 is lane x's word alone. Lane y's generator word
// steps at every level; its pink rows, low pass and high pass run only at levels 1..3 (ASSUMED
// harmless: a level raised during a note starts them from where they were left).
//
// Inputs: (dt, shape) only. PURE 6, MISC 0 and MISC 1 read neither. MISC 2 reads the shape word
// through the SYNC table (its modulator runs at h / 2 times the carrier, h = syncRatio(shape),
// held to half a cycle a stage sample) and iSy = dt. Rate: 2F, 4 samples a call, iSy = dt = f / 2F,
// as nd-matrix-1's golden tests call these cores and as the other stages here do.
//
// Provenance: every stage VERIFIED by its Python model against the oracle, 320 of 320 words
// (nd-matrix-1's), and on the UNISON level words 1152 of 1152 words, both generator words after
// the pass 288 of 288 (ticket 16, tools/ndm1_synth_pure_oracle.py); the LCG words DM(0xE08C8),
// DM(0xE08C9) VERIFIED; PURE 6 bit exact on 16 steps; the pink scale 0.2, low-pass coefficient
// 0.0005 and gain 64 VERIFIED (listing). ASSUMED: the phases, the
// pink rows and counter, the low pass and the high pass start at 0 when a voice starts.

#include "synth/lanes.h"
#include "synth/shapes.h"
#include "synth/sub_osc.h"
#include "synth/sync.h"

#include <immintrin.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>

namespace nordvst::synth {

namespace misc_words {
// laws.rs NOISE_MULT, NOISE_INC.
inline constexpr std::uint32_t kNoiseMult = 0x0BB38435u;
inline constexpr std::uint32_t kNoiseInc = 0x3619636Bu;
// The synth cores, each with its stream, in slot order: slots 16 c .. 16 c + 15 on core c (ticket
// 19's table, VERIFIED: PNO core 2, ORG core 1, ORG core 2).
inline constexpr int kNoiseCores = 3, kSlotsPerCore = 16;
// Each core's generator words after boot, lane x's DM(0xB2EF9) and lane y's DM(0xB2EFA): PNO core
// 2's 5 and 6 (VERIFIED, the first call read), ORG core 1's 1 and 2 (the image's words; that boot
// keeps them ASSUMED, the core does not run in the oracle), ORG core 2's 3 and 4 (VERIFIED; laws.rs
// NOISE_SEED is lane x's).
inline constexpr std::uint32_t kNoiseBoot[kNoiseCores][2] = {{5u, 6u}, {1u, 2u}, {3u, 4u}};
// The core nd-matrix-1's oracle runs and its goldens start from: ORG core 2, a stage's own words
// (NoiseLanesT).
inline constexpr int kOracleCore = 2;
// fw_misc.rs PINK_ROWS, PINK_SCALE, LP_COEF, LP_GAIN, TWO_POW_M31.
inline constexpr int kPinkRows = 10;
inline constexpr float kPinkScale = std::bit_cast<float>(0x3E4CCCCDu);
inline constexpr float kLpCoef = std::bit_cast<float>(0x3A03126Fu);
inline constexpr float kLpGain = 64.0f;
inline constexpr float kTwoPowM31 = 1.0f / 2147483648.0f;
}  // namespace misc_words

// --- The generator, on a u32 and on eight ---------------------------------------------------

// noise_step: one LCG step, 32-bit wrap.
constexpr std::uint32_t noiseStep(std::uint32_t s) { return s * misc_words::kNoiseMult + misc_words::kNoiseInc; }
inline IV noiseStep(IV s) {
    return {_mm256_add_epi32(_mm256_mullo_epi32(s.v, _mm256_set1_epi32(int(misc_words::kNoiseMult))),
                             _mm256_set1_epi32(int(misc_words::kNoiseInc)))};
}

// k steps at once (the LCG's jump-ahead): s <- s mul + add, mul = M^k, add = C (M^(k-1) + .. + 1).
struct NoiseJump {
    std::uint32_t mul = 1, add = 0;   // k = 0
    constexpr std::uint32_t operator()(std::uint32_t s) const { return s * mul + add; }
};
constexpr NoiseJump noiseJump(std::uint64_t k) {
    NoiseJump r;
    std::uint32_t m = misc_words::kNoiseMult, c = misc_words::kNoiseInc;   // 2^j steps
    for (; k != 0; k >>= 1) {
        if (k & 1) r = {r.mul * m, r.add * m + c};
        c = c * (m + 1);
        m = m * m;
    }
    return r;
}
static_assert(noiseJump(2)(7) == noiseStep(noiseStep(7)) && noiseJump(1)(7) == noiseStep(7));

// The instrument's streams (the header), one a core, shared by every synth section. The voices
// live at a render's start (begin) step them for the whole render (ASSUMED: on the hardware a voice
// falling silent leaves the stream at its next call); the streams move past the render's calls at
// the next begin.
class NoiseStreams {
public:
    static constexpr int kSlots = misc_words::kNoiseCores * misc_words::kSlotsPerCore;

    // A voice's words: lane x's and lane y's before its first call, and its jump past the other
    // voices' steps after each call (NoiseLanesT::set).
    struct Words {
        std::uint32_t x, y;
        NoiseJump skip;
    };

    NoiseStreams() { clear(); }

    // The boot words, nothing played (begin then moves them by nothing).
    void clear() {
        std::copy(&misc_words::kNoiseBoot[0][0], &misc_words::kNoiseBoot[0][0] + 2 * misc_words::kNoiseCores, &at_[0][0]);
        calls_ = 0;
    }

    // A render's start: the streams move past the last render's calls, then each slot steps
    // `steps[slot]` words a call (0: none) in this one.
    void begin(const std::array<int, kSlots>& steps) {
        for (int c = 0; c < misc_words::kNoiseCores; ++c) {
            const NoiseJump past = noiseJump(std::uint64_t(total_[c]) * calls_);
            for (auto& w : at_[c]) w = past(w);
            total_[c] = 0;
        }
        for (int s = 0; s < kSlots; ++s) {
            int& total = total_[s / misc_words::kSlotsPerCore];
            before_[s] = total;
            total += steps[s];
        }
        steps_ = steps;
        calls_ = 0;
    }

    // `slot`'s words from call `call` of the render.
    Words of(int slot, int call) const {
        const int c = slot / misc_words::kSlotsPerCore;
        const auto total = std::uint64_t(total_[c]);
        const NoiseJump at = noiseJump(total * std::uint64_t(call) + std::uint64_t(before_[slot]));
        return {at(at_[c][0]), at(at_[c][1]), noiseJump(total - std::uint64_t(steps_[slot]))};
    }

    // A section rendered `calls` calls of this render (the most of the sections' counts).
    void rendered(int calls) { calls_ = std::max(calls_, std::uint64_t(calls)); }

private:
    std::uint32_t at_[misc_words::kNoiseCores][2];   // each core's lane x and y words at the render's start
    std::array<int, kSlots> steps_{}, before_{};     // a slot's steps a call, and its core's before it
    std::array<int, misc_words::kNoiseCores> total_{};
    std::uint64_t calls_ = 0;                        // the render's calls so far
};

// The generator steps a call of ANALOG (category, wave) takes on each lane: 4 for PURE 6 and MISC
// 1, 8 for MISC 0 (VERIFIED, ticket 16's trace), 0 for a wave that draws none.
constexpr int noiseSteps(int cat, int wave) {
    if (cat == 0 && wave == 6) return 4;
    if (cat == 7 && wave == 0) return 8;
    if (cat == 7 && wave == 1) return 4;
    return 0;
}

// s mul + add, lane by lane (each lane its own jump).
inline std::uint32_t noiseJumpBy(std::uint32_t s, std::uint32_t mul, std::uint32_t add) { return s * mul + add; }
inline IV noiseJumpBy(IV s, IV mul, IV add) { return {_mm256_add_epi32(_mm256_mullo_epi32(s.v, mul.v), add.v)}; }

// noise_sample: s 2^-31 as the stage stores it, |s| truncated to its 24 leading significant bits.
inline float noiseSample(std::uint32_t s) {
    const std::int32_t v = std::int32_t(s);
    const std::uint32_t mag = v < 0 ? 0u - s : s;
    const int len = 32 - std::countl_zero(mag);
    const int extra = len > 24 ? len - 24 : 0;
    const std::uint32_t t = (mag >> extra) << extra;
    const float f = float(t) * misc_words::kTwoPowM31;
    return v < 0 ? -f : f;
}
// The same per lane: the top bit of |s| by smearing, the bits below its 24th cleared, the signed
// truncated value converted (exact, at most 24 significant bits; -2^31 is i32::MIN itself).
inline FV noiseSample(IV s) {
    const __m256i mag = _mm256_abs_epi32(s.v);  // |i32::MIN| reads 0x80000000, the u32 magnitude
    __m256i x = mag;
    x = _mm256_or_si256(x, _mm256_srli_epi32(x, 1));
    x = _mm256_or_si256(x, _mm256_srli_epi32(x, 2));
    x = _mm256_or_si256(x, _mm256_srli_epi32(x, 4));
    x = _mm256_or_si256(x, _mm256_srli_epi32(x, 8));
    x = _mm256_or_si256(x, _mm256_srli_epi32(x, 16));
    const __m256i top = _mm256_xor_si256(x, _mm256_srli_epi32(x, 1));
    const __m256i keep = _mm256_max_epu32(_mm256_srli_epi32(top, 23), _mm256_set1_epi32(1));
    const __m256i t = _mm256_andnot_si256(_mm256_sub_epi32(keep, _mm256_set1_epi32(1)), mag);
    const __m256i neg = _mm256_cmpgt_epi32(_mm256_setzero_si256(), s.v);
    const __m256i signedT = _mm256_sub_epi32(_mm256_xor_si256(t, neg), neg);  // -t where s < 0
    return FV(_mm256_mul_ps(_mm256_cvtepi32_ps(signedT), _mm256_set1_ps(misc_words::kTwoPowM31)));
}

// fw_misc.rs exact: the register value s 2^-31, rounded to the nearest float.
inline float noiseExact(std::uint32_t s) { return float(std::int32_t(s)) * misc_words::kTwoPowM31; }
inline FV noiseExact(IV s) {
    return FV(_mm256_mul_ps(_mm256_cvtepi32_ps(s.v), _mm256_set1_ps(misc_words::kTwoPowM31)));
}

// pink_sample's row refresh: counter + 1, then row j takes v where (c & mask_j) == 0, mask_j =
// 0x3FF >> j, and c becomes mask_j.
inline void pinkRefresh(float rows[misc_words::kPinkRows], std::uint32_t& counter, float v) {
    counter += 1;
    std::uint32_t c = counter, mask = 0x3FF;
    for (int j = 0; j < misc_words::kPinkRows; ++j) {
        if ((c & mask) == 0) {
            rows[j] = v;
            c = mask;
        }
        mask >>= 1;
    }
}
inline void pinkRefresh(FV rows[misc_words::kPinkRows], IV& counter, FV v) {
    counter.v = _mm256_add_epi32(counter.v, _mm256_set1_epi32(1));
    __m256i c = counter.v;
    for (int j = 0; j < misc_words::kPinkRows; ++j) {
        const __m256i mask = _mm256_set1_epi32(0x3FF >> j);
        const __m256i hit = _mm256_cmpeq_epi32(_mm256_and_si256(c, mask), _mm256_setzero_si256());
        rows[j] = select(MV{_mm256_castsi256_ps(hit)}, v, rows[j]);
        c = _mm256_blendv_epi8(c, mask, hit);
    }
}

// --- Cores ----------------------------------------------------------------------------------

// fw_misc.rs fm_core's and fm_ratio's setup on an increment iSy (a = 2 iSy) and the shape word,
// built once a call: the fades g1 = fade(a), g2 = fade(a h / 2), and the modulator's increment
// over the carrier's, h / 2, held so that a h / 2 stays at most half a cycle.
template <class T>
struct MiscFmSetup {
    T g1, g2, ratio;

    MiscFmSetup(T iSy, T shape) {
        const T a = 2.0f * iSy;
        const T h = syncRatio(shape);
        g1 = fade(a);
        g2 = fade(a * 0.5f * h);
        ratio = minv(0.5f * h, 0.5f / maxv(2.0f * iSy, T(1e-9f)));
    }
    // fw_misc.rs fm_core: carrier phase t, modulator phase t2, before the output high pass.
    T sample(T t, T t2) const {
        const T s = 0.5f * sinePoly(2.0f * signedPhase(t2)) + 0.5f;
        const T w = s * s * s * g2 + (0.25f - 0.25f * g2);
        return sinePoly(2.0f * signedPhase(t)) * w * (1.5f * g1);
    }
};

// fw_misc.rs fm_ratio and fm_core, as the grids call them.
template <class T>
T miscFmRatio(T iSy, T shape) {
    return MiscFmSetup<T>(iSy, shape).ratio;
}
template <class T>
T miscFmCore(T t, T t2, T iSy, T shape) {
    return MiscFmSetup<T>(iSy, shape).sample(t, t2);
}


// --- Stages ---------------------------------------------------------------------------------

// A voice's generator words (the header's stream): lane x's and lane y's, and the jump past the
// other voices' steps after each of its calls. By default a voice alone after boot on the oracle's
// core: its boot words, no jump.
template <class T>
struct NoiseLanesT {
    using Word = typename PhaseWordOf<T>::type;
    Word x{}, y{}, skipMul{}, skipAdd{};

    NoiseLanesT() {
        constexpr auto& boot = misc_words::kNoiseBoot[misc_words::kOracleCore];
        for (int k = 0; k < kLanesOf<T>; ++k) set(k, boot[0], boot[1], {});
    }
    // `lane`'s next call starts after the words wx, wy, and `skip` follows each call.
    void set(int lane, std::uint32_t wx, std::uint32_t wy, NoiseJump skip) {
        setWord(x, lane, wx);
        setWord(y, lane, wy);
        setWord(skipMul, lane, skip.mul);
        setWord(skipAdd, lane, skip.add);
    }
    Word nextX() { return x = noiseStep(x); }
    Word nextY() { return y = noiseStep(y); }
    void endCall() {
        x = noiseJumpBy(x, skipMul, skipAdd);
        y = noiseJumpBy(y, skipMul, skipAdd);
    }
};

// The mix of the noise stages (common_mix): one oscillator a lane, lane x's sample `ox` alone
// without `uni`, else mixLanes on oscillator 1 times P[16] over level 0's, lane y's into a
// non-null `outY`.
template <class T>
T noiseMix(T ox, T oy, const OscUnisonWords& w, T* outY) {
    if (outY != nullptr) *outY = mixLanes(w.y, oy, ox) * w.p16OverLevel0;
    return mixLanes(w.x, ox, oy) * w.p16OverLevel0;
}

// PURE 6 (0x121FD8), white noise: one step, the stored word, per stage sample and lane.
template <class T>
struct Pure6T {
    NoiseLanesT<T> noise;

    template <class F>
    void forEachState(F) {}

    // `uni` UNISON's words (none: lane x alone), and with them lane y's samples into `outY` unless
    // it is null
    void process(T out[4], T, T, const OscUnisonWords* uni = nullptr, T* outY = nullptr) {
        for (int i = 0; i < 4; ++i) {
            const T ox = noiseSample(noise.nextX());
            const auto wy = noise.nextY();
            out[i] = uni == nullptr ? ox : noiseMix(ox, noiseSample(wy), *uni, outY ? outY + i : nullptr);
        }
        noise.endCall();
    }
};

// MISC 0 (0x122030), pink noise: the ten Voss-McCartney rows plus a second white draw, times
// 0.2, then the output high pass, on each lane.
template <class T>
struct Misc0T {
    using Word = typename PhaseWordOf<T>::type;
    NoiseLanesT<T> noise;
    Word counter{}, counterY{};
    T rows[misc_words::kPinkRows] = {}, rowsY[misc_words::kPinkRows] = {};
    T x1 = 0.0f, y1 = 0.0f, x1y = 0.0f, y1y = 0.0f;   // each lane's high pass

    template <class F>
    void forEachState(F f) {
        for (T& r : rows) f(r);
        for (T& r : rowsY) f(r);
        f(x1);
        f(y1);
        f(x1y);
        f(y1y);
    }
    void startLane(int lane) {
        setWord(counter, lane, 0u);
        setWord(counterY, lane, 0u);
    }

    // `uni` UNISON's words (none: lane x alone), and with them lane y's samples into `outY` unless
    // it is null
    void process(T out[4], T, T, const OscUnisonWords* uni = nullptr, T* outY = nullptr) {
        const auto nextX = [this] { return noise.nextX(); };
        const auto nextY = [this] { return noise.nextY(); };
        for (int i = 0; i < 4; ++i) {
            const T ox = pink(rows, counter, x1, y1, nextX);
            if (uni == nullptr) {
                nextY();
                nextY();
                out[i] = ox;
                continue;
            }
            out[i] = noiseMix(ox, pink(rowsY, counterY, x1y, y1y, nextY), *uni, outY ? outY + i : nullptr);
        }
        noise.endCall();
    }

private:
    // One lane's sample: its rows refreshed from a draw, their sum plus a second draw, x 0.2, its
    // high pass.
    template <class Next>
    static T pink(T (&r)[misc_words::kPinkRows], Word& c, T& hx, T& hy, Next next) {
        pinkRefresh(r, c, noiseSample(next()));
        T acc = 0.0f;
        for (const T& v : r) acc = acc + v;
        return outputHighPass(misc_words::kPinkScale * (acc + noiseExact(next())), hx, hy);
    }
};

// MISC 1 (0x122151), red noise: z += 0.0005 (v - z), out 64 z, on each lane.
template <class T>
struct Misc1T {
    NoiseLanesT<T> noise;
    T z = 0.0f, zy = 0.0f;

    template <class F>
    void forEachState(F f) {
        f(z);
        f(zy);
    }

    // `uni` UNISON's words (none: lane x alone), and with them lane y's samples into `outY` unless
    // it is null
    void process(T out[4], T, T, const OscUnisonWords* uni = nullptr, T* outY = nullptr) {
        for (int i = 0; i < 4; ++i) {
            const T ox = red(z, noise.nextX());
            const auto wy = noise.nextY();
            out[i] = uni == nullptr ? ox : noiseMix(ox, red(zy, wy), *uni, outY ? outY + i : nullptr);
        }
        noise.endCall();
    }

private:
    template <class Word>
    static T red(T& state, Word w) {
        state = state + misc_words::kLpCoef * (noiseExact(w) - state);
        return misc_words::kLpGain * state;
    }
};

// MISC 2 (0x122417), "Bell": a sine at the pitch whose level is a cubed sine at h / 2 times it,
// then the output high pass. The modulator advances by dt fm_ratio after the sample.
template <class T>
struct Misc2T {
    T t = 0.0f;   // carrier phase, cycles
    T t2 = 0.0f;  // modulator phase
    T x1 = 0.0f, y1 = 0.0f;
    // UNISON: lane y's carrier, modulator and high pass, 0 at a voice start (ASSUMED, as lane x)
    T ty = 0.0f, t2y = 0.0f, x1y = 0.0f, y1y = 0.0f;

    template <class F>
    void forEachState(F f) {
        f(t);
        f(t2);
        f(x1);
        f(y1);
        f(ty);
        f(t2y);
        f(x1y);
        f(y1y);
    }
    void startLane(int) {}

    // `uni` UNISON's words (none: one lane), and with them lane y's samples into `outY` unless it
    // is null (ticket 17).
    void process(T out[4], T dt, T shape, const OscUnisonWords* uni = nullptr, T* outY = nullptr) {
        if (uni != nullptr) return processLanes(out, outY, dt, shape, *uni);
        const MiscFmSetup<T> s(dt, shape);
        for (int i = 0; i < 4; ++i) {
            const T y = s.sample(t, t2);
            t2 = wrap1(t2 + dt * s.ratio);
            out[i] = outputHighPass(y, x1, y1);
            t = wrap1(t + dt);
        }
    }

    // synth_stage_misc.py stage_misc2: one oscillator a lane, each at its own ratio (its laws, its
    // modulator, its high pass), mixed by common_mix: mixLanes (osc_unison.h) on oscillator 1 alone,
    // times P[16] over level 0's; lane y's only into a non-null `outY`
    void processLanes(T out[4], T* outY, T dt, T shape, const OscUnisonWords& w) {
        const T dx = dt * w.r1x, dy = dt * w.r1y;
        const MiscFmSetup<T> sx(dx, shape), sy(dy, shape);
        for (int i = 0; i < 4; ++i) {
            const T ox = outputHighPass(sx.sample(t, t2), x1, y1);
            const T oy = outputHighPass(sy.sample(ty, t2y), x1y, y1y);
            out[i] = mixLanes(w.x, ox, oy) * w.p16OverLevel0;
            if (outY != nullptr) outY[i] = mixLanes(w.y, oy, ox) * w.p16OverLevel0;
            t2 = wrap1(t2 + dx * sx.ratio);
            t2y = wrap1(t2y + dy * sy.ratio);
            t = wrap1(t + dx);
            ty = wrap1(ty + dy);
        }
    }
};

}  // namespace nordvst::synth
