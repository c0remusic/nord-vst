#pragma once
// The Nord Wave 2's mod wheel directions (wave2-port tickets 65, 66): the ARM's law, from the OS
// v1.24 image run in unicorn (tools/wave2/w2_wheel.py) and its listing.
//
// - Three switches, FltWhlDir 0xC2, OscWhlDir 0xAE, LFOWhlDir 0x9F, none with a CC. At 1 the mod
//   wheel moves its knob (FILTER FREQ, OSC CTRL, LFO AMOUNT) from its value k toward 127 by w / 128
//   of what is left, in 16.16 (wheelMoved; watched at the filter's input word, 0xFE000 at k = 0,
//   w = 16), then the knob's own encoding takes the moved value. At 0 the wheel leaves the knob.
// - They do not combine freely (the FltWhlDir case, 0xC00B88EC..0xC00B8DF0): the mask filter 1,
//   osc 2, LFO 4 goes through the image's table 0xC01D3430 to a mode, and the mode sets the three
//   wheel flags (from 0xC01D3830 / 0xC01D3834 and mode & 1): filter alone, osc alone, LFO alone,
//   or osc and filter (wheelTargets).
//
// VERIFIED (tests/w2_wheel_test.cpp on docs/research/data/wave2/wheel.json): every word the
// three knobs write under the wheel at four knob values and ten wheel values, and the knobs the
// wheel drives at each of the eight masks.
// NOT PORTED: the targets (LFOTarget 0x69, FltTarget 0x6B), which cut the directions only for a
// part in the slot group; the plugin has one part per layer.
// ASSUMED (the plugin, analog-port ticket 24): the moved value reaches the Stage 4 section as its
// knob byte, rounded (wheelByte), through the Stage 4's knob encodings.

#include <cmath>
#include <cstdint>

namespace nordvst::synth::w2 {

// The knobs the wheel drives for the three switches.
struct WheelTargets {
    bool filter = false, osc = false, lfo = false;
};

inline WheelTargets wheelTargets(bool filter, bool osc, bool lfo) {
    static constexpr int kMode[8] = {0, 1, 2, 4, 3, 1, 3, 4};  // 0xC01D3430
    const int mode = kMode[(filter ? 1 : 0) | (osc ? 2 : 0) | (lfo ? 4 : 0)];
    return {.filter = mode == 1 || mode == 4, .osc = mode == 2 || mode == 4, .lfo = mode == 3};
}

// A knob k (0..127) moved by the wheel w (its CC, 0..127), in 16.16.
inline std::int32_t wheelMoved(int k, int w) { return (k << 16) + (w * ((127 - k) << 16)) / 128; }

// The moved knob as the byte the plugin's section takes.
inline int wheelByte(int k, int w) { return int(std::lround(wheelMoved(k, w) / 65536.0)); }

}  // namespace nordvst::synth::w2
