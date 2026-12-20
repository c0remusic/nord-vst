// The Wave 2 envelope ports (source/synth/w2_env.h) against the oracle's goldens
// (docs/research/data/wave2/env-amp.json, env-2.json, env-3.json; tools/wave2/w2_env.py): the
// level word of every pass from 2496 to 4499 (and, for the amp, the gain word; for the other two,
// the amount stage's output), key on at 2500, key off at 3700, at each case, word for word.
//
// Each case runs from the boot's first pass, so the sustain smoothing is checked from its boot
// state; its words come in as CC values, mapped back from the ARM's words. Three cases per ADSR
// envelope change the sustain at pass 3000 with the key held. A negative control runs each file's
// default case with the key on taken before the step of its pass, and must fail: a comparison
// that cannot fail proves nothing. A second runs the second envelope's inverted full amount with
// its amount open from boot, and must fail too: the gate until the first key on is seen.

#include "synth/w2_env.h"

#include <algorithm>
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

using Words = std::map<std::uint32_t, std::uint32_t>;

struct Case {
    std::string name;
    Words overrides, late;  // words before pass 0, before pass kChange
    std::vector<std::uint32_t> level, gain, out;  // gain: the amp's only; out: the other two's
};

// One golden file: which envelope, its control words, how many cases it must hold.
struct Envelope {
    const char* file;
    enum Kind { Amp, Second, Third } kind;
    std::uint32_t attack, decay, sustain, release, mode;  // sustain, mode 0: none
    std::uint32_t amount, invert, depthPos, depthNeg;     // 0: none
    std::uint32_t start;                                  // the key-on start flag; 0: none
    std::size_t cases;
};

const Envelope kEnvelopes[] = {
    {"env-amp.json", Envelope::Amp, 0xC1B22, 0xC1B23, 0xC1CF6, 0xC1B24, 0, 0, 0, 0, 0, 0xC20BA, 65},
    {"env-2.json", Envelope::Second, 0xC1B25, 0xC1B26, 0xC1CF7, 0xC1B27, 0, 0xC1CF9, 0xC1C0B, 0, 0, 0xC20BB, 67},
    {"env-3.json", Envelope::Third, 0xC1B28, 0xC1B29, 0, 0xC1B2A, 0xC1B34, 0xC1CF8, 0, 0xC1B1E, 0xC1B20, 0, 72},
};

// The settings of one envelope as CC values, and its amount stage's.
enum { kAttack, kDecay, kSustain, kRelease, kMode, kAmount, kInvert, kDepthPos, kDepthNeg, kFast, kStart, kSettings };

// The fast attack word (TRANSIENT, CC 81 >= 64 writes 1): every envelope's cases poke it; the key
// on reads it for the amp's attack only (listing 0x120706..0x12072B).
constexpr std::uint32_t kFastWord = 0xC1B31;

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

// The "address": "word" pairs of the object `key` inside [from, to), if it is there.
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

// The goldens' layout as w2_env.py writes it (json.dump, indent 1): each case opens on a line
// indented by two spaces; inside it, "level" (and "gain") strings, "overrides" and "late" objects.
std::vector<Case> load(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string s = ss.str();
    std::vector<Case> cases;
    std::size_t at = s.find("\"cases\"");
    while (at != std::string::npos) {
        const std::size_t open = s.find("\n  \"", at);
        if (open == std::string::npos) break;
        std::size_t p = open;
        Case c;
        c.name = quoted(s, p);
        const std::size_t end = s.find("\n  }", p);
        p = s.find("\"level\"", open) + 7;
        c.level = words(quoted(s, p));
        for (auto [key, into] : {std::pair{"\"gain\"", &c.gain}, std::pair{"\"out\"", &c.out}}) {
            p = s.find(key, open);
            if (p < end) {
                p += std::string(key).size();
                *into = words(quoted(s, p));
            }
        }
        c.overrides = object(s, "\"overrides\"", open, end);
        c.late = object(s, "\"late\"", open, end);
        cases.push_back(std::move(c));
        at = end;
    }
    return cases;
}

int timeCc(std::uint32_t word) { return (std::int32_t(word) >> 24) + 64; }

