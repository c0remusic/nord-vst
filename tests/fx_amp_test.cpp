// AMP SIM/EQ: the routines against nd-matrix-1's golden vectors, the cabinet
// and the unit against nd-matrix-1's own stages, and the unit's properties.
//
// The golden vectors (golden/amp_golden.h) come from nd-matrix-1's SHARC
// oracle or from models matching it word for word; each routine is held to
// the tolerance nd-matrix-1 asserts on its own port. The cabinet and the unit
// are held to nd-matrix-1's ports themselves (golden/amp_rust.h,
// tools/ndm1_amp_dump.rs), the cabinet bit for bit. The tube overdrive, which
// nd-matrix-1 has not, is held to the firmware in its oracle, bit for bit
// (golden/amp_tube_oracle.h, tools/ndm1_amp_tube_oracle.py).
//
// Every golden check is calibrated: run once as it is, which must pass, and
// once with one word, tap or sample perturbed, which must fail. A check whose
// failing path has not been seen proves nothing.

#include "fx/amp.h"
#include "fx/amp_drive.h"
#include "fx/cabinet.h"
#include "fx/lp24.h"
#include "fx/tone_stack.h"
#include "fx/tube_drive.h"
#include "golden/amp_golden.h"
#include "golden/amp_rust.h"
#include "golden/amp_tube_oracle.h"
#include "golden/compare.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <vector>

