#pragma once
// MOD 2, one layer's unit: the 0-127 laws and the host rate, behind
// prepare / set / processBlock. The cadence is the rack's.
//
// Ported from nd-matrix-1 crates/nord-core/src/fx/fw_mod2_law_stage.rs
// (PolyForm Noncommercial 1.0.0). Wired: every kFx2Type, 0 to 11:
// PHAS, FLANG, CHOR, VIBE, ENS and SPIN with their variations (phas0.h,
// phas1.h, flang.h, chorus.h, vibe.h, ens.h, spin.h). Switched off, the unit
// passes the signal through. CHOR and VIBE come from nd-matrix-1 stages of
// their own, with closed-form laws (chorus.h, vibe.h), not tables.
//
// What the laws are (nd-matrix-1's provenance): the instance row and the type
// words come from the FX image and the ARM's capture; kFx2Amt and kFx2Rate are
// words captured at 44 knots, VERIFIED at the knots and linear between them
// (EMPIRICAL, under 0.7 % of the range). A word both write is a joint law
// (PHAS 0's c[-28], bilinear in the rate, VERIFIED to 1.3e-7) or the product
// A(amount) R(rate) / R(64) (FLANG's c[-16], VERIFIED to 1e-7). FLANG's c[-15]
// is -100 - c[-16] (VERIFIED at every sample).
//
// The rate: the routines' words are per DSP frame at 43 402.34375 Hz. Like
// nd-matrix-1, only the phase increments and the delays are rescaled to the
// host rate, so an LFO keeps its period and a delay its length in seconds; the
// filter coefficients are used as they are. ENS and SPIN list no words to
// rescale (nd-matrix-1 neither): their delays, and SPIN's rotor speed, are per
// DSP frame at any host rate.
// FLANG's ring grows with the host rate so that its rescaled delays still fit
// (up to kMaxHostRateHz), and so does VIBE's, whose tap is rescaled too, once
// the tap no longer fits in the firmware's ring.

#include "fx/chorus.h"
#include "fx/ens.h"
#include "fx/flang.h"
#include "fx/mod2_tables.h"
#include "fx/phas0.h"
#include "fx/phas1.h"
#include "fx/spin.h"
#include "fx/vibe.h"
#include "fx/sharc.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <iterator>

namespace nordvst::fx {

class Mod2 {
public:
    // The kFx2Type of the panel's type list (PHAS, FLANG, CHOR, VIBE, ENS, SPIN)
    // at `index`, its VARIATION the next one up.
    static constexpr int type(int index, bool variation) { return 2 * index + (variation ? 1 : 0); }

    static constexpr double kFirmwareRateHz = sharc::kFirmwareRateHz;
    static constexpr int kPhaser = 0;          // kFx2Type of PHAS; its variation is 1
    static constexpr int kFlanger = 2;         // kFx2Type of FLANG; its variation is 3
    static constexpr int kVibe = 6;            // kFx2Type of VIBE; its variation is 7
    static constexpr int kBlockFrames = 4;     // frames per call of a routine
    static constexpr double kMaxHostRateHz = 384000.0;

    // Allocation free; call before audio, and again when the host rate changes.
    void prepare(double hostRate);

    // ON, kFx2Type and the RATE / AMOUNT knobs, 0..127. Switching on, or to
    // another type, starts the routine afresh from its row; RATE and AMOUNT
    // alone only rewrite their words.
    void set(bool on, int type, int rate, int amount);

    // One call of the routine on kBlockFrames stereo frames, [l0, r0, l1, r1,
    // ...], in place. Off, or on a type not wired, it leaves them as they are.
    void processBlock(float* frames);

    const std::uint32_t* context() const { return context_; }

private:
    bool running() const {
        return on_ && type_ >= 0 && type_ < int(std::size(mod2_tables::kTypes)) &&
               mod2_tables::kTypes[type_].routine != mod2_tables::Routine::None;
    }
    std::uint32_t& word(int offset) { return context_[sharc::kOrigin + offset]; }
    // The word an address in the context points at: the context's own words or
    // the ring's, where the rows put them (mod2_tables.h).
    std::uint32_t* at(std::uint32_t address) {
        const std::uint32_t k = address - (mod2_tables::kContextAddress - sharc::kOrigin);
        if (k < std::uint32_t(sharc::kContextWords)) return &context_[k];
        assert(address - mod2_tables::kRingAddress < std::size(ring_));
        return &ring_[address - mod2_tables::kRingAddress];
    }
    void build();
    void applyLaws();

