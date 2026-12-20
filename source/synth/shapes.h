#pragma once
// SHAPE waves 0..4 and SHAPE SINE waves 0..5: the ANALOG oscillator stages of the firmware
// strip, Core 2 routines, written as direct C++.
//
// Ported from nd-matrix-1 crates/nord-core/src/synth/ (rev 88cceab, PolyForm Noncommercial 1.0.0),
// keeping the same operations in the same order on plain floats:
//   SHAPE 0       0x1212D3 (helper 0x1251D4)  fw_shape.rs fw_shape_wave, parabola
//   SHAPE 1       0x12169D (helper 0x12501F)  no Rust port: synth_wave_model.py stage_shape_saw
//   SHAPE 2       0x121AB5                    fw_stages/laws.rs square_wave
//   SHAPE 3       0x120F55 (helper 0x12522E)  fw_shape34.rs shape3_core, cos_helper (= sinePoly)
//   SHAPE 4       0x12145E                    fw_shape34.rs shape4_core
//   SHAPE SINE 0  0x123427                    fw_sine_warps.rs shape_sine_wave
//   SHAPE SINE 1  0x1235C9                    fw_sine_warps.rs shape_sine_fold
//   SHAPE SINE 2  0x1232A5                    fw_sine_warps.rs shape_sine_gain
//   SHAPE SINE 3  0x12377D                    fw_sine3.rs shape_sine3_core, cube
//   SHAPE SINE 4  0x120DAB                    fw_sine_hp.rs shape_sine_hp_core, OutputHighPass
//   SHAPE SINE 5  0x122F1F                    fw_sine_warps.rs shape_sine_res
// with fade, signedPhase, sawDiff and wrap1 from sub_osc.h, and the phase step of
// fw_stages/mod.rs (the caller's `t = wrap_pos(t + dt, 1)`). Written once on the sample type T:
// float, or FV for eight voices at once (lanes.h). Every operation here is a lanes.h one, so FV
// gives each lane the float words. Held to nd-matrix-1's output word for word and to its Python-
// model grids at its own tolerances (tests/synth_shapes_test.cpp).
//
// Each core takes (t, dt, iSy, shape): t the phase in cycles, dt the increment per stage sample,
// iSy the increment the fade and width laws read (a = 2 iSy), shape the firmware's shape word s5.
// Cores that do not read dt ignore it. Rate: the stage runs at 2F (86 804.6875 Hz), 4 samples a
// call, iSy = dt = f / 2F, as nd-matrix-1's own golden tests call these cores and as SUB OSC 0
// does (sub_osc.h).
//
// Provenance (nd-matrix-1's): every stage VERIFIED by its Python model against the oracle, 320 of
// 320 words, the SHAPE SINEs and SHAPE 3, 4 across the shape word too (synth-stage-models-7.md s6).
// VERIFIED here by run (tools/ndm1_synth_shape_word_oracle.py, tests/synth_shapes_test.cpp): SHAPE 0, 1,
// 2 across the shape word, 66 Hz to 2.1 kHz, and that the word is OSC CTRL's k / 127.
// ASSUMED: the SHAPE SINE 4 high-pass coefficient stays at its idle
// value 0x3F7F9DB2 (its writer is not located); the program block (ratios, weights: one
// oscillator, level 1) is ASSUMED, OQ22; the phase starts at 0 when a voice starts.

#include "synth/lanes.h"
#include "synth/osc_unison.h"
#include "synth/sub_osc.h"

#include <bit>

