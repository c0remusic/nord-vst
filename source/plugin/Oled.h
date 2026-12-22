#pragma once
// A display of the rack as the Stage 4's is: 128 x 64 dots, lit or not, and what its screens are
// made of (two fonts, inverted titles, soft keys, option columns, small knobs, curves); or a larger
// sheet of the same dots, which the browser window is. Framework-free: SynthScreen.h, MenuScreen.h
// and BrowserScreen.h draw on it, the editor puts it on the rack, and tests/oled_screen_test.cpp
// reads it. Coordinates are dots from the top left, ends included.

#include "OledFont.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <numbers>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace nordvst::oled {

inline constexpr int kWidth = 128, kHeight = 64;

struct Box {
    int x0 = 0, y0 = 0, x1 = -1, y1 = -1;
    [[nodiscard]] constexpr bool empty() const { return x1 < x0 || y1 < y0; }
};

enum class Align { left, centre, right };

// `utf8` in the characters the fonts have: a Latin letter without its accent, anything else '?'.
[[nodiscard]] inline std::string plain(std::string_view utf8) {
    // U+00C0..U+00FF, a character each
    static constexpr std::string_view kLatin = "AAAAAAACEEEEIIIIDNOOOOO*OUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
    static_assert(kLatin.size() == 64);
    std::string out;
    for (std::size_t i = 0; i < utf8.size(); ++i) {
        const auto c = static_cast<unsigned char>(utf8[i]);
        if (c < 0x80) {
            const bool known = std::any_of(std::begin(kSmall), std::end(kSmall), [&](const SmallGlyph& g) { return g.c == char(c); });
            out += known ? char(c) : '?';
            continue;
        }
        const auto next = i + 1 < utf8.size() ? static_cast<unsigned char>(utf8[i + 1]) : 0;
        out += c == 0xC3 && (next & 0xC0) == 0x80 ? kLatin[std::size_t(next - 0x80)] : '?';
        while (i + 1 < utf8.size() && (static_cast<unsigned char>(utf8[i + 1]) & 0xC0) == 0x80) ++i;
    }
    return out;
}

// A file's name as the displays show it: in the fonts' characters, its underscores as the spaces they stand for.
[[nodiscard]] inline std::string shown(std::string_view name) {
    auto out = plain(name);
    std::replace(out.begin(), out.end(), '_', ' ');
    return out;
}

class Oled {
public:
    explicit Oled(int across = kWidth, int down = kHeight) : across_(across), down_(down), dots_(std::size_t(across * down)) {}
    [[nodiscard]] int across() const { return across_; }
    [[nodiscard]] int down() const { return down_; }
    [[nodiscard]] bool at(int x, int y) const { return dots_[std::size_t(y * across_ + x)] != 0; }
    /** Dots drawn past the edges, and dots of a text on ink of their own colour: 0 on a screen
        whose parts all fit (tests/oled_screen_test.cpp). */
    [[nodiscard]] int faults() const { return faults_; }
    bool operator==(const Oled&) const = default;

    void dot(int x, int y, bool on = true) {
        if (x < 0 || y < 0 || x >= across_ || y >= down_) {
            ++faults_;
            return;
        }
        dots_[std::size_t(y * across_ + x)] = on;
    }
    void fill(const Box& b, bool rounded = false, bool on = true) {
        for (int y = b.y0; y <= b.y1; ++y)
            for (int x = b.x0; x <= b.x1; ++x)
                if (!rounded || (x != b.x0 && x != b.x1) || (y != b.y0 && y != b.y1)) dot(x, y, on);
    }
    void frame(const Box& b) {
        line({{b.x0, b.y0}, {b.x1, b.y0}, {b.x1, b.y1}, {b.x0, b.y1}, {b.x0, b.y0}});
    }
    void line(std::initializer_list<std::pair<int, int>> points) {
        const auto* p = points.begin();
        for (const auto* q = p + 1; q < points.end(); ++p, ++q) segment(p->first, p->second, q->first, q->second);
    }
    void segment(int x0, int y0, int x1, int y1) {
        const int n = std::max({std::abs(x1 - x0), std::abs(y1 - y0), 1});
        for (int i = 0; i <= n; ++i)
            dot(int(std::lround(x0 + double(x1 - x0) * i / n)), int(std::lround(y0 + double(y1 - y0) * i / n)));
    }

