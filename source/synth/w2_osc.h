// Wave 2 voice core: the oscillator of channel 0 (wave2-port ticket 18), ported from the SHARC
// listing of image 1 core 1 and held to the oracle's goldens (docs/research/data/wave2/osc.json,
// tools/wave2/w2_osc.py; wave2-firmware.md 2.2.14).
//
// The channel routine 0x12142D..0x1214CE runs two lanes at once (PEx, PEy), each with two
// oscillators; per pass it writes four samples per lane, DM(0xC23B3 + 2k + lane), k = 0..3.
// - Increment of oscillator o, lane l: FIX(pitch increment * ratio[o][l], DM(0xC225A) = 31), the
//   ratios DM(0xC1D8A + 2o + l) (1 in the default program). The pitch increment is
//   w2::Pitch::increment().
// - 0x12474C, one oscillator: phase words p + inc, p + 2 inc, p + 3 inc, p + 4 inc (32-bit wrap;
//   the last is the new phase). Per sample, u = (p xor 0x80000000) / 2^31 (a saw in [-1, 1)) and
//   x = min(1, |p / 2^31 * 0.5 / inc|), the distance to the wrap in increments: the sample is
//   (u - copysign((1 - x)^2, u)) * g, a two-sided parabolic correction at the wrap. The gain
//   g = -((clip(0.3456 - inc, +-0.1152) + 0.1152) * 4.3402) (1 up to inc 0.2304, then falling to 0
//   at 0.4608); 0.5 / inc by RECIPS and two Newton steps. Every float operation is rounded in
//   the 40-bit register.
// - Mix: lane l's oscillator 1 sample times DM(0xC1D9A + l), plus the other lane's times
//   DM(0xC1D9C + other), stored; then plus its oscillator 2 sample times DM(0xC1D9E + l), plus
//   the other lane's oscillator 2 times DM(0xC1DA0 + other); stored, reloaded, times
//   DM(0xC1DBA + l), stored. Default program: 1 / 0 / 1 / 0, oscillator 2 at 0, out 0.25.
// - The routine does not run on the key on's pass (another routine runs on the channel; run):
//   the caller skips step() there; the phases hold.
// - Key-on phase reset (ticket 31): with DM(0xC20AA + l) = 1, the key on zeroes oscillator 1's
//   phase of lane l (run, one flag at a time); the boot has both at 0, a bank 0 wave 0 edit sets
//   both. DM(0xC20BA/0xC20BB), set by the same edit, change nothing on channel 0 (run).
// The routine starts on the channel at pass 17 of the boot words' replay (run: 2480 runs by pass 2496).
// The sine routine 0x120B1D..0x120BF7 (ticket 31; bank 0 wave 0, wave2-firmware.md 2.2.28) is the
// same frame around another core, 0x12495B: the phases are offset by a quarter cycle
// (p - 0xC0000000), x = |p / 2^30| - 1 is a triangle in [-1, 1], and the sample is
// x * (((c18 x^2 + c16) x^2 + c14) x^2 + c12), sin(pi x / 2) with the image's constants
// DM(0xC2268..0xC2277). Its gain comes from the pitch increment itself,
// g = (clip(0.6912 - inc, +-0.2304) + 0.2304) * 2.1701, 1 up to 0.4608 and 0 from 0.9216, and is
// applied once at the end: out = b * (g * DM(0xC1DBA + l)).
// The routine 0x120FB5 (ticket 32; bank 0 wave 1, wave2-firmware.md 2.2.29) is the same frame
// around the core 0x124901, called twice per oscillator: on the phases, then on the phases minus
// 0x80000000; the sample is the first minus the second. The core gives u^2 - c (1 - x)^3, u and
// x as the saw's, c = inc * 4/3 with inc the pitch increment DM(0xC23A5): the difference of two
// half-cycle-apart parabolas, a triangle. The core scales its c in place (F6 *= 4/3) and the
// routine does not reload it, so the second call runs on inc * (4/3)^2. 0.5 / inc from the pitch
// increment, stored. The gain is the saw's, (clip(0.3456 - inc, +-0.1152) + 0.1152) * 4.3402,
// applied once at the end as the sine's.
// The routine 0x1216B0 (ticket 33; bank 0 waves 3..5, wave2-firmware.md 2.2.30) is the saw's frame
// around the core 0x1247F6: per oscillator, minus the saw (gain g) on the phases, plus the saw on
// the phases minus w = 2 * DM(0xC1D46) (32-bit wrap): a pulse of width w. The saw is 0x12474C's,
// with g positive and the same knee; the first sum is stored, the second added to it. DM(0xC1D46)
// is read through I1 = DM(0xC122D), a pointer the voice sets (DM(-12, 0xC1D52)) at its first key
// on; before it I1 = 0 and the routine reads DM(0xFFFFFFF4), 0 in the oracle: w = 0, and the two
// saws cancel but for the store's rounding (run).
// The routine 0x1249A2 (ticket 35; bank 0 wave 6, and types 11, 12, 36, 47) stores 0 to the four
// samples of each lane and returns: no increment, no phase step, no mix (wave2-firmware.md 2.2.32).
// The routine 0x121105 (ticket 37; bank 0 wave 7, wave2-firmware.md 2.2.35) is the triangle's two
// parabola cores with a moving offset. Per lane, from the fixed increment of oscillator 1
// (inc = FLOAT(DM(0xC23A7 + l)) * 2^-31): the saw's gain g; x = clip(m1 + m2, +-1), m1 and m2 the
// words DM(0xC23CB + l) and DM(0xC23CD + l) the modulation routine 0x125E59 stores each pass;
// sh = x * (1 - clip(1.5 inc, +-1)); the offset 2 * FIX(sh - 1 BY 30); 0.5 / inc and
// 1 / (1 - sh^2) by RECIPS and two Newton steps, both stored. Each oscillator: the core on its
// phases (c = inc, stored, of oscillator 1 for both), stored, minus the core on the phases minus
// the offset. Output gain: out * g * 1 / (1 - sh^2). sh = 0 is the triangle.
// The routine 0x1214CF (ticket 40; bank 0 wave 8, wave2-firmware.md 2.2.38) is the saw's frame
// with 0x12474C called twice per oscillator at half gain (R6 = 0.5): on the phases, stored, and on
// the phases plus off = 2 * FIX(-c BY 30), c the shape word DM(0xC23BB + l); the sample is the sum.
// Mix and output gain as the saw's.
// The routine 0x1215CC (ticket 41; bank 0 wave 9, wave2-firmware.md 2.2.39) is the pulse's frame
// (core 0x1247F6) at gain 0.7 (R6 = 0x3F333333), its width moved by the shape words: per lane,
// L = 1 - clip(5.5 inc, +-1) (inc oscillator 1's increment, in the register),
// x = clip(clip(m1, +-L) + m2, +-1), w = 2 * FIX(x BY 30) - 0x80000000 (half a cycle at x = 0);
// output gain -DM(0xC1DBA + l).
// The routine 0x122B5E (ticket 42; bank 0 wave 10, wave2-firmware.md 2.2.40) is the sine core
// 0x12495B on a squeezed phase. Per lane, from oscillator 1's increment inc (in the register): the
// sine's gain g; K = 1 + 15 c^2, c the shape word DM(0xC23BB + l); k = min(max(0.182 / inc, 1), K)
// and 1 / k by RECIPS and two Newton steps, both stored. Each sample: the core on
// 2 * FIX(clip(p / 2^31 * k, +-1) BY 30) (no quarter-cycle offset), minus (1 - 1 / k). Output
// gain -g * DM(0xC1DBA + l). At c = 0, k = 1: the sine, half a cycle from the wave 0 sine's phase.
// The routine 0x121E16 (ticket 43; bank 0 wave 19, wave2-firmware.md 2.2.41): per lane,
// v = 2^(4c) from the table DM(0xC086A) (index FIX(c BY 30) >> 23, linear between entries), c the
// shape word DM(0xC23BB + l); a bias s / d, s the sine core on (FIX(v BY 26) << 5) + 2^30 and
// d = 2 pi v (1 - v^2) (s = 1, d = 4 where d is 0); the saw's gain on inc * v. Each oscillator:
// the sine core on the phase times v (FIX(p 2^-37 v BY 31) << 6), stored, times the window
// 0.5 (1 - the core on the phase itself), plus the bias. Mix into cleared words; out * g.
// The routine 0x121F96 (ticket 44; bank 0 wave 20, wave2-firmware.md 2.2.42): v as 0x121E16's;
// c = pitch increment * v, stored, the saw's gain on it and 0.5 / c. Each oscillator: the
// triangle's two parabola cores (0x124901, c scaled in place) on the phases times v
// ((p * FIX(v BY 25)) SSFR << 6), times the window 0.5 (1 - sine core on the phase). Mix into
// cleared words; out * g; then a one-pole DC blocker on the four samples of each lane,
// y = (x - x') + k y', k = DM(0xC268A) = 0x3F7F9DB2, its state at DM(0xC2682 + l), DM(0xC2684 + l).
// The routine 0x1222EB (ticket 45; bank 0 wave 21, wave2-firmware.md 2.2.43): a saw synced to the
// oscillator at v = 2^(4c) times its frequency. Per lane: c = pitch increment * v, the saw's gain on
// it; n = TRUNC v, fr = v - n; m = FIX(v BY 25); 0.5 / inc and 0.5 / (inc v); off = FIX(-1/v BY 31).
// Each sample: u = the phase times m (UUF, << 7, xor 2^31) as a saw, minus its wrap correction
// (1 - min(1, |q h|))^2 with q the same on the phase plus off clipped at n 2^25; and the master
// phase's correction times -fr; out * -g.
// The routine 0x122515 (ticket 46; bank 0 waves 22..24, wave2-firmware.md 2.2.44): a soft pulse at
// v = 2^(4c) times the frequency, faded by a soft pulse of the master phase, then 0x121F96's DC
// blocker. Per lane: fi = FLOAT inc, c = fi * v; the width w = 2 (FLOAT DM(-12, I1) - 0.5), I1 bound
// by the first key on (DM(0xC1D46) then, 0 before), both lanes;
// wc = w clipped at 1 - 4c; edges a1 = 0.5 wc + 0.5, a2 = 0.5 - 0.5 (1 - 4 fi) (clipped);
// slopes k1 = max(0.5 / c, 2), k2 = max(0.5 / fi, 2); gains g(c), g(fi), (1 - |w|) / (1 - |wc|).
// soft(x, a, k) = sign(d) (1 - (1 - min(1, |d k|))^2), d = |x| - a. Each sample:
// (0.5 soft(p, a2, k2) + 0.5) (soft(q, a1, k1) - 1) + 1 + wc, q = (p UUF FIX(v BY 25)) << 7 plus
// the width word. Mix into cleared words; out * g(fi) * g(c) * the ratio.
// The routine 0x123277 (ticket 47; bank 0 wave 25, wave2-firmware.md 2.2.45): 0x122515's soft pulse
// at v times the frequency (edge 0.5, no width), times g(c), plus 1, faded by the master's soft
// pulse, times the master's saw scaled by g(fi) minus 1, plus 1 - 0.5 a2 / (1 - a2). Mix into
// cleared words; out * -0.5 g(fi).
// The routine 0x123535 (ticket 48; bank 0 wave 26, wave2-firmware.md 2.2.46): 0x123277's with the
// slave at 2v, times a second soft pulse at v / 2 (its phase a quarter on, scaled by g(c / 4),
// plus 1), the master's fade 0.25 soft + 0.25, and the constant 1 - a2 / (2 (1 - a2)).
// The routine 0x1238A2 (ticket 49; bank 0 wave 27, wave2-firmware.md 2.2.47): 0x123277's slave
// pulse with v read at 0.75 c and doubled (2^(3c + 1)), faded by a soft pulse (edge 0.5) of the
// master phase a quarter on less two increments, minus 1 - 0.5 a2 / (1 - a2) (a2 = 0.5); no saw.
// Mix into cleared words; out * g(fi).
// The routine 0x1227D8 (ticket 50; bank 0 wave 28, wave2-firmware.md 2.2.48): a sine through one
// pole. Per lane: a = 0.987 - 4 FLOAT inc (0 if negative), b = a c; each sample
// cos / (1 + b^2 + 2 b sin), cos and sin the sine core on the phase plus a quarter and on the
// phase. Mix; out * the sine's gain * (1 - 0.85 b).
// The routine 0x122998 (ticket 51; bank 0 wave 29, wave2-firmware.md 2.2.49): 0x1227D8's with
// a = 0.98 - 8 FLOAT inc, the gain 1 - 0.7 b, b^2 and 2 b from the register, and sin on twice the phase.
// The routine 0x122CE0 (ticket 52; bank 0 wave 30, wave2-firmware.md 2.2.50): a sine on a bent
// phase. Per lane: w = (1 - (1 - c)^2) (1 - CLIP 5.5 FLOAT inc); each sample, x = FLOAT p:
// y = (x + 1) / (1 - w), or (x - 1) / (1 + w) once that reaches 1; the sine core on y 2^31.
// Mix; out * the sine's gain.
// The routine 0x122E82 (ticket 53; bank 0 wave 31, wave2-firmware.md 2.2.51): 0x122CE0's w; each half
// period on its own: x = FLOAT(p without its top bit), y = min(1, x / (1 - w)), the word y 2^31 less
// 2^31 in the second half; the sine core on it.
// The routine 0x123036 (ticket 54; bank 0 wave 33, wave2-firmware.md 2.2.52): 0x122CE0's bent sine
// on the pitch increment, a quarter on, plus (2 / pi) w; plus two cubic bumps
// (1 - min(1, |x| 0.5 / inc))^3 (2 / 3) pi (1 / (1 - w) - 1 / (1 + w)) inc, at the phase plus a half
// and plus w 2^31. Mix into cleared words; out * the saw's gain.
// The routine 0x120BF8 (ticket 55; bank 0 wave 34, wave2-firmware.md 2.2.53): a folded sine.
// Per lane: P(c), a quartic in the shape word, and the bump's 1 / (2 pi inc). Each sample
// a = |sine (1 + c) + 1 - c|, plus a cubic bump (1 - min(1, a / (2 pi inc)))^3 (2 / 3) pi inc,
// minus P(c). Mix into cleared words; out * the saw's gain; then 0x121F96's DC blocker.
// The routine 0x120D87 (ticket 56; bank 0 wave 35, wave2-firmware.md 2.2.54): the sine of a
// clipped ramp. Per lane m = min(max(0.182 / inc, 2), 2 + 14 c^2). Each sample the sine core on
// FIX(CLIP(x m BY 1) BY 30), plus (2 / pi) / m; plus two cubic bumps scaled by -(pi / 4) m (2 / 3)
// inc, at the phase plus and minus 2^31 / m. Mix into cleared words; out * -2 * the saw's gain.
// The routine 0x121290 (ticket 57; bank 0 wave 36, wave2-firmware.md 2.2.55): 0x121105's two
// parabola cores, summed rather than differenced, offset by c 2^31 (c the shape word), c reloaded
// before each call; plus (2 / 3)(inc^2 - 1). Output gain: out * g * 2 / (1 + (1 - c)^2 - c^2 / 2).
// The routine 0x121CD0 (ticket 58; bank 0 wave 37, wave2-firmware.md 2.2.56): a sine gated by a
// second one. Per lane r = 0.5 v, v as 0x121E16's; oscillator 2 runs at inc r (clipped to 0.5)
// and gives the window w = y^3 g2 + 0.25 (1 - g2), y = 0.5 sine + 0.5, g2 the saw's gain on inc r;
// oscillator 1 the sine times w times 1.5 g. 0x121F96's DC blocker, then a mix of its own: one
// source per lane, direct plus cross, times out.
// The routine 0x121AEF (ticket 59; bank 0 wave 38, wave2-firmware.md 2.2.57): white noise. Per lane
// four steps of the LCG x = x * 0x0BB38435 + 0x3619636B (DM(0xC2BC2..0xC2BC3)) on the state
// DM(0xC3A6A + l), each FLOAT x * 2^-31; 0x121CD0's mix. The state is one for all sixteen
// channels in the firmware, each drawing in turn; here it is the oscillator's own (setNoise).
// The routine 0x121B47 (ticket 60; bank 0 wave 39, wave2-firmware.md 2.2.58): pink noise, Voss's
// rows. Per lane and sample the counter DM(5 + l, I2) steps; a draw goes to the row of the
// counter's trailing zeros (masks 0x3FF down to 1: row 0 when a multiple of 1024, row 9 when
// even but not of 4, none when odd), ten rows at DM(DM(-21, I3) - 32 + 2 r + l); the sample is
// (the rows' sum + a second draw) * 0.2. 0x121F96's DC blocker, then 0x121CD0's mix. The key on
// clears the counter (0x1206DA), not the rows.
// The routine 0x12176B (ticket 61; bank 0 waves 13..17, wave2-firmware.md 2.2.59): three saws per
// lane. Increments, as floats: m0 f, (r1 c + 1 - c) m1 f, (r2 c + 1 - c) m2 f, f = pitch increment
// * r0, r the record's ratios, c the shape word, m the multiples DM(0xC1D32..0xC1D34) read through
// I1 (0 before the first key on). Each saw on its own phase DM(0xC26E2 + 2o + l) (the image's start
// values), its own 0.5 / inc and the saw's gain on its increment, the wrap correction as
// 0x12474C's but rising; summed into cleared words through the record's mix, both weights times
// this lane's gain; out * DM(0xC1DBA + l).
// The routine 0x121884 (ticket 62; bank 0 wave 18, wave2-firmware.md 2.2.60): eight saws per lane, a
// detuned ensemble. Spread s = 0.35 (c' + 2 c'^4), c' = c + 0.06, c the shape word; increment i
// (r_i s + 1 - s) times the pitch increment, r the record's eight ratios. One 0.5 / inc and one
// gain, both from the pitch increment; 0x12176B's rising saw on the stack phases; the record's
// mix without gain into cleared words; out * DM(0xC1DBA + l) * the gain.
// The routine 0x1219B4 (ticket 63; bank 0 wave 40, wave2-firmware.md 2.2.61): 0x121884 with seven
// soft squares in place of the eight saws, each 0x122515's soft pulse at 0.5 on the rising phase.
// The routine 0x12406F (ticket 83; bank 2, the WAVE TABLES category, wave2-firmware.md 2.2.78) plays a
// table of the ARM image (w2_wavetable.h) at half rate, then upsamples. VERIFIED (run, 9 cases of
// tools/wave2/w2_wavetable.py, every word of every pass), but for the samples' sign:
// - the pitch increment clipped at +-0.5 and stored; each oscillator's increment FIX(p * ratio BY 31);
//   the saw's gain on the clipped p;
// - the key entry: x = FIX(CLIP 2p BY 0x3F7FF972 BY 31), e = EXP x (-(leading zeros - 1)), the three
//   bits under x's leading one f; key = max(0, 8 * -max(e, -15) - f); the entry's first two words
//   {start, cycle length n} read through DM(-17, I1), the voice's directory (0x97310 for voice 0);
// - per oscillator, the phases p + inc and p + 3 inc (p + 4 inc kept): the product phase * n
//   (UUF), its high word the sample index i, the top 9 bits of its low word the phase f; the
//   sample is sum_k 2 s[start + i + k] c[f + 512 k] (SSF, 80-bit accumulator, high word), s the
//   table's 16-bit samples, sign-extended, c the interpolation table; FLOAT BY -14, stored.
//   Sign-extended: the voice core's boot sets MODE1's bit 14, SSE (0x125377 BIT SET MODE1 0x1C04000,
//   VERIFIED by listing; no write of the voice core clears it), which sharc-org does not model: it
//   loads short words zero-extended, so the goldens hold setSignExtend(false), and the signed load
//   itself is INFERRED, not run (ticket 90, wave2-firmware.md 2.2.80);
// - the saw's mix (direct plus the other lane's cross, both oscillators) of the two half-rate
//   samples, times out and the gain, each stored twice: k = 0, 1 and k = 2, 3;
// - three sections of one biquad (transposed direct form II, the voice image's DM(0x96000..0x96004),
//   b0, b1, b2, a1 = 0, a2: a half-band low-pass) in place on the four samples, the state per
//   section and lane at DM(0xC23BD + 4 s + l), DM(0xC23BF + 4 s + l).
// ASSUMED: the shift DM(-16, I1) (DM(0xC1D42) for voice 0: the key index and the increments are
// shifted by it) is 0 (every run); before the first key on (I1 = 0) the samples read 0, as the
// oracle's DM(0..) gives (run: the output is 0 then); a read past the record's last sample reads 0
// (no directory entry reaches it in the 55 records: the test checks); ABS x for p < 0, and EXP 0 =
// -31 for p = 0 (no case reaches either: every note gives p > 0). Held at ratio 1 and the default
// mix only (lane 1 copies lane 0's oscillator 1): the half-rate samples of both oscillators and
// lanes are compared before the mix, the ratios and mix weights themselves are not swept.
// Not ported: what the later routines do to the samples (the filter 0x124D66 rewrites them in place).
// The routine 0x1241F5 (ticket 94; bank 0 waves 41, 42, 44, wave2-firmware.md 2.2.81): 0x12406F's
// table read, mix and half-band filter on four oscillators per lane, detuned as 0x121884's ensemble:
// s = 0.75 (c' + 2 c'^4), c' = c + 0.06, c the shape word DM(0xC23BB + l); oscillator o's increment
// (r_o s + 1 - s) 2p as a stored float, p the pitch increment clipped at 0.5, r the record's ratios;
// each oscillator steps its stack phase (DM(0xC26E2 + 2o + l)) twice a pass, a table sample after
// each step. The key entry is 0x12406F's without the shift DM(-16, I1). VERIFIED (run, 12 cases of
// tools/wave2/w2_ensemble.py, every word of every pass) on zero-extended samples, as 0x12406F's.
// The routine 0x121C68 (ticket 94; bank 0 wave 43, 2.2.81): 0x121AEF's draws, each through
// y += (x - y) * 0.0005 (DM(-5 + l, I2), zeroed by the key on: 0x1206CC, run), the sample 64 y;
// 0x121CD0's mix.
// The FM routines (ticket 96; bank 1, wave2-firmware.md 2.2.83): 0x123B22 (Fm, variants 0 and 4)
// runs four sine operators per oscillator, A into B and C into D, out B + D; 0x123DF8 (FmChain,
// variants 1..3) three, A into B into D. Each operator is the sine core on four phases (FIX'd
// ratio x increment, below 0.999), its phase moved by the modulator's sample x index, FIX BY 26,
// ASHIFT 5. The indices are (slope c^2 + offset) x row 0 x the operator's anti-alias gain, clipped
// by row 1 (first) and row 2 (second), the rows read at the pitch sum's key (DM(0xC23A3) >> 25) and
// interpolated by its low bits; c the control word DM(0xC23BB + l). The words, rows, key-on flags
// and offsets are the ARM's per wave (w2_fm_words.py). VERIFIED (run, 34 cases of w2_osc.py: waves
// 0, 63, 300 on 0x123B22, 70 on 0x123DF8; samples and the 16 FM phases every pass). Not checked:
// whether a golden drives a modulation past FIX BY 26's range (fx::sharc::fixBy: all ones, the
// oracle's; the hardware may saturate instead).
#pragma once

