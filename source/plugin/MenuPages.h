#pragma once
// The pages the MENU display opens over the program, on the Stage 4's 128 x 64 dots (Oled.h):
// PIANO INFO, KEYBOARD SPLIT, MASTER CLOCK, TRANSPOSE, PITCH STICK RANGE, STORE PROGRAM AS and TO, and the
// categories STORE AS lists.
// Framework-free; the mock-ups the user approved on 2026-12-15 and 16 are their reference (but for the
// categories, drawn as the lists are). Each part a click hits is a Box the drawing and the editor's
// mouse share, as in MenuScreen.h.

#include "MenuScreen.h"
#include "PanelLayout.h"
#include "ZoneTable.h"
#include "nsmp/category.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace nordvst::oled {

inline const std::string kPlusMinus = "\xB1";   // the small font's

/** What a sound file says of itself: `version` as its CBIN header stores it (610 is 6.1 and 301 is
    3.01, as its name ends: 859 of the 860 sounds here that name theirs), and its size. */
[[nodiscard]] inline std::string versionText(int version) {
    auto text = std::to_string(version / 100) + "." + char('0' + version / 10 % 10);
    if (version % 10 != 0) text += char('0' + version % 10);
    return text;
}
/** In MB as Windows counts them (2^20 bytes), to a tenth. */
[[nodiscard]] inline std::string sizeText(std::int64_t bytes) {
    const auto tenths = (bytes * 10 + (1 << 19)) >> 20;
    return std::to_string(tenths / 10) + "." + std::to_string(tenths % 10) + " MB";
}

/** A sound's, as the INFO pages say them; "-" while its head is still being read. */
struct SoundFacts {
    std::string version = "-", size = "-";
};

struct InfoView {
    std::string title, name;                                  // "PIANO INFO", the sound's name
    std::vector<std::pair<std::string, std::string>> lines;   // "Version", "6.1"
};

[[nodiscard]] inline Oled infoScreen(const InfoView& v) {
    Oled o;
    o.title(0, v.title);
    o.text(2, 13, Oled::fitted(v.name, kWidth - 4));
    int y = 25;
    for (const auto& [what, value] : v.lines) {
        o.text(2, y, what);
        o.text(48, y, Oled::fitted(value, kWidth - 50));
        y += 9;
    }
    o.key(kListKey, "EXIT");
    return o;
}

/** KEYBOARD SPLIT (manual p. 39): the notes and the crossfades of the three points. The cell that the
    PROGRAM dial and ▲ ▼ move is inverted: of point `point`, its crossfade when `fade`, else its note. */
struct SplitView {
    zones::Split split;
    int point = 1;
    bool fade = false;
};
struct SplitBoxes {
    std::array<Box, 3> points, notes, fades;   // Low, Mid, High
    Box up, down;
};
inline constexpr SplitBoxes kSplitBoxes{{{{33, 54, 60, 63}, {60, 54, 88, 63}, {88, 54, 116, 63}}},
                                        {{{33, 30, 59, 43}, {60, 30, 87, 43}, {88, 30, 115, 43}}},
                                        {{{33, 14, 59, 27}, {60, 14, 87, 27}, {88, 14, 115, 27}}},
                                        {117, 14, 127, 28}, {117, 29, 127, 43}};