namespace nordvst::synth {

namespace shape_words {
inline constexpr float w(unsigned u) { return std::bit_cast<float>(u); }

// fw_shape.rs FOUR_THIRDS, 1.3333334 = 0x3FAAAAAB as the Rust literal (its comment cites 0x3FAAAA8F).
inline constexpr float kFourThirds = 1.3333334f;
// laws.rs: the Shape Square amplitude 0x3F333333 and width fade 5.5.
inline constexpr float kSquareAmp = 0.7f;
inline constexpr float kWidthFade = 5.5f;
// fw_shape34.rs.
inline constexpr float kBiasK = w(0x3F2AAAAAu);
inline constexpr float kWidthK0 = w(0x3E3A2E7Fu);
inline constexpr float kTwoOverPi = w(0x3F22F983u);
inline constexpr float kNegPi4 = w(0xBF490FDBu);
inline constexpr float kBumpK = w(0x3F2AAA3Bu);  // also the 2/3 of fw_sine3.rs and fw_sine_hp.rs
// fw_sine_warps.rs: the sine polynomial of the helper 0x12522E (the same words as fw_shape34.rs
// C12..C18, 0x3FC90FAC 0xBF25591E 0x3DA2ACAA 0xBB8DEBE6), the sine fade, the laws.
inline constexpr float kSineC12 = 1.5707908f;
inline constexpr float kSineC14 = -0.6458911f;
inline constexpr float kSineC16 = 0.07943089f;
inline constexpr float kSineC18 = -0.0043311f;
inline constexpr float kFadeA = 0.69121236f;
inline constexpr float kFadeB = 0.23040412f;
inline constexpr float kFadeC = 2.1701f;
inline constexpr float kGainCeil = 15.0f;
inline constexpr float kGainNum = 0.181818f;
inline constexpr float kResTop = 0.987f;
inline constexpr float kResDamp = 0.85f;
// fw_sine3.rs pi 0x40490FDB; fw_sine_hp.rs pi 0x40490FD0 (two different words, as loaded).
inline constexpr float kPi3 = w(0x40490FDBu);
inline constexpr float kPiHp = w(0x40490FD0u);
// fw_sine_hp.rs.
inline constexpr float kHpEps = w(0x358637BDu);
inline constexpr float kHpPoly[4] = {w(0x3EFC9646u), w(0xBFBB9043u), w(0x3FEC7011u), w(0xBF1A171Au)};
inline constexpr float kInvTwoPi = w(0x3E22F981u);
inline constexpr float kHpCoef = w(0x3F7F9DB2u);
}  // namespace shape_words

// fw_shape.rs parabola: the band-limited parabola for phase p, increment inc, coefficient ka.
template <class T>
T parabola(T p, T inc, T ka) {
    const T xf = signedPhase(p);
    const T xo = signedPhase(p + 0.5f);
    const T w = 1.0f - minv(absv(xf) * 0.25f / inc, T(1.0f));
    return xo * xo - w * w * w * ka;
}

// fw_sine3.rs cube (and the bump of fw_shape34.rs shape3_core): (1 - min(1, |x| r7))^3 k.
template <class T>
T cube(T p, T r7, T k) {
    const T w = 1.0f - minv(absv(signedPhase(p)) * r7, T(1.0f));
    return w * w * w * k;
}

// fw_sine_warps.rs sine_poly: the sine polynomial of the helper 0x12522E on v = 2 y.
template <class T>
T sinePoly(T v) {
    using namespace shape_words;
    const T t = absv(v) - 1.0f;
    const T q = t * t;
    return t * (kSineC12 + q * (kSineC14 + q * (kSineC16 + q * kSineC18)));
}

// fw_sine_warps.rs fade: the sine stages' fade of a = 2 i_sy.
template <class T>
T sineFade(T a) {
    using namespace shape_words;
    return kFadeC * (kFadeB + clipv(kFadeA - a, kFadeB));
}

// fw_sine_warps.rs width: (1 - (1 - s5)^2)(1 - min(1, 5.5 a)).
template <class T>
T sineWidth(T a, T shape) {
    const T s = 1.0f - shape;
    return (1.0f - s * s) * (1.0f - minv(a * shape_words::kWidthFade, T(1.0f)));
}

// SHAPE 0 (0x1212D3), "Triangle": two parabolas (1 - W) / 2 cycles apart, W = s5 (1 - min(1, 3 i_sy)).
template <class T>
T shape0Core(T t, T dt, T iSy, T shape) {
    using namespace shape_words;
    dt = maxv(dt, T(1e-6f));
    const T a = 2.0f * iSy;
    const T width = clampv(shape, T(-1.0f), T(1.0f)) * (1.0f - minv(3.0f * iSy, T(1.0f)));
    const T d = 1.0f - width * width;
    const T g = fade(a);
    const T shift = 0.5f * (1.0f - width);
    const T k1 = kFourThirds * 2.0f * dt;
    const T k2 = kFourThirds * k1;
    return (parabola(t, dt, k1) - parabola(t + shift, dt, k2)) * g / maxv(d, T(1e-3f));
}

// SHAPE 1 (0x12169D), "Saw": the saw helper 0x12501F twice at amplitude 0.5 on the oscillator's own
// increment, the second s5 / 2 cycles back (the phase word plus 2 FIX(-s5 2^30)); the helper's
// sample is sawDiff times its fade g (synth_wave_model.py stage_shape_saw, saw_helper). The helper
// takes its fade from the oscillator's own increment, dt, so the core reads no iSy.
template <class T>
T shape1Core(T t, T dt, T, T shape) {
    const T h = 0.5f * fade(2.0f * dt);
    return sawDiff(t - 0.5f * shape, dt) * h + sawDiff(t, dt) * h;
}

// Its two-lane form: every law from the oscillator's own increment, unit scale.
template <class T>
T shape1Raw(T t, T, T own, T, T shape) {
    return shape1Core(t, own, own, shape);
}

// SHAPE 4 (0x12145E), "Parabolic": two parabolas s / 2 cycles apart, added, plus (2/3)(a^2 - 1).
template <class T>
T shape4Core(T t, T dt, T iSy, T shape) {
    using namespace shape_words;
    dt = maxv(dt, T(1e-6f));
    const T a = 2.0f * iSy;
    const T u = 1.0f - shape;
    const T d = maxv(1.0f + u * u - 0.5f * shape * shape, T(1e-3f));
    const T k = kFourThirds * 2.0f * dt;
    const T bias = kBiasK * (a * a - 1.0f);
    return (parabola(t, dt, k) + parabola(t - 0.5f * shape, dt, k) + bias) * fade(a) * 2.0f / d;
}

// SHAPE SINE 5 (0x122F1F), "ESaw": cos / (1 + k^2 + 2 k sin), level g (1 - 0.85 k).
template <class T>
T sine5Core(T t, T, T iSy, T shape) {
    using namespace shape_words;
    const T a = 2.0f * iSy;
    const T k = maxv(kResTop - 4.0f * a, T(0.0f)) * shape;
    const T s = sinePoly(2.0f * signedPhase(t));
    const T c = sinePoly(2.0f * signedPhase(t + 0.25f));
    return c / (1.0f + k * k + 2.0f * k * s) * sineFade(a) * (1.0f - kResDamp * k);
}

// UNISON's two-lane forms (analog-port ticket 12, osc_unison.h): each stage split, as its
// nd-matrix-1 Python model computes it, into one oscillator's raw output and the lane's scale that
// multiplies the mix. `lane` is the increment of the lane's oscillator 1 (inc1, the setup's),
// `own` the oscillator's (its phase step and the laws the model takes from its own increment),
// `pitch` the pitch word over 2 (dt), `shape` s5. At ratio 1 each is the core's operations split
// in two: the one-lane core is their product (oneLane), except SHAPE 0, 4 and SHAPE SINE 5,
// whose cores associate otherwise and are tied to it by synth_osc_unison_test.

// SHAPE 0 (synth_wave_model.py stage): the setup (a, width, g, the reciprocals, the offset) is
// the lane's, for both oscillators; the scale is g / D of lane x.
template <class T>
T shape0Raw(T t, T lane, T, T, T shape) {
    using namespace shape_words;
    const T dt = maxv(lane, T(1e-6f));
    const T width = clampv(shape, T(-1.0f), T(1.0f)) * (1.0f - minv(3.0f * lane, T(1.0f)));
    const T k1 = kFourThirds * 2.0f * dt;
    return parabola(t, dt, k1) - parabola(t + 0.5f * (1.0f - width), dt, kFourThirds * k1);
}
template <class T>
T shape0Scale(T lane, T, T shape) {
    const T width = clampv(shape, T(-1.0f), T(1.0f)) * (1.0f - minv(3.0f * lane, T(1.0f)));
    return fade(2.0f * lane) / maxv(1.0f - width * width, T(1e-3f));
}

// SHAPE 2 (synth_stage_shapes.py stage_shape_square): the width is the lane's, the pulse helper's
// fade and band limit the oscillator's own.
template <class T>
T shape2Raw(T t, T lane, T own, T, T shape) {
    using namespace shape_words;
    const T room = 1.0f - minv(2.0f * lane * kWidthFade, T(1.0f));
    const T w = clampv(clampv(shape, -room, room), T(-1.0f), T(1.0f));
    return kSquareAmp * fade(2.0f * own) * (sawDiff(t + 0.5f * (1.0f - w), own) - sawDiff(t, own));
}
// The scale of a stage whose raw output carries its whole level (SHAPE 2, SUB OSC 0).
template <class T>
T unitScale(T, T, T) {
    return T(1.0f);
}

// SHAPE 3 (synth_stage_shape3.py): the slope w is the lane's (from inc1), the fade, the bumps'
// reach and their level the pitch word's; the scale -2 g of the pitch word.
template <class T>
struct Shape3Setup {
    T w, k6, r7, shift, tw, g;

