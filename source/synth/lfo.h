#pragma once
// The SYNTH section's LFO (analog-port ticket 13), ported from the Stage 4 firmware: one LFO per
// layer, free-running, as the firmware runs it on two cores once a pass (one call at 2F, two at
// F; arm-tick-timers: no ARM tick enters it).
//
// PNO core 1, 0x121211 (read in listing; oracle: tests/golden/synth_lfo_oracle.h kPno*): each
// slot's phase word steps by the RATE word, a 32-bit turn; when the phase read as phase + 2^31
// falls below its last value (the phase wrapped), the S/H word steps the LCG
// x * 0x0BB38435 + 0x3619636B (the noise's, misc.h). Under MST CLK (patch-nav ticket 21) the slot's
// phase pointer is on the Master Clock's word and its multiplier is the subdivision's
// (fx/master_clock.h): the phase read is the word times it, 32 bits (oracle: kClock*); the slot's own
// phase steps on unread.
//
// ORG core 2, the record block 0x127305 (oracle: kCases / kOut): the wave's routine on the phase,
//   TRIANGLE 0x12538C  2 |x(p + 2^30)| - 1      SAW 0x12539E      -x(p + 2^31)
//   INV SAW  0x1253A7  x(p + 2^31)              SQUARE 0x1253AE   x(p) - x(p + 2^31)
//   S/H      0x1253BA  x(sh)                    x(w) = FLOAT w BY -31 (signed, -1 .. 1)
// plus the bias record[3] (1.0 for OFF, OSC CTRL and FILTER, 0 for PITCH: the ARM's words,
// nd-matrix-1 synth-lfo-arm-words.csv), then the one-pole y = x + c (y' - x), c = record[4]
// (0x3F7DA3C2, the image's, the fx routines' kSmoothing; no ARM writer seen), y' the last
// pass's stored y. Outputs: y as a float word and FIX(y BY 29), the cutoff's input. The core
// computes in its 40-bit registers (32-bit significands, round to nearest even) and stores y
// truncated to 32 bits: the oracle's 294 cases are word for word that, and 147 of them miss
// when computed in float32 (sharc40.h).
//
// The ARM resets the phase when the wave changes (pc 0xC01D4A2C: 0x40000000 for TRIANGLE, 0 for
// the others, VERIFIED run, nd-matrix-1 synth-knob-laws.csv); whether a note-on resets it is not
// known (no capture of one): free-running here. The S/H seed is the image's 0x1267 (ASSUMED:
// the boot's passes move it; which word a layer starts on is not traced).

#include "synth/adr.h"
#include "synth/misc.h"
#include "synth/osc_env.h"
#include "synth/sharc40.h"

#include <bit>
#include <cmath>
#include <cstdint>

