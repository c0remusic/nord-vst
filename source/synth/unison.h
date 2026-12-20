#pragma once
// SUPER 0, SUPER 1, SUPER 2..4 and MULTI 0..5: the ANALOG unison stages of the firmware strip,
// Core 2 routines, on the P words the ARM writes, written as direct C++ (analog-port ticket 07).
//
// Ported from nd-matrix-1 crates/nord-core/src/synth/ (rev 88cceab, PolyForm Noncommercial 1.0.0),
// the verified-words mode (`--synth-p verified`, FwStageState::sample_words), keeping the same
// operations in the same order:
//   SUPER 0      0x121D6D  fw_stages/words.rs unison_mix, 8 voices a lane, laws.rs saw_diff
//   SUPER 1      0x121E9D  the same loop, 7 voices (LCNTR = 7), fw_super1.rs fold_diff
//   SUPER 2..4   0x124985  fw_super2.rs super24_sample_words, band_index, voice_value, fir_lane,
//                          smooth: 4 voices a lane on a band-limited table, 8-tap polyphase FIR,
//                          held two samples (a a b b), three biquads
//   MULTI 0..5   0x121C54  fw_stages/words.rs multi_mix, 3 octave saws, a fade per voice
// with laws.rs spread_u, p_stage_words.rs spread_word and StageWords, and the staggered start
// (FwStageState::staggered, START_PHASES). fade, signedPhase, sawDiff and wrap1 are sub_osc.h's.
// The words (StageWords per category and wave) and SUPER 2..4's tables are generated from
// nd-matrix-1 into unison_tables.h. Written once on the sample type T: float, or FV for eight
// voices at once (lanes.h); SUPER 2..4's integer phase and FIR have their own FV overloads (IV,
// the FIR lane by lane). Held to nd-matrix-1's output word for word, and to its Python-model
// goldens at its own tolerances (tests/synth_unison_test.cpp).
//
// Stage interface, as shapes.h and sync.h: process(out, dt, shape), 4 stage samples at 2F, iSy =
// dt = f / 2F; shape is OSC CTRL, which the spread word clamps to 0..1. Each stage reads the
// StageWords it was built on (`words`, the caller may repoint it on a wave change within the
// stage). forEachState visits every float state word. A voice start is startLane(lane): every
// state word of that lane, the unison phases at the staggered start, the rest 0 (SUPER 2..4's
// integer phases are not float words, so forEachState does not reach them; call startLane after
// the zeroing). A stage is built at the staggered start on every lane.
//
// Provenance (nd-matrix-1's). VERIFIED: the StageWords (the ARM writer, run;
// docs/research/synth-p-writer.md), the stages with them (Python models 320 of 320 oracle words
// each, fed the words: tests_fw_stage_golden11.rs), the spread laws (SUPER 0.35, SUPER 2..4 0.75,
// t = s5 + 0.06), LCNTR 7 and 4, the FIR's 512 phases, the spread word
// s5 = knob / 127 (the ARM's written word to the stage's: tools/ndm1_synth_shape_word_oracle.py).
// ASSUMED: the staggered start phases (free-running firmware phase words, not
// reset at key-on; the values are a pseudo-random set, words.rs START_PHASES); SUPER 2..4's int16
// samples sign-extended (the oracle loads them zero-extended). The stage level is P[16] x the
// mix, before the voice chain (nd-matrix-1's engine multiplies by GAIN_PER_P16 = 1.6,
// EMPIRICAL, not taken here).
// SUPER 2, 3 and 4 carry identical words; nd-matrix-1 plays all three on the boot table. What tells
// them apart is the WAVE-registry table the ARM sends with each (analog-port ticket 15, code-only
// run): Super24T takes its table as a parameter, and the oscillator gives it tables 8, 24, 25
// (waves.h waveTable; the DSP slot holding it is ASSUMED, as for WAVE). Lane y's SUPER 2..4 voices read
// lane x's band row, as nd-matrix-1 does without comment.
//
// Two of nd-matrix-1's state words are not state here: SUPER 2..4's `second` and `held`. A call
// is 4 samples and the hold is 2, so every call starts on a fresh held value; the same words.

