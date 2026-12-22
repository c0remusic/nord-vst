// The Wave 2 oscillator port (source/synth/w2_osc.h) against the oracle's goldens
// (docs/research/data/wave2/osc.json; tools/wave2/w2_osc.py): the eight samples the channel routine
// writes and the four phase words, every pass from 2496 to 4499, at each case, word for word.
//
// Each case runs the third envelope (w2::AdEnv), its amount stage (w2::EnvAmount), the pitch
// (w2::Pitch) and the oscillator from the boot's first pass; the oscillator starts at pass 17,
// skips the key on's pass, and reads the pitch increment of the same pass. Negative controls,
// which must fail: the increment of the previous pass, the key on's pass not skipped, and the
// oscillator started one pass late. The "wave0," cases repeat them with the words of a bank 0
// wave 0 panel edit (ticket 31): the sine routine 0x120B1D and four key-on start-level flags,
// which the oscillator does not read.

#include "synth/oscillator.h"
#include "synth/w2_bank0.h"
#include "synth/w2_bank1.h"
#include "synth/w2_control.h"
#include "synth/w2_env.h"
#include "synth/w2_osc.h"
#include "synth/w2_pitch.h"
#include "synth/w2_routine.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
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
// The control block's modulation words (ticket 95; w2_osc.py's CTRL_ENV, LFO_DEPTH, LFO_IN).
constexpr std::uint32_t kEnvDepth = 0xC1CF4, kDepthPos = 0xC1B1E, kDepthNeg = 0xC1B20, kLfoDepth = 0xC1CF2,
                        kLfoIn = 0xC0140;

using Words = std::map<std::uint32_t, std::uint32_t>;

struct Case {
    std::string name;
    int note = 60;
    Words overrides, late;
    std::string out, phase;  // hex, 64 and 32 digits per pass; "-" where the routine does not run
    std::string noise;       // 0x121AEF: DM(0xC3A6A..0xC3A6B) as channel 0's call finds it, 16 digits a pass
    std::string stack;       // 0x12176B: its phases DM(0xC26E2..+16) at the end of pass kFirst - 1 and of the last pass
    std::string pink;        // 0x121B47: its rows DM(0xC28E2..+20), counter DM(0xC23C7..+2) and DC blocker DM(0xC2682..+4) at the end of pass kFirst - 1
    std::string smooth;      // 0x121C68: its smoothed draws DM(0xC23BD..+2) at the end of pass kFirst - 1
    std::string fm;          // the FM routines: their phases DM(0xC26F2..0xC2701), 16 words a pass from kFirst
    std::string shape;       // 0x121105: DM(0xC23CB..0xC23CE), 32 digits a pass; 0x1214CF: DM(0xC23BB..0xC23BC), 16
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
        c.phase = field(s, "\"phase\"", open);
        if (s.find("\"shape\"", open) < end) c.shape = field(s, "\"shape\"", open);
        if (s.find("\"noise\"", open) < end) c.noise = field(s, "\"noise\"", open);
        if (s.find("\"pink\"", open) < end) c.pink = field(s, "\"pink\"", open);
        if (s.find("\"stack\"", open) < end) c.stack = field(s, "\"stack\"", open);
        if (s.find("\"smooth\"", open) < end) c.smooth = field(s, "\"smooth\"", open);
        if (s.find("\"fm\"", open) < end) c.fm = field(s, "\"fm\"", open);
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
    std::uint32_t amount = 0, tune = 0, route = 0, base = 0xBF000000u;
    std::uint32_t envDepth = 0, depthPos = 0, depthNeg = 0, lfoDepth = 0, lfo = 0;
    w2::OscWords osc;   // channel 0's oscillator words (w2_bank0.h)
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
        else if (addr == 0xC1CF0) s.base = word;
        else if (addr == kEnvDepth) s.envDepth = word;
        else if (addr == kDepthPos) s.depthPos = word;
        else if (addr == kDepthNeg) s.depthNeg = word;
        else if (addr == kLfoDepth) s.lfoDepth = word;
        else if (addr == kLfoIn) s.lfo = word;
        else if (addr >= 0xC1DBC && addr <= 0xC1E1F) continue;  // channels 1 and 2's records
        else if (addr == 0xC20BA || addr == 0xC20BB) continue;  // no effect on channel 0 (run)
        // DM(0xC212E..0xC2169): the key-on offsets of channel 0's other entries (DM(0xC1214) = 0; run)
        else if (addr >= 0xC212E && addr <= 0xC2169) continue;
        else if (!s.osc.set(addr, word)) return false;
    }
    return true;
}

