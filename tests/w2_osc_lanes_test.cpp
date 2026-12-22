// The Wave 2 oscillator (source/synth/w2_osc.h), whose loops run on four samples at once, against the
// scalar port it came from (tests/w2_osc_scalar.h), word for word: every channel routine, on the words
// its waves have and on drawn ones, one to four voices of a pitch each, that start and stop and take
// their key on, their pitch and their controls at any pass. After every pass the samples of both lanes
// and every phase and state word the class shows are compared; half the runs flush denormals, as the
// audio thread does.
//
// The control block (source/synth/w2_control.h) as well, whose smoothed words share a register.
//
// Negative controls: each routine again with its first oscillator's phase 2^-10 of a cycle ahead, and
// with lane 0's weights moved: its samples must differ. The control block a pass behind.
//
// Usage: w2_osc_lanes_test [fm_words.bin]   (every distinct FM wave too, where the file is)

#include "synth/w2_bank1.h"
#include "synth/w2_control.h"
#include "synth/w2_osc.h"
#include "w2_osc_scalar.h"

#include "simd.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <random>
#include <type_traits>
#include <vector>

namespace w2 = nordvst::synth::w2;
namespace ref = nordvst::synth::w2ref;

namespace {

using R = w2::Oscillator::Routine;

constexpr int kRoutines = int(R::FmChain) + 1, kVoices = 4;

enum class Spoil { None, Phase, Weights };

struct Rng {
    std::mt19937 g;
    double unit() { return double(g()) / 4294967296.0; }
    double in(double a, double b) { return a + (b - a) * unit(); }
    bool chance(double p) { return unit() < p; }
    std::uint32_t word() { return std::uint32_t(g()); }
};

// A table of drawn samples: the routines read it as any other.
struct Tables {
    w2::WaveTable table;
    std::array<std::int32_t, 4096> interpolation{};
    explicit Tables(Rng& r) {
        table.samples.resize(4096);
        for (auto& s : table.samples) s = std::uint16_t(r.word());
        for (auto& c : interpolation) c = std::int32_t(r.word()) >> 3;
        for (int key = 0; key < 128; ++key) table.directory[std::size_t(4 * key)] = std::uint32_t(16 * key), table.directory[std::size_t(4 * key + 1)] = 2048u >> (key / 16);
    }
};

// The words of a wave of this routine: a bank 0 wave's where there is one (`own`), or drawn.
w2::OscWords words(Rng& r, R routine, bool own) {
    w2::OscWords w;
    if (own)
        for (int wave = 0; wave < w2::kBank0Waves; ++wave) {
            w2::OscWords have;
            if (w2::bank0Wave(wave, have) && have.routine == routine) return have;
        }
    w.routine = routine;
    if (own) {
        w.record = w2::dualRecord(int(r.word() % 4));
    } else {
        for (int o = 0; o < 8; ++o)
            for (int l = 0; l < 2; ++l) {
                w.record.ratio[o][l] = float(r.in(0.5, 1.5));
                // weights of 0, of either sign, as well: the mixes leave those samples out
                const auto weight = [&] { return r.chance(0.4) ? (r.chance(0.5) ? 0.0f : -0.0f) : float(r.in(-1.0, 1.0)); };
                w.record.direct[o][l] = weight(), w.record.cross[o][l] = weight();
            }
        w.record.out[0] = float(r.in(-0.5, 0.5)), w.record.out[1] = float(r.in(-0.5, 0.5));
        w.width = r.word();
        for (float& m : w.multiple) m = float(r.in(0.1, 3.0));
    }
    for (int j = 0; j < 4; ++j) w.keyReset[j][r.word() % 2] = r.chance(0.5), w.keyOffset[j] = r.word();
    for (int i = 0; i < 4; ++i) w.fm[i] = float(r.in(0.25, 16.0));
    for (int i = 4; i < 12; ++i) w.fm[i] = float(r.in(-1.0, 1.0));
    for (std::size_t i = 0; i < w.fmRows.size(); ++i) w.fmRows[i] = float(r.in(0.0, i < 129 ? 2.0 : 8.0));
    return w;
}

// The same words on either class.
template <class Osc>
void apply(Osc& osc, const w2::OscWords& w) {
    osc.setRoutine(typename Osc::Routine(int(w.routine)));
    if constexpr (std::is_same_v<Osc, w2::Oscillator>) osc.set(w.record);
    else osc.set(std::bit_cast<ref::OscRecord>(w.record));
    osc.setWidth(w.width);
    for (int i = 0; i < 3; ++i) osc.setMultiple(i, w.multiple[i]);
    for (int j = 0; j < 4; ++j) {
        for (int l = 0; l < 2; ++l) osc.setKeyReset(j, l, w.keyReset[j][l]);
        osc.setKeyOffset(j, w.keyOffset[j]);
    }
    osc.setFmWords(w.fm);
    osc.setFmRows(w.fmRows);
}

template <class Osc>
void state(const Osc& o, std::vector<std::uint32_t>& out) {
    out.clear();
    const auto f = [&](float x) { out.push_back(std::bit_cast<std::uint32_t>(x)); };
    for (const auto& lane : o.samples())
        for (float x : lane) f(x);
    for (int l = 0; l < 2; ++l) {
        for (int i = 0; i < 4; ++i) out.push_back(o.phase(i, l));
        for (int i = 0; i < 2; ++i) out.push_back(o.increment(i, l));
        for (int i = 0; i < 8; ++i) out.push_back(o.stackPhase(i, l)), out.push_back(o.fmPhase(i, l));
        for (int s = 0; s < 3; ++s) f(o.sectionState(s, 0, l)), f(o.sectionState(s, 1, l));
        out.push_back(o.noise(l));
    }
}

// The passes compared and the words that differ over `runs` runs of one routine.
struct Count {
    long passes = 0, off = 0, samplesOff = 0;
    double loudest = 0;   // the largest sample, so that a silent run shows
};

void run(Count& n, Rng& r, const w2::OscWords& w, int passes, Spoil spoil, const Tables& tables) {
    struct Voice {
        w2::Oscillator osc;
        ref::Oscillator scalar;
        bool on = false;
        float pitch = 0;
    } voices[kVoices];
    const int count = 1 + int(r.word() % kVoices);
    std::vector<std::uint32_t> got, want;
    w2::OscWords spoilt = w;
    if (spoil == Spoil::Weights) {
        for (int o = 0; o < 8; ++o)
            spoilt.record.direct[o][0] = -w.record.direct[o][0] + 0.5f, spoilt.record.cross[o][0] = w.record.cross[o][0] + 0.25f;
    }
    if (spoil == Spoil::Phase) spoilt.keyOffset[0] += 1u << 22;   // oscillator 1's and the FM's operator A
    const auto start = [&](Voice& v) {
        v.osc = {}, v.scalar = {};
        apply(v.osc, spoilt), apply(v.scalar, w);
        v.osc.setWaveTable(tables.table, tables.interpolation);
        v.scalar.setWaveTable(tables.table, tables.interpolation);
        for (int l = 0; l < 2; ++l) {
            const std::uint32_t seed = r.word();
            v.osc.setNoise(l, seed), v.scalar.setNoise(l, seed);
        }
        if (r.chance(0.9)) v.osc.noteOn(), v.scalar.noteOn();   // before its first key on, the wave's words read 0
        v.on = true;
        if (spoil == Spoil::Phase) v.osc.setStackPhase(0, 0, v.osc.stackPhase(0, 0) + (1u << 22));
    };
    for (int pass = 0; pass < passes; ++pass)
        for (int k = 0; k < count; ++k) {
            Voice& v = voices[k];
            if (!v.on ? r.chance(0.2) : r.chance(0.005)) start(v);
            else if (v.on && r.chance(0.005)) v.on = false;
            if (!v.on) continue;
            if (r.chance(0.02)) v.osc.noteOn(), v.scalar.noteOn();
            // up to past the anti-alias knees (0.23 .. 0.92) and the FIX's range; 0 and below as well
            if (v.pitch == 0 || r.chance(0.1))
                v.pitch = r.chance(0.02) ? 0.0f : float(std::exp2(r.in(-12.0, 0.4))) * (r.chance(0.02) ? -1.0f : 1.0f);
            for (int l = 0; l < 2; ++l) {
                const float a = r.chance(0.1) ? float(r.word() % 2) : float(r.unit()), b = float(r.unit()), c = float(r.in(-1.0, 1.0));
                v.osc.setControl(l, a, b, c), v.scalar.setControl(l, a, b, c);
                const std::int32_t sum = std::int32_t(r.word());
                v.osc.setPitchSum(l, sum), v.scalar.setPitchSum(l, sum);
            }
            v.osc.step(v.pitch), v.scalar.step(v.pitch);
            state(v.osc, got), state(v.scalar, want);
            for (std::size_t i = 0; i < got.size(); ++i) {
                n.off += got[i] != want[i];
                n.samplesOff += i < 8 && got[i] != want[i];
            }
            for (const auto& lane : v.scalar.samples())
                for (float x : lane)
                    if (std::isfinite(x)) n.loudest = std::max(n.loudest, double(std::fabs(x)));
            ++n.passes;
        }
}

const char* kNames[] = {"Saw", "Sine", "Triangle", "Pulse", "Silent", "Parabolic", "SawPair", "ShapedPulse", "SqueezedSine",
                        "WindowedSine", "WindowedTriangle", "SyncSaw", "SyncPulse", "SyncPulseSaw", "SyncPulsePairSaw",
                        "SyncPulseFade", "PoleSine", "PoleSineDouble", "WarpedSine", "HalfWarpedSine", "BumpedWarpedSine",
                        "FoldedSine", "ClippedSine", "ParabolaSum", "GatedSine", "WhiteNoise", "PinkNoise", "SawTrio",
                        "SawEnsemble", "SquareEnsemble", "WaveTable", "TableEnsemble", "SmoothNoise", "Fm", "FmChain"};
static_assert(std::size(kNames) == std::size_t(kRoutines));

// The control block (source/synth/w2_control.h), whose four smoothed words share a register, against
// one word at a time. `late`: the reference one pass behind, which must differ.
long controlOff(Rng& r, bool late) {
    using ref::adr_detail::round32;
    using ref::adr_detail::storeF32;
    w2::Control control;
    float target[4] = {-0.5f, -0.5f, 0, 0}, y[4] = {};   // shape, resonance, LFO, envelope
    long off = 0;
    for (int pass = 0; pass < 20000; ++pass) {
        if (r.chance(0.01)) {
            for (int i = 0; i < 4; ++i) target[i] = r.chance(0.2) ? 0.0f : float(r.in(i < 2 ? -0.5 : -1.0, i < 2 ? 0.5 : 1.0));
            const auto word = [&](int i) { return std::bit_cast<std::uint32_t>(target[i]); };
            control.setBase(word(0)), control.set(word(1)), control.setDepths(word(2), word(3));
            if (late) control.step();
        }
        const float lfo = float(r.in(-1.0, 1.0)), env = float(r.unit());
        for (int i = 0; i < 4; ++i)
            y[i] = storeF32(round32(round32(double(y[i]) * double(std::bit_cast<float>(0x3F7EB852u)))
                                    + round32(double(target[i]) * double(std::bit_cast<float>(0x3BA3D70Au)))));
        const double f8 = round32(round32(double(y[2]) * double(lfo)) + round32(double(y[3]) * double(env)));
        const auto stage = [](double x) { return round32(std::clamp(x, -0.5, 0.5) + 0.5); };
        const double at = std::nearbyint(stage(y[1]) * 0x1p31);
        const std::uint32_t position = at < 0x1p31 ? std::uint32_t(at) : 0xFFFFFFFFu;
        off += control.step(lfo, env) != position;
        const auto differ = [&](float a, float b) { off += std::bit_cast<std::uint32_t>(a) != std::bit_cast<std::uint32_t>(b); };
        differ(control.control(), storeF32(stage(round32(double(y[0]) + f8))));
        differ(control.shape(), storeF32(stage(y[0])));
        differ(control.second(), storeF32(std::clamp(f8, -1.0, 1.0)));
    }
    return off;
}

}  // namespace

