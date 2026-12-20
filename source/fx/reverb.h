#pragma once
// REVERB, one layer's unit: the firmware reverb routines behind prepare / set
// / processBlock. The cadence is the rack's.
//
// The panel reads SPRING, BOOTH, ROOM, STAGE, HALL, CATH, the firmware's own
// order: its value-name list of kRvbType (Spring, Spring2, Booth, Booth
// Predelay, Room, Room Predelay, Stage, Stage Chorale, Hall, Hall Chorale,
// Cathedral, Cathedral Chorale) is indexed by the value, so kRvbType is
// 2 type + VARIATION, VARIATION being CHORALE for STAGE, HALL and CATH
// (VERIFIED in nd-matrix-1, fx-reverb-names.md). The routines, both from
// nd-matrix-1 crates/nord-core/src/fx (PolyForm Noncommercial 1.0.0):
//   - kRvbType 0, 1: the wrapper 0x12417E around the core 0x123F61 (spring.h);
//   - kRvbType 2..11: the wrapper 0x120FDB around the packed core 0x120D8A
//     (rvbm.h). Type 6, STAGE without CHORALE, on words this project builds:
//     its own captured words and type 7's tap block, INFERRED (ticket 22).
// Both mix dry and wet themselves from the kRvbAmt words, send x^2 (2 - x)
// with x = v / 128 (1 at 127) and dry sqrt(1 - send^2) (fw_map.rs
// reverb_send, reverb_dry, VERIFIED words on all 128 values).
//
// COLOR, on every type (manual p. 53), is kRvbColor 1 Dark, 2 Bright: the
// words it moves are fw_rvbm_colors.rs's on the multi-tap types, and on
// SPRING spring_colors.h's, which this project captured (VERIFIED, the ARM
// and the SHARC routine run: tools/ndm1_reverb_spring_colors.py).
//
// Each routine runs on its native call, straight on the rack's block of four
// frames. nd-matrix-1's stages delay by one call only because they are fed
// frame by frame; the unit adds no latency of its own.
//
// Switching on, or a change of kRvbType while on, builds the routine afresh:
// cleared memory and registers, the instance and type words, the amount
// settled, then the colour. A move of DRY/WET while on rewrites the send and
// dry words, which the routine glides to with its own smoother; a colour move
// rewrites the colour words and keeps the tail, as nd-matrix-1's set_color
// does (on SPRING ASSUMED: the ARM's words were read from Normal, the type
// set first, not from one colour to the next). Both are nd-matrix-1's engine behaviour (reverb.rs). A fresh build
// on a type change is this project's choice, ASSUMED: the firmware's own
// switch is not traced; nd-matrix-1 builds the Spring routine afresh and
// retypes the multi-tap one in place, keeping its registers, which its own
// test finds equal to a fresh instance. Switched off, the unit passes the
// signal through. DRY/WET 0 still runs the routine (send 0, dry 1): the tail
// already in the lines plays out; nd-matrix-1's engine skips the stage there.
//
// Kept as nd-matrix-1 has it, though it may not be the hardware's: on BOOTH
// .. CATH the dry fades in over about 32 ms after every switch-on and type
// change (rvbm.h setAmountWords). SPRING settles it.
//
// The memory of both routines' windows (spring.h, rvbm.h), each word with
// its epoch, is allocated with the unit; a build clears it by epoch
// (rvb_machine.h), no store on the audio thread.
//
// The rate: every word is per call at the firmware's 43 402.34 Hz, kept bit
// for bit, for the rack to run the unit at that rate (rack.h, rate_match.h).
// Below 44 kHz, where it cannot, every tap and decay moves by fs / 43 402.34.

#include "fx/rvbm.h"
#include "fx/spring.h"

#include <algorithm>
#include <cassert>
#include <cmath>

namespace nordvst::fx {

// fw_map.rs: the kRvbAmt words of the UI value v, 0..127.
namespace reverb_law {

inline float send(float v) {
    if (v >= 127.0f) return 1.0f;
    const float x = v / 128.0f;
    return x * x * (2.0f - x);
}

inline float dry(float v) {
    const float w = send(v);
    return std::sqrt(std::max(1.0f - w * w, 0.0f));
}

} // namespace reverb_law

// Every kRvbType from 2 on has its multi-tap words (build() relies on it).
static_assert([] {
    for (int t = 2; t < 12; ++t)
        if (ReverbMulti::index(t) < 0) return false;
    return true;
}());

class Reverb {
public:
    static constexpr int kSpring = 0, kBooth = 1, kRoom = 2, kStage = 3, kHall = 4, kCath = 5;
    static constexpr int kTypes = 6;
    static constexpr int kNormal = 0, kBright = 1, kDark = 2;
    static constexpr int kBlockFrames = 4;   // the routines' call, and the rack's

