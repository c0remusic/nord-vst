// The Wave 2 fade (source/synth/w2_fade.h) against the oracle's goldens
// (docs/research/data/wave2/fade.json; tools/wave2/w2_fade.py): the twelve state words
// DM(0xC19B4..0xC19BF) at the end of every pass from 1 to 899, at each case, word for word, from
// the state of pass 0; and the constants the port carries.
//
// Each case writes channel 0's routine words DM(0xC1B0A) / DM(0xC1B0B) at a pass. Negative
// controls, which must fail: the levels not swapped (each lane's gain its own level squared), and
// no broadcast (each lane keeps its own level and counter when the other's goes below 0).

#include "synth/w2_fade.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

namespace w2 = nordvst::synth::w2;

constexpr int kPasses = 900;
constexpr std::uint32_t kWordX = 0xC1B0A;

struct Write {
    int pass;
    std::uint32_t address, word;
};

struct Case {
    std::string name;
    std::vector<Write> writes;
    std::string state;
};

// The string value after `key` from `at` on.
std::string field(const std::string& s, const std::string& key, std::size_t at) {
    const std::size_t k = s.find(key, at);
    if (k == std::string::npos) return {};
    const std::size_t a = s.find('"', k + key.size()), b = s.find('"', a + 1);
    return s.substr(a + 1, b - a - 1);
}

std::vector<Case> load(const std::string& s) {
    std::vector<Case> out;
    std::size_t at = s.find("\"cases\": {") + 9;
    while ((at = s.find("\": {", at + 1)) != std::string::npos) {
        Case c;
        const std::size_t q = s.rfind('"', at - 1);
        c.name = s.substr(q + 1, at - q - 1);
        std::stringstream w(field(s, "\"writes\"", at));
        for (std::string item; std::getline(w, item, ',');) {
            const std::size_t a = item.find(':'), b = item.find(':', a + 1);
            c.writes.push_back({std::stoi(item.substr(0, a)), std::uint32_t(std::stoul(item.substr(a + 1, b - a - 1), nullptr, 16)),
                                std::uint32_t(std::stoul(item.substr(b + 1), nullptr, 16))});
        }
        c.state = field(s, "\"state\"", at);
        out.push_back(c);
    }
    return out;
}

std::string hex(std::uint32_t w) {
    char b[9];
    std::snprintf(b, sizeof b, "%08x", w);
    return b;
}

std::string words(const w2::Fade::State& s) {
    std::string h;
    for (const auto* f : {&s.running, &s.pending, &s.gain, &s.level, &s.counter, &s.step})
        h += hex((*f)[0]) + hex((*f)[1]);
    return h;
}

enum class Spoil { None, NoSwap, NoBroadcast };

