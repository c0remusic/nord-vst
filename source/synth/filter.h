#pragma once
// The six filter types of the ANALOG panel: the firmware synth strip's stage family at 2F, four
// samples a call, one coefficient build (the stage prologue) per call, written as direct C++,
// with the opt-in firmware laws that feed them the cutoff index.
//
// Ported from nd-matrix-1 crates/nord-core/src/synth/ (rev 88cceab, PolyForm Noncommercial 1.0.0),
// keeping the same operations in the same order on plain floats:
// - fw_filter.rs (FwCoefs::new / new_strip, FwFilter): LP12 0x1253BD, LP24 0x12566E, BP 0x125913,
//   HP 0x125A50, resonant sections of lp24.h on the tables of lp24_tables.h and filter_tables.h;
// - fw_ladder.rs (LadderCoefs::new / from_strip_r, FwLadder): Ladder24 "LP M" 0x12549D;
// - fw_stage3.rs (Stage3Coefs, FwStage3): stage 0x1257B2, raw kFltType 3, read here as LP+HP;
// - fw_cutoff_env.rs (fw_stage_r_of_knob, fw_env_cutoff_hz), fw_strip_cutoff.rs (the ramp the
//   ladder reads), fw_knob_laws.rs (cutoff_word_for_knob, CUTOFF_TOP), fw_velocity.rs
//   (filter_factor), synth-cutoff-voice-law.md (key tracking), fw_filter_law.rs (lp24.h
//   resonancePosition).
// Held to nd-matrix-1's output word for word and to its goldens at its own tolerances
// (tests/synth_filters_test.cpp).
//
// Per call: the voice sums the cutoff index in semitones (13.75 Hz at 0),
//
//   index = cutoffIndexForKnob(FREQ) + kbdTrackSemitones(KBD TRK, note)
//         + envSemitones(ENV AMT, level),   level = filter envelope level x velocityFactor
//
// then FilterCoefs::make(type, stageR(type, index), TablePos::fromValue(resonancePosition(RES
// / 127))) and Filter::process on 4 samples. The ladder reads the strip ramp of the index sum,
// every other type the exponential law cutoffR (lp24.h), as the firmware maps the same sum.
//
// Provenance (nd-matrix-1's tags):
// - stages VERIFIED bit exact by their Python models against the SHARC oracle: LP24, BP, HP
//   (0 mismatches), LP12 (1280 of 1280 words), Ladder24 (1840 of 1840), stage 3 (1840 of 1840);
//   the tables VERIFIED word for word (filter_tables.h). The exact 1 / sqrt is nd-matrix-1's
//   choice (about 1e-7 relative from the firmware's seed and Newton steps).
// - type to stage, kFltType 0..5 = LP12, LP24, Ladder, stage 3, BP, HP: VERIFIED (identity table,
//   18 of 18 layers). That raw 3 is the panel's "LP+HP" is ASSUMED (inferred: the manual's one
//   type left; nd-matrix-1 measured the stage as a bump or notch, unit gain at both ends).
//   RES / FREQ HP under LP+HP is the second section's cutoff, the high-pass's: the stage takes the
//   resonance position, its frame word -28, through kT0 (VERIFIED, the model), whose values run over
//   R's range (INFERRED: a cutoff). The ARM sends the knob there as for every type (a run of
//   2026-12-17, its script not kept: the same instructions under types 1 and 3).
// - ladder cutoff: the stage reads the ramp value R of the index sum as its position, VERIFIED
//   (14 of 14 lane sets of the strip cases, r_law ladder rows within 0.6 %). The other types' law
//   VERIFIED on LP12 and LP24 (r_law rows, base and env rows); that stage 3 shares it is
//   nd-matrix-1's reading ("every stage but the ladder"), not an oracle row of its own.
// - cutoff knob law VERIFIED (128 knobs, the ARM capture). KBD TRK: the slope 1/3, 2/3, 1 semitone
//   per semitone of note - 60 VERIFIED (run); the exact multiply of the strip word -k/3 Q31 by
//   the note is not traced, so the float product here is ASSUMED. ENV AMT: 127 x amount x level
//   semitones VERIFIED (D207, 6 rows within 0.01 semitone); the velocity factor F = G / 128
//   VERIFIED (256 words within 1 ulp); that F multiplies the envelope level is ASSUMED in
//   nd-matrix-1 (D236 matches the oracle peak on 20 rows, the multiply itself not isolated).
// - Ladder24: the stage computes the coefficient words of the NEXT call (fw_ladder.rs); like
//   nd-matrix-1, this applies a call's coefficients to that same call (one call of lag not
//   modelled).
// - Not ported: nd-matrix-1's filter_gain.rs, the oracle-over-native level gap of its ZDF engine:
//   it corrects nd-matrix-1's native filters, not these stages, which are the firmware's own.
//   Not ported either: the 0.995 resonance smoother, FILTER ON, LFO.
// - The DRIVE block after the stage is drive.h (ticket 20). Every stage writes it two gains, frame
//   words 16 and 18 (f16 before the shaper, f18 after): 1.0 for every type but the ladder
//   (VERIFIED, listing), and the ladder's own f16 = 1 + row3(p) q, f18 = DM(0xB0E11 + resonance
//   index) (FilterCoefs gainIn, gainOut; VERIFIED words against the oracle, tests/synth_drive_test).

