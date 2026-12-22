// The browser window (patch-nav ticket 05, spec decision 8), on the real editor at the rack's 1x
// scale: bank tabs A..H over a bank's 64 places, in the displays' dots (ticket 15); the layers a sound
// goes to at the left, and the section presets in their banks (ticket 07); every factory
// name fits its place uncut; a click on one loads that program and leaves the window open; a bank
// tab shows its bank; the Piano and Sample tabs list the sounds, a long list a column at a time; a
// patch dropped in the patch folder while the window is open is
// there once it closes (ticket 02's rescan).
//
// The editor gets a patch folder of its own in the temporary directory, deleted after. Skipped
// without the factory programs.

#include "../source/plugin/PluginEditor.h"
#include "../source/plugin/PluginProcessor.h"
#include "../source/plugin/RackLayout.h"
#include "temp_folder.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    std::cout << (ok ? "  ok    " : "  FAIL  ") << what << '\n';
    if (!ok) ++failures;
}

juce::MouseEvent press(juce::Component& on, juce::Point<float> at, juce::ModifierKeys keys = {}) {
    const auto now = juce::Time::getCurrentTime();
    return {juce::Desktop::getInstance().getMainMouseSource(), at, keys,
            juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
            juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX,
            juce::MouseInputSource::defaultTiltY, &on, &on, now, at, now, 1, false};
}

nordvst::ProgramBrowser* browserOf(juce::Component& editor) {
    for (auto* c : editor.getChildren())
        if (auto* b = dynamic_cast<nordvst::ProgramBrowser*>(c)) return b;
    return nullptr;
}

// Waits for the load under way (openLater), a minute at most.
void settle(NordVstProcessor& processor) {
    for (int waited = 0; processor.opening() && waited < 60000; waited += 50) juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
}

// A click on a part of the window.
void click(nordvst::ProgramBrowser& browser, const nordvst::oled::Box& part, juce::ModifierKeys keys = {}) {
    const auto e = press(browser, browser.place(part).getCentre(), keys);
    browser.mouseDown(e);
    browser.mouseUp(e);
}

// Whether no part a click hits is over another, or past the sheet.
bool clear(const nordvst::oled::BrowserBoxes& b) {
    std::vector<nordvst::oled::Box> all{b.folder, b.exit, b.search, b.back, b.on, b.groupsUp, b.groupsDown};
    all.insert(all.end(), b.groups.begin(), b.groups.end());
    all.insert(all.end(), b.cells.begin(), b.cells.end());
    all.insert(all.end(), b.places.begin(), b.places.end());
    all.insert(all.end(), b.lamps.begin(), b.lamps.end());
    for (auto key : b.tabs) --key.x1, all.push_back(key);    // each shares its border with the next
    for (auto key : b.banks) --key.x1, all.push_back(key);
    std::erase_if(all, [](const auto& box) { return box.empty(); });
    for (std::size_t i = 0; i < all.size(); ++i) {
        const auto& p = all[i];
        if (p.x0 < 0 || p.y0 < 0 || p.x1 >= nordvst::oled::kBrowserWidth || p.y1 >= nordvst::oled::kBrowserHeight) return false;
        for (std::size_t j = 0; j < i; ++j)
            if (p.x0 <= all[j].x1 && all[j].x0 <= p.x1 && p.y0 <= all[j].y1 && all[j].y0 <= p.y1) return false;
    }
    return true;
}

}  // namespace