int main(int argc, char** argv) {
    int bad = 0;
    Rng r{std::mt19937(20261222)};
    const Tables tables(r);
    const unsigned csr = _mm_getcsr();
    for (int routine = 0; routine < kRoutines; ++routine) {
        Count n[3];
        for (int i = 0; i < 40; ++i) {
            _mm_setcsr(i % 2 ? csr | 0x8040u : csr);   // FTZ and DAZ
            run(n[0], r, words(r, R(routine), i % 4 < 2), 500, Spoil::None, tables);
        }
        for (int i = 0; i < 4; ++i)
            for (const Spoil s : {Spoil::Phase, Spoil::Weights})
                run(n[int(s)], r, words(r, R(routine), i % 2 == 0), 200, s, tables);
        _mm_setcsr(csr);
        // the noises have no phase, the silence no sample
        const bool silent = R(routine) == R::Silent;
        const bool noise = R(routine) == R::WhiteNoise || R(routine) == R::PinkNoise || R(routine) == R::SmoothNoise;
        const bool ok = n[0].off == 0 && n[0].passes > 1000 && (silent || n[0].loudest > 0.01)
                        && (n[1].samplesOff > 0 || noise || silent) && (n[2].samplesOff > 0 || silent);
        std::printf("  %-4s %-17s %6ld passes, %ld words off; a phase moved %ld samples, the weights %ld\n", ok ? "ok" : "FAIL",
                    kNames[routine], n[0].passes, n[0].off, n[1].samplesOff, n[2].samplesOff);
        bad += !ok;
    }
    {
        const long off = controlOff(r, false), late = controlOff(r, true);
        std::printf("  %-4s the control block: %ld words off; a pass behind %ld\n", off == 0 && late > 0 ? "ok" : "FAIL", off, late);
        bad += off != 0 || late == 0;
    }
    // every FM wave of bank 1, its own words
    if (argc < 2 || !std::filesystem::exists(argv[1])) {
        std::printf("  FM bank: SKIP, no fm_words.bin\n");
    } else {
        const w2::FmBank bank = w2::loadFmBank(argv[1]);
        Count n;
        for (const w2::OscWords& w : bank.waves) run(n, r, w, 200, Spoil::None, tables);
        const bool ok = bank.available() && n.off == 0 && n.passes > 10000 && n.loudest > 0.01;
        std::printf("  %-4s the %zu FM waves of bank 1: %ld passes, %ld words off\n", ok ? "ok" : "FAIL", bank.waves.size(), n.passes, n.off);
        bad += !ok;
    }
    return bad == 0 ? 0 : 1;
}