#include "synth/lanes.h"
#include "synth/sub_osc.h"
#include "synth/unison_lane_y_tables.h"
#include "synth/unison_tables.h"
#include "synth/unison_variant_tables.h"

#include <immintrin.h>

#include <algorithm>
#include <array>
#include <bit>
#include <climits>
#include <cmath>
#include <cstdint>
#include <utility>

namespace nordvst::synth {

// p_stage_words.rs StageWords: the P words one unison stage reads, both lanes; lane y's output
// weights (ticket 17) at levels 1..3 only (level 0's right channel is a copy, analog_section.h).
struct StageWords {
    float gain;            // P[16] (= P[17], lane y's: laneYGainsEqual)
    float ratios[2][8];    // ratios[lane][j] = P[-32 + 2 j + lane]
    float own[8];          // P[-16 + 4 j]: voice j of the own lane at the lane x output
    float cross[8];        // P[-13 + 4 j]: voice j of the other lane
    float octaves[3];      // MULTI: DM(0xC1596 .. 0xC1598)
    float ownY[8];         // P[-15 + 4 j]: voice j of lane y at the lane y output (0 at level 0)
    float crossY[8];       // P[-14 + 4 j]: voice j of lane x there
};

namespace unison_words {
// `y`: lane y's words (unison_lane_y_tables.h), none at level 0.
constexpr StageWords fromBits(const std::uint32_t (&b)[36], const std::uint32_t* y = nullptr) {
    StageWords s{};
    s.gain = std::bit_cast<float>(b[0]);
    for (int j = 0; j < 8; ++j) {
        s.ratios[0][j] = std::bit_cast<float>(b[1 + j]);
        s.ratios[1][j] = std::bit_cast<float>(b[9 + j]);
        s.own[j] = std::bit_cast<float>(b[17 + j]);
        s.cross[j] = std::bit_cast<float>(b[25 + j]);
        if (y != nullptr) {
            s.ownY[j] = std::bit_cast<float>(y[j]);
            s.crossY[j] = std::bit_cast<float>(y[8 + j]);
        }
    }
    for (int v = 0; v < 3; ++v) s.octaves[v] = std::bit_cast<float>(b[33 + v]);
    return s;
}

// Lane y's gain P[17] is lane x's P[16] at every level and stage, so `gain` serves both lanes.
consteval bool laneYGainsEqual() {
    for (int l = 0; l < 3; ++l)
        for (int i = 0; i < kStageWaveCount; ++i)
            if (kLaneYBits[l][i][16] != kVariantWordBits[l][i][0]) return false;
    return true;
}
static_assert(laneYGainsEqual());
// The lane y generator retypes the stage order; a reorder of kStageWaves must not pair its rows
// with the wrong stage.
consteval bool laneYStagesMatch() {
    for (int i = 0; i < kStageWaveCount; ++i)
        if (kLaneYStageWaves[i][0] != kStageWaves[i][0] || kLaneYStageWaves[i][1] != kStageWaves[i][1])
            return false;
    return true;
}
static_assert(laneYStagesMatch());
// In kStageWaves order: SUPER 0..4 (category 6), MULTI 0..5 (category 5).
inline constexpr StageWords kStageWords[kStageWaveCount] = {
    fromBits(kStageWordBits[0]), fromBits(kStageWordBits[1]), fromBits(kStageWordBits[2]),
    fromBits(kStageWordBits[3]), fromBits(kStageWordBits[4]), fromBits(kStageWordBits[5]),
    fromBits(kStageWordBits[6]), fromBits(kStageWordBits[7]), fromBits(kStageWordBits[8]),
    fromBits(kStageWordBits[9]), fromBits(kStageWordBits[10]),
};
static_assert(kStageWaveCount == 11);

// UNISON's levels 1..3 (analog-port ticket 12): the same stages on the words the ARM writes for the
// variants (a, b) = (level, level) (ASSUMED mapping; unison_variant_tables.h). Level 0 is kStageWords.
template <std::size_t... I>
constexpr auto variantWords(int level, std::index_sequence<I...>) {
    return std::array<StageWords, kStageWaveCount>{fromBits(kVariantWordBits[level][I], kLaneYBits[level][I])...};
}
inline constexpr std::array<StageWords, kStageWaveCount> kLevelWords[3] = {
    variantWords(0, std::make_index_sequence<kStageWaveCount>{}),
    variantWords(1, std::make_index_sequence<kStageWaveCount>{}),
    variantWords(2, std::make_index_sequence<kStageWaveCount>{})};

// words.rs START_PHASES: lane x voices 0..8, lane y 8..16 (ASSUMED, see above).
inline constexpr float kStartPhases[16] = {0.59f, 0.29f, 0.30f, 0.10f, 0.75f, 0.01f, 0.78f, 0.75f,
                                           0.01f, 0.88f, 0.10f, 0.15f, 0.71f, 0.65f, 0.51f, 0.74f};
// laws.rs: the SUPER / MULTI spread law u = 0.35 (t + 2 t^4), t = s5 + 0.06.
inline constexpr float kSpreadOffset = 0.06f;
inline constexpr float kSpreadScale = 0.35f;
// fw_super2.rs: SUPER 2..4's spread scale and band clip; fw_super1.rs, fw_super2.rs voices.
inline constexpr float kSuper24SpreadScale = 0.75f;
// BAND_CLIP is the Rust literal 0.999_889_85, the word 0x3F7FF8C8; the image word its comment
// cites, 0x3F7FF972, is 0.99990. The two differ only above a pitch of 21.7 kHz. Kept as played.
inline constexpr float kBandClip = 0.99988985f;
static_assert(std::bit_cast<std::uint32_t>(kBandClip) == 0x3F7FF8C8u);
inline constexpr int kSuper0Voices = 8;   // p_stage_words.rs WORD_VOICES
inline constexpr int kSuper1Voices = 7;   // fw_super1.rs SUPER1_VOICES
inline constexpr int kSuper24Voices = 4;  // fw_super2.rs SUPER24_VOICES
inline constexpr int kMultiVoices = 3;
inline constexpr int kBands = 3072 / 4;   // rows of kSuper24Rows

// The highest int16 a voice reads, halfword offset + count - 1 + 6, is inside the table, and so
// is the one past it that the lane read loads (offset + count - 1 + 7): no read needs
// fw_super2.rs's `unwrap_or(0)` past the end.
consteval bool super24ReadsInside() {
    for (int b = 0; b < kBands; ++b)
        if (kSuper24Rows[4 * b] + kSuper24Rows[4 * b + 1] - 1 + 7 >= 2 * 985) return false;
    return true;
}
static_assert(super24ReadsInside());

// A band-limited table as fw_super2.rs Super24Tables holds it, for SUPER 2..4 and the WAVE bank
// (wave_bank.h): `bands` rows of (offset, count, spare, spare), and `words` words of int16 pairs.
// The FIR and the biquads are the boot slot's for every table (fw_wave_tables.rs build). Every
// band's reads, up to halfword offset + count - 1 + 7 (firSumLane loads 8 halfwords), are inside
// `words`: super24ReadsInside for the boot table, the loader's check for the others.
struct BandTable {
    const std::uint32_t* rows;
    int bands;
    const std::uint32_t* wave;
    int words;
};
inline constexpr BandTable kBootTable{kSuper24Rows, kBands, kSuper24Wave, 985};

// PM 0x95000: the three biquads' b0 b1 b2 a1 a2 as floats.
inline constexpr float kSuper24Biquad[5] = {
    std::bit_cast<float>(kSuper24Lattice[0]), std::bit_cast<float>(kSuper24Lattice[1]),
    std::bit_cast<float>(kSuper24Lattice[2]), std::bit_cast<float>(kSuper24Lattice[3]),
    std::bit_cast<float>(kSuper24Lattice[4])};

// MULTI's words follow SUPER's in kStageWaves: MULTI w is kStageWords[kMultiFirst + w].
inline constexpr int kMultiFirst = 5;
consteval bool multiWordsInOrder() {
    for (int w = 0; w < 6; ++w)
        if (kStageWaves[kMultiFirst + w][0] != 5 || kStageWaves[kMultiFirst + w][1] != w) return false;
    return true;
}
static_assert(multiWordsInOrder());
}  // namespace unison_words

// StageWords::for_wave: the words of ANALOG (category, wave), nullptr for a wave without them.
inline const StageWords* stageWords(int firmwareCat, int wave) {
    for (int i = 0; i < unison_words::kStageWaveCount; ++i)
        if (unison_words::kStageWaves[i][0] == firmwareCat && unison_words::kStageWaves[i][1] == wave)
            return &unison_words::kStageWords[i];
    return nullptr;
}

// The words of kStageWaves[i] at UNISON `level` 0..3 (0 off, the a = b = 0 words).
inline const StageWords& unisonWords(int level, int i) {
    return level <= 0 ? unison_words::kStageWords[i] : unison_words::kLevelWords[level - 1][std::size_t(i)];
}

// p_stage_words.rs spread_word: the knob 0..1 is s5.
template <class T>
T spreadWord(T ctrl) {
    return clampv(ctrl, T(0.0f), T(1.0f));
}

// laws.rs spread_u: the detune amount u of the spread word, scale (t + 2 t^4), t = s5 + 0.06;
// SUPER 2..4 take the same law at their own scale (fw_super2.rs).
template <class T>
T spreadU(T s5, float scale = unison_words::kSpreadScale) {
    const T t = s5 + unison_words::kSpreadOffset;
    const T q = t * t;
    return scale * (t + 2.0f * q * q);
}

// fw_super1.rs fold_diff: the inline band-limited square of SUPER 1, sg - copysign(w^2, sg).
template <class T>
T foldDiff(T p, T dt) {
    const T d = absv(signedPhase(p)) - 0.5f;
    const T w = 1.0f - minv(absv(d) * 0.25f / maxv(dt, T(1e-6f)), T(1.0f));
    const T sg = select(d >= 0.0f, T(1.0f), T(-1.0f));
    return sg - copysignv(w * w, sg);
}

// FwStageState::staggered on one lane: the voice phases of both lanes at START_PHASES.
template <class T, int N>
void startPhases(T (&x)[N], T (&y)[N], int lane) {
    for (int j = 0; j < N; ++j) {
        setWord(x[j], lane, unison_words::kStartPhases[j]);
        setWord(y[j], lane, unison_words::kStartPhases[8 + j]);
    }
}

// SUPER 0 and SUPER 1 (words.rs sample_words, FwStage::Super / Super1): P[16] g times the mix.
template <class T, T (*Osc)(T, T), int Voices>
struct UnisonStageT {
    const StageWords* words;
    T x[8], y[8];  // voice phases, cycles: lane x, lane y