    // No word depends on the rate (see above); a prepare starts afresh.
    void prepare(double /*hostRate*/) {
        if (on_) build();
    }

    // ON, the type (kSpring .. kCath), VARIATION or CHORALE, DRY/WET 0..127
    // and COLOR (kNormal, kBright, kDark).
    void set(bool on, int type, bool variation, int amount, int color) {
        type = std::clamp(type, 0, kTypes - 1);
        amount = std::clamp(amount, 0, 127);
        color = std::clamp(color, 0, 2);
        const int rvbType = 2 * type + (variation ? 1 : 0);
        if (on == on_ && rvbType == rvbType_ && amount == amount_ && color == color_) return;   // set every block
        const bool fresh = on && (!on_ || rvbType != rvbType_);
        const bool amountMoved = amount != amount_, colorMoved = color != color_;
        on_ = on;
        rvbType_ = rvbType;
        amount_ = amount;
        color_ = color;
        if (!on_) {
            if (lanes_ != nullptr) lanes_->unload(lane_);
            return;
        }
        if (fresh) {
            build();
            return;
        }
        if (amountMoved) setAmount(false);
        if (colorMoved) setColor();
    }

    // kBlockFrames stereo frames, [l0, r0, l1, r1, ...], in place.
    void processBlock(float* frames) {
        if (!on_) return;
        assert(!inLanes());   // the owner of the lanes runs them
        if (routine_ == Routine::kSpring) spring_.process(frames);
        else multi_.process(frames);
    }

    // SPRING in lane `lane` of `lanes` from now on, instead of on its own: the
    // owner of `lanes` runs the lanes of its units together (SpringLanes::process).
    // Before prepare and set.
    void runSpringIn(SpringLanes* lanes, int lane) {
        lanes_ = lanes;
        lane_ = lane;
    }
    // The multi-tap routine on the oracle's tap addressing (ReverbMulti::oracleAddressing),
    // for the tests held to nd-matrix-1's stages.
    void oracleAddressing() { multi_.oracleAddressing(); }
    // Whether this unit plays SPRING in a lane now.
    bool inLanes() const { return on_ && routine_ == Routine::kSpring && lanes_ != nullptr; }

private:
    enum class Routine { kSpring, kMulti };   // set by build(), before any use

    void build() {
        if (lanes_ != nullptr) lanes_->unload(lane_);
        if (rvbType_ < 2) {
            routine_ = Routine::kSpring;
            if (lanes_ != nullptr)
                lanes_->load(lane_, rvbType_);
            else
                spring_.load(rvbType_);
        } else {
            routine_ = Routine::kMulti;
            multi_.load(ReverbMulti::index(rvbType_));
        }
        setAmount(true);
        setColor();
    }

    void setColor() {
        if (routine_ == Routine::kMulti) multi_.setColor(rvbColor());
        else if (lanes_ != nullptr) lanes_->setColor(lane_, rvbType_, rvbColor());
        else spring_.setColor(rvbType_, rvbColor());
    }

    void setAmount(bool settle) {
        const float v = float(amount_), s = reverb_law::send(v), d = reverb_law::dry(v);
        if (routine_ == Routine::kSpring && lanes_ != nullptr) lanes_->setAmountWords(lane_, s, d, settle);
        else if (routine_ == Routine::kSpring) spring_.setAmountWords(s, d, settle);
        else multi_.setAmountWords(s, d, settle);
    }

    // The panel's colour as kRvbColor: 0 Normal, 1 Dark, 2 Bright.
    int rvbColor() const { return color_ == kBright ? 2 : (color_ == kDark ? 1 : 0); }

    bool on_ = false;
    int rvbType_ = 0, amount_ = 0, color_ = kNormal;
    Routine routine_ = Routine::kSpring;
    Spring spring_;
    ReverbMulti multi_;
    SpringLanes* lanes_ = nullptr;
    int lane_ = 0;
};

} // namespace nordvst::fx