    Shape3Setup(T lane, T pitch, T shape) {
        using namespace shape_words;
        const T f = maxv(2.0f * pitch, T(1e-9f));
        const T limit = 14.0f * shape * shape + 2.0f;
        w = minv(maxv(kWidthK0 / maxv(2.0f * lane, T(1e-9f)), T(2.0f)), limit);
        tw = kTwoOverPi / w;
        k6 = kNegPi4 * w * kBumpK * f;
        r7 = 0.5f / f, shift = 0.5f / w;
        g = -2.0f * fade(f);
    }
    T raw(T t, T) const {
        const T x = clampv(w * signedPhase(t), T(-1.0f), T(1.0f));
        const T body = sinePoly(x) + tw;
        return body + cube(t + shift, r7, k6) + cube(t - shift, r7, k6);
    }
    T scale() const { return g; }
};

// SHAPE 4 (synth_stage_shape4.py): the whole setup is the lane's; the scale g 2 / d of lane x.
template <class T>
T shape4Raw(T t, T lane, T, T, T shape) {
    using namespace shape_words;
    const T dt = maxv(lane, T(1e-6f));
    const T a = 2.0f * lane;
    const T k = kFourThirds * 2.0f * dt;
    return parabola(t, dt, k) + parabola(t - 0.5f * shape, dt, k) + kBiasK * (a * a - 1.0f);
}
template <class T>
T shape4Scale(T lane, T, T shape) {
    const T u = 1.0f - shape;
    return fade(2.0f * lane) * 2.0f / maxv(1.0f + u * u - 0.5f * shape * shape, T(1e-3f));
}

// SHAPE SINE 0, 1, 2, 5 (synth_stage_shape_sine.py): the width, gain or resonance setup is the
// lane's (inc1); the phase step the oscillator's; the scale the sine fade of lane x (times
// -1 for 2, times 1 - 0.85 k for 5).
template <class T>
T sine0Raw(T t, T lane, T, T, T shape) {
    const T w = sineWidth(2.0f * lane, shape);
    const T x = signedPhase(t);
    const T hi = (x + 1.0f) / maxv(1.0f - w, T(1e-3f));
    const T y = select(hi >= 1.0f, (x - 1.0f) / (1.0f + w), hi);
    return sinePoly(2.0f * y);
}
template <class T>
T sineScale(T lane, T, T) {
    return sineFade(2.0f * lane);
}
template <class T>
struct Sine1Setup {
    T rho, g;

