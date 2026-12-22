// The settings page in the real editor (nord-plugin ticket 25), clicked headless: SETUP opens it, the
// title's ◄ ► turn its pages, a row's ◄ ► set the processor's settings, the window takes its
// size, RESET asks before it puts everything back, and its NO goes back to the page.
//
// The settings file and the patch folder are the test's own, in the temporary directory.

#include "../source/plugin/PluginEditor.h"
#include "../source/plugin/PluginProcessor.h"
#include "temp_folder.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <cstdio>
#include <string>

namespace {

int failures = 0;
void check(bool ok, const std::string& what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

void click(NordVstEditor& editor, juce::Rectangle<float> box) {
    const auto at = box.getCentre();
    const auto now = juce::Time::getCurrentTime();
    const juce::MouseEvent e{juce::Desktop::getInstance().getMainMouseSource(), at, {},
                             juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                             juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX,
                             juce::MouseInputSource::defaultTiltY, &editor, &editor, now, at, now, 1, false};
    editor.mouseDown(e);
    editor.mouseUp(e);
}

// How many rows the page open has.
int rowsShown(const NordVstEditor& editor) {
    int n = 0;
    for (const auto& r : editor.menuParts().settings) n += r.isEmpty() ? 0 : 1;
    return n;
}

}  // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    const TempFolder temp("nordvst_settings_editor");
    const juce::File dir(temp.path.wstring().c_str());
    NordVstProcessor::setSettingsFile(dir.getChildFile("settings.xml"));
    NordVstProcessor processor;
    processor.setPatchFolder(dir.getChildFile("patches"));
    NordVstEditor editor(processor);
    const int width = editor.getWidth();

    const auto says = [&](juce::Rectangle<float> part, const char* word) { return editor.hoverAt(part.getCentre()).text.startsWith(word); };
    check(!editor.menuParts().menu.isEmpty() && says(editor.menuParts().menu, "SETUP"), "the program view has SETUP, and its hover text");
    click(editor, editor.menuParts().menu);
    check(rowsShown(editor) == 2, "SETUP opens SYSTEM: Window and Folder");
    click(editor, editor.menuParts().on);
    check(rowsShown(editor) == 5, "its ► turns to MIDI: a row a layer");

    // SYNTH B (row 3) on channel 2
    click(editor, editor.menuParts().settings[3]);
    click(editor, editor.menuParts().more);
    click(editor, editor.menuParts().more);
    check(processor.projectSettings().channel[3] == 2, "a row's ► sets its layer's channel");
    check(editor.hoverAt(editor.menuParts().more.getCentre()).text.isNotEmpty(), "and its arrows have a hover text");

    click(editor, editor.menuParts().on);
    click(editor, editor.menuParts().on);
    check(rowsShown(editor) == 5, "PEDAL, then OUTPUT");
    click(editor, editor.menuParts().more);
    check(processor.projectSettings().apart[0], "OUTPUT: PIANO A on its own output");

    click(editor, editor.menuParts().back);
    click(editor, editor.menuParts().settings[1]);
    click(editor, editor.menuParts().more);
    check(NordVstProcessor::globalSettings().middle == nordvst::settings::Role::pump, "PEDAL: CC 66's role, for every instance");

    for (int i = 0; i < 4; ++i) click(editor, editor.menuParts().back);
    check(rowsShown(editor) == 2, "back on SYSTEM, the first page");
    click(editor, editor.menuParts().more);   // Window, the row the page opens on
    check(editor.getWidth() == width * 125 / 100, "the window at 125 %: " + std::to_string(editor.getWidth()) + " px");

    click(editor, editor.menuParts().reset);
    check(!editor.menuParts().yes.isEmpty() && says(editor.menuParts().no, "NO") && says(editor.menuParts().yes, "YES"), "RESET asks: NO or YES");
    click(editor, editor.menuParts().no);
    check(rowsShown(editor) == 2 && editor.menuParts().yes.isEmpty(), "its NO goes back to SYSTEM, nothing reset");
    check(NordVstProcessor::globalSettings().scale == 2, "nothing reset");
    click(editor, editor.menuParts().reset);
    click(editor, editor.menuParts().yes);
    check(NordVstProcessor::globalSettings() == nordvst::settings::Global{} && processor.projectSettings() == nordvst::settings::Project{},
          "YES puts every setting back");
    check(editor.getWidth() == width, "the window too");
    click(editor, editor.menuParts().list);
    check(rowsShown(editor) == 0 && !editor.menuParts().menu.isEmpty(), "EXIT leaves the page");

    std::printf("%s\n", failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