[[nodiscard]] inline Oled splitScreen(const SplitView& v) {
    Oled o;
    constexpr const char* kNames[] = {"Low", "Mid", "High"};
    o.title(0, "KEYBOARD SPLIT");
    o.text(2, 17, "xFade");
    o.text(2, 33, "Note");
    const auto cell = [&](const Box& b, const std::string& text, bool on) {
        const int w = Oled::width(text), x = (b.x0 + b.x1 + 1 - w) / 2, y = b.y0 + 3;
        if (on) o.fill({x - 2, y - 1, x + w + 1, y + 7});
        o.text(x, y, text, !on);
    };
    for (int k = 0; k < 3; ++k) {
        const auto i = std::size_t(k);
        const bool used = v.split.point[i];
        const int key = zones::kSplitKeys[std::size_t(zones::splitIndex(v.split.point, v.split.position, k))];   // C or F
        const int half = used ? zones::kFadeKeys[std::size_t(v.split.width[i])] : 0;
        cell(kSplitBoxes.notes[i], used ? (key % 12 == 0 ? "C" : "F") + std::to_string(key / 12 - 1) : "Off", k == v.point && !v.fade);
        cell(kSplitBoxes.fades[i], half > 0 ? kPlusMinus + std::to_string(half) : "-", k == v.point && v.fade);
        o.tab(kSplitBoxes.points[i], kNames[k], k == v.point);
    }
    o.arrow(kSplitBoxes.up, 0, -1);
    o.arrow(kSplitBoxes.down, 0, 1);
    o.key(kListKey, "EXIT");
    return o;
}

/** What a step of the dial makes of the split: the cell's value one on (or back), a point off as it is. */
[[nodiscard]] inline zones::Split splitStepped(const SplitView& v, int direction) {
    auto s = v.split;
    const auto i = std::size_t(v.point);
    if (!s.point[i]) return s;
    if (!v.fade) return zones::moved(s, v.point, direction);
    s.width[i] = std::clamp(s.width[i] + direction, 0, 2);
    return s;
}

/** MASTER CLOCK (manual p. 40): the tempo, the quarter note of four the clock is on, and Keyboard Sync. */
struct ClockView {
    int bpm = 120;
    bool external = false;   // the host's tempo: shown, not set here
    int beat = 0;
    int sync = 0;            // of kSyncNames
};
inline constexpr std::array<std::string_view, 3> kSyncNames{"Off", "Soft", "On"};   // clock.kbs's order
/** Its parts beside EXIT: an external tempo has no arrows, number to drag nor TAP. */
struct ClockBoxes {
    Box tempo, back, on, tap, sync;
};
[[nodiscard]] inline ClockBoxes clockBoxes(bool external) {
    ClockBoxes b;
    b.sync = {101, kListKey.y0, kWidth - 1, kListKey.y1};
    if (!external) b.tempo = {0, 23, 100, 39}, b.back = {105, 23, 115, 39}, b.on = {116, 23, kWidth - 2, 39}, b.tap = {50, kListKey.y0, 78, kListKey.y1};
    return b;
}

[[nodiscard]] inline Oled clockScreen(const ClockView& v) {
    Oled o;
    const auto b = clockBoxes(v.external);
    o.title(0, "MASTER CLOCK");
    o.text(2, 14, v.external ? "Tempo (external)" : "Tempo");
    for (int i = 0; i < 4; ++i) {   // the Stage 4's four beat boxes (nd-matrix-1 arm-oled-render.md s17.4)
        const Box beat{97 + i * 8, 14, 102 + i * 8, 19};
        i == v.beat ? o.fill(beat) : o.frame(beat);
    }
    o.name(2, 26, std::to_string(v.bpm) + " bpm", 98);
    o.arrow(b.back, -1, 0);
    o.arrow(b.on, 1, 0);
    o.text(2, 42, "Keyboard Sync");
    o.text(kWidth - 2, 42, kSyncNames[std::size_t(v.sync)], true, Align::right);
    menu_screen::key(o, kListKey, "EXIT");
    if (!b.tap.empty()) menu_screen::key(o, b.tap, "TAP");
    menu_screen::key(o, b.sync, "KBS");
    return o;
}

/** TRANSPOSE (manual p. 40): the semitones, named as the Stage 4's popup does (nd-matrix-1
    arm-oled-render.md), 0 as its System menu's Global Transpose (ASSUMED the same there). The number and
    its arrows where MASTER CLOCK has them; the page itself is this plugin's. */