    Sine1Setup(T lane, T, T shape)
        : rho(1.0f / maxv(1.0f - sineWidth(2.0f * lane, shape), T(1e-3f))), g(sineFade(2.0f * lane)) {}
    T raw(T t, T) const {
        const auto upper = t >= 0.5f;
        const T x = 2.0f * select(upper, t - 0.5f, t);
        const T y = minv(x * rho, T(1.0f));
        return sinePoly(select(upper, 2.0f * y - 2.0f, 2.0f * y));
    }
    T scale() const { return g; }
};
template <class T>
struct Sine2Setup {
    T rho, off, g;

    Sine2Setup(T lane, T, T shape) {
        using namespace shape_words;
        const T a = 2.0f * lane;
        const T ceil = 1.0f + kGainCeil * shape * shape;
        rho = clampv(kGainNum / maxv(a, T(1e-6f)), T(1.0f), maxv(ceil, T(1.0f)));
        off = 1.0f - 1.0f / rho;
        g = -sineFade(2.0f * lane);
    }
    T raw(T t, T) const {
        const T y = clampv(signedPhase(t) * rho, T(-1.0f), T(1.0f));
        return sinePoly(2.0f * y) - off;
    }
    T scale() const { return g; }
};
template <class T>
T sine5Raw(T t, T lane, T, T, T shape) {
    using namespace shape_words;
    const T k = maxv(kResTop - 4.0f * (2.0f * lane), T(0.0f)) * shape;
    const T s = sinePoly(2.0f * signedPhase(t));
    const T c = sinePoly(2.0f * signedPhase(t + 0.25f));
    return c / (1.0f + k * k + 2.0f * k * s);
}
template <class T>
T sine5Scale(T lane, T, T shape) {
    using namespace shape_words;
    const T k = maxv(kResTop - 4.0f * (2.0f * lane), T(0.0f)) * shape;
    return sineFade(2.0f * lane) * (1.0f - kResDamp * k);
}

// SHAPE SINE 3 (synth_stage_shape_sine3.py): the whole setup is the pitch word's (its fade, the
// width's room, the cubes), the phase step the oscillator's.
template <class T>
struct Sine3Setup {
    T ra, rb, k, r7, zv, half, g;

