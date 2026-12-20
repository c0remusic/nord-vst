// The Wave 2 pitch port (source/synth/w2_pitch.h) against the oracle's goldens
// (docs/research/data/wave2/pitch.json; tools/wave2/w2_pitch.py): the clipped pitch sum and the
// oscillator increment of every pass from 2496 to 4499, at each case, word for word.
//
// Each case runs the third envelope (w2::AdEnv), its amount stage (w2::EnvAmount) and the pitch
// from the boot's first pass, the pitch reading the envelope's output of the previous pass. The
// embedded table is checked against the golden's. Two negative controls must fail: the full-amount
// pitch case with the envelope's output of the same pass, and note 72 with the key's term taken
// before the step of its pass.

#include "synth/w2_env.h"
#include "synth/w2_pitch.h"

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

constexpr int kFirst = 2496, kOn = 2500, kChange = 3000, kOff = 3700, kPasses = 4500;
constexpr std::uint32_t kRoute = 0xC1CEE, kAmount = 0xC1CF8, kHold = 0xC1B34, kAttack = 0xC1B28, kDecay = 0xC1B29,
                        kTune = 0xC1CEA;

using Words = std::map<std::uint32_t, std::uint32_t>;

struct Case {
    std::string name;
    int note = 60;
    Words overrides, late;
    std::vector<std::uint32_t> sum, pitch;
};

std::string quoted(const std::string& s, std::size_t& at) {
    const std::size_t a = s.find('"', at), b = s.find('"', a + 1);
    at = b + 1;
    return s.substr(a + 1, b - a - 1);
}

std::vector<std::uint32_t> words(const std::string& hex) {
    std::vector<std::uint32_t> out;
    for (std::size_t i = 0; i + 8 <= hex.size(); i += 8) out.push_back(std::stoul(hex.substr(i, 8), nullptr, 16));
    return out;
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

// The goldens' layout as w2_pitch.py writes it (json.dump, indent 1).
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
        c.sum = words(field(s, "\"sum\"", open));
        c.pitch = words(field(s, "\"pitch\"", open));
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
    std::uint32_t amount = 0, tune = 0, route = 0;  // ARM words (the boot's: all 0)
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
        else return false;
    }
    return true;
}

enum class Spoil { None, SamePassOutput, KeyBeforeStep };

// The first pass whose sum or increment differs, or -1; -2 if a case word is not modelled.
int firstDiff(const Case& c, Spoil spoil) {
    Settings before, after;
    if (!apply(before, c.overrides)) return -2;
    after = before;
    if (!apply(after, c.late)) return -2;
    w2::AdEnv env;
    w2::EnvAmount amount(false);
    w2::Pitch pitch;
    const auto set = [&](const Settings& s) {
        env.set(s.env);
        amount.set(sharc::f(s.amount), 0.0f, 0.0f);  // the pitch target's offset depths: 0 / 0
        pitch.set(s.tune, s.route);
    };
    set(before);
    for (int pass = 0; pass < kPasses; ++pass) {
        if (pass == kChange) set(after);
        if (pass == kOff) env.noteOff();
        if (spoil == Spoil::KeyBeforeStep && pass == kOn) pitch.noteOn(c.note);
        if (spoil != Spoil::SamePassOutput) pitch.step(amount.out());
        env.step();
        amount.step(env.levelRegister());
        if (spoil == Spoil::SamePassOutput) pitch.step(amount.out());
        if (pass == kOn) {
            env.noteOn(), amount.noteOn();
            if (spoil != Spoil::KeyBeforeStep) pitch.noteOn(c.note);
        }
        if (pass < kFirst) continue;
        const std::size_t i = std::size_t(pass - kFirst);
        if (std::uint32_t(pitch.sum()) != c.sum.at(i) || sharc::w(pitch.increment()) != c.pitch.at(i)) return pass;
    }
    return -1;
}

}  // namespace

int main() {
    std::ifstream in(std::string(W2_PITCH_DATA) + "pitch.json", std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string s = ss.str();
    int failed = 0;

    // the top-level "table" (indent 1), not the one inside "capture"
    const std::vector<std::uint32_t> table = words(field(s, "\"table\"", s.find("\n \"table\"")));
    int tableBad = table.size() == 354 ? 0 : 1;
    for (std::size_t i = 0; i < table.size() && i < 354; ++i) tableBad += table[i] != w2::kPitchTableBits[i];
    std::printf("table: %zu words, %d differ\n", table.size(), tableBad);
    failed += tableBad;

    const std::vector<Case> cases = load(s);
    int bad = 0;
    for (const Case& c : cases) {
        const bool sized = c.sum.size() == std::size_t(kPasses - kFirst) && c.pitch.size() == c.sum.size();
        const int at = sized ? firstDiff(c, Spoil::None) : -3;
        if (at == -3) std::printf("%-40s bad golden\n", c.name.c_str());
        else if (at == -2) std::printf("%-40s a word not modelled\n", c.name.c_str());
        else if (at >= 0) std::printf("%-40s FAIL at pass %d: want sum %08x pitch %08x\n", c.name.c_str(), at,
                                      c.sum[std::size_t(at - kFirst)], c.pitch[std::size_t(at - kFirst)]);
        bad += at != -1;
    }
    std::printf("pitch.json: %zu cases, %d failed\n", cases.size(), bad);
    if (cases.size() != 34) {
        std::printf("pitch.json: expected 34 cases\n");
        ++bad;
    }
    // Negative controls: the envelope's output of the same pass (full-amount pitch case), and the key
    // term taken before the step of its pass (a note other than 60, whose key term is the boot's).
    const auto control = [&](const char* name, Spoil spoil, const char* what) {
        int at = -1;
        for (const Case& c : cases)
            if (c.name == name) at = firstDiff(c, spoil);
        std::printf("negative control (%s): first diff at pass %d\n", what, at);
        bad += at < 0;
    };
    control("pitch,hold,amount=127", Spoil::SamePassOutput, "same-pass envelope output");
    control("note=72", Spoil::KeyBeforeStep, "key before its step");
    failed += bad;
    return failed == 0 ? 0 : 1;
}
