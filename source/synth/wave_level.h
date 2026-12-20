#pragma once
// The per-wave levels, the firmware's, and the cutoff table nd-matrix-1 plays.
//
// The level is P[16] of the wave's own ARM words, with no factor (the user's choice, 2026-12-16):
// the voice core leaves the oscillator at P[16] x its wave and takes it to the SYNTH bus times the
// amp, at unity. VERIFIED by run on the PURE saw (tools/ns4_synth_level_oracle.py, PNO core 2, OS
// v1.66: RMS 0.1435) and once on SHAPE 0 (0.1443, 0.25 / sqrt 3); INFERRED for the other waves, whose
// words are the same law's. nd-matrix-1 multiplies it by GAIN_PER_P16 = 1.6, its fit to one hardware saw clip
// (EMPIRICAL), which this port took until then: 4.1 dB over the firmware, into DRIVE too.
//
// The shape and cutoff columns are EMPIRICAL, an explicit exception (the user's, 2026-11-29;
// analog-port ticket 10): nd-matrix-1 fits one row per stage family to hardware clips (its
// docs/research/synth-validation.md).
//
// Ported from nd-matrix-1 crates/nord-core/src/synth/ (rev 88cceab, PolyForm Noncommercial 1.0.0):
// p_words.rs (PTableSpec::verified, the levels), p_table.rs (PWave, PWave::from_category_wave,
// PTable::FITTED, the default `--synth-p table`, the shape and cutoff columns),
// p_wave_mode.rs (PWave::for_osc_mode), p_type.rs (type_cutoff_scale, row_type_cutoff_scale,
// SUPER_LP24_TYPE_SCALE), p_block.rs (the row fields), and the raw filter type's model of
// cbin/synth_raw.rs (kFltType 3, LP+HP here, reads as LP12 there). Held to nd-matrix-1 by
// tests/synth_engine_test.cpp: the shape and cutoff word for word, the levels to verified's over 1.6.
//
// Where nd-matrix-1 applies it (render.rs):
// - level: the oscillator's output times the row's gain, every ANALOG path (the stages and the
//   engine waves alike), before the filter (`raw_osc * table_gain`); SHAPE 0 takes it inside its
//   P-block mix, `gain * first`, the same product. The amp envelope, velocity and the engine's
//   0.25 voice scale come after the filter.
// - cutoff: the factor multiplies the cutoff in Hz, after key tracking, the envelope and the hold
//   to 14 Hz .. 0.48 fs, before the strip law turns Hz into the cutoff word (fw_coef_memo.rs
//   strip_cutoff). It is not used when nd-matrix-1's firmware filter law is on (`fw_filter_law`,
//   opt-in): one factor u for every wave and type replaces it.
// - shape: the row's scale of OSC CTRL on SHAPE 0's word, (scale x knob) clamped to 0..1; 1.0, so
//   the word is the knob. Unused on every other wave.

#include "synth/filter.h"
#include "synth/osc_unison_tables.h"
#include "synth/sync_level_tables.h"

#include <bit>