#include "fx/sharc.h"
#include "synth/adr.h"
#include "synth/drive_tables.h"
#include "synth/filter_tables.h"
#include "synth/lanes.h"
#include "synth/lp24.h"
#include "synth/lp24_tables.h"
#include "synth/sharc40.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <type_traits>

namespace nordvst::synth {

// kFltType 0..5, the firmware's stage order.
enum class FilterType { Lp12, Lp24, Ladder, LpHp, Bp, Hp };

namespace filter_detail {

namespace t = filter_tables;

// fw_ladder.rs lerp_row: the other form of the interpolation (the rest is Lp24Coefs::interp).
inline float lerpRow(const std::uint32_t* row, int idx, float fr) {
    const float lo = fx::sharc::f(row[idx]), hi = fx::sharc::f(row[idx + 1]);
    return lo * (1.0f - fr) + hi * fr;
}

// FIX(v, 31) rounded to nearest even, as the double product nd-matrix-1 rounds.
inline double fix31(float v) { return std::nearbyint(double(v) * 2147483648.0); }

// fw_stage3.rs split: FIX(v, 31) into the table index (at most 127) and the 24-bit fraction.
inline TablePos split(float v) {
    v = std::isfinite(v) ? std::fmax(v, 0.0f) : 0.0f;
    return TablePos::fromWord(std::uint32_t(std::fmin(fix31(v), 2147483647.0)));
}

// fw_ladder.rs shaper: the feedback soft clip, the 1025-word table at FIX(x, 31) >> 22, the word
// saturated and NaN read as 0, as Rust's `as i64` casts it.
inline float shaper(float x) {
    const double v = fix31(x);
    const auto p = std::isnan(v) ? std::int64_t(0) : std::int64_t(std::clamp(v, -2147483648.0, 2147483647.0));
    const int i = int(p >> 22);
    const float fr = float(p & 0x3FFFFF) / 4194304.0f;
    const float lo = fx::sharc::f(t::kShaper[i + 512]), hi = fx::sharc::f(t::kShaper[i + 513]);
    return lo + (hi - lo) * fr;
}

// The same, every lane at once, each lane the scalar's words. x 2^31 is exact in float as in
// double (a power of two), so the rounding to nearest even is the register's (cvtps2dq, the
// default rounding mode) on the same value; outside -2^31 .. 2^31 - 1 the word saturates as the
// clamp does, and NaN reads 0. The two table reads are gathers of the same words.
inline FV shaper(FV x) {
    const __m256 v = _mm256_mul_ps(x.v, _mm256_set1_ps(2147483648.0f));
    __m256i p = _mm256_cvtps_epi32(v);  // in range: the rounded word; else 0x80000000
    const __m256 high = _mm256_cmp_ps(v, _mm256_set1_ps(2147483648.0f), _CMP_GE_OQ);
    const __m256 nan = _mm256_cmp_ps(v, v, _CMP_UNORD_Q);
    p = _mm256_blendv_epi8(p, _mm256_set1_epi32(0x7FFFFFFF), _mm256_castps_si256(high));
    p = _mm256_andnot_si256(_mm256_castps_si256(nan), p);
    const __m256 fr = _mm256_div_ps(_mm256_cvtepi32_ps(_mm256_and_si256(p, _mm256_set1_epi32(0x3FFFFF))),
                                    _mm256_set1_ps(4194304.0f));  // a power of two: exact, as the scalar's
    const __m256i i = _mm256_add_epi32(_mm256_srai_epi32(p, 22), _mm256_set1_epi32(512));
    const auto* words = reinterpret_cast<const float*>(t::kShaper);
    const FV lo(_mm256_i32gather_ps(words, i, 4));
    const FV hi(_mm256_i32gather_ps(words, _mm256_add_epi32(i, _mm256_set1_epi32(1)), 4));
    return lo + (hi - lo) * FV(fr);
}

// fw_strip_cutoff.rs fw_strip_cutoff_r: the ramp of the Q31 word, clipped to +-0x6A000000. The
// constants are shared with setLadderLanes.
inline constexpr double kRampBase = 0.36083, kRampSlope = 0.0079301, kRampTop = 1.0111;
inline constexpr std::int32_t kStripClip = 0x6A000000;
inline constexpr float kStripIndex0 = 52.0f;   // the cutoff index of the word 0 (stageR)
inline double rampAt(int i) { return std::clamp(kRampBase + kRampSlope * double(i), 0.0, kRampTop); }

inline float stripRamp(std::int32_t word) {
    const std::int32_t w = std::clamp(word, -kStripClip, kStripClip);
    const int i = w >> 24;
    const double frac = double(w & 0xFFFFFF) / double(1 << 24);
    const double lo = rampAt(i);
    return float(lo + (rampAt(i + 1) - lo) * frac);
}

// The image words of the ladder's DC blocker and resonance scale (fw_ladder.rs, VERIFIED).
inline constexpr float kH0 = -0.9994574f, kH1 = 0.9994574f, kH2 = -0.99891484f, kKfScale = 0.25f;

// fw_ladder.rs LadderCoefs::new: the cutoff position p, clamped to 0 .. 0.992, as FIX(p, 31); its
// bits 24..30 are the rows' index, the low 24 their fraction.
inline constexpr float kLadderPTop = 0.992f;
inline std::int64_t ladderFixed(float p) {
    p = std::isfinite(p) ? std::clamp(p, 0.0f, kLadderPTop) : 0.0f;
    return std::int64_t(fix31(p));
}

// A ladderFixed word split as the rows read it: the index (bits 24..30) and the fraction (the low
// 24 bits, exact in a float).
struct LadderPos {
    int idx = 0;
    float fr = 0.0f;
    static LadderPos of(std::int64_t fixed) { return {int((fixed >> 24) & 0x7F), float(fixed & 0xFFFFFF) * 0x1p-24f}; }
};

// Row 3's two points around a position, its lo and hi words.
inline float ladderRow3(int i) { return fx::sharc::f(drive_tables::kLadderRow3[i]); }

// The ladder's f16 (ticket 20's run 2): 1 + row3(p) q at the coefficients' position `at`, q =
// position / 128 (the frame word -28 read FLOAT BY -31), in the 40-bit registers, stored. The
// rows' interpolation (1 - fr) lo + fr hi is lerpRow's (INFERRED for row 3: the three orders tried
// all give the oracle's words). `at` is ladderFixed's, clamped as the coefficients' p is: the
// clamp is nd-matrix-1's (ASSUMED here too), the oracle's p ran 0 .. 0.99.
inline float ladderGainIn(LadderPos at, float q) {
    using namespace sharc40;
    const double fr = at.fr, lo = ladderRow3(at.idx), hi = ladderRow3(at.idx + 1);
    // 1 - fr is exact (24 bits), so its fsub needs no rounding
    const double k = add(mul(1.0 - fr, lo), mul(fr, hi));
    return store(add(1.0, mul(k, double(q))));
}

// ladderGainIn on eight lanes, each the scalar's words: a lane's row 3 points lo and hi, fraction
// fr and q.
inline FV ladderGainIn(FV lo, FV hi, FV fr, FV q) {
    using namespace sharc40;
    __m128 half[2];
    for (int h = 0; h < 2; ++h) {
        const auto lanes = [h](FV x) {
            return _mm256_cvtps_pd(h == 0 ? _mm256_castps256_ps128(x.v) : _mm256_extractf128_ps(x.v, 1));
        };
        // no flush needed: row 3's points are 0 (a +0) or at least 2^-12 in magnitude
        // (synth_drive_test holds it) and fr 0 or at least 2^-24, so k's products and sum are 0
        // or past 2^-68; k q reaches the store only through 1 + k q, which a value under 2^-33
        // leaves at 1, flushed or not
        const __m256d f = lanes(fr), one = _mm256_set1_pd(1.0);
        const __m256d k = addKept(mulKept(_mm256_sub_pd(one, f), lanes(lo)), mulKept(f, lanes(hi)));
        half[h] = store(addKept(one, mulKept(k, lanes(q))));
    }
    return FV(_mm256_set_m128(half[1], half[0]));
}

}  // namespace filter_detail

// --- Laws ------------------------------------------------------------------------------------

// fw_knob_laws.rs cutoff_word_for_knob, as a cutoff index: knob 0..117 is the knob itself (top
// byte knob - 52), knobs 118..127 the steeper CUTOFF_TOP words (127 reaches 0x6A000000, index 158).
inline float cutoffIndexForKnob(int knob) {
    static constexpr std::uint32_t kTop[10] = {0x42B33300, 0x44666680, 0x46199980, 0x47CCCD00, 0x49800000,
                                               0x4B333300, 0x4CE66680, 0x4E999980, 0x504CCD00, 0x6A000000};
    const int k = std::clamp(knob, 0, 127);
    if (k <= 117) return float(k);
    return float(kTop[k - 118]) / 16777216.0f + 52.0f;
}

// KBD TRK 0..3 (Off, 1/3, 2/3, 1): semitones added to the index for a note, reference note 60.
inline float kbdTrackSemitones(int setting, int note) {
    return float(std::clamp(setting, 0, 3)) / 3.0f * float(note - 60);
}

// fw_velocity.rs filter_factor with kFltEnvVel on, 1 off: F = G / 128, the key byte 127 as 128.
inline float velocityFactor(int keyByte, bool on) {
    if (!on) return 1.0f;
    return float(effectiveG(std::max(keyByte, 0))) / 128.0f;
}

// fw_cutoff_env.rs fw_env_cutoff_hz in index units: ENV AMT knob 0..127 at a level 0..1
// (filter envelope times velocityFactor) adds knob x level semitones, 127 at full.
inline float envSemitones(int amountKnob, float level) {
    if (amountKnob == 0 || !(level > 0.0f)) return 0.0f;
    const float knob = std::clamp(float(amountKnob) / 127.0f, -1.0f, 1.0f) * 127.0f;
    return knob * level;
}

// fw_cutoff_env.rs fw_stage_r_of_knob: R of a cutoff index for the stage of `type`.
inline float stageR(FilterType type, float index) {
    if (type != FilterType::Ladder) return cutoffR(index);
    // (index - 52) << 24, rounded half away from zero and saturated as Rust's `as i32` does.
    const float word = std::round((index - filter_detail::kStripIndex0) * 16777216.0f);
    const double sat = std::isnan(word) ? 0.0 : std::clamp(double(word), -2147483648.0, 2147483647.0);
    return filter_detail::stripRamp(std::int32_t(sat));
}

// --- Coefficients ----------------------------------------------------------------------------

// fw_ladder.rs LadderCoefs: section weights b, a, pole term c, feedback gain kf.
struct LadderCoefs {
    float b = 0.0f, a = 0.0f, c = 0.0f, kf = 0.0f;