namespace {

namespace fx = nordvst::fx;
namespace sharc = nordvst::fx::sharc;
namespace g = golden::amp;

using Words = std::vector<std::uint32_t>;

float val(std::uint32_t w) { return golden::value(w); }
std::uint32_t bits(float x) { return std::bit_cast<std::uint32_t>(x); }

// A perturbed copy of a word: well beyond any check's tolerance.
std::uint32_t nudge(std::uint32_t w) { return w + 0x10000u; }

// The relative distance golden::close measures (0 for identical words).
double relative(std::uint32_t got, std::uint32_t want) {
    if (got == want) return 0.0;
    const float a = val(got), b = val(want);
    return std::fabs(a - b) / std::fmax(std::fmax(std::fabs(a), std::fabs(b)), 1.0e-3f);
}

double worstRelative(const std::uint32_t* got, const std::uint32_t* want, int n) {
    double worst = 0.0;
    for (int i = 0; i < n; ++i) worst = std::max(worst, relative(got[i], want[i]));
    return worst;
}

// Worst absolute difference relative to the peak of `want` (fw_amp_stage.rs worst_error).
double worstOfPeak(const Words& got, const std::uint32_t* want, int n) {
    double peak = 0.0, worst = 0.0;
    for (int i = 0; i < n; ++i) {
        peak = std::max(peak, double(std::fabs(val(want[i]))));
        worst = std::max(worst, double(std::fabs(val(got[std::size_t(i)]) - val(want[i]))));
    }
    return worst / peak;
}

struct Context {
    std::uint32_t words[sharc::kContextWords] = {};
    std::uint32_t* c() { return &words[sharc::kOrigin]; }
};

// ---- the routines against the golden vectors

// Drive on synthetic tables, three calls: outputs and final context at 3e-5
// (fw_amp_drive.rs GOLDEN_TOLERANCE).
double driveSynthetic(bool perturb) {
    Context x;
    std::copy(std::begin(g::kLfoCtxIn), std::end(g::kLfoCtxIn), x.words);
    if (perturb) x.c()[7] = nudge(x.c()[7]);   // section 1 b0
    const fx::amp_drive::Tables t = {g::kLfoTableA, std::size(g::kLfoTableA), g::kLfoTableB, std::size(g::kLfoTableB),
                                     g::kLfoTableC, std::size(g::kLfoTableC), (std::size(g::kLfoTableC) - 1) / 2};
    double worst = 0.0;
    for (int call = 0; call < 3; ++call) {
        float frames[8];
        for (int i = 0; i < 8; ++i) frames[i] = val(g::kLfoFramesIn[8 * call + i]);
        fx::ampDrive(x.c(), t, frames, 4);
        for (int i = 0; i < 8; ++i) worst = std::max(worst, relative(bits(frames[i]), g::kLfoFramesOut[8 * call + i]));
    }
    return std::max(worst, worstRelative(x.words, g::kLfoCtxOut, int(std::size(g::kLfoCtxOut))));
}

// Drive with the real context and tables: of the output peak, at 1e-3
// (fw_amp_stage.rs, measured there Twin 1.4e-6, JC 1.7e-4).
double driveReal(int kind, int drive, const std::uint32_t* in, const std::uint32_t* out, bool perturb) {
    Context x;
    fx::amp_drive::build(x.c(), kind, drive);
    if (perturb) x.c()[7] = nudge(x.c()[7]);
    Words got;
    for (int call = 0; call < 24; ++call) {
        float frames[8];
        for (int i = 0; i < 8; ++i) frames[i] = val(in[8 * call + i]);
        fx::ampDrive(x.c(), fx::amp_drive::kFirmware, frames, 4);
        for (float v : frames) got.push_back(bits(v));
    }
    return worstOfPeak(got, out, 192);
}

// Drive then cabinet on the LCG of fx_amp_cabinet.py: of the peak, at 2e-3
// (fw_amp_stage.rs drive_plus_cabinet...). The perturbed run doubles the
// largest Twin tap.
double chain(bool perturb) {
    static std::uint32_t taps[fx::Cabinet::kTaps];
    std::copy(std::begin(fx::amp_tables::kTapsTwin), std::end(fx::amp_tables::kTapsTwin), taps);
    if (perturb) taps[10] += 0x00800000u;
    Context x;
    fx::amp_drive::build(x.c(), g::kChainKind, g::kChainDrive);
    fx::Cabinet cab;
    cab.reset(taps);
    float silent[8] = {};
    cab.process(silent, 4);   // as FwAmpStage::new
    std::uint32_t state = 12345;
    constexpr int n = int(std::size(g::kChainOut));
    Words got;
    for (int call = 0; call < n / 8; ++call) {
        float frames[8];
        for (float& v : frames) {
            state = state * 1664525u + 1013904223u;
            v = float(double(state >> 8) / double(1u << 24) - 0.5) * 0.2f;
        }
        fx::ampDrive(x.c(), fx::amp_drive::kFirmware, frames, 4);
        cab.process(frames, 4);
        for (float v : frames) got.push_back(bits(v));
    }
    return worstOfPeak(got, g::kChainOut, n);
}

// EQ, three calls: outputs and final context at 5e-6 (fw_tone_stack.rs GOLDEN_TOLERANCE).
double toneStack(bool perturb) {
    Context x;
    std::copy(std::begin(g::kRes2CtxIn), std::end(g::kRes2CtxIn), x.words);
    if (perturb) x.c()[-0x1F] = nudge(x.c()[-0x1F]);   // B target
    double worst = 0.0;
    for (int call = 0; call < 3; ++call) {
        float frames[4];
        for (int i = 0; i < 4; ++i) frames[i] = val(g::kRes2FramesIn[4 * call + i]);
        fx::toneStack(x.c(), frames);
        for (int i = 0; i < 4; ++i) worst = std::max(worst, relative(bits(frames[i]), g::kRes2FramesOut[4 * call + i]));
    }
    return std::max(worst, worstRelative(x.words, g::kRes2CtxOut, int(std::size(g::kRes2CtxOut))));
}

// LP24 / HP24 on the eight oracle cases: absolute, at 2e-5 (tests_fw_lp24_golden.rs).
double lp24(bool perturb) {
    double worst = 0.0;
    for (const auto& k : g::kLp24Cases) {
        fx::Lp24 f;
        f.high = k.high;
        for (int i = 0; i < 2; ++i) {
            f.cut[i] = val(k.words[0][i]);
            f.res[i] = val(k.words[1][i]);
            f.gain[i] = val(k.words[2][i]);
        }
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 6; ++i) f.st[ch][i] = val(k.st[ch][i]);
        if (perturb) f.st[0][0] = val(nudge(k.st[0][0]));
        float frames[8];
        for (int i = 0; i < 8; ++i) frames[i] = val(k.in[i]);
        f.block(frames);
        for (int i = 0; i < 8; ++i) worst = std::max(worst, double(std::fabs(frames[i] - val(k.out[i]))));
    }
    return worst;
}

