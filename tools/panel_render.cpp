// Draw the plugin's panel headless, so it can be put beside the mockup.
//
//     nordvst_panel_render <out.png> [scale]
//
// `scale` is pixels per millimetre and defaults to the mockup's own 4.0, so
// `tools/painter_check.py` compares two images of the same size without either
// being resampled — a resample would blur the edges the comparison is about.
//
// **This exists because "one table, three consumers" is a claim about the
// data and not about the painters.** The composer, the mockup and this plugin
// all read `panel_openings.json`, and two painters reading one row can still
// disagree about what it means: a centre read as a top-left puts every cap
// half its width out, and nothing in the build would say so. So the plugin
// paints a sheet here and arithmetic compares it with the drawing.
//
// No window is opened: JUCE's software renderer draws into an Image, which is
// what lets this run in a session with no display.

#include "../source/plugin/PanelPainter.h"

#include <juce_graphics/juce_graphics.h>

#include <cstdlib>
#include <cstring>
#include <iostream>

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: nordvst_panel_render <out.png> [px per mm]\n";
        return 2;
    }

    // `--skin` blits the rendered parts instead of drawing them. Off by
    // default, because `painter_check.py` compares this sheet against the
    // mockup and the mockup draws.
    bool wantSkin = false;
    int positional = 0;
    const char* args[3] = {nullptr, nullptr, nullptr};
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--skin") == 0) {
            wantSkin = true;
        } else if (positional < 3) {
            args[positional++] = argv[i];
        }
    }
    if (args[0] == nullptr) {
        std::cerr << "usage: nordvst_panel_render [--skin] <out.png> [px/mm]"
                  << '\n';
        return 2;
    }

    const float perMm = args[1] != nullptr ? std::strtof(args[1], nullptr)
                                           : 4.0f;
    if (!(perMm > 0.0f)) {
        std::cerr << "scale must be positive\n";
        return 2;
    }

    const int width = int(nordvst::panel::kPanelWidthMm * perMm + 0.5f);
    const int height = int(nordvst::panel::kPanelHeightMm * perMm + 0.5f);

    juce::Image image(juce::Image::RGB, width, height, true);
    {
        juce::Graphics g(image);
        // The sheet fills the frame exactly: no letterbox, because the frame
        // was sized from the panel rather than the other way round.
        nordvst::panel::PanelSkin skin;
        if (wantSkin && !skin.load(nordvst::panel::PanelSkin::findDirectory()))
            std::cerr << "  no rendered parts found — drawing them instead"
                      << '\n';
        nordvst::panel::paintPanel(
            g, juce::Rectangle<float>(0.0f, 0.0f, float(width), float(height)),
            wantSkin && skin.isReady() ? &skin : nullptr);
    }

    const juce::File out =
        juce::File::getCurrentWorkingDirectory().getChildFile(args[0]);
    out.deleteFile();
    juce::FileOutputStream stream(out);
    if (!stream.openedOk()) {
        std::cerr << "cannot write " << out.getFullPathName() << '\n';
        return 1;
    }
    juce::PNGImageFormat png;
    if (!png.writeImageToStream(image, stream)) {
        std::cerr << "PNG encode failed\n";
        return 1;
    }

    std::cout << "  " << width << " x " << height << " px at " << perMm
              << " px/mm -> " << out.getFullPathName() << '\n';
    return 0;
}
