#pragma once
// What the browser window shows, on a sheet of the displays' own dots (Oled.h): tabs, in the left
// column the layers a sound can be loaded on over the groups, and at the right the 64 places of a bank
// or a list of sounds. Framework-free; the mock-ups the user approved on 2026-12-15 and 16 are its
// reference. Each part a click
// hits is a Box the drawing and ProgramBrowser's mouse share (browserBoxes).

#include "Oled.h"
#include "ns4/slot.h"

#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace nordvst::oled {

// The sheet; at the MENU display's dot it covers about nine tenths of the rack, both ways.
inline constexpr int kBrowserWidth = 430, kBrowserHeight = 342;
inline constexpr int kBrowserSplit = 122;   // the line between the groups and their items
inline constexpr std::array<std::string_view, 5> kBrowserTabs{"Program", "Piano", "Piano preset", "Sample", "Synth preset"};

inline constexpr int kListRows = 30, kListCells = 2 * kListRows;   // a list: two columns, the others beside them
inline constexpr int kGroupRows = 28;                            // the last one has ▲ ▼ when the groups are more

struct BrowserView {
    struct Group {
        std::string name;
        int count = 0;
    };
    struct Place {
        std::string name, sound;
        bool on = false;
        bool operator==(const Place&) const = default;
    };
    int tab = 0;
    std::vector<Place> places;        // the layers, under LOAD ON
    int to = -1;                      // the one the tab's sounds go to; none for the programs
    std::vector<Group> groups;
    int group = -1, groupTop = 0;     // the one open; the first one shown
    int banks = 0, bank = 0;          // a source's banks; 0 over a list
    bool numbered = false;            // presets' banks are 1, 2.., programs' A, B..
    std::vector<std::string> cells;   // the bank's places, or the list's items shown
    int current = -1;                 // the cell of the loaded one, or -1
    int first = 0, total = 0;         // over a list: the first item shown, among how many
    std::string query;                // what was typed: the cells are the tab's names holding it
};

/** Where a click lands, a box per part; empty when the window shows no such part. */
struct BrowserBoxes {
    std::array<Box, kBrowserTabs.size()> tabs;
    Box folder, exit, back, on;   // ◄ ►: the columns of a list longer than two
    Box search;                   // between the tabs and FOLDER: what is typed
    std::vector<Box> places, lamps;
    std::array<Box, kGroupRows> groups;
    Box groupsUp, groupsDown;
    std::vector<Box> banks, cells;
};

/** Where the groups start in the left column, under `places` layers. */
[[nodiscard]] constexpr int groupsTop(int places) { return places > 0 ? 41 + places * 20 : 23; }
/** How many of `groups` groups the column has room for there, its last row kept for ▲ ▼ when they are more. */
[[nodiscard]] constexpr int groupRows(int groups, int places) {
    const int room = std::min((kBrowserHeight - 6 - groupsTop(places)) / 11, kGroupRows);
    return groups > room ? room - 1 : room;
}

[[nodiscard]] inline BrowserBoxes browserBoxes(const BrowserView& v) {
    BrowserBoxes b;
    constexpr int margin = 5, top = 5, bottom = 15, right = kBrowserWidth - 1 - margin;
    int x = margin;
    for (std::size_t t = 0; t < b.tabs.size(); ++t) {
        const int x1 = x + Oled::width(kBrowserTabs[t]) + 10;
        b.tabs[t] = {x, top, x1, bottom};
        x = x1;
    }
    b.exit = {right - Oled::width("EXIT") - 7, top, right, bottom};
    b.folder = {b.exit.x0 - 5 - Oled::width("FOLDER") - 7, top, b.exit.x0 - 5, bottom};
    b.search = {b.tabs.back().x1 + 6, top, b.folder.x0 - 6, bottom};

    constexpr int body = 23;
    const int count = int(v.groups.size()), places = int(v.places.size()), rows = groupRows(count, places);
    for (int i = 0; i < places; ++i) {
        const int y = body + 11 + i * 20;
        b.lamps.push_back({margin, y, margin + 11, y + 18});
        b.places.push_back({margin + 12, y, kBrowserSplit - 4, y + 18});
    }
    const auto row = [&](int r) { return Box{margin, groupsTop(places) + r * 11, kBrowserSplit - 4, groupsTop(places) + r * 11 + 9}; };
    for (int r = 0; r < std::min(count - v.groupTop, rows); ++r) b.groups[std::size_t(r)] = row(r);
    if (count > rows) {
        const auto last = row(rows);
        const int middle = (last.x0 + last.x1) / 2;
        b.groupsUp = {last.x0, last.y0, middle, last.y1};
        b.groupsDown = {middle + 1, last.y0, last.x1, last.y1};
    }

    constexpr int cells = kBrowserSplit + margin, column = 150, wide = 145;
    if (v.banks > 0) {
        const int each = (right - cells) / v.banks;
        for (int i = 0; i < v.banks; ++i) b.banks.push_back({cells + i * each, body, cells + (i + 1) * each, body + 10});
        for (int i = 0; i < int(v.cells.size()); ++i) {
            const int page = i / ns4::kSlotsPerPage;   // two columns of four
            const int x0 = cells + page / 4 * column, y0 = 39 + page % 4 * 75 + i % ns4::kSlotsPerPage * 9;
            b.cells.push_back({x0, y0, x0 + wide, y0 + 8});
        }
        return b;
    }
    for (int i = 0; i < int(v.cells.size()); ++i) {
        const int x0 = cells + i / kListRows * column, y0 = body + 11 + i % kListRows * 10;
        b.cells.push_back({x0, y0, x0 + wide, y0 + 9});
    }
    if (v.total > kListCells) {
        b.on = {right - 12, body, right, body + 9};
        b.back = {b.on.x0 - 13, body, b.on.x0 - 1, body + 9};
    }
    return b;
}