    // The feedback scale q kKfScale of a resonance position, q = position / 128.
    static float feedbackScale(TablePos res) {
        const float q = (float(res.idx) + res.fr) / 128.0f;
        return q * filter_detail::kKfScale;
    }

    // LadderCoefs::new: cutoff position p (the strip ramp R, clamped to 0 .. 0.992), resonance.
    static LadderCoefs make(float p, TablePos res) {
        return make(filter_detail::LadderPos::of(filter_detail::ladderFixed(p)), feedbackScale(res));
    }

    // The same at p's position word, split (LadderPos), and the resonance's feedback scale.
    static LadderCoefs make(filter_detail::LadderPos at, float scale) {
        using namespace filter_detail;
        return {lerpRow(t::kRow0, at.idx, at.fr), lerpRow(t::kRow1, at.idx, at.fr), lerpRow(t::kRow2, at.idx, at.fr),
                lerpRow(t::kRow4, at.idx, at.fr) * scale};
    }
};

// fw_stage3.rs Stage3Coefs: frame words -24, -22, -20, +10, +12, +14 and kh = kc h.
struct Stage3Coefs {
    float h = 0.0f, g = 0.0f, v = 0.0f, kc = 0.0f, x1x2 = 0.0f, x2 = 0.0f, kh = 0.0f;

