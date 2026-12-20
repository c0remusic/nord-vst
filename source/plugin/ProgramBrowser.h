#pragma once
// The browser window over the rack (patch-nav spec, decision 8; tickets 05, 07 and 15), in the displays'
// dots and font (BrowserScreen.h draws it): what to load along the top, with FOLDER and EXIT, the layers
// it can go to at the top of the left column, and groups under them. The groups of the programs and of
// the section presets are their sources, shown a bank at a time: bank tabs and the bank's 64 places under
// them, each with its address. The sounds' groups are Nord's sample categories and piano types
// (nsmp/category.hpp), their items listed on the right. A click on an item opens it and leaves the
// window open; Escape or EXIT puts it away. Typing searches: the right lists every item of the tab whose
// name holds what is typed, in the groups' order, until Escape clears it or a group is chosen.

#include "BrowserScreen.h"
#include "DotsPicture.h"
#include "ns4/slot.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace nordvst {

class ProgramBrowser : public juce::Component {
public:
    struct Group {
        juce::String name;
        // indexes into the names show() is handed; in a grid, one per slot of each bank in
        // order (ns4::kSlotsPerBank each), -1 for an empty slot
        std::vector<int> items;
    };

    // Where item `item` is: its group and its place in it.
    [[nodiscard]] static std::optional<std::pair<std::size_t, std::size_t>> find(const std::vector<Group>& groups, int item) {
        for (std::size_t g = 0; item >= 0 && g < groups.size(); ++g) {
            const auto& items = groups[g].items;
            if (const auto it = std::find(items.begin(), items.end(), item); it != items.end()) return std::pair{g, std::size_t(it - items.begin())};
        }
        return std::nullopt;
    }

    std::function<void(int, bool)> onOpen;   // an item's index in the names, and whether Shift was held
    std::function<void(int)> onTab;    // a tab pressed, its index in oled::kBrowserTabs
    std::function<void(int)> onPlace;  // a layer chosen, its index in what setPlaces() was handed
    std::function<void(int)> onLamp;   // its square pressed
    std::function<void()> onFolder;    // FOLDER
    std::function<void()> onClose;

    explicit ProgramBrowser(juce::Colour ink) : ink_(ink) {
        setOpaque(true);
        setWantsKeyboardFocus(true);
    }

    // Fills the window under tab `tab`, as the banks of a kind of patch or as lists, and opens the group
    // (and the bank) holding `current`, an index into `names` (-1 for none).
    void show(int tab, std::optional<ns4::PatchKind> grid, std::vector<Group> groups, const juce::StringArray& names, int current) {
        tab_ = tab;
        grid_ = grid;
        groups_ = std::move(groups);
        names_.clear();
        for (const auto& n : names) names_.push_back(text(n));
        current_ = current;
        const auto at = find(groups_, current);
        const int group = at ? int(at->first) : groups_.empty() ? -1 : 0;
        groupTop_ = 0;
        scrollGroups(group - groupRows() + 1);   // far enough to show it
        choose(group);
        if (!query_.empty()) search(query_);   // a search goes on over another tab
    }

    [[nodiscard]] const std::string& query() const { return query_; }

    [[nodiscard]] int groupCount() const { return int(groups_.size()); }
    [[nodiscard]] int group() const { return group_; }
    [[nodiscard]] int bank() const { return banked() ? first_ / ns4::kSlotsPerBank : 0; }
    [[nodiscard]] int banks() const { return banked() && group_ >= 0 ? int(items().size()) / ns4::kSlotsPerBank : 0; }

    // The loaded item moved (an item opened, or the panel stepped).
    void setCurrent(int current) {
        if (current == current_) return;
        current_ = current;
        repaint();
    }

    // The layers, and the one the sounds shown go to (-1 for the programs).
    void setPlaces(std::vector<oled::BrowserView::Place> places, int to) {
        for (auto& p : places) p.sound = text(p.sound);
        if (places == places_ && to == to_) return;
        places_ = std::move(places);
        to_ = to;
        repaint();
    }

