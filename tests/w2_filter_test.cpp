// The Wave 2 filter port (source/synth/w2_filter.h) and the producers of its words
// (w2::Cutoff in w2_pitch.h, w2::Control in w2_control.h) against the oracle's goldens
// (docs/research/data/wave2/filter.json; tools/wave2/w2_filter.py): the filter's four words every
// pass from 17, the eight samples it leaves in DM(0xC23B3..0xC23BA) every pass from 2496 to 4499,
// at each case, word for word; and its three tables as the image leaves them.
//
// Each case runs the second and third envelopes with their amount stages, the pitch, the
// cutoff, the control block, the oscillator and the filter from the boot's first pass; the
// oscillator and the filter start at pass 17 and skip the key on's pass. Negative controls, which
// must fail: the words of the previous pass, the key on's pass run, and the states kept at the key
// on.

#include "synth/w2_control.h"
#include "synth/w2_env.h"
#include "synth/w2_filter.h"
#include "synth/w2_osc.h"
#include "synth/w2_pitch.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace w2 = nordvst::synth::w2;
namespace sharc = nordvst::fx::sharc;

namespace {

constexpr int kFirst = 2496, kOn = 2500, kChange = 3000, kOff = 3700, kPasses = 4500, kStart = 17;
constexpr std::uint32_t kRoute = 0xC1CEE, kAmount = 0xC1CF8, kHold = 0xC1B34, kAttack = 0xC1B28, kDecay = 0xC1B29,
                        kTune = 0xC1CEA;
// Words that reach the oscillator's input path only through the filter's four words.
constexpr std::uint32_t kRes = 0xC1CF1, kCutoff = 0xC1CEB, kAmount2 = 0xC1CF9;

using Words = std::map<std::uint32_t, std::uint32_t>;

struct Case {
    std::string name;
    int note = 60;
    Words overrides, late;
    std::string out, words;  // hex: 64 digits per pass from kFirst ("-" where the filter does not run), 32 from 0
};

std::string quoted(const std::string& s, std::size_t& at) {
    const std::size_t a = s.find('"', at), b = s.find('"', a + 1);
    at = b + 1;
    return s.substr(a + 1, b - a - 1);
}

Words object(const std::string& s, const char* key, std::size_t from, std::size_t to) {
    Words out;
    std::size_t p = s.find(key, from);
    if (p >= to) return out;
    const std::size_t close = s.find('}', p);
    p = s.find('{', p);
    while (true) {
        const std::size_t q = s.find('"', p);
        if (q == std::string::npos || q > close) break;
        const std::string k = quoted(s, p), v = quoted(s, p);
        out[std::stoul(k, nullptr, 16)] = std::stoul(v, nullptr, 16);
    }
    return out;
}

std::string field(const std::string& s, const char* key, std::size_t from) {
    std::size_t p = s.find(key, from) + std::string(key).size();
    return quoted(s, p);
}

std::vector<Case> load(const std::string& s) {
    std::vector<Case> cases;
    std::size_t at = s.find("\"cases\"");
    while (at != std::string::npos) {
        const std::size_t open = s.find("\n  \"", at);
        if (open == std::string::npos) break;
        std::size_t p = open;
        Case c;
        c.name = quoted(s, p);
        const std::size_t end = s.find("\n  }", p);
        c.out = field(s, "\"out\"", open);
        c.words = field(s, "\"words\"", open);
        c.note = std::stoi(s.substr(s.find("\"note\": ", open) + 8));
        c.overrides = object(s, "\"overrides\"", open, end);
        c.late = object(s, "\"late\"", open, end);
        cases.push_back(std::move(c));
        at = end;
    }
    return cases;
}

struct Settings {
    w2::AdSettings env;
    std::uint32_t amount = 0, tune = 0, route = 0;
    std::uint32_t res = 0xBF000000, cutoff = 0x52000000, amount2 = 0;  // the boot's
};

int timeCc(std::uint32_t word) { return (std::int32_t(word) >> 24) + 64; }

bool apply(Settings& s, const Words& w) {
    for (const auto& [addr, word] : w) {
        if (addr == kRoute) s.route = word;
        else if (addr == kAmount) s.amount = word;
        else if (addr == kTune) s.tune = word;
        else if (addr == kHold) s.env.hold = std::int32_t(word) > 0;
        else if (addr == kAttack) s.env.attack = timeCc(word);
        else if (addr == kDecay) s.env.decay = timeCc(word);
        else if (addr == kRes) s.res = word;
        else if (addr == kCutoff) s.cutoff = word;
        else if (addr == kAmount2) s.amount2 = word;
        else return false;
    }
    return true;
}

std::string hex(std::uint32_t w) {
    char b[9];
    std::snprintf(b, sizeof b, "%08x", w);
    return b;
}

enum class Spoil { None, PreviousWords, KeyOnPassRuns, NoReset };

struct Diff {
    int words = -1, samples = -1;  // the first pass whose filter words, samples differ; -2: a word not modelled
};

Diff firstDiff(const Case& c, Spoil spoil) {
    Settings before, after;
    Diff d;
    if (!apply(before, c.overrides)) return {-2, -2};
    after = before;
    if (!apply(after, c.late)) return {-2, -2};
    w2::AdEnv env3;
    w2::EnvAmount amount3(false);
    w2::AdsrEnv env2(false);
    w2::EnvAmount amount2(true);
    w2::Pitch pitch;
    w2::Cutoff cutoff;
    w2::Control control;
    w2::Oscillator osc;
    w2::Filter filter;
    const auto set = [&](const Settings& s) {
        env3.set(s.env);
        amount3.set(sharc::f(s.amount), 0.0f, 0.0f);
        env2.set(w2::AdsrSettings{});  // the boot's times and sustain
        amount2.set(sharc::f(s.amount2), 0.0f, -1.0f);
        pitch.set(s.tune, s.route);
        cutoff.set(s.cutoff);
        control.set(s.res);
    };
    set(before);
    std::array<std::uint32_t, 4> words{}, previous{};
    for (int pass = 0; pass < kPasses; ++pass) {
        if (pass == kChange) set(after);
        if (pass == kOff) env3.noteOff(), env2.noteOff();
        const float increment = pitch.step(amount3.out());
        const std::uint32_t cut = sharc::w(cutoff.step(amount2.out()));
        const std::uint32_t position = control.step();
        previous = words;
        words = {cut, cut, position, position};
        if (pass >= kStart && d.words < 0) {
            const std::string want = c.words.substr(32 * std::size_t(pass), 32);
            std::string got;
            for (std::uint32_t w : words) got += hex(w);
            if (got != want) d.words = pass;
        }
        if (pass >= kStart && (pass != kOn || spoil == Spoil::KeyOnPassRuns))
            filter.step(osc.step(increment), spoil == Spoil::PreviousWords ? previous : words);
        env3.step();
        amount3.step(env3.levelRegister());
        env2.step();
        amount2.step(env2.levelRegister());
        if (pass == kOn) env3.noteOn(), amount3.noteOn(), env2.noteOn(), amount2.noteOn(), pitch.noteOn(c.note);
        if (pass == kOn && spoil != Spoil::NoReset) filter.noteOn();
        if (pass < kFirst || d.samples >= 0) continue;
        const std::string want = c.out.substr(64 * std::size_t(pass - kFirst), 64);
        if (want[0] == '-') continue;
        std::string got;  // in address order: DM(0xC23B3 + 2k + lane)
        for (int k = 0; k < 4; ++k)
            for (int l = 0; l < 2; ++l) got += hex(sharc::w(filter.samples()[l][k]));
        if (got != want) d.samples = pass;
    }
    return d;
}

template <std::size_t N>
std::string tableHex(const std::uint32_t (&t)[N]) {
    std::string s;
    for (std::uint32_t v : t) s += hex(v);
    return s;
}

}  // namespace