    // --- text: in the small font (7 rows), on ink when `on` is false ---
    [[nodiscard]] static int width(std::string_view text) {
        int w = 0;
        for (const char c : text) {
            const auto [a, b] = columns(small(c));
            w += b - a + 2;
        }
        return std::max(w - 1, 0);
    }
    void text(int x, int y, std::string_view text, bool on = true, Align align = Align::left) {
        if (align == Align::centre) x -= width(text) / 2;
        if (align == Align::right) x -= width(text) - 1;
        for (const char c : text) {
            const auto& g = small(c);
            const auto [a, b] = columns(g);
            for (int r = 0; r < 9; ++r)
                for (int i = a; i <= b; ++i)
                    if (g.rows[r] >> (4 - i) & 1) ink(x + i - a, y + r, on);
            x += b - a + 2;
        }
    }
    /** `text` as it is when it fits `room` dots, else its start and "..". */
    [[nodiscard]] static std::string fitted(std::string text, int room) {
        if (width(text) <= room) return text;
        while (!text.empty() && width(text + "..") > room) text.pop_back();
        while (!text.empty() && text.back() == ' ') text.pop_back();
        return text + "..";
    }
    /** The same cut at its start: ".." and its end, for a path, whose last name says the most. */
    [[nodiscard]] static std::string fittedEnd(std::string text, int room) {
        if (width(text) <= room) return text;
        while (!text.empty() && width(".." + text) > room) text.erase(0, 1);
        return ".." + text;
    }
    /** A name in the large font (10 rows from `y`) when it fits `room` dots, else in the small one. */
    void name(int x, int y, const std::string& name, int room) {
        int w = -1;
        for (const char c : name) {
            const auto* g = large(c);
            if (g == nullptr) return text(x, y + 2, fitted(name, room));
            w += glyphWidth(*g) + 1;
        }
        if (w > room) return text(x, y + 2, fitted(name, room));
        for (const char c : name) {
            const auto& g = *large(c);
            int gx = 0, gy = 0;
            for (const char* r = g.rows; *r != 0; ++r)
                if (*r == '/') gx = 0, ++gy;
                else if (*r == '#') ink(x + gx++, y + gy, true);
                else ++gx;
            x += glyphWidth(g) + 1;
        }
    }

