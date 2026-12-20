// Measures the editor's paint cost (editor ticket 01): how long one paint()
// takes while a knob turns, on screen and headless.
//
//   nordvst_editor_bench [seconds]
//   nordvst_editor_bench --snap <dir>     (renders for tools/editor_scale_check.py)
//
// On screen: the editor opens in a window of its own (Direct2D on Windows, the
// engine JUCE picks), first at the default size, then at the display's work
// area; a timer moves the GLIDE knob's parameter 60 times a second and every
// paint() is timed. What is timed is the editor's own paint(): the drawing
// commands, the background rescale when the size changes, the text. The GPU
// flush the peer runs after it is not inside it.
//
// Headless: the same paint into JUCE's software renderer, through a component
// snapshot at physical scale 1 and 2, the knob moved before each.

#include "../source/plugin/PluginEditor.h"
#include "../source/plugin/PluginProcessor.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <cstdio>
#include <vector>

namespace {

struct TimedEditor : NordVstEditor {
    using NordVstEditor::NordVstEditor;
    std::vector<double> ms;
    float scale = 0.0f;
    juce::Rectangle<int> clip;
    void paint(juce::Graphics& g) override {
        const auto t0 = juce::Time::getHighResolutionTicks();
        NordVstEditor::paint(g);
        scale = g.getInternalContext().getPhysicalPixelScaleFactor();
        clip = g.getClipBounds();
        ms.push_back(juce::Time::highResolutionTicksToSeconds(juce::Time::getHighResolutionTicks() - t0) * 1.0e3);
    }
};

void report(const char* what, std::vector<double> ms, double seconds) {
    if (ms.empty()) {
        std::printf("  %-40s no paint\n", what);
        return;
    }
    std::sort(ms.begin(), ms.end());
    double sum = 0.0;
    for (double v : ms) sum += v;
    const auto at = [&](double q) { return ms[std::min(ms.size() - 1, std::size_t(q * double(ms.size())))]; };
    std::printf("  %-40s %4zu paints  median %6.2f ms  p95 %6.2f  max %6.2f", what, ms.size(), at(0.5), at(0.95),
                ms.back());
    if (seconds > 0.0) std::printf("  paint load %5.1f %% of the message thread", 100.0 * sum / (seconds * 1.0e3));
    std::printf("\n");
}

struct Knob : juce::Timer {
    juce::RangedAudioParameter* p;
    int step = 0;
    explicit Knob(juce::RangedAudioParameter* param) : p(param) {}
    void move() { p->setValueNotifyingHost(float((step++ * 7) % 128) / 127.0f); }
    void timerCallback() override { move(); }
};

}  // namespace

// `--snap <dir>`: the editor drawn headless at the rack's own size (every sprite
// at 1:1, the reference) and at the default and full-screen widths times
// physical scales 1, 1.5 and 2, as PNGs for tools/editor_scale_check.py.
int snap(NordVstProcessor& processor, const juce::File& dir) {
    dir.createDirectory();
    NordVstEditor editor(processor);
    const float aspect = float(editor.getWidth()) / float(editor.getHeight());
    const auto write = [&](int width, float scale) {
        editor.setSize(width, int(float(width) / aspect + 0.5f));
        const auto image = editor.createComponentSnapshot(editor.getLocalBounds(), true, scale);
        const auto out = dir.getChildFile(juce::String(width) + "_" + juce::String(scale, 1) + ".png");
        out.deleteFile();
        juce::FileOutputStream stream(out);
        if (!stream.openedOk() || !juce::PNGImageFormat().writeImageToStream(image, stream)) return false;
        std::printf("  %s %d x %d\n", out.getFileName().toRawUTF8(), image.getWidth(), image.getHeight());
        return true;
    };
    const int defaultWidth = editor.getWidth();
    bool ok = write(3195, 1.0f);
    for (const int width : {defaultWidth, 1666})
        for (const float scale : {1.0f, 1.5f, 2.0f}) ok = write(width, scale) && ok;
    return ok ? 0 : 1;
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    NordVstProcessor processor;
    if (argc > 2 && juce::String(argv[1]) == "--snap") return snap(processor, juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]));
    const double seconds = argc > 1 ? juce::String(argv[1]).getDoubleValue() : 4.0;
    juce::RangedAudioParameter* glide = nullptr;
    for (auto* p : processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p);
            ranged != nullptr && ranged->getParameterID().endsWith("glide") && glide == nullptr)
            glide = ranged;
    if (glide == nullptr) {
        std::fprintf(stderr, "no GLIDE parameter\n");
        return 1;
    }
    std::printf("knob: %s\n", glide->getParameterID().toRawUTF8());
    const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
    std::printf("primary display: scale %.2f, work area %d x %d logical px\n", display->scale,
                display->userArea.getWidth(), display->userArea.getHeight());

    Knob knob(glide);
    TimedEditor editor(processor);
    const float aspect = float(editor.getWidth()) / float(editor.getHeight());
    const int defaultWidth = editor.getWidth();
    const int fullWidth = std::min(display->userArea.getWidth(), int(float(display->userArea.getHeight() - 40) * aspect));

    std::printf("on screen (the window's own renderer):\n");
    editor.addToDesktop(juce::ComponentPeer::windowHasTitleBar | juce::ComponentPeer::windowAppearsOnTaskbar);
    for (const int width : {defaultWidth, fullWidth}) {
        editor.setBounds(display->userArea.getX(), display->userArea.getY() + 30, width, int(float(width) / aspect));
        editor.setVisible(true);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(800);   // first paints, the rescale
        editor.ms.clear();
        juce::MessageManager::getInstance()->runDispatchLoopUntil(int(seconds * 1000.0 / 2.0));
        const auto idle = editor.ms;
        editor.ms.clear();
        knob.startTimerHz(60);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(int(seconds * 1000.0));
        knob.stopTimer();
        const auto turned = editor.ms;
        char label[96];
        std::snprintf(label, sizeof label, "width %d, nothing moves", width);
        report(label, idle, seconds / 2.0);
        std::snprintf(label, sizeof label, "width %d, knob turned at 60 Hz", width);
        report(label, turned, seconds);
        std::printf("    context scale %.2f, last clip %d x %d\n", editor.scale, editor.clip.getWidth(), editor.clip.getHeight());
    }
    editor.removeFromDesktop();

    std::printf("headless (software renderer, component snapshot):\n");
    for (const int width : {defaultWidth, fullWidth})
        for (const float scale : {1.0f, 2.0f}) {
            editor.setSize(width, int(float(width) / aspect));
            editor.createComponentSnapshot(editor.getLocalBounds(), true, scale);   // the rescale, once
            editor.ms.clear();
            for (int i = 0; i < 30; ++i) {
                knob.move();
                editor.createComponentSnapshot(editor.getLocalBounds(), true, scale);
            }
            char label[96];
            std::snprintf(label, sizeof label, "width %d, physical scale %.0f", width, scale);
            report(label, editor.ms, 0.0);
            std::printf("    context scale %.2f, clip %d x %d\n", editor.scale, editor.clip.getWidth(), editor.clip.getHeight());
        }
    return 0;
}
