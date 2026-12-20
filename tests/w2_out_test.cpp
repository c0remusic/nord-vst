// The Wave 2 output block of channel 0 and the bus reader (source/synth/w2_out.h) against the
// oracle's goldens (docs/research/data/wave2/out.json; tools/wave2/w2_out.py): the bus
// DM(0xC11D4..0xC11DB) and the frame DM(0xC0050..0xC0057) at the end of every pass from 2496 to
// 4499, at each case, word for word; and the shaper table as the image leaves it and the frame
// gain at the key on's pass (w2::Fade's; 1 there: the boot's fade ends at pass 250).
//
// Each case runs the whole channel from the boot's first pass: the three envelopes with their
// amount stages, the pitch, the cutoff, the control block, the oscillator, the filter, the
// output block and the fade with the boot's routine words (every pass, also the key on's, where the filter does not run and the block reads
// its samples of the pass before). Negative controls, which must fail: the amp level of the
// previous pass, and the filter's samples of the previous pass. (The gate open from pass 0 and
// the block skipped on the key on's pass do not show: the amp level is 0 there.) And for the
// frame: the bus of the previous pass.

#include "synth/w2_control.h"
#include "synth/w2_env.h"
#include "synth/w2_fade.h"
#include "synth/w2_filter.h"
#include "synth/w2_osc.h"
#include "synth/w2_out.h"
#include "synth/w2_pitch.h"

#include <array>
#include <bit>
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
constexpr std::uint32_t kAmpAttack = 0xC1B22, kAmpRelease = 0xC1B24;

using Words = std::map<std::uint32_t, std::uint32_t>;

struct Case {
    std::string name;
    int note = 60;
    Words overrides, late;
    std::string out, frames;  // hex, 64 digits per pass from kFirst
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
        c.frames = field(s, "\"frames\"", open);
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
    w2::AdsrSettings amp;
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
        else if (addr == kAmpAttack) s.amp.attack = timeCc(word);
        else if (addr == kAmpRelease) s.amp.release = timeCc(word);
        else return false;
    }
    return true;
}

std::string hex(std::uint32_t w) {
    char b[9];
    std::snprintf(b, sizeof b, "%08x", w);
    return b;
}

enum class Spoil { None, PreviousAmp, PreviousSamples, PreviousBus };

std::uint32_t gainAtOn = 0;  // w2::Fade's gain at kOn, the pass out.json's "gain" is read at

