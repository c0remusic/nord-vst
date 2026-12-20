// Renders the plugin's editor (the Blender rack) to a PNG, headless: the panel a
// person sees, drawn by the editor itself from the processor's parameters.
//
//   rack-render <out.png> [width] [--browse[=tab]] [--program=file] [param=value ...]
//
// Each param=value sets a parameter's normalised value first, so a render can show
// a context or a lit lamp (`synth.waveform=1`); --browse draws the browser window open, on its
// tab `tab` (0 Program, 1 Piano, 2 Sample; the MENU list's walk when omitted); --program opens a
// program before the parameters that follow it.

#include "../source/plugin/PluginEditor.h"
#include "../source/plugin/PluginProcessor.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <iostream>

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: rack-render <out.png> [width] [param=value ...]\n";
        return 2;
    }
    juce::ScopedJuceInitialiser_GUI gui;
    NordVstProcessor processor;
    int width = 1600;
    bool browse = false;
    int tab = -1;
    for (int i = 2; i < argc; ++i) {
        const juce::String arg = argv[i];
        if (arg.startsWith("--browse")) {
            browse = true;
            if (arg.contains("=")) tab = arg.fromFirstOccurrenceOf("=", false, false).getIntValue();
            continue;
        }
        if (arg.startsWith("--program=")) {
            if (!processor.loadProgram(juce::File::getCurrentWorkingDirectory().getChildFile(arg.fromFirstOccurrenceOf("=", false, false))))
                std::cerr << "cannot open " << arg << '\n';
            continue;
        }
        if (!arg.contains("=")) {
            width = arg.getIntValue();
            continue;
        }
        if (auto* p = processor.state().getParameter(arg.upToFirstOccurrenceOf("=", false, false)))
            p->setValueNotifyingHost(arg.fromFirstOccurrenceOf("=", false, false).getFloatValue());
        else
            std::cerr << "no parameter " << arg << '\n';
    }
    {
        NordVstEditor editor(processor);
        editor.setSize(width, int(float(width) * editor.getHeight() / float(editor.getWidth())));
        if (browse) {
            editor.openBrowser();
            if (tab >= 0)
                for (auto* c : editor.getChildren())
                    if (auto* b = dynamic_cast<nordvst::ProgramBrowser*>(c); b != nullptr && b->onTab) b->onTab(tab);
            // the samples' and pianos' groups, read on a worker: drawn once they are in
            for (int i = 0; i < 600 && editor.readingHeads(); ++i)
                juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        }
        const auto image = editor.createComponentSnapshot(editor.getLocalBounds(), true, 1.0f);
        juce::File out = juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]);
        out.deleteFile();
        juce::FileOutputStream stream(out);
        if (!stream.openedOk() || !juce::PNGImageFormat().writeImageToStream(image, stream)) {
            std::cerr << "cannot write " << argv[1] << '\n';
            return 1;
        }
        std::cout << "  " << image.getWidth() << " x " << image.getHeight() << " -> " << out.getFullPathName() << '\n';
    }
    return 0;
}
