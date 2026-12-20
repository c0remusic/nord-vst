#pragma once
// The Nord Wave 2 envelopes: the record chains of the OS v1.24 voice core (image 1 core 1),
// stepped once per pass, written as direct C++ (wave2-port tickets 11, 12, 13). AdsrEnv is the
// amp envelope and, with a ceiling of 1, the second envelope; AdEnv is the third envelope in its
// default mode. What follows is the amp envelope; the other two are described above their class.
//
// Read in the oracle (nd-matrix-1's sharc-org running the Wave 2 voice core, fed with the words
// the booted Wave 2 ARM writes; docs/research/wave2-firmware.md 2.2.5 .. 2.2.7):
//
// - the step, in the voice core's pass body (pc 0x126741..0x126767): the Stage 4's ADR step
//   (adr.h adrStep: y' = y a + b in the 40-bit register model, truncating store; clamp to the
//   record's threshold, to 0 under a negative one), except that the attack stops at a ceiling
//   that is not always 1, and the gain the voice applies is the level clipped to 1 (times the
//   fast attack's boost, below);
// - the records, refreshed per slot at 0x126608..0x126689 and at the key on (0x120300):
//   attack {1, attack table[index], 0} linking to decay, decay {decay table[index], 0, sustain},
//   release {decay table[index], 0, 0}, idle {0.98, -0.0005, 0}; index = the CC value - 64,
//   clipped to -64..64 (the word the ARM writes is (v - 64) << 24, the core clips it to
//   +-0x40000000 and takes bits 24..31);
// - the ceiling, set at the key on (0x1205B8..0x1205D2): a table of the image at 0xC0B78
//   (4.0 down to 1.2, then 1.0) at clip(attack + decay - 8, -8, 8), the two indexes being the
//   words' top bytes plus 64; above 1 the level holds the gain at 1 (ticket 10).
//
// The decay / release table is the Stage 4's (adr_tables.h kDecayBits, 129 of 129 words equal);
// the attack tables below are the image's words (0xC08EB, fast attack 0xC096C); the Stage 4's
// kAttackB (6 significant digits) differs from them in the last bits at 65 of 128 indexes.
//
// - the sustain (ticket 12): the ARM's word x = v / 127 - 0.5 (float32) is smoothed once per pass
//   into y = y 0.995 + x 0.005 (0x125662, 40-bit register, truncating store; y = 0 at boot), and
//   the decay record's threshold is clip(y + mod, -0.5, 0.5) + 0.5 (0x1262B1..0x1262FB), both
//   before the envelope step of the same pass.
//
// - the fast attack (TRANSIENT; CC 81 >= 64 makes the ARM write DM(0xC1B31) = 1, message 0x17;
//   ticket 64): the key on reads the attack from the table at 0xC09AC (kAttackFastBits) and, at
//   0x120620..0x120652, arms a gain boost from a = the attack word as a float + 0.5 (CC / 128):
//   x = (1 - clip(5 a, 0, 1))^2, or 0 without the fast attack; a count 5 x + 1 (DM(0xC17BC)), a
//   cap 1.5 x + 1 (DM(0xC17C2)) and the boost itself 1.5 x + 1 (DM(0xC17BE)); with the fast
//   attack the count's step is -0.015 (DM(0xC17C0)). The gain is the clipped level times the boost
//   (0x12675E..0x126764), then each pass (0x12677C..0x1267BC) the count steps, floored at 1, and
//   the boost becomes min(count, cap): attack CC 0 holds a 2.5 boost for 234 passes, then ramps it
//   to 1 in 100; attack CC 26 and up get none.
//
// - the key-on start (ticket 67; listing 0x1205ED..0x12067F, run): with the start flag set
//   (DM(0xC20BA) amp, DM(0xC20BB) second envelope) and the attack word that of CC 0, the key on
//   sets the level to 0.9 (amp) or 1 (second envelope); the ARM writes the flag 1 at a rebuild of
//   oscillator type 0 and of type 49 unless SKIP ATK holds in bank 4 (w2_routine.h
//   keyOnStartFlag), 0 at the boot and for every other type.
//
// VERIFIED: level and gain word for word against the oracle at 65 cases (attack, decay, release
// at 0, 16, ..., 112, 127, sustain at 0, 32, ..., 127, decay x sustain, three sustain changes
// with the key held, the fast attack alone and at each attack value; tests/w2_env_test.cpp on
// docs/research/data/wave2/env-amp.json; and the start flag at each attack value and with the
// fast attack, ticket 67), every pass from the boot's first, note 60, velocity 100, slot 0.
// NOT PORTED: the modulation terms the core adds to each index, to the ceiling sum, to the boost's
// attack term and to the smoothed sustain (0 for this note and slot; velocity or key tracking, not
// read); a second gain factor DM(0xC16E0) (0x126764), 1 in every golden. The key on's records,
// ceiling and boost are written under one flag (R8 > 0), set in every run; what clears it is not
// read. Rate: one step per pass, 4 frames at 2F (wave2-firmware.md 2.2.79).
// Key timing (run): a key on takes effect after the step of its pass, a key off before it.

