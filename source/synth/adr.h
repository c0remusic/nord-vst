#pragma once
// The amp ADR envelope of the firmware strip: the ORG core 2 record chain (pc 0x1274EB..0x127AFF)
// stepped once per pass, on the settled rate tables and the oracle amp law, written as direct C++.
//
// Ported from nd-matrix-1 crates/nord-core/src/synth/fw_adr_chain.rs (fw_adr_step, round32,
// store_f32), strip_path.rs (StripEnvRecords::from_knobs_with + with_oracle_law but for the amp's
// attack index and where the decay ends, the EnvChain step and StripVoice::advance), fw_adr_law.rs (attack_b),
// fw_env_settled.rs / fw_env_rates.rs (the settled decay table and its lookup), fw_knob_laws.rs
// (rate_index_for_knob) and fw_velocity.rs (effective_g) (rev 88cceab, PolyForm Noncommercial
// 1.0.0), keeping the same operations in the same order. Held to the oracle words of
// fw_adr_chain.rs and to nd-matrix-1's chain output word for word, at its own
// attack index (tests/synth_stages_test.cpp).
//
// One chain record [a, b, thr] per phase, the level y in the 40-bit register model (32-bit
// significand after each operation, truncating store):
//
//   y' = y a + b;  if y' < thr { y' = thr; if thr < 0 { y' = 0, restart } };  if y' > 1 { y' = 1, link }
//
// - attack {1, attack_b(knob - 64), 0}: links to decay at 1;
// - decay {decay table(knob - 64), 0, kDecayEnd}: to silence; at knob 127 (Inf) {.., 0, kHoldEnd}: held;
// - release {decay table(knob - 64), 0, 0}, entered once when the gate goes off.
//
// Rate: one pass per call of 4 stage samples at 2F, i.e. F / 2 (research 08 Q3). Which of the 4
// samples the new level lands on is UNKNOWN; nd-matrix-1 lands it on the fourth.
//
// Provenance (nd-matrix-1's): the step VERIFIED bit for bit against the oracle; the settled tables
// VERIFIED (adr_tables.h); rate index = knob - 64 VERIFIED (run); one pass = 2 frames VERIFIED (D237).
// The velocity does not scale the amp's attack, VERIFIED on ANALOG (run of PNO core 2, 2026-12-16, layer A,
// tools/ns4_attack_oracle.py, tests/golden/synth_attack_oracle.h). nd-matrix-1's amp_attack_index, w G / 128,
// is the core before the ARM writes its velocity table (VERIFIED, same golden): its captures begin after
// those words. On SAMPLES a sample may slow it for soft notes (attackIndex).
// Where the decay ends, VERIFIED on ANALOG (run of PNO core 2, 2026-12-16, tools/ns4_decay_oracle.py; its
// levels held by tests/synth_stages_test.cpp), the three envelopes; on SAMPLES the same ARM words, that the
// core follows them ASSUMED. The ARM writes a word beside the rate, -0.5 for DECAY 0..126 and +0.5 at 127,
// at the recall and at each move; the core smooths it and the threshold is it + 0.5, the Wave 2's sustain
// word at its two ends (w2_env.h AdsrEnv settles on the same two values). nd-matrix-1's 0.5 is that
// threshold before the ARM's word. The ARM's rate word at 127 is index 63 (same run), where nd-matrix-1 has
// 64. Not ported: the words reach a held note too (DECAY moved to 127 brings its level up to 1); here a note
// keeps its note-on's.
// The Restart action is returned but, as in nd-matrix-1's voice, not acted on by a pass: of the amp's
// records only kStealRecord has a negative threshold, and the section counts its passes ahead.

#include "fx/sharc.h"
#include "synth/adr_tables.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>