    explicit UnisonStageT(const StageWords& w) : words(&w) {
        for (int lane = 0; lane < kLanesOf<T>; ++lane) startLane(lane);
    }

    template <class F>
    void forEachState(F f) {
        for (int j = 0; j < 8; ++j) {
            f(x[j]);
            f(y[j]);
        }
    }

    void startLane(int lane) { startPhases(x, y, lane); }

    // words.rs unison_mix, both lanes of the first `Voices` voices (own weights lane x, cross
    // lane y), times P[16] g. The increments are the call's: unison_mix forms them each sample
    // from the same words, so they are the same words. With `outY`, lane y's output too (ticket
    // 17): ownY on its voices, crossY on lane x's, summed in lane x's order (the firmware adds own
    // and other per voice: synth_stage_unison.mix_voice; the test's bound covers the rounding).
    void process(T out[4], T dt, T ctrl, T* outY = nullptr) {
        const StageWords& w = *words;
        const T u = spreadU(spreadWord(ctrl));
        const T gain = w.gain * fade(2.0f * dt);
        T dx[Voices], dy[Voices];
        for (int j = 0; j < Voices; ++j) {
            dx[j] = dt * (w.ratios[0][j] * u + 1.0f - u);
            dy[j] = dt * (w.ratios[1][j] * u + 1.0f - u);
        }
        for (int i = 0; i < 4; ++i) {
            T sum = 0.0f, sumY = 0.0f;
            for (int j = 0; j < Voices; ++j) {
                const T ox = Osc(x[j], dx[j]);
                sum = sum + w.own[j] * ox;
                x[j] = wrap1(x[j] + dx[j]);
                if (outY != nullptr) {
                    const T oy = Osc(y[j], dy[j]);
                    if (w.cross[j] != 0.0f) sum = sum + w.cross[j] * oy;
                    sumY = sumY + w.ownY[j] * oy;
                    if (w.crossY[j] != 0.0f) sumY = sumY + w.crossY[j] * ox;
                } else if (w.cross[j] != 0.0f) {
                    sum = sum + w.cross[j] * Osc(y[j], dy[j]);
                }
                y[j] = wrap1(y[j] + dy[j]);
            }
            out[i] = gain * sum;
            if (outY != nullptr) outY[i] = gain * sumY;
        }
    }
};

template <class T> using Super0T = UnisonStageT<T, sawDiff<T>, unison_words::kSuper0Voices>;
template <class T> using Super1T = UnisonStageT<T, foldDiff<T>, unison_words::kSuper1Voices>;

// MULTI (words.rs multi_mix): three voices, increment (r_v s5 + 1 - s5) oct_v r_0 f (voice 0
// without the first factor), each with its own fade.
template <class T>
struct MultiT {
    const StageWords* words;
    T x[3], y[3];