    // FLANG's longest delay is under 170 DSP frames, the firmware ring 512: a ring
    // of kFlangRingWords times ceil(fs / F) holds it at any host rate up to the maximum.
    static constexpr std::uint32_t kRingFactor = std::uint32_t(kMaxHostRateHz / kFirmwareRateHz) + 1;

    double phaseScale_ = kFirmwareRateHz / 48000.0;
    std::uint32_t ringWords_ = kFlangRingWords * 2;   // at 48 kHz, as phaseScale_
    bool on_ = false;
    int type_ = kPhaser, rate_ = 64, amount_ = 64;
    std::uint32_t context_[sharc::kContextWords] = {};
    // The memory the routines address from kRingAddress on: FLANG's ring, grown
    // for the host rate; VIBE's, the firmware's while its tap's reads fit and
    // grown past it (vibeRingWords), with the words it reads past the end;
    // ENS's two rings; or SPIN's two (the second at kRing2Address).
    std::uint32_t ring_[kFlangRingWords * kRingFactor + kVibeReadPast] = {};
    static_assert(kEnsMemoryWords <= kFlangRingWords * kRingFactor);
    static_assert(kSpinMemoryWords <= kFlangRingWords * kRingFactor);
    static_assert(mod2_tables::kRing2Address - mod2_tables::kRingAddress + kSpinEchoMemoryWords <=
                  kFlangRingWords * kRingFactor);
};

namespace mod2_detail {

namespace t = mod2_tables;
using sharc::f;
using sharc::w;

// A law at v: linear between the neighbouring knots, exact at them.
inline float knotValue(const std::uint32_t* words, bool isFloat, std::uint32_t v) {
    v = std::min<std::uint32_t>(v, 127);
    constexpr int n = int(std::size(t::kKnots));
    int k = 0;
    for (int i = 0; i < n; ++i)
        if (t::kKnots[i] <= v) k = i;
    k = std::min(k, n - 2);
    const std::uint32_t x0 = t::kKnots[k], x1 = t::kKnots[k + 1];
    const float s = float(v - x0) / float(x1 - x0);
    const float a = isFloat ? f(words[k]) : float(std::int32_t(words[k]));
    const float b = isFloat ? f(words[k + 1]) : float(std::int32_t(words[k + 1]));
    return a + (b - a) * s;
}

inline std::uint32_t toWord(bool isFloat, float x) {
    return isFloat ? w(x) : std::uint32_t(std::int32_t(std::round(x)));
}

} // namespace mod2_detail

inline void Mod2::prepare(double hostRate) {
    assert(hostRate <= kMaxHostRateHz);
    phaseScale_ = kFirmwareRateHz / double(float(hostRate));
    ringWords_ = kFlangRingWords * std::min(std::uint32_t(std::ceil(1.0 / phaseScale_)), kRingFactor);
    if (running()) build();
}

inline void Mod2::set(bool on, int type, int rate, int amount) {
    rate = std::clamp(rate, 0, 127);
    amount = std::clamp(amount, 0, 127);
    if (on == on_ && type == type_ && rate == rate_ && amount == amount_) return;   // set every block
    const bool restart = (on && !on_) || type != type_;
    on_ = on;
    type_ = type;
    rate_ = rate;
    amount_ = amount;
    if (!running()) return;
    if (restart)
        build();
    else
        applyLaws();
}

inline void Mod2::build() {
    const auto& type = mod2_tables::kTypes[type_];
    std::fill(std::begin(context_), std::end(context_), 0u);
    std::fill(std::begin(ring_), std::end(ring_), 0u);
    for (const auto& r : type.row) word(r.offset) = r.word;
    for (const auto& r : type.words) word(r.offset) = r.word;
    using R = mod2_tables::Routine;
    const bool variation = type.routine == R::ChorusVariation;
    switch (type.routine) {   // the stages that build their rows in code
    case R::ChorusSoft:
    case R::ChorusVariation: chorusBase(&word(0), variation, phaseScale_); break;
    case R::Vibe: vibeBase(&word(0), phaseScale_); break;
    default: break;
    }
    applyLaws();
    if (type.routine == R::ChorusSoft || variation) chorusSettle(&word(0), variation);
}

inline void Mod2::applyLaws() {
    using namespace mod2_detail;
    const auto& type = t::kTypes[type_];
    switch (type.routine) {   // the routines with closed-form laws
    case t::Routine::Vibe: vibeLaws(&word(0), rate_, amount_, phaseScale_); return;
    case t::Routine::ChorusSoft:
    case t::Routine::ChorusVariation:
        chorusLaws(&word(0), type.routine == t::Routine::ChorusVariation, rate_, amount_, phaseScale_);
        return;
    default: break;
    }
    const auto rate = std::uint32_t(rate_), amount = std::uint32_t(amount_);
    auto find = [](auto laws, int offset) {
        const auto it = std::find_if(laws.begin(), laws.end(), [offset](const auto& l) { return l.offset == offset; });
        return it == laws.end() ? nullptr : &*it;
    };
    for (const auto& l : type.amount) {
        if (find(type.joint, l.offset)) continue;
        float x = knotValue(l.words, l.isFloat, amount);
        // A word both laws write without a joint law: A(amount) R(rate) / R(64).
        if (const auto* r = find(type.rate, l.offset)) {
            const float r64 = knotValue(r->words, r->isFloat, 64);
            x = x * knotValue(r->words, r->isFloat, rate) / (r64 != 0.0f ? r64 : 1.0f);
        }
        word(l.offset) = toWord(l.isFloat, x);
    }
    for (const auto& l : type.rate)
        if (!find(type.amount, l.offset))
            word(l.offset) = toWord(l.isFloat, knotValue(l.words, l.isFloat, rate));
    for (const auto& j : type.joint) {
        const float f0 = knotValue(j.rate0, true, amount);
        const float f1 = knotValue(j.rate127, true, amount);
        word(j.offset) = w(f0 + (f1 - f0) * float(rate) / 127.0f);
    }
    // FLANG's centre and swing add up to a constant.
    if (type.routine == t::Routine::Flang) word(-15) = w(-100.0f - f(word(-16)));
    // Phase increments are per call of four frames, delays in DSP frames:
    // rescaled to the host rate.
    for (const int offset : type.phase) {
        auto& increment = word(offset);
        increment = std::uint32_t(std::int32_t(std::round(double(std::int32_t(increment)) * phaseScale_)));
    }
    for (const int offset : type.delay)
        word(offset) = w(float(double(f(word(offset))) * (1.0 / phaseScale_)));
}

inline void Mod2::processBlock(float* frames) {
    if (!running()) return;
    using R = mod2_tables::Routine;
    std::uint32_t* c = &word(0);
    switch (mod2_tables::kTypes[type_].routine) {
    case R::Phas0: phas0(c, {at(word(-31)), mod2_tables::kPhasTable}, frames, kBlockFrames); break;
    case R::Phas1: phas1(c, at(word(-29)), frames, kBlockFrames); break;
    case R::Flang: flang(c, at(word(-17)), ring_, mod2_tables::kRingAddress, ringWords_, frames, kBlockFrames); break;
    case R::Ens: ens(c, at(word(-5)), mod2_tables::kEnsTable, ring_, mod2_tables::kRingAddress, frames, kBlockFrames); break;
    case R::Spin: spin(c, at(word(-8)), ring_, mod2_tables::kRingAddress, frames, kBlockFrames); break;
    case R::Vibe:
        vibe(c, at(word(-22)), ring_, mod2_tables::kRingAddress, vibeRingWords(word(-32), ringWords_), frames,
             kBlockFrames);
        break;
    case R::ChorusSoft: chorusSoft(c, at(word(-22)), ring_, mod2_tables::kRingAddress, frames, kBlockFrames); break;
    case R::ChorusVariation:
        chorusVariation(c, at(word(-22)), ring_, mod2_tables::kRingAddress, frames, kBlockFrames);
        break;
    case R::None: break;
    }
}

} // namespace nordvst::fx