// ---- the cabinet and the unit against nd-matrix-1's ports

void noise(std::uint32_t& state, float* frame) {
    for (int ch = 0; ch < 2; ++ch) {
        state = state * 1664525u + 1013904223u;
        frame[ch] = float(state >> 8) / 16777216.0f - 0.5f;
    }
}

// The cabinet, frame by frame: words that differ from FwCabinet's, of all.
// The perturbed run moves one Twin tap by one ulp.
int cabinetWords(bool perturb, int& total) {
    namespace r = golden::amp_rust;
    int off = 0;
    total = 0;
    for (const auto& k : r::kCabinets) {
        static std::uint32_t taps[fx::Cabinet::kTaps];
        const std::uint32_t* src = k.kind <= 2 ? fx::amp_tables::kTapsTwin
                                 : k.kind <= 4 ? fx::amp_tables::kTapsJc
                                               : fx::amp_tables::kTapsSmall;
        std::copy(src, src + fx::Cabinet::kTaps, taps);
        if (perturb && k.kind == 1) taps[200] += 1;
        fx::Cabinet cab;
        cab.reset(taps);
        std::uint32_t state = r::kCabinetSeed;
        for (int i = 0; i < r::kFrames; ++i) {
            float frame[2];
            noise(state, frame);
            cab.process(frame, 1);
            for (int ch = 0; ch < 2; ++ch) off += bits(frame[ch]) != k.out[2 * i + ch];
            total += 2;
        }
    }
    return off;
}

// The unit, four frames per call, the second setting from kChange on, against
// the chain of nd-matrix-1's stages with their buffering taken off. Returns the
// worst relative distance; `identical` counts the words equal bit for bit.
// The perturbed run moves one input sample by 0.8 %. Their chain has no tube
// overdrive: the settings without an amp model have DRIVE 0, where it passes its input.
double unitCase(const golden::amp_rust::Unit& u, bool perturb, int& identical) {
    namespace r = golden::amp_rust;
    fx::Amp amp;
    amp.prepare(48000.0);
    std::vector<float> frames(2 * std::size_t(r::kFrames));
    std::uint32_t state = r::kUnitSeed;
    for (int i = 0; i < r::kFrames; ++i) noise(state, frames.data() + 2 * i);
    if (perturb) frames[200] = val(nudge(bits(frames[200])));
    for (int i = 0; i < r::kFrames; i += fx::Amp::kBlockFrames) {
        const int s = i < r::kChange ? 0 : 1;
        amp.set(true, u.model, u.variation, u.drive[s], u.bass[s], u.mid[s], u.treble[s], u.freq[s]);
        amp.processBlock(frames.data() + 2 * i);
    }
    double worst = 0.0;
    identical = 0;
    for (int i = 0; i < 2 * r::kFrames; ++i) {
        identical += bits(frames[std::size_t(i)]) == u.out[i];
        worst = std::max(worst, relative(bits(frames[std::size_t(i)]), u.out[i]));
    }
    return worst;
}

// ---- the checks, each with its failing path observed

int failures = 0;

