// The ANALOG SHAPE and SHAPE SINE stages of source/synth/shapes.h against nd-matrix-1:
//
// - SHAPE 1, which nd-matrix-1 has no Rust port of, at 1e-5 against its Python model grid only;
// - word for word against nd-matrix-1's own Rust output (golden/synth_shapes_rust.h, dumped by
//   tools/ndm1_synth_shapes_dump.rs): its golden grid of each stage, and the running stage at 2F;
// - SHAPE 0, 1, 2 against the firmware run at any OSC CTRL (golden/synth_shape_word_oracle.h);
// - at nd-matrix-1's own tolerance against the Python bit-exact model grid it holds each stage to;
// - on FV: eight lanes of different pitch and shape word for word against eight float stages, in
//   the default MXCSR and with denormals flushed.
//
// Every check is calibrated: rerun on a known-bad input (a shape word one ulp off, i_sy = 2 dt,
// the render's f / F at 2F), it must fail.

#include "golden/compare.h"
#include "golden/synth_shape_saw_py.h"
#include "golden/synth_shape_word_oracle.h"
#include "golden/synth_shapes_rust.h"
#include "synth/shapes.h"

#include <immintrin.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <vector>

namespace {

namespace sy = nordvst::synth;
namespace g = nordvst::golden::synth_shapes;

using nordvst::fx::sharc::f;
using nordvst::fx::sharc::w;

int failures = 0;

void check(bool ok, const char* what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}

int differing(const std::vector<std::uint32_t>& got, const std::uint32_t* want) {
    int n = 0;
    for (std::size_t i = 0; i < got.size(); ++i) n += got[i] != want[i];
    return n;
}

double worst(const std::vector<std::uint32_t>& got, const std::uint32_t* want) {
    double m = 0;
    for (std::size_t i = 0; i < got.size(); ++i)
        m = std::fmax(m, std::fabs(double(f(got[i])) - double(f(want[i]))));
    return m;
}

// nd-matrix-1's SY_FRAME_RATE_HZ, F; the stages run at 2F.
constexpr float kSy = float(nordvst::fx::sharc::kFirmwareRateHz);

using Core = float (*)(float, float, float, float);

// One stage: its golden grid, nd-matrix-1's tolerance against the Python model, the core and a
// running stage (on float or FV) of 4 samples a call.
struct Stage {
    const char* name;
    int n;
    const std::uint32_t *phase, *inc, *shape, *python, *rust;
    double tolerance;
    Core core;
    bool shape0;  // nd-matrix-1's test passes freq = inc SY, so i_sy = (inc SY) / SY
    void (*run)(std::vector<std::uint32_t>& out, const float* dt, const float* shape, int rows, int calls);
    void (*lanes)(float* out, const float* dt, const float* shape, int calls);  // 8 lanes, FV
};

// `rows` stages on float, `calls` calls each.
template <class S>
void runFloat(std::vector<std::uint32_t>& out, const float* dt, const float* shape, int rows, int calls) {
    for (int r = 0; r < rows; ++r) {
        S st;
        for (int c = 0; c < calls; ++c) {
            float y[4];
            st.process(y, dt[r], shape[r]);
            for (float v : y) out.push_back(w(v));
        }
    }
}

// One FV stage, lane k at dt[k], shape[k]: out[(4 c + i) 8 + k].
template <class S>
void runLanes(float* out, const float* dt, const float* shape, int calls) {
    S st;
    const sy::FV d = sy::FV::load(dt), s = sy::FV::load(shape);
    for (int c = 0; c < calls; ++c) {
        sy::FV y[4];
        st.process(y, d, s);
        for (int i = 0; i < 4; ++i) y[i].store(out + (4 * c + i) * 8);
    }
}

#define STAGE(Name, core, S, tol, s0)                                                                 \
    Stage {                                                                                           \
        #Name, int(std::size(g::k##Name##GridPython)), g::k##Name##GridPhase, g::k##Name##GridInc,    \
            g::k##Name##GridShape, g::k##Name##GridPython, g::k##Name##GridRust, tol, core<float>, s0, \
            runFloat<S<float>>, runLanes<S<sy::FV>>                                                   \
    }

// In kRun* order. Tolerances: nd-matrix-1's tests of each stage against its Python model.
const Stage kStages[g::kStages] = {
    STAGE(Shape0, sy::shape0Core, sy::Shape0T, 1e-5, true),
    STAGE(Shape2, sy::shape2Core, sy::Shape2T, 1e-6, false),
    STAGE(Shape3, sy::shape3Core, sy::Shape3T, 2e-5, false),
    STAGE(Shape4, sy::shape4Core, sy::Shape4T, 2e-5, false),
    STAGE(Sine0, sy::sine0Core, sy::ShapeSine0T, 2e-6, false),
    STAGE(Sine1, sy::sine1Core, sy::ShapeSine1T, 2e-6, false),
    STAGE(Sine2, sy::sine2Core, sy::ShapeSine2T, 2e-6, false),
    STAGE(Sine3, sy::sine3Core, sy::ShapeSine3T, 2e-5, false),
    STAGE(Sine4, sy::sine4Core, sy::ShapeSine4T, 2e-5, false),  // grid: the core, before the high pass
    STAGE(Sine5, sy::sine5Core, sy::ShapeSine5T, 2e-5, false),
};

// The grid as nd-matrix-1's own test calls the stage; `iSyScale` 2 is the render's f / F, `nudge`
// moves every shape word by one ulp.
std::vector<std::uint32_t> grid(const Stage& s, float iSyScale = 1.0f, bool nudge = false) {
    std::vector<std::uint32_t> out;
    for (int i = 0; i < s.n; ++i) {
        const float inc = f(s.inc[i]);
        const float iSy = s.shape0 ? (inc * kSy) / kSy : inc;
        float shape = f(s.shape[i]);
        if (nudge) shape = std::nextafter(shape, 2.0f);
        out.push_back(w(s.core(f(s.phase[i]), inc, iSyScale * iSy, shape)));
    }
    return out;
}

// The running stage, rows of kRun*; `nudge` moves row 1's shape word by one ulp.
std::vector<std::uint32_t> run(const Stage& s, bool nudge = false) {
    float dt[g::kRunRows], shape[g::kRunRows];
    for (int r = 0; r < g::kRunRows; ++r) {
        dt[r] = f(g::kRunDt[r]);
        shape[r] = f(g::kRunShape[r]);
    }
    if (nudge) shape[1] = std::nextafter(shape[1], 2.0f);
    std::vector<std::uint32_t> out;
    s.run(out, dt, shape, g::kRunRows, g::kRunSamples / 4);
    return out;
}

void testStage(int k) {
    const Stage& s = kStages[k];
    std::printf("%s\n", s.name);
    const auto gr = grid(s);
    const int gridOff = differing(gr, s.rust);
    const double gridWorst = worst(gr, s.python);
    std::printf("    grid: %d of %d words differ from nd-matrix-1, worst %.3g against its Python model\n", gridOff,
                s.n, gridWorst);
    check(gridOff == 0, "grid word-identical to nd-matrix-1");
    check(gridWorst < s.tolerance, "grid within nd-matrix-1's tolerance of the Python model");
    check(differing(grid(s, 1.0f, true), s.rust) > 0, "calibrated: shape words one ulp off differ");
    check(worst(grid(s, 2.0f), s.python) >= s.tolerance, "calibrated: i_sy = 2 dt fails the tolerance");
    const std::uint32_t* want = g::kRunOut + std::size_t(k) * g::kRunRows * g::kRunSamples;
    const auto r = run(s);
    const int runOff = differing(r, want);
    std::printf("    running at 2F: %d of %d words differ\n", runOff, int(r.size()));
    check(runOff == 0,"running stage at 2F word-identical (5 rows x 256 samples)");
    check(differing(run(s, true), want) > 0, "calibrated: a shape word one ulp off differs");
}

// One stage on FV, eight lanes of different pitch and shape, against eight float stages.
void checkLanes(const char* name, decltype(Stage::run) run, decltype(Stage::lanes) runLanes) {
    constexpr int kCalls = 256;
    const float dt[8] = {1e-4f, 261.6256f / (2 * kSy), 0.004f, 0.0123f, 0.03f, 0.07f, 0.16f, 0.31f};
    const float shape[8] = {0.0f, 0.05f, 0.25f, 0.5f, 0.6180339f, 0.8f, 0.97f, 1.0f};
    std::vector<float> lanes(std::size_t(kCalls) * 4 * 8);
    runLanes(lanes.data(), dt, shape, kCalls);
    int off = 0, nudged = 0;
    for (int k = 0; k < 8; ++k) {
        std::vector<std::uint32_t> one, bad;
        run(one, &dt[k], &shape[k], 1, kCalls);
        const float worse = std::nextafter(shape[k], 2.0f);
        run(bad, &dt[k], &worse, 1, kCalls);
        for (int i = 0; i < 4 * kCalls; ++i) {
            const std::uint32_t lane = w(lanes[std::size_t(i) * 8 + k]);
            off += lane != one[i];
            nudged += lane != bad[i];
        }
    }
    std::printf("    %s: %d of %d words off; against one-ulp-off shapes %d\n", name, off, 8 * 4 * kCalls, nudged);
    check(off == 0 && nudged > 0, "lanes are the float stages word for word (calibrated: one ulp off differs)");
}

// Every stage on FV, SHAPE 1 (testShapeSaw) with them.
void testLanesOnce() {
    for (const Stage& s : kStages) checkLanes(s.name, s.run, s.lanes);
    checkLanes("Shape1", runFloat<sy::Shape1T<float>>, runLanes<sy::Shape1T<sy::FV>>);
}

void testLanes() {
    const unsigned csr = _mm_getcsr();
    std::printf("Lanes (eight voices per register), default mode\n");
    testLanesOnce();
    golden::flushDenormals();
    std::printf("Lanes, denormals flushed (FTZ / DAZ)\n");
    testLanesOnce();
    _mm_setcsr(csr);
}

// SHAPE 1 (no Rust port in nd-matrix-1) against its Python model (golden/synth_shape_saw_py.h),
// shape words 0 .. 1, starts across the cycle (the model is the oracle's word for word at any of
// them: tools/ndm1_synth_shape_word_oracle.py). Calibrated: the second saw shifted
// forward instead of back must fail. Its lanes: testLanes.
void testShapeSaw() {
    namespace p = nordvst::golden::synth_shape_saw;
    std::printf("SHAPE 1 (Saw)\n");
    constexpr double kTol = 1e-5;
    const int n = int(std::size(p::kPhase));
    const auto worstOf = [&](Core core, bool idle) {
        std::vector<std::uint32_t> got, want;
        for (int i = 0; i < n; ++i) {
            if ((f(p::kShape[i]) == 0.5f) != idle) continue;
            const float inc = f(p::kInc[i]);
            got.push_back(w(core(f(p::kPhase[i]), inc, inc, f(p::kShape[i]))));
            want.push_back(p::kOut[i]);
        }
        return worst(got, want.data());
    };
    const Core forward = [](float t, float dt, float, float shape) {
        const float h = 0.5f * sy::fade(2.0f * dt);
        return sy::sawDiff(t + 0.5f * shape, dt) * h + sy::sawDiff(t, dt) * h;
    };
    const double idle = worstOf(sy::shape1Core<float>, true), off = worstOf(sy::shape1Core<float>, false);
    const double bad = worstOf(forward, false);
    std::printf("    %d words: worst %.3g at the word 0.5, %.3g at the others; shifted forward %.3g\n", n, idle, off,
                bad);
    check(idle < kTol && off < kTol, "within 1e-5 of the Python model");
    check(bad >= kTol, "calibrated: the second saw shifted forward fails");
}

// SHAPE 0, 1, 2 against the firmware at the shape words OSC CTRL gives, 0 and 1 first: one call from
// the pass's phase. Calibrated: the shape word held at its idle 0.5 (what SHAPE 2 was wired to) fails.
void testShapeWord() {
    namespace o = nordvst::golden::synth_shape_word;
    struct Wave {
        const char* name;
        Core core;
    };
    constexpr Wave waves[] = {{"SHAPE 0", sy::shape0Core<float>}, {"SHAPE 1", sy::shape1Core<float>}, {"SHAPE 2", sy::shape2Core<float>}};
    for (int s = 0; s < int(std::size(waves)); ++s) {
        const auto off = [&](bool idle) {
            double m = 0.0;
            for (int i = s * o::kTrials; i < (s + 1) * o::kTrials; ++i) {
                const float dt = f(o::kDt[i]), shape = idle ? 0.5f : f(o::kShape[i]);
                for (int k = 0; k < 4; ++k) {   // the stage steps its phase before each sample
                    const double t = double(o::kPhase[i]) / 4294967296.0 + double(k + 1) * double(dt);
                    const double want = f(o::kOut[i * 4 + k]);
                    m = std::fmax(m, std::fabs(double(waves[s].core(float(t - std::floor(t)), dt, dt, shape)) - want));
                }
            }
            return m;
        };
        const double worst = off(false), idle = off(true);
        std::printf("%s against the firmware at %d shape words: worst %.3g; held at 0.5, %.3g\n", waves[s].name, o::kTrials, worst, idle);
        check(worst < 5e-5 && idle > 0.1, "the firmware's samples at any OSC CTRL (calibrated: the idle word fails)");
    }
}

}  // namespace

int main() {
    for (int k = 0; k < g::kStages; ++k) testStage(k);
    testShapeSaw();
    testShapeWord();
    testLanes();
    std::printf("%s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
