// UNISON on the single-oscillator stages (analog-port ticket 12; PURE 0..6, MISC 0 and 1 since
// ticket 16, the noise stages from the lanes' generator words): each stage's two-oscillator,
// two-lane form at UNISON levels 1..3 against nd-matrix-1's firmware-exact Python models fed the
// same P words (tests/golden/synth_osc_unison_py.h, tools/ndm1_synth_osc_unison_py.py), within the
// stage's own bound (its one-lane port's against the same models); level 0's one-lane form against
// the same golden. Calibrated: the one-lane form at levels 1..3 fails the bound.
//
// The models include P[16]; the stages leave it to the level table (wave_level.h), so the port's
// words are compared with the models' over level 0's P[16], the unit the one-lane bounds are held at.

#include "golden/compare.h"
#include "golden/synth_osc_unison_py.h"
#include "synth/misc.h"
#include "synth/pure.h"
#include "synth/shapes.h"
#include "synth/sub_osc.h"
#include "synth/sync.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

namespace {

namespace sy = nordvst::synth;
namespace g = nordvst::golden::synth_osc_unison;
namespace ow = nordvst::synth::osc_unison_words;

int failures = 0;

void check(bool ok, const char* what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}

using golden::value;

template <class T> using SquareT = sy::Sync3T<T>;

constexpr int kLevels = sy::kUnisonLevels;
constexpr int kBlocks = kLevels + 1;   // the golden's: levels 0..3, then the stress words
constexpr int kRows = int(std::size(g::kDt)) * int(std::size(g::kS5));

// Which output is held to which golden lane: lane x to kOut, lane y to kOutY (ticket 17), and lane
// x to kOutY (the calibration of lane y: a section without lane y would copy lane x).
enum class Lane { X, Y, XAsY };

// One call's phases as the model reports them, a stage sample on (worstOf): in cycles, and as words.
struct Phases {
    const std::uint32_t* model;
    float operator()(int k, float inc) const {
        const float t = float(std::fmod(double(model[k]) / 4294967296.0 + double(inc), 1.0));
        return t >= 1.0f ? 0.0f : t;
    }
    std::uint32_t word(int k, float inc) const { return model[k] + sy::fix<32>(inc); }
};

// The worst distance, over block `level` of the golden (levels 0..3, then the stress words), of
// stage `s` (ow::kStages[s]) against the golden; `oneLane` plays it on the one-lane form (the
// calibration). `setPhases(stage, at, dt, s5, r)` puts a call's phases into the stage: `at(k, inc)`
// is the call's phase k (oscillator 1 of lanes x, y, then phase 2 of lanes x, y, as the model
// reports them) a stage sample on, the sample's advance `inc`; `r` the ratios r1x, r1y, r2x, r2y.
// `wantBlock`, when set, is the golden block the outputs are held to (known-bad: another's).
template <class Stage, class Set>
double worstOf(int s, int level, bool oneLane, Set setPhases, Lane lane = Lane::X, int wantBlock = -1) {
    double worst = 0.0;
    const float p16 = value(ow::kOscUnisonBits[s][0][8]);
    const sy::OscUnisonWords stress = ow::fromBits(g::kStress, ow::kOscUnisonBits[s][0][8]);
    const sy::OscUnisonWords* uni = oneLane           ? nullptr
                                    : level == kLevels ? &stress
                                                       : sy::oscUnisonWords(ow::kStages[s][0], ow::kStages[s][1], level);
    for (int r = 0; r < kRows; ++r) {
        const float dt = value(g::kDt[r / int(std::size(g::kS5))]), s5 = value(g::kS5[r % int(std::size(g::kS5))]);
        const std::uint32_t* want = (lane == Lane::X ? g::kOut : g::kOutY)
                                    + std::size_t(((s * kBlocks + (wantBlock < 0 ? level : wantBlock)) * kRows + r) * g::kCalls * 4);
        // each call from the model's own input phases (Q32 cycles), as nd-matrix-1's grids are
        // held (a float phase run on its own drifts from the firmware's Q32 one): the firmware's
        // call returns its samples at phase + k inc, k = 1 .. 4, the port's at phase + k inc,
        // k = 0 .. 3, so the port starts a step on; a phase a rounding below 1 is the port's 0
        const std::uint32_t* phase = g::kPhase + std::size_t(((s * kBlocks + level) * kRows + r) * g::kCalls * 4);
        const float ratios[4] = {uni ? uni->r1x : 1.0f, uni ? uni->r1y : 1.0f, uni ? uni->r2x : 1.0f,
                                 uni ? uni->r2y : 1.0f};
        Stage st;
        for (int c = 0; c < g::kCalls; ++c) {
            setPhases(st, Phases{phase + 4 * c}, dt, s5, ratios);
            float x[4], y[4];
            st.process(x, dt, s5, uni, y);
            const float* got = lane == Lane::Y ? y : x;
            for (int i = 0; i < 4; ++i)
                worst = std::fmax(worst, std::fabs(double(got[i]) - double(value(want[4 * c + i])) / p16));
        }
    }
    return worst;
}

// The most an error e in each oscillator's output can add up to at lane x: the mix's weights and
// gain, sum |w| |gain| (the scale multiplies the one-lane form too, so e is measured with it), over
// oscillator 1 of both lanes, and oscillator 2's where the stage mixes one (`twoOscillators`), on
// lane x's weights or lane y's (`laneY`).
double reach(int s, int level, bool twoOscillators, bool laneY = false) {
    const sy::OscUnisonWords w =
        ow::fromBits(level == kLevels ? g::kStress : ow::kOscUnisonBits[s][level], ow::kOscUnisonBits[s][0][8]);
    const sy::LaneWeights& l = laneY ? w.y : w.x;
    const double second = twoOscillators ? std::fabs(l.own2) + std::fabs(l.other2) : 0.0;
    return (std::fabs(l.own1) + std::fabs(l.other1) + second) * std::fabs(w.p16OverLevel0);
}

// Returns the per-oscillator allowance e it held the stage to. `level0Held` (ticket 16's stages,
// whose level 0 is new): e is `bound`, and level 0 is held to it too.
template <class Stage, class Set>
double testStage(int s, const char* name, double bound, Set setPhases, bool twoOscillators = true,
                 double boundY = 0.0, bool level0Held = false) {
    // one oscillator's allowance: the stage's own bound (its grid's), or the one-lane port's
    // distance on these same calls where that is larger (the calls reach past the grids: dt 0.15,
    // inside the fades, and every phase of the cycle), per unit of level 0's reach
    const double level0 = worstOf<Stage>(s, 0, false, setPhases) / reach(s, 0, twoOscillators);
    const double e = level0Held ? bound : std::fmax(bound, level0);
    if (level0Held) {
        const double bad = worstOf<Stage>(s, 0, false, setPhases, Lane::X, 1) / reach(s, 0, twoOscillators);
        std::printf("%s: level 0 (UNISON OFF, the one-lane form) worst %.3g, %.2f of the bound; against level 1's "
                    "models %.3g times it\n", name, level0, level0 / e, bad / e);
        check(level0 < e && bad >= e,
              "level 0 within the bound of the Python models (calibrated: level 1's models fail it)");
    }
    // each block against its own reach times e: four oscillators, each within e of its model,
    // summed by the mix's weights and gain; lane y (ticket 17) at its own weights' reach, the
    // same e per oscillator unless the stage names its own (boundY)
    double worst = 0.0, worstOneLane = 0.0, ratio = 0.0, ratioOneLane = 1e300;
    const double eY = std::fmax(e, boundY);
    double worstY = 0.0, ratioY = 0.0, ratioXAsY = 1e300;
    for (int b = 1; b < kBlocks; ++b) {
        const double d = worstOf<Stage>(s, b, false, setPhases), o = worstOf<Stage>(s, b, true, setPhases);
        worst = std::fmax(worst, d);
        worstOneLane = std::fmax(worstOneLane, o);
        ratio = std::fmax(ratio, d / (reach(s, b, twoOscillators) * e));
        ratioOneLane = std::fmin(ratioOneLane, o / (reach(s, b, twoOscillators) * e));
        const double reachY = reach(s, b, twoOscillators, true) * eY;
        const double dy = worstOf<Stage>(s, b, false, setPhases, Lane::Y);
        worstY = std::fmax(worstY, dy);
        ratioY = std::fmax(ratioY, dy / reachY);
        ratioXAsY = std::fmin(ratioXAsY, worstOf<Stage>(s, b, false, setPhases, Lane::XAsY) / reachY);
    }
    std::printf("%s: levels 1..3 and the stress words worst %.3g against the Python models, %.2f of the bound "
                "(one oscillator %.3g); the one-lane form there %.3g, at least %.3g times it\n",
                name, worst, ratio, e, worstOneLane, ratioOneLane);
    std::printf("%s: lane y worst %.3g, %.2f of its bound; lane x in its place at least %.3g times it\n", name,
                worstY, ratioY, ratioXAsY);
    check(ratio < 1.0, "the two-lane form within its oscillators' bound of the Python models");
    check(ratioOneLane >= 1.0, "calibrated: the one-lane form at each of levels 1..3 and the stress words fails it");
    check(ratioY < 1.0 && ratioXAsY >= 1.0,
          "lane y within its oscillators' bound of the Python models (calibrated: lane x's output fails it)");
    return e;
}

// The two-lane form's worst ratio to the allowance `e` (testStage's) over levels 1..3 and the
// stress words: a known-bad stage's must reach 1.
template <class Stage, class Set>
double ratioAt(int s, double e, Set setPhases, Lane lane = Lane::X) {
    double ratio = 0.0;
    for (int b = 1; b < kBlocks; ++b) ratio = std::fmax(ratio, worstOf<Stage>(s, b, false, setPhases, lane) / (reach(s, b, true, lane == Lane::Y) * e));
    return ratio;
}

// testStage on a stage of phase words (`words` sets them), the bound held as it is: level 0's float
// phase does not widen it. What a float phase costs is measured by synth_sync_test.
template <class Stage, class Words>
void testWords(int s, const char* name, double bound, Words words) {
    testStage<Stage>(s, name, bound, words);
    const double x = ratioAt<Stage>(s, bound, words), y = ratioAt<Stage>(s, bound, words, Lane::Y);
    std::printf("%s: lanes x, y at %.2f, %.2f of %.3g an oscillator\n", name, x, y, bound);
    check(x < 1.0 && y < 1.0, "both lanes hold the bound itself");
}

// SYNC 2..5 on FV, eight lanes of different pitch and shape, word for word against eight float stages,
// both output lanes, through UNISON 3, OFF and 1 and a voice starting on lane 3: the phase words
// follow the float phases. Calibrated: the next lane's output differs.
template <template <class> class Stage>
void testSyncLanesOf(const char* name, int wave) {
    const float dt[8] = {1e-4f, 0.0015f, 0.004f, 0.0123f, 0.03f, 0.07f, 0.16f, 0.31f};
    const float shape[8] = {0.0f, 0.05f, 0.25f, 0.5f, 0.6180339f, 0.97f, 1.0f, 0.8f};
    Stage<sy::FV> lanes;
    Stage<float> one[8];
    int off = 0, next = 0;
    for (int c = 0; c < 384; ++c) {
        const int level = c < 128 ? 3 : c < 160 ? 0 : 1;
        if (c == 200) {
            lanes.forEachState([](auto& v) { sy::setWord(v, 3, 0); });
            one[3].forEachState([](auto& v) { sy::setWord(v, 0, 0); });
        }
        const auto* uni = sy::oscUnisonWords(2, wave, level);
        sy::FV x[4], y[4];
        lanes.process(x, sy::FV::load(dt), sy::FV::load(shape), uni, y);
        for (int k = 0; k < 8; ++k) {
            float ox[4], oy[4] = {};
            one[k].process(ox, dt[k], shape[k], uni, oy);
            for (int i = 0; i < 4; ++i) {
                off += x[i].lane(k) != ox[i] || (uni != nullptr && y[i].lane(k) != oy[i]);
                next += x[i].lane((k + 1) % 8) != ox[i];
            }
        }
    }
    std::printf("%s on eight lanes: %d of 12288 words off; against the next lane's %d\n", name, off, next);
    check(off == 0 && next > 8000, "lanes are the float stages word for word (calibrated: the next lane's differ)");
}
void testSyncLanes() {
    testSyncLanesOf<sy::Sync2T>("SYNC 2", 2);
    testSyncLanesOf<SquareT>("SYNC 3", 3);
    testSyncLanesOf<sy::Sync4T>("SYNC 4", 4);
    testSyncLanesOf<sy::Sync5T>("SYNC 5", 5);
}

// PURE 1 with its window and fade from its lane's increment f r1 in place of the pitch word f
// (known-bad: the firmware takes them from f, ticket 16).
template <class T>
T triangleFromLaneRaw(T t, T lane, T own, T, T shape) {
    return sy::pureTriangleRaw(t, lane, own, lane, shape);
}
template <class T>
T triangleFromLaneScale(T lane, T, T shape) {
    return sy::pureTriangleScale(lane, lane, shape);
}
using TriangleFromLane = sy::PhaseStageT<float, sy::pureTriangleCore<float>, triangleFromLaneRaw<float>,
                                         triangleFromLaneScale<float>>;

// The stages that keep a core beside their two-lane parts (SHAPE 0, 4, SHAPE SINE 5: the core
// associates its operations otherwise, so its words are not Raw x Scale's): the core against
// oneLane (Raw x Scale at ratio 1, weight 1), every phase of a 1/1024 grid on the golden's dt and
// s5, within the stage's bound. Calibrated: oneLane at twice the increment fails it.
template <float (*Core)(float, float, float, float), float (*Raw)(float, float, float, float, float),
          float (*Scale)(float, float, float)>
void tieTwins(const char* name, double bound) {
    double worst = 0.0, bad = 0.0;
    for (std::uint32_t dw : g::kDt)
        for (std::uint32_t sw : g::kS5)
            for (int k = 0; k < 1024; ++k) {
                const float t = float(k) / 1024.0f, dt = value(dw), s5 = value(sw);
                const double core = Core(t, dt, dt, s5);
                worst = std::fmax(worst, std::fabs(core - sy::oneLane<float, Raw, Scale>(t, dt, dt, s5)));
                bad = std::fmax(bad, std::fabs(core - sy::oneLane<float, Raw, Scale>(t, 2.0f * dt, 2.0f * dt, s5)));
            }
    std::printf("%s: the core against Raw x Scale worst %.3g (bound %.3g); at twice the increment %.3g\n", name, worst,
                bound, bad);
    check(worst < bound && bad >= bound, "the core and its two-lane parts agree (calibrated: twice the increment fails)");
}

}  // namespace

