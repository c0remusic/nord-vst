#pragma once
// What the MENU display shows, on the Stage 4's 128 x 64 dots (Oled.h): the program over its layers,
// each with its sound (the Stage's third Program View, manual p. 12), the list a LIST press opens over
// it, or a message. Framework-free; the mock-ups the user approved on 2026-12-15 and 16 are its
// reference. Each part a click hits is a Box the drawing and the editor's mouse share (menuBoxes).

#include "MenuList.h"
#include "Oled.h"
#include "Places.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace nordvst::oled {

struct MenuView {
    // the program view
    std::string address, name;           // "A:21", "White Grand"; an empty address: none loaded
    bool edited = false;                 // since it was opened or stored: the E after its number
    struct Place {
        std::string sound;
        bool on = false;
    };
    std::array<Place, places::kCount> places;   // places::kPlaces' order
    int to = 0;                          // the place a sound goes to, which alone has ◄ ►
    bool note = false;                   // the loaded program left something out: NOTE opens it
    // the list, over the program view when `listing`: kRows names, the current one framed (the
    // Stage 4's list, manual p. 12; the mock-up approved on 2026-12-15)
    bool listing = false;
    std::string title, category;         // "Program", and the current one's category
    std::string layers;                  // in the category's place, the letters of the layers the
    int layer = 0;                       // list's sounds can go to ("ABC"), and the one they go to
    int count = 0;                       // how many the list has
    menu::Sort sort = menu::Sort::num;   // the key lit among Num, Abc and Cat
    std::array<std::string, menu::kRows> rows;
    std::array<std::string, menu::kRows> counts;   // at the rows' right end, when the rows are groups
    int current = -1;                    // the row framed, or -1
    // the knob that turns, by its name and value (the Stage 4's popup), in place of the layers or the
    // list while it has a name
    std::string hintLabel, hintValue;
    std::optional<int> hintSlider;       // its slider, OCTAVE SHIFT's
    // the message, over all when it has a title
    std::string messageTitle;
    std::vector<std::string> message;    // its lines (wrapped), at most kMessageLines
};

/** LIST, and EXIT over a list or a page (MenuPages.h). */
inline constexpr Box kListKey{0, Oled::kKeyTop - 1, 26, kHeight - 1};

/** Where a click lands, a box per part; empty when the view shown has no such part. */
struct MenuBoxes {
    Box title, back, on, up, down, list, browse, menu, note;   // back, on: ◄ ► of the title; menu: the settings page's
    struct Place {
        Box row, lamp, back, on;
    };
    std::array<Place, places::kCount> places;
    std::array<Box, 3> layers;   // the list's
    std::array<Box, menu::kRows> rows;
    std::array<Box, menu::kSorts> sorts;
};

inline constexpr std::array<std::string_view, menu::kSorts> kSortNames{"Num", "Abc", "Cat"};

/** `layers`: how many letters the list's title bar has; `to`: the place with ◄ ►. */
[[nodiscard]] inline MenuBoxes menuBoxes(bool listing, int layers, int to, bool note) {
    MenuBoxes b;
    constexpr int on = 118, right = kWidth - 1, keys = Oled::kKeyTop - 1, bottom = kHeight - 1;
    b.list = kListKey;
    if (listing) {
        // Num, Abc and Cat side by side up to the right edge, each sharing its border with the next;
        // Abc and Cat have room for the arrow that says a second press opens their groups
        for (int i = menu::kSorts - 1, x1 = right; i >= 0; --i) {
            const int x0 = x1 - Oled::width(kSortNames[std::size_t(i)]) - (menu::grouped(menu::Sort(i)) ? 12 : 6);
            b.sorts[std::size_t(i)] = {x0, keys, x1, bottom};
            x1 = x0;
        }
        for (int r = 0; r < menu::kRows; ++r) b.rows[std::size_t(r)] = {0, 12 + r * 10, on - 2, 21 + r * 10};
        b.up = {on, 11, right, 31};
        b.down = {on, 32, right, 52};
        for (int i = 0; i < layers; ++i) b.layers[std::size_t(i)] = {kWidth - 13 * (layers - i), 0, kWidth - 13 * (layers - i) + 12, 9};
        return b;
    }
    b.browse = {28, keys, 72, bottom};
    b.menu = {74, keys, 99, bottom};
    const auto line = [&](int y0, int y1, bool arrows) {
        MenuBoxes::Place p{{0, y0, arrows ? 109 : right, y1}, {}, {}, {}};
        if (arrows) p.back = {110, y0, 118, y1}, p.on = {119, y0, right, y1};
        return p;
    };
    const auto title = line(0, 8, true);
    b.title = title.row, b.back = title.back, b.on = title.on;
    constexpr int step = (keys - 9) / places::kCount;
    for (int i = 0; i < places::kCount; ++i) {
        auto& p = b.places[std::size_t(i)];
        p = line(9 + i * step, 8 + (i + 1) * step, i == to);
        p.lamp = {0, p.row.y0, 8, p.row.y1};
        p.row.x0 = 9;
    }
    if (note) b.note = {101, keys, right, bottom};
    return b;
}