// The CC value whose sustain word is `word`, or -1.
int sustainCc(std::uint32_t word) {
    for (int v = 0; v < 128; ++v)
        if (sharc::w(w2::sustainWord(v)) == word) return v;
    return -1;
}

// The CC value (and invert) whose amount word is `word`, or -1.
int amountCc(Envelope::Kind kind, std::uint32_t word, int& invert) {
    for (int v = 0; v < 128; ++v)
        for (int inv = 0; inv < 2; ++inv) {
            const float f = kind == Envelope::Second ? w2::amount2Word(v, inv != 0) : w2::amount3Word(v);
            if (sharc::w(f) == word && (kind == Envelope::Second || inv == 0)) {
                invert = inv;
                return v;
            }
        }
    return -1;
}

// A depth word as its value, 0 or -1; 1 for any other word.
int depth(std::uint32_t word) { return word == 0 ? 0 : word == 0xBF800000u ? -1 : 1; }

// The settings after `w` (kMode: the mode word > 0; kInvert: the invert word's sign, which must
// agree with the amount word's); false if a word is not one of them.
bool apply(const Envelope& e, int cc[kSettings], const Words& w) {
    int invertWord = -1;
    for (const auto& [addr, word] : w) {
        if (addr == e.attack) cc[kAttack] = timeCc(word);
        else if (addr == e.decay) cc[kDecay] = timeCc(word);
        else if (e.sustain != 0 && addr == e.sustain) cc[kSustain] = sustainCc(word);
        else if (addr == e.release) cc[kRelease] = timeCc(word);
        else if (e.mode != 0 && addr == e.mode) cc[kMode] = std::int32_t(word) > 0;
        else if (e.amount != 0 && addr == e.amount) cc[kAmount] = amountCc(e.kind, word, cc[kInvert]);
        else if (e.invert != 0 && addr == e.invert) invertWord = word == 0x80000000u ? 1 : word == 0 ? 0 : 2;
        else if (e.depthPos != 0 && addr == e.depthPos) cc[kDepthPos] = depth(word);
        else if (e.depthNeg != 0 && addr == e.depthNeg) cc[kDepthNeg] = depth(word);
        else if (addr == kFastWord) cc[kFast] = std::int32_t(word) > 0;
        else if (e.start != 0 && addr == e.start) cc[kStart] = std::int32_t(word) > 0;
        else return false;
    }
    return cc[kSustain] >= 0 && cc[kAmount] >= 0 && (invertWord < 0 || invertWord == cc[kInvert]) &&
           cc[kDepthPos] <= 0 && cc[kDepthNeg] <= 0;
}

// How a run departs from the firmware's, for the negative controls.
enum class Spoil { None, KeyOnBeforeStep, AmountOpenAtBoot };

void setAmount(Envelope::Kind kind, w2::EnvAmount& amount, const int* cc) {
    if (kind == Envelope::Second) amount.set(w2::amount2Word(cc[kAmount], cc[kInvert] != 0), 0.0f, -1.0f);
    else amount.set(w2::amount3Word(cc[kAmount]), float(cc[kDepthPos]), float(cc[kDepthNeg]));
}

// The first pass whose level (gain, out) word differs, or -1; -2 if the case's words have no CC.
template <class Env, class Settings>
int firstDiff(const Envelope& e, const Case& c, Env env, Settings (*settings)(const int*), const int* before,
              const int* after, Spoil spoil) {
    w2::EnvAmount amount(e.kind == Envelope::Second && spoil != Spoil::AmountOpenAtBoot);
    env.set(settings(before));
    setAmount(e.kind, amount, before);
    const bool early = spoil == Spoil::KeyOnBeforeStep;
    for (int pass = 0; pass < kPasses; ++pass) {
        if (pass == kChange) {
            env.set(settings(after));
            setAmount(e.kind, amount, after);
        }
        if (pass == kOff) env.noteOff();
        if (early && pass == kOn) env.noteOn(), amount.noteOn();
        env.step();
        amount.step(env.levelRegister());
        if (!early && pass == kOn) env.noteOn(), amount.noteOn();
        if (pass < kFirst) continue;
        const std::size_t i = std::size_t(pass - kFirst);
        if (sharc::w(env.level()) != c.level.at(i)) return pass;
        if constexpr (requires { env.gain(); })
            if (!c.gain.empty() && sharc::w(env.gain()) != c.gain.at(i)) return pass;
        if (!c.out.empty() && sharc::w(amount.out()) != c.out.at(i)) return pass;
    }
    return -1;
}

