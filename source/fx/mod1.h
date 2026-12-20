#pragma once
// MOD 1, one layer's unit: the 0-127 laws and the host rate, behind
// prepare / set / processBlock. The cadence is the rack's.
//
// Ported from nd-matrix-1 crates/nord-core/src/fx/fw_mod1.rs (A-PAN, TREM) and
// fw_mod1_rest.rs (RM, A-WAH, WAH, PUMP), PolyForm Noncommercial 1.0.0. Every
// kFx1Type, 0 to 11, runs its firmware routine (apan.h, trem.h, rm.h, awah.h,
// wah.h, pump.h). Switched off, the unit passes the signal through.
//
// What the laws are (nd-matrix-1's provenance):
// - A-PAN and TREM: the image's words and closed-form laws, written here as
//   fw_mod1.rs writes them. Rate 12800 + 16384 v per call of four frames;
//   depth v / 508 or v / 127 (A-PAN), v / 254 or 8 v / 254 (TREM): VERIFIED
//   series words. TREM's role as a tremolo is EMPIRICAL.
// - RM, A-WAH, WAH, PUMP: the instance row and type words of the piano unit,
//   then the laws captured at 11 samples, VERIFIED there and linear between
//   them (EMPIRICAL); RM's and A-WAH's rate words have 44 knots (mod1_tables.h).
//   These routines run on one block of two frames per call, as on the piano
//   unit, so each rack block of four frames is two calls.
//
// The rate: phase increments are per call at 43 402.34375 Hz and are rescaled
// to the host rate, so an LFO keeps its frequency in Hz; filter coefficients
// stay as they are (a few percent of cutoff off 43.4 kHz, ASSUMED there).
//
// MST CLK (kFx1ClkEnable, patch-nav ticket 21) moves A-PAN, TREM, WAH and PUMP: the ARM turns their
// phase pointer to the Master Clock's word and writes the subdivision's multiplier beside it
// (master_clock.h), and leaves RM's and that of PUMP's VARIATION, a one-shot, on their own phase
// (VERIFIED run, every type, tools/ndm1_clock_sync_oracle.py); A-WAH has none.
// Their own phases step on unread, but WAH's, which is the word read plus its step.
//
// PED (types 9 and 11; OS v1.66 run 2026-12-16, .scratch/patch-nav/issues/23): WAH stands where RATE
// or the control pedal puts it (WahPedal); PUMP ducks at each press, counted in its trigger word
// (0xC010F328), and recovers at RATE's speed. Neither follows the Master Clock.

#include "fx/apan.h"
#include "fx/awah.h"
#include "fx/master_clock.h"
#include "fx/mod1_tables.h"
#include "fx/mod2.h"
#include "fx/pump.h"
#include "fx/rm.h"
#include "fx/sharc.h"
#include "fx/trem.h"
#include "fx/wah.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <iterator>

namespace nordvst::fx {

class Mod1 {
public:
    static constexpr int kApan = 0, kTrem = 2, kRm = 4, kAwah = 6, kWah = 8, kPump = 10;
    static constexpr int kWahPedal = kWah + 1, kPumpPedal = kPump + 1;
    static constexpr int kTypes = 12;
    static constexpr int kBlockFrames = 4;   // the rack's call

    // The types MST CLK moves. WAH VARIATION, the pedal's, reads no phase.
    static constexpr bool onClock(int type) { return type < kRm || type == kWah || type == kPump; }

    void prepare(double hostRate) {
        rateHz_ = hostRate;
        clock_ = {};   // the Master Clock starts anew with it, and one left ahead would hold its word until then
        phaseScale_ = Mod2::kFirmwareRateHz / double(float(hostRate));
        if (running()) build();
    }

    // Where the Master Clock is at the next frame, in quarter notes, its tempo, and whether it jumped there.
    void setClock(double beats, double beatsPerSecond, bool jumped) { clock_.set(beats, beatsPerSecond, jumped); }

    // ON, kFx1Type and the RATE / AMOUNT knobs, 0..127, and MST CLK. Switching on, or to
    // another type, starts the routine afresh; the others alone only
    // rewrite their words, which the routine glides to. `presses` counts the pump
    // pedal's, for PUMP in PED alone: another count ducks once.
    void set(bool on, int type, int rate, int amount, int presses = 0, bool clocked = false) {
        rate = std::clamp(rate, 0, 127);
        amount = std::clamp(amount, 0, 127);
        if (on == on_ && type == type_ && rate == rate_ && amount == amount_ && presses == presses_
            && clocked == clocked_)
            return;   // set every block
        const bool restart = (on && !on_) || type != type_;
        on_ = on;
        type_ = type;
        rate_ = rate;
        amount_ = amount;
        presses_ = presses;
        clocked_ = clocked;
        if (!running()) return;
        if (restart)
            build();
        else
            applyLaws();
    }

