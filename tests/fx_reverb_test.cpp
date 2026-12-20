// REVERB: the two firmware routines against nd-matrix-1's golden data, the
// unit against nd-matrix-1's own stages, and the unit's properties.
//
// The golden data (golden/reverb_golden.h) is the sharc-fx oracle's output of
// the 40-bit routines; nd-matrix-1 holds its 40-bit port to it word for word
// and measures its f32 path, the one ported here, against the 40-bit one. So
// each routine is held three ways: to the oracle directly where the data
// allows it, at nd-matrix-1's tolerance for the f32 path; to nd-matrix-1's f32
// output of the same scenarios, by hash, word for word
// (golden/reverb_rust.h); and, for the multi-tap routine, to nd-matrix-1's
// 40-bit output at the tolerance it asserts. The unit is held to the stages
// reverb.rs builds and drives (tools/ndm1_reverb_dump.rs), word for word.
//
// Every check is calibrated: run once as it is, which must pass, and once
// perturbed, which must fail. A check whose failing path has not been seen
// proves nothing.
//
// kRvbType 6, STAGE without CHORALE, has no nd-matrix-1 port, golden or tail:
// its words are this project's (reverb_words.h, ticket 22). It is held to the
// sharc-fx oracle run on those words (golden/reverb_type6.h): the first call
// with output and the wet output at 2 % of its peak, seen failing with one
// tap word changed; the tails at 3 %, seen failing as the other tail rows are.
// The port's own hash pins the f32 words, and a hash of the words the oracle
// ran finds a golden older than them.
//
// DARK and BRIGHT on types 7, 9 and 11 are held to the same oracle run on the
// colour as setColor applies it (golden/reverb_colors.h, ticket 23): the wet
// output at 2 % of its peak, seen failing with the delta's tap words written.
//
// DARK and BRIGHT on SPRING are held to it as SPRING is (golden/spring_colors.h,
// on the words of spring_colors.h): seen failing on SPRING without them.

#include "fx/reverb.h"
#include "fx/rvbm.h"
#include "fx/spring.h"
#include "golden/compare.h"
#include "golden/reverb_golden.h"
#include "golden/reverb_rust.h"
#include "golden/reverb_colors.h"
#include "golden/reverb_type6.h"
#include "golden/spring_colors.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <memory>
#include <span>
#include <vector>

