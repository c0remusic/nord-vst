// The Mod 2 routines in direct C++ against the golden vectors of nd-matrix-1,
// plus their cost.
//
// The vectors come from models that match each firmware routine word for word
// on nd-matrix-1's SHARC oracle; its own Rust ports are held to them at 5e-6,
// 1e-4 for the delay routines, and so are these (golden/compare.h). The ring
// words a routine changed are compared too, offsets exactly.

#include "fx/apan.h"
#include "fx/chorus.h"
#include "fx/ens.h"
#include "fx/flang.h"
#include "fx/spin.h"
#include "fx/vibe.h"
#include "fx/mod2_tables.h"
#include "fx/phas0.h"
#include "fx/phas1.h"
#include "fx/pump.h"
#include "fx/awah.h"
#include "fx/wah.h"
#include "fx/rm.h"
#include "fx/trem.h"
#include "golden/apan_golden.h"
#include "golden/ch4_golden.h"
#include "golden/ch5_golden.h"
#include "golden/compare.h"
#include "golden/ens_golden.h"
#include "golden/flang_golden.h"
#include "golden/phas0_golden.h"
#include "golden/phas1_golden.h"
#include "golden/pump_golden.h"
#include "golden/awah_golden.h"
#include "golden/wah_golden.h"
#include "golden/rm_golden.h"
#include "golden/spin_golden.h"
#include "golden/trem_golden.h"
#include "golden/vibe_golden.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <span>
#include <vector>

namespace {

namespace sharc = nordvst::fx::sharc;

// Where the golden scenarios put the context and the ring.
constexpr std::uint32_t kContextBase = nordvst::fx::mod2_tables::kContextAddress - sharc::kOrigin;
constexpr std::uint32_t kRingBase = nordvst::fx::mod2_tables::kRingAddress;
constexpr std::size_t kRingWords = 0x410;
// SPIN's second ring (fw_mod2_run.rs RING2_BASE, RING2_N): one memory from
// kRingBase on holds both, as in the plugin.
constexpr std::uint32_t kRing2 = nordvst::fx::mod2_tables::kRing2Address - kRingBase;
constexpr std::size_t kRing2Words = 0x300;

// nd-matrix-1's deterministic ring word (tools/fx_golden_mod2.py::ring_word).
std::uint32_t ringWord(std::uint32_t k) {
    const std::uint32_t h = k * 2654435761u + 12345u;
    return std::bit_cast<std::uint32_t>(float(h >> 9) / 4194304.0f - 1.0f);
}

// The word the golden scenarios start a ring word at: each ring deterministic
// from its own start, zero between them.
std::uint32_t startWord(std::uint32_t k) {
    return k < kRingWords ? ringWord(k) : (k >= kRing2 ? ringWord(k - kRing2) : 0u);
}

// One golden scenario's memory: its context and the deterministic rings.
struct Memory {
    std::uint32_t context[sharc::kContextWords];
    std::vector<std::uint32_t> ring = std::vector<std::uint32_t>(kRing2 + kRing2Words, 0);

