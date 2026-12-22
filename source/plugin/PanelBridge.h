// What the panel's controls mean to the engine.
//
// **Framework-free, and takes numbers rather than a parameter tree.** The
// translation from a control's position to an engine setting is where the
// decisions live, and they are the kind that is wrong silently. Keeping it out of
// JUCE means its test builds in a second, needs no content and renders no
// audio, so the decisions can be argued one at a time.
//
// Reading the tree stays in the processor, which is the only thing that has
// one, and `tests/panel_params_test.cpp` covers the tree itself.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace nordvst::panel {

/** **The fixed gains of the Stage 4**, each side of a layer's effects (docs/effects-spec.md, "PIANO's
    level" and "SYNTH's level"); MASTER LEVEL acts after both (fx/master.h).

    kToConverter: the master's 0.1866 and the converter's doubling, on every layer.
    kSynthIn: the FX chip takes the SYNTH bus at 0.25. kSynthOut: the layer's 3.25.
    kPianoIn: from the stroke to its effects, the record's 0.21875 on a ring of 2 and the FX chip's
    1.14. kPianoOut: the layer's 2.5. */
inline constexpr float kToConverter = 0.1866f * 2.0f;
inline constexpr float kSynthIn = 0.25f;
inline constexpr float kSynthOut = 3.25f * kToConverter;
inline constexpr float kPianoIn = 2.0f * 0.21875f * 1.14f;
inline constexpr float kPianoOut = 2.5f * kToConverter;

/** The three things a Morph can be driven from, and the MIDI each is.

    The panel draws WHEEL, A.T. and CTRLPED — the Stage's three — and a plugin
    in a DAW has all three by MIDI: **CC 1**, channel pressure, and **CC 11**.
    CC 11 is expression rather than CC 4's foot controller because expression is
    what a control pedal sends by default on every board this would be played
    from, and nothing here can measure which a Nord expects. Declared. */
enum class MorphSource { wheel, aftertouch, pedal };
inline constexpr int kMorphSourceCount = 3;

/** A control's position once its Morphs are added.

    **Signed depth, and it clamps rather than wraps.** Ticket 06 measured the
    hardware's storage as an 8-bit offset centred on 127, which is a signed
    depth by another name; `depth` here is that, normalised to -1 .. 1. Two
    sources at once add, which is what makes a wheel and a pedal usable
    together, and the sum is clamped because a control has ends. */
[[nodiscard]] inline float morphed(float base, const float* depths,
                                   const float* sources) {
    float value = base;
    for (int i = 0; i < kMorphSourceCount; ++i) value += depths[i] * sources[i];
    return value < 0.0f ? 0.0f : (value > 1.0f ? 1.0f : value);
}

/** A control and its Morphs as the panel shows them: where it is `set`, each source's depth and where that source
    stands. */
struct Morph {
    float set = 0.0f;
    std::array<float, kMorphSourceCount> depths{}, sources{};

    [[nodiscard]] bool any() const { return depths != decltype(depths){}; }
    /** Where the Morphs have it now. */
    [[nodiscard]] float now() const { return morphed(set, depths.data(), sources.data()); }
    /** Where source `s` alone, all the way, takes it. */
    [[nodiscard]] float end(int s) const { return std::clamp(set + depths[std::size_t(s)], 0.0f, 1.0f); }
    /** How bright its lamp is: 0 without a Morph, else from kGlowFloor, on its set place, to 1, as far from it as
        its sources together take it. Sources that pull apart dim it as they cancel. */
    [[nodiscard]] float glow() const {
        if (!any()) return 0.0f;
        float up = set, down = set;
        for (const float d : depths) (d > 0.0f ? up : down) += d;
        const float reach = std::max(std::min(up, 1.0f) - set, set - std::max(down, 0.0f));
        return reach > 0.0f ? kGlowFloor + (1.0f - kGlowFloor) * std::min(std::abs(now() - set) / reach, 1.0f) : kGlowFloor;
    }
    static constexpr float kGlowFloor = 0.15f;   // the user's choice of 2026-12-22: a lamp lit still says "has a Morph"
};

}  // namespace nordvst::panel