#include "fx/sharc.h"
#include "synth/adr.h"
#include "synth/adr_tables.h"

#include <algorithm>
#include <bit>
#include <cstdint>

namespace nordvst::synth::w2 {

inline constexpr std::uint32_t kAttackBits[129] = {
    0x3dbcbf3fu, 0x3d9b0a10u, 0x3d7fe87du, 0x3d542767u, 0x3d30a333u, 0x3d13abe1u, 0x3cf7e188u, 0x3cd0d433u,
    0x3cb0902bu, 0x3c95cc65u, 0x3c7f0650u, 0x3c59c65au, 0x3c3a88fdu, 0x3c203f45u, 0x3c0a0dd5u, 0x3bee84d8u,
    0x3bce96e6u, 0x3bb3636fu, 0x3b9c26a7u, 0x3b883ed3u, 0x3b6e4c79u, 0x3b50dba5u, 0x3b377247u, 0x3b2175dbu,
    0x3b0e6533u, 0x3afba67fu, 0x3adec923u, 0x3ac597a4u, 0x3aaf8f7au, 0x3a9c4092u, 0x3a8b4d50u, 0x3a78c853u,
    0x3a5e8155u, 0x3a474edeu, 0x3a32cc45u, 0x3a20a1a0u, 0x3a1083c6u, 0x3a023249u, 0x39eae840u, 0x39d43099u,
    0x39bfea66u, 0x39adcbd5u, 0x399d947au, 0x398f0bf7u, 0x398200a0u, 0x396c8f09u, 0x395778cdu, 0x394478c0u,
    0x39335684u, 0x3923dc68u, 0x3915df7au, 0x39093776u, 0x38fb7d8fu, 0x38e6b52bu, 0x38d3cff6u, 0x38c2a85bu,
    0x38b308abu, 0x38a4d0afu, 0x3897dad2u, 0x388c06deu, 0x388139fcu, 0x386eb2a5u, 0x385c9ed1u, 0x384c1846u,
    0x383cf411u, 0x382f073fu, 0x38224712u, 0x38168898u, 0x380bc113u, 0x3801db0cu, 0x37f16c94u, 0x37e09023u,
    0x37d10b4au, 0x37c2b318u, 0x37b5878bu, 0x37a94838u, 0x379df51du, 0x379378c3u, 0x3789d328u, 0x3780d959u,
    0x3770ebbau, 0x37617c5cu, 0x375339a3u, 0x3745cdaau, 0x37396363u, 0x372dfacfu, 0x37233e08u, 0x37192d0du,
    0x370ff2d1u, 0x3707396fu, 0x36fe57b4u, 0x36ef3e3bu, 0x36e12676u, 0x36d3ba7cu, 0x36c7a61cu, 0x36bbe7a2u,
    0x36b12adau, 0x36a719dfu, 0x369db4b1u, 0x3694fb4fu, 0x368c97d3u, 0x3684e024u, 0x367afcb5u, 0x366d90bcu,
    0x3660d08fu, 0x3654bc2fu, 0x3649539bu, 0x363e96d4u, 0x363485d9u, 0x362b20aau, 0x3621bb7cu, 0x3619ade6u,
    0x3611a050u, 0x360a3e87u, 0x3603888bu, 0x35f9a51du, 0x35ed90bcu, 0x35e17c5cu, 0x35d567fbu, 0x35cc02cdu,
    0x35c14605u, 0x35b7e0d7u, 0x35afd341u, 0x35a66e13u, 0x359e607du, 0x3597aa81u, 0x358f9cebu, 0x3588e6eeu,
    0x358637bdu,
};
inline constexpr std::uint32_t kAttackFastBits[129] = {
    0x3dbcbf3fu, 0x3dbcbf3fu, 0x3dbcbf3fu, 0x3dbcbf3fu, 0x3dbcbf3fu, 0x3dbcbf3fu, 0x3dbcbf3fu, 0x3dbcbf3fu,
    0x3dbcbf3fu, 0x3dbcbf3fu, 0x3dbcbf3fu, 0x3dbcbf3fu, 0x3dbcbf3fu, 0x3dbcbf3fu, 0x3dbcbf3fu, 0x3dbcbf3fu,
    0x3dbcbf3fu, 0x3dbcbf3fu, 0x3dbcbf3fu, 0x3dbcbf3fu, 0x3dbcbf3fu, 0x3dbcbf3fu, 0x3dbcbf3fu, 0x3dbcbf3fu,
    0x3dbcbf3fu, 0x3dbcbf3fu, 0x3d948747u, 0x3d6adf59u, 0x3d3a8a88u, 0x3d14c915u, 0x3ceffedbu, 0x3cc28ebbu,
    0x3c9e4a83u, 0x3c813a01u, 0x3c54ab12u, 0x3c2feb34u, 0x3c11f31cu, 0x3bf2db29u, 0x3bcb307fu, 0x3baae5dcu,
    0x3b9017bau, 0x3b738f03u, 0x3b4ea89au, 0x3b304227u, 0x3b16a4f2u, 0x3b0102f4u, 0x3add9318u, 0x3abf3c96u,
    0x3aa55996u, 0x3a8f3694u, 0x3a7887e6u, 0x3a58b4e2u, 0x3a3d4092u, 0x3a2585e1u, 0x3a10fb3au, 0x39feff79u,
    0x39e0a445u, 0x39c62797u, 0x39af048fu, 0x399b103cu, 0x3989a6ddu, 0x3974acbau, 0x3959b1e2u, 0x39422a31u,
    0x392d8762u, 0x391b408du, 0x390b0a8au, 0x38f97f88u, 0x38e05514u, 0x38c9e9eeu, 0x38b5e2d0u, 0x38a40f69u,
    0x389454e1u, 0x388637bdu, 0x38730f56u, 0x385c53a8u, 0x384826f5u, 0x3835fda8u, 0x38259753u, 0x3816c904u,
    0x380992bbu, 0x37fb3d22u, 0x37e598a0u, 0x37d1f784u, 0x37c059ccu, 0x37b0541bu, 0x37a1bb7cu, 0x37947a75u,
    0x37887b8fu, 0x377b27a9u, 0x37675b99u, 0x37551215u, 0x37447611u, 0x37355c98u, 0x37279ab9u, 0x371ada8cu,
    0x370f4705u, 0x3704b530u, 0x36f5f438u, 0x36e42b8eu, 0x36d36496u, 0x36c4a104u, 0x36b6893eu, 0x36a9c911u,
    0x369db4b1u, 0x3692f7e9u, 0x3688e6eeu, 0x367f0380u, 0x366e3c89u, 0x365e215du, 0x364f5dcbu, 0x3641f1d2u,
    0x363531a5u, 0x3629c911u, 0x361f0c4au, 0x3614fb4fu, 0x360b9620u, 0x3602dcbeu, 0x35f59e52u, 0x35e58327u,
    0x35d8172du, 0x35caab34u, 0x35be96d4u, 0x35b28273u, 0x35a91d45u, 0x359e607du, 0x3594fb4fu, 0x358cedb9u,
    0x358637bdu,
};
inline constexpr std::uint32_t kCeilingBits[17] = {
    0x40800000u, 0x40733333u, 0x40666666u, 0x40599999u, 0x404cccccu, 0x40400000u, 0x40333333u, 0x40266666u,
    0x40199999u, 0x400cccccu, 0x40000000u, 0x3fe66666u, 0x3fccccccu, 0x3fb33333u, 0x3f999999u, 0x3f800000u,
    0x3f800000u,
};

// The rate index of a CC value 0..127: the word (v - 64) << 24 clipped to +-0x40000000, bits 24..31.
inline int rateIndex(int cc) { return std::clamp(std::clamp(cc, 0, 127) - 64, -64, 64); }

// The attack ceiling: kCeilingBits at clip(attack index + decay index + 120 wrapped to a signed
// byte's range of words, +-8); computed on the words as the core does (int32 sum, then clip).
inline float ceilingFor(int attackCc, int decayCc) {
    const auto word = [](int cc) { return std::int32_t(std::uint32_t(std::clamp(cc, 0, 127) - 64) << 24); };
    const std::int32_t sum = std::int32_t(std::uint32_t(word(attackCc)) + std::uint32_t(word(decayCc)) + 0x78000000u);
    const int index = std::clamp(sum, -0x08000000, 0x08000000) >> 24;
    return fx::sharc::f(kCeilingBits[index + 8]);
}

// The sustain word the ARM writes for a CC value: v / 127 rounded to float32, then - 0.5 in float32.
inline float sustainWord(int cc) { return float(std::clamp(cc, 0, 127)) / 127.0f - 0.5f; }

struct AdsrSettings {
    int attack = 0, decay = 64, sustain = 127, release = 0;  // CC values (the boot's: 0, 64, 127, 0)
    bool fastAttack = false;  // the amp's only: the second envelope never reads DM(0xC1B31)
    bool startFlag = false;   // DM(0xC20BA) amp, DM(0xC20BB) second envelope (ticket 67)
};

// The second envelope (ticket 13; CC 52 / 53 / 54 / 55, words DM(0xC1B25..0xC1B27) and sustain
// DM(0xC1CF7), level DM(0xC179E), stage DM(0xC17A0), records 0xC1488..0xC1493) is this chain with
// one difference that shows: its attack stops at 1 (F0 in its step 0x12676B..0x12678E, no
// ceiling table). Two more read there change no level and are not modelled: the threshold is a
// floor (MAX, the same as the amp's clamp for a threshold >= 0), and before its first note it
// sits on its release record, not on an idle one (level 0 either way). Its sustain is element 7
// of the smoothing loop (DM(0xC1B19)). What it modulates is not read here.
class AdsrEnv {
public:
    enum class Stage { Idle, Attack, Decay, Release };