void calibrated(const char* what, double tolerance, double (*check)(bool)) {
    const double good = check(false), bad = check(true);
    const bool ok = good <= tolerance && bad > tolerance;
    std::printf("%-34s worst %.2e (tolerance %.0e); perturbed %.2e: %s\n", what, good, tolerance, bad,
                ok ? "ok" : (good > tolerance ? "FAILS" : "CHECK BLIND"));
    failures += !ok;
}

double twin(bool p) { return driveReal(g::kTwinKind, g::kTwinDrive, g::kTwinIn, g::kTwinOut, p); }
double jc(bool p) { return driveReal(g::kJcKind, g::kJcDrive, g::kJcIn, g::kJcOut, p); }

void checkCabinet() {
    int total = 0;
    const int good = cabinetWords(false, total), bad = cabinetWords(true, total);
    const bool ok = good == 0 && bad > 0;
    std::printf("%-34s %d of %d words differ from FwCabinet; one tap one ulp off: %d differ: %s\n",
                "cabinet, bit for bit", good, total, bad, ok ? "ok" : "FAILS");
    failures += !ok;
}

void checkUnits() {
    namespace r = golden::amp_rust;
    static const char* names[] = {"none", "SMALL", "JC", "TWIN", "LP", "HP"};
    for (const auto& u : r::kUnits) {
        int same = 0, sameBad = 0;
        const double good = unitCase(u, false, same), bad = unitCase(u, true, sameBad);
        const bool ok = good <= golden::kTolerance && bad > golden::kTolerance;
        std::printf("unit %-5s %-3s: %4d of %d words identical, worst %.2e (tolerance %.0e); "
                    "one sample perturbed: %.2e: %s\n",
                    names[u.model], u.variation ? "II" : "", same, 2 * r::kFrames, good, double(golden::kTolerance),
                    bad, ok ? "ok" : "FAILS");
        failures += !ok;
    }
}

// ---- the tube overdrive against the firmware

// Words of the oracle's output that differ, of all. `wrong` is a plausible
// wrong reading the check must reject: 1 the knob as the integer drive * 127 / 128, 2 the drive not
// smoothed (a fresh stage at the change).
int tubeWords(int wrong, int& total) {
    namespace t = golden::amp_tube;
    int off = 0;
    total = 0;
    for (const auto& k : t::kCases) {
        const auto knob = [&](int drive) { return wrong == 1 ? drive * 127 / 128 : drive; };
        fx::TubeDrive tube;
        tube.reset(knob(k.before));
        std::uint32_t state = t::kSeed;
        for (int call = 0; call < t::kCalls; ++call) {
            if (call == t::kChange) wrong == 2 ? tube.reset(k.after) : tube.set(knob(k.after));
            float frames[8];
            for (int i = 0; i < 8; i += 2) noise(state, frames + i);
            for (float& v : frames) v *= k.level;
            tube.process(frames, 4);
            for (int i = 0; i < 8; ++i) off += bits(frames[i]) != k.out[8 * call + i];
            total += 8;
        }
    }
    return off;
}

void checkTube() {
    int total = 0;
    const int good = tubeWords(0, total), scale = tubeWords(1, total), smooth = tubeWords(2, total);
    const bool ok = good == 0 && scale > 0 && smooth > 0;
    std::printf("tube overdrive, bit for bit        %d of %d words differ from the oracle; drive / 128: %d, "
                "no glide: %d: %s\n", good, total, scale, smooth, ok ? "ok" : "FAILS");
    failures += !ok;
}

// ---- the unit's properties

std::vector<float> signal(int n) {
    std::vector<float> x(2 * std::size_t(n));
    std::uint32_t state = 7;
    for (int i = 0; i < n; ++i) noise(state, x.data() + 2 * i);
    return x;
}

std::vector<float> run(fx::Amp& amp, std::vector<float> x) {
    for (std::size_t i = 0; i + 2 * fx::Amp::kBlockFrames <= x.size(); i += 2 * fx::Amp::kBlockFrames)
        amp.processBlock(x.data() + i);
    return x;
}