#include "fx/sharc.h"
#include "synth/adr.h"
#include "synth/w2_wavetable.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>

namespace nordvst::synth::w2 {

// DM(0xC086A..+0x82), the table 0x121E16 reads (2^(4 i / 128), i = 0..128, then 16 again), as the
// image leaves it (read at the end of pass 2).
inline constexpr std::uint32_t kSqueezeBits[130] = {
    0x3F800000u, 0x3F82D33Cu, 0x3F85B670u, 0x3F88A9F4u, 0x3F8BAE25u, 0x3F8EC360u, 0x3F91EA08u, 0x3F95227Du,
    0x3F986D25u, 0x3F9BCA66u, 0x3F9F3AA9u, 0x3FA2BE5Au, 0x3FA655E6u, 0x3FAA01BFu, 0x3FADC255u, 0x3FB1981Fu,
    0x3FB58395u, 0x3FB98530u, 0x3FBD9D6Fu, 0x3FC1CCD0u, 0x3FC613D7u, 0x3FCA7309u, 0x3FCEEAEFu, 0x3FD37C14u,
    0x3FD82708u, 0x3FDCEC5Bu, 0x3FE1CCA3u, 0x3FE6C878u, 0x3FEBE076u, 0x3FF1153Cu, 0x3FF6676Cu, 0x3FFBD7AEu,
    0x4000B354u, 0x40038A87u, 0x400671C5u, 0x4009696Cu, 0x400C71D7u, 0x400F8B64u, 0x4012B676u, 0x4015F36Eu,
    0x401942B3u, 0x401CA4AAu, 0x402019BFu, 0x4023A25Cu, 0x40273EF1u, 0x402AEFEEu, 0x402EB5C6u, 0x403290F0u,
    0x403681E3u, 0x403A891Cu, 0x403EA717u, 0x4042DC55u, 0x4047295Au, 0x404B8EACu, 0x40500CD5u, 0x4054A460u,
    0x405955DEu, 0x405E21E0u, 0x406308FDu, 0x40680BCDu, 0x406D2AEEu, 0x40726700u, 0x4077C0A4u, 0x407D3884u,
    0x408167A5u, 0x408442D2u, 0x40872E22u, 0x408A29F1u, 0x408D369Bu, 0x40905481u, 0x40938402u, 0x4096C584u,
    0x409A196Bu, 0x409D8020u, 0x40A0FA0Du, 0x40A4879Eu, 0x40A82942u, 0x40ABDF6Bu, 0x40AFAA8Cu, 0x40B38B1Du,
    0x40B78196u, 0x40BB8E73u, 0x40BFB233u, 0x40C3ED57u, 0x40C84062u, 0x40CCABDDu, 0x40D13051u, 0x40D5CE4Bu,
    0x40DA865Cu, 0x40DF5917u, 0x40E44712u, 0x40E950E8u, 0x40EE7736u, 0x40F3BA9Cu, 0x40F91BC0u, 0x40FE9B49u,
    0x41021CF1u, 0x4104FC1Fu, 0x4107EB86u, 0x410AEB83u, 0x410DFC73u, 0x41111EB7u, 0x411452AFu, 0x411798C0u,
    0x411AF151u, 0x411E5CCAu, 0x4121DB95u, 0x41256E21u, 0x412914DBu, 0x412CD037u, 0x4130A0A9u, 0x413486A9u,
    0x413882AFu, 0x413C9539u, 0x4140BEC5u, 0x4144FFD7u, 0x414958F1u, 0x414DCA9Du, 0x41525565u, 0x4156F9D8u,
    0x415BB885u, 0x41609202u, 0x416586E5u, 0x416A97CAu, 0x416FC54Fu, 0x41751015u, 0x417A78C2u, 0x41800000u,
    0x41800000u, 0x3DBCBF3Fu,
};

// Channel 0's record, as the boot and the image leave it. Past the first two oscillators the words
// read are 0x12176B's (oscillator 3) and 0x121884's (all eight).
struct OscRecord {
    // [oscillator][lane], DM(0xC1D8A + 2o + l)
    float ratio[8][2] = {{1, 1}, {1, 1},
                         {std::bit_cast<float>(0x3D593778u), std::bit_cast<float>(0xBD5B43C2u)},
                         {std::bit_cast<float>(0xBD3C8B70u), std::bit_cast<float>(0x3D3E97B9u)},
                         {std::bit_cast<float>(0x3CFE3598u), std::bit_cast<float>(0xBD012716u)},
                         {std::bit_cast<float>(0xBCD53FD5u), std::bit_cast<float>(0x3CD95869u)},
                         {std::bit_cast<float>(0x3C245ACEu), std::bit_cast<float>(0xBC2C8BF5u)},
                         {std::bit_cast<float>(0xB803C490u), std::bit_cast<float>(0x3A0B4EB7u)}};
    // [oscillator][lane], DM(0xC1D9A + 4o + l) and DM(0xC1D9C + 4o + l)
    float direct[8][2] = {{1, 0}, {0, 0}, {0.25f, 0.25f}, {0.25f, 0.25f},
                          {0.25f, 0.25f}, {0.25f, 0.25f}, {0.25f, 0.25f}, {0.25f, 0.25f}};
    float cross[8][2] = {{1, 0}};
    float out[2] = {0.25f, 0.25f};  // DM(0xC1DBA + l)
};

// OSC DUAL 0..3 (CC 39, wave2-port ticket 80): the record the ARM writes to channel 0 in bank 0 for
// each mode (banks 1 and 2 write the same; mode 2 not run in bank 2). VERIFIED: the words of the goldens' `dual1`..`dual3` cases, from the ARM's run
// (wave2-firmware.md 2.2.77; ctest w2_osc holds this table to them). Mode 0 is the boot's.
inline constexpr int kDualModes = 4;
inline OscRecord dualRecord(int mode) {
    OscRecord r;
    if (mode <= 0 || mode >= kDualModes) return r;
    const auto f = [](std::uint32_t w) { return std::bit_cast<float>(w); };
    static constexpr std::uint32_t kRatio[kDualModes - 1][2][2] = {{{0x3F8025E1u, 0x3F7FB44Eu}, {0x3F800000u, 0x3F800000u}},
                                                      {{0x3F804BCBu, 0x3F7F68BEu}, {0x3F7FCDEEu, 0x3F80193Bu}},
                                                      {{0x3F8071C5u, 0x3F7F1D3Fu}, {0x3F7FB44Eu, 0x3F8025E1u}}};
    for (int o = 0; o < 2; ++o)
        for (int l = 0; l < 2; ++l) {
            r.ratio[o][l] = f(kRatio[mode - 1][o][l]);
            if (o == 1 && mode == 1) continue;   // mode 1 leaves oscillator 2 out of the mix
            r.direct[o][l] = f(0x3F6C835Eu), r.cross[o][l] = f(0x3EC3EF15u);
        }
    if (mode > 1) r.out[0] = r.out[1] = f(0x3E3504F3u);
    return r;
}

class Oscillator {
public:
    // The routine's samples, [lane][k].
    using Samples = std::array<std::array<float, 4>, 2>;
    // The half-band low-pass of 0x12406F and of the sample stream's x2 (w2_sample_filter.h): three
    // sections of the biquad DM(0x96000..0x96004), the same words at PM(0x96005..0x96009), in place.
    struct HalfBand {
        static constexpr std::uint32_t kBiquad[5] = {0x3E95F619u, 0x3F15F619u, 0x3E95F612u, 0u, 0x3E2FB0D5u};
        float state[3][2][2] = {};  // [section][s1, s2][lane]
        void run(Samples& x) {
            using adr_detail::round32;
            const double b0 = std::bit_cast<float>(kBiquad[0]), b1 = std::bit_cast<float>(kBiquad[1]),
                         b2 = std::bit_cast<float>(kBiquad[2]), a1 = std::bit_cast<float>(kBiquad[3]),
                         a2 = std::bit_cast<float>(kBiquad[4]);
            for (auto& sec : state)
                for (int l = 0; l < 2; ++l) {
                    double s1 = sec[0][l], s2 = sec[1][l];
                    for (int k = 0; k < 4; ++k) {
                        const double in = x[l][k];
                        const double y = round32(round32(b0 * in) + s1);
                        x[l][k] = store(y);
                        const double t = round32(round32(b1 * in) + s2);
                        s1 = round32(t - round32(a1 * y));
                        s2 = round32(round32(b2 * in) - round32(a2 * y));
                    }
                    sec[0][l] = store(s1), sec[1][l] = store(s2);
                }
        }
    };
    // The channel routine: 0x12142D (the boot's type 2), 0x120B1D (bank 0 wave 0), 0x120FB5
    // (bank 0 wave 1), 0x1216B0 (bank 0 waves 3..5), 0x1249A2 (bank 0 wave 6: silence) or
    // 0x121105 (bank 0 wave 7), 0x1214CF (bank 0 wave 8), 0x1215CC (bank 0 wave 9) or 0x122B5E
    // (bank 0 wave 10), 0x121E16 (bank 0 wave 19), 0x121F96 (bank 0 wave 20), 0x1222EB (bank 0 wave 21)
    // or 0x122515 (bank 0 waves 22..24), 0x123277 (bank 0 wave 25), 0x123535 (bank 0 wave 26),
    // 0x1238A2 (bank 0 wave 27), 0x1227D8 (bank 0 wave 28),
    // 0x122998 (bank 0 wave 29), 0x122CE0 (bank 0 wave 30),
    // 0x122E82 (bank 0 wave 31), 0x123036 (bank 0 wave 33),
    // 0x120BF8 (bank 0 wave 34), 0x120D87 (bank 0 wave 35),
    // 0x121290 (bank 0 wave 36), 0x121CD0 (bank 0 wave 37),
    // 0x121AEF (bank 0 wave 38), 0x121B47 (bank 0 wave 39),
    // 0x12176B (bank 0 waves 13..17), 0x121884 (bank 0 wave 18), 0x1219B4 (bank 0 wave 40),
    // 0x12406F (bank 2), 0x1241F5 (bank 0 waves 41, 42, 44), 0x121C68 (bank 0 wave 43).
    enum class Routine { Saw, Sine, Triangle, Pulse, Silent, Parabolic, SawPair, ShapedPulse, SqueezedSine,
                         WindowedSine, WindowedTriangle, SyncSaw, SyncPulse, SyncPulseSaw,
                         SyncPulsePairSaw, SyncPulseFade, PoleSine,
                         PoleSineDouble, WarpedSine, HalfWarpedSine,
                         BumpedWarpedSine, FoldedSine, ClippedSine,
                         ParabolaSum, GatedSine, WhiteNoise,
                         PinkNoise, SawTrio, SawEnsemble, SquareEnsemble, WaveTable,
                         TableEnsemble, SmoothNoise, Fm, FmChain };