    explicit Memory(const std::uint32_t* ctx, bool fillRing = true) {
        std::memcpy(context, ctx, sizeof context);
        for (std::uint32_t k = 0; fillRing && k < ring.size(); ++k) ring[k] = startWord(k);
    }
    std::uint32_t* c() { return context + sharc::kOrigin; }
    // The word an address the ARM wrote into the context points at.
    const std::uint32_t* at(std::uint32_t address) const {
        if (address - kContextBase < std::uint32_t(sharc::kContextWords))
            return context + (address - kContextBase);
        return ring.data() + (address - kRingBase);
    }
};

// A routine called on 4 frames with its memory resolved.
using Routine = void (*)(Memory&, float*);

// A-PAN reads its own phase through the pass pointer: nothing to resolve.
void runApan(Memory& m, float* frames) { nordvst::fx::apan(m.c(), m.c()[-31] + m.c()[-32], frames, 4); }
void runWah(Memory& m, float* frames) { nordvst::fx::wah(m.c(), m.at(m.c()[-29]), frames, 4); }
void runAwah(Memory& m, float* frames) { nordvst::fx::awah(m.c(), frames, 4); }
void runPump(Memory& m, float* frames) { nordvst::fx::pump(m.c(), m.at(m.c()[-29]), frames, 4); }
void runRm(Memory& m, float* frames) { nordvst::fx::rm(m.c(), m.at(m.c()[-29]), frames, 4); }

void runPhas0(Memory& m, float* frames) {
    nordvst::fx::phas0(m.c(), {m.at(m.c()[-31]), m.at(m.c()[26])}, frames, 4);
}

void runPhas1(Memory& m, float* frames) {
    nordvst::fx::phas1(m.c(), m.at(m.c()[-29]), frames, 4);
}

void runFlang(Memory& m, float* frames) {
    nordvst::fx::flang(m.c(), m.at(m.c()[-17]), m.ring.data(), kRingBase, nordvst::fx::kFlangRingWords, frames, 4);
}

void runEns(Memory& m, float* frames) {
    nordvst::fx::ens(m.c(), m.at(m.c()[-5]), nordvst::fx::mod2_tables::kEnsTable, m.ring.data(), kRingBase, frames, 4);
}

void runSpin(Memory& m, float* frames) {
    nordvst::fx::spin(m.c(), m.at(m.c()[-8]), m.ring.data(), kRingBase, frames, 4);
}

void runVibe(Memory& m, float* frames) {
    nordvst::fx::vibe(m.c(), m.at(m.c()[-22]), m.ring.data(), kRingBase, nordvst::fx::kVibeRingWords, frames, 4);
}

void runChorusSoft(Memory& m, float* frames) {
    nordvst::fx::chorusSoft(m.c(), m.at(m.c()[-22]), m.ring.data(), kRingBase, frames, 4);
}

void runChorusVariation(Memory& m, float* frames) {
    nordvst::fx::chorusVariation(m.c(), m.at(m.c()[-22]), m.ring.data(), kRingBase, frames, 4);
}

int compare(const char* what, const std::uint32_t* got, const std::uint32_t* want, int n, float tolerance) {
    int bad = 0;
    for (int k = 0; k < n; ++k) {
        if (!golden::close(got[k], want[k], tolerance)) {
            if (bad < 8)
                std::printf("  %s[%d]: got %08x (%g), want %08x (%g)\n", what, k, got[k],
                            golden::value(got[k]), want[k], golden::value(want[k]));
            ++bad;
        }
    }
    return bad;
}

// One routine's golden vectors (golden/*_golden.h) and its tolerance.
struct Vectors {
    const std::uint32_t *ctx_in, *frames_in, *frames_out, *ctx_out;
    std::span<const std::uint32_t> ring_diff, ring2_diff;   // offset, word, ...
    float tolerance = golden::kTolerance;
    float contextTolerance = 0.0f;   // the final context's, when looser (nd-matrix-1's chorus: 2e-5)
};

// Three calls of two blocks, the state carried, then the final context and
// the ring words that changed.
int matchGolden(const char* name, Routine run, const Vectors& g) {
    Memory m(g.ctx_in);
    int bad = 0;
    for (int call = 0; call < 3; ++call) {
        float frames[8];
        std::uint32_t out[8];
        for (int k = 0; k < 8; ++k)
            frames[k] = std::bit_cast<float>(g.frames_in[8 * call + k]);
        run(m, frames);
        for (int k = 0; k < 8; ++k)
            out[k] = std::bit_cast<std::uint32_t>(frames[k]);
        char what[32];
        std::snprintf(what, sizeof what, "call %d", call);
        bad += compare(what, out, g.frames_out + 8 * call, 8, g.tolerance);
    }
    bad += compare("final context", m.context, g.ctx_out, sharc::kContextWords,
                   std::max(g.tolerance, g.contextTolerance));
    struct Region { std::span<const std::uint32_t> diff; std::uint32_t from, to; };
    const Region regions[2] = {{g.ring_diff, 0, kRing2}, {g.ring2_diff, kRing2, std::uint32_t(m.ring.size())}};
    for (int r = 0; r < 2; ++r) {
        const auto [diff, from, to] = regions[r];
        std::vector<std::uint32_t> got, want(diff.begin(), diff.end());
        for (std::uint32_t k = from; k < to; ++k)
            if (m.ring[k] != startWord(k)) got.insert(got.end(), {k - from, m.ring[k]});
        if (got.size() != want.size()) {
            std::printf("  ring %d: %zu words changed, want %zu\n", r + 1, got.size() / 2, want.size() / 2);
            ++bad;
            continue;
        }
        for (std::size_t i = 0; i < got.size(); i += 2) {
            if (got[i] != want[i]) {
                std::printf("  ring %d: word %zu changed at %x, want %x\n", r + 1, i / 2, got[i], want[i]);
                ++bad;
            }
            bad += compare("ring", &got[i + 1], &want[i + 1], 1, g.tolerance);
        }
    }
    std::printf("%s golden: %s (%d words off)\n", name, bad ? "FAIL" : "match", bad);
    return bad;
}

// TREM's routine reads one word besides its context, the counter its pass
// pointer addresses; the golden carries it per call (`extra`). No ring.
int matchTrem() {
    namespace g = golden::ap;
    std::uint32_t context[sharc::kContextWords];
    std::memcpy(context, g::ctx_in, sizeof context);
    int bad = 0;
    for (int call = 0; call < 3; ++call) {
        float frames[8];
        std::uint32_t out[8];
        for (int k = 0; k < 8; ++k) frames[k] = std::bit_cast<float>(g::frames_in[8 * call + k]);
        nordvst::fx::trem(context + sharc::kOrigin, g::extra[2 * call], frames, 4);
        for (int k = 0; k < 8; ++k) out[k] = std::bit_cast<std::uint32_t>(frames[k]);
        char what[32];
        std::snprintf(what, sizeof what, "call %d", call);
        bad += compare(what, out, g::frames_out + 8 * call, 8, golden::kTolerance);
    }
    bad += compare("final context", context, g::ctx_out, sharc::kContextWords, golden::kTolerance);
    std::printf("TREM golden: %s (%d words off)\n", bad ? "FAIL" : "match", bad);
    return bad;
}

// PUMP's retrigger, which the golden never takes (its c[-21] equals c[-20]):
// a changed trigger word restarts the phase at the bottom, 0x80000000, and is
// copied over the word it is compared with, so the next call runs free.
int checkPumpRetrigger() {
    std::uint32_t context[sharc::kContextWords];
    std::memcpy(context, golden::pump::ctx_in, sizeof context);
    std::uint32_t* c = context + sharc::kOrigin;
    c[-21] = c[-20] + 1;
    c[-22] = 0x7fffffffu;   // no ceiling in the way
    float frames[8] = {};
    nordvst::fx::pump(c, c - 31, frames, 4);
    int bad = 0;
    if (c[-31] != 0x80000000u || c[-30] != 0x80000000u) {
        std::printf("  PUMP retrigger: phase %08x, want 80000000\n", c[-31]);
        ++bad;
    }
    if (c[-20] != c[-21] || c[-19] != c[-21]) {
        std::printf("  PUMP retrigger: trigger word not copied\n");
        ++bad;
    }
    const std::uint32_t before = c[-31];
    nordvst::fx::pump(c, c - 31, frames, 4);
    if (c[-31] != before + c[-32]) {
        std::printf("  PUMP retrigger: the next call does not run free\n");
        ++bad;
    }
    std::printf("PUMP retrigger: %s\n", bad ? "FAIL" : "ok");
    return bad;
}

// The routine alone, called as the plugin calls it: 4 stereo frames per call,
// 20 s at the DSP's 43 402 frames/s, the input computed before the clock starts.
void cost(const char* name, const std::uint32_t* ctx, Routine run) {
    Memory m(ctx, false);   // an empty ring: noise words as PHAS 0's table run away
    // (VIBE's random golden coefficients diverge over 20 s all the same: its
    // sink prints -nan, which costs nothing on x86 and leaves the timing valid)
    const int seconds = 20, perCall = 4;
    const long frames = long(seconds) * 43402 / perCall * perCall;
    std::vector<float> audio(std::size_t(2 * frames));
    for (long i = 0; i < frames; ++i)
        audio[std::size_t(2 * i)] = audio[std::size_t(2 * i + 1)] = std::sin(float(i) * 0.0627f) * 0.5f;
    const auto t0 = std::chrono::steady_clock::now();
    for (long i = 0; i < frames; i += perCall)
        run(m, audio.data() + 2 * i);
    const double dt = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("%s cost: %.1f ns/frame, %.3f ms per audio second (%.3f %% of a core), last %g\n",
                name, dt * 1e9 / double(frames), dt / seconds * 1e3, dt / seconds * 100.0,
                double(audio.back()));
}

} // namespace