    Sine3Setup(T, T pitch, T shape) {
        using namespace shape_words;
        const T f = maxv(2.0f * pitch, T(1e-9f));
        const T vr = sineWidth(f, shape);
        ra = 1.0f / maxv(1.0f - vr, T(1e-3f)), rb = 1.0f / (1.0f + vr);
        k = kPi3 * (ra - rb) * kBumpK * f;
        r7 = 0.5f / f;
        zv = kTwoOverPi * vr;
        half = 0.5f * vr;
        g = fade(f);
    }
    T raw(T t, T) const {
        const T x = signedPhase(t);
        const T hi = (x + 1.0f) * ra;
        const T y = select(hi >= 1.0f, (x - 1.0f) * rb, hi);
        T v = 2.0f * y + 1.0f;
        v = select(v >= 2.0f, v - 4.0f, v);
        const T z = sinePoly(v) + zv;
        return cube(t + 0.5f, r7, k) + z + cube(t + half, r7, k);
    }
    T scale() const { return g; }
};

// SHAPE SINE 4 (synth_stage_shape_sine2.py), before its output high pass: the fold's reach and
// dip are the pitch word's (pq), the fade lane x's (inc1).
template <class T>
struct Sine4Setup {
    T ir, k, p, s1, s0, g;

    Sine4Setup(T lane, T pitch, T shape) {
        using namespace shape_words;
        const T u = 1.0f - clampv(10.0f * shape, T(-1.0f), T(1.0f));
        const T q = maxv(1.0f - u * u, T(kHpEps));
        const T pq = 2.0f * pitch * q;
        ir = kInvTwoPi / maxv(pq, T(1e-9f));
        k = kPiHp * kBumpK * pq;
        p = (((kHpPoly[0] * shape + kHpPoly[1]) * shape + kHpPoly[2]) * shape + kHpPoly[3]) * shape + 1.0f;
        s1 = shape + 1.0f, s0 = 1.0f - shape;
        g = fade(2.0f * lane);
    }
    T raw(T t, T) const {
        const T y = absv(sinePoly(2.0f * signedPhase(t)) * s1 + s0);
        const T w = 1.0f - minv(y * ir, T(1.0f));
        return w * w * w * k + y - p;
    }
    T scale() const { return g; }
};

// The one-lane sample of a stage whose core is its two-lane parts on one oscillator: Raw with that
// oscillator's increment for every law (iSy the setup's, dt the phase step's), times Scale. Word for
// word the core it replaces (synth_shapes_test, synth_sync_test, their goldens).
template <class T, T (*Raw)(T, T, T, T, T), T (*Scale)(T, T, T)>
T oneLane(T t, T dt, T iSy, T shape) {
    return Raw(t, iSy, dt, iSy, shape) * Scale(iSy, iSy, shape);
}

// The one-lane core of a SetupStageT stage, as the grids call cores (iSy the setup's, dt the
// phase step's).
template <class T, class Setup>
T setupCore(T t, T dt, T iSy, T shape) {
    const Setup s(iSy, iSy, shape);
    return s.raw(t, dt) * s.scale();
}

// SHAPE 2 (0x121AB5), "Square": two band-limited saws a pulse width apart.
template <class T>
T shape2Core(T t, T dt, T iSy, T shape) {
    return oneLane<T, shape2Raw<T>, unitScale<T>>(t, dt, iSy, shape);
}
// SHAPE 3 (0x120F55), "Half Sine": a cosine bump of slope w around phase 0, two cubes at +-1/(2w).
template <class T>
T shape3Core(T t, T dt, T iSy, T shape) {
    return setupCore<T, Shape3Setup<T>>(t, dt, iSy, shape);
}
// SHAPE SINE 0 (0x123427), "Saw": the sine of a phase warped around the knee -w.
template <class T>
T sine0Core(T t, T dt, T iSy, T shape) {
    return oneLane<T, sine0Raw<T>, sineScale<T>>(t, dt, iSy, shape);
}
// SHAPE SINE 1 (0x1235C9), "Square": the half-cycle magnitude stretched by 1 / (1 - w), clipped at 1.
template <class T>
T sine1Core(T t, T dt, T iSy, T shape) {
    return setupCore<T, Sine1Setup<T>>(t, dt, iSy, shape);
}
// SHAPE SINE 2 (0x1232A5), "Pulse": the phase amplified by rho and clipped, minus 1 - 1/rho, level -g.
template <class T>
T sine2Core(T t, T dt, T iSy, T shape) {
    return setupCore<T, Sine2Setup<T>>(t, dt, iSy, shape);
}
// SHAPE SINE 3 (0x12377D), "Squeeze": the wave 0 warp into the sine, plus two band-limited cubes.
template <class T>
T sine3Core(T t, T dt, T iSy, T shape) {
    return setupCore<T, Sine3Setup<T>>(t, dt, iSy, shape);
}
// SHAPE SINE 4 (0x120DAB), "Fold", before its output high pass: y = |sine (1 + s5) + (1 - s5)|,
// a cubic dip where y is small, minus the offset p(s5), times the saw fade.
template <class T>
T sine4Core(T t, T dt, T iSy, T shape) {
    return setupCore<T, Sine4Setup<T>>(t, dt, iSy, shape);
}

// A stage that is its core on one phase: one call of 4 stage samples at 2F. With `Raw` and
// `Scale` it plays UNISON's two-lane form (osc_unison.h) when given the level's words. `Step`: a
// phase's advance a stage sample, in increments (SUB OSC's sub phase runs at half the pitch).
template <class T, T (*Core)(T, T, T, T), T (*Raw)(T, T, T, T, T) = nullptr, T (*Scale)(T, T, T) = nullptr,
          float Step = 1.0f>
struct PhaseStageT {
    T t = 0.0f;  // phase, cycles: oscillator 1 of lane x
    // UNISON: oscillator 1 of lane y, oscillator 2 of lanes x and y, 0 at a voice start (ASSUMED)
    T ty = 0.0f, t2x = 0.0f, t2y = 0.0f;