    // ceilingTable: the amp envelope's attack ceiling (ceilingFor); false: the second envelope's 1.
    explicit AdsrEnv(bool ceilingTable = true) : ceilingTable_(ceilingTable) {}

    void set(const AdsrSettings& s) {
        attackB_ = fx::sharc::f((s.fastAttack ? kAttackFastBits : kAttackBits)[rateIndex(s.attack) + 64]);
        decayA_ = fx::sharc::f(adr_tables::kDecayBits[rateIndex(s.decay) + 64]);
        releaseA_ = fx::sharc::f(adr_tables::kDecayBits[rateIndex(s.release) + 64]);
        sustainTarget_ = sustainWord(s.sustain);
        ceiling_ = ceilingTable_ ? ceilingFor(s.attack, s.decay) : 1.0f;
        attackIndex_ = rateIndex(s.attack);
        fastAttack_ = s.fastAttack;
        startFlag_ = s.startFlag;
    }
    void noteOn() {
        stage_ = Stage::Attack;
        // the fast attack's boost (0x120620..0x120652; all of it exact in float32)
        const double a = (attackIndex_ + 64) / 128.0;  // the attack word as a float + 0.5
        const double t = 1.0 - std::min(5.0 * a, 1.0);
        const double x = fastAttack_ ? t * t : 0.0;
        boostCount_ = float(5.0 * x + 1.0);
        boost_ = boostCap_ = float(1.5 * x + 1.0);
        if (fastAttack_) boostStep_ = kBoostStep;
        // the start: the listing's else (level 0) is left to the voice's startAt, not modelled
        if (startFlag_ && attackIndex_ == -64) {
            level_ = ceilingTable_ ? kStartAmp : 1.0f;
            register_ = level_;
        }
    }
    void noteOff() { stage_ = Stage::Release; }
    // The sustain alone, as the ARM's word moves it under a held key (the other words are the key
    // on's); and the level a voice of the plugin's starts from (analog_voice.h), not the oracle's.
    void setSustain(int cc) { sustainTarget_ = sustainWord(cc); }
    // The smoothed sustain at its word, where a core that has run since its boot holds it.
    void settleSustain() { sustain_ = sustainTarget_; }
    void startAt(float level) { level_ = gain_ = level; register_ = level; }