namespace {

namespace fx = nordvst::fx;
namespace g = golden::reverb;
namespace r = golden::reverb_rust;

std::uint32_t bits(float x) { return std::bit_cast<std::uint32_t>(x); }
float val(std::uint32_t w) { return golden::value(w); }
std::uint32_t signless(std::uint32_t w) { return (w & 0x7FFFFFFFu) == 0 ? 0u : w; }

// FNV-1a of the words, -0 as +0 (tests_fw_rvbm_golden.rs fnv).
struct Fnv {
    std::uint64_t h = 0xCBF29CE484222325ull;
    void add(std::uint32_t w) {
        w = signless(w);
        for (int k = 0; k < 4; ++k) h = (h ^ ((w >> (8 * k)) & 0xFF)) * 0x100000001B3ull;
    }
};

int failures = 0;

const char* verdict(bool good, bool badSeen) { return good && badSeen ? "ok" : (good ? "CHECK BLIND" : "FAILS"); }

void tally(bool good, bool badSeen) { failures += !(good && badSeen); }

// xorshift32 in [-0.25, 0.25), the golden tests' generator.
float noise(std::uint32_t& s) {
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return (float(s >> 8) - 8388608.0f) / 33554432.0f;
}

// The 8 input words of call k of a golden scenario: an impulse on the first
// frame, or noise. A late run starts one call later, its failing path.
struct Input {
    bool isNoise;
    bool late;
    std::uint32_t s = g::kSeed;
    void next(int k, float* f) {
        if (late && k == 0) {
            std::fill(f, f + 8, 0.0f);
            return;
        }
        const int call = late ? k - 1 : k;
        for (int i = 0; i < 8; ++i) f[i] = isNoise ? noise(s) : float(call == 0 && i < 2);
    }
};

// What a golden run measures: the first call with output, the non-zero words,
// the hash, and the output words themselves.
struct Run {
    int first = -1, nonzero = 0;
    std::uint64_t hash = 0;
    std::vector<std::uint32_t> words;
};

template <class Routine>
Run golden(Routine& routine, bool noise, bool late, int calls) {
    Input in{noise, late};
    Fnv h;
    Run res;
    res.words.reserve(8 * std::size_t(calls));
    for (int k = 0; k < calls; ++k) {
        float f[8];
        in.next(k, f);
        routine.process(f);
        for (const float v : f) {
            const std::uint32_t w = signless(bits(v));
            h.add(w);
            res.nonzero += w != 0;
            if (w != 0 && res.first < 0) res.first = k;
            res.words.push_back(w);
        }
    }
    res.hash = h.h;
    return res;
}

// ---- the spring wrapper 0x12417E alone, against its golden words

float wrapInput(int ch, int n) {
    const int mul = ch == 0 ? 37 : 53, add = ch == 0 ? 11 : 5, mod = ch == 0 ? 64 : 61;
    return float((mul * n + add) % mod) / 64.0f - 0.5f;
}

float wrapWet(int k, int which, int ch) { return float((k + 3 * which + 5 * ch) % 7) / 16.0f - 3.0f / 16.0f; }

// 8 calls with the synthetic core outputs and gain 0.25, as
// tests_fw_rvb_golden.rs: the outputs and the final state words, worst
// absolute distance (tests_rvb_wrap_golden.rs f32 tolerance: 2e-6). The
// perturbed run moves one input sample of the last call by 1e-4.
void wrapper(bool perturb, double& out, double& state) {
    auto w = std::make_unique<fx::Spring>();
    out = state = 0.0;
    for (int k = 0; k < 8; ++k) {
        float f[8];
        for (int i = 0; i < 4; ++i)
            for (int ch = 0; ch < 2; ++ch) f[2 * i + ch] = wrapInput(ch, 4 * k + i);
        if (perturb && k == 7) f[3] += 1.0e-4f;
        w->process4(f, [k](const float*, const float*, float* w0, float* w2) {
            for (int ch = 0; ch < 2; ++ch) {
                w0[ch] = wrapWet(k, 0, ch);
                w2[ch] = wrapWet(k, 1, ch);
            }
            return 0.25f;
        });
        for (int i = 0; i < 8; ++i) out = std::max(out, std::fabs(double(f[i]) - double(val(g::kWrapOut4[8 * k + i]))));
    }
    float st[24];
    w->stateWords(st);
    for (int i = 0; i < 24; ++i) state = std::max(state, std::fabs(double(st[i]) - double(val(g::kWrapStates[i]))));
}

void checkWrapper() {
    double out, state, outBad, stateBad;
    wrapper(false, out, state);
    wrapper(true, outBad, stateBad);
    const bool good = out < 2.0e-6 && state < 2.0e-6, bad = outBad >= 2.0e-6 && stateBad >= 2.0e-6;
    std::printf("spring wrapper 0x12417E, 8 calls: outputs worst %.2e, states worst %.2e (tolerance 2e-06); "
                "one input of the last call moved 1e-4: %.2e, %.2e: %s\n",
                out, state, outBad, stateBad, verdict(good, bad));
    tally(good, bad);
}

// ---- the spring routine against the oracle

// SNR in dB of the run's words at the oracle's sample calls (nd-matrix-1
// asserts > 60 dB for the f32 path over the whole run against the 40-bit one).
template <class Want>
double sampleSnr(const Run& run, const Want& want) {
    double sig = 0.0, err = 0.0;
    for (int s = 0; s < want.samples; ++s)
        for (int i = 0; i < 8; ++i) {
            const double a = val(want.sample[s].words[i]), b = val(run.words[8 * std::size_t(want.sample[s].call) + std::size_t(i)]);
            sig += a * a;
            err += (a - b) * (a - b);
        }
    return 10.0 * std::log10(sig / std::max(err, 1e-300));
}

Run springRun(const g::Spring& want, bool late) {
    auto s = std::make_unique<fx::Spring>();
    s->load(want.type);
    s->setAmountWords(std::bit_cast<float>(want.send), std::bit_cast<float>(want.dry), true);
    return golden(*s, want.noise, late, g::kSpringCalls);
}

// SPRING under a colour, or without it.
Run springColorRun(const golden::spring_colors::Color& want, bool colored) {
    auto s = std::make_unique<fx::Spring>();
    s->load(want.type);
    s->setAmountWords(std::bit_cast<float>(want.send), std::bit_cast<float>(want.dry), true);
    if (colored) s->setColor(want.type, want.color);
    return golden(*s, want.noise, false, g::kSpringCalls);
}

void checkSpringColors() {
    for (const auto& want : golden::spring_colors::kColors) {
        const Run run = springColorRun(want, true);
        const double snr = sampleSnr(run, want), snrBad = sampleSnr(springColorRun(want, false), want);
        std::printf("spring type %d colour %d %s: first call %d (oracle %d), SNR %.1f dB at the oracle's %d sample calls "
                    "(> 60); no colour: %.1f dB: %s\n",
                    want.type, want.color, want.noise ? "noise " : "impulse", run.first, want.first, snr, want.samples, snrBad,
                    verdict(snr > 60.0 && run.first == want.first, snrBad <= 60.0));
        tally(snr > 60.0 && run.first == want.first, snrBad <= 60.0);
    }
    // Normal's words are the type's own, so a colour taken off leaves it as it was
    namespace rw = fx::reverb_words;
    int same = 0, other = 0;
    for (int type = 0; type < 2; ++type)
        for (int i = 0; i < rw::kSpringColorWords; ++i)
            for (const auto& w : rw::kSpringType[type])
                if (w.offset == rw::kSpringColorOffset[i]) same += w.word == rw::kSpringColor[type][0][i], other += w.word == rw::kSpringColor[type][2][i];
    std::printf("spring colour Normal: %d of %d words the type's; Bright: %d: %s\n", same, 2 * rw::kSpringColorWords, other,
                verdict(same == 2 * rw::kSpringColorWords, other < same));
    tally(same == 2 * rw::kSpringColorWords, other < same);
}

void checkSpringGolden() {
    for (int k = 0; k < int(std::size(g::kSpring)); ++k) {
        const auto& want = g::kSpring[k];
        const Run run = springRun(want, false), bad = springRun(want, true);
        const double snr = sampleSnr(run, want), snrBad = sampleSnr(bad, want);
        const bool good = run.first == want.first && snr > 60.0 && run.hash == r::kSpringHash[k];
        const bool badSeen = bad.first != want.first && snrBad <= 60.0 && bad.hash != r::kSpringHash[k];
        std::printf("spring type %d %s, %d calls: first call %d (oracle %d), SNR %.1f dB at the oracle's %d sample "
                    "calls (> 60), %d non-zero words (oracle %d), hash %s Rust f32; one call late: first %d, "
                    "SNR %.1f dB, hash %s: %s\n",
                    want.type, want.noise ? "noise " : "impulse", g::kSpringCalls, run.first, want.first, snr,
                    want.samples, run.nonzero, want.nonzero, run.hash == r::kSpringHash[k] ? "=" : "!=", bad.first,
                    snrBad, bad.hash == r::kSpringHash[k] ? "=" : "!=", verdict(good, badSeen));
        tally(good, badSeen);
    }
}

// ---- the multi-tap routine against the oracle

// A word to move after load: the changed-word failing path (none by default).
struct Moved { std::uint32_t address = 0, add = 0; };

Run multiRun(int type, int amount, bool noise, bool late, int calls, Moved moved = {}) {
    auto m = std::make_unique<fx::ReverbMulti>();
    m->oracleAddressing();
    const int k = fx::ReverbMulti::index(type);
    m->load(k);
    for (const auto& w : fx::reverb_words::kMultiType[k])
        if (w.address == moved.address) m->poke(w.address, w.word + moved.add);
    const std::uint32_t* a = amount == 127 ? g::kAmount127 : g::kAmount63;
    m->setAmountWords(std::bit_cast<float>(a[0]), std::bit_cast<float>(a[1]), true);
    return golden(*m, noise, late, calls);
}

void checkMultiGolden() {
    for (int k = 0; k < int(std::size(g::kMulti)); ++k) {
        const auto& want = g::kMulti[k];
        const Run run = multiRun(want.type, want.amount, want.noise, false, want.calls);
        const Run bad = multiRun(want.type, want.amount, want.noise, true, want.calls);
        const bool good = run.first == want.first && run.hash == r::kMultiHash[k];
        const bool badSeen = bad.first != want.first && bad.hash != r::kMultiHash[k];
        std::printf("multi-tap type %2d %s, %d calls: first call %d (oracle %d), %d non-zero words (oracle %d), "
                    "hash %s Rust f32; one call late: first %d, hash %s: %s\n",
                    want.type, want.noise ? "noise " : "impulse", want.calls, run.first, want.first, run.nonzero,
                    want.nonzero, run.hash == r::kMultiHash[k] ? "=" : "!=", bad.first,
                    bad.hash == r::kMultiHash[k] ? "=" : "!=", verdict(good, badSeen));
        tally(good, badSeen);
    }
    // tests_fw_rvbm_golden.rs f32_path_follows_the_e40_path_closely: peak above
    // 1e-3 and the worst distance under 2 % of it, over 600 calls of noise. Its
    // first 600 calls hold the dry path only (every first tap is later), so the
    // measure is made on the last 600 of the golden window.
    for (const auto& e : r::kE40) {
        double peak[2] = {}, err[2] = {};
        for (int late = 0; late < 2; ++late) {
            const Run run = multiRun(e.type, 63, true, late != 0, r::kE40From + r::kE40Calls);
            for (std::size_t i = 0; i < 8 * std::size_t(r::kE40Calls); ++i) {
                const double y = val(e.out[i]);
                peak[late] = std::max(peak[late], std::fabs(y));
                err[late] = std::max(err[late], std::fabs(double(val(run.words[8 * std::size_t(r::kE40From) + i])) - y));
            }
        }
        const bool good = peak[0] > 1e-3 && err[0] < 0.02 * peak[0], badSeen = !(err[1] < 0.02 * peak[1]);
        std::printf("multi-tap type %2d noise, calls %d..%d against the 40-bit path: worst %.2e of peak %.3f "
                    "(%.4f %%, under 2 %%); one call late: %.1f %%: %s\n",
                    e.type, r::kE40From, r::kE40From + r::kE40Calls, err[0], peak[0], 100.0 * err[0] / peak[0],
                    100.0 * err[1] / peak[1], verdict(good, badSeen));
        tally(good, badSeen);
    }
}

// ---- kRvbType 6 against the oracle run on its words

namespace g6 = golden::reverb_type6;

// The changed word: the second word of the first PM list, a tap of the line.
constexpr Moved kChanged{0x9438E, 2u};

// The port's own f32 hashes of the oracle's scenarios (impulse, noise): no
// nd-matrix-1 f32 run exists to hold them to, so they pin the words.
constexpr std::uint64_t kType6PortHash[2] = {0xef8d7d2c927720ddull, 0xdd3a66d53ee709baull};

// Worst distance to the oracle's wet output (from call `from` on) over its peak.
double wetDistance(const Run& run, std::span<const std::uint32_t> wet, int from) {
    double peak = 0.0, err = 0.0;
    for (std::size_t i = 0; i < wet.size(); ++i) {
        const double y = val(wet[i]);
        peak = std::max(peak, std::fabs(y));
        err = std::max(err, std::fabs(double(val(run.words[8 * std::size_t(from) + i])) - y));
    }
    return err / peak;
}

// The hash the oracle tool takes of the words it ran (ndm1_reverb_type6_oracle.py):
// the type's words of reverb_words.h, then the colour's delta as setColor
// applies it (without tap words), or both colours' for color 0.
std::uint64_t wordsHash(int type, int color, bool perturb) {
    namespace rw = fx::reverb_words;
    const int t = fx::ReverbMulti::index(type);
    Fnv h;
    const auto add = [&](const rw::Word& w) {
        h.add(w.address);
        h.add(perturb && &w == &rw::kMultiType[t][0] ? w.word ^ 1u : w.word);
    };
    for (const auto& w : rw::kMultiType[t]) add(w);
    for (int c = 1; c <= 2; ++c) {
        if (color != 0 && c != color) continue;
        const auto& delta = rw::kMultiColor[t][c - 1];
        for (int j = 0; j < delta.count; ++j)
            if (!fx::ReverbMulti::tapWord(delta.words[j].address)) add(delta.words[j]);
    }
    return h.h;
}

void checkType6() {
    const bool fresh = wordsHash(6, 0, false) == g6::kWordsHash, staleSeen = wordsHash(6, 0, true) != g6::kWordsHash;
    std::printf("type 6 golden: the words the oracle ran %s reverb_words.h's; one bit flipped: %s: %s\n",
                fresh ? "=" : "!=", staleSeen ? "!=" : "=", verdict(fresh, staleSeen));
    tally(fresh, staleSeen);
    for (int k = 0; k < 2; ++k) {
        const auto& want = g6::kOracle[k];
        const Run run = multiRun(6, want.amount, want.noise, false, want.calls);
        const Run changed = multiRun(6, want.amount, want.noise, false, want.calls, kChanged);
        const bool good = run.first == want.first && run.nonzero == want.nonzero && run.hash == kType6PortHash[k];
        const bool badSeen = changed.hash != kType6PortHash[k];
        std::printf("multi-tap type  6 %s, %d calls: first call %d (oracle %d), %d non-zero words (oracle %d), "
                    "hash %s the port's own; word %#x + 2: hash %s: %s\n",
                    want.noise ? "noise " : "impulse", want.calls, run.first, want.first, run.nonzero, want.nonzero,
                    run.hash == kType6PortHash[k] ? "=" : "!=", kChanged.address,
                    changed.hash == kType6PortHash[k] ? "=" : "!=", verdict(good, badSeen));
        tally(good, badSeen);
        if (want.noise) continue;
        // the wet signal (amount 127, dry 0), where a changed tap shows; the
        // dry-dominated noise measure of checkMultiGolden misses one
        const double near = wetDistance(run, g6::kWet, g6::kWetFrom), far = wetDistance(changed, g6::kWet, g6::kWetFrom);
        const bool ok = near < 0.02, farSeen = !(far < 0.02);
        std::printf("multi-tap type  6 impulse, calls %d..%d against the oracle's wet output: worst %.1e of its peak "
                    "(under 2e-2); word %#x + 2: %.1e: %s\n",
                    g6::kWetFrom, g6::kWetFrom + g6::kWetCalls, near, kChanged.address, far, verdict(ok, farSeen));
        tally(ok, farSeen);
    }
}

// ---- DARK and BRIGHT on the CHORALE types against the oracle (ticket 23)

namespace gc = golden::reverb_colors;

// The impulse at amount 127 through the type with the colour set. The mixed
// run also writes the delta's tap block words, as setColor did before ticket
// 23: its failing path.
Run colorRun(const gc::Color& c, bool mixed) {
    auto m = std::make_unique<fx::ReverbMulti>();
    m->oracleAddressing();
    const int k = fx::ReverbMulti::index(c.type);
    m->load(k);
    m->setColor(c.color);
    if (mixed) {
        const auto& delta = fx::reverb_words::kMultiColor[k][c.color - 1];
        for (int j = 0; j < delta.count; ++j)
            if (fx::ReverbMulti::tapWord(delta.words[j].address)) m->poke(delta.words[j].address, delta.words[j].word);
    }
    m->setAmountWords(std::bit_cast<float>(g::kAmount127[0]), std::bit_cast<float>(g::kAmount127[1]), true);
    return golden(*m, false, false, c.first + gc::kWetCalls);
}

// Whether the capture's delta of this colour holds tap words, which setColor
// leaves out (DARK and BRIGHT on types 7, 9, 11).
bool tapsInDelta(int type, int color) {
    if (type < 2 || color == 0) return false;
    const auto& delta = fx::reverb_words::kMultiColor[fx::ReverbMulti::index(type)][color - 1];
    return std::any_of(delta.words, delta.words + delta.count,
                       [](const auto& w) { return fx::ReverbMulti::tapWord(w.address); });
}

void checkColors() {
    for (const auto& c : gc::kColors) {
        const bool fresh = wordsHash(c.type, c.color, false) == c.words,
                   staleSeen = wordsHash(c.type, c.color, true) != c.words;
        std::printf("type %2d colour %d golden: the words the oracle ran %s reverb_words.h's; one bit flipped: %s: %s\n",
                    c.type, c.color, fresh ? "=" : "!=", staleSeen ? "!=" : "=", verdict(fresh, staleSeen));
        tally(fresh, staleSeen);
        const Run run = colorRun(c, false), mixed = colorRun(c, true);
        const double near = wetDistance(run, c.wet, c.first), far = wetDistance(mixed, c.wet, c.first);
        const bool ok = run.first == c.first && near < 0.02, farSeen = !(far < 0.02);
        std::printf("multi-tap type %2d colour %d impulse: first call %d (oracle %d), calls %d..%d against the "
                    "oracle's wet output: worst %.1e of its peak (under 2e-2); tap words of the delta written: "
                    "%.1e: %s\n",
                    c.type, c.color, run.first, c.first, c.first, c.first + gc::kWetCalls, near, far,
                    verdict(ok, farSeen));
        tally(ok, farSeen);
    }
}

// ---- the colour words and the tails they give

std::uint64_t colorFingerprint(bool perturb) {
    std::uint64_t h = 0xCBF29CE484222325ull;
    bool first = true;
    const auto& colors = fx::reverb_words::kMultiColor;
    for (int t = 0; t < int(std::size(colors)); ++t) {
        if (t == fx::ReverbMulti::index(6)) continue;   // not nd-matrix-1's: type 6's are held by its tails
        for (const auto& delta : colors[t])
            for (int j = 0; j < delta.count; ++j) {
                std::uint32_t w = delta.words[j].word;
                if (perturb && first) w ^= 1u;
                first = false;
                for (const std::uint32_t v : {delta.words[j].address, w})
                    for (int k = 0; k < 4; ++k) h = (h ^ ((v >> (8 * k)) & 0xFF)) * 0x100000001B3ull;
            }
    }
    return h;
}

void checkColorWords() {
    const std::uint64_t good = colorFingerprint(false), bad = colorFingerprint(true);
    const bool ok = good == g::kColorFingerprint, badSeen = bad != g::kColorFingerprint;
    std::printf("colour words: fingerprint %s nd-matrix-1's; one bit flipped: %s: %s\n", ok ? "=" : "!=",
                badSeen ? "!=" : "=", verdict(ok, badSeen));
    tally(ok, badSeen);
}

// T60 (s) from the Schroeder backward integral of the left wet impulse
// response over 20 000 calls, fitted between -5 and -25 dB
// (tests_fw_rvbm_color.rs t60).
double t60(int type, int color) {
    constexpr int kCalls = 20000;
    static_assert(kCalls == g6::kTailCalls && kCalls == gc::kTailCalls, "the oracle tails are measured over as many calls");
    auto m = std::make_unique<fx::ReverbMulti>();
    m->oracleAddressing();
    m->load(fx::ReverbMulti::index(type));
    m->setColor(color);
    std::vector<double> e;
    e.reserve(4 * std::size_t(kCalls));
    for (int k = 0; k < kCalls; ++k) {
        float f[8] = {};
        if (k == 0) f[0] = f[1] = 1.0f;
        m->process(f);
        for (int i = 0; i < 4; ++i) e.push_back(double(f[2 * i]) * double(f[2 * i]));
    }
    double acc = 0.0;
    std::vector<double> edc(e.size());
    for (std::size_t i = e.size(); i-- > 0;) edc[i] = acc += e[i];
    const auto at = [&](double level) {
        for (std::size_t i = 0; i < edc.size(); ++i)
            if (10.0 * std::log10(edc[i] / edc[0]) <= level) return double(i);
        return -1.0;
    };
    return 3.0 * (at(-25.0) - at(-5.0)) / g::kFsDsp;
}

// The failing path: the words of the row whose measured tail is farthest from
// this row's, held to this row's value, as a mix-up of type or colour words
// would be. (The other colours of one type are not one: some sit within 3 %
// of each other.)
// Type 6's rows hold the port's f32 tail to the oracle's 40-bit one, measured
// the same way (golden/reverb_type6.h), and so do DARK and BRIGHT on types 7,
// 9 and 11 (golden/reverb_colors.h). Those replace nd-matrix-1's rows of these
// colours (7 Dark 1.349 s, 11 Bright 1.306 s), measured with the delta's tap
// words written, which setColor no longer writes (ticket 23).

void checkTails() {
    std::vector<g::Tail> rows;
    for (const auto& t : g::kTails)
        if (!tapsInDelta(t.type, t.color)) rows.push_back(t);
    for (int c = 0; c < 3; ++c) rows.push_back({6, c, g6::kT60[c]});
    for (const auto& c : gc::kColors) rows.push_back({c.type, c.color, c.t60});
    std::vector<double> got;
    for (const auto& t : rows) got.push_back(t60(t.type, t.color));
    for (std::size_t k = 0; k < got.size(); ++k) {
        const auto& t = rows[k];
        std::size_t far = k;
        for (std::size_t j = 0; j < got.size(); ++j)
            if (std::fabs(rows[j].t60 - t.t60) > std::fabs(rows[far].t60 - t.t60)) far = j;
        const auto& next = rows[far];
        const double good = got[k], bad = got[far];
        const bool ok = std::fabs(good - t.t60) < 0.03 * t.t60, badSeen = !(std::fabs(bad - t.t60) < 0.03 * t.t60);
        std::printf("tail, type %2d colour %d: T60 %.3f s against %s measured %.3f s (within 3 %%); "
                    "type %d colour %d instead: %.3f s: %s\n",
                    t.type, t.color, good, t.type == 6 || tapsInDelta(t.type, t.color) ? "the oracle's" : "nd-matrix-1's", t.t60, next.type,
                    next.color, bad, verdict(ok, badSeen));
        tally(ok, badSeen);
    }
}

// ---- the unit against nd-matrix-1's stages

std::vector<float> signal() {
    std::vector<float> x(2 * std::size_t(r::kFrames), 0.0f);
    std::uint32_t s = r::kSeed;
    for (int k = 0; k < 2 * r::kFrames; ++k)
        if (k % (2 * r::kChange) < 2 * r::kBurst) x[std::size_t(k)] = noise(s);   // bursts at 0 and kChange
    return x;
}

// The panel's colour of a kRvbColor: 1 Dark, 2 Bright.
int panelColor(int rvbColor) { return rvbColor == 1 ? fx::Reverb::kDark : (rvbColor == 2 ? fx::Reverb::kBright : fx::Reverb::kNormal); }

void set(fx::Reverb& u, const int* s) { u.set(true, s[0] / 2, (s[0] & 1) != 0, s[2], panelColor(s[1])); }

// The unit, set every block, the second setting from kChange on: the words
// identical bit for bit. The perturbed run moves one input sample.
int unitCase(const r::Unit& want, bool perturb) {
    auto u = std::make_unique<fx::Reverb>();
    u->oracleAddressing();
    u->prepare(48000.0);
    std::vector<float> x = signal();
    if (perturb) x[11] += 1.0e-3f;
    for (int n = 0; n < r::kFrames; n += fx::Reverb::kBlockFrames) {
        set(*u, n < r::kChange ? want.before : want.after);
        u->processBlock(x.data() + 2 * n);
    }
    int same = 0;
    for (int i = 0; i < 2 * r::kFrames; ++i) same += bits(x[std::size_t(i)]) == want.out[i];
    return same;
}

// nd-matrix-1's stages write the delta's tap words on DARK and BRIGHT of types
// 7, 9 and 11, which setColor no longer does (ticket 23): those cases are not
// held word for word; checkColors holds those colours to the oracle.

void checkUnits() {
    const int total = 2 * r::kFrames;
    for (const auto& want : r::kUnits) {
        if (tapsInDelta(want.before[0], want.before[1]) || tapsInDelta(want.after[0], want.after[1])) {
            std::printf("unit, kRvbType %2d colour %d -> kRvbType %2d colour %d: not held (nd-matrix-1 writes the "
                        "colour's tap words)\n", want.before[0], want.before[1], want.after[0], want.after[1]);
            continue;
        }
        const int same = unitCase(want, false), sameBad = unitCase(want, true);
        std::printf("unit, kRvbType %2d colour %d amount %3d -> kRvbType %2d colour %d amount %3d: %5d of %d words "
                    "identical; one sample moved: %5d: %s\n",
                    want.before[0], want.before[1], want.before[2], want.after[0], want.after[1], want.after[2], same,
                    total, sameBad, verdict(same == total, sameBad < total));
        tally(same == total, sameBad < total);
    }
}

// ---- the unit's properties

std::vector<float> run(fx::Reverb& u, std::vector<float> x) {
    for (std::size_t i = 0; i + 2 * fx::Reverb::kBlockFrames <= x.size(); i += 2 * fx::Reverb::kBlockFrames)
        u.processBlock(x.data() + i);
    return x;
}

bool silent(const std::vector<float>& x) {
    return std::all_of(x.begin(), x.end(), [](float v) { return v == 0.0f; });
}

void checkProperties() {
    const auto dry = signal();
    const std::vector<float> quiet(dry.size(), 0.0f);

    // off passes through; its failing path: the same unit on
    auto off = std::make_unique<fx::Reverb>(), on = std::make_unique<fx::Reverb>();
    off->set(false, fx::Reverb::kHall, false, 64, fx::Reverb::kNormal);
    on->set(true, fx::Reverb::kHall, false, 64, fx::Reverb::kNormal);
    const bool through = run(*off, dry) == dry, changed = run(*on, dry) != dry;
    std::printf("off: %s; on: %s: %s\n", through ? "passes the signal through bit for bit" : "CHANGES the signal",
                changed ? "changes it" : "passes it", verdict(through, changed));
    tally(through, changed);

    // STAGE without CHORALE (kRvbType 6) reverberates, and not as STAGE with
    // CHORALE does; its failing path: the same unit off, which passes it dry
    auto stage = std::make_unique<fx::Reverb>(), chorale = std::make_unique<fx::Reverb>(),
         stageOff = std::make_unique<fx::Reverb>();
    stage->set(true, fx::Reverb::kStage, false, 127, fx::Reverb::kNormal);
    chorale->set(true, fx::Reverb::kStage, true, 127, fx::Reverb::kNormal);
    stageOff->set(false, fx::Reverb::kStage, false, 127, fx::Reverb::kNormal);
    const auto wetStage = run(*stage, dry), wetChorale = run(*chorale, dry);
    const bool own = wetStage != dry && wetStage != wetChorale, offSeen = run(*stageOff, dry) == dry;
    std::printf("STAGE without CHORALE (kRvbType 6): %s; off: %s: %s\n",
                own ? "reverberates, not as with CHORALE" : "DRY OR AS WITH CHORALE",
                offSeen ? "dry, as it must fail" : "not dry", verdict(own, offSeen));
    tally(own, offSeen);

    // a colour switched in place (setColor over the built words) plays as the
    // colour built directly, on every CHORALE type and SPRING's VARIATION; its failing path: the
    // first colour kept (the switch stands in for the unit cases of 7 and 11
    // that checkUnits no longer holds, ticket 23)
    for (const int type : {fx::Reverb::kSpring, fx::Reverb::kStage, fx::Reverb::kHall, fx::Reverb::kCath}) {
        auto switched = std::make_unique<fx::Reverb>(), direct = std::make_unique<fx::Reverb>(),
             kept = std::make_unique<fx::Reverb>();
        switched->set(true, type, true, 100, fx::Reverb::kBright);
        switched->set(true, type, true, 100, fx::Reverb::kDark);
        direct->set(true, type, true, 100, fx::Reverb::kDark);
        kept->set(true, type, true, 100, fx::Reverb::kBright);
        const auto want = run(*direct, dry);
        const bool same = run(*switched, dry) == want, keptSeen = run(*kept, dry) != want;
        std::printf("kRvbType %2d, BRIGHT then DARK: %s DARK built directly; BRIGHT kept: %s: %s\n",
                    2 * type + 1, same ? "bit for bit" : "NOT AS", keptSeen ? "differs" : "the same",
                    verdict(same, keptSeen));
        tally(same, keptSeen);
    }

    // and SPRING in a lane, as SYNTH's layers run it; its failing path: the first colour kept
    {
        auto alone = std::make_unique<fx::Reverb>();
        alone->set(true, fx::Reverb::kSpring, true, 100, fx::Reverb::kDark);
        const auto want = run(*alone, dry);
        const auto inLane = [&](int last) {
            constexpr int kLane = 1;
            auto lanes = std::make_unique<fx::SpringLanes>();
            fx::Reverb u;
            u.runSpringIn(lanes.get(), kLane);
            u.set(true, fx::Reverb::kSpring, true, 100, fx::Reverb::kBright);
            u.set(true, fx::Reverb::kSpring, true, 100, last);
            auto x = dry;
            for (std::size_t i = 0; i + 8 <= x.size(); i += 8) {
                std::array<float*, fx::SpringLanes::kLanes> frames{};
                frames[kLane] = x.data() + i;
                lanes->process(frames);
            }
            return x;
        };
        const bool same = inLane(fx::Reverb::kDark) == want, keptSeen = inLane(fx::Reverb::kBright) != want;
        std::printf("SPRING in a lane, BRIGHT then DARK: %s the unit alone; BRIGHT kept: %s: %s\n", same ? "bit for bit" : "NOT AS",
                    keptSeen ? "differs" : "the same", verdict(same, keptSeen));
        tally(same, keptSeen);
    }

    // switching off and on clears the tail without a store: silence after the
    // switch is silent; its failing path: the same unit left on
    for (const int type : {fx::Reverb::kSpring, fx::Reverb::kCath}) {
        auto cycled = std::make_unique<fx::Reverb>(), kept = std::make_unique<fx::Reverb>();
        for (fx::Reverb* u : {cycled.get(), kept.get()}) {
            u->set(true, type, true, 127, fx::Reverb::kDark);
            run(*u, dry);
        }
        cycled->set(false, type, true, 127, fx::Reverb::kDark);
        cycled->set(true, type, true, 127, fx::Reverb::kDark);
        const bool cleared = silent(run(*cycled, quiet)), tail = !silent(run(*kept, quiet));
        std::printf("%s, off then on after a burst: silence %s; left on: %s: %s\n",
                    type == fx::Reverb::kSpring ? "SPRING" : "CATH", cleared ? "stays silent" : "HAS A TAIL",
                    tail ? "a tail" : "silent", verdict(cleared, tail));
        tally(cleared, tail);
    }
}

} // namespace