// A copy of w2::Fade::step with one change, for the negative controls.
struct Spoiled {
    w2::Fade::State s = w2::Fade::kBoot;
    Spoil spoil;
    void step(const std::array<std::uint32_t, 2>& in) {
        using nordvst::synth::adr_detail::round32;
        using nordvst::synth::adr_detail::storeF32;
        std::array<std::int32_t, 2> c;
        std::array<double, 2> f4;
        std::array<bool, 2> lt, lt2;
        for (int p = 0; p < 2; ++p) {
            c[p] = std::int32_t(s.counter[p]) + 1;
            const double f5 = std::bit_cast<float>(s.step[p]);
            f4[p] = round32(std::bit_cast<float>(s.level[p]) + (in[p] != s.running[p] ? -f5 : f5));
            lt[p] = f4[p] < 0.0;
        }
        if (spoil == Spoil::NoBroadcast) {
            for (int p = 0; p < 2; ++p)
                if (lt[p]) f4[p] = 0.0;
        } else if (lt[0] || lt[1]) {
            if (lt[0]) f4[0] = 0.0;
            f4[0] = f4[1] = storeF32(f4[0]);
        }
        for (int p = 0; p < 2; ++p) {
            lt2[p] = lt[p] && std::int32_t(in[p]) < 0;
            if (lt2[p]) s.step[p] = 0, s.pending[p] = in[p], s.running[p] = w2::Fade::kBootWord[p];
        }
        if (spoil == Spoil::NoBroadcast) {
            for (int p = 0; p < 2; ++p)
                if (lt2[p]) c[p] = -16;
        } else if (lt2[0] || lt2[1]) {
            if (lt2[0]) c[0] = -16;
            c[1] = c[0];
        }
        for (int p = 0; p < 2; ++p) {
            f4[p] = std::clamp(f4[p], -1.0, 1.0);
            if (c[p] == 0) s.running[p] = s.pending[p];
            if (c[p] >= 16) s.step[p] = w2::Fade::kUp;
            s.level[p] = std::bit_cast<std::uint32_t>(storeF32(f4[p]));
            s.counter[p] = std::uint32_t(std::clamp(c[p], -16, 16));
        }
        for (int p = 0; p < 2; ++p)
            s.gain[p] = std::bit_cast<std::uint32_t>(storeF32(round32(f4[p] * f4[spoil == Spoil::NoSwap ? p : 1 - p])));
    }
};

// The first pass whose state differs, or -1.
int firstDiff(const Case& c, Spoil spoil) {
    w2::Fade fade;
    Spoiled spoiled{w2::Fade::kBoot, spoil};
    std::array<std::uint32_t, 2> in = w2::Fade::kBoot.pending;  // the boot's routine words
    if (words(fade.state()) != c.state.substr(0, 96)) return 0;
    for (int pass = 1; pass < kPasses; ++pass) {
        for (const Write& w : c.writes)
            if (w.pass == pass) in[w.address == kWordX ? 0 : 1] = w.word;
        if (spoil == Spoil::None) fade.step(in);
        else spoiled.step(in);
        const std::string got = words(spoil == Spoil::None ? fade.state() : spoiled.s);
        if (got != c.state.substr(96 * std::size_t(pass), 96)) return pass;
    }
    return -1;
}

}  // namespace

int main() {
    std::ifstream f(std::string(W2_FADE_DATA) + "fade.json", std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    const std::string json = ss.str();
    int bad = 0;
    const std::string want = hex(w2::Fade::kUp) + hex(w2::Fade::kUp) + hex(w2::Fade::kBootWord[0]) + hex(w2::Fade::kBootWord[1]);
    const bool constants = field(json, "\n \"constants\": ", 0).substr(0, 32) == want;
    std::printf("constants %s\n", constants ? "equal" : "DIFFER");
    bad += !constants;
    const std::vector<Case> cases = load(json);
    int failed = 0;
    for (const Case& c : cases) {
        const int at = c.state.size() == std::size_t(96 * kPasses) ? firstDiff(c, Spoil::None) : -3;
        if (at == -3) std::printf("%-24s bad golden\n", c.name.c_str());
        else if (at >= 0) std::printf("%-24s FAIL at pass %d: want %s\n", c.name.c_str(), at, c.state.substr(96 * std::size_t(at), 96).c_str());
        failed += at != -1;
    }
    std::printf("fade.json: %zu cases, %d failed\n", cases.size(), failed);
    bad += failed;
    if (cases.size() != 7) {
        std::printf("fade.json: expected 7 cases\n");
        ++bad;
    }
    const auto control = [&](const char* name, Spoil spoil, const char* what) {
        int at = -1;
        for (const Case& c : cases)
            if (c.name == name) at = firstDiff(c, spoil);
        std::printf("negative control (%s): first diff at pass %d\n", what, at);
        bad += at < 0;
    };
    control("swap", Spoil::NoSwap, "levels not swapped");
    control("pey word", Spoil::NoBroadcast, "no broadcast");
    return bad == 0 ? 0 : 1;
}