/** How wide a name may be in a cell. */
[[nodiscard]] constexpr int cellRoom(const Box& cell) { return cell.x1 - cell.x0 - 7; }

[[nodiscard]] inline Oled browserScreen(const BrowserView& v) {
    Oled o(kBrowserWidth, kBrowserHeight);
    const auto b = browserBoxes(v);
    o.frame({0, 0, kBrowserWidth - 1, kBrowserHeight - 1});
    for (std::size_t t = 0; t < b.tabs.size(); ++t) o.tab(b.tabs[t], kBrowserTabs[t], int(t) == v.tab);
    o.key(b.folder, "FOLDER");
    o.key(b.exit, "EXIT");
    // the search: its last characters and a cursor, or a word saying where typing goes
    o.frame(b.search);
    if (v.query.empty()) {
        o.text((b.search.x0 + b.search.x1) / 2, b.search.y0 + 1, "SEARCH", true, Align::centre);
    } else {
        std::string shown = v.query + "_";
        while (shown.size() > 1 && Oled::width(shown) > b.search.x1 - b.search.x0 - 6) shown.erase(0, 1);
        o.text(b.search.x0 + 3, b.search.y0 + 1, shown);
    }
    if (!b.on.empty()) {
        o.arrow(b.back, -1, 0);
        o.arrow(b.on, 1, 0);
        o.text(b.back.x0 - 4, b.back.y0 + 1,
               std::to_string(v.first + 1) + "-" + std::to_string(v.first + int(v.cells.size())) + " / " + std::to_string(v.total), true, Align::right);
    }
    o.fill({b.tabs[0].x0, 19, b.exit.x1, 19});
    o.fill({kBrowserSplit, 23, kBrowserSplit, kBrowserHeight - 6});

    if (!v.places.empty()) {
        o.text(8, 23, "LOAD ON");
        o.fill({b.lamps[0].x0, b.places.back().y1 + 4, b.places[0].x1, b.places.back().y1 + 4});
    }
    for (std::size_t i = 0; i < v.places.size(); ++i) {
        const auto& box = b.places[i];
        const bool ink = int(i) != v.to;
        if (!ink) o.fill({b.lamps[i].x0, box.y0, box.x1, box.y1});
        o.lamp(b.lamps[i].x0 + 4, box.y0 + 2, v.places[i].on, ink);
        o.text(box.x0 + 1, box.y0 + 1, v.places[i].name, ink);
        o.text(box.x0 + 1, box.y0 + 10, Oled::fitted(v.places[i].sound.empty() ? "-" : v.places[i].sound, box.x1 - box.x0 - 4), ink);
    }
    for (int r = 0; r < kGroupRows; ++r) {
        const auto& box = b.groups[std::size_t(r)];
        if (box.empty()) break;
        const auto& group = v.groups[std::size_t(v.groupTop + r)];
        const bool open = v.groupTop + r == v.group;
        if (open) o.fill(box);
        const auto count = std::to_string(group.count);
        o.text(box.x1 - 3, box.y0 + 1, count, !open, Align::right);
        o.text(box.x0 + 3, box.y0 + 1, Oled::fitted(group.name, box.x1 - box.x0 - 12 - Oled::width(count)), !open);
    }
    o.arrow(b.groupsUp, 0, -1);
    o.arrow(b.groupsDown, 0, 1);

    for (std::size_t i = 0; i < b.banks.size(); ++i) o.tab(b.banks[i], std::string(1, char((v.numbered ? '1' : 'A') + i)), int(i) == v.bank);
    for (std::size_t i = 0; i < b.cells.size(); ++i)
        o.text(b.cells[i].x0 + 4, b.cells[i].y0 + 1, Oled::fitted(v.cells[i], cellRoom(b.cells[i])));
    if (v.current >= 0) {
        // a bank's rows are closer than a list's: the frame takes a dot of the rows beside it
        auto frame = b.cells[std::size_t(v.current)];
        if (v.banks > 0) --frame.y0, ++frame.y1;
        o.frame(frame);
    }
    return o;
}

}  // namespace nordvst::oled