    // One pass: the sustain smoothed, then the level's new word; gain() is then the gain the
    // voice applies.
    float step() {
        using adr_detail::round32;
        using adr_detail::storeF32;
        sustain_ = storeF32(round32(round32(double(sustain_) * double(kSmoothKeep)) +
                                    round32(double(sustainTarget_) * double(kSmoothTake))));
        const float threshold = storeF32(round32(std::clamp(double(sustain_), -0.5, 0.5) + 0.5));
        float a = 1.0f, b = 0.0f, thr = 0.0f;
        switch (stage_) {
            case Stage::Idle: a = kIdleA, b = kIdleB; break;
            case Stage::Attack: b = attackB_; break;
            case Stage::Decay: a = decayA_, thr = threshold; break;
            case Stage::Release: a = releaseA_; break;
        }
        double out = round32(round32(double(level_) * double(a)) + double(b));
        if (out < double(thr)) {
            out = thr;
            if (thr < 0.0f) out = 0.0;
        }
        if (out > double(ceiling_)) {
            out = ceiling_;
            if (stage_ == Stage::Attack) stage_ = Stage::Decay;
        }
        register_ = out;
        level_ = adr_detail::storeF32(out);
        gain_ = storeF32(round32(std::min(out, 1.0) * double(boost_)));
        boostCount_ = storeF32(std::max(round32(double(boostCount_) + double(boostStep_)), 1.0));
        boost_ = std::min(boostCount_, boostCap_);
        return level_;
    }