    template <class F>
    void forEachState(F f) {
        f(t);
        f(ty);
        f(t2x);
        f(t2y);
    }

    // dt = f / 2F; shape the firmware's shape word s5; `uni` UNISON's words (none: one lane), and
    // with them lane y's samples into `outY` unless it is null (ticket 17).
    void process(T out[4], T dt, T shape, const OscUnisonWords* uni = nullptr, T* outY = nullptr) {
        if constexpr (Raw != nullptr) {
            if (uni != nullptr) return processLanes(out, outY, dt, shape, *uni);
        }
        for (int i = 0; i < 4; ++i) {
            out[i] = Core(t, dt, dt, shape);
            t = wrap1(t + Step * dt);
        }
    }

    // mixLanes (osc_unison.h), times each lane's scale (its oscillator 1's increment) and P[16]
    // over level 0's; lane y's only into a non-null `outY`
    void processLanes(T out[4], T* outY, T dt, T shape, const OscUnisonWords& w) {
        const T d1x = dt * w.r1x, d1y = dt * w.r1y, d2x = dt * w.r2x, d2y = dt * w.r2y;
        const T scale = Scale(d1x, dt, shape) * w.p16OverLevel0;
        const T scaleY = outY != nullptr ? Scale(d1y, dt, shape) * w.p16OverLevel0 : T(0.0f);
        for (int i = 0; i < 4; ++i) {
            const T o1x = Raw(t, d1x, d1x, dt, shape), o1y = Raw(ty, d1y, d1y, dt, shape);
            const T o2x = Raw(t2x, d1x, d2x, dt, shape), o2y = Raw(t2y, d1y, d2y, dt, shape);
            out[i] = mixLanes(w.x, o1x, o1y, o2x, o2y) * scale;
            if (outY != nullptr) outY[i] = mixLanes(w.y, o1y, o1x, o2y, o2x) * scaleY;
            t = wrap1(t + Step * d1x);
            ty = wrap1(ty + Step * d1y);
            t2x = wrap1(t2x + Step * d2x);
            t2y = wrap1(t2y + Step * d2y);
        }
    }
};

// SUB OSC 0 (sub_osc.h subCore, synth_stage_sub.py): each oscillator takes every law from its own
// increment, its sub phase at half the pitch; the mix of synth_stage_sub.py, unit scale.
template <class T>
T subRaw(T u, T, T own, T, T s5) {
    return subCore(u, own, own, s5);
}
template <class T> using SubOsc0T = PhaseStageT<T, subCore<T>, subRaw<T>, unitScale<T>, 0.5f>;
using SubOsc0 = SubOsc0T<float>;

template <class T> using Shape0T = PhaseStageT<T, shape0Core<T>, shape0Raw<T>, shape0Scale<T>>;
template <class T> using Shape1T = PhaseStageT<T, shape1Core<T>, shape1Raw<T>, unitScale<T>>;
template <class T> using Shape2T = PhaseStageT<T, shape2Core<T>, shape2Raw<T>, unitScale<T>>;
template <class T> using Shape4T = PhaseStageT<T, shape4Core<T>, shape4Raw<T>, shape4Scale<T>>;
template <class T> using ShapeSine0T = PhaseStageT<T, sine0Core<T>, sine0Raw<T>, sineScale<T>>;
template <class T> using ShapeSine5T = PhaseStageT<T, sine5Core<T>, sine5Raw<T>, sine5Scale<T>>;

// A stage whose setup (the laws of the lane's increment, the pitch word and the shape word) is
// built once a call, as the firmware builds it once a call: Setup(lane, pitch, shape) gives the
// lane's scale() and one oscillator's raw(t, own). Otherwise PhaseStageT: the one-lane form is
// raw(t, dt) scale() on Setup(dt, dt, shape), the two-lane form mix_lanes.
template <class T, class Setup>
struct SetupStageT {
    T t = 0.0f;  // phase, cycles: oscillator 1 of lane x
    // UNISON: oscillator 1 of lane y, oscillator 2 of lanes x and y, 0 at a voice start (ASSUMED)
    T ty = 0.0f, t2x = 0.0f, t2y = 0.0f;