std::string hex(std::uint32_t w) {
    char b[9];
    std::snprintf(b, sizeof b, "%08x", w);
    return b;
}

enum class Spoil { None, PreviousIncrement, KeyOnPassRuns, LateStart, SawCore, NoKeyReset, NoShapeControl, NoNoiseSeed,
                   BootRecord, NoModulation, ShapeForControl, NoKeyOffset, FmPair, NoPitchSum, KeyOffsetKept };

// The first pass whose samples or phases differ, or -1; -2 if a case word is not modelled.
int firstDiff(const Case& c, Spoil spoil) {
    Settings before, after;
    if (!apply(before, c.overrides)) return -2;
    after = before;
    if (!apply(after, c.late)) return -2;
    w2::AdEnv env;
    w2::EnvAmount amount(false);
    w2::Pitch pitch;
    w2::Oscillator osc;
    w2::Control control;
    float lfo = 0, loaded = 0;  // the exchange block's word DM(0xC0140); DM(0xC2282), its load
    const auto set = [&](const Settings& s) {
        env.set(s.env);
        amount.set(sharc::f(s.amount), sharc::f(s.depthPos), sharc::f(s.depthNeg));
        pitch.set(s.tune, s.route);
        pitch.setKeyOffset(spoil == Spoil::KeyOffsetKept || s.osc.pitchKeyOffset);
        w2::OscWords words = s.osc;
        if (spoil == Spoil::SawCore) words.routine = w2::Oscillator::Routine::Saw;
        if (spoil == Spoil::NoKeyReset) words.keyReset[0][0] = words.keyReset[0][1] = false;
        if (spoil == Spoil::NoKeyOffset) std::fill(std::begin(words.keyOffset), std::end(words.keyOffset), 0u);
        if (spoil == Spoil::FmPair) words.routine = w2::Oscillator::Routine::Fm;
        if (spoil == Spoil::BootRecord) words.record = {};
        words.applyTo(osc);
        control.setBase(s.base);
        control.setDepths(s.lfoDepth, s.envDepth);
        lfo = sharc::f(s.lfo);
    };
    set(before);
    float previous = 0;
    const int start = spoil == Spoil::LateStart ? kStart + 1 : kStart;
    for (int pass = 0; pass < kPasses; ++pass) {
        if (pass == kChange) set(after);
        if (pass == kOff) env.noteOff();
        const float increment = pitch.step(amount.out());
        // 0x121105 reads the modulation routine's words of this pass (stored before it runs).
        // The control block runs from the boot's first pass, before the oscillator.
        // Its terms (ticket 95): the LFO's value and the third envelope's output, both of the pass
        // before (0x1266B3 loads DM(0xC2282) later in the pass).
        if (spoil == Spoil::NoModulation) control.step();
        else control.step(loaded, amount.out());
        loaded = lfo;
        for (int l = 0; l < 2; ++l) {
            if (spoil == Spoil::NoShapeControl) osc.setShapeInputs(l, 0.0f, 0.0f);
            else if (spoil == Spoil::ShapeForControl) osc.setShapeInputs(l, control.shape(), 0.0f);
            else osc.setControl(l, control.control(), control.shape(), control.second());
        }
        if (!c.shape.empty() && pass >= kFirst) {
            const std::size_t n = c.shape.size() / std::size_t(kPasses - kFirst);  // 32 (DM(0xC23CB..CE)), or 16 (DM(0xC23BB..BC))
            const std::string cb = hex(sharc::w(control.shape())), cd = hex(sharc::w(control.second())),
                              bb = hex(sharc::w(control.control()));
            const std::string want = n == 32 ? cb + cb + cd + cd : bb + bb;
            if (spoil == Spoil::None && c.shape.compare(n * std::size_t(pass - kFirst), n, want) != 0) return pass;
        }
        // The noise state is shared by the sixteen channels; the case gives channel 0's at its call.
        if (!c.pink.empty() && pass == kFirst && spoil != Spoil::NoNoiseSeed)
            for (int l = 0; l < 2; ++l) {
                const auto word = [&](int i) { return std::uint32_t(std::stoul(c.pink.substr(8 * std::size_t(i), 8), nullptr, 16)); };
                float rows[10];
                for (int r = 0; r < 10; ++r) rows[r] = std::bit_cast<float>(word(2 * r + l));
                osc.setPink(l, word(20 + l), rows);
                osc.setDcState(l, std::bit_cast<float>(word(22 + l)), std::bit_cast<float>(word(24 + l)));
            }
        if (!c.smooth.empty() && pass == kFirst && spoil != Spoil::NoNoiseSeed)
            for (int l = 0; l < 2; ++l)
                osc.setSmooth(l, std::bit_cast<float>(std::uint32_t(std::stoul(c.smooth.substr(8 * std::size_t(l), 8), nullptr, 16))));
        if (!c.noise.empty() && pass >= kFirst && spoil != Spoil::NoNoiseSeed)
            for (int l = 0; l < 2; ++l)
                osc.setNoise(l, std::uint32_t(std::stoul(c.noise.substr(16 * std::size_t(pass - kFirst) + 8 * std::size_t(l), 8), nullptr, 16)));
        for (int l = 0; l < 2; ++l) osc.setPitchSum(l, spoil == Spoil::NoPitchSum ? 0 : pitch.sum());
        if (pass >= start && (pass != kOn || spoil == Spoil::KeyOnPassRuns))
            osc.step(spoil == Spoil::PreviousIncrement ? previous : increment);
        previous = increment;
        env.step();
        amount.step(env.levelRegister());
        if (pass == kOn) env.noteOn(), amount.noteOn(), pitch.noteOn(c.note), osc.noteOn();
        if (!c.stack.empty() && (pass == kFirst - 1 || pass == kPasses - 1)) {
            std::string got;
            for (int o = 0; o < 8; ++o)
                for (int l = 0; l < 2; ++l) got += hex(osc.stackPhase(o, l));
            if (got != c.stack.substr(pass == kFirst - 1 ? 0 : 128, 128)) return pass;
        }
        if (!c.fm.empty() && pass >= kFirst) {  // the FM phases, DM(0xC26F2..0xC2701), every pass
            std::string got;
            for (int s = 0; s < 8; ++s)
                for (int l = 0; l < 2; ++l) got += hex(osc.fmPhase(s, l));
            if (got != c.fm.substr(128 * std::size_t(pass - kFirst), 128)) return pass;
        }
        if (pass < kFirst) continue;
        const std::size_t i = std::size_t(pass - kFirst);
        std::string ph;
        for (int o = 0; o < 2; ++o)
            for (int l = 0; l < 2; ++l) ph += hex(osc.phase(o, l));
        if (ph != c.phase.substr(32 * i, 32)) return pass;
        const std::string want = c.out.substr(64 * i, 64);
        if (want[0] == '-') continue;
        std::string got;
        for (int l = 0; l < 2; ++l)
            for (int k = 0; k < 4; ++k) got += hex(sharc::w(osc.samples()[l][k]));
        if (got != want) return pass;
    }
    return -1;
}

}  // namespace