    float level() const { return level_; }
    double levelRegister() const { return register_; }  // the last step's level before its store
    float gain() const { return gain_; }
    Stage stage() const { return stage_; }

private:
    static constexpr float kIdleA = std::bit_cast<float>(0x3f7ae147u);  // 0.98, DM(0xC1480)
    static constexpr float kIdleB = std::bit_cast<float>(0xba03126eu);  // -0.0005
    static constexpr float kSmoothKeep = std::bit_cast<float>(0x3f7eb852u);  // 0.995, 0x12562C
    static constexpr float kSmoothTake = std::bit_cast<float>(0x3ba3d70au);  // 0.005, 0x12562F
    static constexpr float kBoostStep = std::bit_cast<float>(0xbc75c28fu);  // -0.015, 0x12064F
    bool ceilingTable_;
    int attackIndex_ = -64;
    bool fastAttack_ = false, startFlag_ = false;
    static constexpr float kStartAmp = std::bit_cast<float>(0x3f666666u);  // 0.9, the amp's start
    float boost_ = 1, boostCount_ = 1, boostCap_ = 1, boostStep_ = 0;  // DM(0xC17BE / BC / C2 / C0)
    float attackB_ = 0, decayA_ = 0, releaseA_ = 0, ceiling_ = 1;
    float sustainTarget_ = 0.5f, sustain_ = 0;  // the ARM's word; its smoothed copy, 0 at boot
    float level_ = 0, gain_ = 0;
    double register_ = 0;
    Stage stage_ = Stage::Idle;
};

// The third envelope (tickets 13, 14; CC 42 / 43 / 48, words DM(0xC1B28..0xC1B2A), level
// DM(0xC17AE), stage DM(0xC17B0), records 0xC1494 attack {1, attack table[index]} and 0xC1496
// decay {decay table[index], 0}). Default mode: attack, then decay to 0 whether the key is held or
// not. Hold mode (CC 46 >= 64, word DM(0xC1B34) = 1): attack, held at 1 while the key is, decay
// from the key off.
// - the step (0x126791..0x1267AC): y' = y a + b in the 40-bit register, no threshold; over 1,
//   1 and the next record DM(0xC17A8), copied at the key on (0x120458) from DM(0xC17A6) (the
//   decay record) or, when DM(0xC1B34) > 0, from DM(0xC17A4) (the attack record itself): so a
//   mode change takes effect at the next key on (listing; no golden changes it mid-note);
// - the key on (0x120611..0x12067F): the level is set to 1 when the attack word is that of CC 0
//   (float(word) + mod + 0.5 <= 0), else to 0; a key off moves to the decay (run); release (CC 48)
//   and the CC 60 word DM(0xC1CF1) change nothing in either mode (run).
// The boot's words: attack CC 0, decay CC 59 (0xFB000000), release CC 0, mode 0.
struct AdSettings {
    int attack = 0, decay = 59;  // CC values
    bool hold = false;           // CC 46 >= 64
};

class AdEnv {
public:
    enum class Stage { Attack, Decay };