    // What the window shows, its parts, and a part's place in the window's pixels.
    [[nodiscard]] oled::BrowserView view() const {
        oled::BrowserView v;
        v.tab = tab_;
        v.places = places_;
        v.to = to_;
        v.numbered = grid_ && *grid_ != ns4::PatchKind::program;
        for (const auto& g : groups_)
            v.groups.push_back({text(g.name), int(std::count_if(g.items.begin(), g.items.end(), [](int i) { return i >= 0; }))});
        v.query = query_;
        v.group = query_.empty() ? group_ : -1;
        v.groupTop = groupTop_;
        v.banks = banks();
        v.bank = bank();
        if (query_.empty() && group_ < 0) return v;
        const auto& shown = listed();
        v.total = int(shown.size());
        v.first = first_;
        for (int i = v.first; i < std::min(v.total, v.first + (banked() ? ns4::kSlotsPerBank : oled::kListCells)); ++i) {
            const int item = shown[std::size_t(i)];
            auto name = item >= 0 ? names_[std::size_t(item)] : std::string("-");
            if (banked()) name = ns4::address({*grid_, v.bank, i - v.first}) + " " + name;
            else if (const auto at = grid_ ? find(groups_, item) : std::nullopt)   // a found patch: its place in its source
                name = ns4::address({*grid_, int(at->second) / ns4::kSlotsPerBank, int(at->second) % ns4::kSlotsPerBank}) + " " + name;
            if (item >= 0 && item == current_) v.current = i - v.first;
            v.cells.push_back(std::move(name));
        }
        return v;
    }
    [[nodiscard]] oled::BrowserBoxes boxes() const { return oled::browserBoxes(view()); }
    [[nodiscard]] juce::Rectangle<float> place(const oled::Box& b) const {
        return placed(b, getLocalBounds().toFloat(), oled::kBrowserWidth);
    }

    void paint(juce::Graphics& g) override {
        g.fillAll(kGlass);
        picture_.draw(g, oled::browserScreen(view()), getLocalBounds().toFloat(), ink_);
    }

    void mouseDown(const juce::MouseEvent& e) override {
        const auto b = boxes();
        const auto hit = [&](const oled::Box& box) { return place(box).contains(e.position); };
        const auto among = [&](const auto& parts) {
            const auto it = std::find_if(parts.begin(), parts.end(), hit);
            return it == parts.end() ? -1 : int(it - parts.begin());
        };
        if (const int t = among(b.tabs); t >= 0) {
            if (onTab) onTab(t);
        } else if (const int lamp = among(b.lamps); lamp >= 0) {
            if (onLamp) onLamp(lamp);
        } else if (const int place = among(b.places); place >= 0) {
            if (onPlace) onPlace(place);
        } else if (hit(b.folder)) {
            if (onFolder) onFolder();
        } else if (hit(b.exit)) {
            if (onClose) onClose();
        } else if (hit(b.back)) {
            scrollList(-1);
        } else if (hit(b.on)) {
            scrollList(1);
        } else if (hit(b.groupsUp)) {
            scrollGroups(-kGroupStep);
        } else if (hit(b.groupsDown)) {
            scrollGroups(kGroupStep);
        } else if (const int r = among(b.groups); r >= 0) {
            query_.clear();
            choose(groupTop_ + r);
        } else if (const int bank = among(b.banks); bank >= 0) {
            first_ = bank * ns4::kSlotsPerBank;
            repaint();
        } else if (const int c = among(b.cells); c >= 0) {
            if (const int item = listed()[std::size_t(first_ + c)]; item >= 0 && onOpen) onOpen(item, e.mods.isShiftDown());
        }
    }

    // Over the groups, a notch moves a few; over a list, a column.
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override {
        constexpr float notch = 0.2f;   // a mouse's wheel sends more a notch, a touchpad less at a time
        wheel_ += wheel.deltaY;
        if (std::abs(wheel_) < notch) return;
        const int direction = wheel_ > 0.0f ? -1 : 1;
        wheel_ = 0.0f;
        if (e.position.x < place({oled::kBrowserSplit, 0, oled::kBrowserSplit, 0}).getX()) scrollGroups(direction * 3);
        else scrollList(direction);
    }