namespace nordvst::synth {

namespace lfo_words {
// RATE: the ARM's phase step a pass for the knob's 0..127 byte, ns4_bank0_CODE.bin @0x27AA90
// (u32 value << 8; the same words in the Wave 2 v1.24 ARM @0x1AA0C4), VERIFIED run for 127
// bytes (nd-matrix-1 synth-knob-laws.csv). At 21 701 passes a second, 0.028 .. 523 Hz: 124 of
// the display's 128 strings to the digit.
inline constexpr std::uint32_t kRate[128] = {
    0x00001600, 0x00001800, 0x00001A00, 0x00001C00, 0x00001F00, 0x00002100, 0x00002400, 0x00002700,
    0x00002A00, 0x00002D00, 0x00003100, 0x00003500, 0x00003900, 0x00003E00, 0x00004300, 0x00004800,
    0x00004E00, 0x00005400, 0x00005B00, 0x00006200, 0x00006A00, 0x00007300, 0x00007C00, 0x00008600,
    0x00009100, 0x00009C00, 0x0000A900, 0x0000B600, 0x0000C500, 0x0000D500, 0x0000E600, 0x0000F800,
    0x00010C00, 0x00012200, 0x00013900, 0x00015200, 0x00016D00, 0x00018B00, 0x0001AA00, 0x0001CC00,
    0x0001F100, 0x00021900, 0x00024400, 0x00027300, 0x0002A500, 0x0002DB00, 0x00031600, 0x00035500,
    0x00039900, 0x0003E300, 0x00043300, 0x00048900, 0x0004E600, 0x00054A00, 0x0005B700, 0x00062C00,
    0x0006AA00, 0x00073300, 0x0007C600, 0x00086600, 0x00091200, 0x0009CC00, 0x000A9500, 0x000B6E00,
    0x000C5800, 0x000D5500, 0x000E6600, 0x000F8D00, 0x0010CC00, 0x00122400, 0x00139800, 0x00152A00,
    0x0016DC00, 0x0018B000, 0x001AAA00, 0x001CCD00, 0x001F1B00, 0x00219900, 0x00244900, 0x00273100,
    0x002A5400, 0x002DB800, 0x00316100, 0x00355500, 0x00399A00, 0x003E3700, 0x00433200, 0x00489300,
    0x004E6300, 0x0054A900, 0x005B7000, 0x0062C200, 0x006AAB00, 0x00733500, 0x007C6E00, 0x00866400,
    0x00912700, 0x009CC600, 0x00A95300, 0x00B6E100, 0x00C58500, 0x00D55600, 0x00E66A00, 0x00F8DC00,
    0x010CC900, 0x01224E00, 0x01398C00, 0x0152A600, 0x016DC300, 0x018B0B00, 0x01AAAC00, 0x01CCD400,
    0x01F1B900, 0x02199200, 0x02449C00, 0x02731800, 0x02A54C00, 0x02DB8600, 0x03161700, 0x03555800,
    0x0399A900, 0x03E37300, 0x04332500, 0x04893900, 0x04E63000, 0x054A9900, 0x05B70C00, 0x062C2E00,
};
inline constexpr std::uint32_t kSeed = 0x1267u;   // the S/H word, DM(0xB0110), the image's
}  // namespace lfo_words

// One slot of PNO core 1 (0x121211): the phase and the S/H word.
struct LfoPhase {
    std::uint32_t phase = 0;
    std::uint32_t last = 0x80000000u;   // the last phase + 2^31 (DM(0xB0104)), the wrap's test
    std::uint32_t sh = lfo_words::kSeed;

    // One pass: the phase the shaper reads, the slot's own or, under MST CLK, `*clock` times `times`.
    std::uint32_t step(std::uint32_t rate, const std::uint32_t* clock = nullptr, std::uint32_t times = 1) {
        phase += rate;
        const std::uint32_t read = clock != nullptr ? *clock * times : phase;
        const std::uint32_t v = read + 0x80000000u;
        if (std::int32_t(v) < std::int32_t(last)) sh = noiseStep(sh);   // the noise's LCG (misc.h)
        last = v;
        return read;
    }

    // The wave changes to `w`: the ARM writes the phase word alone (0xC01D4A2C, the capture's
    // one write, DM(0xB00FE)), 0x40000000 for TRIANGLE and 0 for the others. The wrap's test
    // keeps its last value, so the next step may count the jump as a wrap and step the S/H
    // word, as the firmware's would.
    void restart(int w) { phase = w == 0 ? 0x40000000u : 0u; }
};

// One record of the synth core's block (0x127305): the wave, the bias, the smoother.
struct LfoShaper {
    static constexpr int kWaves = 5;   // the panel's order: TRIANGLE, SAW, INV SAW, SQUARE, S/H
    float state = 0.0f;                // record[5]: the last pass's y, as stored (0 at start ASSUMED)

    struct Out {
        float y;               // the float word (DM(0xC1E34))
        std::int32_t fixed;    // FIX(y BY 29) (DM(0xC1E36)): 1.0 is 2^29
    };

    // The wave's routine on `phase` (S/H on `sh`) plus `bias`, as the core's register holds it.
    // The waves themselves are exact in 32 bits (FLOAT of a word, its double, +-1).
    static double target(int w, std::uint32_t phase, std::uint32_t sh, float bias) {
        using namespace sharc40;
        double x;
        switch (w) {
        case 0: x = std::fabs(fromWord(phase + 0x40000000u)) * 2.0 - 1.0; break;
        case 1: x = -fromWord(phase + 0x80000000u); break;
        case 2: x = fromWord(phase + 0x80000000u); break;
        case 3: x = std::int32_t(phase) >= 0 ? 1.0 : -1.0; break;   // x(p) - x(p + 2^31), exactly +-1
        default: x = fromWord(sh); break;                           // S/H
        }
        return add(x, bias);
    }

