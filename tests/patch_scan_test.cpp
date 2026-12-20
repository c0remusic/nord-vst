// The programs' heads are read once a process, off the message thread (v1's criterion 2).
//
// What must hold with them kept: a file added, changed or deleted is seen at the next scan; nothing a
// stopped scan skipped is kept; before the window's read ends the display names the loaded program and
// BROWSE lists every one; a window closed in the middle of the read, or two open at once, is safe.
//
// Beside it the rack's images, decoded once while an instance lives.
//
// The heads kept are the process's, so the window's checks come first, while the factory's are unread.
// Skipped without the factory programs.

#include "../source/plugin/PluginEditor.h"
#include "../source/plugin/PluginProcessor.h"
#include "../source/plugin/RackLayout.h"
#include "temp_folder.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <cstdio>
#include <iostream>
#include <memory>
#if defined(_WIN32)
#include <share.h>
#else
#include <sys/stat.h>
#endif
#include <string>

namespace {

namespace ns4 = nordvst::ns4;
namespace rack = nordvst::rack;

int failures = 0;

void check(bool ok, const std::string& what) {
    if (ok) return;
    std::cerr << "  FAIL  " << what << '\n';
    ++failures;
}

constexpr int kDot = 3;     // pixels a dot of the display, in the pictures below
constexpr int kName = 26;   // the dot the program's name starts at (MenuScreen.h program())

// The program's line of the MENU display as the editor paints it, from its dot `from` on.
std::string title(NordVstEditor& editor, int from) {
    std::string ink;
    for (const auto& s : rack::kScreens) {
        if (std::string_view(s.id) != "menu") continue;
        const float dot = (s.x1 - s.x0) / float(nordvst::oled::kWidth);
        editor.setSize(int(rack::kRackWidth * kDot / dot), int(rack::kRackHeight * kDot / dot));
        const auto line = editor.menuParts().title;
        const auto glass = juce::Rectangle<float>(s.x0 * kDot / dot + float(from * kDot), line.getY(), float((100 - from) * kDot), line.getHeight()).toNearestInt();
        const auto image = editor.createComponentSnapshot(glass, true, 1.0f);
        for (int y = 0; y < image.getHeight(); ++y)
            for (int x = 0; x < image.getWidth(); ++x) ink += image.getPixelAt(x, y).getBrightness() > 0.5f ? '#' : '.';
    }
    return ink;
}

const nordvst::ProgramBrowser* browserOf(NordVstEditor& editor) {
    for (auto* c : editor.getChildren())
        if (const auto* b = dynamic_cast<const nordvst::ProgramBrowser*>(c)) return b;
    return nullptr;
}

void finish(NordVstEditor& editor) {
    for (int waited = 0; editor.readingHeads() && waited < 60000; waited += 10) juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
}

// The file at `at` of source `name` of a scan of `patches`; empty for none.
std::string at(const juce::File& patches, const char* name, ns4::Place place) {
    const auto sources = NordVstProcessor::scanPatches(patches);
    const auto* s = ns4::named(sources, name);
    return s == nullptr ? std::string() : s->of(ns4::PatchKind::program)[std::size_t(place.bank)][std::size_t(place.slot)].filename().string();
}

void windows(const juce::File& patches, const juce::File& program) {
    const auto first = std::make_unique<NordVstProcessor>(), second = std::make_unique<NordVstProcessor>();   // too large for the stack
    NordVstProcessor& processor = *first;
    NordVstProcessor& none = *second;
    processor.setPatchFolder(patches), none.setPatchFolder(patches);
    check(processor.loadProgram(program), "a factory program loads");
    {
        NordVstEditor empty(none), editor(processor);   // two reading at once
        check(editor.readingHeads() && empty.readingHeads(), "both windows open before the programs are read");
        check(title(editor, 0) != title(empty, 0), "while they are read the display does not say No program");
        check(title(empty, 0).find('#') != std::string::npos, "calibration: No program is drawn");
        editor.openBrowser();
        const auto* browser = browserOf(editor);
        const auto before = browser->view();
        check(editor.readingHeads() && browser->banks() == ns4::kProgramBanks && before.current >= 0, "BROWSE lists the programs, the loaded one framed, before the read ends");
        finish(editor), finish(empty);
        editor.openBrowser();
        check(browser->view().cells == before.cells, "the same ones as after it");
    }
    {
        NordVstEditor editor(processor);
        const auto reading = title(editor, 0), name = title(editor, kName);
        finish(editor);
        check(title(editor, kName) == name && title(editor, 0) != reading, "the read brings the address, the name stays");
    }

    // closed in the middle of the read, two at a time
    const auto folder = patches.getChildFile("Many");
    folder.createDirectory();
    constexpr int kMany = 300;
    for (int i = 0; i < kMany; ++i) program.copyFileTo(folder.getChildFile(juce::String(i) + ".ns4p"));
    for (int round = 0; round < 12; ++round) {
        for (int i = 0; i < kMany; ++i) folder.getChildFile(juce::String(i) + ".ns4p").setLastModificationTime(juce::Time(juce::int64(1700000000000) + round * 60000));
        auto one = std::make_unique<NordVstEditor>(processor), two = std::make_unique<NordVstEditor>(none);
        juce::Thread::sleep(round);
        one.reset();
        if (round % 2 == 0) juce::MessageManager::getInstance()->runDispatchLoopUntil(1);
        two.reset();
    }
    const auto sources = NordVstProcessor::scanPatches(patches);
    int listed = 0;
    if (const auto* many = ns4::named(sources, "Many"))
        for (const auto& bank : many->of(ns4::PatchKind::program))
            for (const auto& f : bank) listed += !f.empty();
    check(listed == kMany, "every program listed after windows closed in mid-read: " + std::to_string(listed));
    folder.deleteRecursively();
}

// The rack's images: kept while an instance lives, whatever JUCE's cache lets go, and no longer.
void images(const juce::File& patches) {
    using Images = juce::SharedResourcePointer<nordvst::RackImages>;
    check(!Images::getSharedObjectWithoutCreating(), "no images before the first instance");
    auto processor = std::make_unique<NordVstProcessor>();
    processor->setPatchFolder(patches);
    check(Images()->empty(), "nor before its window");
    const void* background = nullptr;
    const auto none = [](const char*) { return juce::Image(); };
    {
        NordVstEditor editor(*processor);
        if (!editor.rackInstalled()) return;
        background = Images()->get(rack::kBackground, none).getPixelData().get();
    }
    juce::ImageCache::releaseUnusedImages();
    check(background != nullptr && Images()->get(rack::kBackground, none).getPixelData().get() == background, "kept once the window has closed");
    processor.reset();
    check(!Images::getSharedObjectWithoutCreating(), "and freed with the last instance");
}

void scans(const juce::File& patches) {
    const auto owner = std::make_unique<NordVstProcessor>();
    NordVstProcessor& processor = *owner;
    const auto mine = patches.getChildFile("Mes programmes");
    const auto file = mine.getChildFile("kept.nordprog");
    const auto kept = [&](ns4::Place p) { return at(patches, "Mes programmes", p) == "kept.nordprog"; };

    // a scan stopped from the start keeps nothing of what it skipped
    check(processor.saveProgram(file, ns4::Place{1, 5}, 45), "a program stored at B:16");
    const juce::Time time(2026, 0, 1, 12, 0);   // whole milliseconds, which is what File sets
    file.setLastModificationTime(time);
    NordVstProcessor::scanPatches(patches, [] { return true; });
    check(kept({1, 5}), "at its place after a scan that was stopped");
    check(NordVstProcessor::scannedCategory(file).isNotEmpty() && NordVstProcessor::scannedCategory(file) == NordVstProcessor::patchCategory(file), "with its category");

    // changed: its time tells
    const auto size = file.getSize();
    check(processor.saveProgram(file, ns4::Place{1, 6}, 45) && file.getSize() == size, "stored again at B:17, as long");
    file.setLastModificationTime(time);
    check(kept({1, 5}), "calibration: with the time it had it is not read again");
    file.setLastModificationTime(time + juce::RelativeTime::seconds(2));
    check(kept({1, 6}), "with another it is, and moves");

    // one another program holds is listed by name, and at its place once it is let go
    const auto held = mine.getChildFile("held.nordprog");
    check(processor.saveProgram(held, ns4::Place{3, 1}), "a program stored at D:12");
#if defined(_WIN32)
    auto* lock = _wfsopen(held.getFullPathName().toWideCharPointer(), L"r+b", _SH_DENYRW);
    check(lock != nullptr && at(patches, "Mes programmes", {0, 0}) == "held.nordprog", "calibration: held, its place is not read");
    if (lock != nullptr) std::fclose(lock);
#else
    // no share modes here: a file no one may read stands for one another program holds
    const auto heldPath = held.getFullPathName().toStdString();
    const bool locked = ::chmod(heldPath.c_str(), 0) == 0;
    check(locked && at(patches, "Mes programmes", {0, 0}) == "held.nordprog", "calibration: held, its place is not read");
    ::chmod(heldPath.c_str(), 0644);
#endif
    check(at(patches, "Mes programmes", {3, 1}) == "held.nordprog", "read once it is let go");

    const auto added = mine.getChildFile("added.nordprog");
    check(processor.saveProgram(added, ns4::Place{2, 0}) && at(patches, "Mes programmes", {2, 0}) == "added.nordprog", "one added is listed");
    check(added.deleteFile() && at(patches, "Mes programmes", {2, 0}).empty(), "and gone once deleted");
}

}  // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    const TempFolder temp("nordvst_patch_scan_test");
    const juce::File patches(temp.path.wstring().c_str());
    const auto factory = NordVstProcessor::contentFolder().getChildFile("ns4p").getChildFile("revk");
    juce::File program;
    if (factory.isDirectory())
        for (const auto& e : juce::RangedDirectoryIterator(factory, true, "*.ns4p")) {
            program = e.getFile();
            break;
        }
    if (program == juce::File()) {
        std::cout << "  skipped: no factory programs\n";
        return 0;
    }
    windows(patches, program);
    scans(patches);
    images(patches);
    std::cout << (failures == 0 ? "patch_scan: ok\n" : "patch_scan: FAILED\n");
    return failures == 0 ? 0 : 1;
}