int main() {
    std::ifstream in(std::string(W2_FILTER_DATA) + "filter.json", std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string json = ss.str();
    int bad = 0;
    // the top-level keys (the "capture" object names them too)
    const bool gain = tableHex(w2::kGainBits) == field(json, "\n \"gain_table\": ", 0);
    const bool damp = tableHex(w2::kDampBits) == field(json, "\n \"damp_table\": ", 0);
    const bool cut = tableHex(w2::kCutoffTableBits) == field(json, "\n \"cutoff_table\": ", 0);
    std::printf("tables: gain %s, damping %s, cutoff %s\n", gain ? "equal" : "DIFFER", damp ? "equal" : "DIFFER",
                cut ? "equal" : "DIFFER");
    bad += !gain + !damp + !cut;
    const std::vector<Case> cases = load(json);
    int failed = 0;
    for (const Case& c : cases) {
        const bool sized = c.out.size() == std::size_t(64 * (kPasses - kFirst)) &&
                           c.words.size() == std::size_t(32 * kPasses);
        if (!sized) {
            std::printf("%-40s bad golden\n", c.name.c_str());
            ++failed;
            continue;
        }
        const Diff d = firstDiff(c, Spoil::None);
        if (d.words == -2) std::printf("%-40s a word not modelled\n", c.name.c_str());
        else if (d.words >= 0 || d.samples >= 0)
            std::printf("%-40s FAIL: words from pass %d (want %s), samples from pass %d\n", c.name.c_str(), d.words,
                        d.words >= 0 ? c.words.substr(32 * std::size_t(d.words), 32).c_str() : "-", d.samples);
        failed += d.words != -1 || d.samples != -1;
    }
    std::printf("filter.json: %zu cases, %d failed\n", cases.size(), failed);
    bad += failed;
    if (cases.size() != 19) {
        std::printf("filter.json: expected 19 cases\n");
        ++bad;
    }
    const auto control = [&](const char* name, Spoil spoil, const char* what) {
        int at = -1;
        for (const Case& c : cases)
            if (c.name == name) at = firstDiff(c, spoil).samples;
        std::printf("negative control (%s): first diff at pass %d\n", what, at);
        bad += at < 0;
    };
    control("cutoff=0x20000000,env2=127", Spoil::PreviousWords, "previous pass's words");
    control("default", Spoil::KeyOnPassRuns, "key on's pass runs");
    control("default", Spoil::NoReset, "states kept at the key on");
    return bad == 0 ? 0 : 1;
}