    void set(const AdSettings& s) {
        attackCc_ = std::clamp(s.attack, 0, 127);
        attackB_ = fx::sharc::f(kAttackBits[rateIndex(s.attack) + 64]);
        decayA_ = fx::sharc::f(adr_tables::kDecayBits[rateIndex(s.decay) + 64]);
        holdSetting_ = s.hold;
    }
    void noteOn() {
        stage_ = Stage::Attack;
        level_ = attackCc_ == 0 ? 1.0f : 0.0f;
        hold_ = holdSetting_;
    }
    void noteOff() { stage_ = Stage::Decay; }

    float step() {
        using adr_detail::round32;
        const bool attack = stage_ == Stage::Attack;
        double out = round32(round32(double(level_) * (attack ? 1.0 : double(decayA_))) + (attack ? double(attackB_) : 0.0));
        if (out > 1.0) {
            out = 1.0;
            if (!hold_) stage_ = Stage::Decay;
        }
        register_ = out;
        level_ = adr_detail::storeF32(out);
        return level_;
    }

    float level() const { return level_; }
    double levelRegister() const { return register_; }  // the last step's level before its store
    Stage stage() const { return stage_; }

private:
    bool holdSetting_ = false, hold_ = false;  // the setting; the mode latched at the key on
    int attackCc_ = 0;
    float attackB_ = 0, decayA_ = 0, level_ = 0;
    double register_ = 0;
    Stage stage_ = Stage::Decay;  // the boot's: the decay record, level 0
};

// The amount stage of the second and third envelopes (ticket 15): what they send on, DM(0xC17A2)
// (gain DM(0xC179A), offset DM(0xC179C)) and DM(0xC17B2) (DM(0xC17AA), DM(0xC17AC)).
// - the amount word is smoothed like the sustains (elements 9 and 8 of the smoothing loop,
//   DM(0xC1B1B) and DM(0xC1B1A)), from 1 at boot; gain = the smoothed amount clipped to +-1;
// - offset = gain * (gain < 0 ? negative depth : positive depth): second envelope 0 / -1, image
//   constants DM(0xC1B1F) / DM(0xC1B21) that no ARM message writes, so an inverted amount swings
//   from |gain| down; third envelope DM(0xC1B1E) / DM(0xC1B20), 0 / 0 at boot, 0 / -1 after
//   CC 44 = 64, -1 / -1 after CC 46 >= 64 (run; their full CC maps are not read here);
// - out = gain * the step's 40-bit level + offset, each rounded to the register, then stored;
//   zeros keep their sign all the way (a -1 gain on level 0 stores -0, 0x80000000);
// - the second envelope's gain and offset stay 0 (signed: -0 when inverted, which then takes the
//   positive depth) until the pass after its first key on; the
//   third's from pass 2 of the boot (not modelled: the goldens start at pass 2496).
// The amount modulation and scale words (DM(0xC2A2C), DM(0xC2A2E)) are 0 and 1 in every capture
// and are not modelled.
// The ARM's amount words: CC 62 f32(v / 127), negated by CC 57 >= 64 (DM(0xC1C0B) = 0x80000000);
// CC 45 k / 60, k = round((v - 64) * 60 / 63.5), whose float bits follow no formula (35 of 128):
// both copied from the ARM's writes, one sweep per CC.
inline constexpr std::uint32_t kAmount2Bits[128] = {
    0x00000000u, 0x3c010204u, 0x3c810204u, 0x3cc18306u, 0x3d010204u, 0x3d214285u, 0x3d418306u, 0x3d61c387u,
    0x3d810204u, 0x3d912244u, 0x3da14285u, 0x3db162c6u, 0x3dc18306u, 0x3dd1a346u, 0x3de1c387u, 0x3df1e3c8u,
    0x3e010204u, 0x3e091224u, 0x3e112244u, 0x3e193265u, 0x3e214285u, 0x3e2952a5u, 0x3e3162c6u, 0x3e3972e6u,
    0x3e418306u, 0x3e499326u, 0x3e51a346u, 0x3e59b367u, 0x3e61c387u, 0x3e69d3a7u, 0x3e71e3c8u, 0x3e79f3e8u,
    0x3e810204u, 0x3e850a14u, 0x3e891224u, 0x3e8d1a34u, 0x3e912244u, 0x3e952a55u, 0x3e993265u, 0x3e9d3a75u,
    0x3ea14285u, 0x3ea54a95u, 0x3ea952a5u, 0x3ead5ab5u, 0x3eb162c6u, 0x3eb56ad6u, 0x3eb972e6u, 0x3ebd7af6u,
    0x3ec18306u, 0x3ec58b16u, 0x3ec99326u, 0x3ecd9b36u, 0x3ed1a346u, 0x3ed5ab57u, 0x3ed9b367u, 0x3eddbb77u,
    0x3ee1c387u, 0x3ee5cb97u, 0x3ee9d3a7u, 0x3eeddbb7u, 0x3ef1e3c8u, 0x3ef5ebd8u, 0x3ef9f3e8u, 0x3efdfbf8u,
    0x3f010204u, 0x3f03060cu, 0x3f050a14u, 0x3f070e1cu, 0x3f091224u, 0x3f0b162cu, 0x3f0d1a34u, 0x3f0f1e3cu,
    0x3f112244u, 0x3f13264du, 0x3f152a55u, 0x3f172e5du, 0x3f193265u, 0x3f1b366du, 0x3f1d3a75u, 0x3f1f3e7du,
    0x3f214285u, 0x3f23468du, 0x3f254a95u, 0x3f274e9du, 0x3f2952a5u, 0x3f2b56adu, 0x3f2d5ab5u, 0x3f2f5ebdu,
    0x3f3162c6u, 0x3f3366ceu, 0x3f356ad6u, 0x3f376edeu, 0x3f3972e6u, 0x3f3b76eeu, 0x3f3d7af6u, 0x3f3f7efeu,
    0x3f418306u, 0x3f43870eu, 0x3f458b16u, 0x3f478f1eu, 0x3f499326u, 0x3f4b972eu, 0x3f4d9b36u, 0x3f4f9f3eu,
    0x3f51a346u, 0x3f53a74fu, 0x3f55ab57u, 0x3f57af5fu, 0x3f59b367u, 0x3f5bb76fu, 0x3f5dbb77u, 0x3f5fbf7fu,
    0x3f61c387u, 0x3f63c78fu, 0x3f65cb97u, 0x3f67cf9fu, 0x3f69d3a7u, 0x3f6bd7afu, 0x3f6ddbb7u, 0x3f6fdfbfu,
    0x3f71e3c8u, 0x3f73e7d0u, 0x3f75ebd8u, 0x3f77efe0u, 0x3f79f3e8u, 0x3f7bf7f0u, 0x3f7dfbf8u, 0x3f800000u,
};
inline constexpr std::uint32_t kAmount3Bits[128] = {
    0xbf800000u, 0xbf800000u, 0xbf7bbbbbu, 0xbf777777u, 0xbf733332u, 0xbf6eeef0u, 0xbf6aaaabu, 0xbf666667u,
    0xbf622222u, 0xbf5ddddeu, 0xbf599999u, 0xbf555555u, 0xbf511112u, 0xbf4cccceu, 0xbf488889u, 0xbf444444u,
    0xbf400000u, 0xbf3bbbbbu, 0xbf377777u, 0xbf377777u, 0xbf333334u, 0xbf2eeef0u, 0xbf2aaaabu, 0xbf266667u,
    0xbf222222u, 0xbf1ddddeu, 0xbf199999u, 0xbf155557u, 0xbf111112u, 0xbf0cccceu, 0xbf088889u, 0xbf044445u,
    0xbf000000u, 0xbef77777u, 0xbeeeeef2u, 0xbee66669u, 0xbedddde0u, 0xbedddde0u, 0xbed55557u, 0xbeccccceu,
    0xbec44444u, 0xbebbbbbbu, 0xbeb33336u, 0xbeaaaaadu, 0xbea22224u, 0xbe99999bu, 0xbe911112u, 0xbe888889u,
    0xbe800000u, 0xbe6eeef6u, 0xbe5ddde4u, 0xbe4cccd2u, 0xbe3bbbbfu, 0xbe2aaaadu, 0xbe19999bu, 0xbe19999bu,
    0xbe088889u, 0xbdeeeefeu, 0xbdccccdau, 0xbdaaaab5u, 0xbd888891u, 0xbd4cccdau, 0xbd088891u, 0xbc888891u,
    0x00000000u, 0x3c888851u, 0x3d088871u, 0x3d4cccb9u, 0x3d888881u, 0x3daaaaa5u, 0x3dcccccau, 0x3deeeeeeu,
    0x3e088881u, 0x3e199993u, 0x3e199993u, 0x3e2aaaa5u, 0x3e3bbbb7u, 0x3e4ccccau, 0x3e5ddddcu, 0x3e6eeeeeu,
    0x3e800000u, 0x3e888885u, 0x3e91110eu, 0x3e999997u, 0x3ea22220u, 0x3eaaaaa9u, 0x3eb33332u, 0x3ebbbbbbu,
    0x3ec44440u, 0x3ecccccau, 0x3ed55553u, 0x3edddddcu, 0x3edddddcu, 0x3ee66665u, 0x3eeeeeeeu, 0x3ef77777u,
    0x3f000000u, 0x3f044442u, 0x3f088887u, 0x3f0cccccu, 0x3f111110u, 0x3f155555u, 0x3f199999u, 0x3f1ddddeu,
    0x3f222220u, 0x3f266665u, 0x3f2aaaa9u, 0x3f2eeeeeu, 0x3f333332u, 0x3f377777u, 0x3f377777u, 0x3f3bbbbbu,
    0x3f400000u, 0x3f444442u, 0x3f488887u, 0x3f4cccccu, 0x3f511110u, 0x3f555555u, 0x3f599999u, 0x3f5ddddeu,
    0x3f622220u, 0x3f666665u, 0x3f6aaaa9u, 0x3f6eeeeeu, 0x3f733332u, 0x3f777777u, 0x3f7bbbbbu, 0x3f800000u,
};
inline float amount2Word(int cc, bool invert) {
    const std::uint32_t w = kAmount2Bits[std::clamp(cc, 0, 127)];
    return fx::sharc::f(invert ? w ^ 0x80000000u : w);
}
inline float amount3Word(int cc) { return fx::sharc::f(kAmount3Bits[std::clamp(cc, 0, 127)]); }

class EnvAmount {
public:
    // gateUntilNote: the second envelope's 0 until the pass after its first key on.
    // smoothed: the smoothed amount's start, the image's 1 (the boot's first pass) or the 0 the
    // boot's passes settle it at under its 0 word.
    explicit EnvAmount(bool gateUntilNote, float smoothed = 1.0f) : open_(!gateUntilNote), amount_(smoothed) {}