    void set(const OscRecord& r) { rec_ = r; }
    void setRoutine(Routine r) { routine_ = r; }
    // The key on's flag and offset of phase word `slot` (0..3): DM(0xC20AA + 4 slot + lane) and
    // DM(0xC212A + slot), channel 0's first entry (ticket 96).
    void setKeyReset(int slot, int lane, bool on) { keyReset_[slot][lane] = on; }
    void setKeyOffset(int slot, std::uint32_t word) { keyOffset_[slot] = word; }
    // The FM routines' words (ticket 96): DM(0xC1D35..0xC1D40), read through I1, and the three
    // rows of 129 words DM(0xE2336..0xE24B8) (DM(0xC1D43) = 0xE2376, their key 0).
    void setFmWords(const float (&words)[12]) { std::copy(std::begin(words), std::end(words), fm_); }
    void setFmRows(const std::array<float, 387>& rows) { fmRow_ = rows; }
    // DM(0xC23A3 + lane), the pitch block's sum (w2::Pitch::sum): the FM routines' key.
    void setPitchSum(int lane, std::int32_t sum) { sum_[lane] = sum; }
    void setWidth(std::uint32_t word) { width_ = word; }            // DM(0xC1D46), the pulse's
    // DM(0xC23CB + lane) and DM(0xC23CD + lane) as 0x121105 reads them this pass; 0x1214CF reads
    // DM(0xC23BB + lane), taken as m1.
    void setShapeInputs(int lane, float m1, float m2) { mod_[lane][0] = m1, mod_[lane][1] = m2; }
    // The control block's words (w2::Control) as the routine set reads them (ticket 95): 0x121105
    // and 0x1215CC DM(0xC23CB) and DM(0xC23CD), the others DM(0xC23BB) (w2_osc.py's SHAPED).
    void setControl(int lane, float control, float shape, float second) {
        if (routine_ == Routine::Parabolic || routine_ == Routine::ShapedPulse) setShapeInputs(lane, shape, second);
        else setShapeInputs(lane, control, 0.0f);
    }
    // The noise routines' LCG state, DM(0xC3A6A + lane) (the image's 1 and 2).
    void setNoise(int lane, std::uint32_t state) { noise_[lane] = state; }
    std::uint32_t noise(int lane) const { return noise_[lane]; }
    // The DC blocker's state of a lane, DM(0xC2682 + l) and DM(0xC2684 + l).
    void setDcState(int lane, float x, float y) { dcX_[lane] = x, dcY_[lane] = y; }
    // 0x12176B's frequency multiple of oscillator o, DM(0xC1D32 + o), read through I1 (both lanes).
    void setMultiple(int oscillator, float m) { multiple_[oscillator] = m; }
    // 0x12406F's table and the interpolation table, both from w2::WaveTableImage (kept by reference).
    void setWaveTable(const WaveTable& table, const std::array<std::int32_t, 4096>& interpolation) {
        table_ = &table, interp_ = &interpolation;
    }
    // 0x12406F's short-word loads: sign-extended as the hardware's, or zero-extended as the oracle's.
    void setSignExtend(bool on) { signExtend_ = on; }
    void setPhase(int oscillator, int lane, std::uint32_t p) { phase_[oscillator][lane] = p; }
    // 0x12406F's filter state of section s, lane l: DM(0xC23BD + 4 s + l), DM(0xC23BF + 4 s + l).
    void setSectionState(int s, int lane, float s1, float s2) { halfBand_.state[s][0][lane] = s1, halfBand_.state[s][1][lane] = s2; }
    float sectionState(int s, int which, int lane) const { return halfBand_.state[s][which][lane]; }
    // The table routines' sample of oscillator o before the mix: 0x12406F's at p + inc (h = 0) or
    // p + 3 inc (h = 1), 0x1241F5's at p + inc or p + 2 inc.
    float tableSample(int o, int h, int lane) const { return half_[o][h][lane]; }
    // 0x1241F5's increment of oscillator o as the float it stores, DM(0xC238A + 6o + l).
    float ensembleIncrement(int o, int lane) const { return ensembleInc_[o][lane]; }
    // 0x121C68's smoothed draw of a lane, DM(0xC23BD + l) for channel 0.
    void setSmooth(int lane, float y) { smooth_[lane] = y; }
    // 0x121B47's counter and ten rows of a lane.
    void setPink(int lane, std::uint32_t count, const float (&rows)[10]) {
        pinkCount_[lane] = count;
        for (int r = 0; r < 10; ++r) pinkRow_[r][lane] = rows[r];
    }
    void noteOn() {
        bound_ = true;
        // The key on's routine 0x1206DA clears the DC blocker's state (DM(-32, I7), DM(-30, I7); run).
        for (int l = 0; l < 2; ++l) dcX_[l] = dcY_[l] = 0.0f;
        for (int l = 0; l < 2; ++l) pinkCount_[l] = 0;  // DM(5, I2), the same routine
        for (int l = 0; l < 2; ++l) smooth_[l] = 0.0f;  // DM(-5, I2), the same routine (0x1206CC; run)
        // 0x120681..0x1206BE: per phase word j, zeroed when flagged, plus the offset, copied to the
        // FM routines' phase j, DM(0xC26F2 + 2j + l) (their oscillator 2 runs on; run, ticket 96).
        for (int j = 0; j < 4; ++j)
            for (int l = 0; l < 2; ++l) {
                if (keyReset_[j][l]) phase_[j][l] = 0;
                phase_[j][l] += keyOffset_[j];
                fmPhase_[j][l] = phase_[j][l];
            }
    }