    explicit MultiT(const StageWords& w) : words(&w) {
        for (int lane = 0; lane < kLanesOf<T>; ++lane) startLane(lane);
    }

    template <class F>
    void forEachState(F f) {
        for (int v = 0; v < 3; ++v) {
            f(x[v]);
            f(y[v]);
        }
    }

    void startLane(int lane) { startPhases(x, y, lane); }

    // words.rs multi_mix times P[16]. Each voice's increments and fade are the call's (multi_mix
    // forms them each sample from the same words); g own and g cross are its products, in order.
    // With `outY`, lane y's output too (ticket 17): both its weights take lane y's own fade
    // (synth_stage_unison.stage_multi), summed in lane x's order.
    void process(T out[4], T dt, T ctrl, T* outY = nullptr) {
        constexpr int kV = unison_words::kMultiVoices;
        const StageWords& w = *words;
        const T s5 = spreadWord(ctrl);
        T dx[kV], dy[kV], gOwn[kV], gCross[kV], gOwnY[kV], gCrossY[kV];
        for (int v = 0; v < kV; ++v) {
            const auto mult = [&](int lane) {
                const T d = v == 0 ? T(1.0f) : w.ratios[lane][v] * s5 + 1.0f - s5;
                return w.octaves[v] * d * w.ratios[lane][0];
            };
            const T mx = mult(0), my = mult(1);
            dx[v] = dt * mx;
            dy[v] = dt * my;
            const T g = fade(2.0f * dt * mx);
            gOwn[v] = g * w.own[v];
            gCross[v] = g * w.cross[v];
            if (outY != nullptr) {
                const T gy = fade(2.0f * dt * my);
                gOwnY[v] = gy * w.ownY[v];
                gCrossY[v] = gy * w.crossY[v];
            }
        }
        for (int i = 0; i < 4; ++i) {
            T sum = 0.0f, sumY = 0.0f;
            for (int v = 0; v < kV; ++v) {
                const T ox = sawDiff(x[v], dx[v]);
                sum = sum + gOwn[v] * ox;
                x[v] = wrap1(x[v] + dx[v]);
                if (outY != nullptr) {
                    const T oy = sawDiff(y[v], dy[v]);
                    if (w.cross[v] != 0.0f) sum = sum + gCross[v] * oy;
                    sumY = sumY + gOwnY[v] * oy;
                    if (w.crossY[v] != 0.0f) sumY = sumY + gCrossY[v] * ox;
                } else if (w.cross[v] != 0.0f) {
                    sum = sum + gCross[v] * sawDiff(y[v], dy[v]);
                }
                y[v] = wrap1(y[v] + dy[v]);
            }
            out[i] = w.gain * sum;
            if (outY != nullptr) outY[i] = w.gain * sumY;
        }
    }
};

// ---- SUPER 2..4 (fw_super2.rs) ----


// fw_super2.rs band_index: the octave band of the pitch word f.
inline int bandIndex(float f) {
    const float u = std::fmin(2.0f * std::fmin(f, 0.5f), unison_words::kBandClip);
    const double r = std::nearbyint(double(u) * 2147483648.0);  // round_ties_even
    const std::int64_t s = std::isnan(r) ? 0 : std::int64_t(r);   // Rust's `as i64`: NaN is 0
    const std::uint32_t a = std::uint32_t(s < 0 ? -s : s);
    if (a == 0) return 0;
    const int e = -(31 - (32 - int(std::countl_zero(a))));  // EXP: minus the redundant sign bits
    const std::uint32_t norm = a << unsigned(-e);
    const int top3 = int((norm - 0x40000000u) >> 27);
    const int b = -(8 * std::max(e, -15) + top3);
    return b < 0 ? 0 : b;
}

// fw_super2.rs fir_lane: the lane sum MRF_x + MRF_y of the FIR, four taps at the sample offsets
// 0 1 4 5 (lane y one sample later), 2 d c >> 32 each; `sign` sign-extends the int16 samples.
inline std::int32_t firLane(const std::uint32_t (&words)[6], int rel, int c0, bool sign) {
    constexpr int kTaps[4] = {0, 1, 4, 5};
    const auto sample = [&](int at) -> std::int64_t {
        if (at / 2 >= 6) return 0;
        const std::uint16_t h = std::uint16_t(words[at / 2] >> (16 * (at % 2)));
        return sign ? std::int64_t(std::int16_t(h)) : std::int64_t(h);
    };
    std::uint32_t total = 0;
    for (int lane = 0; lane < 2; ++lane) {
        std::int64_t acc = 0;
        for (int k = 0; k < 4; ++k) {
            const std::int64_t c = std::int32_t(unison_words::kSuper24Fir[c0 + 2 * k + lane]);
            acc += 2 * sample(rel + kTaps[k] + lane) * c;
        }
        const std::int64_t hi = std::clamp<std::int64_t>(acc >> 32, INT32_MIN, INT32_MAX);
        total += std::uint32_t(std::int32_t(hi));  // wrapping_add
    }
    return std::int32_t(total);
}

// fw_super2.rs voice_value: the interpolated table value of one voice at `phase`.
inline float voiceValue(const unison_words::BandTable& t, std::uint32_t phase, std::uint32_t offset,
                        std::uint32_t count) {
    const std::uint64_t prod = std::uint64_t(phase) * count;
    const std::uint32_t idx = std::uint32_t(prod >> 32) + offset;
    const int firPhase = int(std::uint32_t(prod) >> 23) % 512;
    const std::uint32_t first = idx / 2;
    std::uint32_t words[6];
    for (int n = 0; n < 6; ++n) words[n] = first + n < std::uint32_t(t.words) ? t.wave[first + n] : 0u;
    return float(firLane(words, int(idx % 2), 8 * firPhase, true)) * (1.0f / 16384.0f);
}

// The FIR sum of voice_value for one lane of FV: the eight taps in one register. Coefficient
// 2 k + l (tap k of FIR lane l) meets the sample at halfword idx + 0, 1, 4, 5 (k) + l, so the
// eight halfwords idx .. idx + 7 are shuffled to (0 1 1 2 4 5 5 6), sign-extended and doubled;
// the even products are lane l = 0, the odd ones l = 1. acc >> 32 is the high dword of acc, and
// fw_super2.rs's clamp of it to i32 never binds: |2 d c| < 2^48, four taps < 2^50. Every read is
// inside the tables (BandTable, and c0 + 7 < 4096).
inline std::int32_t firSumLane(const std::uint32_t* wave, std::uint32_t idx, std::uint32_t c0) {
    using namespace unison_words;
    const __m256i c = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(kSuper24Fir + c0));
    const __m128i h = _mm_loadu_si128(reinterpret_cast<const __m128i*>(
        reinterpret_cast<const std::int16_t*>(wave) + idx));
    const __m128i taps = _mm_shuffle_epi8(h, _mm_setr_epi8(0, 1, 2, 3, 2, 3, 4, 5, 8, 9, 10, 11, 10, 11, 12, 13));
    const __m256i d = _mm256_cvtepi16_epi32(taps);
    const __m256i d2 = _mm256_add_epi32(d, d);  // 2 d, |2 d| <= 2^16
    const __m256i even = _mm256_mul_epi32(d2, c);
    const __m256i odd = _mm256_mul_epi32(_mm256_srli_epi64(d2, 32), _mm256_srli_epi64(c, 32));
    const __m256i pairs = _mm256_add_epi64(_mm256_unpacklo_epi64(even, odd), _mm256_unpackhi_epi64(even, odd));
    const __m128i acc = _mm_add_epi64(_mm256_castsi256_si128(pairs), _mm256_extracti128_si256(pairs, 1));
    // dwords (lo, hi) of acc lane 0, (lo, hi) of lane 1: the sum of the two high dwords
    return _mm_cvtsi128_si32(_mm_add_epi32(_mm_shuffle_epi32(acc, 1), _mm_shuffle_epi32(acc, 3)));
}