    template <class F>
    void forEachState(F f) {
        f(t);
        f(ty);
        f(t2x);
        f(t2y);
    }

    // dt = f / 2F; shape the firmware's shape word s5; `uni` UNISON's words (none: one lane), and
    // with them lane y's samples into `outY` unless it is null (ticket 17).
    void process(T out[4], T dt, T shape, const OscUnisonWords* uni = nullptr, T* outY = nullptr) {
        if (uni != nullptr) return processLanes(out, outY, dt, shape, *uni);
        const Setup s(dt, dt, shape);
        for (int i = 0; i < 4; ++i) {
            out[i] = s.raw(t, dt) * s.scale();
            t = wrap1(t + dt);
        }
    }

    // PhaseStageT::processLanes, each lane's setup once
    void processLanes(T out[4], T* outY, T dt, T shape, const OscUnisonWords& w) {
        const T d1x = dt * w.r1x, d1y = dt * w.r1y, d2x = dt * w.r2x, d2y = dt * w.r2y;
        const Setup sx(d1x, dt, shape), sy(d1y, dt, shape);
        const T scale = sx.scale() * w.p16OverLevel0, scaleY = sy.scale() * w.p16OverLevel0;
        for (int i = 0; i < 4; ++i) {
            const T o1x = sx.raw(t, d1x), o1y = sy.raw(ty, d1y), o2x = sx.raw(t2x, d2x), o2y = sy.raw(t2y, d2y);
            out[i] = mixLanes(w.x, o1x, o1y, o2x, o2y) * scale;
            if (outY != nullptr) outY[i] = mixLanes(w.y, o1y, o1x, o2y, o2x) * scaleY;
            t = wrap1(t + d1x);
            ty = wrap1(ty + d1y);
            t2x = wrap1(t2x + d2x);
            t2y = wrap1(t2y + d2y);
        }
    }
};


// fw_sine_hp.rs OutputHighPass::process, y = (x - x1) + c y1: the stages that end on it.
template <class T>
T outputHighPass(T x, T& x1, T& y1) {
    const T y = (x - x1) + shape_words::kHpCoef * y1;
    x1 = x;
    y1 = y;
    return y;
}

// A stage, then fw_sine_hp.rs OutputHighPass per stage sample on each lane's output (SHAPE SINE
// 4, and SYNC 1 and 3 of sync.h).
template <class T, class Stage>
struct HighPassT {
    Stage stage;  // the stage before its high pass, its phases and UNISON's two-lane form
    T x1 = 0.0f;  // high pass: previous input
    T y1 = 0.0f;  // high pass: previous output
    T x1y = 0.0f, y1y = 0.0f;   // lane y's (ticket 17), 0 at a voice start

