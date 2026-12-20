// SKIP ATK (SmpFastAtk 0xE8) and the key-on start flags (wave2-port ticket 67): the flags the ARM
// writes to DM(0xC20BA) / DM(0xC20BB) after each panel edit (docs/research/data/wave2/skip.json,
// tools/wave2/w2_skip.py; CC 13 = kOscBank, CC 12 = kOscWave, CC 14 = SKIP ATK, raw), against
// RoutineWords::keyOnStartFlag and skipField (source/synth/w2_routine.h) driven by a model of the
// panel's stored values: an edit that changes its value commits the oscillator, and the commit
// writes the flag; bank and SKIP ATK edits also set the SKIP ATK field (message 5).
//
// Two negative controls must fail: the flag as SKIP ATK in bank 4 alone (no type), and the field
// as SKIP ATK alone (no bank). A comparison that cannot fail proves nothing.

#include "synth/w2_routine.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace w2 = nordvst::synth::w2;
using RW = w2::RoutineWords;

namespace {

struct Case {
    std::string name;
    std::vector<std::string> midi;
    std::vector<int> flags;  // per event, both words' value (equal in every golden), or -1: none
};

// The cases of skip.json: their MIDI strings and, per event, the flag pair (-2: the pair differs).
std::vector<Case> load(const std::string& path) {
    std::ifstream f(path);
    std::stringstream ss;
    ss << f.rdbuf();
    const std::string s = ss.str();
    std::vector<Case> out;
    std::size_t at = s.find("\"cases\"");
    while ((at = s.find("\"midi\"", at)) != std::string::npos) {
        Case c;
        const std::size_t open = s.rfind('{', at);
        const std::size_t nameEnd = s.rfind('"', open), nameStart = s.rfind('"', nameEnd - 1);
        c.name = s.substr(nameStart + 1, nameEnd - nameStart - 1);
        const std::size_t close = s.find(']', at);
        for (std::size_t q = s.find('"', s.find('[', at)); q < close; q = s.find('"', q + 1)) {
            const std::size_t e = s.find('"', q + 1);
            c.midi.push_back(s.substr(q + 1, e - q - 1));
            q = e;
        }
        at = s.find("\"flags\"", close);
        const std::size_t end = std::min(s.find('"', at + 8), s.size());
        std::vector<int> tokens;
        for (std::size_t i = at + 8; i < end; ++i) {
            if (s.compare(i, 4, "null") == 0) tokens.push_back(-1), i += 3;
            else if (s[i] >= '0' && s[i] <= '9') tokens.push_back(s[i] - '0');
        }
        for (std::size_t i = 0; i + 1 < tokens.size(); i += 2)
            c.flags.push_back(tokens[i] == tokens[i + 1] ? tokens[i] : -2);
        out.push_back(c);
        at = end;
    }
    return out;
}

enum class Spoil { None, NoType, NoBank };

// The model's flag per event (-1: no write).
std::vector<int> model(const Case& c, Spoil spoil) {
    int bank = -1, wave = -1, skip = -1;
    bool field = false;
    RW::OscType type{2, 0};
    std::vector<int> out;
    const auto flag = [&] {
        if (spoil == Spoil::NoType) return int(!RW::skipField(bank < 0 ? 0 : bank, skip));
        return int(RW::keyOnStartFlag(type, field));
    };
    const auto setField = [&] {
        field = spoil == Spoil::NoBank ? skip == 1 : RW::skipField(bank < 0 ? 0 : bank, skip);
    };
    for (const std::string& m : c.midi) {
        const int status = std::stoi(m.substr(0, 2), nullptr, 16), cc = std::stoi(m.substr(2, 2), nullptr, 16);
        const int value = std::stoi(m.substr(4, 2), nullptr, 16);
        int* held = status != 0xB0 ? nullptr : cc == 13 ? &bank : cc == 12 ? &wave : cc == 14 ? &skip : nullptr;
        if (held == nullptr || *held == value || (cc == 13 && value > 4)) {
            out.push_back(-1);
            continue;
        }
        *held = value;
        if (cc != 14) type = RW::oscType(bank < 0 ? 0 : bank, wave < 0 ? 2 : wave, type);
        if (cc != 12) setField();
        out.push_back(flag());
    }
    return out;
}

int failures(const Case& c, Spoil spoil) {
    const std::vector<int> got = model(c, spoil);
    int bad = got.size() == c.flags.size() ? 0 : 1;
    for (std::size_t i = 0; i < got.size() && i < c.flags.size(); ++i) bad += got[i] != c.flags[i];
    return bad;
}

}  // namespace

int main() {
    const std::vector<Case> cases = load(std::string(W2_SKIP_DATA) + "skip.json");
    int failed = cases.size() == 3 ? 0 : 1, events = 0, noType = 0, noBank = 0;
    for (const Case& c : cases) {
        const int bad = failures(c, Spoil::None);
        events += int(c.flags.size());
        noType += failures(c, Spoil::NoType), noBank += failures(c, Spoil::NoBank);
        std::printf("%-7s %zu events, %d differ\n", c.name.c_str(), c.flags.size(), bad);
        failed += bad;
    }
    std::printf("%zu cases, %d events; negative controls: no type %d differ, no bank %d differ\n", cases.size(),
                events, noType, noBank);
    if (noType == 0 || noBank == 0) {
        std::printf("FAIL: a negative control passed\n");
        ++failed;
    }
    return failed == 0 ? 0 : 1;
}