namespace nordvst::synth {

// p_table.rs PWave, in its order; its last, Sampled (WAVE and SAMPLES), is Wave here: the WAVE
// type on its own level (ticket 15), and SAMPLES reads no row.
enum class LevelRow { PureSaw, PurePulse, ShapeTriangle, ShapeSaw, ShapeSquare, ShapeSine, Multi, Super, Super1,
                      Noise, Other, Fm, Wave };

// Only `gain` plays (oscillator.h selectedLevel). The shape and cutoff columns, and the cutoff
// functions below, are nd-matrix-1's, ported and held to it, and NOT applied: the user chose to
// keep the filter on the firmware's index law (ticket 10). They wait for a ticket that applies them.
struct LevelRowData {
    float gain;    // output level, linear
    float shape;   // OSC CTRL scale of SHAPE 0's word
    float cutoff;  // factor on the cutoff in Hz, before the type factor
};

// The gains are p_words.rs PTableSpec::verified's (`--synth-p verified`) without its
// GAIN_PER_P16: a single-oscillator row is P[16] x oscillator 1's weight (P[-16] + P[-13]) of its
// representative wave's ARM words (VERIFIED, ARM run); the unison rows 1 (the stages apply their
// own P[16]); PURE 6 the saw's. WAVE, on nd-matrix-1's Sampled row, is a single-oscillator row on
// its type-54 words (ticket 15). The Other and FM rows take the saw's 0.25: nd-matrix-1's oracle
// puts those waves at the saw's level within 0.1 dB (VERIFIED there; the user's choice, verified
// plus oracle, 2026-11-30). The shape and cutoff columns are PTable::FITTED's, which verified()
// leaves unchanged.
inline constexpr LevelRowData kLevelRows[] = {
    {0.25f, 0.5f, 0.85f},   // PURE 2: type 2, P[16] 0.25, weight 1
    {0.175f, 0.5f, 0.85f},  // PURE 3..5: type 3 (PURE 3), P[16] 0.175, weight 1
    {0.25f, 1.0f, 1.75f},   // SHAPE 0: type 7, P[16] 0.25, weight 1
    {0.25f, 0.5f, 0.85f},   // SHAPE 1: type 8, P[16] 0.25, weight 1
    {0.25f, 0.5f, 1.0f},    // SHAPE 2: type 9, P[16] 0.25, weight 1
    {0.25f, 1.0f, 3.0f},    // SHAPE SINE 0, 1, 2, 5: type 38 (SHAPE SINE 0), P[16] 0.25, weight 1
    {1.0f, 0.5f, 2.0f},     // MULTI
    {1.0f, 0.5f, 0.45f},    // SUPER 0
    {1.0f, 0.5f, 2.2f},     // SUPER 1..4
    {0.25f, 0.5f, 1.0f},    // PURE 6: the saw's (the ARM's P[16] is the saw's)
    {0.25f, 0.5f, 1.0f},    // every other ANALOG wave: the saw's, as oracle()
    {0.25f, 0.5f, 1.0f},    // FM: the saw's, as oracle()
    {0.25f, 0.5f, 1.0f},    // WAVE: type 54, P[16] 0.25, weight 1 (ticket 15), not Sampled's idle 1.0
};

// p_table.rs PWave::from_category_wave: the row of ANALOG wave (category, wave).
[[nodiscard]] constexpr LevelRow levelRowOf(int cat, int wave) {
    switch (cat) {
        case 0:
            if (wave == 2) return LevelRow::PureSaw;
            if (wave >= 3 && wave <= 5) return LevelRow::PurePulse;
            if (wave == 6) return LevelRow::Noise;
            return LevelRow::Other;
        case 3:
            if (wave == 0) return LevelRow::ShapeTriangle;
            if (wave == 1) return LevelRow::ShapeSaw;
            if (wave == 2) return LevelRow::ShapeSquare;
            return LevelRow::Other;
        case 4:  // the SHAPE SINE waves nd-matrix-1 had a stage for when the row was fitted
            return wave == 0 || wave == 1 || wave == 2 || wave == 5 ? LevelRow::ShapeSine : LevelRow::Other;
        case 5: return LevelRow::Multi;
        case 6:
            if (wave == 0) return LevelRow::Super;
            if (wave >= 1 && wave <= 4) return LevelRow::Super1;
            return LevelRow::Other;
        default: return LevelRow::Other;
    }
}

// p_type.rs type_cutoff_scale, by kFltType (EMPIRICAL): LP12, BP 1.4; LP24, HP 1.0; LP M 0.8; and
// LP+HP, raw type 3, as LP12.
[[nodiscard]] constexpr float typeCutoffScale(FilterType type) {
    switch (type) {
        case FilterType::Lp12:
        case FilterType::LpHp:
        case FilterType::Bp: return 1.4f;
        case FilterType::Ladder: return 0.8f;
        case FilterType::Lp24:
        case FilterType::Hp: break;
    }
    return 1.0f;
}

// p_type.rs SUPER_LP24_TYPE_SCALE: SUPER 0 on LP24 takes 4.4 in place of the type factor.
inline constexpr float kSuperLp24Scale = 4.4f;

// The level of a row: the oscillator's output is multiplied by it.
[[nodiscard]] constexpr float waveLevel(LevelRow row) { return kLevelRows[int(row)].gain; }

// The SYNC waves (types 27..35): P[16] x oscillator 1's weight (P[-16] + P[-13]) of their own ARM
// words (sync_level_tables.h, generated from synth-p-words.csv, VERIFIED by run there): the
// verified rows' law, applied to every SYNC wave (the user's rule, ticket 15). Square (type 30)
// plays 0.175, Pulse 33 0.2, the others 0.25. Outside the rows: nd-matrix-1 plays SYNC on
// the Other row (p_words.rs oracle(): Square and Pulse 33 "about 3 / 2 dB high", ASSUMED there),
// and kLevelRows and levelRowOf keep its rows, held to it by synth_engine_test.
// The law, on the bits of P[16] and of the two weights.
[[nodiscard]] constexpr float levelOfWords(std::uint32_t p16, std::uint32_t w1, std::uint32_t w2) {
    return std::bit_cast<float>(p16) * (std::bit_cast<float>(w1) + std::bit_cast<float>(w2));
}
[[nodiscard]] constexpr float syncLevel(int wave) {
    const auto& b = sync_level_words::kSyncLevelBits[wave];
    return levelOfWords(b[0], b[1], b[2]);
}

// PURE 3, 4 and 5 (analog-port ticket 16, the user's decision 2): each type's own level-0 P[16] x
// oscillator 1's weight (P[-16] + P[-13]), from osc_unison_tables.h: 0.175, 0.2, 0.25 (the words
// VERIFIED by run, synth-p-words.csv; that the hardware's level follows P[16] INFERRED, as for
// SYNC). nd-matrix-1 plays all three on its PurePulse row, type 3's (kLevelRows keeps it).
[[nodiscard]] constexpr float pulseLevel(int wave) {
    namespace u = osc_unison_words;
    for (int s = 0; s < u::kStageCount; ++s) {
        if (u::kStages[s][0] != 0 || u::kStages[s][1] != wave) continue;
        const auto& b = u::kOscUnisonBits[s][0];
        return levelOfWords(b[8], b[4], b[5]);
    }
    return -1.0f;   // a type the tables do not list: kPulseLevels' static_assert fails
}
inline constexpr float kPulseLevels[3] = {pulseLevel(3), pulseLevel(4), pulseLevel(5)};
static_assert(kPulseLevels[0] > 0.0f && kPulseLevels[1] > 0.0f && kPulseLevels[2] > 0.0f);

// The level of ANALOG wave (category, wave): its row's, SYNC's and PURE 3..5's their own words'.
[[nodiscard]] constexpr float analogWaveLevel(int cat, int wave) {
    if (cat == 2) return syncLevel(wave);
    if (cat == 0 && wave >= 3 && wave <= 5) return kPulseLevels[wave - 3];
    return waveLevel(levelRowOf(cat, wave));
}

// p_type.rs row_type_cutoff_scale: the cutoff in Hz is multiplied by it.
[[nodiscard]] constexpr float waveCutoffScale(LevelRow row, FilterType type) {
    const float scale = kLevelRows[int(row)].cutoff;
    if (row == LevelRow::Super && type == FilterType::Lp24) return scale * kSuperLp24Scale;
    return scale * typeCutoffScale(type);
}

}  // namespace nordvst::synth