    // The words of the resonance position alone: x1x2, x2 and h.
    struct Res {
        float x1x2 = 0.0f, x2 = 0.0f, h = 0.0f;
        bool operator==(const Res&) const = default;
    };
    static Res resWords(TablePos pos) {
        using namespace filter_detail;
        const auto lerp = Lp24Coefs::interp;
        const float wv = lerp(t::kT0, {std::min(pos.idx, 127), std::clamp(pos.fr, 0.0f, 1.0f)});
        const TablePos s2 = split(wv * 0.5f);
        const float x1 = lerp(t::kT1, s2);
        const float x2 = lerp(t::kT2, s2);
        const float x1x2 = 2.0f * x1;
        const float h = 1.0f - (x1x2 * x1x2 * 0.25f + x2 * x1x2 * 0.5f);
        return {x1x2, x2, h};
    }

    // The same from the resonance's words (resWords).
    static Stage3Coefs make(float r, const Res& res) {
        using namespace filter_detail;
        const auto lerp = Lp24Coefs::interp;
        const TablePos s = split(r * 0.5f);
        const float g = 2.0f * lerp(t::kT1, s);
        const float v = lerp(t::kT2, s);
        const float kc = fx::sharc::clip(g * 4.5f + 0.25f, 1.0f);
        return {res.h, g, v, kc, res.x1x2, res.x2, kc * res.h};
    }
};

// The words of a call's prologue that depend on the type and the resonance only, so every voice
// of the call shares them: the two-section types' gain and damping read at the position, the
// ladder's feedback scale and f18, stage 3's resonance words.
struct FilterRes {
    FilterType type = FilterType::Lp24;
    float cin = 1.0f, p = 0.0f;
    float q = 0.0f, scale = 0.0f;   // the ladder's resonance position / 128, and q kKfScale
    float gainOut = 1.0f;   // the ladder's f18, DM(0xB0E11 + the position's index), ASSUMED at a fractional position
    Stage3Coefs::Res s3;