w2::AdsrSettings adsr(const int* cc) {
    return {cc[kAttack], cc[kDecay], cc[kSustain], cc[kRelease], false, cc[kStart] != 0};
}
w2::AdsrSettings amp(const int* cc) {
    return {cc[kAttack], cc[kDecay], cc[kSustain], cc[kRelease], cc[kFast] != 0, cc[kStart] != 0};
}
w2::AdSettings ad(const int* cc) { return {cc[kAttack], cc[kDecay], cc[kMode] != 0}; }

int firstDiff(const Envelope& e, const Case& c, Spoil spoil) {
    // the boot's settings: amp and second 0 / 64 / 127 / 0, third 0 / 59 / - / 0; amount words 0
    // (second CC 0, third CC 64), no invert, depths 0
    int before[kSettings] = {0, e.kind == Envelope::Third ? 59 : 64, 127, 0, 0,
                             e.kind == Envelope::Third ? 64 : 0, 0, 0, 0, 0};
    if (!apply(e, before, c.overrides)) return -2;
    int after[kSettings];
    std::copy(before, before + kSettings, after);
    if (!apply(e, after, c.late)) return -2;
    switch (e.kind) {
        case Envelope::Amp: return firstDiff(e, c, w2::AdsrEnv(true), amp, before, after, spoil);
        case Envelope::Second: return firstDiff(e, c, w2::AdsrEnv(false), adsr, before, after, spoil);
        case Envelope::Third: return firstDiff(e, c, w2::AdEnv(), ad, before, after, spoil);
    }
    return -2;
}

}  // namespace

int main() {
    int failed = 0;
    for (const Envelope& e : kEnvelopes) {
        const std::vector<Case> cases = load(std::string(W2_ENV_DATA) + e.file);
        int bad = 0;
        for (const Case& c : cases) {
            const bool sized = c.level.size() == std::size_t(kPasses - kFirst) &&
                               (e.kind == Envelope::Amp ? c.gain : c.out).size() == c.level.size();
            const int at = sized ? firstDiff(e, c, Spoil::None) : -3;
            if (at == -3) std::printf("%s %-22s bad golden: %zu level words\n", e.file, c.name.c_str(), c.level.size());
            else if (at == -2) std::printf("%s %-22s a word with no CC value\n", e.file, c.name.c_str());
            else if (at >= 0) std::printf("%s %-22s FAIL at pass %d: want level %08x, %s %08x\n", e.file,
                                          c.name.c_str(), at, c.level[std::size_t(at - kFirst)],
                                          e.kind == Envelope::Amp ? "gain" : "out",
                                          (e.kind == Envelope::Amp ? c.gain : c.out)[std::size_t(at - kFirst)]);
            bad += at != -1;
        }
        std::printf("%s: %zu cases, %d failed\n", e.file, cases.size(), bad);
        if (cases.size() != e.cases) {
            std::printf("%s: expected %zu cases\n", e.file, e.cases);
            ++bad;
        }
        // Negative control: the key on taken one step early must be seen.
        const int control = cases.empty() ? -1 : firstDiff(e, cases.front(), Spoil::KeyOnBeforeStep);
        std::printf("%s: negative control (key on before its step): first diff at pass %d\n", e.file, control);
        if (control < 0) ++bad;
        if (e.kind == Envelope::Second) {
            // Negative control: the second envelope's amount open from boot must be seen.
            const auto it = std::find_if(cases.begin(), cases.end(),
                                         [](const Case& c) { return c.name == "invert,amount=127"; });
            const int gate = it == cases.end() ? -1 : firstDiff(e, *it, Spoil::AmountOpenAtBoot);
            std::printf("%s: negative control (amount open at boot): first diff at pass %d\n", e.file, gate);
            if (gate < 0) ++bad;
        }
        failed += bad;
    }
    return failed == 0 ? 0 : 1;
}
