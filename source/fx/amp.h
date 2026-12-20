#pragma once
// AMP SIM/EQ, one layer's unit: the firmware routines behind prepare / set /
// processBlock. The cadence is the rack's.
//
// The chain is nd-matrix-1's (crates/nord-core/src/fx/amp_eq.rs, PolyForm
// Noncommercial 1.0.0): with an amp model, the drive stage 0x1228CF
// (amp_drive.h) then its cabinet 0x122A1D (cabinet.h); with LP24 or HP24, the
// state-variable pair 0x124EFA (lp24.h), its cutoff the Mid Freq index and its
// resonance the Mid count, the EQ's mid band then neutral; and always the EQ
// 0x1243F4 (tone_stack.h). Without an amp model the tube overdrive 0x12500A
// (tube_drive.h) comes last: nd-matrix-1 has a tanh of its own there, not used.
// Switched off, the unit passes the signal through.
//
// The order is nd-matrix-1's but for that overdrive. The firmware runs the EQ
// first in every type captured (docs/references.md): the same with no model,
// nearly the same with LP24 / HP24 (two filters in a row, ASSUMED), not with an
// amp, whose drive and cabinet the firmware feeds the EQ's output (open there).
//
// Each routine runs on its native call, straight on the rack's block of four
// frames: drive one call (two blocks of two frames), cabinet frame by frame,
// LP24 one call, EQ two calls of two frames. nd-matrix-1's stage adapters
// delay by one call only because they are fed frame by frame; the rack
// gathers the block already, so the unit adds no latency of its own.
//
// Knob moves rewrite the target words and each routine glides to them with
// its own smoother. Switching on, or a change of model or variation, builds
// the drive / cabinet or LP24 context afresh, settled; switching on also
// rebuilds the EQ, which otherwise keeps gliding across model changes, as
// nd-matrix-1's chain keeps its EQ stage.
//
// The rate: every word is the firmware's at 43 402.34 Hz, kept bit for bit;
// the rack runs the unit at that rate (rack.h, rate_match.h). Below 44 kHz,
// where it cannot, the unit runs at the host rate and every corner and glide
// moves by fs / 43 402.34.

#include "fx/amp_drive.h"
#include "fx/cabinet.h"
#include "fx/lp24.h"
#include "fx/sharc.h"
#include "fx/tone_stack.h"
#include "fx/tube_drive.h"

#include <algorithm>
#include <cstdint>
#include <iterator>

namespace nordvst::fx {

class Amp {
public:
    static constexpr int kNone = 0, kSmall = 1, kJc = 2, kTwin = 3, kLp = 4, kHp = 5;
    static constexpr int kModels = 6;
    static constexpr int kBlockFrames = 4;   // the rack's call

    // No word depends on the rate (see above); a prepare starts afresh.
    void prepare(double /*hostRate*/) {
        if (on_) build();
    }

    // ON, the model (kNone .. kHp), its variation (amps only), DRIVE 0..127,
    // BASS / MID / TREBLE as counts -60..60 and the MID FREQ index 0..127.
    void set(bool on, int model, bool variation, int drive, int bass, int mid, int treble, int midFreq) {
        model = std::clamp(model, 0, kModels - 1);
        drive = std::clamp(drive, 0, 127);
        bass = std::clamp(bass, -60, 60);
        mid = std::clamp(mid, -60, 60);
        treble = std::clamp(treble, -60, 60);
        midFreq = std::clamp(midFreq, 0, 127);
        if (on == on_ && model == model_ && variation == variation_ && drive == drive_ && bass == bass_ &&
            mid == mid_ && treble == treble_ && midFreq == midFreq_)
            return;   // set every block
        const bool switchedOn = on && !on_;
        // VARIATION picks the amp's type words; LP and HP have none, so there it
        // changes nothing and must not reset the filter's state
        const bool rebuild = model != model_ || (variation != variation_ && model >= kSmall && model <= kTwin);
        on_ = on;
        model_ = model;
        variation_ = variation;
        drive_ = drive;
        bass_ = bass;
        mid_ = mid;
        treble_ = treble;
        midFreq_ = midFreq;
        if (!on_) return;
        if (switchedOn) {
            build();
            return;
        }
        if (rebuild)
            buildFirst();
        else if (isAmp())
            amp_drive::setDrive(&driveWords_[sharc::kOrigin], drive_);
        else if (isFilter())
            lp24_.set(midFreq_, mid_, false);
        tube_.set(drive_);
        tone_stack::setTargets(&eqWords_[sharc::kOrigin], float(bass_), float(eqMid()), float(treble_), float(midFreq_),
                               false);
    }

    // kBlockFrames stereo frames, [l0, r0, l1, r1, ...], in place.
    void processBlock(float* frames) {
        if (!on_) return;
        if (isAmp()) {
            ampDrive(&driveWords_[sharc::kOrigin], amp_drive::kFirmware, frames, kBlockFrames);
            cabinet_.process(frames, kBlockFrames);
        } else if (isFilter()) {
            lp24_.block(frames);
        }
        for (int f = 0; f < kBlockFrames; f += 2) toneStack(&eqWords_[sharc::kOrigin], frames + 2 * f);
        if (!isAmp()) tube_.process(frames, kBlockFrames);
    }

private:
    bool isAmp() const { return model_ >= kSmall && model_ <= kTwin; }
    bool isFilter() const { return model_ == kLp || model_ == kHp; }
    // kAmpTypeNew: Twin 1 / 2, JC 3 / 4, Small 5 / 6.
    int kind() const { return (model_ == kTwin ? 1 : model_ == kJc ? 3 : 5) + (variation_ ? 1 : 0); }
    // With LP24 / HP24 the Mid knob is the resonance and the EQ's mid band neutral.
    int eqMid() const { return isFilter() ? 0 : mid_; }

    void build() {
        buildFirst();
        std::fill(std::begin(eqWords_), std::end(eqWords_), 0u);
        tone_stack::build(&eqWords_[sharc::kOrigin], float(bass_), float(eqMid()), float(treble_), float(midFreq_));
    }

    // The model's own stages, settled.
    void buildFirst() {
        tube_.reset(drive_);
        if (isAmp()) {
            std::fill(std::begin(driveWords_), std::end(driveWords_), 0u);
            amp_drive::build(&driveWords_[sharc::kOrigin], kind(), drive_);
            cabinet_.reset(kind());
            // FwAmpStage::new feeds its cabinet one silent block first: the
            // same ring phase, so the same split of every sum.
            float silent[2 * kBlockFrames] = {};
            cabinet_.process(silent, kBlockFrames);
        } else if (isFilter()) {
            lp24_.reset(model_ == kHp, midFreq_, mid_);
        }
    }

    bool on_ = false;
    int model_ = kNone;
    bool variation_ = false;
    int drive_ = 0, bass_ = 0, mid_ = 0, treble_ = 0, midFreq_ = 64;
    std::uint32_t driveWords_[sharc::kContextWords] = {};
    std::uint32_t eqWords_[sharc::kContextWords] = {};
    Cabinet cabinet_;
    Lp24 lp24_;
    TubeDrive tube_;
};

} // namespace nordvst::fx
