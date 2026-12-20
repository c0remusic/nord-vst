#pragma once
// COMP, one layer's unit: the firmware gain computer 0x120630 (compressor.h)
// behind prepare / set / processBlock. The cadence is the rack's.
//
// The context is nd-matrix-1's (crates/nord-core/src/fx/amp_eq.rs
// process_fw_compressor, PolyForm Noncommercial 1.0.0) with the firmware's
// own gain-law words, as its "all" FirmwareFx preset runs it (compressor_row).
// Switching on builds that context afresh, settled at the amount; an amount
// move rewrites the makeup and threshold targets only, which the routine
// glides to with its own smoother (set_compressor_amount, settle = false).
//
// The routine's native call is one block of four frames, the rack's block, so
// it runs straight on it. nd-matrix-1's FwCompressorStage delays by one block
// only because it is fed frame by frame; the unit adds no latency of its own.
//
// Switched off, the unit passes the signal through. nd-matrix-1 runs the stage
// at amount 0 instead, so that a layer's latency does not depend on the
// switch; the rack's latency is fixed whichever units are on (rack.h), so
// here off is a bypass. The two differ only where amount 0 itself acts: once
// the smoothed block peak passes 1.0, its threshold of 0 starts to reduce.
//
// FAST (kCmpResponse) is not a parameter: the firmware ignores it, no word of
// the context depends on it (nd-matrix-1 firmware_fx.rs), so FAST does
// nothing on the hardware's sound either.
//
// The rate: every word is per call at the firmware's 43 402.34 Hz, kept bit
// for bit, for the rack to run the unit at that rate (rack.h, rate_match.h);
// the rack does not hold a Comp yet. Below 44 kHz, where it cannot, the unit
// runs at the host rate and every attack, release and glide moves by
// fs / 43 402.34.
//
// The open question: after an amount move the right element keeps the old
// threshold (compressor::setAmount), and the linked reduction follows it, so
// turning the amount down while on leaves the reduction in place while the
// makeup glides down. This is nd-matrix-1's behaviour, held word for word.

#include "fx/compressor.h"
#include "fx/sharc.h"

#include <algorithm>
#include <cstdint>
#include <iterator>

namespace nordvst::fx {

class Comp {
public:
    static constexpr int kBlockFrames = 4;   // the routine's call, and the rack's

    // No word depends on the rate (see above); a prepare starts afresh.
    void prepare(double /*hostRate*/) {
        if (on_) build();
    }

    // ON and kCmpAmt 0..127.
    void set(bool on, int amount) {
        amount = std::clamp(amount, 0, 127);
        if (on == on_ && amount == amount_) return;   // set every block
        const bool switchedOn = on && !on_;
        on_ = on;
        amount_ = amount;
        if (!on_) return;
        if (switchedOn)
            build();
        else
            compressor::setAmount(&words_[sharc::kOrigin], amount_, false);
    }

    // kBlockFrames stereo frames, [l0, r0, l1, r1, ...], in place.
    void processBlock(float* frames) { reduction_ = on_ ? 1.0f - compress(&words_[sharc::kOrigin], frames) : 0.0f; }

    // How far the last block was reduced, the makeup left out: 1 less the gain, 0 for none, or off.
    float reduction() const { return reduction_; }

private:
    void build() {
        std::fill(std::begin(words_), std::end(words_), 0u);
        compressor::build(&words_[sharc::kOrigin], amount_);
    }

    bool on_ = false;
    int amount_ = 0;
    float reduction_ = 0.0f;
    std::uint32_t words_[sharc::kContextWords] = {};
};

} // namespace nordvst::fx
