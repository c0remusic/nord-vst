// The MENU display's list window (source/plugin/MenuList.h).

#include "../source/plugin/MenuList.h"

#include <cstdio>
#include <string>

namespace m = nordvst::menu;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}
}  // namespace

int main() {
    std::printf("MENU list\n");
    check(m::kRows == 4, "four rows");
    check(m::windowStart(50, 1151) == 49 && m::itemAt(1, 50, 1151) == 50, "the current item sits in the second row");
    check(m::windowStart(0, 1151) == 0 && m::itemAt(0, 0, 1151) == 0, "at the list's start the window stops at item 0");
    check(m::windowStart(1150, 1151) == 1147 && m::itemAt(3, 1150, 1151) == 1150,
          "at its end the last row shows the last item");
    check(m::itemAt(1, 1, 2) == 1 && m::itemAt(2, 1, 2) == -1, "a list shorter than the window leaves its rows empty");
    check(m::windowStart(-1, 1151) == 0, "an item not in the list shows the list's start");
    check(m::itemAt(4, 50, 1151) == -1 && m::itemAt(-1, 50, 1151) == -1, "calibration: rows outside the window show nothing");
    check(m::itemAt(0, 0, 0) == -1, "an empty list shows nothing");

    // the Stage 4's sorts
    const std::vector<m::Item> items{{"pad 2", "Synth Pad"}, {"Organ", "Organ/Acc"}, {"mine", ""}, {"Pad 1", "Synth Pad"}, {"808", "Bass"}};
    const auto num = m::listed(items, m::Sort::num), abc = m::listed(items, m::Sort::abc), cat = m::listed(items, m::Sort::cat);
    check(num.order == std::vector<int>{0, 1, 2, 3, 4} && num.groups.empty() && m::groupOf(num, 2) == -1, "Num: as they come, no group");
    check(abc.order == std::vector<int>{4, 2, 1, 3, 0}, "Abc: by name, whatever the case");
    check(cat.order == std::vector<int>{4, 1, 3, 0, 2}, "Cat: by category then name, those with none last");
    const auto names = [](const m::Listed& l) {
        std::string s;
        for (const auto& g : l.groups) s += g.name + " " + std::to_string(g.first) + "+" + std::to_string(g.count) + ", ";
        return s;
    };
    check(names(abc) == "8 0+1, M 1+1, O 2+1, P 3+2, ", "Abc's groups are the first characters: " + names(abc));
    check(names(cat) == "Bass 0+1, Organ/Acc 1+1, Synth Pad 2+2, No category 4+1, ", "Cat's are the categories: " + names(cat));
    check(m::groupOf(cat, 0) == 0 && m::groupOf(cat, 2) == 2 && m::groupOf(cat, 3) == 2 && m::groupOf(cat, 4) == 3 && m::groupOf(cat, -1) == -1,
          "a row is in the group that holds it");
    check(m::listed({}, m::Sort::cat).order.empty(), "nothing to sort");
    check(m::rows(cat, false) == 5 && m::rows(cat, true) == 4, "the rows are the items, or the groups");
    check(m::rowOf(cat, 0, false) == 3 && m::rowOf(cat, 0, true) == 2 && m::rowOf(cat, 9, false) == -1 && m::rowOf(cat, -1, true) == -1,
          "an item's row, and its group's");
    check(m::itemOf(cat, 3, false) == 0 && m::itemOf(cat, 3, true) == 2, "a row opens its item, a group's its first");
    check(m::next(1, 4, 1) == 2 && m::next(3, 4, 1) == 0 && m::next(0, 4, -1) == 3 && m::next(-1, 4, 1) == 0 && m::next(-1, 4, -1) == 3,
          "a step goes round, and from none to the first or the last");
    std::printf("%s\n", failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
