// What the panel's parameters mean to the engine.
//
// The seam is the laws the processor calls, and they are tested rather than its private members, so the
// wiring inside `processBlock` can change without touching a line here.
//
// One vertical slice per cycle. This file grows a case as each control is
// wired, and a control with no case here is a control nothing reads.

#include "../source/fx/master.h"
#include "../source/plugin/PanelBridge.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>

namespace {

#include "master_taper_cases.inc"

int failures = 0;

void check(bool ok, const std::string& what) {
    if (ok) return;
    std::cerr << "  FAIL  " << what << "\n";
    ++failures;
}

void near(float got, float want, const std::string& what,
          float slack = 1.0e-6f) {
    if (std::fabs(got - want) <= slack) return;
    std::cerr << "  FAIL  " << what << " — got " << got << ", want " << want
              << '\n';
    ++failures;
}

}  // namespace

int main() {
    using namespace nordvst::panel;

    // MASTER LEVEL is the Stage 4's knob: its 128 gains, word for word, whatever lies between two
    // positions going to the nearest (master_taper_cases.inc, run on the ARM).
    for (int i = 0; i < 128; ++i)
        check(std::bit_cast<std::uint32_t>(nordvst::fx::masterGain(float(i) / 127.0f)) == kTaper[i],
              "MASTER LEVEL at position " + std::to_string(i) + " is the firmware's gain");
    check(kTaper[64] != std::bit_cast<std::uint32_t>(64.0f / 127.0f), "calibration: a straight line is not it");
    check(nordvst::fx::masterGain(0.5f) == nordvst::fx::masterGain(64.0f / 127.0f), "half is position 64");
    check(nordvst::fx::masterGain(-0.1f) == 0.0f && nordvst::fx::masterGain(1.1f) == 1.0f, "a position past the ends is an end");

    // PIANO's gains on the Stage 4, each side of its effects: an AMP or a COMP hears the first alone.
    near(kPianoIn, 0.49875f, "PIANO enters its effects at 2 x 0.21875 x 1.14");
    near(kPianoOut, 0.933f, "PIANO leaves them at 2.5 x 2 x 0.1866");
    near(kSynthIn, 0.25f, "SYNTH enters its effects at 0.25");
    near(kSynthOut, 1.2129f, "SYNTH leaves them at 3.25 x 2 x 0.1866");

    // **Morph is a signed depth per source, and the sources add.** Ticket 13
    // put it back in scope — the reference moved to the Stage 4 and MORPH
    // ASSIGN is on its program panel — and ticket 06 had already measured the
    // storage: an 8-bit offset centred on 127, which is a signed depth by
    // another name.
    {
        const float none[3] = {0.0f, 0.0f, 0.0f};
        const float wheelUp[3] = {0.5f, 0.0f, 0.0f};
        const float wheelDown[3] = {-0.5f, 0.0f, 0.0f};
        const float both[3] = {0.5f, 0.5f, 0.0f};

        const float still[3] = {0.0f, 0.0f, 0.0f};
        const float wheelFull[3] = {1.0f, 0.0f, 0.0f};
        const float allFull[3] = {1.0f, 1.0f, 0.0f};

        near(morphed(0.4f, none, wheelFull), 0.4f,
             "no depth is no change, whatever the wheel does");
        near(morphed(0.4f, wheelUp, still), 0.4f,
             "and no wheel is no change, whatever the depth");
        near(morphed(0.4f, wheelUp, wheelFull), 0.9f,
             "a positive depth at full wheel reaches base plus depth");
        near(morphed(0.8f, wheelDown, wheelFull), 0.3f,
             "and a negative one goes the other way");
        near(morphed(0.4f, both, allFull), 1.0f,
             "two sources add — and the sum stops at the top of the control");
        near(morphed(0.4f, wheelDown, wheelFull), 0.0f,
             "and at the bottom: 0.4 less 0.5 is a clamp, not a wrap");

        // its lamp: none without a Morph, the floor on the set place, full where the sources together can take it
        near(Morph{0.4f}.glow(), 0.0f, "no Morph, no light");
        near(Morph{0.4f, {0.5f}, {0.0f}}.glow(), 0.15f, "at rest: the floor");
        near(Morph{0.4f, {0.5f}, {0.5f}}.glow(), 0.575f, "the wheel half way: half way from the floor");
        near(Morph{0.4f, {-0.2f}, {1.0f}}.glow(), 1.0f, "all the way down: full");
        near(Morph{0.9f, {0.5f}, {0.1f}}.glow(), 0.575f, "of the way there is: 0.9 has 0.1 to go");
        near(Morph{1.0f, {0.5f}, {1.0f}}.glow(), 0.15f, "none to go: the floor");
        near(Morph{0.4f, {0.2f, 0.2f}, {1.0f, 0.0f}}.glow(), 0.575f, "two sources, one of them there: half");
        near(Morph{0.4f, {0.4f, -0.4f}, {1.0f, 1.0f}}.glow(), 0.15f, "two that cancel: the control is where it was set");
    }

    if (failures == 0) std::cout << "  PASS\n";
    return failures == 0 ? 0 : 1;
}