[[nodiscard]] inline Oled transposeScreen(int semitones) {
    Oled o;
    const auto b = clockBoxes(false);
    o.title(0, "TRANSPOSE");
    o.text(2, 14, "All layers");
    o.name(2, 26, semitones == 0 ? "None" : (semitones > 0 ? "+" : "") + std::to_string(semitones) + " semi", 98);
    o.arrow(b.back, -1, 0);
    o.arrow(b.on, 1, 0);
    menu_screen::key(o, kListKey, "EXIT");
    return o;
}

/** MORPH ASSIGN, a key lit: the source `name` (RackGesture.h kMorphKeys), with the firmware's two texts at their
    rows (OS v1.66, run 2026-12-22). */
[[nodiscard]] inline Oled morphScreen(std::string name) {
    Oled o;
    for (auto& c : name) c = char(std::toupper(static_cast<unsigned char>(c)));
    o.title(0, "MORPH " + name + " ASSIGN");
    o.text(2, 17, "Change param to morph");
    menu_screen::key(o, kListKey, "EXIT");
    return o;
}

/** STORE PROGRAM AS (manual p. 41): the name under way, its character at `cursor` the one the next
    typed replaces (at its end: added), its category (a row of kProgramCategories, none -1), and the
    letters shown, small or capital. */
struct NameView {
    std::string name;
    int category = -1;
    int cursor = 0;
    bool small = false;
};
inline constexpr std::size_t kNameLength = 16;   // the longest name of the Stage 4 programs here, but one of 17

inline void typed(NameView& v, char c) {
    const auto at = std::size_t(v.cursor);
    if (at < v.name.size()) v.name[at] = c;
    else if (v.name.size() < kNameLength) v.name += c;
    else return;
    ++v.cursor;
}
inline void moved(NameView& v, int direction) { v.cursor = std::clamp(v.cursor + direction, 0, int(v.name.size())); }
/** Del: the character at the cursor, or the last one from the end. */
inline void erased(NameView& v) {
    if (v.name.empty()) return;
    v.cursor = std::min(v.cursor, int(v.name.size()) - 1);
    v.name.erase(std::size_t(v.cursor), 1);
}
/** Ins: a space at the cursor, for the next character typed to replace. */
inline void inserted(NameView& v) {
    if (v.cursor == int(v.name.size())) return typed(v, ' ');
    if (v.name.size() < kNameLength) v.name.insert(std::size_t(v.cursor), 1, ' ');
}

inline constexpr int kLetterRows = 3, kLetterColumns = 13;
/** The character at `i` of the rows STORE PROGRAM AS shows, row by row. */
[[nodiscard]] inline char letterAt(int i, bool small) {
    constexpr std::string_view kRest = "0123456789-._";
    return i < 26 ? char((small ? 'a' : 'A') + i) : kRest[std::size_t(i - 26)];
}
[[nodiscard]] constexpr Box letterBox(int i) {
    const int x = 5 + i % kLetterColumns * 9, y = 23 + i / kLetterColumns * 10;
    return {x, y, x + 8, y + 9};
}
// the soft keys beside EXIT
struct StoreBoxes {
    Box letters, category, erase, insert;   // STORE PROGRAM AS: abc or ABC, Cat, Del, Ins
    Box store, back, on, up, down;          // STORE PROGRAM TO: STORE, the bank's ◄ ►, the place's ▲ ▼
};
inline constexpr StoreBoxes kStoreBoxes{{29, 54, 50, 63}, {53, 54, 73, 63}, {76, 54, 95, 63}, {98, 54, 115, 63},
                                        {29, 54, 62, 63}, {107, 13, 117, 23}, {118, 13, 127, 23}, {118, 28, 127, 38}, {118, 39, 127, 49}};

