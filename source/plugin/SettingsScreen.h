#pragma once
// The settings page (Settings.h) on the MENU display's 128 x 64 dots (Oled.h): one page of rows at a time,
// SYSTEM, MIDI, PEDAL, OUTPUT and ABOUT, the title's ◄ ► between them; the row inverted is the one the
// PROGRAM dial and its own ◄ ► set. The SETUP soft key of the program view opens it (MenuScreen.h). The
// mock-up the user approved on 2026-12-19 is its reference, with the changes chosen on 2026-12-22.
// Framework-free; each part a click hits is a Box the drawing and the editor's mouse share, as in MenuScreen.h.

#include "MenuScreen.h"
#include "Settings.h"

#include <array>
#include <string>
#include <utility>
#include <vector>

namespace nordvst::oled {

struct SettingsView {
    settings::Page page = settings::Page::system;
    int row = 0;                                              // the one inverted
    std::vector<std::pair<std::string, std::string>> rows;    // name, value (Settings.h's rowName, rowValue)
    std::array<std::string, 4> about;                         // ABOUT's: the plugin and its version, then three lines
    bool confirming = false;                                  // RESET ALL SETTINGS, asking
};

/** The view of page `page`, row `row` inverted, its rows' values from the settings; `folder` the sound
    folder as SYSTEM shows it, `about` ABOUT's lines. */
[[nodiscard]] inline SettingsView settingsView(settings::Page page, int row, bool confirming, const settings::Project& project,
                                               const settings::Global& global, const std::string& folder,
                                               const std::array<std::string, 4>& about) {
    SettingsView v{page, row, {}, about, confirming};
    for (int r = 0; r < settings::rows(page); ++r) v.rows.emplace_back(settings::rowName(page, r), settings::rowValue(page, r, project, global, folder));
    return v;
}

struct SettingsBoxes {
    Box back, on;                                    // the title's ◄ ►
    std::array<Box, settings::kLayers> rows;
    Box less, more;                                  // the inverted row's ◄ ►
    Box reset, no, yes;                              // SYSTEM's RESET; the question's NO and YES
};

inline constexpr int kSettingsLine = 8;   // the title's, a dark row under its letters
inline constexpr int kSettingsRowTop = kSettingsLine + 1, kSettingsRowStep = 9;
inline constexpr int kSettingsScopeX = kListKey.x1 + 4;

[[nodiscard]] inline SettingsBoxes settingsBoxes(const SettingsView& v) {
    SettingsBoxes b;
    constexpr int right = kWidth - 1, keys = Oled::kKeyTop - 1, bottom = kHeight - 1;
    if (v.confirming) {
        b.yes = {101, keys, right, bottom};
        b.no = {74, keys, 99, bottom};
        return b;
    }
    b.back = {96, 0, 104, kSettingsLine - 1};
    b.on = {121, 0, right, kSettingsLine - 1};
    const int count = settings::rows(v.page);
    for (int i = 0; i < count; ++i) {
        const int y0 = kSettingsRowTop + i * kSettingsRowStep;
        b.rows[std::size_t(i)] = {0, y0, right, y0 + kSettingsRowStep - 1};
    }
    if (v.row >= 0 && v.row < count) {
        const auto& r = b.rows[std::size_t(v.row)];
        b.less = {109, r.y0, 117, r.y1};
        b.more = {118, r.y0, right, r.y1};
    }
    if (v.page == settings::Page::system) b.reset = {right - Oled::width("RESET") - 6, keys, right, bottom};
    return b;
}

[[nodiscard]] inline Oled settingsScreen(const SettingsView& v) {
    Oled o;
    const auto b = settingsBoxes(v);
    o.line({{0, kSettingsLine}, {kWidth - 1, kSettingsLine}});   // the title's, on black: the one row inverted is the one chosen
    if (v.confirming) {
        o.text(kWidth / 2, 0, "RESET ALL SETTINGS", true, Align::centre);
        o.text(2, 14, "All settings back");
        o.text(2, 23, "to their defaults.");
        o.text(2, 32, "Programs untouched.");
        menu_screen::key(o, b.no, "NO");
        menu_screen::key(o, b.yes, "YES");
        return o;
    }
    o.text(2, 0, settings::kTitles[std::size_t(v.page)]);
    o.arrow(b.back, -1, 0);
    o.text(113, 0, std::to_string(int(v.page) + 1) + "/" + std::to_string(settings::kPages), true, Align::centre);
    o.arrow(b.on, 1, 0);
    for (int i = 0; i < int(v.rows.size()); ++i) {
        const auto& box = b.rows[std::size_t(i)];
        const bool ink = i != v.row;
        if (!ink) o.fill(box);
        const auto& [name, value] = v.rows[std::size_t(i)];
        o.text(2, box.y0 + 1, name, ink);
        const int end = ink ? kWidth - 3 : b.less.x0 - 2, room = end - 4 - Oled::width(name) - 2;
        o.text(end, box.y0 + 1, settings::isFolder(v.page, i) ? Oled::fittedEnd(value, room) : Oled::fitted(value, room), ink, Align::right);
        if (!ink) {
            o.arrow(b.less, -1, 0, false);
            o.arrow(b.more, 1, 0, false);
        }
    }
    if (v.page == settings::Page::about) {
        o.name(2, 12, v.about[0], kWidth - 4);
        for (int i = 1; i < int(v.about.size()); ++i) o.text(2, 17 + 9 * i, Oled::fitted(v.about[std::size_t(i)], kWidth - 4));
    }
    menu_screen::key(o, kListKey, "EXIT");
    o.text(kSettingsScopeX, Oled::kKeyTop + 1, settings::scope(v.page));   // level with EXIT
    if (!b.reset.empty()) menu_screen::key(o, b.reset, "RESET");
    return o;
}

}  // namespace nordvst::oled
