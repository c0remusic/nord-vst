// The Wave 2 routine words (source/synth/w2_routine.h) against the ARM's own writes
// (docs/research/data/wave2/routine.json; tools/wave2/w2_routine.py): at each case, the boot's
// writes to the eight routine words in order, then every write of the case's MIDI events, each
// with its event.
//
// Every write is the port's, from the case's MIDI alone (RoutineWords::cc): which events rebuild,
// the slot, the types, the words. Negative control, which must fail: the events replayed without
// the boot (the counts and types start over).

#include "synth/w2_routine.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

namespace w2 = nordvst::synth::w2;

struct Logged {
    int event;
    std::uint32_t address, word;
};

struct Case {
    std::string name;
    std::vector<std::string> midi;  // hex messages; event k is midi[k - 1]
    std::vector<Logged> writes;
};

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
        std::stringstream m(field(s, "\"midi\"", at));
        for (std::string msg; m >> msg;) c.midi.push_back(msg);
        std::stringstream w(field(s, "\"writes\"", at));
        for (std::string item; std::getline(w, item, ',');) {
            const std::size_t a = item.find(':'), b = item.find(':', a + 1);
            c.writes.push_back({std::stoi(item.substr(0, a)), std::uint32_t(std::stoul(item.substr(a + 1, b - a - 1), nullptr, 16)),
                                std::uint32_t(std::stoul(item.substr(b + 1), nullptr, 16))});
        }
        out.push_back(c);
    }
    return out;
}

// The number of words that differ; prints the first.
int check(const Case& c, bool boot) {
    w2::RoutineWords port;
    std::vector<w2::RoutineWords::Write> got;
    std::size_t i = 0;
    if (boot) got = port.boot();
    for (; i < c.writes.size() && c.writes[i].event == 0; ++i) {}
    int bad = 0;
    const auto compare = [&](const w2::RoutineWords::Write& g, const Logged& want) {
        if (g.address == want.address && g.word == want.word) return;
        if (!bad) std::printf("%-12s event %d: got DM(%#x) = %08x, want DM(%#x) = %08x\n", c.name.c_str(), want.event,
                              g.address, g.word, want.address, want.word);
        ++bad;
    };
    if (boot) {
        if (got.size() != i) {
            std::printf("%-12s boot: %zu writes, want %zu\n", c.name.c_str(), got.size(), i);
            ++bad;
        }
        for (std::size_t k = 0; k < got.size() && k < i; ++k) compare(got[k], c.writes[k]);
    }
    for (int e = 1; e <= int(c.midi.size()); ++e) {
        const std::string& m = c.midi[e - 1];
        if (m.substr(0, 2) != "b0") continue;
        for (const auto& g : port.cc(std::stoi(m.substr(2, 2), nullptr, 16), std::stoi(m.substr(4), nullptr, 16))) {
            if (i >= c.writes.size() || c.writes[i].event != e) {
                if (!bad) std::printf("%-12s event %d: the port writes DM(%#x) = %08x, the ARM nothing\n", c.name.c_str(), e,
                                      g.address, g.word);
                ++bad;
                continue;
            }
            compare(g, c.writes[i++]);
        }
        for (; i < c.writes.size() && c.writes[i].event == e; ++i) {
            if (!bad) std::printf("%-12s event %d: the ARM writes DM(%#x) = %08x, the port nothing\n", c.name.c_str(), e,
                                  c.writes[i].address, c.writes[i].word);
            ++bad;
        }
    }
    if (i != c.writes.size()) ++bad;
    return bad;
}

}  // namespace

// A panel case (panel.json, tickets 28, 29): CC 13 / 12 / 14 carry kOscBank / kOscWave /
// kOscDualMode. Every write is the port's (RoutineWords::panel), held write for write.
int checkPanel(const Case& c) {
    w2::RoutineWords port;
    const auto boot = port.boot();
    std::size_t i = boot.size();
    int bad = 0;
    for (int e = 1; e <= int(c.midi.size()); ++e) {
        const std::string& m = c.midi[e - 1];
        const int v = std::stoi(m.substr(4), nullptr, 16);
        std::vector<w2::RoutineWords::Write> got;
        if (m.substr(0, 4) == "b00d") got = port.panel(w2::RoutineWords::Panel::Bank, v);
        else if (m.substr(0, 4) == "b00c") got = port.panel(w2::RoutineWords::Panel::Wave, v);
        else if (m.substr(0, 4) == "b00e") got = port.panel(w2::RoutineWords::Panel::DualMode, v);
        else if (m.substr(0, 2) == "b0") got = port.cc(std::stoi(m.substr(2, 2), nullptr, 16), v);
        std::size_t n = 0;
        for (; i + n < c.writes.size() && c.writes[i + n].event == e; ++n) {}
        for (std::size_t k = 0; k < std::max(n, got.size()); ++k) {
            const bool ok = k < n && k < got.size() && got[k].address == c.writes[i + k].address && got[k].word == c.writes[i + k].word;
            if (ok) continue;
            if (!bad) {
                std::printf("%-12s event %d write %zu: got ", c.name.c_str(), e, k);
                if (k < got.size()) std::printf("DM(%#x) = %08x", got[k].address, got[k].word); else std::printf("nothing");
                std::printf(", want ");
                if (k < n) std::printf("DM(%#x) = %08x\n", c.writes[i + k].address, c.writes[i + k].word); else std::printf("nothing\n");
            }
            ++bad;
        }
        i += n;
    }
    return bad + (i != c.writes.size());
}

std::string slurp(const char* name) {
    std::ifstream f(std::string(W2_ROUTINE_DATA) + name, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

int main() {
    const std::vector<Case> cases = load(slurp("routine.json"));
    int bad = 0, rebuilds = 0;
    for (const Case& c : cases) {
        int n = 0;
        for (const Logged& w : c.writes) n += w.event > 0;
        rebuilds += n / 2;
        const int diff = check(c, true);
        std::printf("%-12s %zu writes, %d rebuilds: %s\n", c.name.c_str(), c.writes.size(), n / 2, diff ? "FAIL" : "ok");
        bad += diff != 0;
    }
    if (cases.size() != 9) {
        std::printf("routine.json: expected 9 cases\n");
        ++bad;
    }
    int control = 0;
    for (const Case& c : cases) control += check(c, false) != 0;
    std::printf("negative control (no boot): %d of %zu cases fail\n", control, cases.size());
    bad += control != int(cases.size());
    std::printf("%d rebuilds in all\n", rebuilds);
    const std::vector<Case> panel = load(slurp("panel.json"));
    for (const Case& c : panel) {
        const int diff = checkPanel(c);
        std::printf("%-12s %zu writes (panel): %s\n", c.name.c_str(), c.writes.size(), diff ? "FAIL" : "ok");
        bad += diff != 0;
    }
    if (panel.size() != 11) {
        std::printf("panel.json: expected 11 cases\n");
        ++bad;
    }
    return bad == 0 ? 0 : 1;
}