int main(int argc, char** argv) {
    std::ifstream in(std::string(W2_OSC_DATA) + "osc.json", std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    const std::vector<Case> cases = load(ss.str());
    int bad = 0;
    for (const Case& c : cases) {
        const bool sized = c.out.size() == std::size_t(64 * (kPasses - kFirst)) &&
                           c.phase.size() == std::size_t(32 * (kPasses - kFirst));
        const int at = sized ? firstDiff(c, Spoil::None) : -3;
        if (at == -3) std::printf("%-40s bad golden\n", c.name.c_str());
        else if (at == -2) std::printf("%-40s a word not modelled\n", c.name.c_str());
        else if (at >= 0 && at < kFirst) std::printf("%-40s FAIL at pass %d: stack phases\n", c.name.c_str(), at);
        else if (at >= 0) std::printf("%-40s FAIL at pass %d: want %s %s\n", c.name.c_str(), at,
                                      c.out.substr(64 * std::size_t(at - kFirst), 64).c_str(),
                                      c.phase.substr(32 * std::size_t(at - kFirst), 32).c_str());
        bad += at != -1;
    }
    std::printf("osc.json: %zu cases, %d failed\n", cases.size(), bad);
    if (cases.size() != 1324) {
        std::printf("osc.json: expected 1324 cases\n");
        ++bad;
    }
    const auto control = [&](const char* name, Spoil spoil, const char* what) {
        int at = -1;
        for (const Case& c : cases)
            if (c.name == name) at = firstDiff(c, spoil);
        std::printf("negative control (%s): first diff at pass %d\n", what, at);
        bad += at < 0;
    };
    control("pitch,hold,amount=127", Spoil::PreviousIncrement, "previous pass's increment");
    control("default", Spoil::KeyOnPassRuns, "key on's pass runs");
    control("default", Spoil::LateStart, "started one pass late");
    control("wave0,default", Spoil::SawCore, "sine case on the saw routine");
    control("reset,lane1", Spoil::NoKeyReset, "key-on phase reset ignored");
    control("wave1,default", Spoil::SawCore, "triangle case on the saw routine");
    control("wave3,default", Spoil::SawCore, "pulse case on the saw routine");
    control("wave6,default", Spoil::SawCore, "silent case on the saw routine");
    control("wave7,default", Spoil::SawCore, "parabolic case on the saw routine");
    control("wave7,base=0.25", Spoil::NoShapeControl, "shape word left at 0");
    control("wave8,default", Spoil::SawCore, "saw pair case on the saw routine");
    control("wave8,base=0.25", Spoil::NoShapeControl, "saw pair, shape word left at 0");
    control("wave9,default", Spoil::SawCore, "shaped pulse case on the saw routine");
    control("wave9,base=0.25", Spoil::NoShapeControl, "shaped pulse, shape word left at 0");
    control("wave10,default", Spoil::SawCore, "squeezed sine case on the saw routine");
    control("wave10,base=0.25", Spoil::NoShapeControl, "squeezed sine, shape word left at 0");
    control("wave19,default", Spoil::SawCore, "windowed sine case on the saw routine");
    control("wave19,base=0.25", Spoil::NoShapeControl, "windowed sine, shape word left at 0");
    control("wave20,default", Spoil::SawCore, "windowed triangle case on the saw routine");
    control("wave20,base=0.25", Spoil::NoShapeControl, "windowed triangle, shape word left at 0");
    control("wave21,default", Spoil::SawCore, "sync saw case on the saw routine");
    control("wave21,base=0.25", Spoil::NoShapeControl, "sync saw, shape word left at 0");
    control("wave22,default", Spoil::SawCore, "sync pulse case on the saw routine");
    control("wave22,base=0.25", Spoil::NoShapeControl, "sync pulse, shape word left at 0");
    control("wave25,default", Spoil::SawCore, "sync pulse saw case on the saw routine");
    control("wave25,base=0.25", Spoil::NoShapeControl, "sync pulse saw, shape word left at 0");
    control("wave26,default", Spoil::SawCore, "sync pulse pair case on the saw routine");
    control("wave26,base=0.25", Spoil::NoShapeControl, "sync pulse pair, shape word left at 0");
    control("wave27,default", Spoil::SawCore, "sync pulse fade case on the saw routine");
    control("wave27,base=0.25", Spoil::NoShapeControl, "sync pulse fade, shape word left at 0");
    control("wave28,default", Spoil::SawCore, "pole sine case on the saw routine");
    control("wave28,base=0.25", Spoil::NoShapeControl, "pole sine, shape word left at 0");
    control("wave29,default", Spoil::SawCore, "pole sine double case on the saw routine");
    control("wave29,base=0.25", Spoil::NoShapeControl, "pole sine double, shape word left at 0");
    control("wave30,default", Spoil::SawCore, "warped sine case on the saw routine");
    control("wave30,base=0.25", Spoil::NoShapeControl, "warped sine, shape word left at 0");
    control("wave31,default", Spoil::SawCore, "half warped sine case on the saw routine");
    control("wave31,base=0.25", Spoil::NoShapeControl, "half warped sine, shape word left at 0");
    control("wave33,default", Spoil::SawCore, "bumped warped sine case on the saw routine");
    control("wave33,base=0.25", Spoil::NoShapeControl, "bumped warped sine, shape word left at 0");
    control("wave34,default", Spoil::SawCore, "folded sine case on the saw routine");
    control("wave34,base=0.25", Spoil::NoShapeControl, "folded sine, shape word left at 0");
    control("wave35,default", Spoil::SawCore, "clipped sine case on the saw routine");
    control("wave35,base=0.25", Spoil::NoShapeControl, "clipped sine, shape word left at 0");
    control("wave36,default", Spoil::SawCore, "parabola sum case on the saw routine");
    control("wave36,base=0.25", Spoil::NoShapeControl, "parabola sum, shape word left at 0");
    control("wave37,default", Spoil::SawCore, "gated sine case on the saw routine");
    control("wave37,base=0.25", Spoil::NoShapeControl, "gated sine, shape word left at 0");
    control("wave38,default", Spoil::SawCore, "white noise case on the saw routine");
    control("wave38,default", Spoil::NoNoiseSeed, "white noise on its own state, not channel 0's");
    control("wave39,default", Spoil::SawCore, "pink noise case on the saw routine");
    control("wave39,default", Spoil::NoNoiseSeed, "pink noise on its own state and rows");
    control("wave43,default", Spoil::SawCore, "smoothed noise case on the saw routine");
    control("wave43,default", Spoil::NoNoiseSeed, "smoothed noise on its own state, from 0");
    control("wave13,default", Spoil::SawCore, "saw trio case on the saw routine");
    control("wave13,base=0.25", Spoil::NoShapeControl, "saw trio, shape word left at 0");
    control("wave7,env=127", Spoil::NoModulation, "parabolic, the envelope not on the control block");
    control("wave9,lfo", Spoil::NoModulation, "shaped pulse, the LFO not on the control block");
    control("wave8,env=127", Spoil::NoModulation, "saw pair, the envelope not on the control block");
    control("wave8,env=127", Spoil::ShapeForControl, "saw pair reading DM(0xC23CB), not DM(0xC23BB)");
    control("wave7,env=127", Spoil::ShapeForControl, "parabolic without the second word");
    control("wave18,default", Spoil::SawCore, "saw ensemble case on the saw routine");
    control("wave18,base=0.25", Spoil::NoShapeControl, "saw ensemble, shape word left at 0");
    int duals = 0;
    // dualRecord is the record of each dual case, the ARM's words (wave2-port ticket 89)
    for (int m = 1; m <= 3; ++m) {
        const std::string name = "dual" + std::to_string(m) + ",default";
        for (const Case& c : cases) {
            if (c.name != name) continue;
            Settings s;
            apply(s, c.overrides);
            const auto same = [&](int mode) {
                const auto r = w2::dualRecord(mode);
                return std::memcmp(&r, &s.osc.record, sizeof r) == 0;
            };
            const bool ok = same(m) && !same(0) && !same(m % 3 + 1);
            std::printf("  %-4s dualRecord(%d) is the %s record, and no other mode's\n", ok ? "ok" : "FAIL", m, name.c_str());
            bad += !ok;
            ++duals;
        }
    }
    bad += duals != 3;
    control("dual1,default", Spoil::BootRecord, "dual mode 1, the boot's record");
    control("dual3,default", Spoil::BootRecord, "dual mode 3, the boot's record");
    control("wave40,default", Spoil::SawCore, "square ensemble case on the saw routine");
    control("fm0,default", Spoil::SawCore, "fm case on the saw routine");
    control("fm70,default", Spoil::FmPair, "fm chain case on the fm pair routine");
    control("fm63,default", Spoil::NoKeyOffset, "fm, the key on's phase offsets dropped");
    control("fm0,default", Spoil::KeyOffsetKept, "fm, the pitch's key offset kept");
    control("fm300,note=36", Spoil::NoPitchSum, "fm, the rows read at key 0");
    control("fm0,base=0.8", Spoil::NoShapeControl, "fm, control word left at 0");
    // w2::FmBank is the content file's words (ticket 96): each FM golden's wave, its overrides, and not the
    // next wave's. Skipped without content/wave2/fm_words.bin (never committed).
    if (argc < 2 || !std::filesystem::exists(argv[1])) {
        std::printf("FmBank: SKIP, no fm_words.bin\n");
    } else {
        const w2::FmBank bank1 = w2::loadFmBank(argv[1]);
        const auto same = [](const w2::OscWords& a, const w2::OscWords& b) {
            return a.routine == b.routine && a.pitchKeyOffset == b.pitchKeyOffset && a.fmRows == b.fmRows
                   && std::memcmp(a.fm, b.fm, sizeof a.fm) == 0 && std::memcmp(a.keyReset, b.keyReset, sizeof a.keyReset) == 0
                   && std::memcmp(a.keyOffset, b.keyOffset, sizeof a.keyOffset) == 0
                   && std::memcmp(&a.record, &b.record, sizeof a.record) == 0 && a.width == b.width;
        };
        int held = 0, wrong = 0;
        for (const Case& c : cases) {
            if (!bank1.available() || !c.name.starts_with("fm") || !c.name.ends_with(",default")) continue;
            const int n = std::stoi(c.name.substr(2)), first = n - n % w2::kFmObjectWaves;
            Settings s;
            // and not another wave's of its object (its first's, or the second's for the first)
            const bool ok = apply(s, c.overrides) && same(bank1.waves[std::size_t(n)], s.osc)
                            && !same(bank1.waves[std::size_t(n == first ? first + 1 : first)], s.osc);
            if (!ok) std::printf("  FAIL FmBank wave %d is not the %s words, or is another wave's too\n", n, c.name.c_str());
            ++held, wrong += !ok;
        }
        // each object's distinct waves (w2_bank1.h): the ratio word is FM-H's partial or FM-I's semitones,
        // and the places past them hold the last one's words
        int lawOff = 0, repeatOff = 0;
        for (int o = 0; bank1.available() && o < w2::kFmCategories; ++o) {
            const int harmonic = o < nordvst::synth::fm::kCategories, count = nordvst::synth::fm::kWaves[harmonic ? 0 : 1];
            for (int w = 0; w < w2::kFmObjectWaves; ++w) {
                const w2::OscWords& words = bank1.waves[std::size_t(o * w2::kFmObjectWaves + w)];
                if (w >= count) {
                    repeatOff += !same(words, bank1.waves[std::size_t(o * w2::kFmObjectWaves + count - 1)]);
                    continue;
                }
                const double ratio = harmonic ? (w == 0 ? 0.5 : double(w)) : 0.5 * std::exp2(w / 12.0);
                lawOff += std::fabs(double(words.fm[0]) / ratio - 1.0) > 1e-6;
            }
        }
        std::printf("FmBank: %s; %d waves held to their golden, %d wrong; ratios off the law %d, places past "
                    "an object's waves not its last's %d\n",
                    bank1.available() ? "read" : bank1.error.c_str(), held, wrong, lawOff, repeatOff);
        bad += wrong + (held != 14) + lawOff + repeatOff;
    }
    // The names and categories W2 ANALOG and W2 FM show are the Wave 2's own sound list's (2.2.85,
    // tools/wave2/w2_browse.py), every wave of it and no other; a record's columns are the tool's.
    {
        namespace sy = nordvst::synth;
        std::ifstream list(std::string(W2_OSC_DATA) + "browse.txt");
        int analog = 0, fm = 0, wrong = 0;
        for (std::string line; std::getline(list, line);) {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
            const int wave = std::stoi(line.substr(18, 3));
            std::string group = line.substr(23, 12);
            group.erase(group.find_last_not_of(' ') + 1);
            int selected = -1;
            std::string shown;
            if (line.starts_with("Analog")) {
                const auto at = std::ranges::find(sy::kW2Analog, wave);
                if (at != std::end(sy::kW2Analog)) selected = sy::kFirstW2 + int(at - std::begin(sy::kW2Analog));
                shown = (group == "Basic" || group == "Misc" ? "" : group + " ") + line.substr(36);
                ++analog;
            } else if (line.starts_with("FM")) {
                const int object = wave / w2::kFmObjectWaves;
                selected = sy::selectedWave(sy::kTypeW2, sy::kW2FmCat + object, wave % w2::kFmObjectWaves);
                if (sy::w2FmWave(selected) != wave) selected = -1;
                shown = group;
                ++fm;
            } else {
                continue;
            }
            const auto names = selected < 0 ? sy::WaveNames{} : sy::waveNames(selected);
            const bool ok = selected >= 0 && shown == (line.starts_with("FM") ? names.category : names.wave);
            if (!ok) std::printf("  FAIL the Wave 2 lists \"%s\", the display names it otherwise\n", line.c_str());
            wrong += !ok;
        }
        std::printf("sound list: %d Analog and %d FM waves, %d named otherwise\n", analog, fm, wrong);
        bad += wrong + (analog != sy::kW2AnalogWaves) + (fm != sy::kFmWaves);
    }
    // w2::bank0Wave is each wave's words of the ARM's run (wave2-port ticket 93): the golden's overrides
    // where there is one, and the catalog's routine (w2_routine.h) for every wave
    {
        const auto same = [](const w2::OscWords& a, const w2::OscWords& b) {
            return a.routine == b.routine && a.width == b.width && std::memcmp(&a.record, &b.record, sizeof a.record) == 0
                   && std::memcmp(a.multiple, b.multiple, sizeof a.multiple) == 0
                   && std::memcmp(a.keyReset, b.keyReset, sizeof a.keyReset) == 0;
        };
        int golden = 0, wrong = 0, catalog = 0;
        for (int wave = 0; wave < w2::kBank0Waves; ++wave) {
            w2::OscWords words, next, fromCatalog;
            const bool known = w2::bank0Wave(wave, words);
            w2::bank0Wave((wave + 1) % w2::kBank0Waves, next);
            catalog += known && fromCatalog.set(0xC1B0A, w2::kOscRoutine[w2::kBank0Type[wave]]) && fromCatalog.routine == words.routine;
            for (const Case& c : cases) {
                if (c.name != "wave" + std::to_string(wave) + ",default") continue;
                Settings s;
                const bool ok = apply(s, c.overrides) && same(words, s.osc) && !same(next, s.osc);
                if (!ok) std::printf("  FAIL bank0Wave(%d) is not the %s words, or is the next wave's too\n", wave, c.name.c_str());
                ++golden, wrong += !ok;
            }
        }
        std::printf("bank0Wave: %d of %d waves held to their golden, %d wrong; %d of %d on the catalog's routine\n", golden,
                    w2::kBank0Waves, wrong, catalog, w2::kBank0Waves);
        bad += wrong + (golden != w2::kBank0Waves - 6) + (catalog != w2::kBank0Waves);
        // 11, 12, 32: no golden; 41, 42, 44: theirs are w2_ensemble's
        w2::OscWords none;
        bad += w2::bank0Wave(w2::kBank0Waves, none) || w2::bank0Wave(-1, none);
    }
    // OSC CTRL's word (ticket 85's five run words)
    {
        int off = 0;
        for (const auto& [v, word] : {std::pair{0, 0xBF000000u}, {32, 0xBE7DFBF8u}, {64, 0x3B810200u}, {100, 0x3E93264Cu},
                                      {127, 0x3F000000u}})
            off += w2::Control::baseWord(v) != word;
        std::printf("Control::baseWord: %d of 5 run words off\n", off);
        bad += off;
    }
    return bad == 0 ? 0 : 1;
}