    // Escape clears the search, or puts the window away when there is none; a character extends it.
    bool keyPressed(const juce::KeyPress& key) override {
        if (key == juce::KeyPress::escapeKey) {
            if (!query_.empty()) search({});
            else if (onClose) onClose();
            return true;
        }
        if (key == juce::KeyPress::backspaceKey) {
            if (!query_.empty()) search(query_.substr(0, query_.size() - 1));
            return true;
        }
        const auto c = key.getTextCharacter();
        if (c < ' ' || c > '~' || key.getModifiers().isCommandDown()) return false;
        search(query_ + char(c));
        return true;
    }
    // The letters are the search's, not the computer keyboard's notes (the editor's).
    bool keyStateChanged(bool) override { return true; }

private:
    static constexpr int kGroupStep = 10;

    static std::string text(const juce::String& name) { return oled::shown(name.toStdString()); }

    // Opens group `g`, at the bank or the column of the loaded item when it holds it.
    void choose(int g) {
        group_ = g;
        first_ = 0;
        if (const auto at = find(groups_, current_); at && int(at->first) == g) {
            if (grid_) first_ = int(at->second) / ns4::kSlotsPerBank * ns4::kSlotsPerBank;
            else scrollList(int(at->second) / oled::kListRows);
        }
        repaint();
    }
    // The tab's items whose name holds `query`, case aside; the groups' again when it is empty.
    void search(std::string query) {
        query_ = std::move(query);
        found_.clear();
        first_ = 0;
        if (query_.empty()) {
            choose(group_);
            return;
        }
        const auto wanted = juce::String(query_).toLowerCase();
        for (const auto& g : groups_)
            for (const int item : g.items)
                if (item >= 0 && juce::String(names_[std::size_t(item)]).toLowerCase().contains(wanted)
                    && std::find(found_.begin(), found_.end(), item) == found_.end())
                    found_.push_back(item);
        repaint();
    }
    void scrollList(int columns) {
        if (banked() || (query_.empty() && group_ < 0)) return;
        const int hidden = juce::jmax(0, int(listed().size()) - oled::kListCells);
        const int last = (hidden + oled::kListRows - 1) / oled::kListRows;   // the column that shows the end
        first_ = juce::jlimit(0, last, first_ / oled::kListRows + columns) * oled::kListRows;
        repaint();
    }
    void scrollGroups(int rows) {
        groupTop_ = juce::jlimit(0, juce::jmax(0, int(groups_.size()) - groupRows()), groupTop_ + rows);
        repaint();
    }
    [[nodiscard]] int groupRows() const { return oled::groupRows(int(groups_.size()), int(places_.size())); }
    [[nodiscard]] const std::vector<int>& items() const { return groups_[std::size_t(group_)].items; }
    // What the right shows: what was found, or the group's items.
    [[nodiscard]] const std::vector<int>& listed() const { return query_.empty() ? items() : found_; }
    // Shown a bank at a time: a grid's group, outside a search.
    [[nodiscard]] bool banked() const { return grid_.has_value() && query_.empty(); }

    juce::Colour ink_;
    int tab_ = 0;
    std::optional<ns4::PatchKind> grid_;   // none over a list
    std::vector<oled::BrowserView::Place> places_;
    int to_ = -1;
    std::vector<Group> groups_;
    std::vector<std::string> names_;
    int current_ = -1, group_ = -1;
    int groupTop_ = 0, first_ = 0;   // the first group shown, and the first of listed(): a bank's, or a column's
    std::string query_;               // what is typed
    std::vector<int> found_;          // the items whose name holds it
    float wheel_ = 0.0f;              // turned and not yet a notch
    DotsPicture picture_;
};

}  // namespace nordvst
