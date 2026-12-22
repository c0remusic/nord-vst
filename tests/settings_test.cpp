// The settings page (nord-plugin ticket 25): its values and their steps (Settings.h), the sostenuto
// pedal (Pedals.h), and its screens on the MENU display's dots (SettingsScreen.h): nothing drawn past the
// edges or on its own ink, each part inside the box a click hits.

#include "../source/plugin/Pedals.h"
#include "../source/plugin/SettingsScreen.h"

#include <cstdio>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace s = nordvst::settings;
namespace ol = nordvst::oled;

int failures = 0;
void check(bool ok, const std::string& what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

ol::SettingsView viewOf(s::Page page, int row, const s::Project& p, const s::Global& g, const std::string& folder) {
    return ol::settingsView(page, row, false, p, g, folder, {"Nord VST 0.1.0", "Build 9ea77fe+", "Stage 4 OS v1.66", "Wave 2 OS v1.24"});
}

bool inside(const ol::Box& inner, const ol::Box& outer) {
    return inner.x0 >= outer.x0 && inner.x1 <= outer.x1 && inner.y0 >= outer.y0 && inner.y1 <= outer.y1;
}

}  // namespace

int main() {
    std::printf("values\n");
    {
        check(s::heard(0, 1) && s::heard(0, 16), "a layer on All hears every channel");
        check(s::heard(5, 5) && !s::heard(5, 4) && !s::heard(5, 6), "a layer on channel 5 hears 5 alone");
        const s::Global g;
        check(g.left == s::Role::unaCorda && g.middle == s::Role::sostenuto && s::kPedalControllers == std::array{67, 66},
              "the Triple Pedal's defaults: Una Corda on CC 67, Sostenuto on CC 66");

        s::Project p;
        s::Global h;
        for (int i = 0; i < 40; ++i) s::step(s::Page::midi, 2, 1, p, h);
        check(p.channel[2] == 16, "MIDI steps stop at channel 16");
        for (int i = 0; i < 40; ++i) s::step(s::Page::midi, 2, -1, p, h);
        check(p.channel[2] == 0, "and back at All");
        check(p.channel[0] == 0 && p.channel[1] == 0 && p.channel[3] == 0 && p.channel[4] == 0, "a row moves its own layer alone");
        s::step(s::Page::output, 4, 1, p, h);
        check(p.apart[4] && !p.apart[3], "OUTPUT: Synth C on its own output");
        s::step(s::Page::output, 4, -1, p, h);
        check(!p.apart[4], "and back on Main");
        for (int i = 0; i < 9; ++i) s::step(s::Page::pedal, 1, 1, p, h);
        check(h.middle == s::Role::off && h.left == s::Role::unaCorda, "PEDAL steps stop at Off, on their own pedal");
        for (int i = 0; i < 9; ++i) s::step(s::Page::system, s::kWindow, 1, p, h);
        check(h.scale == int(s::kScales.size()) - 1, "the window stops at its largest");
        check(!s::step(s::Page::system, s::kFolder, 1, p, h) && !s::step(s::Page::about, 0, 1, p, h),
              "the sound folder and ABOUT have no steps");
        check(s::rowValue(s::Page::midi, 0, {}, {}, "") == "All" && s::rowValue(s::Page::output, 0, {}, {}, "") == "Main"
                  && s::rowValue(s::Page::system, s::kWindow, {}, {}, "") == "100 %",
              "the defaults read All, Main and 100 %");
        s::Project apart;
        apart.apart[1] = true;
        check(s::rowValue(s::Page::output, 1, apart, {}, "") == "Separate" && s::rowName(s::Page::system, s::kFolder) == "Folder",
              "OUTPUT reads Separate, SYSTEM's folder Folder");
        check(s::scope(s::Page::midi) == "Project" && s::scope(s::Page::output) == "Project" && s::scope(s::Page::pedal) == "Global"
                  && s::scope(s::Page::system) == "Global" && s::scope(s::Page::about).empty(),
              "MIDI and OUTPUT reach the project, PEDAL and SYSTEM every instance");
    }

    std::printf("sostenuto\n");
    {
        nordvst::pedals::Sostenuto sos;
        std::vector<std::pair<int, int>> ups;
        const auto up = [&](int c, int k) { ups.emplace_back(c, k); };
        check(!sos.keyUp(1, 60), "pedal up: a key-up goes through");
        sos.keyDown(1, 60);
        sos.keyDown(2, 60);
        sos.press();
        sos.keyDown(1, 64);   // after the press: not held
        check(sos.keyUp(1, 60) && sos.keyUp(2, 60), "the keys down at the press are held, on each channel");
        check(!sos.keyUp(1, 64), "a key pressed after it is not");
        sos.keyDown(1, 67);
        sos.press();   // a second press while down
        check(!sos.keyUp(1, 67), "a press while down holds nothing more");
        sos.release(up);
        check(ups == std::vector<std::pair<int, int>>{{1, 60}, {2, 60}}, "the release lets go of the held keys, each once");
        ups.clear();
        sos.release(up);
        check(ups.empty() && !sos.keyUp(1, 60), "released, it holds nothing");

        sos.keyDown(3, 50);
        sos.press();
        check(sos.keyUp(3, 50), "held");
        sos.keyDown(3, 50);   // struck again while held
        sos.release(up);
        check(ups.empty(), "a held key down again at the release keeps its note: no key-up");
        check(!sos.keyUp(3, 50), "and its own key-up later goes through");
        sos.keyDown(4, 10);
        sos.press();
        sos.clear();
        check(!sos.keyUp(4, 10), "cleared, the pedal holds nothing");
    }

    std::printf("screens\n");
    {
        s::Project p;
        s::Global g;
        p.channel = {0, 16, 9, 1, 12};
        p.apart = {false, true, false, true, true};
        g.middle = s::Role::pump;
        const std::string longFolder = "C:/Users/Someone/Documents/A rather long folder name/Nord VST";
        std::set<std::vector<bool>> pictures;
        for (int page = 0; page < s::kPages; ++page) {
            const auto pg = s::Page(page);
            for (int row = 0; row < std::max(1, s::rows(pg)); ++row) {
                const auto v = viewOf(pg, row, p, g, longFolder);
                const auto o = ol::settingsScreen(v);
                const auto b = ol::settingsBoxes(v);
                const std::string at = std::string(s::kTitles[std::size_t(page)]) + " row " + std::to_string(row);
                check(o.faults() == 0, at + ": nothing past the edges or on its own ink");
                bool line = true;
                for (int x = 0; x < ol::kWidth; ++x) line = line && o.at(x, ol::kSettingsLine) && !o.at(x, ol::kSettingsLine - 1);
                check(line && !o.at(0, 0), at + ": its title on black, clear of the line under it");
                const int scope = ol::kSettingsScopeX, end = scope + ol::Oled::width(s::scope(pg)), next = b.reset.empty() ? ol::kWidth : b.reset.x0;
                check(end + 2 < next, at + ": what it reaches, " + std::to_string(end - scope) + " dots, " + std::to_string(next - end) + " free after it");
                if (s::rows(pg) > 0) {
                    check(inside(b.less, b.rows[std::size_t(row)]) && inside(b.more, b.rows[std::size_t(row)]),
                          at + ": its arrows in its row");
                    check(b.rows[std::size_t(s::rows(pg) - 1)].y1 < ol::kListKey.y0, at + ": the rows clear of the keys");
                }
                std::vector<bool> dots;
                for (int y = 0; y < ol::kHeight; ++y)
                    for (int x = 0; x < ol::kWidth; ++x) dots.push_back(o.at(x, y));
                pictures.insert(dots);
            }
        }
        check(pictures.size() == 2 + 5 + 2 + 5 + 1, "each page and each row inverted draws its own picture");

        // each value whole, and the folder's own name: the path loses its start
        const auto cut = ol::Oled::fittedEnd(longFolder, 80);
        check(cut.starts_with("..") && cut.ends_with("/Nord VST") && ol::Oled::width(cut) <= 80 && ol::Oled::fittedEnd("Nord VST", 80) == "Nord VST", "a path cut at its start: " + cut);
        {
            const auto documents = viewOf(s::Page::system, s::kWindow, p, g, "Documents/Nord VST");
            const auto longer = viewOf(s::Page::system, s::kWindow, p, g, "A longer place/Nord VST");
            const auto o = ol::settingsScreen(documents), l = ol::settingsScreen(longer);
            const int from = ol::kWidth - 2 - ol::Oled::width("Nord VST");
            bool same = true, ink = false;
            for (int y = 18; y < 27; ++y)
                for (int x = from; x < ol::kWidth; ++x) same = same && o.at(x, y) == l.at(x, y), ink = ink || o.at(x, y);
            check(same && ink, "SYSTEM shows the folder's own name whole, whatever its parent");
        }

        // a value that changes changes the picture
        auto a = viewOf(s::Page::midi, 0, {}, {}, "");
        auto changed = p;
        changed.channel = {0, 0, 0, 0, 0};
        auto b2 = viewOf(s::Page::midi, 0, changed, {}, "");
        changed.channel[3] = 7;
        const auto b3 = viewOf(s::Page::midi, 0, changed, {}, "");
        check(ol::settingsScreen(a) == ol::settingsScreen(b2) && !(ol::settingsScreen(b2) == ol::settingsScreen(b3)),
              "a row's value shows on the page");

        auto ask = viewOf(s::Page::system, 0, p, g, "x");
        ask.confirming = true;
        const auto q = ol::settingsScreen(ask);
        check(q.faults() == 0 && !ol::settingsBoxes(ask).yes.empty() && ol::settingsBoxes(ask).reset.empty(),
              "RESET asks before it acts: YES, and no RESET");
        const auto asked = ol::settingsBoxes(ask);
        bool left = false;
        for (int y = ol::kListKey.y0; y <= ol::kListKey.y1; ++y)
            for (int x = 0; x < asked.no.x0 - 1; ++x) left = left || q.at(x, y);
        check(!asked.no.empty() && asked.no.x1 < asked.yes.x0 && asked.yes.x0 - asked.no.x1 <= 3 && !left, "NO beside YES, no EXIT");
        check(!ol::settingsBoxes(viewOf(s::Page::system, 0, p, g, "x")).reset.empty()
                  && ol::settingsBoxes(viewOf(s::Page::midi, 0, p, g, "x")).reset.empty(),
              "RESET on SYSTEM alone");

        ol::MenuView program;
        program.address = "A:21", program.name = "White Grand", program.note = true;
        const auto mb = ol::menuBoxes(false, 0, 0, true);
        check(ol::menuScreen(program).faults() == 0 && !mb.menu.empty() && mb.menu.x1 < mb.note.x0 && mb.browse.x1 < mb.menu.x0,
              "the program view's SETUP key, between BROWSE and NOTE");
        // the four keys apart, a dark column between each and the next, and as high
        const auto keys = ol::menuScreen(program);
        int runs = 0, high = 0;
        std::string widths;
        for (int x = 0; x < ol::kWidth; ++x) high += keys.at(x, ol::Oled::kKeyTop - 1);
        for (int x = 0, start = -1; x <= ol::kWidth; ++x) {
            bool any = false;
            for (int y = ol::Oled::kKeyTop; y < ol::kHeight && x < ol::kWidth; ++y) any = any || keys.at(x, y);
            if (any && start < 0) start = x;
            if (!any && start >= 0) ++runs, widths += " " + std::to_string(start) + ".." + std::to_string(x - 1), start = -1;
        }
        check(runs == 4 && high == 0, "LIST, BROWSE, SETUP and NOTE apart:" + widths);
    }

    std::printf("%s\n", failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