// RMS of the difference, relative to the RMS of `a`.
double distance(const std::vector<float>& a, const std::vector<float>& b) {
    double d = 0.0, e = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        d += double(a[i] - b[i]) * double(a[i] - b[i]);
        e += double(a[i]) * double(a[i]);
    }
    return std::sqrt(d / e);
}

void checkProperties() {
    const auto dry = signal(2048);

    fx::Amp off;
    off.prepare(48000.0);
    off.set(false, fx::Amp::kTwin, true, 127, 60, -60, 60, 127);
    const bool through = run(off, dry) == dry;
    std::printf("off: %s\n", through ? "passes the signal through bit for bit" : "CHANGES the signal");
    failures += !through;

    std::vector<float> lpOut, hpOut;
    for (int model = fx::Amp::kSmall; model < fx::Amp::kModels; ++model) {
        fx::Amp amp;
        amp.prepare(48000.0);
        amp.set(true, model, false, 64, 0, 0, 0, 64);
        const auto wet = run(amp, dry);
        const double d = distance(dry, wet);
        std::printf("model %d, EQ flat: %.3f of the signal changed: %s\n", model, d, d > 0.05 ? "ok" : "FAILS");
        failures += !(d > 0.05);
        if (model == fx::Amp::kLp) lpOut = wet;
        if (model == fx::Amp::kHp) hpOut = wet;
    }
    const double lh = distance(lpOut, hpOut);
    std::printf("LP against HP: %.3f apart: %s\n", lh, lh > 0.5 ? "ok" : "FAILS");
    failures += !(lh > 0.5);

    fx::Amp flat;
    flat.prepare(48000.0);
    flat.set(true, fx::Amp::kNone, false, 0, 0, 0, 0, 64);
    const auto eq = run(flat, dry);
    double worst = 0.0;
    for (std::size_t i = 0; i < dry.size(); ++i) worst = std::max(worst, double(std::fabs(eq[i] - dry[i])));
    std::printf("EQ and DRIVE at zero, no model: worst %.2e from the input (peak 0.5): %s\n", worst,
                worst < 1.0e-6 ? "ok" : "FAILS");
    failures += !(worst < 1.0e-6);

    // DRIVE is heard on every type, and at 127 too, where a unit switched on
    // there must play as one turned up to it from 126
    const auto driven = [&](int model, int from, int drive) {
        fx::Amp amp;
        amp.prepare(48000.0);
        amp.set(true, model, false, from, 0, 0, 0, 64);
        run(amp, signal(32768));
        amp.set(true, model, false, drive, 0, 0, 0, 64);
        run(amp, signal(32768));
        return run(amp, dry);
    };
    for (int model = fx::Amp::kNone; model < fx::Amp::kModels; ++model) {
        const double d = distance(driven(model, 0, 0), driven(model, 100, 100));
        const double top = distance(driven(model, 126, 127), driven(model, 127, 127));
        const bool ok = d > 0.05 && top < 1.0e-3;
        std::printf("model %d: DRIVE 100 changes %.3f of the signal; 127 from the start %.1e from 127 turned up: %s\n",
                    model, d, top, ok ? "ok" : "FAILS");
        failures += !ok;
    }
}

} // namespace

int main() {
    golden::flushDenormals();
    calibrated("drive, synthetic tables", 3.0e-5, driveSynthetic);
    calibrated("drive, Twin (of the peak)", 1.0e-3, twin);
    calibrated("drive, JC (of the peak)", 1.0e-3, jc);
    calibrated("drive + cabinet (of the peak)", 2.0e-3, chain);
    calibrated("EQ 0x1243F4", 5.0e-6, toneStack);
    calibrated("LP24 / HP24 (absolute)", 2.0e-5, lp24);
    checkCabinet();
    checkUnits();
    checkTube();
    checkProperties();
    std::printf("%s\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
