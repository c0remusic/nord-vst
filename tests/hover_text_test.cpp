// The hover texts (HoverText.h) against the rack (RackLayout.h): every part has one, every text names
// parts that are there, none names a part twice, and the point a press hits names that part. The two
// displays have no text of their own: MENU's keys have theirs, and SYNTH's is its dials'. Each rule
// is checked against a known-bad table.

#include "../source/plugin/HoverText.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <set>
#include <span>
#include <string>
#include <vector>

namespace {

namespace h = nordvst::hover;
namespace r = nordvst::rack;

int failures = 0;

void check(bool ok, const std::string& what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

std::vector<std::string> parts() {
    std::vector<std::string> all;
    const auto add = [&](const char* kind, const auto& table) {
        for (const auto& p : table) all.push_back(std::string(kind) + p.id);
    };
    add("knob ", r::kKnobs), add("fader ", r::kFaders), add("ladder ", r::kLadders), add("dial ", r::kEncoders);
    add("key ", r::kButtons), add("lamp ", r::kLamps);
    for (const auto& a : r::kArrows) all.push_back("arrow " + h::arrowId(a));
    for (const auto& a : r::kKeyArrows) all.push_back(h::arrowId(a));
    for (int d = 1; d < int(h::Display::count); ++d) all.push_back(h::nameOf(h::Display(d)));
    return all;
}

struct Faults {
    std::vector<std::string> silent, unknown, twice;
    bool none() const { return silent.empty() && unknown.empty() && twice.empty(); }
};

Faults faults(std::span<const h::Text> texts, const std::vector<std::string>& rack) {
    std::map<std::string, int> named;
    for (const auto& t : texts)
        h::eachPart(t, [&](std::string_view p) { named[std::string(p)] += t.text.empty() ? 0 : 1; });
    Faults f;
    const std::set<std::string> there(rack.begin(), rack.end());
    for (const auto& p : there)
        if (const auto it = named.find(p); it == named.end() || it->second == 0) f.silent.push_back(p);
    for (const auto& [p, n] : named) {
        if (!there.contains(p)) f.unknown.push_back(p);
        if (n > 1) f.twice.push_back(p);
    }
    return f;
}

}  // namespace

int main() {
    std::printf("Hover texts\n");
    const auto rack = parts();
    check(std::set<std::string>(rack.begin(), rack.end()).size() == rack.size(), "a part's name is its own (" + std::to_string(rack.size()) + " parts)");
    const auto found = faults(h::kTexts, rack);
    for (const auto& p : found.silent) std::printf("        no text: %s\n", p.c_str());
    for (const auto& p : found.unknown) std::printf("        no such part: %s\n", p.c_str());
    for (const auto& p : found.twice) std::printf("        two texts: %s\n", p.c_str());
    check(found.none(), "every part has one text, and every text its parts");

    // known-bad: a text gone, one that names a part the rack does not have, and one a part already has
    std::vector<h::Text> bad(std::begin(h::kTexts), std::end(h::kTexts));
    const auto last = bad.back();
    bad.pop_back();
    check(faults(bad, rack).silent.size() == 1, "known-bad: a part without a text is seen");
    bad.push_back(last), bad.push_back({"lamp layer/ROTARY", "x"});
    check(faults(bad, rack).unknown == std::vector<std::string>{"lamp layer/ROTARY"}, "known-bad: a text without a part is seen");
    bad.back() = {"lamp synth/MONO", "x"};
    check(faults(bad, rack).twice == std::vector<std::string>{"lamp synth/MONO"}, "known-bad: a part with two texts is seen");

    // a part whose text is "X : pas encore disponible", which the no-entry cursor marks, does nothing: a function
    // built since needs its text. And a key that does nothing says so
    for (const auto& b : r::kButtons) {
        const bool unbuilt = h::unbuilt(h::textOf(std::string("key ") + b.id));
        check(unbuilt == (b.action == r::Button::none), std::string("key ") + b.id + (unbuilt ? ": not built, and does nothing" : ": built"));
    }
    int marked = 0;
    const auto idle = [&](float x, float y, const std::string& name) {
        if (!h::unbuilt(h::textOf(name))) return;
        ++marked;
        const auto t = r::hit(x, y, [](std::string_view) { return 0.0f; }, nordvst::panel::Focus("synth"));
        check(t.drag.empty() && t.edits.empty() && t.command == r::Command::none, name + ": not built, and does nothing");
    };
    for (const auto& a : r::kArrows) idle(a.x, a.y, "arrow " + h::arrowId(a));
    for (const auto& l : r::kLamps) idle(l.x, l.y, std::string("lamp ") + l.id);
    check(marked > 0, "lamps and arrows not built: " + std::to_string(marked));
    check(!h::unbuilt(h::textOf("key menu/WHEEL")) && !h::unbuilt(h::textOf("key synth/PATTERN")), "a key that works, though its text says what is missing, is built");

    // the point a press hits names its part, in the middle of each
    const r::Values zero = [](std::string_view) { return 0.0f; };
    const nordvst::panel::Focus focus("synth");
    int off = 0;
    const auto names = [&](float x, float y, const std::string& name) {
        const auto p = h::partAt(x, y, zero, focus);
        const bool ok = p.name == name && p.x0 <= x && x <= p.x1 && p.y0 <= y && y <= p.y1;
        if (!ok) ++off, std::printf("        at %s: %s\n", name.c_str(), p.name.c_str());
    };
    for (const auto& k : r::kKnobs) names(k.x, k.y, std::string("knob ") + k.id);
    for (const auto& f : r::kFaders) names(f.x, f.bottom, std::string("fader ") + f.id), names(f.x, f.top, std::string("fader ") + f.id);
    for (const auto& l : r::kLadders) names(l.x[0], l.y[0], std::string("ladder ") + l.id);
    for (const auto& e : r::kEncoders) names(e.x, e.y, std::string("dial ") + e.id);
    for (const auto& b : r::kButtons) names((b.x0 + b.x1) / 2, (b.y0 + b.y1) / 2, std::string("key ") + b.id);
    for (const auto& a : r::kArrows) names(a.x, a.y, "arrow " + h::arrowId(a));
    for (const auto& a : r::kKeyArrows) names(a.x, a.y, h::arrowId(a));
    for (const auto& l : r::kLamps) {
        names(l.x, l.y, std::string("lamp ") + l.id);
        if (l.label[2] > 0.0f) names((l.label[0] + l.label[2]) / 2, (l.label[1] + l.label[3]) / 2, std::string("lamp ") + l.id);
    }
    check(off == 0, "the middle of each part names it");
    check(h::partAt(5.0f, 5.0f, zero, focus).name.empty() && h::textOf("").empty(), "the bare panel says nothing");

    // a control a Morph moves: its name, cut from its text, its value, each source's end, its value now
    {
        namespace p = nordvst::panel;
        const auto said = [](const char* control, const std::string& param, const p::Morph& m) {
            return h::morphText(h::textOf(control), param, [](std::string_view) { return 0.0f; }, m);
        };
        const auto text = [&](float place) { return r::textAt("synth.a.filter.freq", [](std::string_view) { return 0.0f; }, place); };
        const p::Morph wheel{0.5f, {0.25f}, {0.5f}};
        const auto one = said("knob synth/FREQ", "synth.a.filter.freq", wheel);
        check(one == "FREQ : réglé à " + text(0.5f) + ". La molette le mène à " + text(0.75f) + " ; en ce moment, " + text(0.625f) + ". Aftertouch et pédale : pas de Morph.", one);
        const auto two = said("knob synth/FREQ", "synth.a.filter.freq", {0.5f, {0.0f, 0.25f, -0.25f}, {1.0f, 0.0f, 1.0f}});
        check(two == "FREQ : réglé à " + text(0.5f) + ". L'aftertouch le mène à " + text(0.75f) + ", la pédale à " + text(0.25f) + " ; en ce moment, " + text(0.25f) + ". Molette : pas de Morph.", two);
        const auto level = said("fader piano/A", "piano.a.level", wheel);
        check(level.starts_with("Volume de la couche A du piano : réglé à "), level);
        std::size_t most = 0;
        int parts = 0;
        std::string odd;
        const auto all = [&](float x, float y, const std::string& control) {
            const auto part = h::partAt(x, y, zero, focus);
            const auto words = said(part.control.c_str(), part.param, {0.5f, {0.3f, 0.4f, -0.4f}, {1.0f, 1.0f, 1.0f}});
            ++parts, most = std::max(most, words.size());
            if (part.control != control || words.find("à .") != std::string::npos || words.find("à ,") != std::string::npos || words.find(" : réglé à ") > 32) odd += words + "; ";
        };
        for (const auto& l : r::kLamps)
            if (l.kind == r::Lamp::morph)
                for (const auto& k : r::kKnobs)
                    if (k.param != nullptr && k.param == std::string_view(l.param)) all(l.x, l.y, std::string("knob ") + k.id), all(k.x, k.y, std::string("knob ") + k.id);
        for (const auto& f : r::kFaders) all(f.x, f.bottom, std::string("fader ") + f.id);
        check(parts == 43 && odd.empty(), std::to_string(parts) + " knobs, lamps and faders say their Morph's: " + odd);
        check(most <= 230, "and as short as a text: " + std::to_string(most) + " bytes");
    }

    std::size_t longest = 0;
    for (const auto& t : h::kTexts) longest = std::max(longest, t.text.size());
    check(longest <= 230, "a text is short: the longest is " + std::to_string(longest) + " bytes");
    return failures == 0 ? 0 : 1;
}