// voice_value per lane: the phase product and the FIR of each lane, then the scale on FV.
inline FV voiceValue(const unison_words::BandTable& t, IV phase, IV offset, IV count) {
    alignas(32) std::uint32_t p[8], o[8], n[8];
    alignas(32) std::int32_t sum[8];
    _mm256_store_si256(reinterpret_cast<__m256i*>(p), phase.v);
    _mm256_store_si256(reinterpret_cast<__m256i*>(o), offset.v);
    _mm256_store_si256(reinterpret_cast<__m256i*>(n), count.v);
    for (int k = 0; k < 8; ++k) {
        const std::uint64_t prod = std::uint64_t(p[k]) * n[k];
        const std::uint32_t idx = std::uint32_t(prod >> 32) + o[k];
        sum[k] = firSumLane(t.wave, idx, 8 * ((std::uint32_t(prod) >> 23) % 512));
    }
    return FV(_mm256_cvtepi32_ps(_mm256_load_si256(reinterpret_cast<const __m256i*>(sum)))) * (1.0f / 16384.0f);
}

// The phase step of super24_sample_words: phase + (fract(step) as f64 x 2^32) as u64 as u32.
inline std::uint32_t advancePhase(std::uint32_t ph, float step) {
    const double d = double(step - std::trunc(step)) * 4294967296.0;
    return ph + std::uint32_t(d > 0.0 ? std::uint64_t(d) : 0u);  // `as u64`: negative and NaN are 0
}
inline IV advancePhase(IV ph, FV step) {
    const FV frac = step - truncv(step);
    const FV x = frac * 4294967296.0f;  // exact: a power of two
    const MV big = x >= 2147483648.0f;  // above i32: take 2^31 off (exact there), add it back
    __m256i i = _mm256_cvttps_epi32(select(big, x - 2147483648.0f, x).v);
    i = _mm256_add_epi32(i, _mm256_and_si256(_mm256_castps_si256(big.m), _mm256_set1_epi32(INT32_MIN)));
    i = _mm256_and_si256(i, _mm256_castps_si256((frac > 0.0f).m));  // negative and NaN read 0
    return {_mm256_add_epi32(ph.v, i)};
}