int main(int argc, char** argv) {
    golden::flushDenormals();
    namespace g = golden;
    int bad = matchGolden("PHAS 0", runPhas0, {g::phas0::ctx_in, g::phas0::frames_in, g::phas0::frames_out,
                                                g::phas0::ctx_out, g::phas0::ring_diff, g::phas0::ring2_diff});
    bad += matchGolden("PHAS 1", runPhas1, {g::phas1::ctx_in, g::phas1::frames_in, g::phas1::frames_out,
                                            g::phas1::ctx_out, g::phas1::ring_diff, g::phas1::ring2_diff});
    bad += matchGolden("FLANG", runFlang, {g::flang::ctx_in, g::flang::frames_in, g::flang::frames_out,
                                           g::flang::ctx_out, g::flang::ring_diff, g::flang::ring2_diff, g::kLoose});
    bad += matchGolden("ENS", runEns, {g::ens::ctx_in, g::ens::frames_in, g::ens::frames_out,
                                       g::ens::ctx_out, g::ens::ring_diff, g::ens::ring2_diff, g::kLoose});
    bad += matchGolden("CHOR", runChorusSoft, {g::ch4::ctx_in, g::ch4::frames_in, g::ch4::frames_out, g::ch4::ctx_out,
                                               g::ch4::ring_diff, g::ch4::ring2_diff, g::kTolerance, 2.0e-5f});
    bad += matchGolden("CHOR var", runChorusVariation, {g::ch5::ctx_in, g::ch5::frames_in, g::ch5::frames_out,
                                                        g::ch5::ctx_out, g::ch5::ring_diff, g::ch5::ring2_diff,
                                                        g::kTolerance, 2.0e-5f});
    bad += matchGolden("VIBE", runVibe, {g::vibe::ctx_in, g::vibe::frames_in, g::vibe::frames_out,
                                         g::vibe::ctx_out, g::vibe::ring_diff, g::vibe::ring2_diff, g::kLoose});
    bad += matchGolden("SPIN", runSpin, {g::spin::ctx_in, g::spin::frames_in, g::spin::frames_out,
                                         g::spin::ctx_out, g::spin::ring_diff, g::spin::ring2_diff, g::kLoose});
    bad += matchTrem();
    bad += matchGolden("A-PAN", runApan, {g::pan::ctx_in, g::pan::frames_in, g::pan::frames_out,
                                          g::pan::ctx_out, g::pan::ring_diff, g::pan::ring2_diff});
    bad += matchGolden("RM", runRm, {g::rm::ctx_in, g::rm::frames_in, g::rm::frames_out,
                                     g::rm::ctx_out, g::rm::ring_diff, g::rm::ring2_diff});
    bad += matchGolden("WAH", runWah, {g::wah::ctx_in, g::wah::frames_in, g::wah::frames_out,
                                     g::wah::ctx_out, g::wah::ring_diff, g::wah::ring2_diff});
    bad += matchGolden("A-WAH", runAwah, {g::awah::ctx_in, g::awah::frames_in, g::awah::frames_out,
                                     g::awah::ctx_out, g::awah::ring_diff, g::awah::ring2_diff});
    bad += matchGolden("PUMP", runPump, {g::pump::ctx_in, g::pump::frames_in, g::pump::frames_out,
                                     g::pump::ctx_out, g::pump::ring_diff, g::pump::ring2_diff});
    bad += checkPumpRetrigger();
    if (argc > 1 && std::strcmp(argv[1], "--cost") == 0) {
        cost("PHAS 0", golden::phas0::ctx_in, runPhas0);
        cost("PHAS 1", golden::phas1::ctx_in, runPhas1);
        cost("FLANG", golden::flang::ctx_in, runFlang);
        cost("ENS", golden::ens::ctx_in, runEns);
        cost("SPIN", golden::spin::ctx_in, runSpin);
        cost("VIBE", golden::vibe::ctx_in, runVibe);
        cost("CHOR", golden::ch4::ctx_in, runChorusSoft);
        cost("CHOR var", golden::ch5::ctx_in, runChorusVariation);
    }
    return bad ? 1 : 0;
}