    // Equal words give equal coefficients (the table words are never -0, where == would hide a
    // change of sign).
    bool operator==(const FilterRes&) const = default;

    static FilterRes make(FilterType type, TablePos pos) {
        FilterRes res;
        res.type = type;
        if (type == FilterType::Ladder) {
            res.scale = LadderCoefs::feedbackScale(pos);
            res.q = res.scale / filter_detail::kKfScale;   // exactly: kKfScale is 1/4
            res.gainOut = fx::sharc::f(drive_tables::kLadderGainOut[std::clamp(pos.idx, 0, 127)]);
        } else if (type == FilterType::LpHp) {
            res.s3 = Stage3Coefs::resWords(pos);
        } else {
            res.cin = Lp24Coefs::interp(type == FilterType::Bp ? filter_tables::kC : lp24_tables::kA, pos);
            res.p = Lp24Coefs::interp(type == FilterType::Lp12 ? filter_tables::kD : lp24_tables::kB, pos);
        }
        return res;
    }
};

// The prologue of one call for one type: `sec` and `h` (the high-pass scale) for the two-section
// types, `ladder` or `stage3` for the other two; and the gains the stage writes the DRIVE block,
// f16 (gainIn) and f18 (gainOut), 1.0 but on the ladder. The ladder's f16 is formed from its
// position `at` and q: on its own here, on eight lanes at once in FilterCoefsLanes::load.
struct FilterCoefs {
    FilterType type = FilterType::Lp24;
    Lp24Coefs sec;
    float h = 1.0f;
    LadderCoefs ladder;
    filter_detail::LadderPos at;   // the ladder's
    float q = 0.0f;                // the ladder's, position / 128
    Stage3Coefs stage3;
    float gainOut = 1.0f;

    float gainIn() const { return type == FilterType::Ladder ? filter_detail::ladderGainIn(at, q) : 1.0f; }

    // FwCoefs::new_strip: r the stage's R (stageR), pos the resonance position.
    static FilterCoefs make(FilterType type, float r, TablePos pos) { return make(r, FilterRes::make(type, pos)); }

    // The same from the resonance's words (FilterRes), built once for every voice of a call.
    static FilterCoefs make(float r, const FilterRes& res) {
        FilterCoefs co;
        co.type = res.type;
        r = std::isfinite(r) ? std::fmax(r, 0.0f) : 0.0f;
        if (res.type == FilterType::Ladder) {
            using namespace filter_detail;
            co.at = LadderPos::of(ladderFixed(r));
            co.ladder = LadderCoefs::make(co.at, res.scale);
            co.q = res.q;
            co.gainOut = res.gainOut;
            return co;
        }
        if (res.type == FilterType::LpHp) {
            co.stage3 = Stage3Coefs::make(r, res.s3);
            return co;
        }
        co.sec = Lp24Coefs::make(r, res.cin, res.p);
        const float g = co.sec.g, k = co.sec.k;
        co.h = 1.0f - 0.25f * g * g - 0.5f * g * k;
        return co;
    }
};

// Every lane's coefficients, one register per word (lanes.h): what FilterT<FV> reads.
struct FilterCoefsV {
    FilterType type = FilterType::Lp24;
    struct {
        FV cin, g, k;
    } sec;
    FV h;
    struct {
        FV b, a, c, kf;
    } ladder;
    struct {
        FV h, g, v, kc, x1x2, x2, kh;
    } stage3;
    FV gainIn;   // every type's f16, for the DRIVE block (f18 is the call's FilterRes gainOut)