    const Samples& step(float pitchIncrement) {
        using adr_detail::round32;
        if (routine_ == Routine::Silent) {
            for (auto& lane : out_) lane.fill(0.0f);
            return out_;
        }
        if (routine_ == Routine::WaveTable) return stepWaveTable(pitchIncrement);
        if (routine_ == Routine::TableEnsemble) return stepTableEnsemble(pitchIncrement);
        if (routine_ == Routine::Fm || routine_ == Routine::FmChain) return stepFm(pitchIncrement);
        double s[2][2][4];  // [lane][oscillator][k], in the register
        if (routine_ == Routine::SawEnsemble || routine_ == Routine::SquareEnsemble) {
            const double f4 = double(pitchIncrement);                                // DM(-29, I2)
            const double g = sawGain(pitchIncrement);                                // DM(-30, I4)
            const double half = adr_detail::storeF32(newton(f4, 0.5));               // DM(-32, I4)
            double incF[8][2];                                                       // DM(-28 + 2i, I4)
            for (int l = 0; l < 2; ++l) {
                const double sp = ensembleSpread(mod_[l][0], 0x3EB33333u);  // 0.35
                const double base = round32(1.0 - sp);
                for (int i = 0; i < 8; ++i)
                    incF[i][l] = store(round32(round32(round32(double(rec_.ratio[i][l]) * sp) + base) * f4));
            }
            double acc[2][4] = {}, sum[2][4];  // DM(-15..-9, I2), cleared; the register
            const double one[2] = {1.0, 1.0};
            const bool saws = routine_ == Routine::SawEnsemble;
            const auto core = saws ? risingSaw : softSquare;
            const int n = saws ? 8 : 7;  // LCNTR
            for (int i = 0; i < n; ++i) {
                double smp[2][4];
                for (int l = 0; l < 2; ++l) stack_[i][l] = core(fix31(incF[i][l]), stack_[i][l], half, smp[l]);
                accumulate(acc, sum, smp, i, one);
            }
            for (int l = 0; l < 2; ++l) {
                const double og = round32(double(rec_.out[l]) * g);
                for (int k = 0; k < 4; ++k) out_[l][k] = store(round32(sum[l][k] * og));  // the register, not reloaded
            }
            return out_;
        }
        if (routine_ == Routine::SawTrio) {
            double incF[3][2];  // DM(-32, I4), DM(-28, I4), DM(-24, I4)
            double m[3];        // DM(-32 + o, I1): 0 until the first key on binds I1
            for (int o = 0; o < 3; ++o) m[o] = bound_ ? double(multiple_[o]) : 0.0;
            for (int l = 0; l < 2; ++l) {
                const double c = double(mod_[l][0]);                                         // DM(-7, I2)
                const double base = round32(1.0 - c);
                const double f7 = round32(double(pitchIncrement) * double(rec_.ratio[0][l]));
                incF[0][l] = store(round32(m[0] * f7));
                for (int o = 1; o < 3; ++o)
                    incF[o][l] = store(round32(round32(round32(round32(double(rec_.ratio[o][l]) * c) + base) * m[o]) * f7));
            }
            double acc[2][4] = {};  // DM(-15..-9, I2), cleared
            for (int o = 0; o < 3; ++o) {
                double smp[2][4], g[2];
                for (int l = 0; l < 2; ++l) {
                    g[l] = sawGain(float(incF[o][l]));  // DM(2, I6)
                    stack_[o][l] = risingSaw(fix31(incF[o][l]), stack_[o][l], newton(incF[o][l], 0.5), smp[l]);
                }
                double sum[2][4];
                accumulate(acc, sum, smp, o, g);
            }
            for (int l = 0; l < 2; ++l)
                for (int k = 0; k < 4; ++k) out_[l][k] = store(round32(acc[l][k] * double(rec_.out[l])));
            return out_;
        }
        if (routine_ == Routine::Parabolic) {
            Shape lane[2];
            for (int l = 0; l < 2; ++l) {
                for (int o = 0; o < 2; ++o)
                    inc_[o][l] = fix31(round32(double(pitchIncrement) * double(rec_.ratio[o][l])));
                const Shape& sh = lane[l] = shape(inc_[0][l], mod_[l][0], mod_[l][1]);
                for (int o = 0; o < 2; ++o)
                    phase_[o][l] = parabolaPair(inc_[o][l], phase_[o][l], sh.c, sh.half, sh.offset, s[l][o]);
            }
            mix(s, [&](int l, float b) {
                return round32(double(b) * round32(round32(rec_.out[l] * lane[l].gain) * lane[l].inv));
            });
            return out_;
        }
        if (routine_ == Routine::GatedSine) {
            for (int l = 0; l < 2; ++l) {
                inc_[0][l] = fix31(round32(double(pitchIncrement) * double(rec_.ratio[0][l])));  // DM(-27, I2) only
                const double f4 = toFloat31(inc_[0][l]);
                const double gs = adr_detail::storeF32(gain(f4, 0x3EB0F34Du, 0x3DEBEF11u, 0x408AE2EAu));  // DM(-22, I4)
                const double r = round32(squeezeFactor(mod_[l][0]) * 0.5);
                const double y1 = round32(f4 * r);
                const double g2 = adr_detail::storeF32(gain(y1, 0x3EB0F34Du, 0x3DEBEF11u, 0x408AE2EAu));  // DM(-20, I4)
                const std::uint32_t inc1 = fix31(std::clamp(y1, -0.5, 0.5));       // CLIP BY 0.5, FIX BY 31
                const double k5 = round32(0.25 - round32(g2 * 0.25));
                double w[4], sn[4];
                std::uint32_t ph = phase_[1][l];
                const std::uint32_t q[4] = {ph + inc1, ph + 2 * inc1, ph + 3 * inc1, ph + 4 * inc1};
                phase_[1][l] = q[3];
                sineCore(q, sn);
                for (int j = 0; j < 4; ++j) {
                    const double y = round32(round32(sn[j] * 0.5) + 0.5);
                    const double y3 = round32(y * round32(y * y));
                    w[j] = store(round32(round32(y3 * g2) + k5));                    // DM(-15..-9, I2)
                }
                const double gk = round32(1.5 * gs);
                ph = phase_[0][l];
                const std::uint32_t inc = inc_[0][l];
                const std::uint32_t p[4] = {ph + inc, ph + 2 * inc, ph + 3 * inc, ph + 4 * inc};
                phase_[0][l] = p[3];
                sineCore(p, sn);
                for (int j = 0; j < 4; ++j) out_[l][j] = store(round32(round32(sn[j] * w[j]) * gk));
            }
            dcBlock();
            sourceMix();
            return out_;
        }
        if (routine_ == Routine::PinkNoise) {
            for (int l = 0; l < 2; ++l)
                for (int k = 0; k < 4; ++k) {
                    const std::uint32_t count = ++pinkCount_[l];
                    noise_[l] = noise_[l] * kNoiseMul + kNoiseAdd;
                    std::uint32_t mask = 0x3FFu;
                    for (int r = 0; r < 10; ++r, mask >>= 1)
                        if ((count & mask) == 0) {                                     // IF EQ
                            pinkRow_[r][l] = store(toFloat31(noise_[l]));
                            break;
                        }
                    double sum = 0.0;
                    for (int r = 0; r < 10; ++r) sum = round32(sum + double(pinkRow_[r][l]));
                    noise_[l] = noise_[l] * kNoiseMul + kNoiseAdd;
                    sum = round32(sum + toFloat31(noise_[l]));
                    out_[l][k] = store(round32(sum * double(std::bit_cast<float>(0x3E4CCCCDu))));  // 0.2
                }
            dcBlock();
            sourceMix();
            return out_;
        }
        if (routine_ == Routine::SmoothNoise) {
            const double k = double(std::bit_cast<float>(0x3A03126Fu));  // 0.0005
            for (int l = 0; l < 2; ++l)
                for (int j = 0; j < 4; ++j) {
                    noise_[l] = noise_[l] * kNoiseMul + kNoiseAdd;
                    const double y = double(smooth_[l]);                               // DM(-5, I2)
                    const double ny = round32(round32(round32(toFloat31(noise_[l]) - y) * k) + y);
                    smooth_[l] = store(ny);
                    out_[l][j] = store(round32(ny * 64.0));                            // 0x42800000
                }
            sourceMix();
            return out_;
        }
        if (routine_ == Routine::WhiteNoise) {
            for (int l = 0; l < 2; ++l)
                for (int k = 0; k < 4; ++k) {
                    noise_[l] = noise_[l] * kNoiseMul + kNoiseAdd;                   // R0 * R1 (SSI) + R2
                    out_[l][k] = store(toFloat31(noise_[l]));                          // DM(-15..-9, I2)
                }
            sourceMix();
            return out_;
        }
        if (routine_ == Routine::ParabolaSum) {
            double gk[2];
            for (int l = 0; l < 2; ++l) {
                for (int o = 0; o < 2; ++o)
                    inc_[o][l] = fix31(round32(double(pitchIncrement) * double(rec_.ratio[o][l])));
                const double f4 = toFloat31(inc_[0][l]);
                const double f4s = adr_detail::storeF32(f4);                         // DM(-6, I4)
                const double g = gain(f4, 0x3EB0F34Du, 0x3DEBEF11u, 0x408AE2EAu);   // DM(-22, I4)
                const double c = double(mod_[l][0]);                                 // DM(-7, I2), DM(-4, I4)
                const double cm = round32(1.0 - c), ch = round32(c * 0.5);
                const double hh = round32(ch * ch);
                const double d = round32(round32(1.0 + round32(cm * cm)) - round32(hh + hh));
                const double half = adr_detail::storeF32(newton(f4, 0.5));           // DM(-10, I4)
                const double inv = adr_detail::storeF32(newton(d, 2.0));             // DM(0, I4)
                const std::uint32_t off =
                    std::uint32_t(std::int64_t(std::nearbyint(std::ldexp(c, 30)))) << 1;  // FIX BY 30, ASHIFT 1
                constexpr double k = double(std::bit_cast<float>(0x3F2AAAAAu));       // 2 / 3
                const double dc = adr_detail::storeF32(round32(round32(k * round32(f4s * f4s)) - k));  // DM(-12, I4)
                gk[l] = round32(round32(double(rec_.out[l]) * g) * inv);
                for (int o = 0; o < 2; ++o) {
                    const std::uint32_t ph = phase_[o][l], inc = inc_[o][l];
                    const std::uint32_t p0 = ph + inc, p1 = ph + 2 * inc, p2 = p0 + 2 * inc, p3 = p1 + 2 * inc;
                    const std::uint32_t p[4] = {p0, p1, p2, p3};
                    const std::uint32_t h[4] = {p0 - off, p1 - off, p2 - off, p3 - off};
                    phase_[o][l] = p3;
                    double first[4], second[4], c1 = f4s, c2 = f4s;              // R6 reloaded before each call
                    parabola(p, half, c1, first);
                    parabola(h, half, c2, second);
                    for (int j = 0; j < 4; ++j)
                        s[l][o][j] = round32(round32(double(store(first[j])) + second[j]) + dc);
                }
            }
            mix(s, [&](int l, float b) { return round32(double(b) * gk[l]); });
            return out_;
        }
        if (routine_ == Routine::ClippedSine) {
            double gk[2];
            for (int l = 0; l < 2; ++l) {
                for (int o = 0; o < 2; ++o)
                    inc_[o][l] = fix31(round32(double(pitchIncrement) * double(rec_.ratio[o][l])));
                const double pi = double(pitchIncrement);                            // DM(-29, I2)
                const double g = gain(pi, 0x3EB0F34Du, 0x3DEBEF11u, 0x408AE2EAu);   // the saw's; DM(-22, I4)
                const double c = double(mod_[l][0]);                                 // DM(-7, I2)
                const double v = adr_detail::storeF32(round32(round32(round32(c * c) * 14.0) + 2.0));  // DM(-4, I4)
                const double m = std::min(std::max(newton(toFloat31(inc_[0][l]), double(std::bit_cast<float>(0x3E3A2E7Fu))), 2.0), v);
                const double ms = adr_detail::storeF32(m);                           // DM(20, I4)
                const double r = newton(m, 1.0);
                const double rs = adr_detail::storeF32(r);                           // DM(12, I4)
                const double offs = adr_detail::storeF32(round32(r * double(std::bit_cast<float>(0x3F22F983u))));  // 2 / pi; DM(-12, I4)
                const double d = adr_detail::storeF32(round32(ms * double(std::bit_cast<float>(0xBF490FDBu))));  // -pi / 4; DM(0, I4)
                const double h = adr_detail::storeF32(newton(pi, 0.5));              // DM(-10, I4)
                const double kk = round32(round32(d * double(std::bit_cast<float>(0x3F2AAA3Bu))) * pi);
                const std::uint32_t rf = std::uint32_t(std::int32_t(std::nearbyint(std::ldexp(rs, 31))));  // FIX BY 31
                const auto bump = [&](std::uint32_t q) {
                    const double b = round32(1.0 - std::min(1.0, std::fabs(round32(toFloat31(q) * h))));  // CLIP 1 BY x h
                    return round32(round32(round32(b * b) * b) * kk);
                };
                gk[l] = round32(round32(g * double(rec_.out[l])) * -2.0);
                for (int o = 0; o < 2; ++o) {
                    const std::uint32_t ph = phase_[o][l], inc = inc_[o][l];
                    const std::uint32_t p[4] = {ph + inc, ph + 2 * inc, ph + 3 * inc, ph + 4 * inc};
                    phase_[o][l] = p[3];
                    std::uint32_t q[4];
                    for (int j = 0; j < 4; ++j) {
                        const double y = std::clamp(round32(toFloat31(p[j]) * ms), -1.0, 1.0);  // CLIP BY 1
                        q[j] = std::uint32_t(std::int32_t(std::nearbyint(std::ldexp(y, 30))));  // FIX BY 30
                    }
                    double sc[4];
                    sineCore(q, sc);
                    for (int j = 0; j < 4; ++j) {
                        const double u = store(round32(sc[j] + offs));                  // DM(-32..-26, I4)
                        const double w = store(round32(bump(p[j] + rf) + u));
                        s[l][o][j] = round32(bump(p[j] - rf) + w);
                    }
                }
            }
            mix(s, [&](int l, float v) { return round32(double(v) * gk[l]); }, true);
            return out_;
        }
        if (routine_ == Routine::FoldedSine) {
            double gk[2];
            for (int l = 0; l < 2; ++l) {
                for (int o = 0; o < 2; ++o)
                    inc_[o][l] = fix31(round32(double(pitchIncrement) * double(rec_.ratio[o][l])));
                const double g = gain(toFloat31(inc_[0][l]), 0x3EB0F34Du, 0x3DEBEF11u, 0x408AE2EAu);  // the saw's; DM(-22, I4)
                const double c = double(mod_[l][0]);                                 // DM(-7, I2)
                double x = double(std::bit_cast<float>(0x3EFC9646u));
                for (const std::uint32_t k : {0xBFBB9043u, 0x3FEC7011u, 0xBF1A171Au, 0x3F800000u})
                    x = round32(round32(x * c) + double(std::bit_cast<float>(k)));
                const double poly = adr_detail::storeF32(x);                         // DM(-12, I4)
                const double pi = double(pitchIncrement);                            // DM(-29, I2)
                const double h = adr_detail::storeF32(newton(pi, double(std::bit_cast<float>(0x3E22F981u))));  // 1 / (2 pi); DM(-10, I4)
                const double kk = round32(round32(double(std::bit_cast<float>(0x40490FD0u)) *
                                                  double(std::bit_cast<float>(0x3F2AAA3Bu))) * pi);  // DM(0, I4) * 2 / 3 * inc
                const double cp = round32(c + 1.0), cm = round32(1.0 - c);
                gk[l] = round32(g * double(rec_.out[l]));
                for (int o = 0; o < 2; ++o) {
                    const std::uint32_t ph = phase_[o][l], inc = inc_[o][l];
                    const std::uint32_t p[4] = {ph + inc, ph + 2 * inc, ph + 3 * inc, ph + 4 * inc};
                    phase_[o][l] = p[3];
                    double sn[4];
                    sineCore(p, sn);
                    for (int j = 0; j < 4; ++j) {
                        const double a = std::fabs(round32(round32(sn[j] * cp) + cm));
                        const double b = round32(1.0 - std::min(1.0, std::fabs(round32(a * h))));  // CLIP 1 BY a h
                        const double bump = round32(round32(round32(b * b) * b) * kk);
                        s[l][o][j] = round32(round32(bump + store(a)) - poly);       // a at DM(-32..-26, I4)
                    }
                }
            }
            mix(s, [&](int l, float v) { return round32(double(v) * gk[l]); }, true);
            dcBlock();
            return out_;
        }
        if (routine_ == Routine::BumpedWarpedSine) {
            double gk[2];
            for (int l = 0; l < 2; ++l) {
                for (int o = 0; o < 2; ++o)
                    inc_[o][l] = fix31(round32(double(pitchIncrement) * double(rec_.ratio[o][l])));
                const double pi = double(pitchIncrement);                            // DM(-29, I2)
                const double g = gain(pi, 0x3EB0F34Du, 0x3DEBEF11u, 0x408AE2EAu);   // the saw's; DM(-22, I4)
                const double cm = round32(1.0 - double(mod_[l][0]));
                const double e = round32(1.0 - round32(cm * cm));
                const double lim = round32(1.0 - std::clamp(round32(pi * 5.5), -1.0, 1.0));
                const double w = round32(e * lim);
                const double ws = adr_detail::storeF32(w);                           // DM(-4, I4)
                const double offs = adr_detail::storeF32(round32(w * double(std::bit_cast<float>(0x3F22F983u))));  // 2 / pi; DM(-12, I4)
                const double n1 = newton(round32(1.0 - w), 1.0), n2 = newton(round32(1.0 + w), 1.0);
                const double r1 = adr_detail::storeF32(n1), r2 = adr_detail::storeF32(n2);  // DM(20, I4), DM(22, I4)
                const double d = adr_detail::storeF32(round32(round32(n1 - n2) * double(std::bit_cast<float>(0x40490FDBu))));  // DM(0, I4)
                const double h = adr_detail::storeF32(newton(pi, 0.5));              // DM(-10, I4)
                const double kk = round32(round32(d * double(std::bit_cast<float>(0x3F2AAA3Bu))) * pi);
                const std::uint32_t wf = std::uint32_t(std::int32_t(std::nearbyint(std::ldexp(ws, 31))));  // FIX BY 31
                const auto bump = [&](std::uint32_t q) {
                    const double b = round32(1.0 - std::min(1.0, std::fabs(round32(toFloat31(q) * h))));  // CLIP 1 BY x h
                    return round32(round32(round32(b * b) * b) * kk);
                };
                gk[l] = round32(g * double(rec_.out[l]));
                for (int o = 0; o < 2; ++o) {
                    const std::uint32_t ph = phase_[o][l], inc = inc_[o][l];
                    const std::uint32_t p[4] = {ph + inc, ph + 2 * inc, ph + 3 * inc, ph + 4 * inc};
                    phase_[o][l] = p[3];
                    std::uint32_t q[4];
                    for (int j = 0; j < 4; ++j) {
                        const double x = toFloat31(p[j]);
                        const double lo = round32(round32(x + 1.0) * r1), hi = round32(round32(x - 1.0) * r2);
                        const double y = lo >= 1.0 ? hi : lo;                            // COMP, IF GE
                        q[j] = (std::uint32_t(std::int32_t(std::nearbyint(std::ldexp(y, 30)))) << 1) + 0x40000000u;
                    }
                    double sc[4];
                    sineCore(q, sc);
                    for (int j = 0; j < 4; ++j) {
                        const double u = store(round32(sc[j] + offs));                  // DM(-32..-26, I4)
                        const double v = store(round32(bump(p[j] - 0x80000000u) + u));
                        s[l][o][j] = round32(bump(p[j] + wf) + v);
                    }
                }
            }
            mix(s, [&](int l, float v) { return round32(double(v) * gk[l]); }, true);
            return out_;
        }
        if (routine_ == Routine::WarpedSine || routine_ == Routine::HalfWarpedSine) {
            const bool half = routine_ == Routine::HalfWarpedSine;
            double gk[2];
            for (int l = 0; l < 2; ++l) {
                for (int o = 0; o < 2; ++o)
                    inc_[o][l] = fix31(round32(double(pitchIncrement) * double(rec_.ratio[o][l])));
                const double fr = toFloat31(inc_[0][l]);
                const double fi = adr_detail::storeF32(fr);                          // DM(-6, I4)
                const double g = gain(fr, 0x3F30F34Bu, 0x3E6BEF0Fu, 0x400AE2EBu);   // the sine's; DM(-22, I4)
                const double cm = round32(1.0 - double(mod_[l][0]));
                const double e = round32(1.0 - round32(cm * cm));
                const double lim = round32(1.0 - std::clamp(round32(fi * 5.5), -1.0, 1.0));
                const double w = round32(e * lim);                                   // DM(-4, I4) stored, register used
                const double r1 = adr_detail::storeF32(newton(round32(1.0 - w), 1.0));  // DM(20, I4)
                const double r2 = half ? 0.0 : adr_detail::storeF32(newton(round32(1.0 + w), 1.0));  // DM(22, I4)
                gk[l] = round32(g * double(rec_.out[l]));
                for (int o = 0; o < 2; ++o) {
                    const std::uint32_t ph = phase_[o][l], inc = inc_[o][l];
                    const std::uint32_t p[4] = {ph + inc, ph + 2 * inc, ph + 3 * inc, ph + 4 * inc};
                    phase_[o][l] = p[3];
                    std::uint32_t q[4];
                    for (int j = 0; j < 4; ++j) {
                        if (half) {
                            const double y = std::min(1.0, round32(toFloat31(p[j] & 0x7FFFFFFFu) * r1));  // CLIP BY 1
                            q[j] = std::uint32_t(std::int64_t(std::nearbyint(std::ldexp(y, 30)))) << 1;
                            if (p[j] >> 31) q[j] -= 0x80000000u;
                            continue;
                        }
                        const double x = toFloat31(p[j]);
                        const double lo = round32(round32(x + 1.0) * r1), hi = round32(round32(x - 1.0) * r2);
                        const double y = lo >= 1.0 ? hi : lo;                            // COMP, IF GE
                        q[j] = std::uint32_t(std::int32_t(std::nearbyint(std::ldexp(y, 30)))) << 1;  // FIX BY 30, << 1
                    }
                    sineCore(q, s[l][o]);
                }
            }
            mix(s, [&](int l, float v) { return round32(double(v) * gk[l]); });
            return out_;
        }
        if (routine_ == Routine::PoleSine || routine_ == Routine::PoleSineDouble) {
            const bool dbl = routine_ == Routine::PoleSineDouble;
            double gk[2];
            for (int l = 0; l < 2; ++l) {
                for (int o = 0; o < 2; ++o)
                    inc_[o][l] = fix31(round32(double(pitchIncrement) * double(rec_.ratio[o][l])));
                const double fi = toFloat31(inc_[0][l]);
                const double g = gain(fi, 0x3F30F34Bu, 0x3E6BEF0Fu, 0x400AE2EBu);   // the sine's; DM(-22, I4)
                double a = round32(double(std::bit_cast<float>(dbl ? 0x3F7AE148u : 0x3F7CAC08u)) -
                                   round32(fi * (dbl ? 8.0 : 4.0)));
                if (a < 0) a = 0;                                                     // IF LT R4 = M0
                const double br = round32(a * double(mod_[l][0]));
                const double b = adr_detail::storeF32(br);                           // DM(14, I4)
                const double gb = adr_detail::storeF32(round32(1.0 - round32(br * double(std::bit_cast<float>(dbl ? 0x3F333333u : 0x3F59999Au)))));  // DM(16, I4)
                const double bb = dbl ? br : b;  // 0x122998 squares the register, 0x1227D8 the store
                const double b2 = adr_detail::storeF32(round32(round32(bb * bb) + 1.0));  // DM(18, I4)
                const double twoB = adr_detail::storeF32(round32(bb + bb));          // DM(0, I4)
                gk[l] = round32(round32(g * gb) * double(rec_.out[l]));
                for (int o = 0; o < 2; ++o) {
                    const std::uint32_t ph = phase_[o][l], inc = inc_[o][l];
                    const std::uint32_t p[4] = {ph + inc, ph + 2 * inc, ph + 3 * inc, ph + 4 * inc};
                    const std::uint32_t pq[4] = {p[0] + 0x40000000u, p[1] + 0x40000000u, p[2] + 0x40000000u, p[3] + 0x40000000u};
                    phase_[o][l] = p[3];
                    double cs[4], sn[4];
                    sineCore(pq, cs);
                    const std::uint32_t p2[4] = {p[0] * 2, p[1] * 2, p[2] * 2, p[3] * 2};
                    sineCore(dbl ? p2 : p, sn);
                    for (int j = 0; j < 4; ++j)
                        s[l][o][j] = newton(round32(b2 + round32(sn[j] * twoB)), store(cs[j]));  // DM(-32..-26, I4)
                }
            }
            mix(s, [&](int l, float v) { return round32(double(v) * gk[l]); });
            return out_;
        }
        if (routine_ == Routine::SyncPulseFade) {
            double gk[2];
            for (int l = 0; l < 2; ++l) {
                for (int o = 0; o < 2; ++o)
                    inc_[o][l] = fix31(round32(double(pitchIncrement) * double(rec_.ratio[o][l])));
                const double v2r = round32(2.0 * squeezeFactor(round32(double(mod_[l][0]) * 0.75)));  // F4 + F4
                const double v2 = adr_detail::storeF32(v2r);                       // DM(-24, I4)
                const double fi = adr_detail::storeF32(toFloat31(inc_[0][l]));     // DM(-6, I4)
                const double c = adr_detail::storeF32(round32(toFloat31(inc_[0][l]) * v2r));  // DM(4, I4)
                const double k1 = adr_detail::storeF32(std::max(newton(c, 0.5), 2.0));    // DM(14, I4)
                const double g1 = gain(c, 0x3EB0F34Du, 0x3DEBEF11u, 0x408AE2EAu);      // DM(-10, I4)
                const double lim2 = adr_detail::storeF32(round32(1.0 - std::clamp(round32(fi * 4.0), -1.0, 1.0)));
                const double a2r = round32(round32(std::clamp(0.0, -lim2, lim2) * 0.5) + 0.5);
                const double a2 = adr_detail::storeF32(a2r);                       // DM(-2, I4)
                const double k2 = adr_detail::storeF32(std::max(newton(fi, 0.5), 2.0));   // DM(12, I4)
                const double r = adr_detail::storeF32(newton(round32(1.0 - a2r), a2r));  // DM(-20, I4)
                const double g2 = gain(fi, 0x3EB0F34Du, 0x3DEBEF11u, 0x408AE2EAu);     // DM(-12, I4)
                const double bias = round32(1.0 - round32(0.5 * r));
                gk[l] = round32(g2 * double(rec_.out[l]));
                const std::uint32_t m = std::uint32_t(std::int64_t(std::nearbyint(std::ldexp(v2, 25))));  // FIX BY 25
                for (int o = 0; o < 2; ++o) {
                    const std::uint32_t ph = phase_[o][l], inc = inc_[o][l];
                    const std::uint32_t p[4] = {ph + inc, ph + 2 * inc, ph + 3 * inc, ph + 4 * inc};
                    phase_[o][l] = p[3];
                    const std::uint32_t back = 0xC0000000u + inc + inc;
                    for (int j = 0; j < 4; ++j) {
                        const std::uint32_t q = std::uint32_t((std::uint64_t(p[j]) * m) >> 32) << 7;
                        const double u = store(round32(round32(softPulse(q, 0.5, k1) * g1) + 1.0));  // DM(-32..-26, I4)
                        const double wnd = round32(round32(softPulse(p[j] - back, a2, k2) * 0.5) + 0.5);
                        s[l][o][j] = round32(round32(u * wnd) - bias);
                    }
                }
            }
            mix(s, [&](int l, float b) { return round32(double(b) * gk[l]); }, true);
            return out_;
        }
        if (routine_ == Routine::SyncPulsePairSaw) {
            double gk[2];
            const auto fixed25 = [](double x) { return std::uint32_t(std::int64_t(std::nearbyint(std::ldexp(x, 25)))); };
            for (int l = 0; l < 2; ++l) {
                for (int o = 0; o < 2; ++o)
                    inc_[o][l] = fix31(round32(double(pitchIncrement) * double(rec_.ratio[o][l])));
                const double v2r = round32(2.0 * squeezeFactor(mod_[l][0]));       // F4 + F4
                const double v2 = adr_detail::storeF32(v2r);                       // DM(-24, I4)
                const double vq = adr_detail::storeF32(round32(0.25 * v2r));       // DM(-22, I4)
                const double fi = adr_detail::storeF32(toFloat31(inc_[0][l]));     // DM(-6, I4)
                const double cr = round32(toFloat31(inc_[0][l]) * v2r);
                const double c = adr_detail::storeF32(cr);                         // DM(4, I4)
                const double cq = adr_detail::storeF32(round32(0.25 * cr));        // DM(6, I4)
                const double k1 = adr_detail::storeF32(std::max(newton(c, 0.5), 2.0));    // DM(14, I4)
                const double g1 = gain(c, 0x3EB0F34Du, 0x3DEBEF11u, 0x408AE2EAu);      // DM(-10, I4)
                const double kq = adr_detail::storeF32(std::max(newton(cq, 0.5), 2.0));   // DM(-8, I4)
                const double gq = gain(cq, 0x3EB0F34Du, 0x3DEBEF11u, 0x408AE2EAu);     // DM(16, I4)
                const double lim2 = adr_detail::storeF32(round32(1.0 - std::clamp(round32(fi * 4.0), -1.0, 1.0)));
                const double a2r = round32(round32(-lim2 * 0.5) + 0.5);
                const double a2 = adr_detail::storeF32(a2r);                       // DM(-2, I4)
                const double k2 = adr_detail::storeF32(std::max(newton(fi, 0.5), 2.0));   // DM(12, I4)
                const double bias = adr_detail::storeF32(
                    round32(1.0 - newton(round32(2.0 * round32(1.0 - a2r)), a2r)));  // DM(-20, I4)
                const double g2 = gain(fi, 0x3EB0F34Du, 0x3DEBEF11u, 0x408AE2EAu);     // DM(-12, I4)
                gk[l] = round32(round32(g2 * -0.5) * double(rec_.out[l]));
                const std::uint32_t m = fixed25(v2), mq = fixed25(vq);
                for (int o = 0; o < 2; ++o) {
                    const std::uint32_t ph = phase_[o][l], inc = inc_[o][l];
                    const std::uint32_t p[4] = {ph + inc, ph + 2 * inc, ph + 3 * inc, ph + 4 * inc};
                    phase_[o][l] = p[3];
                    for (int j = 0; j < 4; ++j) {
                        const std::uint32_t q = std::uint32_t((std::uint64_t(p[j]) * m) >> 32) << 7;
                        const double u = store(round32(round32(softPulse(q, 0.5, k1) * g1) + 1.0));  // DM(-32..-26, I4)
                        const std::uint32_t qq = (std::uint32_t((std::uint64_t(p[j]) * mq) >> 32) << 7) - 0xC0000000u;
                        const double uq = round32(round32(softPulse(qq, 0.5, kq) * gq) + 1.0);
                        const double y1 = store(round32(uq * u));
                        const double wnd = round32(round32(softPulse(p[j], a2, k2) * 0.25) + 0.25);
                        const double y2 = store(round32(wnd * y1));
                        const double saw = round32(round32(toFloat31(p[j] ^ 0x80000000u) * g2) - 1.0);
                        s[l][o][j] = round32(round32(saw * y2) + bias);
                    }
                }
            }
            mix(s, [&](int l, float b) { return round32(double(b) * gk[l]); }, true);
            return out_;
        }
        if (routine_ == Routine::SyncPulseSaw) {
            double gk[2];
            for (int l = 0; l < 2; ++l) {
                for (int o = 0; o < 2; ++o)
                    inc_[o][l] = fix31(round32(double(pitchIncrement) * double(rec_.ratio[o][l])));
                const double v = adr_detail::storeF32(squeezeFactor(mod_[l][0]));   // DM(-24, I4)
                const double fi = adr_detail::storeF32(toFloat31(inc_[0][l]));       // DM(-6, I4)
                const double c = adr_detail::storeF32(round32(toFloat31(inc_[0][l]) * squeezeFactor(mod_[l][0])));  // DM(4, I4)
                const double k1 = adr_detail::storeF32(std::max(newton(c, 0.5), 2.0));    // DM(14, I4)
                const double g1 = gain(c, 0x3EB0F34Du, 0x3DEBEF11u, 0x408AE2EAu);      // DM(-10, I4)
                const double lim2 = adr_detail::storeF32(round32(1.0 - std::clamp(round32(fi * 4.0), -1.0, 1.0)));
                const double a2r = round32(round32(-lim2 * 0.5) + 0.5);
                const double a2 = adr_detail::storeF32(a2r);                         // DM(-2, I4)
                const double k2 = adr_detail::storeF32(std::max(newton(fi, 0.5), 2.0));   // DM(12, I4)
                const double r = adr_detail::storeF32(newton(round32(1.0 - a2r), a2r));    // DM(-20, I4)
                const double g2 = gain(fi, 0x3EB0F34Du, 0x3DEBEF11u, 0x408AE2EAu);     // DM(-12, I4)
                const double bias = round32(1.0 - round32(0.5 * r));
                gk[l] = round32(round32(g2 * -0.5) * double(rec_.out[l]));
                const std::uint32_t m = std::uint32_t(std::int64_t(std::nearbyint(std::ldexp(v, 25))));  // FIX BY 25
                for (int o = 0; o < 2; ++o) {
                    const std::uint32_t ph = phase_[o][l], inc = inc_[o][l];
                    const std::uint32_t p[4] = {ph + inc, ph + 2 * inc, ph + 3 * inc, ph + 4 * inc};
                    phase_[o][l] = p[3];
                    for (int j = 0; j < 4; ++j) {
                        const std::uint32_t q = std::uint32_t((std::uint64_t(p[j]) * m) >> 32) << 7;
                        const double u = store(round32(round32(softPulse(q, 0.5, k1) * g1) + 1.0));  // DM(-32..-26, I4)
                        const double wnd = round32(round32(softPulse(p[j], a2, k2) * 0.5) + 0.5);
                        const double y = store(round32(u * wnd));
                        const double saw = round32(round32(toFloat31(p[j] ^ 0x80000000u) * g2) - 1.0);
                        s[l][o][j] = round32(round32(y * saw) + bias);
                    }
                }
            }
            mix(s, [&](int l, float b) { return round32(double(b) * gk[l]); }, true);
            return out_;
        }
        if (routine_ == Routine::SyncPulse) {
            double gk[2];
            for (int l = 0; l < 2; ++l) {
                for (int o = 0; o < 2; ++o)
                    inc_[o][l] = fix31(round32(double(pitchIncrement) * double(rec_.ratio[o][l])));
                const double v = adr_detail::storeF32(squeezeFactor(mod_[l][0]));   // DM(-24, I4)
                const double fi = adr_detail::storeF32(toFloat31(inc_[0][l]));       // DM(-6, I4)
                // c from the registers (the FLOAT and the interpolated v), then stored
                const double cr = round32(toFloat31(inc_[0][l]) * squeezeFactor(mod_[l][0]));
                const double c = adr_detail::storeF32(cr);                           // DM(4, I4)
                const double lim1 = round32(1.0 - std::clamp(round32(cr * 4.0), -1.0, 1.0));
                // DM(-12, I1), both lanes: 0 until the first key on binds I1
                const std::uint32_t word = bound_ ? width_ : 0u;
                const double w = round32(2.0 * round32(toFloat31(word) - 0.5));
                const double wcr = std::clamp(w, -lim1, lim1);
                const double wc = adr_detail::storeF32(wcr);                          // DM(-4, I4)
                const double a1 = adr_detail::storeF32(round32(round32(wcr * 0.5) + 0.5));  // DM(2, I4)
                const double k1 = adr_detail::storeF32(std::max(newton(c, 0.5), 2.0));    // DM(14, I4)
                const double r = adr_detail::storeF32(newton(round32(1.0 - std::fabs(wcr)),
                                                             round32(1.0 - std::fabs(w))));  // DM(16, I4)
                const double g1 = gain(c, 0x3EB0F34Du, 0x3DEBEF11u, 0x408AE2EAu);      // DM(-10, I4)
                const double lim2 = round32(1.0 - std::clamp(round32(fi * 4.0), -1.0, 1.0));
                const double a2 = adr_detail::storeF32(round32(round32(-lim2 * 0.5) + 0.5));  // DM(-2, I4)
                const double k2 = adr_detail::storeF32(std::max(newton(fi, 0.5), 2.0));   // DM(12, I4)
                const double g2 = gain(fi, 0x3EB0F34Du, 0x3DEBEF11u, 0x408AE2EAu);     // DM(-12, I4)
                gk[l] = round32(round32(round32(g2 * double(rec_.out[l])) * g1) * r);
                const std::uint32_t m = std::uint32_t(std::int64_t(std::nearbyint(std::ldexp(v, 25))));  // FIX BY 25
                for (int o = 0; o < 2; ++o) {
                    const std::uint32_t ph = phase_[o][l], inc = inc_[o][l];
                    const std::uint32_t p[4] = {ph + inc, ph + 2 * inc, ph + 3 * inc, ph + 4 * inc};
                    phase_[o][l] = p[3];
                    for (int j = 0; j < 4; ++j) {
                        const std::uint32_t q = (std::uint32_t((std::uint64_t(p[j]) * m) >> 32) << 7) + word;
                        const double t0 = store(softPulse(q, a1, k1));                     // DM(-32..-26, I4)
                        const double wnd = round32(round32(softPulse(p[j], a2, k2) * 0.5) + 0.5);
                        const double x = round32(round32(wnd * round32(t0 - 1.0)) + 1.0);
                        s[l][o][j] = round32(x + wc);
                    }
                }
            }
            mix(s, [&](int l, float b) { return round32(double(b) * gk[l]); }, true);
            dcBlock();
            return out_;
        }
        if (routine_ == Routine::SyncSaw) {
            double g[2];
            for (int l = 0; l < 2; ++l) {
                for (int o = 0; o < 2; ++o)
                    inc_[o][l] = fix31(round32(double(pitchIncrement) * double(rec_.ratio[o][l])));
                const double v = adr_detail::storeF32(squeezeFactor(mod_[l][0]));   // DM(-24, I4)
                g[l] = gain(round32(double(pitchIncrement) * v), 0x3EB0F34Du, 0x3DEBEF11u, 0x408AE2EAu);  // DM(-12, I4)
                const std::int32_t n = std::int32_t(std::trunc(v));                   // TRUNC
                const double fr = adr_detail::storeF32(round32(v - double(n)));       // DM(0, I4)
                const std::int32_t lim = std::int32_t(std::uint32_t(n) << 25);        // DM(-16, I4)
                const std::uint32_t m = std::uint32_t(std::int64_t(std::nearbyint(std::ldexp(v, 25))));  // DM(-18, I4)
                const double inv = newton(v, 1.0), halfInc = newton(double(pitchIncrement), 0.5);
                const double hInc = adr_detail::storeF32(halfInc);                    // DM(12, I4)
                const double h = adr_detail::storeF32(round32(inv * halfInc));        // DM(14, I4)
                const std::uint32_t off = fix31(-inv);                                // DM(-14, I4)
                const auto uuf = [&](std::uint32_t p) { return std::uint32_t((std::uint64_t(p) * m) >> 32); };
                const auto corr = [&](std::uint32_t q, double hh) {
                    const double x = std::min(1.0, std::fabs(round32(toFloat31(q) * hh)));
                    const double a = round32(1.0 - x);
                    return round32(a * a);
                };
                for (int o = 0; o < 2; ++o) {
                    const std::uint32_t ph = phase_[o][l], inc = inc_[o][l];
                    const std::uint32_t p[4] = {ph + inc, ph + 2 * inc, ph + 3 * inc, ph + 4 * inc};
                    phase_[o][l] = p[3];
                    for (int j = 0; j < 4; ++j) {
                        const std::int32_t r = std::clamp(std::int32_t(uuf(p[j] + off)), -lim, lim);  // CLIP
                        const double k = corr((std::uint32_t(r) << 7) ^ 0x80000000u, h);
                        const double u = toFloat31((uuf(p[j]) << 7) ^ 0x80000000u);
                        const double s1 = store(round32(u - std::copysign(k, u)));     // DM(-32..-26, I4)
                        const double x = toFloat31(p[j]);
                        const double w = round32(std::copysign(corr(p[j], hInc), x) * -fr);
                        s[l][o][j] = round32(w - s1);
                    }
                }
            }
            mix(s, [&](int l, float b) { return round32(double(b) * round32(-g[l] * double(rec_.out[l]))); }, true);
            return out_;
        }
        if (routine_ == Routine::WindowedTriangle) {
            double g[2];
            for (int l = 0; l < 2; ++l) {
                for (int o = 0; o < 2; ++o)
                    inc_[o][l] = fix31(round32(double(pitchIncrement) * double(rec_.ratio[o][l])));
                const double v = adr_detail::storeF32(squeezeFactor(mod_[l][0]));  // DM(-24, I4)
                const double cr = round32(squeezeFactor(mod_[l][0]) * double(pitchIncrement));
                const double c0 = adr_detail::storeF32(cr);                          // DM(-6, I4)
                g[l] = gain(cr, 0x3EB0F34Du, 0x3DEBEF11u, 0x408AE2EAu);              // DM(-22, I4)
                const double half = adr_detail::storeF32(newton(c0, 0.5));           // DM(-10, I4)
                const std::uint32_t m = std::uint32_t(std::int64_t(std::nearbyint(std::ldexp(v, 25))));  // FIX BY 25
                for (int o = 0; o < 2; ++o) {
                    const std::uint32_t ph = phase_[o][l], inc = inc_[o][l];
                    const std::uint32_t p[4] = {ph + inc, ph + 2 * inc, ph + 3 * inc, ph + 4 * inc};
                    std::uint32_t sp[4], hp[4];
                    for (int j = 0; j < 4; ++j) sp[j] = ssfr(p[j], m) << 6, hp[j] = sp[j] - 0x80000000u;
                    double c = c0, first[4], second[4], s2[4];
                    parabola(sp, half, c, first);
                    parabola(hp, half, c, second);
                    phase_[o][l] = p[3];
                    sineCore(p, s2);
                    for (int j = 0; j < 4; ++j) {
                        const double tri = store(round32(double(store(first[j])) - second[j]));  // DM(-32..-26, I4)
                        s[l][o][j] = round32(round32(round32(-0.5 * s2[j]) + 0.5) * tri);
                    }
                }
            }
            mix(s, [&](int l, float b) { return round32(double(b) * round32(g[l] * double(rec_.out[l]))); }, true);
            dcBlock();
            return out_;
        }
        if (routine_ == Routine::WindowedSine) {
            double g[2];
            for (int l = 0; l < 2; ++l) {
                for (int o = 0; o < 2; ++o)
                    inc_[o][l] = fix31(round32(double(pitchIncrement) * double(rec_.ratio[o][l])));
                const double vr = squeezeFactor(mod_[l][0]);
                const double v = adr_detail::storeF32(vr);  // DM(-24, I4)
                // the bias s / d
                const std::uint32_t q = (std::uint32_t(std::int64_t(std::nearbyint(std::ldexp(vr, 26)))) << 5) + 0x40000000u;
                const std::uint32_t qs[4] = {q, q, q, q};
                double sv[4];
                sineCore(qs, sv);
                double sn = sv[0];
                double d = round32(round32(round32(round32(1.0 - round32(vr * vr)) * vr) *
                                           double(std::bit_cast<float>(0x40490FDBu))) * 2.0);
                if (d == 0.0) sn = 1.0, d = 4.0;  // IF EQ
                const double bias = adr_detail::storeF32(newton(d, sn));  // DM(-12, I4)
                g[l] = gain(round32(toFloat31(inc_[0][l]) * v), 0x3EB0F34Du, 0x3DEBEF11u, 0x408AE2EAu);  // DM(-22, I4)
                for (int o = 0; o < 2; ++o) {
                    const std::uint32_t ph = phase_[o][l], inc = inc_[o][l];
                    const std::uint32_t p[4] = {ph + inc, ph + 2 * inc, ph + 3 * inc, ph + 4 * inc};
                    std::uint32_t sq[4];
                    for (int j = 0; j < 4; ++j) {
                        const double x = round32(double(std::int32_t(p[j])) * 0x1p-37 * v);
                        sq[j] = std::uint32_t(std::int64_t(std::nearbyint(std::ldexp(x, 31)))) << 6;
                    }
                    double s1[4], s2[4];
                    sineCore(sq, s1);  // stored, DM(-32..-26, I4)
                    phase_[o][l] = p[3];
                    sineCore(p, s2);
                    for (int j = 0; j < 4; ++j)
                        s[l][o][j] = round32(round32(round32(round32(-0.5 * s2[j]) + 0.5) * double(store(s1[j]))) + bias);
                }
            }
            mix(s, [&](int l, float b) { return round32(double(b) * round32(g[l] * double(rec_.out[l]))); }, true);
            return out_;
        }
        if (routine_ == Routine::SqueezedSine) {
            double g[2];
            for (int l = 0; l < 2; ++l) {
                for (int o = 0; o < 2; ++o)
                    inc_[o][l] = fix31(round32(double(pitchIncrement) * double(rec_.ratio[o][l])));
                const double f4 = toFloat31(inc_[0][l]);
                g[l] = gain(f4, 0x3F30F34Bu, 0x3E6BEF0Fu, 0x400AE2EBu);  // DM(-22, I4)
                const double c = double(mod_[l][0]);
                const double big = adr_detail::storeF32(round32(round32(round32(c * c) * 15.0) + 1.0));  // DM(-4, I4)
                const double kr = std::min(std::max(newton(f4, double(std::bit_cast<float>(0x3E3A2E7Fu))), 1.0), big);
                const double k = adr_detail::storeF32(kr);                                           // DM(20, I4)
                const double bias = round32(1.0 - double(adr_detail::storeF32(newton(kr, 1.0))));  // DM(12, I4)
                for (int o = 0; o < 2; ++o) {
                    const std::uint32_t ph = phase_[o][l], inc = inc_[o][l];
                    const std::uint32_t p[4] = {ph + inc, ph + 2 * inc, ph + 3 * inc, ph + 4 * inc};
                    phase_[o][l] = p[3];
                    std::uint32_t q[4];
                    for (int j = 0; j < 4; ++j) {
                        const double x = std::clamp(round32(toFloat31(p[j]) * k), -1.0, 1.0);
                        q[j] = std::uint32_t(std::int64_t(std::nearbyint(std::ldexp(x, 30)))) << 1;  // FIX BY 30, ASHIFT 1
                    }
                    sineCore(q, s[l][o]);
                    for (int j = 0; j < 4; ++j) s[l][o][j] = round32(s[l][o][j] - bias);
                }
            }
            mix(s, [&](int l, float b) { return round32(double(b) * round32(-g[l] * double(rec_.out[l]))); });
            return out_;
        }
        if (routine_ == Routine::ShapedPulse) {
            const double scale = double(std::bit_cast<float>(0x3F333333u));  // R6 = 0.7
            for (int l = 0; l < 2; ++l) {
                for (int o = 0; o < 2; ++o)
                    inc_[o][l] = fix31(round32(double(pitchIncrement) * double(rec_.ratio[o][l])));
                const double lim = round32(1.0 - std::clamp(round32(toFloat31(inc_[0][l]) * 5.5), -1.0, 1.0));
                const double x = std::clamp(round32(std::clamp(double(mod_[l][0]), -lim, lim) + double(mod_[l][1])), -1.0, 1.0);
                const double t = std::nearbyint(std::ldexp(x, 30));  // FIX BY 30
                const std::uint32_t w = std::uint32_t(std::int64_t(t)) * 2u - 0x80000000u;
                for (int o = 0; o < 2; ++o) phase_[o][l] = pulse(inc_[o][l], phase_[o][l], w, s[l][o], scale);
            }
            mix(s, [&](int l, float b) { return round32(double(b) * -double(rec_.out[l])); });
            return out_;
        }
        if (routine_ == Routine::SawPair) {
            for (int l = 0; l < 2; ++l) {
                for (int o = 0; o < 2; ++o)
                    inc_[o][l] = fix31(round32(double(pitchIncrement) * double(rec_.ratio[o][l])));
                const double t = std::nearbyint(std::ldexp(-double(mod_[l][0]), 30));  // FIX BY 30
                const std::uint32_t off = std::uint32_t(std::int64_t(t)) * 2u;          // R1 + R1
                for (int o = 0; o < 2; ++o) {
                    double first[4];
                    core(inc_[o][l], phase_[o][l], first, 0.5);
                    phase_[o][l] = core(inc_[o][l], phase_[o][l], s[l][o], 0.5, off);
                    for (int k = 0; k < 4; ++k) s[l][o][k] = round32(s[l][o][k] + double(store(first[k])));
                }
            }
            mix(s, [&](int l, float b) { return round32(double(b) * rec_.out[l]); });
            return out_;
        }
        for (int l = 0; l < 2; ++l)
            for (int o = 0; o < 2; ++o) {
                const std::uint32_t inc = fix31(round32(double(pitchIncrement) * double(rec_.ratio[o][l])));
                inc_[o][l] = inc;
                phase_[o][l] = routine_ == Routine::Saw    ? core(inc, phase_[o][l], s[l][o])
                               : routine_ == Routine::Sine ? sine(inc, phase_[o][l], s[l][o])
                               : routine_ == Routine::Pulse ? pulse(inc, phase_[o][l], bound_ ? 2 * width_ : 0, s[l][o])
                                                           : triangle(inc, phase_[o][l], pitchIncrement, s[l][o]);
            }
        const double g = routine_ == Routine::Sine       ? sineGain(pitchIncrement)
                         : routine_ == Routine::Triangle ? sawGain(pitchIncrement)
                                                         : 1.0;
        const bool plain = routine_ == Routine::Saw || routine_ == Routine::Pulse;
        mix(s, [&](int l, float b) {
            return plain ? round32(double(b) * rec_.out[l]) : round32(double(b) * round32(g * rec_.out[l]));
        });
        return out_;
    }