[[nodiscard]] inline Oled nameScreen(const NameView& v) {
    Oled o;
    o.title(0, "STORE PROGRAM AS");
    o.text(2, 13, v.name);
    const auto before = v.name.substr(0, std::size_t(v.cursor));
    const int x = before.empty() ? 2 : 3 + Oled::width(before);
    const auto under = v.name.substr(std::size_t(v.cursor), 1);   // empty at the end
    o.fill({x - 1, 12, under.empty() ? x + 4 : x + Oled::width(under), 20});
    o.text(x, 13, under, false);
    const int right = 125, room = right - 8 - std::max(x + 4, 2 + Oled::width(v.name));
    if (v.category >= 0 && room > 20)
        o.text(right, 13, Oled::fitted(category::kProgramCategories[std::size_t(v.category)].name.text, room), true, Align::right);
    for (int i = 0; i < kLetterRows * kLetterColumns; ++i) {
        const auto b = letterBox(i);
        o.text((b.x0 + b.x1) / 2, b.y0 + 1, std::string(1, letterAt(i, v.small)), true, Align::centre);
    }
    o.key(kListKey, "EXIT");
    o.key(kStoreBoxes.letters, v.small ? "ABC" : "abc");
    o.key(kStoreBoxes.category, "Cat");
    o.key(kStoreBoxes.erase, "Del");
    o.key(kStoreBoxes.insert, "Ins");
    return o;
}

/** A list to pick from under `title`: `count` rows, named by `name`, row `current` framed (none: -1), in the
    list's boxes. */
[[nodiscard]] inline Oled pickScreen(std::string_view title, int count, int current, const auto& name) {
    const auto b = menuBoxes(true, 0, 0, false);
    Oled o;
    o.title(0, title);
    for (int r = 0; r < menu::kRows; ++r) {
        const int i = menu::itemAt(r, current, count);
        const auto& row = b.rows[std::size_t(r)];
        if (i == current) o.frame(row);
        o.text(row.x0 + 4, row.y0 + 1, name(i));
    }
    o.arrow(b.up, 0, -1);
    o.arrow(b.down, 0, 1);
    o.key(kListKey, "EXIT");
    return o;
}

/** The categories a program is stored under. */
[[nodiscard]] inline Oled categoryScreen(int current) {
    return pickScreen("CATEGORY", int(category::kProgramCategories.size()), current,
                      [](int i) { return category::kProgramCategories[std::size_t(i)].name.text; });
}

/** PSTICK/RNG's list for SYNTH layer `layer` (manual p. 28), named as the firmware does
    (tools/emit_layout.py synth.pedal.range). The Stage 4's own list was not seen: ASSUMED to look like this. */
[[nodiscard]] inline std::string bendName(int i) {
    const std::string range = panel::ksynth_pedal_range_options[i];
    return (range[0] == '+' ? range : kPlusMinus + range) + " semi";
}
[[nodiscard]] inline Oled bendScreen(char layer, int current) {
    return pickScreen(std::string("PITCH STICK RANGE ") + layer, int(std::size(panel::ksynth_pedal_range_options)), current, bendName);
}

/** STORE PROGRAM TO: a place, "A:34", of `source`, the program there (none: empty), and the new one's name. */
struct PlaceView {
    std::string address, source, there, name;
};
[[nodiscard]] inline Oled placeScreen(const PlaceView& v) {
    Oled o;
    o.title(0, "STORE PROGRAM TO");
    o.name(0, 13, v.address, 40);
    o.text(107, 15, Oled::fitted(v.source, 79), true, Align::right);
    o.arrow(kStoreBoxes.back, -1, 0);
    o.arrow(kStoreBoxes.on, 1, 0);
    o.text(0, 31, v.there.empty() ? std::string("empty") : Oled::fitted(v.there, 114));
    o.text(0, 42, Oled::fitted("As: " + v.name, 114));
    o.arrow(kStoreBoxes.up, 0, -1);
    o.arrow(kStoreBoxes.down, 0, 1);
    o.key(kListKey, "EXIT");
    o.key(kStoreBoxes.store, "STORE");
    return o;
}

}  // namespace nordvst::oled