int main() {
    tieTwins<sy::shape0Core<float>, sy::shape0Raw<float>, sy::shape0Scale<float>>("SHAPE 0", 1e-5);
    tieTwins<sy::shape4Core<float>, sy::shape4Raw<float>, sy::shape4Scale<float>>("SHAPE 4", 2e-5);
    tieTwins<sy::sine5Core<float>, sy::sine5Raw<float>, sy::sine5Scale<float>>("SHAPE SINE 5", 2e-5);
    // SUB's sub phase runs at half the pitch
    testStage<sy::SubOsc0>(0, "SUB OSC 0", 3e-5, [](sy::SubOsc0& st, auto at, float dt, float, const float* r) {
        st.t = at(0, 0.5f * (dt * r[0])), st.ty = at(1, 0.5f * (dt * r[1]));
        st.t2x = at(2, 0.5f * (dt * r[2])), st.t2y = at(3, 0.5f * (dt * r[3]));
    });
    // the SHAPE stages, at the bounds their one-lane ports hold to the same models
    // (tests/synth_shapes_test.cpp)
    const auto phases = [](auto& st, auto at, float dt, float, const float* r) {
        st.t = at(0, dt * r[0]), st.ty = at(1, dt * r[1]), st.t2x = at(2, dt * r[2]), st.t2y = at(3, dt * r[3]);
    };
    testStage<sy::Shape0T<float>>(1, "SHAPE 0", 1e-5, phases);
    testStage<sy::Shape2T<float>>(2, "SHAPE 2", 1e-6, phases);
    testStage<sy::Shape3T<float>>(3, "SHAPE 3", 2e-5, phases);
    testStage<sy::Shape4T<float>>(4, "SHAPE 4", 2e-5, phases);
    // SHAPE SINE: 4 ends on the output high pass, its state the port's own from call to call
    const auto hpPhases = [&](auto& st, auto at, float dt, float s5, const float* r) { phases(st.stage, at, dt, s5, r); };
    testStage<sy::ShapeSine0T<float>>(5, "SHAPE SINE 0", 2e-6, phases);
    testStage<sy::ShapeSine1T<float>>(6, "SHAPE SINE 1", 2e-6, phases);
    // SHAPE SINE 2's gain rho (up to 1 + 15 s5^2, 8.35 at s5 0.7) multiplies the rounding of the
    // float phase's steps within a call: lane y's oscillators read 3.8e-6 there at level 1 (ticket
    // 17), past its grid's 2e-6, which lane x keeps
    testStage<sy::ShapeSine2T<float>>(7, "SHAPE SINE 2", 2e-6, phases, true, 4e-6);
    testStage<sy::ShapeSine3T<float>>(8, "SHAPE SINE 3", 2e-5, phases);
    testStage<sy::ShapeSine4T<float>>(9, "SHAPE SINE 4", 2e-5, hpPhases);
    testStage<sy::ShapeSine5T<float>>(10, "SHAPE SINE 5", 2e-5, phases);
    // SYNC, at the bounds of tests/synth_sync_test.cpp; 1 ends on the output high pass (2..5 below)
    testStage<sy::Sync1T<float>>(11, "SYNC 1", 3e-5, hpPhases);
    testStage<sy::Sync6T<float>>(12, "SYNC 6", 2e-5, phases);
    testStage<sy::Sync7T<float>>(13, "SYNC 7", 2e-5, phases);
    testStage<sy::Sync8T<float>>(14, "SYNC 8", 2e-5, phases);
    // MISC 2, at its core's bound in tests/synth_engine_test.cpp: one oscillator a lane, its phase
    // 2 the modulator, a sample's advance its lane's increment times miscFmRatio
    const auto misc2Phases = [](sy::Misc2T<float>& st, auto at, float dt, float s5, const float* r) {
        const float dx = dt * r[0], dy = dt * r[1];
        st.t = at(0, dx), st.ty = at(1, dy);
        st.t2 = at(2, dx * sy::miscFmRatio(dx, s5)), st.t2y = at(3, dy * sy::miscFmRatio(dy, s5));
    };
    testStage<sy::Misc2T<float>>(15, "MISC 2", 3e-5, misc2Phases, false);
    // PURE 0..5 (ticket 16): new at level 0 too, held there; the pulses' shape word is their
    // width, the golden's s5 cycles
    testStage<sy::Pure0T<float>>(16, "PURE 0", 2e-6, phases, true, 0.0, true);
    const double eTriangle = testStage<sy::Pure1T<float>>(17, "PURE 1", 2e-6, phases, true, 0.0, true);
    const double badTriangle = ratioAt<TriangleFromLane>(17, eTriangle, phases);
    std::printf("PURE 1 with its window and fade from f r1: %.2f of the bound\n", badTriangle);
    check(badTriangle >= 1.0, "calibrated: the triangle's window from f r1, not the pitch word, fails it");
    // the saw and pulse windows: a slope of 1 / dt where the float phase is coarsest (near the
    // wrap, ulp 6e-8), so 1e-5 at dt 0.01 (tests/synth_pure_oracle_test.cpp)
    testStage<sy::Pure2T<float>>(18, "PURE 2", 2e-5, phases, true, 0.0, true);
    testStage<sy::PurePulseT<float>>(19, "PURE 3", 2e-5, phases, true, 0.0, true);
    testStage<sy::PurePulseT<float>>(20, "PURE 4", 2e-5, phases, true, 0.0, true);
    testStage<sy::PurePulseT<float>>(21, "PURE 5", 2e-5, phases, true, 0.0, true);
    // the noise stages: one oscillator a lane, their generator words from boot and their states
    // the stage's own from call to call (no phases)
    const auto none = [](auto&, auto, float, float, const float*) {};
    testStage<sy::Pure6T<float>>(22, "PURE 6", 2e-6, none, false, 0.0, true);
    testStage<sy::Misc0T<float>>(23, "MISC 0", 2e-5, none, false, 0.0, true);
    testStage<sy::Misc1T<float>>(24, "MISC 1", 2e-5, none, false, 0.0, true);
    testStage<sy::Shape1T<float>>(25, "SHAPE 1", 1e-5, phases);
    // SYNC 2..5 run their two-lane form on the firmware's phase words (sync.h)
    const auto words = [](auto& st, auto at, float dt, float, const float* r) {
        st.x = at.word(0, dt * r[0]), st.y = at.word(1, dt * r[1]);
        st.x2 = at.word(2, dt * r[2]), st.y2 = at.word(3, dt * r[3]);
        st.t = sy::phaseOf<float>(st.x);
    };
    const auto hpWords = [&](auto& st, auto at, float dt, float s5, const float* r) { words(st.stage, at, dt, s5, r); };
    testWords<sy::Sync2T<float>>(26, "SYNC 2", 1e-5, words);
    testWords<sy::Sync3T<float>>(27, "SYNC 3", 1e-5, hpWords);
    testWords<sy::Sync4T<float>>(28, "SYNC 4", 1e-5, hpWords);
    testWords<sy::Sync5T<float>>(29, "SYNC 5", 1e-5, hpWords);
    testSyncLanes();
    std::printf("%s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