// The band row (offset, count) of a pitch: per lane on FV.
inline void bandRow(const unison_words::BandTable& t, float iSy, std::uint32_t& offset, std::uint32_t& count) {
    const int idx = std::min(bandIndex(std::fmin(2.0f * iSy, 0.5f)), t.bands - 1);
    offset = t.rows[4 * idx];
    count = t.rows[4 * idx + 1];
}
inline void bandRow(const unison_words::BandTable& t, FV iSy, IV& offset, IV& count) {
    alignas(32) std::uint32_t o[8], c[8];
    for (int k = 0; k < 8; ++k) bandRow(t, iSy.lane(k), o[k], c[k]);
    offset.v = _mm256_load_si256(reinterpret_cast<const __m256i*>(o));
    count.v = _mm256_load_si256(reinterpret_cast<const __m256i*>(c));
}

// fw_super2.rs smooth (and fw_wave.rs's same loop): one output sample of the three biquads, on
// their states s1, s2 of each section.
template <class T>
T smoothBiquads(T (&bq)[6], T x) {
    const auto& c = unison_words::kSuper24Biquad;
    for (int n = 0; n < 3; ++n) {
        const T s1 = bq[2 * n], s2 = bq[2 * n + 1];
        const T y = c[0] * x + s1;
        bq[2 * n] = c[1] * x + s2 - c[3] * y;
        bq[2 * n + 1] = c[2] * x - c[4] * y;
        x = y;
    }
    return x;
}