    void set(float amountWord, float positiveDepth, float negativeDepth) {
        target_ = amountWord, depthPos_ = positiveDepth, depthNeg_ = negativeDepth;
    }
    void noteOn() { open_ = true; }  // after the step of its pass, as the envelopes' key on

    // One pass, after the envelope's step: levelRegister is its levelRegister().
    float step(double levelRegister) {
        using adr_detail::round32;
        using adr_detail::storeF32;
        amount_ = storeF32(round32(round32(double(amount_) * double(kSmoothKeep)) +
                                   round32(double(target_) * double(kSmoothTake))));
        float gain = std::clamp(amount_, -1.0f, 1.0f);
        if (!open_) gain *= 0.0f;  // a signed 0: an inverted amount gives -0
        const float offset = gain * (gain < 0 ? depthNeg_ : depthPos_);  // -0 takes the positive depth
        const double out = round32(round32(double(gain) * levelRegister) + double(offset));
        return out_ = out == 0.0 ? float(out) : storeF32(out);  // the store keeps a 0's sign
    }

    float out() const { return out_; }

private:
    static constexpr float kSmoothKeep = std::bit_cast<float>(0x3f7eb852u);  // as AdsrEnv's
    static constexpr float kSmoothTake = std::bit_cast<float>(0x3ba3d70au);
    bool open_;
    // the ARM's word (0 at boot for both) and its smoothed copy (1 in the image)
    float target_ = 0, amount_ = 1, depthPos_ = 0, depthNeg_ = 0, out_ = 0;
};

}  // namespace nordvst::synth::w2