// The first pass whose bus words differ, or -1; -2 if a case word is not modelled.
int firstDiff(const Case& c, Spoil spoil) {
    Settings before, after;
    if (!apply(before, c.overrides)) return -2;
    after = before;
    if (!apply(after, c.late)) return -2;
    w2::AdEnv env3;
    w2::EnvAmount amount3(false);
    w2::AdsrEnv env2(false);
    w2::EnvAmount amount2(true);
    w2::Pitch pitch;
    w2::Cutoff cutoff;
    w2::Control control;
    w2::Oscillator osc;
    w2::Filter filter;
    w2::AdsrEnv amp(true);
    w2::Output output;
    w2::Fade fade;  // the state at the end of pass 0
    const auto set = [&](const Settings& s) {
        env3.set(s.env);
        amount3.set(sharc::f(s.amount), 0.0f, 0.0f);
        env2.set(w2::AdsrSettings{});  // the boot's times and sustain
        amp.set(s.amp);
        amount2.set(sharc::f(s.amount2), 0.0f, -1.0f);
        pitch.set(s.tune, s.route);
        cutoff.set(s.cutoff);
        control.set(s.res);
    };
    set(before);
    float gate = 0.0f;
    w2::Filter::Samples last{};
    w2::Output::Samples lastBus{};
    for (int pass = 0; pass < kPasses; ++pass) {
        if (pass == kChange) set(after);
        if (pass == kOff) env3.noteOff(), env2.noteOff(), amp.noteOff();
        const float increment = pitch.step(amount3.out());
        const std::uint32_t cut = sharc::w(cutoff.step(amount2.out()));
        const std::uint32_t position = control.step();
        if (pass >= kStart && pass != kOn) filter.step(osc.step(increment), {cut, cut, position, position});
        env3.step();
        amount3.step(env3.levelRegister());
        env2.step();
        amount2.step(env2.levelRegister());
        const float ampBefore = amp.level();
        amp.step();
        if (pass == kOn) gate = 1.0f;  // DM(0xC16E8), from the key on's pass
        if (pass > 0) fade.step(w2::Fade::kBoot.pending);  // DM(0xC1B0A..0xC1B0B), the boot's
        if (pass == kOn) gainAtOn = fade.state().gain[0];
        output.step(spoil == Spoil::PreviousSamples ? last : filter.samples(),
                    spoil == Spoil::PreviousAmp ? ampBefore : amp.level(), gate);
        last = filter.samples();
        if (pass == kOn) env3.noteOn(), amount3.noteOn(), env2.noteOn(), amount2.noteOn(), amp.noteOn(), pitch.noteOn(c.note);
        if (pass == kOn) filter.noteOn();
        if (pass < kFirst) continue;
        const w2::Output::Samples frame =
            w2::Output::frame(spoil == Spoil::PreviousBus ? lastBus : output.samples(), fade.gain());
        lastBus = output.samples();
        std::string got, gotFrame;  // in address order: DM(0xC11D4 + 2k + lane), DM(0xC0050 + 2k + lane)
        for (int k = 0; k < 4; ++k)
            for (int l = 0; l < 2; ++l) got += hex(sharc::w(output.samples()[l][k])), gotFrame += hex(sharc::w(frame[l][k]));
        const std::size_t at = 64 * std::size_t(pass - kFirst);
        if (got != c.out.substr(at, 64) || gotFrame != c.frames.substr(at, 64)) return pass;
    }
    return -1;
}

template <std::size_t N>
std::string tableHex(const std::uint32_t (&t)[N]) {
    std::string s;
    for (std::uint32_t v : t) s += hex(v);
    return s;
}

}  // namespace

int main() {
    std::ifstream in(std::string(W2_OUT_DATA) + "out.json", std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string json = ss.str();
    int bad = 0;
    // the top-level keys (the "capture" object names them too)
    const bool shaper = tableHex(w2::kShaperBits) == field(json, "\n \"shaper\": ", 0);
    std::printf("shaper table %s\n", shaper ? "equal" : "DIFFERS");
    bad += !shaper;
    const std::vector<Case> cases = load(json);
    int failed = 0;
    for (const Case& c : cases) {
        const std::size_t n = 64 * std::size_t(kPasses - kFirst);
        const int at = c.out.size() == n && c.frames.size() == n ? firstDiff(c, Spoil::None) : -3;
        if (at == -3) std::printf("%-40s bad golden\n", c.name.c_str());
        else if (at == -2) std::printf("%-40s a word not modelled\n", c.name.c_str());
        else if (at >= 0) std::printf("%-40s FAIL at pass %d: want %s\n", c.name.c_str(), at,
                                      c.out.substr(64 * std::size_t(at - kFirst), 64).c_str());
        failed += at != -1;
    }
    std::printf("out.json: %zu cases, %d failed\n", cases.size(), failed);
    const bool gain = hex(gainAtOn) == field(json, "\n \"gain\": ", 0);
    std::printf("frame gain at the key on's pass %s\n", gain ? "equal" : "DIFFERS");
    bad += !gain;
    bad += failed;
    if (cases.size() != 21) {
        std::printf("out.json: expected 21 cases\n");
        ++bad;
    }
    const auto control = [&](const char* name, Spoil spoil, const char* what) {
        int at = -1;
        for (const Case& c : cases)
            if (c.name == name) at = firstDiff(c, spoil);
        std::printf("negative control (%s): first diff at pass %d\n", what, at);
        bad += at < 0;
    };
    control("default", Spoil::PreviousAmp, "previous pass's amp level");
    control("default", Spoil::PreviousSamples, "filter samples of the previous pass");
    control("default", Spoil::PreviousBus, "frame from the previous pass's bus");
    return bad == 0 ? 0 : 1;
}