template <class T>
struct Super24T {
    using Word = typename PhaseWordOf<T>::type;
    const StageWords* words;
    // the table the voices read: the boot slot's (nd-matrix-1's goldens), or the WAVE registry's
    // of the selected wave (oscillator.h; the caller may repoint it, as `words`)
    unison_words::BandTable table;
    Word px[4], py[4];  // voice phases, 2^32 a cycle: lane x, lane y
    T bq[6] = {};       // biquad states s1, s2 of the three sections
    T bqY[6] = {};      // lane y's (ticket 17), 0 at a voice start

    explicit Super24T(const StageWords& w, const unison_words::BandTable& t = unison_words::kBootTable)
        : words(&w), table(t) {
        for (int lane = 0; lane < kLanesOf<T>; ++lane) startLane(lane);
    }

    template <class F>
    void forEachState(F f) {
        for (T& s : bq) f(s);
        for (T& s : bqY) f(s);
    }

    // FwStageState::staggered: the phases at START_PHASES as cycles, (f64(p) 2^32) as u32.
    void startLane(int lane) {
        for (int j = 0; j < 4; ++j) {
            setWord(px[j], lane, std::uint32_t(double(unison_words::kStartPhases[j]) * 4294967296.0));
            setWord(py[j], lane, std::uint32_t(double(unison_words::kStartPhases[8 + j]) * 4294967296.0));
        }
        for (T& s : bq) setWord(s, lane, 0.0f);
        for (T& s : bqY) setWord(s, lane, 0.0f);
    }