inline constexpr int kMessageLines = 6;

/** `text` in lines of the small font that fit the display, broken at spaces (a longer word is cut). */
[[nodiscard]] inline std::vector<std::string> wrapped(const std::string& text) {
    std::vector<std::string> lines;
    std::string line;
    const auto close = [&] {
        if (!line.empty()) lines.push_back(Oled::fitted(line, kWidth - 4));
        line.clear();
    };
    std::size_t i = 0;
    while (i <= text.size()) {
        const auto end = std::min(text.find_first_of(" \n", i), text.size());
        const auto word = text.substr(i, end - i);
        const auto joined = line.empty() ? word : line + " " + word;
        if (Oled::width(joined) > kWidth - 4) {
            close();
            line = word;
        } else
            line = joined;
        if (end == text.size() || text[end] == '\n') close();
        i = end + 1;
    }
    return lines;
}

namespace menu_screen {

// a piano's keys and a saw wave, in front of the two sounds: the Stage 4's icons, traced from its photograph
inline constexpr std::array<std::string_view, 7> kPianoIcon{"#.#.#.#.", "#.#.#.#.", "#.#.#.#.", "#.#.#.#.", "#.#.#.#.", "########", "########"};
inline constexpr std::array<std::string_view, 7> kSynthIcon{"########", "#.######", "#..#####", "#.#.####", "#.##.###", "#.###.##", "########"};

inline void icon(Oled& o, int x, int y, const std::array<std::string_view, 7>& rows, bool on) {
    for (int r = 0; r < 7; ++r)
        for (int i = 0; i < int(rows[std::size_t(r)].size()); ++i)
            if (rows[std::size_t(r)][std::size_t(i)] == '#') o.dot(x + i, y + r, on);
}

/** A key whose box a click hits: centred in it. */
inline void key(Oled& o, const Box& b, std::string_view name) { o.key((b.x0 + b.x1) / 2, name); }

/** OCTAVE SHIFT's slider as the firmware draws it beside the value (OS v1.66, run 2026-12-16): a tick per
    octave from -6 to +6, the middle one marked, and a bar from there to `by`. */
inline void slider(Oled& o, int y, int by) {
    constexpr int kMiddle = 108, kPitch = 3;
    for (int k = -6; k <= 6; ++k) o.fill({kMiddle + kPitch * k, y + 3, kMiddle + kPitch * k, y + 4});
    o.dot(kMiddle, y), o.dot(kMiddle, y + 7);
    const int x = kMiddle + kPitch * by;
    o.fill({std::min(x, kMiddle), y + 3, std::max(x, kMiddle), y + 4});
    o.fill({x, y + (by == 0 ? 2 : 1), x, y + (by == 0 ? 5 : 6)});
}

/** The firmware's E (OS v1.66, run 2026-12-16) with its left side on `x`: dark on a lit box, 5 by 7. */
inline void editedMark(Oled& o, int x) {
    o.fill({x, 0, x + 4, 6});
    for (int y = 1; y < 6; ++y)
        for (int i = 1; i < (y % 2 != 0 ? 4 : 2); ++i) o.dot(x + i, y, false);
}

inline void program(Oled& o, const MenuView& v) {
    const auto b = menuBoxes(false, 0, v.to, v.note);
    o.text(0, b.title.y0, v.address.empty() ? std::string("No program") : v.address);
    if (!v.address.empty()) o.text(26, b.title.y0, Oled::fitted(v.name, b.title.x1 - 27));
    if (!v.address.empty() && v.edited) editedMark(o, Oled::width(v.address) + 1);   // H:88's leaves a dot before the name
    o.arrow(b.back, -1, 0);
    o.arrow(b.on, 1, 0);
    if (!v.hintLabel.empty()) {
        // the firmware's popup: the name in the small font, the value 11 rows under it (nd-matrix-1
        // arm-oled-render.md s17.4), between the program's line and the keys
        o.text(2, 19, v.hintLabel);
        o.name(2, 30, v.hintValue, kWidth - 4);
        if (v.hintSlider) slider(o, 31, *v.hintSlider);
    }
    for (int i = 0; i < places::kCount && v.hintLabel.empty(); ++i) {
        const auto& place = places::kPlaces[i];
        const auto& box = b.places[std::size_t(i)];
        const auto& shown = v.places[std::size_t(i)];
        const bool ink = i != v.to;   // the one a sound goes to is inverted
        if (!ink) o.fill({0, box.row.y0, kWidth - 1, box.row.y1});
        const int y = (box.row.y0 + box.row.y1) / 2 - 3;   // a text of 7
        o.lamp(2, y + 1, shown.on, ink);
        icon(o, 10, y, place.piano ? kPianoIcon : kSynthIcon, ink);
        o.text(21, y, place.letter, ink);
        o.text(30, y, Oled::fitted(shown.sound.empty() ? "-" : shown.sound, box.row.x1 - 31), ink);
        o.arrow(box.back, -1, 0, ink);
        o.arrow(box.on, 1, 0, ink);
    }
    key(o, b.list, "LIST");
    key(o, b.browse, "BROWSE");
    key(o, b.menu, "MENU");
    if (v.note) key(o, b.note, "NOTE");
}

inline void list(Oled& o, const MenuView& v) {
    const auto b = menuBoxes(true, int(v.layers.size()), v.to, v.note);
    o.fill({0, 0, kWidth - 1, 9});
    o.text(3, 1, v.title, false);
    for (int i = 0; i < int(v.layers.size()); ++i) {
        const auto& box = b.layers[std::size_t(i)];
        const bool to = i == v.layer;
        if (to) o.fill({box.x0 + 1, box.y0 + 1, box.x1 - 1, box.y1 - 1}, false, false);
        o.text(box.x0 + 4, 1, std::string(1, v.layers[std::size_t(i)]), to);
    }
    if (v.layers.empty()) o.text(kWidth - 3, 1, Oled::fitted(v.category, kWidth - 10 - Oled::width(v.title)), false, Align::right);
    for (int r = 0; r < menu::kRows; ++r) {
        const auto& row = b.rows[std::size_t(r)];
        if (r == v.current) o.frame(row);
        const auto& count = v.counts[std::size_t(r)];
        o.text(row.x0 + 4, row.y0 + 1, Oled::fitted(v.rows[std::size_t(r)], row.x1 - row.x0 - 7 - (count.empty() ? 0 : Oled::width(count) + 4)));
        o.text(row.x1 - 4, row.y0 + 1, count, true, Align::right);
    }
    if (v.count == 0) o.text(4, b.rows[0].y0 + 1, "Nothing here");
    if (v.count > 0) {
        o.arrow(b.up, 0, -1);
        o.arrow(b.down, 0, 1);
    }
    key(o, b.list, "EXIT");
    for (int i = 0; i < menu::kSorts; ++i) {
        const auto& s = b.sorts[std::size_t(i)];
        o.tab(s, kSortNames[std::size_t(i)], i == int(v.sort), menu::grouped(menu::Sort(i)));
    }
}

}  // namespace menu_screen

[[nodiscard]] inline Oled menuScreen(const MenuView& v) {
    Oled o;
    if (!v.messageTitle.empty()) {
        o.title(0, v.messageTitle);
        for (int i = 0; i < int(v.message.size()) && i < kMessageLines; ++i) o.text(2, 11 + i * 9, v.message[std::size_t(i)]);
        return o;
    }
    v.listing && v.hintLabel.empty() ? menu_screen::list(o, v) : menu_screen::program(o, v);
    return o;
}

}  // namespace nordvst::oled