    const Samples& samples() const { return out_; }
    std::uint32_t phase(int oscillator, int lane) const { return phase_[oscillator][lane]; }
    std::uint32_t increment(int oscillator, int lane) const { return inc_[oscillator][lane]; }  // DM(0xC23A7..)
    // The stacked routines' phases, DM(0xC26E2 + 2o + l) for channel 0.
    std::uint32_t stackPhase(int oscillator, int lane) const { return stack_[oscillator][lane]; }
    void setStackPhase(int oscillator, int lane, std::uint32_t p) { stack_[oscillator][lane] = p; }
    // The FM routines' phases, DM(0xC26F2 + 2s + l) for channel 0: s = 4o + {A 0, C 1, B 2, D 3}.
    std::uint32_t fmPhase(int s, int lane) const { return fmPhase_[s][lane]; }

private:
    // 0x123B22..0x123DF7 (Fm: A into B, C into D, B + D) and 0x123DF8..0x12406E (FmChain: A into B
    // into D), SIMD, in their order of operations (ticket 96).
    const Samples& stepFm(float pitchIncrement) {
        using adr_detail::round32;
        const bool chain = routine_ == Routine::FmChain;
        // I1's words, broadcast to both lanes; 0 until the first key on binds I1.
        const auto word = [&](std::uint32_t a) { return bound_ ? double(fm_[a - 0xC1D35u]) : 0.0; };
        const auto row = [&](int r, int i) { return bound_ ? double(fmRow_[std::size_t(129 * r + i)]) : 0.0; };
        double incF[2][2];  // DM(-16, I4), DM(-14, I4): FLOAT(osc o's increment) BY -31
        for (int o = 0; o < 2; ++o)
            for (int l = 0; l < 2; ++l) {
                inc_[o][l] = fix31(round32(double(pitchIncrement) * double(rec_.ratio[o][l])));  // DM(-27, I2), DM(-25, I2)
                incF[o][l] = round32(toFloat31(inc_[o][l]));
            }
        // The rows at lane 0's key (FEXT 25:7, SE), each lane's fraction (FDEP 6:25, FLOAT BY -31).
        const int at = 64 + (sum_[0] >> 25);
        double frac[2];
        for (int l = 0; l < 2; ++l)
            frac[l] = round32(double((std::uint32_t(sum_[l]) & 0x1FFFFFFu) << 6) * 0x1p-31);
        const auto lerp = [&](double a, double b, double f) { return round32(a + round32(round32(b - a) * f)); };
        const double a = lerp(row(0, at), row(0, at + 1), frac[0]);  // PEx
        const double b = store(lerp(row(1, at), row(1, at + 1), frac[1]));  // PEy, DM(-24, I4)
        // Row 2 on PEx as row 0; PEy's from [k + 1] back to [k], which 0x123B22 drops (R3 <-> S2).
        const double c[2] = {store(lerp(row(2, at), row(2, at + 1), frac[0])),
                             store(chain ? lerp(row(2, at + 1), row(2, at), frac[1]) : lerp(row(2, at), row(2, at + 1), frac[0]))};
        // The anti-alias fade of an operator at word w's ratio times lane l's increment (0x120B1D's).
        const auto fade = [&](std::uint32_t w, int l) { return gainRegister(round32(word(w) * incF[0][l]), 0x3F30F34Bu, 0x3E6BEF0Fu, 0x400AE2EBu); };
        // Words: 0 rA, 1 rC, 2 rB, 3 rD (ratios), 4, 5 index offsets, 6 the chain's B offset, 7, 8
        // slopes, 9 the chain's B slope, 10, 11 out levels (B, D).
        // agB: the second modulator's row 0 times fade, C's in Fm, B's in FmChain.
        double agA[2], agB[2], outD[2], outB = 0.0;
        if (!chain) {
            // PEx: A and B at lane 0's increment; PEy: C and D at lane 1's.
            agA[0] = agA[1] = store(round32(a * fade(0xC1D35, 0)));                // DM(-20, I4)
            agB[0] = agB[1] = store(round32(a * fade(0xC1D36, 1)));                // DM(-18, I4)
            outB = store(round32(fade(0xC1D37, 0) * word(0xC1D3F)));               // DM(10, I4)
            outD[0] = outD[1] = store(round32(fade(0xC1D38, 1) * word(0xC1D40)));  // DM(12, I4)
        } else {
            for (int l = 0; l < 2; ++l) {
                agA[l] = store(round32(a * fade(0xC1D35, l)));
                agB[l] = store(round32(a * fade(0xC1D37, l)));
                outD[l] = store(round32(word(0xC1D40) * store(fade(0xC1D38, l))));  // the fade stored, DM(4, I4)
            }
        }
        const std::uint32_t slope2 = chain ? 0xC1D3Eu : 0xC1D3Du, offset2 = chain ? 0xC1D3Bu : 0xC1D3Au;
        const auto clip = [](double x, double y) { return std::clamp(x, -std::fabs(y), std::fabs(y)); };  // CLIP x BY y
        double idx[2][2];  // [lane][first, second modulator]
        for (int l = 0; l < 2; ++l) {
            const double c2 = round32(double(mod_[l][0]) * double(mod_[l][0]));  // DM(-7, I2) squared
            idx[l][0] = store(clip(round32(round32(round32(word(0xC1D3C) * c2) + word(0xC1D39)) * agA[l]), b));
            idx[l][1] = store(clip(round32(round32(round32(word(slope2) * c2) + word(offset2)) * agB[l]), c[l]));
        }
        // One operator: four phases p + inc .. p + 4 inc (p + 4 inc kept), plus mod, the sine core.
        const auto op = [](std::uint32_t& p, std::uint32_t inc, const std::uint32_t* mod, double* s) {
            std::uint32_t q[4] = {p + inc, p + 2 * inc, p + 3 * inc, p + 4 * inc};
            p = q[3];
            if (mod) for (int k = 0; k < 4; ++k) q[k] += mod[k];
            sineCore(q, s);
        };
        const auto modulation = [](const double* s, double index, std::uint32_t* m) {  // FIX BY 26, ASHIFT 5
            for (int k = 0; k < 4; ++k) m[k] = fx::sharc::fixBy(round32(s[k] * index), 26) << 5;
        };
        double acc[2][4] = {};  // DM(-15..-9, I2), cleared
        for (int o = 0; o < 2; ++o) {
            double smp[2][4];
            for (int l = 0; l < 2; ++l) {
                const auto opInc = [&](std::uint32_t w) {
                    return fix31(std::min(round32(word(w) * incF[o][l]), double(std::bit_cast<float>(0x3F7FBE77u))));
                };
                const auto phase = [&](int slot) -> std::uint32_t& { return fmPhase_[4 * o + slot][l]; };
                double sA[4], sB[4], sC[4], sD[4];
                std::uint32_t m[4];
                op(phase(0), opInc(0xC1D35), nullptr, sA);
                modulation(sA, idx[l][0], m);
                op(phase(2), opInc(0xC1D37), m, sB);
                if (chain) {
                    modulation(sB, idx[l][1], m);
                    op(phase(3), opInc(0xC1D38), m, sD);
                    for (int k = 0; k < 4; ++k) smp[l][k] = round32(sD[k] * outD[l]);
                } else {
                    double vB[4];
                    for (int k = 0; k < 4; ++k) vB[k] = store(round32(sB[k] * outB));  // DM(-32..-26, I4)
                    op(phase(1), opInc(0xC1D36), nullptr, sC);
                    modulation(sC, idx[l][1], m);
                    op(phase(3), opInc(0xC1D38), m, sD);
                    for (int k = 0; k < 4; ++k) smp[l][k] = round32(round32(sD[k] * outD[l]) + vB[k]);
                }
            }
            // The mix of oscillator o: (own * direct + acc) + other * cross, stored.
            for (int l = 0; l < 2; ++l) {
                const int mm = 1 - l;
                for (int k = 0; k < 4; ++k)
                    acc[l][k] = store(round32(round32(round32(smp[l][k] * double(rec_.direct[o][l])) + acc[l][k]) +
                                              round32(smp[mm][k] * double(rec_.cross[o][mm]))));
            }
        }
        for (int l = 0; l < 2; ++l)
            for (int k = 0; k < 4; ++k) out_[l][k] = store(round32(acc[l][k] * double(rec_.out[l])));
        return out_;
    }