    // kBlockFrames stereo frames, [l0, r0, l1, r1, ...], in place.
    void processBlock(float* frames) {
        if (!running()) return;
        std::uint32_t* c = &word(0);
        using R = mod1_tables::Routine;
        const bool clocked = clocked_ && onClock(type_);
        if (type_ < kRm) {
            const std::uint32_t word = clock_.next(rateHz_ / kBlockFrames);
            const std::uint32_t phase = clocked ? word : c[-31] + c[-32];   // its own after this call's advance
            if (type_ < kTrem)
                apan(c, phase, frames, kBlockFrames);
            else
                trem(c, phase, frames, kBlockFrames);
            return;
        }
        for (int half = 0; half < kBlockFrames; half += 2) {
            float* f = frames + 2 * half;
            const std::uint32_t word = clock_.next(rateHz_ / 2), pair[2] = {word, word};
            switch (mod1_tables::kTypes[type_].routine) {
            case R::Rm: rm(c, at(c[-29]), f, 2); break;
            case R::Awah: awah(c, f, 2); break;
            case R::Wah: wah(c, clocked ? pair : at(c[-29]), f, 2); break;
            case R::Pump: pump(c, clocked ? pair : at(c[-29]), f, 2); break;
            case R::None: break;
            }
        }
    }

    const std::uint32_t* context() const { return context_; }

private:
    bool running() const { return on_ && type_ >= 0 && type_ < kTypes; }
    std::uint32_t& word(int offset) { return context_[sharc::kOrigin + offset]; }
    // A pointer word of the row: the context's own words (the live install's
    // self pointers, relocated by mod1_tables.h).
    const std::uint32_t* at(std::uint32_t address) const {
        const std::uint32_t k = address - (mod2_tables::kContextAddress - sharc::kOrigin);
        assert(k < std::uint32_t(sharc::kContextWords));
        return &context_[std::min<std::uint32_t>(k, sharc::kContextWords - 2)];
    }

    void build();
    void applyLaws();
    void settle();