    // --- the parts of a screen ---
    /** An inverted title bar, `page` ("1/2") at its right end when there is one. */
    void title(int y, std::string_view title, std::string_view page = {}) {
        fill({0, y, across_ - 1, y + 8});
        if (page.empty()) return text(across_ / 2, y + 1, title, false, Align::centre);
        text(3, y + 1, title, false);
        text(across_ - 3, y + 1, page, false, Align::right);
    }
    /** One of a row of keys, each sharing its border with the next: filled when it is the one lit. `more`
        draws the arrow that says a second press opens something. */
    void tab(const Box& b, std::string_view name, bool lit, bool more = false) {
        if (lit) fill(b);
        else frame(b);
        text(more ? b.x0 + 3 : (b.x0 + b.x1 + 2 - width(name)) / 2, b.y0 + (b.y1 - b.y0 - 6) / 2, name, !lit);
        if (more) arrow(b.x1 - 5, b.y0 + 5, 0, 1, !lit);
    }
    /** A soft key: its name in a rounded box, centred on `cx`, held inside the screen; its box. */
    Box key(int cx, std::string_view name) {
        const int w = width(name), x = std::clamp(cx - w / 2, 3, across_ - 3 - w);
        const Box b{x - 2, kKeyTop, x + w + 1, kKeyTop + 8};
        key(b, name);
        return b;
    }
    static constexpr int kKeyTop = 55;
    /** A soft key that fills `b`. */
    void key(const Box& b, std::string_view name) {
        fill(b, true);
        text((b.x0 + b.x1 + 2 - width(name)) / 2, b.y0 + (b.y1 - b.y0 - 6) / 2, name, false);
    }
    /** A column of options from row `y`, `step` rows apart, the one set inverted. */
    void options(int cx, const std::vector<std::string>& names, int set, int y, int step) {
        int w = 0;
        for (const auto& n : names) w = std::max(w, width(n));
        const int x = cx - w / 2;
        const auto row = [&](int i) { return y + i * step; };
        if (set >= 0 && set < int(names.size()))
            fill({x - 2, row(set), x + width(names[std::size_t(set)]) + 1, row(set) + 8});
        for (int i = 0; i < int(names.size()); ++i) text(x, row(i) + 1, names[std::size_t(i)], i != set);
    }
    /** A small knob at `v` (0..1) over 270 degrees, its value above it. */
    void knob(int cx, float v, std::string_view value) {
        constexpr int cy = 41, r = 9;
        text(cx, 22, value, true, Align::centre);
        static const auto circle = [] {   // once: a page in motion draws its knobs twice a frame
            std::array<std::pair<int, int>, 360> at{};
            for (int a = 0; a < 360; ++a) {
                const double t = a * std::numbers::pi / 180.0;
                at[std::size_t(a)] = {int(std::lround(r * std::cos(t))), int(std::lround(r * std::sin(t)))};
            }
            return at;
        }();
        for (const auto& [dx, dy] : circle) dot(cx + dx, cy + dy);
        const double t = (-135.0 + 270.0 * std::clamp(v, 0.0f, 1.0f)) * std::numbers::pi / 180.0;
        segment(cx, cy, cx + int(std::lround((r - 2) * std::sin(t))), cy - int(std::lround((r - 2) * std::cos(t))));
    }
    /** A square of 5 x 5 dots: full when `lit`, else its outline. */
    void lamp(int x, int y, bool lit, bool on = true) {
        fill({x, y, x + 4, y + 4}, false, on);
        if (!lit) fill({x + 1, y + 1, x + 3, y + 3}, false, !on);
    }
    /** A drawing from (x, y), its rows in text: a dot for each '#'. */
    template <std::size_t N>
    void drawing(int x, int y, const std::array<std::string_view, N>& rows, bool on = true) {
        for (std::size_t r = 0; r < N; ++r)
            for (std::size_t i = 0; i < rows[r].size(); ++i)
                if (rows[r][i] == '#') ink(x + int(i), y + int(r), on);
    }
    /** An arrow of 5 x 3 dots centred on (cx, cy), pointing along (dx, dy). */
    void arrow(int cx, int cy, int dx, int dy, bool on = true) {
        for (int i = 0; i < 3; ++i)
            for (int j = -i; j <= i; ++j)
                dx != 0 ? dot(cx + dx * (1 - i), cy + j, on) : dot(cx + j, cy + dy * (1 - i), on);
    }
    /** The same in the middle of `b`; none in an empty one. */
    void arrow(const Box& b, int dx, int dy, bool on = true) {
        if (!b.empty()) arrow((b.x0 + b.x1) / 2, (b.y0 + b.y1) / 2, dx, dy, on);
    }

private:
    int across_, down_;
    std::vector<std::uint8_t> dots_;   // not vector<bool>: read dot by dot for every pixel drawn
    int faults_ = 0;

    void ink(int x, int y, bool on) {
        if (x >= 0 && y >= 0 && x < across_ && y < down_ && at(x, y) == on) ++faults_;
        dot(x, y, on);
    }
    [[nodiscard]] static const SmallGlyph& small(char c) {
        for (const auto& g : kSmall)
            if (g.c == c) return g;
        return c == '?' ? kSmall[0] : small('?');
    }
    [[nodiscard]] static const LargeGlyph* large(char c) {
        for (const auto& g : kLarge)
            if (g.c == c) return &g;
        return nullptr;
    }
    /** The first and last column a glyph inks; a space's three. */
    [[nodiscard]] static std::pair<int, int> columns(const SmallGlyph& g) {
        int used = 0;
        for (const auto r : g.rows) used |= r;
        if (used == 0) return {0, 2};
        int a = 0, b = 4;
        while (!(used >> (4 - a) & 1)) ++a;
        while (!(used >> (4 - b) & 1)) --b;
        return {a, b};
    }
    [[nodiscard]] static int glyphWidth(const LargeGlyph& g) { return int(std::string_view(g.rows).find('/')); }
};

}  // namespace nordvst::oled
