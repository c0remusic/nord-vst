#pragma once
// The MENU display's list: kRows names around the current one, which the browser walks
// (programs, or the samples or pianos, whose MENU row a click opened), and the Stage 4's three
// sorts of it (manual p. 41, LIST OPTIONS). Framework-free, tested by tests/menu_list_test.cpp.

#include <algorithm>
#include <cctype>
#include <compare>
#include <numeric>
#include <string>
#include <vector>

namespace nordvst::menu {

inline constexpr int kRows = 4;

// The list index the display's first row shows: `current` in the second row, the window held
// inside the list at its ends (no wrap, so no name shows twice in a short list); 0 when the list
// is shorter than the window or `current` is not in it (-1).
[[nodiscard]] inline int windowStart(int current, int count) {
    if (count <= kRows || current < 0) return 0;
    return std::clamp(current - 1, 0, count - kRows);
}

// The list index row `row` shows, or -1 for a row past the list's end or outside the window.
[[nodiscard]] inline int itemAt(int row, int current, int count) {
    if (row < 0 || row >= kRows) return -1;
    const int index = windowStart(current, count) + row;
    return index < count ? index : -1;
}

enum class Sort { num, abc, cat };   // as they come (a program's bank order), by name, by category then name
inline constexpr int kSorts = 3;
// Whether the sort makes groups, which a second press of its key shows.
[[nodiscard]] constexpr bool grouped(Sort s) { return s != Sort::num; }

struct Item {
    std::string name, category;   // an empty category: none
};
// Items that follow each other in the list: a first character's (abc) or a category's (cat).
struct Group {
    std::string name;
    int first = 0, count = 0;
};
struct Listed {
    std::vector<int> order;      // the items, as the list shows them
    std::vector<Group> groups;   // none in num
};

// `items` sorted, whatever their letters' case; the items of no category come last.
[[nodiscard]] inline Listed listed(const std::vector<Item>& items, Sort sort) {
    Listed l;
    l.order.resize(items.size());
    std::iota(l.order.begin(), l.order.end(), 0);
    if (!grouped(sort)) return l;
    struct Key {   // in the order it sorts by
        bool none;
        std::string group, name;
        auto operator<=>(const Key&) const = default;
    };
    std::vector<Key> keys;
    for (const auto& item : items) {
        auto name = item.name;
        for (auto& c : name) c = char(std::toupper(static_cast<unsigned char>(c)));
        auto group = sort == Sort::abc ? name.substr(0, 1) : item.category;
        keys.push_back({group.empty(), std::move(group), std::move(name)});
    }
    std::stable_sort(l.order.begin(), l.order.end(), [&](int a, int b) { return keys[std::size_t(a)] < keys[std::size_t(b)]; });
    for (int i = 0; i < int(l.order.size()); ++i) {
        const auto& key = keys[std::size_t(l.order[std::size_t(i)])];
        const std::string name = key.none ? "No category" : key.group;
        if (l.groups.empty() || l.groups.back().name != name) l.groups.push_back({name, i, 0});
        ++l.groups.back().count;
    }
    return l;
}

// The group that row `row` of the list is in; -1 for no row (-1), or a list without groups.
[[nodiscard]] inline int groupOf(const Listed& l, int row) {
    if (row < 0) return -1;
    const auto after = std::find_if(l.groups.begin(), l.groups.end(), [&](const Group& g) { return g.first > row; });
    return int(after - l.groups.begin()) - 1;
}

// What the display shows of `l`, a row each: its groups (`byGroup`) or its items. The drawing, the
// click and the steps all go through these three.
[[nodiscard]] inline int rows(const Listed& l, bool byGroup) { return int(byGroup ? l.groups.size() : l.order.size()); }
// The row of `item`, or of its group; -1 when the list does not hold it.
[[nodiscard]] inline int rowOf(const Listed& l, int item, bool byGroup) {
    const auto at = std::find(l.order.begin(), l.order.end(), item);
    const int row = at == l.order.end() ? -1 : int(at - l.order.begin());
    return byGroup ? groupOf(l, row) : row;
}
// The item row `row` opens: its own, or its group's first.
[[nodiscard]] inline int itemOf(const Listed& l, int row, bool byGroup) {
    return l.order[std::size_t(byGroup ? l.groups[std::size_t(row)].first : row)];
}

// The row after `row` (direction 1) or before it (-1) among `count`, round at the ends; the first or
// the last from none (-1).
[[nodiscard]] inline int next(int row, int count, int direction) {
    if (row < 0) return direction > 0 ? 0 : count - 1;
    return (row + direction + count) % count;
}

}  // namespace nordvst::menu