    // Lane k is voice k's prologue for `type`, the panel's, which they all share; only that
    // type's words are read.
    static FilterCoefsV pack(const FilterCoefs (&co)[FV::kWidth], FilterType type);
};

// Eight voices' coefficients kept between calls, each word's eight lanes side by side
// (AnalogVoices): set() writes the lane a voice rebuilt, load() reads the registers FilterT<FV>
// takes, the words pack() gathers from the same eight FilterCoefs.
struct FilterCoefsLanes {
    enum Word { Cin, G, K, H, LadB, LadA, LadC, LadKf, LadLo, LadHi, LadFr, LadQ, S3H, S3G, S3V, S3Kc, S3X1x2, S3X2, S3Kh, kWords };
    alignas(32) float w[kWords][FV::kWidth];

    FilterCoefsLanes() {
        for (int k = 0; k < FV::kWidth; ++k) set(k, FilterCoefs{});
    }

    // Every word of `co`, the parts of other types included, into lane k.
    void set(int k, const FilterCoefs& co) {
        using filter_detail::ladderRow3;
        const float words[kWords] = {co.sec.cin,     co.sec.g,     co.sec.k,      co.h,
                                     co.ladder.b,    co.ladder.a,  co.ladder.c,   co.ladder.kf,
                                     ladderRow3(co.at.idx),        ladderRow3(co.at.idx + 1),
                                     co.at.fr,       co.q,         co.stage3.h,   co.stage3.g,
                                     co.stage3.v,    co.stage3.kc, co.stage3.x1x2, co.stage3.x2,
                                     co.stage3.kh};
        for (int i = 0; i < kWords; ++i) w[i][k] = words[i];
    }