    // 0x12406F..0x1241F4, in its order of operations.
    const Samples& stepWaveTable(float pitchIncrement) {
        using adr_detail::round32;
        const float p = std::clamp(pitchIncrement, -0.5f, 0.5f);  // CLIP F4 BY 0.5, DM(-29, I2)
        for (int o = 0; o < 2; ++o)
            for (int l = 0; l < 2; ++l) inc_[o][l] = fix31(round32(double(p) * double(rec_.ratio[o][l])));
        const double g = sawGain(p);  // DM(-30, I4)
        const Entry entry = tableEntry(p);
        for (int o = 0; o < 2; ++o)
            for (int l = 0; l < 2; ++l) {
                const std::uint32_t q = phase_[o][l], inc = inc_[o][l];
                const std::uint32_t at[2] = {q + inc, q + 3 * inc};  // DM(-28, I4), DM(-26, I4) (oscillator 2: -24, -22)
                phase_[o][l] = q + 4 * inc;
                for (int h = 0; h < 2; ++h) half_[o][h][l] = interpolate(entry, at[h]);
            }
        return tableMix(2, g);
    }
    // 0x1241F5..0x1243A8, in its order of operations: 0x12406F's table read and mix on four
    // oscillators per lane, detuned as 0x121884's ensemble, on the stack phases.
    const Samples& stepTableEnsemble(float pitchIncrement) {
        using adr_detail::round32;
        const float p = std::clamp(pitchIncrement, -0.5f, 0.5f);  // CLIP F4 BY 0.5, DM(-29, I2)
        const double g = sawGain(p);                               // DM(-26, I4)
        const double p2 = round32(double(p) + double(p));          // F4 + F4, DM(-28, I4)
        for (int l = 0; l < 2; ++l) {
            const double sp = ensembleSpread(mod_[l][0], 0x3F400000u);  // DM(-7, I2); 0.75
            const double base = round32(1.0 - sp);
            for (int o = 0; o < 4; ++o)  // DM(0xC238A + 6o + l), the four ratios of the record
                ensembleInc_[o][l] = store(round32(round32(round32(double(rec_.ratio[o][l]) * sp) + base) * p2));
        }
        const Entry entry = tableEntry(p);
        for (int o = 0; o < 4; ++o)
            for (int l = 0; l < 2; ++l) {
                const std::uint32_t inc = fix31(ensembleInc_[o][l]);  // FIX F1 BY 31 on the stored float
                for (int h = 0; h < 2; ++h) {                         // DM(0xC238C + 6o + l), DM(0xC238E + 6o + l)
                    stack_[o][l] += inc;
                    half_[o][h][l] = interpolate(entry, stack_[o][l]);
                }
            }
        return tableMix(4, g);
    }
    // The ensembles' detune spread (0x121884, 0x1219B4, 0x1241F5): k (c' + c'^4 + c'^4), c' = c + 0.06,
    // c the shape word, k the routine's constant.
    static double ensembleSpread(float c, std::uint32_t k) {
        using adr_detail::round32;
        const double cp = round32(double(c) + double(std::bit_cast<float>(0x3D75C28Fu)));  // 0.06
        double q = round32(cp * cp);
        q = round32(q * q);
        return round32(round32(round32(cp + q) + q) * double(std::bit_cast<float>(k)));
    }
    // The table routines' key entry (0x124090..0x1240DE, 0x12424B..0x124282): x = FIX(CLIP 2p BY
    // 0x3F7FF972 BY 31), normalised by EXP; its directory words 0 (start) and 1 (cycle length n),
    // through DM(-17, I1), the voice's directory. Before the first key on I1 = 0: no table, the
    // samples read 0.
    struct Entry {
        bool bound;
        std::uint32_t start, n;
    };
    Entry tableEntry(float p) const {
        using adr_detail::round32;
        const double top = double(std::bit_cast<float>(0x3F7FF972u));
        const std::int32_t x = std::abs(std::int32_t(fix31(std::clamp(round32(double(p) + double(p)), -top, top))));
        const int e = x == 0 ? -31 : 1 - std::countl_zero(std::uint32_t(x));  // EXP
        const std::uint32_t f = ((std::uint32_t(x) << -e) - 0x40000000u) >> 27;
        const int key = std::max(0, 8 * -std::max(e, -15) - int(f));
        const bool bound = bound_ && table_;
        return {bound, bound ? table_->directory[4 * key] : 0, bound ? table_->directory[4 * key + 1] : 0};
    }
    // One half-rate table sample at phase `at`: the product at * n (UUF), its high word the sample
    // index, the top 9 bits of its low word the phase f; 8 taps sum 2 s[start + i + k] c[f + 512 k]
    // (SSF, the high word); FLOAT BY -14, stored.
    float interpolate(const Entry& e, std::uint32_t at) const {
        if (!e.bound) return 0.0f;  // every tap reads 0
        const auto sample = [&](std::uint32_t i) -> std::int64_t {
            if (i >= table_->samples.size()) return 0;
            const std::uint16_t s = table_->samples[i];
            return signExtend_ ? std::int64_t(std::int16_t(s)) : std::int64_t(s);
        };
        const std::uint64_t m = std::uint64_t(at) * e.n;  // MRF = R10 * R3 (UUF)
        const std::uint32_t i = e.start + std::uint32_t(m >> 32), ph = (std::uint32_t(m) >> 23) & 0x1FF;
        std::int64_t acc = 0;  // MRF (SSF): 2 s c
        for (int k = 0; k < 8; ++k) acc += 2 * sample(i + k) * (*interp_)[ph + 512 * k];
        const std::int32_t r = std::int32_t(std::uint32_t(std::uint64_t(acc >> 32)));
        return store(std::ldexp(double(r), -14));  // FLOAT R0 BY -14
    }
    // The table routines' mix of their half-rate samples: direct plus the other lane's cross, each
    // oscillator in turn; times out and the gain g, each stored twice (k = 0, 1 and k = 2, 3); then
    // the half-band filter in place.
    const Samples& tableMix(int oscillators, double g) {
        using adr_detail::round32;
        for (int l = 0; l < 2; ++l) {
            const int other = 1 - l;
            double acc[2] = {0.0, 0.0};  // F12, F13
            for (int o = 0; o < oscillators; ++o)
                for (int h = 0; h < 2; ++h) {
                    acc[h] = round32(acc[h] + round32(double(half_[o][h][l]) * double(rec_.direct[o][l])));
                    acc[h] = round32(acc[h] + round32(double(half_[o][h][other]) * double(rec_.cross[o][other])));
                }
            for (int h = 0; h < 2; ++h) {
                const float y = store(round32(round32(acc[h] * double(rec_.out[l])) * g));
                out_[l][2 * h] = out_[l][2 * h + 1] = y;  // DM(-15, I2) and DM(-13, I2); DM(-11), DM(-9)
            }
        }
        halfBand_.run(out_);
        return out_;
    }
    // FIX F BY 31 on the register: round to nearest even, all ones out of range.
    static std::uint32_t fix31(double x) {
        const double r = std::nearbyint(std::ldexp(x, 31));
        if (!(r >= -2147483648.0 && r < 2147483648.0)) return 0xFFFFFFFFu;
        return std::uint32_t(std::int64_t(r));
    }
    // 0x122515's, 0x123277's, 0x123535's and 0x1238A2's soft pulse: sign(d) (1 - (1 - min(1, |d k|))^2), d = |FLOAT q| - a.
    static double softPulse(std::uint32_t q, double a, double k) {
        using adr_detail::round32;
        const double d = round32(std::fabs(toFloat31(q)) - a);
        const double e = round32(1.0 - std::min(1.0, std::fabs(round32(d * k))));  // CLIP 1 BY d k
        const double sg = std::copysign(1.0, d);
        return round32(sg - std::copysign(round32(e * e), sg));
    }
    // 0x121F96's, 0x122515's, 0x120BF8's, 0x121CD0's and 0x121B47's one-pole DC blocker, on the stored samples.
    void dcBlock() {
        using adr_detail::round32;
        const double k = double(std::bit_cast<float>(0x3F7F9DB2u));  // DM(0xC268A + l)
        for (int l = 0; l < 2; ++l) {
            double y = dcY_[l], x0 = dcX_[l];
            for (int j = 0; j < 4; ++j) {
                const double x = out_[l][j];
                y = round32(round32(x - x0) + round32(y * k));
                x0 = x;
                out_[l][j] = store(y);
            }
            dcX_[l] = float(x0), dcY_[l] = out_[l][3];
        }
    }
    // 0x121CD0's and 0x121AEF's mix of one source per lane, in place on the output words: the
    // other lane's sample times DM(-14 + m, rec) plus this lane's times DM(-16 + l, rec), times out.
    void sourceMix() {
        using adr_detail::round32;
        const Samples x = out_;
        for (int l = 0; l < 2; ++l) {
            const int m = 1 - l;
            for (int k = 0; k < 4; ++k)
                out_[l][k] = store(round32(round32(round32(double(x[m][k]) * rec_.cross[0][m]) +
                                           round32(double(x[l][k]) * rec_.direct[0][l])) * rec_.out[l]));
        }
    }
    // 0x12176B's and 0x121884's saw on four phase words: copysign((1 - min(1, |p h|))^2, u) - u,
    // u = p xor 2^31 as a fraction; the new phase.
    // The stacked routines' four phase steps: p + inc, p + 2 inc, then each + 2 inc.
    static void phaseSteps(std::uint32_t inc, std::uint32_t phase, std::uint32_t (&p)[4]) {
        p[0] = phase + inc, p[1] = phase + 2 * inc, p[2] = p[0] + 2 * inc, p[3] = p[1] + 2 * inc;
    }
    static std::uint32_t risingSaw(std::uint32_t inc, std::uint32_t phase, double half, double* out) {
        using adr_detail::round32;
        std::uint32_t p[4];
        phaseSteps(inc, phase, p);
        for (int k = 0; k < 4; ++k) {
            const double u = toFloat31(p[k] ^ 0x80000000u);
            // CLIP 1 BY: std::min(t, 1.0) keeps a NaN t, as the processor does
            const double e = round32(1.0 - std::min(std::fabs(round32(toFloat31(p[k]) * half)), 1.0));
            out[k] = round32(std::copysign(round32(e * e), u) - u);
        }
        return p[3];
    }
    // 0x1219B4's sample: each phase step softPulse(p, 0.5, half). Its CLIP drops a NaN where the
    // processor keeps one; no golden tells them apart (the output is all ones before the first key
    // on either way).
    static std::uint32_t softSquare(std::uint32_t inc, std::uint32_t phase, double half, double* out) {
        std::uint32_t p[4];
        phaseSteps(inc, phase, p);
        for (int k = 0; k < 4; ++k) out[k] = softPulse(p[k], 0.5, half);
        return p[3];
    }
    // The stacked routines' (0x12176B, 0x121884, 0x1219B4) mix of oscillator o into the cleared
    // output words: this lane's sample times g DM(0xC1D9A + 4o + l), plus the other lane's times
    // g DM(0xC1D9C + 4o + other), g this lane's (1 where the routine has none), the sum added to
    // the word and stored. sum: the sums as the register holds them (0x121884 and 0x1219B4
    // multiply their last sums without reloading the words).
    void accumulate(double (&acc)[2][4], double (&sum)[2][4], const double (&smp)[2][4], int o,
                    const double (&g)[2]) {
        using adr_detail::round32;
        for (int l = 0; l < 2; ++l) {
            const int m = 1 - l;
            const double wd = round32(g[l] * double(rec_.direct[o][l])), wc = round32(g[l] * double(rec_.cross[o][m]));
            for (int k = 0; k < 4; ++k) {
                sum[l][k] = round32(round32(round32(smp[l][k] * wd) + round32(smp[m][k] * wc)) + acc[l][k]);
                acc[l][k] = store(sum[l][k]);
            }
        }
    }
    static constexpr std::uint32_t kNoiseMul = 0x0BB38435u, kNoiseAdd = 0x3619636Bu;  // DM(0xC2BC2..0xC2BC3)
    static double toFloat31(std::uint32_t w) { return double(std::int32_t(w)) * 0x1p-31; }  // FLOAT R BY -31

