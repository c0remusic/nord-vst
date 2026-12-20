// Rotary speaker — rotor kinematics.
//
// Framework-free. No allocation, no locks, no exceptions: safe to call from the
// audio thread.
//
// A rotary cabinet has two independent rotors that are the whole reason the
// speed switch sounds like anything:
//
//   - The horn (treble, above the ~800 Hz crossover) is light. It reaches its
//     target speed quickly and coasts down quickly.
//   - The drum (bass) is heavy. It takes several seconds to reach speed and
//     longer still to coast down.
//
// Because their time constants differ, hitting Slow->Fast makes the treble
// arrive first and the bass follow behind. That lag *is* the sound of the
// switch. Matching the steady-state rates but not the transients yields a
// rotary that is convincing while held and plastic the moment it changes.
//
// This header owns speed and phase only. Doppler, directivity, cabinet combs
// and mic placement consume the phase this produces.

#pragma once

#include <cmath>
#include <numbers>

namespace eprack::dsp {

enum class RotorSpeed { Stop, Slow, Fast };

// Physical constants of one rotor. The two times are exponential time
// constants (tau): the rotor covers ~63% of the remaining gap to its target in
// one tau, ~95% in three.
struct RotorSpec {
    float slowHz;
    float fastHz;
    float spinUpSeconds;    // tau, accelerating: motor torque against drag
    float spinDownSeconds;  // tau, decelerating: drag only, no brake
};

// Starting points for a 122-style cabinet, converted from published rotation
// rates and time constants (see docs/references.md). These are measured
// physical parameters, not borrowed code.
//
// Note the asymmetry, and that it runs the OPPOSITE WAY on the two rotors:
// the horn accelerates faster than it coasts down (0.161 vs 0.321), the drum
// accelerates far slower than it slows (4.127 vs 1.371). The horn is light
// with little drag, so the motor snaps it up and friction alone eases it back
// down. The drum is a heavy baffle shoving air, so its mass fights the motor
// on the way up while that same drag brakes it hard on the way down. Mass
// dominates one direction, drag the other, and which one wins flips between
// the rotors. A model with a single symmetric time constant is therefore wrong
// on both rotors, in opposite directions.
//
// The 4.127 s drum figure implies a ramp far longer than the "couple of
// seconds" of folk description — the last stretch is simply not very audible.
// Treat it as the first hypothesis the measurement bench has to confirm.
inline constexpr RotorSpec kHornSpec{0.672f, 7.056f, 0.161f, 0.321f};
inline constexpr RotorSpec kDrumSpec{0.600f, 5.955f, 4.127f, 1.371f};

class RotorState {
public:
    void prepare(const RotorSpec& spec, double sampleRate) noexcept {
        spec_ = spec;
        sampleRate_ = static_cast<float>(sampleRate);
        currentHz_ = spec.slowHz;
        phase_ = 0.0f;
        // std::exp is not real-time safe to call per sample, and the time
        // constants never change at run time, so fold them into per-sample
        // coefficients here.
        coeffUp_ = onePoleCoeff(spec.spinUpSeconds);
        coeffDown_ = onePoleCoeff(spec.spinDownSeconds);
    }

    void setSpeed(RotorSpeed speed) noexcept { target_ = speed; }

    // Steady-state rate the rotor is currently heading toward.
    [[nodiscard]] float targetHz() const noexcept {
        switch (target_) {
            case RotorSpeed::Stop: return 0.0f;
            case RotorSpeed::Slow: return spec_.slowHz;
            case RotorSpeed::Fast: return spec_.fastHz;
        }
        return spec_.slowHz;
    }

    [[nodiscard]] float currentHz() const noexcept { return currentHz_; }

    // Rotor angle in radians, [0, 2pi). Continuous across every speed change:
    // consumers read it to drive fractional delay and amplitude modulation, so
    // a discontinuity here is an audible click.
    [[nodiscard]] float phase() const noexcept { return phase_; }

    // Advance one sample. Updates currentHz_ toward targetHz(), then integrates
    // it into phase_.
    //
    // One-pole lag with a different coefficient per direction. Chosen over a
    // slew-limited ramp or a full torque/drag integration for one reason: the
    // published reference figures are themselves defined as exponential time
    // constants, so they drop straight in. A more elaborate model would be
    // parameterised by numbers nobody has measured, and would have to be tuned
    // blind. Revisit once the bench produces a real ramp curve to fit.
    //
    // Stop needs no special case. Targeting 0 Hz makes the rotor coast down on
    // its deceleration constant and halt wherever it happens to land, which is
    // what a 122 does — it has no brake. The two rotors therefore stop at
    // unrelated angles, and the lopsided wobble when they spin back up falls
    // out of the physics for free. Do not "fix" it by resetting phase.
    void tick() noexcept {
        const float target = targetHz();
        const float coeff = (target > currentHz_) ? coeffUp_ : coeffDown_;
        currentHz_ += (target - currentHz_) * coeff;

        advancePhase();
    }

private:
    // Per-sample coefficient of a one-pole lag with time constant tau.
    [[nodiscard]] float onePoleCoeff(float tauSeconds) const noexcept {
        if (tauSeconds <= 0.0f) return 1.0f;  // degenerate: jump to target
        return 1.0f - std::exp(-1.0f / (tauSeconds * sampleRate_));
    }

    void advancePhase() noexcept {
        constexpr float kTwoPi = 2.0f * std::numbers::pi_v<float>;
        phase_ += kTwoPi * currentHz_ / sampleRate_;
        if (phase_ >= kTwoPi) phase_ -= kTwoPi;
    }

    RotorSpec spec_{kHornSpec};
    RotorSpeed target_{RotorSpeed::Slow};
    float sampleRate_{48000.0f};
    float currentHz_{kHornSpec.slowHz};
    float phase_{0.0f};
    float coeffUp_{1.0f};
    float coeffDown_{1.0f};
};

}  // namespace eprack::dsp