    // `type`'s words into the registers of `p`, the only ones FilterT reads for that type (the
    // others are left as they are), and the DRIVE block's f16.
    void load(FilterCoefsV& p, FilterType type) const {
        const auto l = [&](Word i) { return FV(_mm256_load_ps(w[i])); };
        p.type = type;
        p.gainIn = FV(1.0f);
        switch (type) {
            case FilterType::Ladder:
                p.ladder = {l(LadB), l(LadA), l(LadC), l(LadKf)};
                p.gainIn = filter_detail::ladderGainIn(l(LadLo), l(LadHi), l(LadFr), l(LadQ));
                break;
            case FilterType::LpHp: p.stage3 = {l(S3H), l(S3G), l(S3V), l(S3Kc), l(S3X1x2), l(S3X2), l(S3Kh)}; break;
            default:
                p.sec = {l(Cin), l(G), l(K)};
                p.h = l(H);
        }
    }
};

// The ladder's rebuild on eight lanes at once (AnalogVoices::buildCoefs), each lane the words of
// FilterCoefs::make(stageR(Ladder, index), res) and FilterCoefsLanes::set, in their order of
// float and double operations: stageR's ramp, ladderFixed, the rows' lerps, the f16 points. Lanes
// of `rebuild` take them, every other word of those lanes FilterCoefs{}'s, as set() writes.
// Held to the scalar form word for word (synth_filters_test, testLanesOnce).
inline void setLadderLanes(FilterCoefsLanes& lanes, __m256 rebuild, FV index, const FilterRes& res) {
    using namespace filter_detail;
    // stageR: (index - 52) << 24, already an integer (index - 52 is a float whose ulp is at least
    // 2^-19 for every index, so stageR's rounding never moves it); its int32 saturation and
    // stripRamp's clip at +-0x6A000000 are one clip; NaN reads 0
    __m256 word = ((index - FV(kStripIndex0)) * FV(16777216.0f)).v;
    word = _mm256_andnot_ps(_mm256_cmp_ps(word, word, _CMP_UNORD_Q), word);
    word = _mm256_min_ps(_mm256_max_ps(word, _mm256_set1_ps(-float(kStripClip))), _mm256_set1_ps(float(kStripClip)));
    const __m256i w = _mm256_cvtps_epi32(word);
    const __m256i i = _mm256_srai_epi32(w, 24);
    const __m256i frac = _mm256_and_si256(w, _mm256_set1_epi32(0xFFFFFF));
    // stripRamp in doubles, four lanes a half, then ladderFixed's FIX(p, 31)
    __m128i fixedHalf[2];
    for (int h = 0; h < 2; ++h) {
        const auto half4 = [h](__m256i v) { return h == 0 ? _mm256_castsi256_si128(v) : _mm256_extracti128_si256(v, 1); };
        const auto ramp = [](__m256d di) {
            const __m256d v = _mm256_add_pd(_mm256_set1_pd(kRampBase), _mm256_mul_pd(_mm256_set1_pd(kRampSlope), di));
            return _mm256_min_pd(_mm256_max_pd(v, _mm256_setzero_pd()), _mm256_set1_pd(kRampTop));
        };
        const __m128i ih = half4(i);
        const __m256d lo = ramp(_mm256_cvtepi32_pd(ih));
        const __m256d hi = ramp(_mm256_cvtepi32_pd(_mm_add_epi32(ih, _mm_set1_epi32(1))));
        const __m256d fr = _mm256_mul_pd(_mm256_cvtepi32_pd(half4(frac)), _mm256_set1_pd(0x1p-24));
        const __m128 r = _mm256_cvtpd_ps(_mm256_add_pd(lo, _mm256_mul_pd(_mm256_sub_pd(hi, lo), fr)));
        // FilterCoefs::make's r (finite and at least 0 here: the ramp's), clamped to 0 .. 0.992
        const __m128 p = _mm_min_ps(_mm_max_ps(r, _mm_setzero_ps()), _mm_set1_ps(kLadderPTop));
        fixedHalf[h] = _mm256_cvtpd_epi32(_mm256_mul_pd(_mm256_cvtps_pd(p), _mm256_set1_pd(2147483648.0)));
    }
    const __m256i fixed = _mm256_set_m128i(fixedHalf[1], fixedHalf[0]);
    const __m256i idx = _mm256_and_si256(_mm256_srai_epi32(fixed, 24), _mm256_set1_epi32(0x7F));
    const __m256i idx1 = _mm256_add_epi32(idx, _mm256_set1_epi32(1));
    const FV fr(_mm256_mul_ps(_mm256_cvtepi32_ps(_mm256_and_si256(fixed, _mm256_set1_epi32(0xFFFFFF))), _mm256_set1_ps(0x1p-24f)));
    const auto at = [](const std::uint32_t* row, __m256i k) {
        return FV(_mm256_i32gather_ps(reinterpret_cast<const float*>(row), k, 4));
    };
    const auto lerp = [&](const std::uint32_t* row) { return at(row, idx) * (FV(1.0f) - fr) + at(row, idx1) * fr; };
    const FilterCoefs def{};
    using W = FilterCoefsLanes::Word;
    const auto put = [&](W word, FV v) {
        _mm256_store_ps(lanes.w[word], _mm256_blendv_ps(_mm256_load_ps(lanes.w[word]), v.v, rebuild));
    };
    put(W::Cin, def.sec.cin), put(W::G, def.sec.g), put(W::K, def.sec.k), put(W::H, def.h);
    put(W::LadB, lerp(t::kRow0)), put(W::LadA, lerp(t::kRow1)), put(W::LadC, lerp(t::kRow2));
    put(W::LadKf, lerp(t::kRow4) * FV(res.scale));
    put(W::LadLo, at(drive_tables::kLadderRow3, idx)), put(W::LadHi, at(drive_tables::kLadderRow3, idx1));
    put(W::LadFr, fr), put(W::LadQ, res.q);
    put(W::S3H, def.stage3.h), put(W::S3G, def.stage3.g), put(W::S3V, def.stage3.v), put(W::S3Kc, def.stage3.kc);
    put(W::S3X1x2, def.stage3.x1x2), put(W::S3X2, def.stage3.x2), put(W::S3Kh, def.stage3.kh);
}

inline FilterCoefsV FilterCoefsV::pack(const FilterCoefs (&co)[FV::kWidth], FilterType type) {
    FilterCoefsLanes lanes;
    for (int k = 0; k < FV::kWidth; ++k) lanes.set(k, co[k]);
    FilterCoefsV p;
    lanes.load(p, type);
    return p;
}

// --- Stage -----------------------------------------------------------------------------------

// The state of every type, so a voice can switch type between calls. As in nd-matrix-1's
// FwFilter, LP12, LP24, BP and HP share the section states (HP leaves b unwritten); the ladder
// and stage 3 keep their own. A non-finite ladder output reads 0 and, as there, leaves the
// section states as they are; stage 3 resets its lane.
//
// T is float (one voice, held to the goldens) or FV (eight voices, lanes.h, each lane the float
// stage's words).
template <class T>
struct FilterT {
    using Coefs = std::conditional_t<std::is_same_v<T, float>, FilterCoefs, FilterCoefsV>;