    double phaseScale_ = Mod2::kFirmwareRateHz / 48000.0;
    bool on_ = false;
    int type_ = kApan, rate_ = 64, amount_ = 64, presses_ = 0;
    bool clocked_ = false;
    double rateHz_ = 48000.0;
    ClockReader clock_;
    std::uint32_t context_[sharc::kContextWords] = {};
};

// The RATE a layer's MOD 1 runs at with a control pedal (CC 11, 0..127): WAH in PED takes the pedal's
// position from its next move on, by RATE's own law, until RATE moves or the type changes (the last
// to write wins, 0xC010F244). A RATE the pedal moves by a Morph has the Morph alone (0xC010DF04).
class WahPedal {
public:
    int rate(int type, int rate, int pedal, bool morphed) {
        if (type != Mod1::kWahPedal || morphed || type != type_ || rate != rate_) follows_ = false;
        else if (pedal != pedal_) follows_ = true;
        type_ = type, rate_ = rate, pedal_ = pedal;
        return follows_ ? pedal : rate;
    }

private:
    int type_ = -1, rate_ = -1, pedal_ = 0;
    bool follows_ = false;
};

namespace mod1_detail {

using sharc::f;
using sharc::w;

// The image's sine polynomial and smoothing word (fw_mod1.rs POLY, K_WORD).
inline constexpr std::uint32_t kPoly[3] = {0x3FC90069u, 0xBF245655u, 0x3D92AA8Au};
inline constexpr std::uint32_t kSmoothWord = 0x3F7DA3C2u;

// A law at v: linear between the neighbouring samples, exact at them.
inline float sampleValue(const mod1_tables::Law& law, std::uint32_t v) {
    namespace t = mod1_tables;
    v = std::min<std::uint32_t>(v, 127);
    constexpr int n = int(std::size(t::kSamples));
    int k = 0;
    for (int i = 0; i < n; ++i)
        if (t::kSamples[i] <= v) k = i;
    k = std::min(k, n - 2);
    const float s = float(v - t::kSamples[k]) / float(t::kSamples[k + 1] - t::kSamples[k]);
    const float a = law.isFloat ? f(law.words[k]) : float(std::int32_t(law.words[k]));
    const float b = law.isFloat ? f(law.words[k + 1]) : float(std::int32_t(law.words[k + 1]));
    return a + (b - a) * s;
}

} // namespace mod1_detail

inline void Mod1::build() {
    using namespace mod1_detail;
    std::fill(std::begin(context_), std::end(context_), 0u);
    const bool hard = type_ % 2 == 1;
    if (type_ < kTrem) {   // A-PAN: fw_mod1.rs pan_base
        word(-26) = 1;
        word(-25) = hard ? 0xC0000000u : 0x40000000u;
        word(-23) = w(1.0f);
        for (int i = 0; i < 3; ++i) word(-11 + i) = kPoly[i];
        word(-8) = std::uint32_t(-31);
        word(-7) = kSmoothWord;
        word(-6) = w(4.0f);
        word(-5) = w(-1.0f);
        word(-4) = w(0.5f);
        word(-3) = 2;
    } else if (type_ < kRm) {   // TREM: fw_mod1.rs trem_base
        word(-28) = 1;
        word(-27) = 0xC0000000u;
        for (int i = 0; i < 3; ++i) word(-19 + i) = kPoly[i];
        // The far and near one-pole sections of the image; unused at mix 0.
        word(-16) = w(0.080103f);
        word(-15) = w(0.080103f);
        word(-13) = w(0.839794f);
        word(-7) = w(0.919897f);
        word(-6) = w(-0.919897f);
        word(-4) = w(0.839794f);
        word(3) = kSmoothWord;
        word(2) = w(0.0f);
        word(4) = 2;
    } else {
        const auto& type = mod1_tables::kTypes[type_];
        for (const auto& r : type.row) word(r.offset) = r.word;
        for (const auto& r : type.words) word(r.offset) = r.word;
    }
    if (type_ == kPumpPedal) {   // at rest, full level, until a press (ASSUMED: the ARM writes no phase at the switch)
        word(-31) = word(-30) = word(-22);
        word(-14) = word(-13) = w(1.0f);
        word(-20) = std::uint32_t(presses_);
    }
    applyLaws();
    if (type_ < kRm) settle();
}

inline void Mod1::applyLaws() {
    using namespace mod1_detail;
    if (onClock(type_))
        word(type_ < kTrem ? -26 : -28) = clocked_ ? clock_law::times(clock_law::division(rate_, clock_law::kMod1Divisions)) : 1;
    if (type_ < kRm) {   // fw_mod1.rs set_params
        const bool hard = type_ % 2 == 1;
        const float v = float(amount_);
        word(-32) = std::uint32_t(std::lround(double(12800 + 16384 * rate_) * phaseScale_));
        if (type_ < kTrem) {
            const float depth = hard ? (amount_ == 1 ? 1.0f / 508.0f : v / 127.0f) : v / 508.0f;
            word(-24) = w(depth);
            word(-22) = w(1.0f - v / 254.0f);
            word(-23) = w(hard ? depth : 1.0f);
        } else {
            const float depth = hard ? (amount_ == 1 ? 1.0f / 254.0f : 8.0f * v / 254.0f) : v / 254.0f;
            word(-26) = w(depth);
            word(-25) = w(1.0f - v / 254.0f);
            word(-22) = w(hard ? v / 254.0f : 0.5f);
        }
        return;
    }
    const auto& type = mod1_tables::kTypes[type_];
    const auto apply = [&](const mod1_tables::Law& law, int v, bool isRate) {
        float x = sampleValue(law, std::uint32_t(v));
        if (isRate)
            for (const auto& d : type.dense)
                if (d.offset == law.offset) x = mod2_detail::knotValue(d.words, law.isFloat, std::uint32_t(v));
        if (std::find(type.phase.begin(), type.phase.end(), law.offset) != type.phase.end())
            x = float(std::round(double(x) * phaseScale_));
        word(law.offset) = mod2_detail::toWord(law.isFloat, x);
    };
    for (const auto& law : type.amount) apply(law, amount_, false);
    for (const auto& law : type.rate) apply(law, rate_, true);
    if (type_ == kPumpPedal) word(-21) = std::uint32_t(presses_);
}

// A program load: every smoother starts on its target (fw_mod1.rs settle).
inline void Mod1::settle() {
    if (type_ < kTrem) {
        word(-17) = word(-21) = word(-24);   // A's state and used word
        word(-15) = word(-19) = word(-22);   // P's
        word(-13) = word(-23);               // B's
    } else {
        word(-24) = word(-26);
        word(-23) = word(-25);
        word(-20) = word(-22);
    }
}

} // namespace nordvst::fx