namespace nordvst::synth {

struct AdrRecord {
    float a, b, thr;
};

enum class AdrAction { None, Link, Restart };

// The record a stolen voice's amp level runs to 0 on, 110 passes (5.07 ms) from 1: the ORG core 2
// image's DM 0xC0DD8, which an on-word starts on a sounding slot, a steal's after its kill word
// (VERIFIED run, tools/ns4_steal_oracle.py, tests/golden/synth_steal_oracle.h). The image's words:
// 0.961 and -0.0005 truncated to a float, and the threshold -1e-5, below which the new note starts.
inline constexpr AdrRecord kStealRecord{std::bit_cast<float>(0x3F760418u), std::bit_cast<float>(0xBA03126Eu),
                                        std::bit_cast<float>(0xB727C5ACu)};

// The decay record's threshold as the core's smoothing leaves it, within 3 000 passes of the ARM's word:
// 5.5e-6 (-105 dB) for -0.5, 0.9999945 for +0.5.
inline constexpr float kDecayEnd = std::bit_cast<float>(0x36B70000u), kHoldEnd = std::bit_cast<float>(0x3F7FFFA4u);

namespace adr_detail {

// Low bits of a double's 52-bit fraction the register model drops: to a 32-bit significand
// (round32), to a float's 24 (storeF32). adr_lanes.h uses the same two.
inline constexpr int kDropTo32 = 52 - 31;
inline constexpr int kDropToFloat = 52 - 23;
// Below this magnitude (2^-126, a float's smallest normal) the register model reads 0.
inline constexpr double kFloatMin = double(std::numeric_limits<float>::min());

// A register value rounded to a 32-bit significand (to nearest even), denormals flushed.
inline double round32(double x) {
    if (x == 0.0 || !std::isfinite(x)) return x;
    const std::uint64_t bits = std::bit_cast<std::uint64_t>(x);
    constexpr int drop = kDropTo32;
    constexpr std::uint64_t half = std::uint64_t(1) << (drop - 1);
    const std::uint64_t rem = bits & ((std::uint64_t(1) << drop) - 1);
    std::uint64_t kept = bits & ~((std::uint64_t(1) << drop) - 1);
    if (rem > half || (rem == half && ((kept >> drop) & 1) == 1)) kept += std::uint64_t(1) << drop;
    const double r = std::bit_cast<double>(kept);
    return std::fabs(r) < kFloatMin ? 0.0 : r;
}

// The float32 a store writes: the register truncated toward zero.
inline float storeF32(double x) {
    if (x == 0.0) return 0.0f;
    const double t = std::bit_cast<double>(std::bit_cast<std::uint64_t>(x) & ~((std::uint64_t(1) << kDropToFloat) - 1));
    return std::fabs(t) < kFloatMin ? 0.0f : float(t);
}

}  // namespace adr_detail

// One control pass on the level y with the record `rec`.
inline float adrStep(float y, const AdrRecord& rec, AdrAction& action) {
    using adr_detail::round32;
    double out = round32(round32(double(y) * double(rec.a)) + double(rec.b));
    const double thr = rec.thr;
    action = AdrAction::None;
    if (out < thr) {
        out = thr;
        if (thr < 0.0) {
            out = 0.0;
            action = AdrAction::Restart;
        }
    }
    if (out > 1.0) {
        out = 1.0;
        action = AdrAction::Link;
    }
    return adr_detail::storeF32(out);
}

// fw_knob_laws.rs: the rate index the ARM writes for a rate knob 0..127.
inline int rateIndexForKnob(int knob) { return std::min(std::min(knob, 127) - 64, 64); }

// fw_velocity.rs effective_g: the key byte G, 127 acting as 128.
inline int effectiveG(int keyByte) { return keyByte >= 127 ? 128 : keyByte; }

// The attack's index at a key byte for an ATTACK knob, of a sound whose softest notes take `soft` (a
// sample's, nsmp::SoftAttack; kNoSoftAttack, the firmware's word for ANALOG and the other samples, leaves
// the knob's at every velocity). A knob slower than `soft` keeps its own. VERIFIED (PNO core 2, pc 0x1204BC,
// listing 0x240978, and its levels over whole attacks, layer A, tools/ns4_sample_attack_oracle.py).
inline constexpr int kNoSoftAttack = -64;

inline int attackIndex(int knob, int soft, int keyByte) {
    const int w = rateIndexForKnob(knob);
    return w >= soft ? w : soft + ((w - soft) * effectiveG(keyByte) >> 7);
}

// fw_env_settled.rs: the decay / release coefficient of an index -64..64 (lookup at an integer
// index, as fw_env_rates.rs lookup computes it).
inline float decayCoeff(int index) {
    const float p = float(std::clamp(index, -64, 64)) + 64.0f;
    const int i = std::min(int(p), 127);
    const float fr = p - float(i);
    const float a = fx::sharc::f(adr_tables::kDecayBits[i]), b = fx::sharc::f(adr_tables::kDecayBits[i + 1]);
    return a + (b - a) * fr;
}

// key_velocity.rs key_velocity_g (fw_velocity.rs key_byte): the key byte g the ARM's key handler
// writes for a MIDI velocity, through its velocity curve (curve 6) and S-curve; velocity clamped
// to 1..127. VERIFIED (nd-matrix-1: the ARM run at note 60, velocity 1..127, max err 0; 64 gives
// 32). Held to nd-matrix-1's table (tests/synth_filters_test.cpp). Every key byte the voice takes
// (VEL, the amp velocity gain) is this byte of the note's velocity.
inline int keyByteOf(int velocity) {
    static constexpr unsigned char kG[127] = {
        0,   1,   1,   1,   1,   1,   1,   2,   2,   2,   2,   2,   3,   3,   3,   3,   3,   3,   4,   4,
        4,   4,   5,   5,   6,   6,   6,   6,   6,   7,   8,   8,   8,   8,   9,   9,   10,  11,  11,  12,
        12,  13,  14,  14,  15,  16,  16,  17,  18,  19,  19,  20,  21,  22,  24,  24,  25,  26,  27,  29,
        30,  31,  32,  32,  35,  35,  37,  38,  39,  41,  42,  45,  46,  48,  49,  51,  52,  54,  57,  58,
        60,  61,  63,  66,  67,  69,  72,  73,  75,  78,  79,  81,  83,  85,  88,  89,  92,  93,  96,  98,
        100, 102, 105, 106, 108, 110, 111, 113, 115, 117, 119, 120, 121, 122, 123, 124, 125, 126, 126, 127,
        127, 127, 127, 127, 127, 127, 127};
    return kG[std::clamp(velocity, 1, 127) - 1];
}

// fw_velocity.rs amp_gain: the amp velocity gain V of the setting 0..3 (kAmpEnvVel) and the key
// byte, the slot word bits(V) = bits(a) + ((bits(a + b) - bits(a)) G >> 7), a geometric blend
// from a (-6 s dB) at G = 0 to a + b (+2 s dB) at G = 128; setting 0 is 1 at every key byte.
// VERIFIED (nd-matrix-1: the 512 oracle words within 1 ulp; held here to nd-matrix-1's words,
// tests/synth_filters_test.cpp). ASSUMED there: that V multiplies the voice amplitude, after the
// filter with the amp envelope's level (render.rs amp_env x amp_vel).
// The amp envelope's VELOCITY a fresh panel takes: the firmware registry's default 0, a gain of 1
// at every key byte (analog-port ticket 15, decision 5; it was 3, nd-matrix-1's
// cbin/synth_preset.rs, before a program could set it). 218 of 364 factory oscillator layers use 0.
inline constexpr int kAmpVelocityDefault = 0;

inline float ampVelocityGain(int setting, int keyByte) {
    static constexpr std::uint32_t kA[4] = {0x3F800000, 0x3F004DCE, 0x3E809BCC, 0x3E00E9F9};
    static constexpr std::uint32_t kTop[4] = {0x3F800000, 0x3FA12478, 0x3FCADDC8, 0x3FFF64C1};
    const int s = std::clamp(setting, 0, 3);
    const std::uint32_t g = std::uint32_t(effectiveG(std::clamp(keyByte, 0, 127)));
    return std::bit_cast<float>(kA[s] + (((kTop[s] - kA[s]) * g) >> 7));
}

// The chain of one envelope of a voice: the three records, the level and the active record. The filter's
// and the oscillator's (osc_env.h) are the same step and records on their own knobs (strip_path.rs
// StripEnvRecords::from_knobs_with); the filter's level scales the cutoff through filter.h envSemitones
// after velocityFactor.
struct AmpAdr {
    AdrRecord rec[3] = {};  // attack, decay, release
    float y = 0.0f;
    int phase = 0;  // 0 attack, 1 decay, 2 release (StripVoice's `released` is phase == 2)

    // A new voice: knobs 0..127, and the attack of attackIndex.
    void noteOn(int attackKnob, int decayKnob, int releaseKnob, int softAttack = kNoSoftAttack, int keyByte = 127) {
        rec[0] = {1.0f, adr_tables::kAttackB[attackIndex(attackKnob, softAttack, keyByte) + 64], 0.0f};
        rec[1] = {decayCoeff(rateIndexForKnob(decayKnob)), 0.0f, decayKnob >= 127 ? kHoldEnd : kDecayEnd};
        rec[2] = {decayCoeff(rateIndexForKnob(releaseKnob)), 0.0f, 0.0f};
        y = 0.0f;
        phase = 0;
    }

    // One pass: the gate going off moves the chain to its release record once. Returns the level.
    float pass(bool gate) {
        if (!gate) phase = 2;
        AdrAction action;
        y = adrStep(y, rec[phase], action);
        if (action == AdrAction::Link && phase == 0) phase = 1;
        return y;
    }
};

using FilterAdr = AmpAdr;

}  // namespace nordvst::synth