    // The mix of every routine: a, b stored, then the routine's output gain on b. cleared: 0x121E16
    // adds the direct term to the cleared output word first (a -0 becomes +0).
    template <typename Out>
    void mix(const double (&s)[2][2][4], Out out, bool cleared = false) {
        using adr_detail::round32;
        for (int l = 0; l < 2; ++l) {
            const int m = 1 - l;
            for (int k = 0; k < 4; ++k) {
                double direct = round32(s[l][0][k] * rec_.direct[0][l]);
                if (cleared) direct = round32(direct + 0.0);
                const float a = store(round32(round32(s[m][0][k] * rec_.cross[0][m]) + direct));
                const float b = store(round32(round32(round32(s[l][1][k] * rec_.direct[1][l]) + a) +
                                              round32(s[m][1][k] * rec_.cross[1][m])));
                out_[l][k] = store(out(l, b));
            }
        }
    }

    // 0x121105's per-lane words: the cores' c and 0.5 / inc, the phase offset, the output gain.
    struct Shape {
        double c, half, gain, inv;
        std::uint32_t offset;
    };
    // Newton's 1 / d from RECIPS, scaled by num: two steps, as the firmware's.
    static double newton(double d, double num) {
        using adr_detail::round32;
        double r = double(fx::sharc::recips(adr_detail::storeF32(d)));
        double e = round32(r * d), q = round32(r * num);
        r = round32(2.0 - e);
        e = round32(r * e), q = round32(r * q);
        r = round32(2.0 - e);
        return round32(r * q);
    }
    static Shape shape(std::uint32_t inc, float m1, float m2) {
        using adr_detail::round32;
        const double f4 = toFloat31(inc);
        const double f4s = double(adr_detail::storeF32(f4));  // DM(-6, I4)
        const double g = gain(f4, 0x3EB0F34Du, 0x3DEBEF11u, 0x408AE2EAu);  // DM(-22, I4)
        const double x = std::clamp(round32(double(m1) + double(m2)), -1.0, 1.0);
        const double y = round32(1.0 - std::clamp(round32(f4s * 1.5), -1.0, 1.0));
        const double sh = round32(x * y);
        const double shs = double(adr_detail::storeF32(sh));  // DM(-4, I4)
        const double d = round32(1.0 - round32(sh * sh));
        const double half = double(adr_detail::storeF32(newton(f4, 0.5)));  // DM(-10, I4)
        const double inv = double(adr_detail::storeF32(newton(d, 1.0)));   // DM(0, I4)
        const double t = std::nearbyint(std::ldexp(round32(shs - 1.0), 30));  // FIX BY 30
        const std::uint32_t offset = std::uint32_t(std::int64_t(t)) << 1;      // ASHIFT BY 1
        return {f4s, half, g, inv, offset};
    }
    // 0x121105, one oscillator: the core on the phases, stored, minus the core on them minus off.
    static std::uint32_t parabolaPair(std::uint32_t inc, std::uint32_t phase, double c, double half,
                                      std::uint32_t off, double* out) {
        using adr_detail::round32;
        const std::uint32_t p0 = phase + inc, p1 = phase + 2 * inc, p2 = p0 + 2 * inc, p3 = p1 + 2 * inc;
        const std::uint32_t p[4] = {p0, p1, p2, p3};
        const std::uint32_t h[4] = {p0 - off, p1 - off, p2 - off, p3 - off};
        double first[4], second[4];
        parabola(p, half, c, first);
        parabola(h, half, c, second);
        for (int k = 0; k < 4; ++k) out[k] = round32(double(store(first[k])) - second[k]);
        return p3;
    }
    // A store that keeps a 0's sign (past the gain's knee the samples are +-0, 0x80000000 stored).
    // A NaN is the processor's all-ones word (0x12176B before the first key on: 0.5 / 0).
    static float store(double x) {
        if (std::isnan(x)) return std::bit_cast<float>(0xFFFFFFFFu);
        return x == 0.0 ? float(x) : adr_detail::storeF32(x);
    }

