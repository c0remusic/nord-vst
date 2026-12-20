// Paint the composed panel into any rectangle.
//
// **Lifted out of the editor so a second thing can call it**, and the second
// thing is `tools/panel_render.cpp`, which draws the panel headless and lets
// `tools/painter_check.py` put it beside the mockup PNG. "The plugin and the
// drawing cannot disagree" was a claim about a shared table; two painters
// reading one table can still disagree about what a row means, and until
// something compares their pixels nobody would know which.
//
// No processor, no editor, no window: a rectangle and a Graphics.

#pragma once

#include "PanelLayout.h"

#include <juce_graphics/juce_graphics.h>

#include <utility>
#include <vector>

namespace nordvst::panel {

/** The rendered parts, loaded from a directory of PNGs.

    **The panel is drawn twice in this project and only one of the two is what
    it is meant to look like.** `paintPanel` without a skin draws rounded
    rectangles — enough to place a control, and what every headless check
    compares — and with one it blits the sprites `tools/blender/` renders from
    measured geometry under one light rig. A missing directory is not an error:
    the flat drawing is the fallback, so a build with no content still opens.

    Sprites are the part's own rectangle with no margin — a 24 x 13 mm cap
    renders 224 x 121 — so each one blits straight into the opening's own
    millimetres. The knob is a filmstrip: 99 frames square, stacked down one
    image, and the frame is the value. */
/** **Where the part is inside its own sprite.**

    A rendered sprite is not a picture of the part alone: the camera frames it
    with room around it. Blitting the whole frame into an opening's rectangle
    draws that margin inside the hole and shrinks the part by it — measured by
    `tools/sprite_check.py` at 82 % for a cap and 63 % for a lamp, so a 24 mm
    cap was drawing 19.7 and a 3.2 mm lamp 2.0.

    `fx` and `fy` are the part's extent over the frame's, `cx` and `cy` where
    its centre sits, 0.5 being the middle. The centre is not decoration: a
    contact shadow is denser on one side, so a framed part is not centred in
    its own sprite and rescaling alone would slide it. */
struct Fit {
    float fx = 1.0f, fy = 1.0f, cx = 0.5f, cy = 0.5f;
};

struct PanelSkin {
    /** **The sheet itself**, rendered by `tools/blender/panel.py`: painted
        steel, punched for every opening that is a hole, with the silkscreen
        standing on it as ink and the cut edge round each opening shading
        itself. It replaces the bands, the plates and the legends all at once —
        everything the flat painter draws except the parts. */
    juce::Image sheet;

    juce::Image capHorz[3], capVert[3];      // black, light, red
    juce::Image capHorzDown[3], capVertDown[3];
    juce::Image lampOn, lampOff;

    /** The rocker, and the lens that lights on its face. The body sprite
        already carries its six lenses unlit, so an opening that is off blits
        nothing: only the lit one is overlaid, mirrored by side. Rendered as a
        crop of the body's own frame — see `tools/blender/rocker.py`. */
    juce::Image rocker, markLeftOn, markRightOn;
    juce::Image knobStrip;                   // 99 frames, stacked
    juce::Image faderCap;
    int knobFrames = 0;

    /** The fit measured for one of this skin's images, or a whole-frame fit
        for anything not measured — the knob's filmstrip, whose frames are
        stacked and blitted by source rectangle, and the sheet. */
    Fit fitOf(const juce::Image& image) const;

    /** One entry per measured image, keyed by its pixel data so a copy of the
        same image finds the same fit. A vector rather than a map: there are
        eighteen of them and the lookup is on a paint path. */
    std::vector<std::pair<const juce::ImagePixelData*, Fit>> fits;

    /** True when enough loaded to be worth blitting. */
    [[nodiscard]] bool isReady() const;

    /** Load from a directory. Returns what `isReady` would say. */
    bool load(const juce::File& directory);

    /** The directory, found by walking up from the running binary — the same
        way the content library is found, and for the same reason. */
    static juce::File findDirectory();
};

/** Millimetres to pixels for a panel drawn into `bounds`, letterboxed. */
[[nodiscard]] juce::Rectangle<float> fit(juce::Rectangle<float> bounds);

/** The whole sheet: body, bands, parts, silkscreen. `into` is the sheet's own
    rectangle, as `fit` returns it — nothing is letterboxed twice.

    `values` is one 0..1 per opening, in `kOpenings` order, or nullptr for the
    middle of everything. It is what turns a knob and lights a lamp; without it
    the panel is drawn at rest, which is what a headless render wants. */
void paintPanel(juce::Graphics&, juce::Rectangle<float> into,
                const PanelSkin* skin = nullptr,
                const float* values = nullptr);

/** One part, for a caller that wants to redraw a single control. */
void paintPart(juce::Graphics&, juce::Rectangle<float> into, const Opening&,
               const PanelSkin* skin = nullptr, float value = 0.5f);

/** The rectangle a part occupies inside a sheet drawn at `into`. */
[[nodiscard]] juce::Rectangle<float> partBounds(juce::Rectangle<float> into,
                                                const Opening&);

}  // namespace nordvst::panel