    // The one-pole from the stored state `state` toward `x` at `c`, in the core's registers.
    static double smooth(double x, double state, float c) {
        using namespace sharc40;
        return add(x, mul(c, add(state, -x)));
    }

    // One pass: the wave plus `bias`, smoothed at `c` (record[4], fx::sharc::kSmoothing, the
    // routines' one-pole word).
    Out pass(int w, std::uint32_t phase, std::uint32_t sh, float bias, float c = fx::sharc::kSmoothing) {
        const double y = smooth(target(w, phase, sh, bias), state, c);
        state = adr_detail::storeF32(y);
        return {state, std::int32_t(fx::sharc::fixBy(y, 29))};
    }
};

// One layer's LFO, a pass at a time: PNO core 1's slot steps, then the synth core's record reads
// the stepped phase and S/H word (ASSUMED: the same pass; the bus between the cores may lag it
// one pass, 46 us, not traced).
struct Lfo {
    LfoPhase phase;
    LfoShaper shaper;

    LfoShaper::Out pass(int wave, std::uint32_t rate, float bias, const std::uint32_t* clock = nullptr, std::uint32_t times = 1) {
        const std::uint32_t read = phase.step(rate, clock, times);
        return shaper.pass(wave, read, phase.sh, bias);
    }
};

// LFO DEST in the ARM's order (kLFODst 0..3, nd-matrix-1 synth-lfo-arm-words.csv). Each
// destination's words, as the ARM writes them for AMOUNT's byte (VERIFIED run, amt 0, 32, 64,
// 127): the bias record[3] DM(0xC13A9), 1.0 but for PITCH's 0; OSC CTRL's depth DM(0xE02F0), the
// float amt / 254; PITCH's DM(0xE02EA), kPitchTaper[amt] / 128 as a fraction; FILTER's DM(0xE02EB),
// amt / 127 x 2^30.
enum class LfoDest { Off, OscCtrl, Pitch, Filter };

inline float lfoBias(LfoDest d) { return d == LfoDest::Pitch ? 0.0f : 1.0f; }
inline float lfoShapeDepth(int amount) { return float(amount) / 254.0f; }
inline std::int32_t lfoCutoffDepth(int amount) { return std::int32_t(float(amount) / 127.0f * 0x1p30f); }

// FILTER: the semitones the LFO adds to the cutoff index, ((depth x FIX(y BY 29)) >> 31) << 2 in
// index units of 2^24 a semitone (nd-matrix-1 fw_cutoff_env.rs, VERIFIED on the oracle's D207
// rows within 0.01). With the bias, y is 0 .. 2: the LFO opens the cutoff, up to 128 x amt / 127.
inline float lfoCutoffSemitones(std::int32_t depth, std::int32_t fixed) {
    return float(double(((std::int64_t(depth) * fixed) >> 31) << 2) * 0x1p-24);
}

// What a pass's output `o` moves at `amount` on its destination: the pitch in octaves, the
// cutoff index in semitones, the shape word. PITCH is kPitchTaper[amt] x y semitones, y bipolar
// (bias 0): the depth is the ARM's word, the law ASSUMED (nd-matrix-1's engine; the firmware's
// reader of the LFO's pitch is not located; taken with the user's agreement for ticket 13,
// 2026-12-02). OSC CTRL's offset goes on the shape word before the clip (block 0x126926).
struct LfoMove {
    float octaves = 0.0f, cutoff = 0.0f, shape = 0.0f;
};
inline LfoMove lfoMove(LfoDest d, int amount, LfoShaper::Out o) {
    switch (d) {
    case LfoDest::OscCtrl: return {.shape = lfoShapeDepth(amount) * o.y};
    case LfoDest::Pitch: return {.octaves = osc_env_words::kPitchTaper[amount] * o.y / 12.0f};
    case LfoDest::Filter: return {.cutoff = lfoCutoffSemitones(lfoCutoffDepth(amount), o.fixed)};
    default: return {};
    }
}

}  // namespace nordvst::synth