    // 0x12474C: four samples on the phases plus off, the gain times scale (R6); the new phase.
    static std::uint32_t core(std::uint32_t inc, std::uint32_t phase, double* out, double scale = 1.0,
                              std::uint32_t off = 0) {
        using adr_detail::round32;
        const double f4 = toFloat31(inc);
        constexpr double kKnee = double(std::bit_cast<float>(0x3EB0F34Du));   // 0.3456
        constexpr double kHalf = double(std::bit_cast<float>(0x3DEBEF11u));   // 0.1152
        constexpr double kScale = double(std::bit_cast<float>(0x408AE2EAu));  // 4.3402
        double f11 = round32(kKnee - f4);
        f11 = std::clamp(f11, -kHalf, kHalf);
        f11 = round32(f11 + kHalf);
        const double g = -round32(scale * round32(f11 * kScale));
        // 0.5 / inc: RECIPS, then two Newton steps
        double r = double(fx::sharc::recips(adr_detail::storeF32(f4)));
        double e = round32(r * f4), q = round32(r * 0.5);
        r = round32(2.0 - e);
        e = round32(r * e), q = round32(r * q);
        r = round32(2.0 - e);
        const double half = round32(r * q);
        const std::uint32_t p0 = phase + inc, p1 = phase + 2 * inc, p2 = p0 + 2 * inc, p3 = p1 + 2 * inc;
        const std::uint32_t p[4] = {p0 + off, p1 + off, p2 + off, p3 + off};
        for (int k = 0; k < 4; ++k) {
            const double u = toFloat31(p[k] ^ 0x80000000u);
            double x = std::min(1.0, std::fabs(round32(toFloat31(p[k]) * half)));
            x = round32(1.0 - x);
            x = round32(x * x);
            out[k] = round32(round32(u - std::copysign(x, u)) * g);
        }
        return p3;
    }

    // A routine's gain from the pitch increment (DM(0xC23A5)), stored at DM(0xC22AE):
    // (clip(knee - inc, +-half) + half) * scale.
    static double gain(double increment, std::uint32_t knee, std::uint32_t half, std::uint32_t scale) {
        return double(adr_detail::storeF32(gainRegister(increment, knee, half, scale)));
    }
    // That gain in the register, before its store (the FM routines use it there).
    static double gainRegister(double increment, std::uint32_t knee, std::uint32_t half, std::uint32_t scale) {
        using adr_detail::round32;
        const double h = double(std::bit_cast<float>(half));
        double f11 = std::clamp(round32(double(std::bit_cast<float>(knee)) - double(increment)), -h, h);
        f11 = round32(f11 + h);
        return round32(f11 * double(std::bit_cast<float>(scale)));
    }
    // 0x120B1D: 0.6912, 0.2304, 2.1701.
    static double sineGain(float increment) { return gain(increment, 0x3F30F34Bu, 0x3E6BEF0Fu, 0x400AE2EBu); }
    // 0x120FB5: the saw core's 0.3456, 0.1152, 4.3402.
    static double sawGain(float increment) { return gain(increment, 0x3EB0F34Du, 0x3DEBEF11u, 0x408AE2EAu); }

    // 0x124901 on four phases: u^2 - c (1 - x)^3; c is scaled by 4/3 in place.
    static void parabola(const std::uint32_t* p, double half, double& c, double* out) {
        using adr_detail::round32;
        c = round32(c * double(std::bit_cast<float>(0x3FAAAA8Fu)));  // 4/3
        for (int k = 0; k < 4; ++k) {
            const double u = toFloat31(p[k] ^ 0x80000000u);
            const double x = std::min(1.0, std::fabs(round32(toFloat31(p[k]) * half)));
            const double sq = round32(u * u);
            const double a = round32(1.0 - x);
            const double a3 = round32(round32(a * a) * a);
            out[k] = round32(sq - round32(a3 * c));
        }
    }

    // 0x120FB5, one oscillator: the core on the phases minus the core half a cycle away; the new phase.
    static std::uint32_t triangle(std::uint32_t inc, std::uint32_t phase, float increment, double* out) {
        using adr_detail::round32;
        const double f4 = double(increment);
        // 0.5 / inc: RECIPS, then two Newton steps; stored at DM(-10, I4)
        double r = double(fx::sharc::recips(increment));
        double e = round32(r * f4), q = round32(r * 0.5);
        r = round32(2.0 - e);
        e = round32(r * e), q = round32(r * q);
        r = round32(2.0 - e);
        const double half = double(adr_detail::storeF32(round32(r * q)));
        const std::uint32_t p0 = phase + inc, p1 = phase + 2 * inc, p2 = p0 + 2 * inc, p3 = p1 + 2 * inc;
        const std::uint32_t p[4] = {p0, p1, p2, p3};
        const std::uint32_t h[4] = {p0 - 0x80000000u, p1 - 0x80000000u, p2 - 0x80000000u, p3 - 0x80000000u};
        double c = f4, first[4], second[4];
        parabola(p, half, c, first);
        parabola(h, half, c, second);
        for (int k = 0; k < 4; ++k) out[k] = round32(double(store(first[k])) - second[k]);  // first stored, DM(-32..-26, I4)
        return p3;
    }

    // 0x12495B on the phases of 0x120B1D: four samples, the new phase.
    static std::uint32_t sine(std::uint32_t inc, std::uint32_t phase, double* out) {
        const std::uint32_t p0 = phase + inc, p1 = phase + 2 * inc, p2 = p0 + 2 * inc, p3 = p1 + 2 * inc;
        const std::uint32_t q[4] = {p0 - 0xC0000000u, p1 - 0xC0000000u, p2 - 0xC0000000u, p3 - 0xC0000000u};
        sineCore(q, out);
        return p3;
    }
    // v = 2^(4c) from kSqueezeBits at FIX(c BY 30): bits 23..30 the index, bits 0..22 the fraction.
    static double squeezeFactor(double c) {
        using adr_detail::round32;
        const std::uint32_t r4 = std::uint32_t(std::int64_t(std::nearbyint(std::ldexp(c, 30))));
        const std::uint32_t i = (r4 >> 23) & 0xFFu;
        const double frac = toFloat31((r4 & 0x7FFFFFu) << 8);
        const double a = std::bit_cast<float>(kSqueezeBits[i]), b = std::bit_cast<float>(kSqueezeBits[i + 1]);
        return round32(round32(round32(b - a) * frac) + a);
    }
    // R = Rx * Ry (SSFR): the signed fractional product, rounded to 32 bits (ties to even).
    static std::uint32_t ssfr(std::uint32_t a, std::uint32_t b) {
        const std::int64_t r = std::int64_t(std::int32_t(a)) * std::int64_t(std::int32_t(b)) * 2;
        std::int64_t hi = r >> 32;
        const std::uint64_t lo = std::uint64_t(r) & 0xFFFFFFFFu;
        if (lo > 0x80000000u || (lo == 0x80000000u && (hi & 1))) ++hi;
        return std::uint32_t(hi);
    }
    // 0x12495B on four words q: x = |q / 2^30| - 1, the polynomial.
    static void sineCore(const std::uint32_t* q, double* out) {
        using adr_detail::round32;
        constexpr double kOffset = -1.0;                                    // DM(0xC2268)
        constexpr double c12 = double(std::bit_cast<float>(0x3FC90FACu));   // DM(0xC2270)
        constexpr double c14 = double(std::bit_cast<float>(0xBF25591Eu));   // DM(0xC2272)
        constexpr double c16 = double(std::bit_cast<float>(0x3DA2ACAAu));   // DM(0xC2274)
        constexpr double c18 = double(std::bit_cast<float>(0xBB8DEBE6u));   // DM(0xC2276)
        for (int k = 0; k < 4; ++k) {
            const double x = round32(std::fabs(double(std::int32_t(q[k])) * 0x1p-30) + kOffset);
            const double x2 = round32(x * x);
            double t = round32(round32(c18 * x2) + c16);
            t = round32(round32(t * x2) + c14);
            t = round32(round32(t * x2) + c12);
            out[k] = round32(t * x);
        }
    }

    // 0x1247F6, one oscillator: minus the saw on the phases, plus the saw w behind; the new phase.
    static std::uint32_t pulse(std::uint32_t inc, std::uint32_t phase, std::uint32_t w, double* out,
                               double scale = 1.0) {
        using adr_detail::round32;
        const double f4 = toFloat31(inc);
        const double g = round32(scale * round32((round32(std::clamp(round32(double(std::bit_cast<float>(0x3EB0F34Du)) - f4),
                                                                  -double(std::bit_cast<float>(0x3DEBEF11u)),
                                                                  double(std::bit_cast<float>(0x3DEBEF11u))) +
                                                          double(std::bit_cast<float>(0x3DEBEF11u)))) *
                                                  double(std::bit_cast<float>(0x408AE2EAu))));
        double r = double(fx::sharc::recips(adr_detail::storeF32(f4)));
        double e = round32(r * f4), q = round32(r * 0.5);
        r = round32(2.0 - e);
        e = round32(r * e), q = round32(r * q);
        r = round32(2.0 - e);
        const double half = round32(r * q);
        const auto saw = [&](std::uint32_t p) {
            const double u = toFloat31(p ^ 0x80000000u);
            double x = std::min(1.0, std::fabs(round32(toFloat31(p) * half)));
            x = round32(1.0 - x);
            x = round32(x * x);
            return round32(u - std::copysign(x, u));
        };
        const std::uint32_t p0 = phase + inc, p1 = phase + 2 * inc, p2 = p0 + 2 * inc, p3 = p1 + 2 * inc;
        const std::uint32_t p[4] = {p0, p1, p2, p3};
        for (int k = 0; k < 4; ++k) {
            const float first = store(round32(0.0 - round32(saw(p[k]) * g)));  // M0 = 0, stored
            out[k] = double(store(round32(double(first) + round32(saw(p[k] - w) * g))));
        }
        return p3;
    }

    Routine routine_ = Routine::Saw;
    std::uint32_t width_ = 0xFFFFFFFFu;
    bool bound_ = false;  // DM(0xC122D) set: the first key on
    const WaveTable* table_ = nullptr;                       // 0x12406F's
    bool signExtend_ = true;
    const std::array<std::int32_t, 4096>* interp_ = nullptr;  // DM(0x96310..)
    HalfBand halfBand_;                                       // 0x12406F's
    // The table routines' half-rate samples [oscillator][h][lane]: 0x12406F's at p + inc, p + 3 inc,
    // DM(0xC2370 + 4o + 2h + l); 0x1241F5's at p + inc, p + 2 inc, DM(0xC238C + 6o + 2h + l).
    float half_[4][2][2] = {};
    float ensembleInc_[4][2] = {};  // 0x1241F5's increments, DM(0xC238A + 6o + l)
    float smooth_[2] = {};          // 0x121C68's DM(0xC23BD + l): 0 here, ASSUMED (w2_osc.h header)
    float mod_[2][2] = {};  // [lane]: DM(0xC23CB + lane), DM(0xC23CD + lane)
    std::uint32_t noise_[2] = {1u, 2u};  // DM(0xC3A6A + l)
    std::uint32_t pinkCount_[2] = {};    // 0x121B47: DM(5 + l, I2)
    float pinkRow_[10][2] = {};          // and its rows, DM(0xC28E2 + 2 r + l) for channel 0
    float dcX_[2] = {}, dcY_[2] = {};  // 0x121F96's DC blocker: DM(0xC2682 + l), DM(0xC2684 + l)
    bool keyReset_[4][2] = {};          // DM(0xC20AA + 4j + l)
    std::uint32_t keyOffset_[4] = {};   // DM(0xC212A + j)
    float fm_[12] = {};                 // DM(0xC1D35..0xC1D40)
    std::array<float, 387> fmRow_{};    // DM(0xE2336..0xE24B8)
    std::uint32_t fmPhase_[8][2] = {};  // DM(0xC26F2 + 2s + l), the image's 0
    std::int32_t sum_[2] = {};          // DM(0xC23A3 + l)
    OscRecord rec_;
    // DM(0xC23AB + 2o + l); words 2 and 3 only take the key on's offsets (ticket 96)
    std::uint32_t phase_[4][2] = {}, inc_[2][2] = {};
    float multiple_[3] = {1.0f, 2.0f, 0.5f};  // DM(0xC1D32..0xC1D34): the boot's 1, the image's 2, 0.5
    // DM(0xC26E2 + 2o + l), as the image leaves them (DM(-22, I3) - 32 for channel 0)
    std::uint32_t stack_[8][2] = {{0x10000000u, 0x42000000u}, {0x13000000u, 0x40000000u},
                                  {0x50000000u, 0x86000000u}, {0x57000000u, 0x80000000u},
                                  {0x90000000u, 0xCA000000u}, {0x9B000000u, 0xC0000000u},
                                  {0xD0000000u, 0x0E000000u}, {0xDF000000u, 0x00000000u}};
    Samples out_{};
};

}  // namespace nordvst::synth::w2