// The line's wrap (rvb_machine.h dagNext, 2026-12-18): a steady 200 Hz sine through a type without
// CHORALE comes out a steady sine, so its second difference stays under (2 pi f / F)^2 of its peak,
// over two wraps of the line (0x5000 calls each) after it settles. On the oracle's addressing the
// taps that leave the line come back in at the wrap: a pulse, seen above the bound.
double wrapRatio(int type, bool oracle) {
    constexpr int kSettle = 8000, kCalls = 2 * 0x5000 + 2000;
    auto m = std::make_unique<fx::ReverbMulti>();
    if (oracle) m->oracleAddressing();
    m->load(fx::ReverbMulti::index(type));
    m->setAmountWords(1.0f, 0.0f, true);
    double peak = 0.0, curve = 0.0, x1 = 0.0, x2 = 0.0;
    for (int c = 0; c < kCalls; ++c) {
        float f[8];
        for (int i = 0; i < 4; ++i) f[2 * i] = f[2 * i + 1] = float(0.25 * std::sin(2.0 * 3.141592653589793 * 200.0 * (4 * c + i) / g::kFsDsp));
        m->process(f);
        for (int i = 0; i < 4; ++i) {
            const double x = f[2 * i];
            if (c >= kSettle) peak = std::max(peak, std::fabs(x)), curve = std::max(curve, std::fabs(x - 2.0 * x1 + x2));
            x2 = x1, x1 = x;
        }
    }
    return curve / peak;
}

void checkWrap() {
    const double bound = 2.0 * std::pow(2.0 * 3.141592653589793 * 200.0 / g::kFsDsp, 2.0);
    for (const int type : {2, 8}) {
        const double good = wrapRatio(type, false), bad = wrapRatio(type, true);
        const bool ok = good < bound, badSeen = bad >= bound;
        std::printf("line wrap, type %2d, a steady sine: curvature %.2e of the peak (under %.2e); the oracle's addressing: %.2e: %s\n",
                    type, good, bound, bad, verdict(ok, badSeen));
        tally(ok, badSeen);
    }
}

int main() {
    golden::flushDenormals();
    checkWrap();
    checkWrapper();
    checkSpringGolden();
    checkSpringColors();
    checkMultiGolden();
    checkType6();
    checkColors();
    checkColorWords();
    checkTails();
    checkUnits();
    checkProperties();
    std::printf("%s\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