    template <class F>
    void forEachState(F f) {
        stage.forEachState(f);
        f(x1);
        f(y1);
        f(x1y);
        f(y1y);
    }

    // the high pass on each lane's mix (synth_stage_shape_sine2.py output_high_pass); lane y's
    // into a non-null `outY`, given `uni` and a stage with UNISON's two-lane form
    void process(T out[4], T dt, T shape, const OscUnisonWords* uni = nullptr, T* outY = nullptr) {
        stage.process(out, dt, shape, uni, outY);
        for (int i = 0; i < 4; ++i) out[i] = outputHighPass(out[i], x1, y1);
        if (outY != nullptr && uni != nullptr)
            for (int i = 0; i < 4; ++i) outY[i] = outputHighPass(outY[i], x1y, y1y);
    }
};

// SHAPE 3 and SHAPE SINE 1..4: their setups once a call (SetupStageT)
template <class T> using Shape3T = SetupStageT<T, Shape3Setup<T>>;
template <class T> using ShapeSine1T = SetupStageT<T, Sine1Setup<T>>;
template <class T> using ShapeSine2T = SetupStageT<T, Sine2Setup<T>>;
template <class T> using ShapeSine3T = SetupStageT<T, Sine3Setup<T>>;
template <class T> using ShapeSine4T = HighPassT<T, SetupStageT<T, Sine4Setup<T>>>;

}  // namespace nordvst::synth