int main() {
    namespace ns4 = nordvst::ns4;
    namespace ol = nordvst::oled;
    juce::ScopedJuceInitialiser_GUI gui;
    const TempFolder temp("nordvst_browser_test");
    const juce::File patches(temp.path.wstring().c_str());

    const auto library = NordVstProcessor::scanPatches(patches);
    if (library.empty() || library[0].of(ns4::PatchKind::program).empty()) {
        std::cout << "  skipped: no factory programs\n";
        return 0;
    }
    const auto& factory = library[0].of(ns4::PatchKind::program);
    const auto fileAt = [&](int bank, int slot) { return juce::File(factory[std::size_t(bank)][std::size_t(slot)].wstring().c_str()); };

    NordVstProcessor processor;
    processor.setPatchFolder(patches);
    NordVstEditor editor(processor);
    editor.setSize(int(nordvst::rack::kRackWidth), int(nordvst::rack::kRackHeight));   // the rack's 1x
    editor.openBrowser();
    auto* browser = browserOf(editor);
    check(browser != nullptr && browser->isVisible(), "BROWSE opens the window");
    if (browser == nullptr) return 1;

    check(browser->banks() == ns4::kProgramBanks && browser->group() == 0, "the programs: Usine's 8 banks");
    const auto menu = editor.menuParts().list;   // a part of the MENU display: its dots are the window's
    const auto menuBox = ol::menuBoxes(false, 0, 0, false).list;
    check(std::abs(browser->place({0, 0, 0, 0}).getWidth() - menu.getWidth() / float(menuBox.x1 - menuBox.x0 + 1)) < 0.02f,
          "a dot of the window is a dot of the MENU display");
    check(editor.getLocalBounds().contains(browser->getBounds()), "the window is inside the rack");

    // every bank of the factory: the parts inside the sheet, clear of each other, and no name cut
    int cut = 0, faults = 0;
    for (int b = 0; b < browser->banks(); ++b) {
        click(*browser, browser->boxes().banks[std::size_t(b)]);
        check(browser->bank() == b, "bank tab " + std::string(1, char('A' + b)) + " shows its bank");
        const auto v = browser->view();
        const auto boxes = browser->boxes();
        for (std::size_t i = 0; i < v.cells.size(); ++i)
            cut += ol::Oled::fitted(v.cells[i], ol::cellRoom(boxes.cells[i])) != v.cells[i];
        faults += ol::browserScreen(v).faults();
    }
    check(cut == 0 && faults == 0, std::to_string(cut) + " factory names cut, " + std::to_string(faults) + " dots out of place");
    click(*browser, browser->boxes().banks[0]);
    check(browser->view().cells[2] == "A:13 Felt Upright", "a place shows its address and its name: " + browser->view().cells[2]);
    check(clear(browser->boxes()), "no part over another");

    // a click on A:13 (page 1, position 3) loads it; the window stays
    click(*browser, browser->boxes().cells[2]);
    settle(processor);
    check(processor.programFile() == fileAt(0, 2), "a click on A:13 loads " + fileAt(0, 2).getFileName().toStdString());
    check(browser->isVisible() && browser->view().current == 2, "and the window stays open, the program framed");
    // the tabs: the sounds in their lists, then the programs again
    for (int waited = 0; editor.readingHeads() && waited < 60000; waited += 10)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
    click(*browser, browser->boxes().tabs[1]);
    check(browser->view().tab == 1 && browser->banks() == 0 && browser->groupCount() > 0, "Piano: the pianos, in lists");
    click(*browser, browser->boxes().tabs[3]);
    check(browser->view().tab == 3 && browser->groupCount() > 1, "Sample: the samples, by category");
    // the longest category, a column at a time: every item shown once, in order
    int longest = 0;
    auto v = browser->view();
    for (int g = 0; g < int(v.groups.size()); ++g)
        if (v.groups[std::size_t(g)].count > v.groups[std::size_t(longest)].count) longest = g;
    for (int i = 0; i < 4 && longest - browser->view().groupTop >= ol::groupRows(int(v.groups.size()), nordvst::places::kCount); ++i)
        click(*browser, browser->boxes().groupsDown);
    click(*browser, browser->boxes().groups[std::size_t(longest - browser->view().groupTop)]);
    v = browser->view();
    check(v.group == longest && v.total == v.groups[std::size_t(longest)].count, "a click on a category opens it: " + v.groups[std::size_t(longest)].name);
    if (v.total > ol::kListCells) {
        std::vector<std::string> seen(v.cells.begin(), v.cells.end());
        int worst = 0;
        for (int turns = 0; turns < 50 && v.first + int(v.cells.size()) < v.total; ++turns) {
            click(*browser, browser->boxes().on);
            const int before = v.first;
            v = browser->view();
            check(v.first == before + ol::kListRows, "►: one column on");
            seen.insert(seen.end(), v.cells.begin() + std::min<std::ptrdiff_t>(ol::kListRows, std::ssize(v.cells)), v.cells.end());
            worst += ol::browserScreen(v).faults();
            check(clear(browser->boxes()), "no part over another in a list");
        }
        check(int(seen.size()) == v.total && worst == 0, std::to_string(seen.size()) + " of " + std::to_string(v.total) + " items shown");
        const int last = v.first;
        click(*browser, browser->boxes().on);
        check(browser->view().first == last, "► at the end stays there");
        click(*browser, browser->boxes().back);
        check(browser->view().first == last - ol::kListRows, "◄: one column back");
    }
    // the layers (ticket 07): a click on one chooses it and goes to its tab, its square turns it on and
    // off, and what is clicked then goes to it and to no other
    namespace pl = nordvst::places;
    const auto value = [&](const char* id) { return processor.state().getRawParameterValue(id)->load(); };
    const auto load = [&](const ol::Box& part) {
        click(*browser, part);
        settle(processor);
        editor.onFrame();   // which shows what landed
    };
    const auto held = [&] { return std::array{processor.synthPreset(0), processor.synthPreset(1), processor.synthPreset(2)}; };
    const auto& presets = library[0].of(ns4::PatchKind::synthPreset);
    check(browser->view().places.size() == std::size_t(pl::kCount), "a row a layer");
    for (int place = 0; place < pl::kCount; ++place) {
        const auto& p = pl::kPlaces[place];
        const std::string name = p.name;
        click(*browser, browser->boxes().places[std::size_t(place)]);
        v = browser->view();
        check(v.to == place && v.tab == (p.piano ? 1 : 3), name + " chosen: the window says so, on its last tab");
        click(*browser, browser->boxes().lamps[std::size_t(place)]);
        const bool was = v.places[std::size_t(place)].on;
        check(browser->view().places[std::size_t(place)].on != was && pl::lit(place, [&](std::string_view id) { return value(std::string(id).c_str()); }) != was,
              name + ": its square turns it " + (was ? "off" : "on"));
        if (p.piano || presets.empty()) continue;
        click(*browser, browser->boxes().tabs[4]);
        v = browser->view();
        check(v.tab == 4 && v.to == place && v.banks == int(presets.size()) && v.numbered, "Synth preset: " + std::to_string(v.banks) + " banks, for " + name);
        check(clear(browser->boxes()) && ol::browserScreen(v).faults() == 0, "no part over another, nothing cut short");
        const int cell = 3 + p.layer;
        const auto before = held();
        load(browser->boxes().cells[std::size_t(cell)]);
        auto want = before;
        want[std::size_t(p.layer)] = juce::File(presets[0][std::size_t(cell)].wstring().c_str());
        check(held() == want && value(p.on) > 0.5f,
              v.cells[std::size_t(cell)] + " on " + name + " alone, lit");
        v = browser->view();
        check(v.current == cell && v.cells[std::size_t(cell)].ends_with(v.places[std::size_t(place)].sound), "framed, and named beside its layer");
        click(*browser, browser->boxes().tabs[3]);   // Sample, for the next layer
    }
    // Shift + a sample: KEEP EDITS (ticket 28)
    {
        const int layer = pl::kPlaces[browser->view().to].layer;
        const std::string freq = std::string("synth.") + char('a' + layer) + ".filter.freq";
        const auto pick = [&](int cell, juce::ModifierKeys keys) {
            processor.state().getParameter(freq)->setValueNotifyingHost(0.25f);
            click(*browser, browser->boxes().cells[std::size_t(cell)], keys);
            settle(processor);
            return value(freq.c_str());
        };
        const auto was = processor.loadedName(layer);
        const int first = browser->view().current == 0 ? 1 : 0;
        const float kept = pick(first, juce::ModifierKeys::shiftModifier);
        check(kept == 0.25f && processor.loadedName(layer) != was, "Shift + a sample: " + processor.loadedName(layer).toStdString() + ", the settings stay");
        check(pick(first + 1, {}) == 1.0f, "a sample clicked: its own settings");
        editor.onFrame();
    }
    const auto synthA = std::size_t(pl::index(false, 0));
    const bool lit = browser->view().places[synthA].on;
    processor.state().getParameter("synth.a.on")->setValueNotifyingHost(lit ? 0.0f : 1.0f);
    editor.onFrame();
    check(browser->view().places[synthA].on != lit, "a layer the host turns on or off shows it");
    click(*browser, browser->boxes().tabs[2]);
    check(browser->view().tab == 2 && browser->view().numbered && browser->view().to == pl::index(true, 1), "Piano preset: in banks, for Piano B, PIANO's last chosen");
    click(*browser, browser->boxes().tabs[0]);
    check(browser->view().to == -1, "the programs go to no one layer");
    check(browser->banks() == ns4::kProgramBanks && browser->view().tab == 0, "Program: the banks again");
    bool asked = false;
    const auto folder = std::exchange(browser->onFolder, [&] { asked = true; });
    click(*browser, browser->boxes().folder);
    check(asked, "FOLDER asks for the patch folder");
    browser->onFolder = folder;

    // a name too long for its row or its cell: cut there, whole on hover, off its part; one that fits has none
    {
        nordvst::ProgramBrowser names(juce::Colours::white);
        names.setSize(ol::kBrowserWidth * 2, ol::kBrowserHeight * 2);
        const juce::String group = "Brandon Coleman Signature Synths", item = "Brandon Coleman Signature Clavinet Wah Bass";
        names.show(3, std::nullopt, {{group, {0, 1}}, {"Keys", {1}}}, {item, "Bass"}, -1);
        names.setPlaces({{"SYNTH A", "Brandon Coleman Clavinet", true}}, 0);
        const auto b = names.boxes();
        const auto at = [&](const ol::Box& part) { return names.hintAt(names.place(part).getCentre()); };
        check(at(b.groups[0]).name == group.toStdString() && at(b.cells[0]).name == item.toStdString() && at(b.places[0]).name == "Brandon Coleman Clavinet",
              "a cut name is whole on hover: a group's, an item's, a layer's sound");
        check(at(b.groups[0]).part.y0 == b.groups[0].y0, "with the part it is on");
        check(at(b.groups[1]).name.empty() && at(b.cells[1]).name.empty() && at(b.exit).name.empty(), "a name that fits has none");
    }
    {
        const auto exit = browser->place(browser->boxes().exit).getSmallestIntegerContainer();
        browser->onHover(exit);
        nordvst::HoverTip* tip = nullptr;
        for (auto* c : editor.getChildren())
            if (auto* t = dynamic_cast<nordvst::HoverTip*>(c)) tip = t;
        if (tip == nullptr) std::abort();
        tip->displayTip({}, "Brandon Coleman Signature Synths");
        const auto part = exit + browser->getPosition();
        const int under = tip->getY() - part.getBottom();
        check(tip->isVisible() && under >= 0 && under < part.getHeight() && editor.getLocalBounds().contains(tip->getBounds())
                  && editor.getIndexOfChildComponent(tip) > editor.getIndexOfChildComponent(browser),
              "it shows over the window, right under its part");
        tip->hideTip();
    }

    // more groups than the column holds: ▲ ▼ reach the last
    {
        nordvst::ProgramBrowser many(juce::Colours::white);
        many.setSize(ol::kBrowserWidth * 2, ol::kBrowserHeight * 2);
        std::vector<nordvst::ProgramBrowser::Group> groups;
        juce::StringArray names;
        for (int g = 0; g < 40; ++g) groups.push_back({"Folder_" + juce::String(g), {g}}), names.add("Sound " + juce::String(g));
        many.show(3, {}, groups, names, -1);
        check(many.view().groups[3].name == "Folder 3", "an underscore is shown as a space");
        for (int i = 0; i < 4; ++i) click(many, many.boxes().groupsDown);
        check(clear(many.boxes()) && ol::browserScreen(many.view()).faults() == 0, "the groups' arrows have their place");
        click(many, many.boxes().groups[ol::kGroupRows - 2]);
        check(many.group() == 39, "▼ reaches the last group: " + std::to_string(many.group()));
        // the wheel: down and up over the groups, then over a long list, half a notch at a time
        const auto wheel = [&](const ol::Box& over, float by) {
            many.mouseWheelMove(press(many, many.place(over).getCentre()), {0.0f, by, false, false, false});
        };
        const int top = many.view().groupTop;
        wheel(many.boxes().groups[0], 0.25f);
        check(many.view().groupTop == top - 3, "a notch over the groups moves three");
        for (int i = 0; i < 100; ++i) names.add("More " + juce::String(i)), groups[39].items.push_back(40 + i);
        many.show(3, {}, groups, names, 39);
        wheel(many.boxes().cells[0], -0.1f);
        check(many.view().first == 0, "half a notch over a list does not move it");
        wheel(many.boxes().cells[0], -0.1f);
        check(many.view().first == ol::kListRows, "the other half moves it a column");
        many.show(3, {}, groups, names, 139);
        check(many.view().current >= 0 && many.view().cells[std::size_t(many.view().current)] == "More 99", "the loaded sound is in view in a long list");
        many.show(3, {}, groups, names, 35);
        const auto shown = many.view();
        check(shown.group == 35 && shown.groupTop <= 35 && 35 < shown.groupTop + ol::groupRows(40, 0), "the loaded sound's group is in view");

        // a click in SEARCH takes the keyboard; until then a key that types is the host's
        const auto types = [&](const juce::String& text) {   // whether each letter was taken
            return std::all_of(text.begin(), text.end(), [&](juce::juce_wchar c) { return many.keyPressed(juce::KeyPress(int(c), {}, c)) && many.keyStateChanged(true); });
        };
        const auto passes = [&](const juce::String& text) {   // whether none was, and nothing moved
            const auto before = many.view();
            const bool none = std::none_of(text.begin(), text.end(), [&](juce::juce_wchar c) { return many.keyPressed(juce::KeyPress(int(c), {}, c)) || many.keyStateChanged(true); });
            const auto now = many.view();
            return none && !now.typing && now.query == before.query && now.group == before.group && now.cells == before.cells;
        };
        const auto key = [&](int code) { return many.keyPressed(juce::KeyPress(code)); };
        int opened = -1;
        bool closed = false;
        check(passes("a ") && !key(juce::KeyPress::backspaceKey) && !key(juce::KeyPress::returnKey), "the window open, nothing clicked: a letter, the space bar, Backspace and Enter go to the host");
        const auto idle = ol::browserScreen(many.view());
        click(many, many.boxes().search);
        const auto lit = ol::browserScreen(many.view());
        check(many.view().typing && lit != idle && lit.faults() == 0, "a click in SEARCH takes the keyboard, and the box shows it");
        check(key(juce::KeyPress::escapeKey) && passes("a "), "Escape in the empty box gives it back");
        click(many, many.boxes().search);
        check(types("Sound 7") && key(juce::KeyPress::returnKey) && passes("a ") && many.view().query == "Sound 7" && many.view().total == 1, "Enter gives it back, the filter stays");
        click(many, many.boxes().search);
        check(many.view().query == "Sound 7" && key(juce::KeyPress::escapeKey) && many.view().query.empty() && many.view().typing && key(juce::KeyPress::escapeKey) && passes("a "),
              "Escape clears the text first, then gives it back");
        click(many, many.boxes().search);
        check(types("Sound"), "typed again");
        if (!many.boxes().cells.empty()) click(many, many.boxes().cells[0]);
        check(passes("a ") && many.view().query == "Sound", "so does a click on a sound, the filter kept");
        int taken = 0;
        many.onTyping = [&] { ++taken; };
        click(many, many.boxes().search);
        many.focusLost(juce::Component::focusChangedDirectly);
        check(passes("a ") && taken == 1, "so does the keyboard going to another window; taking it was said once");
        many.setVisible(true);
        click(many, many.boxes().search);
        many.setVisible(false);
        check(passes("a "), "so does closing");
        check(key(juce::KeyPress::escapeKey) && many.view().query.empty(), "Escape outside the box clears the filter too");

        // what is typed searches the tab, case aside; Backspace and Escape take it back
        const auto type = [&](const juce::String& text) {
            click(many, many.boxes().search);
            types(text);
        };
        many.onOpen = [&](int item, bool) { opened = item; };
        many.onClose = [&] { closed = true; };
        type("more 9");
        auto found = many.view();
        check(found.query == "more 9" && found.total == 11 && found.cells.size() == 11 && found.cells[0] == "More 9" && found.group == -1,
              "\"more 9\" finds More 9 and More 90..99, no group lit: " + std::to_string(found.total));
        check(clear(many.boxes()) && ol::browserScreen(found).faults() == 0, "the search box has its place");
        if (!many.boxes().cells.empty()) click(many, many.boxes().cells[0]);
        check(opened == 49, "a found sound opens: " + std::to_string(opened));
        click(many, many.boxes().search);
        key(juce::KeyPress::backspaceKey);
        found = many.view();
        check(found.query == "more " && found.total == 100 && !many.boxes().on.empty(), "Backspace widens it to the 100 Mores, a column at a time");
        click(many, many.boxes().on);
        check(many.view().first == ol::kListRows, "► moves a found list a column");
        type("x");
        check(many.view().total == 0 && many.view().cells.empty(), "nothing found: nothing listed");
        key(juce::KeyPress::escapeKey);
        check(many.view().query.empty() && many.view().group == 35 && !closed, "Escape clears the search and keeps the window");
        type("sound 3");
        click(many, many.boxes().groups[0]);
        check(many.view().query.empty() && many.group() == many.view().groupTop, "choosing a group ends the search");
    }

    // a search over the programs: a found one carries its place in its source
    editor.openBrowser();
    const auto a13 = fileAt(0, 2).getFileNameWithoutExtension();
    click(*browser, browser->boxes().search);
    editor.mouseDown(press(editor, {2.0f, 2.0f}));
    check(!browser->view().typing, "a click on the panel gives the keyboard back");
    click(*browser, browser->boxes().search);
    for (const auto c : a13) browser->keyPressed(juce::KeyPress(int(c), {}, c));
    const auto searched = browser->view();
    check(searched.banks == 0 && std::find(searched.cells.begin(), searched.cells.end(), "A:13 " + ol::shown(a13.toStdString())) != searched.cells.end(),
          "typing A:13's name lists it as A:13: " + std::to_string(searched.total) + " found");
    browser->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
    check(browser->isVisible() && browser->view().banks > 0, "Escape gives the banks back");
    browser->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
    check(browser->isVisible() && !browser->view().typing, "again, the keyboard");

    // a patch dropped while the window is open: there once it closes
    const int sources = browser->groupCount();
    const auto dropped = patches.getChildFile("Dropped");
    check(dropped.createDirectory() && fileAt(0, 0).copyFileTo(dropped.getChildFile(fileAt(0, 0).getFileName())),
          "a patch dropped in a new folder of the patch folder");
    // and a folder of section presets only: no program, so no group under Program
    juce::File preset;
    for (const auto& bank : library[0].of(ns4::PatchKind::pianoPreset))
        for (const auto& slot : bank)
            if (preset == juce::File() && !slot.empty()) preset = juce::File(slot.wstring().c_str());
    const auto presetsOnly = patches.getChildFile("Presets only");
    check(preset.existsAsFile() && presetsOnly.createDirectory() && preset.copyFileTo(presetsOnly.getChildFile(preset.getFileName())),
          "a folder of piano presets only, dropped too");
    browser->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
    check(!browser->isVisible(), "Escape puts the window away");
    editor.openBrowser();
    check(browser->groupCount() == sources + 1, "a patch dropped while it was open is listed after closing");

    // the favourites (post-v1 ticket 09): a star on each item, one list for every instance, their own tab
    {
        const TempFolder own("nordvst_browser_settings");
        const auto settings = juce::File(own.path.wstring().c_str()).getChildFile("settings.xml");
        NordVstProcessor::setSettingsFile(settings);
        const auto stored = [&] { return nordvst::Favourites(settings.getSiblingFile("favourites.xml")).all(); };
        const juce::String usine(library[0].name);
        const auto program = [&](int slot) { return nordvst::Favourite{"programs", usine, fileAt(0, slot).getFileName()}; };
        const auto star = [&](int cell) {
            click(*browser, browser->boxes().stars[std::size_t(cell)]);
            editor.onFrame();
        };
        const auto tab = [&](int t) {
            click(*browser, browser->boxes().tabs[std::size_t(t)]);
            editor.onFrame();
            return browser->view();
        };
        const auto group = [&](int g) {
            click(*browser, browser->boxes().groups[std::size_t(g)]);
            editor.onFrame();
            return browser->view();
        };
        const auto drawn = [&] { return clear(browser->boxes()) && ol::browserScreen(browser->view()).faults() == 0; };
        const auto says = [&](const ol::Box& part) { return browser->hintAt(browser->place(part).getCentre()).name; };

        tab(0);
        const auto before = processor.programFile();
        star(4);
        auto now = browser->view();
        check(now.marks[4].star && !now.marks[3].star && stored() == std::vector{program(4)}, "a click on an item's star makes it a favourite");
        check(processor.programFile() == before && !processor.opening(), "and loads nothing");
        check(drawn(), "every star has its place");
        check(says(browser->boxes().stars[4]) == "Retire des favoris" && says(browser->boxes().stars[3]) == "Ajoute aux favoris"
                  && says(browser->boxes().tabs[ol::kFavouritesTab]) == "Favoris", "the hover text says what the star does, and names the tab");
        star(4);
        check(!browser->view().marks[4].star && stored().empty(), "another click clears it");
        star(4);
        const auto piano = tab(1).cells[0];
        star(0);
        const auto sample = tab(3).cells[0];
        star(0);
        check(browser->view().marks[0].star && drawn(), "a piano and a sample have theirs");

        // another instance of the plugin, and another program
        tab(0);
        {
            const auto second = std::make_unique<NordVstProcessor>();   // the stack has no room for two
            second->setPatchFolder(patches);
            const auto other = std::make_unique<NordVstEditor>(*second);
            other->setSize(editor.getWidth(), editor.getHeight());
            other->openBrowser();
            auto* its = browserOf(*other);
            check(its->view().marks[4].star, "a second instance shows it");
            click(*its, its->boxes().stars[5]);
            editor.onFrame();
            check(browser->view().marks[5].star && browser->view().marks[4].star, "and the first shows the second's, with its window open");
        }
        nordvst::Favourites elsewhere(settings.getSiblingFile("favourites.xml"));
        elsewhere.set(program(6), true);
        juce::Thread::sleep(600);
        editor.onFrame();
        check(browser->view().marks[6].star, "another program's shows within a second");

        // their tab: a group a kind, each opened on the place it belongs to
        const auto counts = [&] {
            std::vector<int> all;
            for (const auto& g : browser->view().groups) all.push_back(g.count);
            return all;
        };
        now = tab(ol::kFavouritesTab);
        check(now.tab == ol::kFavouritesTab && counts() == std::vector{3, 1, 0, 1, 0} && now.groups[0].name == "Program", "the star's tab lists them by kind");
        check(now.to == -1 && now.cells.size() == 3 && now.cells[0] == ol::shown(fileAt(0, 4).getFileNameWithoutExtension().toStdString()) && now.marks[0].star && drawn(),
              "the programs first, in the order they were set");
        load(browser->boxes().cells[0]);
        check(processor.programFile() == fileAt(0, 4) && browser->view().tab == ol::kFavouritesTab && browser->view().current == 0, "a click on a program loads it, framed, the tab still open");
        now = group(1);
        check(now.to >= 0 && pl::kPlaces[now.to].piano && now.cells == std::vector{piano}, "a piano goes to PIANO's layer");
        now = group(3);
        check(now.to >= 0 && !pl::kPlaces[now.to].piano && now.cells == std::vector{sample}, "a sample to SYNTH's");
        load(browser->boxes().cells[0]);
        check(ol::shown(processor.loadedName(pl::kPlaces[now.to].layer).toStdString()) == sample && browser->view().current == 0, "and is loaded there: " + sample);
        click(*browser, browser->boxes().places[std::size_t(pl::index(true, 0))]);
        now = browser->view();
        check(now.tab == ol::kFavouritesTab && now.group == 1 && now.to == pl::index(true, 0), "PIANO A chosen: its pianos, on the same tab");

        // the search, over every kind
        click(*browser, browser->boxes().search);
        for (const auto c : juce::String(sample)) browser->keyPressed(juce::KeyPress(int(c), {}, c));
        now = browser->view();
        check(now.total == 1 && now.cells == std::vector{sample} && now.marks[0].star, "SEARCH finds a sample from the pianos' group");
        browser->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));

        // one gone from the library stays, and says so
        elsewhere.set({"samples", "", "Gone.nsmp4"}, true);
        juce::Thread::sleep(600);
        now = group(3);
        check(counts()[3] == 2 && now.cells[1] == "Gone" && now.marks[1].missing && !now.marks[0].missing && drawn(), "one missing from the library is listed as missing");
        const auto held = processor.loadedName(0);
        click(*browser, browser->boxes().cells[1]);
        check(!processor.opening() && processor.loadedName(0) == held, "a click on it loads nothing");
        NordVstProcessor::setGlobalSettings({});
        check(stored().size() == 6, "RESET ALL SETTINGS leaves them all: " + std::to_string(stored().size()));
        star(1);
        check(counts()[3] == 1 && stored().size() == 5, "its star takes it off the list");
        NordVstProcessor::setSettingsFile({});
    }

    if (failures == 0) std::cout << "  PASS\n";
    return failures == 0 ? 0 : 1;
}