    T sec[2][3] = {};  // [a, b, c] per resonant section
    T lad[4] = {}, ladY = 0.0f, ladT = 0.0f, ladFb = 0.0f;  // ladder sections, output, shaper, DC blocker
    T s3a = 0.0f, s3d = 0.0f, s3b = 0.0f, s3c = 0.0f, s3e = 0.0f;  // stage 3 frame words -10 .. -2

    // Every state word, for a voice starting on one lane.
    template <class F>
    void forEachState(F f) {
        for (auto& section : sec)
            for (T& s : section) f(s);
        for (T& s : lad) f(s);
        for (T* s : {&ladY, &ladT, &ladFb, &s3a, &s3d, &s3b, &s3c, &s3e}) f(*s);
    }

    // Filters one call of 4 stage samples in place (N = 4), or one pass of 2 at F (the SAMPLES
    // voice, analog_voice.h). A non-finite input is silence. The type is read once per call.
    template <int N = 4>
    void process(T* x, const Coefs& co) {
        for (int i = 0; i < N; ++i) x[i] = select(finite(x[i]), x[i], T(0.0f));
        switch (co.type) {
            case FilterType::Ladder:
                for (int i = 0; i < N; ++i) x[i] = ladder(x[i], co);
                break;
            case FilterType::LpHp:
                for (int i = 0; i < N; ++i) x[i] = stage3(x[i], co);
                break;
            default: {
                const auto& c = co.sec;
                const SectionTap tap = co.type == FilterType::Bp ? SectionTap::Band
                                       : co.type == FilterType::Hp ? SectionTap::High
                                                                   : SectionTap::Low;
                const bool one = co.type == FilterType::Lp12;
                for (int i = 0; i < N; ++i) {
                    const T y1 = resonantSection(sec[0], c.cin * x[i], c.g, c.k, co.h, tap);
                    x[i] = one ? y1 : resonantSection(sec[1], y1, c.g, c.k, co.h, tap);
                }
            }
        }
    }

private:

    // fw_ladder.rs FwLadder::process.
    T ladder(T x, const Coefs& cf) {
        using namespace filter_detail;
        const auto& co = cf.ladder;
        const T t = shaper(co.kf * ladY);
        const T fb = (kH0 * ladT + kH1 * t) - kH2 * ladFb;
        ladT = flushv(t);
        ladFb = flushv(fb);
        const T u = x - fb;
        const T old[5] = {lad[0], lad[1], lad[2], lad[3], ladY};
        T in[4] = {u, u, u, u};
        T n = u;
        for (int j = 0; j < 4; ++j) {
            n = (co.a * old[j] + co.b * in[j]) - co.c * old[j + 1];
            if (j < 3) in[j + 1] = n;
        }
        for (int j = 0; j < 4; ++j) lad[j] = flushv(in[j]);
        ladY = select(finite(n), flushv(n), T(0.0f));
        return ladY;
    }

    // fw_stage3.rs FwStage3::process: a non-finite result resets the lane.
    T stage3(T x, const Coefs& cf) {
        const auto& co = cf.stage3;
        const T p = s3b + co.g * s3a;
        const T eNew = s3e + co.x1x2 * s3c;
        const T m = ((s3d + x) * 0.5f - p) - co.v * s3a;
        const T n = (x * co.kh - eNew) - co.x2 * s3c;
        const T y = n + (s3b + p) * 0.5f;
        const T cNew = clipv(s3c + co.x1x2 * n, 1.0f);
        const T aNew = clipv(co.g * m + s3a, 1.0f);
        const T a = flushv(aNew), b = flushv(p), c = flushv(cNew), e = flushv(eNew);
        const auto ok = finite(y) && finite(e) && finite(b) && finite(a);
        const T zero = 0.0f;
        s3a = select(ok, a, zero);
        s3d = select(ok, x, zero);
        s3b = select(ok, b, zero);
        s3c = select(ok, c, zero);
        s3e = select(ok, e, zero);
        return select(ok, y, zero);
    }
};

using Filter = FilterT<float>;

}  // namespace nordvst::synth