    // The held value: the voices of both lanes advanced and mixed (the first sample of a hold),
    // lane x's; lane y's into `hy` when not null (ticket 17: ownY on its voices, crossY on lane
    // x's, in lane x's order).
    T held(T dt, T ctrl, const Word& offset, const Word& count, const StageWords& w, T* hy = nullptr) {
        using namespace unison_words;
        const T v = spreadU(spreadWord(ctrl), kSuper24SpreadScale);
        const auto advance = [&](Word& ph, float rho) {
            const T step = 2.0f * dt * (rho * v + 1.0f - v);
            ph = advancePhase(ph, step);
            return voiceValue(table, ph, offset, count);
        };
        T sum = 0.0f, sumY = 0.0f;
        for (int j = 0; j < kSuper24Voices; ++j) {
            const T x = advance(px[j], w.ratios[0][j]);
            sum = sum + w.own[j] * x;
            const T y = advance(py[j], w.ratios[1][j]);
            sum = sum + w.cross[j] * y;
            if (hy != nullptr) sumY = (sumY + w.ownY[j] * y) + w.crossY[j] * x;
        }
        const T g = fade(2.0f * dt);
        if (hy != nullptr) *hy = sumY * w.gain * g;
        return sum * w.gain * g;
    }

    // With `outY`, lane y's output too, through its own biquads (ticket 17).
    void process(T out[4], T dt, T ctrl, T* outY = nullptr) {
        const StageWords& w = *words;
        Word offset, count;
        bandRow(table, dt, offset, count);
        for (int i = 0; i < 4; i += 2) {
            T hy;
            const T h = held(dt, ctrl, offset, count, w, outY != nullptr ? &hy : nullptr);
            out[i] = smoothBiquads(bq, h);
            out[i + 1] = smoothBiquads(bq, h);
            if (outY != nullptr) {
                outY[i] = smoothBiquads(bqY, hy);
                outY[i + 1] = smoothBiquads(bqY, hy);
            }
        }
    }
};

}  // namespace nordvst::synth
