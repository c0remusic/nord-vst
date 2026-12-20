#include "PanelPainter.h"

#include <cstring>

namespace nordvst::panel {

namespace {

juce::Colour of(Rgb c) {
    return juce::Colour::fromRGB(c.r, c.g, c.b);
}

// The cap-to-em ratio the composer reserves its legend widths with. A legend's
// size on this panel is stated as a **cap height** — 5.0 mm, measured — and a
// font is asked for in ems, so the two are one division apart and the division
// belongs in one place.
constexpr float kCapRatio = 0.715f;

juce::Colour capColour(const char* tint) {
    if (std::strcmp(tint, "red") == 0) return of(kCapRed);
    if (std::strcmp(tint, "light") == 0) return of(kCapLight);
    return of(kCapBlack);
}

float scaleOf(juce::Rectangle<float> into) {
    return into.getWidth() / kPanelWidthMm;
}

juce::Rectangle<float> mmRect(juce::Rectangle<float> into, float x, float y,
                              float w, float h) {
    const float s = scaleOf(into);
    return {into.getX() + x * s, into.getY() + y * s, w * s, h * s};
}

}  // namespace

namespace {

int tintIndex(const char* tint) {
    if (std::strcmp(tint, "light") == 0) return 1;
    if (std::strcmp(tint, "red") == 0) return 2;
    return 0;
}

// A part laid over a section reproduced from art (compose_panel.effects_controls).
bool overArt(const Opening& part) {
    for (const auto& ap : kArtPanels)
        if (part.x >= ap.x && part.x <= ap.x + ap.width && part.y >= ap.y && part.y <= ap.y + ap.height)
            return true;
    return false;
}

// A lamp on a rocker's face rather than beside a name: "tri-l" points at the
// column on its left, "tri-r" at the one on its right.
bool isTriangle(const Opening& part) {
    return part.shape != nullptr && std::strncmp(part.shape, "tri", 3) == 0;
}

juce::Image loadImage(const juce::File& dir, const juce::String& name) {
    const auto file = dir.getChildFile(name);
    return file.existsAsFile() ? juce::ImageFileFormat::loadFrom(file)
                               : juce::Image();
}

// Alpha over this is the part; under it is the contact shadow's falloff. The
// threshold `tools/sprite_check.py` reports at.
//
// **It matters more than this comment used to claim.** It said the parts have
// hard silhouettes so every threshold from 16 to 250 lands within two pixels.
// Measured on the shipped sprites, 2026-08-19, the alpha box is:
//
//     a>16      a>64      a>128     a>200     a>250
//     205x112   187x107   185x106   184x104   182x101   cap, landscape
//     117x70    105x70    101x69    98x69     96x58     fader cap
//     98x182    91x180    89x178    87x177    86x173    rocker
//
// Ten to eighteen per cent across the range, not two pixels: the parts are
// rendered with a soft contact shadow and the edge is a ramp. 200 sits near the
// tight end of it, and the width it gives a landscape cap — 0.821 of the frame
// — matches the geometry exactly, since the part is 24 mm in a 24 * 1.22 frame.
// The height does not: 0.860 against a geometric 0.820, because the shadow
// falls below the part and the scan cannot tell them apart.
//
// The honest fix is a manifest written by the renderer, which knows the part's
// bound box and the camera's `ortho_scale` and needs no scan at all. Until then
// this is a scan at a threshold chosen because it is nearly right on one axis.
constexpr int kSolidAlpha = 200;

Fit measureFit(const juce::Image& image) {
    Fit fit;
    if (!image.isValid() || !image.hasAlphaChannel()) return fit;

    const juce::Image::BitmapData data(image, juce::Image::BitmapData::readOnly);
    int x0 = image.getWidth(), y0 = image.getHeight(), x1 = -1, y1 = -1;
    for (int y = 0; y < image.getHeight(); ++y) {
        for (int x = 0; x < image.getWidth(); ++x) {
            if (data.getPixelColour(x, y).getAlpha() <= kSolidAlpha) continue;
            x0 = juce::jmin(x0, x);
            y0 = juce::jmin(y0, y);
            x1 = juce::jmax(x1, x);
            y1 = juce::jmax(y1, y);
        }
    }
    if (x1 < x0 || y1 < y0) return fit;

    const float w = float(image.getWidth()), h = float(image.getHeight());
    fit.fx = float(x1 - x0 + 1) / w;
    fit.fy = float(y1 - y0 + 1) / h;
    fit.cx = float(x0 + x1 + 1) * 0.5f / w;
    fit.cy = float(y0 + y1 + 1) * 0.5f / h;
    return fit;
}

}  // namespace

bool PanelSkin::isReady() const {
    // The cap is the test: it is 56 of the 168 openings and the one part whose
    // absence would be unmistakable. A skin missing a lamp still beats the
    // flat drawing.
    return capHorz[0].isValid();
}

bool PanelSkin::load(const juce::File& directory) {
    if (!directory.isDirectory()) return false;
    const char* tints[3] = {"black", "light", "red"};
    for (int i = 0; i < 3; ++i) {
        capHorz[i] = loadImage(directory,
                               juce::String("btn_horz_") + tints[i] + ".png");
        capVert[i] = loadImage(directory,
                               juce::String("btn_vert_") + tints[i] + ".png");
        capHorzDown[i] = loadImage(
            directory, juce::String("btn_horz_") + tints[i] + "_down.png");
        capVertDown[i] = loadImage(
            directory, juce::String("btn_vert_") + tints[i] + "_down.png");
    }
    sheet = loadImage(directory, "panel.png");
    lampOn = loadImage(directory, "led_red_on.png");
    lampOff = loadImage(directory, "led_red_off.png");
    rocker = loadImage(directory, "rocker_black.png");
    markLeftOn = loadImage(directory, "mark_l_on.png");
    markRightOn = loadImage(directory, "mark_r_on.png");
    knobStrip = loadImage(directory, "knob_medium.png");
    faderCap = loadImage(directory, "fader_cap.png");

    // A filmstrip's frame count is its own arithmetic, not a number typed
    // here: the frames are square and stacked, so the height over the width is
    // how many there are. Typing 99 would rot the day the renderer changes.
    knobFrames = knobStrip.isValid() && knobStrip.getWidth() > 0
                     ? knobStrip.getHeight() / knobStrip.getWidth()
                     : 0;

    // **Measured once, at load.** A fit is an alpha scan of the whole image and
    // there are 168 openings repainting together, so doing it per blit would be
    // four million pixel tests a frame. The sheet and the knob's filmstrip are
    // left out on purpose: the sheet is the ground rather than a part, and a
    // filmstrip is blitted by source rectangle, so its alpha box spans every
    // frame at once and would mean nothing.
    fits.clear();
    for (const juce::Image* image :
         {&capHorz[0], &capHorz[1], &capHorz[2], &capVert[0], &capVert[1],
          &capVert[2], &capHorzDown[0], &capHorzDown[1], &capHorzDown[2],
          &capVertDown[0], &capVertDown[1], &capVertDown[2], &lampOn, &lampOff,
          &rocker, &markLeftOn, &markRightOn, &faderCap}) {
        if (image->isValid()) {
            fits.push_back({image->getPixelData(), measureFit(*image)});
        }
    }
    return isReady();
}

Fit PanelSkin::fitOf(const juce::Image& image) const {
    if (image.isValid()) {
        for (const auto& entry : fits) {
            if (entry.first == image.getPixelData()) return entry.second;
        }
    }
    return {};
}

juce::File PanelSkin::findDirectory() {
    auto dir = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
    for (int i = 0; i < 8 && dir.exists(); ++i) {
        dir = dir.getParentDirectory();
        const auto candidate =
            dir.getChildFile("content").getChildFile("skin").getChildFile(
                "rendered");
        if (candidate.isDirectory()) return candidate;
    }
    return {};
}

juce::Rectangle<float> fit(juce::Rectangle<float> bounds) {
    const float aspect = kPanelWidthMm / kPanelHeightMm;
    float w = bounds.getWidth();
    float h = w / aspect;
    if (h > bounds.getHeight()) {
        h = bounds.getHeight();
        w = h * aspect;
    }
    return {bounds.getX() + (bounds.getWidth() - w) * 0.5f,
            bounds.getY() + (bounds.getHeight() - h) * 0.5f, w, h};
}

/** Blit *image* so that **the part inside it** lands on `box`, and the margin
    the camera left round the part falls outside — which is where a contact
    shadow belongs. */
void drawFitted(juce::Graphics& g, const PanelSkin& skin,
                const juce::Image& image, juce::Rectangle<float> box) {
    const Fit fit = skin.fitOf(image);
    const float w = box.getWidth() / juce::jmax(0.05f, fit.fx);
    const float h = box.getHeight() / juce::jmax(0.05f, fit.fy);
    // The part's centre sits at `fit.c` of the destination, so putting that
    // point on the box's centre is one subtraction per axis.
    g.drawImage(image,
                {box.getCentreX() - w * fit.cx, box.getCentreY() - h * fit.cy,
                 w, h},
                juce::RectanglePlacement::stretchToFit);
}

juce::Rectangle<float> partBounds(juce::Rectangle<float> into,
                                  const Opening& part) {
    return mmRect(into, part.x - part.width * 0.5f,
                  part.y - part.height * 0.5f, part.width, part.height);
}

void paintPart(juce::Graphics& g, juce::Rectangle<float> into,
               const Opening& part, const PanelSkin* skin, float value) {
    // **A cap the art draws is a place to press, painted by nobody** (tint
    // `art`, compose_panel.effects_controls): the section's image already
    // carries it, and a second drawing over it would double the part.
    if (std::strcmp(part.tint, "art") == 0) return;
    const float s = scaleOf(into);
    const auto box = partBounds(into, part);

    // **The rendered part, when there is one.** Everything below this is the
    // fallback: enough to place a control and to be compared by arithmetic,
    // and not what the panel is meant to look like.
    if (skin != nullptr && skin->isReady()) {
        switch (part.kind) {
        case Kind::rocker: {
            // Its own sprite, not a cap turned: the six lenses are modelled on
            // the face and rendered with it, so their level is a ratio inside
            // one frame rather than between two renders.
            if (skin->rocker.isValid()) {
                drawFitted(g, *skin, skin->rocker, box);
                return;
            }
            break;
        }
        case Kind::button: {
            const bool portrait = part.height > part.width;
            const auto& set = portrait ? skin->capVert : skin->capHorz;
            const auto& image = set[tintIndex(part.tint)];
            if (image.isValid()) {
                drawFitted(g, *skin, image, box);
                return;
            }
            break;
        }
        case Kind::lamp: {
            // **A mark that is off is already in the rocker's sprite**, so it
            // draws nothing at all; only the lit one is overlaid. Blitting an
            // unlit lens over the body would double the part it is standing on.
            if (isTriangle(part)) {
                // ...except over art, which prints every arrow lit: there the
                // unlit one is drawn too, by the fallback below.
                if (value <= 0.5f) {
                    if (!overArt(part)) return;
                    break;
                }
                const auto& mark = part.shape[4] == 'l' ? skin->markLeftOn
                                                        : skin->markRightOn;
                if (mark.isValid()) {
                    drawFitted(g, *skin, mark, box);
                    return;
                }
                break;
            }
            const auto& image = value > 0.5f ? skin->lampOn : skin->lampOff;
            if (image.isValid()) {
                drawFitted(g, *skin, image, box);
                return;
            }
            break;
        }
        case Kind::knob: {
            if (skin->knobFrames > 0) {
                const int side = skin->knobStrip.getWidth();
                const int frame = juce::jlimit(
                    0, skin->knobFrames - 1,
                    int(value * float(skin->knobFrames - 1) + 0.5f));
                g.drawImage(skin->knobStrip, int(box.getX()), int(box.getY()),
                            int(box.getWidth()), int(box.getHeight()), 0,
                            frame * side, side, side);
                return;
            }
            break;
        }
        case Kind::fader: {
            if (skin->faderCap.isValid()) {
                // The slot is drawn, the cap is blitted, and the cap travels:
                // `part` is the **cut**, 4.5 mm, and the cap that runs in it is
                // 16.6 — measured, and the reason the two are separate numbers.
                g.setColour(of(kFaderSlot));
                g.fillRoundedRectangle(box, 0.6f * s);
                const float capW = 16.6f * s, capH = 10.0f * s;
                const float travel = box.getHeight() - capH;
                const float y = box.getBottom() - capH - value * travel;
                g.drawImage(skin->faderCap,
                            juce::Rectangle<float>(box.getCentreX() - capW * 0.5f,
                                                   y, capW, capH),
                            juce::RectanglePlacement::stretchToFit);
                return;
            }
            break;
        }
        default:
            break;
        }
    }

    switch (part.kind) {
    case Kind::knob: {
        g.setColour(of(kKnobBody));
        g.fillEllipse(box);
        // A line to the rim rather than a dot: what reads a knob's angle at
        // panel scale is the radius, not a mark on it.
        const auto c = box.getCentre();
        g.setColour(of(kInkLight));
        g.drawLine(c.x, c.y, c.x, c.y - box.getHeight() * 0.41f,
                   juce::jmax(1.0f, 0.5f * s));
        break;
    }
    case Kind::button: {
        // **What reads round a Nord button is the sheet's cut edge**, not the
        // cap against the panel: a shadow above and a chamfer catching the key
        // below. The mockup paints exactly this and `panel.py` models it in
        // three dimensions; a plain rectangle here would be a third painter
        // disagreeing with the other two.
        const float cut = juce::jmax(1.0f, 0.5f * s);
        const float r = 1.1f * s;
        g.setColour(of(kCapCut));
        g.fillRoundedRectangle(box.expanded(cut), r);
        g.setColour(of(kCapChamfer));
        g.fillRoundedRectangle(
            box.expanded(cut, 0.0f).withBottom(box.getBottom() + cut), r);
        g.setColour(capColour(part.tint));
        g.fillRoundedRectangle(box, 0.8f * s);
        break;
    }
    case Kind::lamp:
        if (isTriangle(part)) {
            // **The lamp on a rocker's face.** Apex outward, at the name it
            // selects; the measured lens is 0.256 of the rocker's width by
            // 0.318, which is what the opening already carries.
            const float sign = part.shape[4] == 'l' ? -1.0f : 1.0f;
            const auto c = box.getCentre();
            const float mw = 11.4f * 0.256f * s, mh = 11.4f * 0.432f * s;
            juce::Path mark;
            mark.startNewSubPath(c.x + sign * mw * 0.5f, c.y);
            mark.lineTo(c.x - sign * mw * 0.5f, c.y - mh * 0.5f);
            mark.lineTo(c.x - sign * mw * 0.5f, c.y + mh * 0.5f);
            mark.closeSubPath();
            g.setColour(of(value > 0.5f ? kMarkOn : kMarkOff));
            g.fillPath(mark);
        } else {
            g.setColour(of(kLampOff));
            g.fillEllipse(box);
        }
        break;
    case Kind::rocker: {
        // The sheet's cut edge and its chamfer, the same three passes as a
        // cap — a rocker sits in a punched opening exactly as one does. Its
        // face is blank: the marks on it are lamps with their own openings.
        const float cut = 0.5f * s;
        const float r = 1.8f * s;
        g.setColour(of(kCapCut));
        g.fillRoundedRectangle(box.expanded(cut, cut), r);
        g.setColour(of(kCapChamfer));
        g.fillRoundedRectangle(
            box.expanded(cut, 0.0f).withBottom(box.getBottom() + cut), r);
        g.setColour(of(kCapBlack));
        g.fillRoundedRectangle(box, 1.5f * s);
        break;
    }
    case Kind::fader: {
        // `part.width` is the **cut**, 4.5 mm, and the knob that runs in it is
        // 16.6 — both measured off the photographs. The punch list carries the
        // cut because that is what the sheet loses; the layout clears the knob
        // because that is what the eye and the neighbour meet.
        g.setColour(of(kFaderSlot));
        g.fillRoundedRectangle(box, 0.6f * s);
        const float capW = 16.6f * s;
        const float capH = 10.0f * s;
        g.setColour(of(kFaderCap));
        g.fillRoundedRectangle(
            juce::Rectangle<float>(box.getCentreX() - capW * 0.5f,
                                   box.getCentreY() - capH * 0.5f, capW, capH),
            0.8f * s);
        break;
    }
    case Kind::ladder: {
        const int n = juce::jmax(1, part.segments);
        const float step = box.getHeight() / float(n);
        for (int i = 0; i < n; ++i) {
            const float top =
                box.getBottom() - float(i + 1) * step + step * 0.15f;
            g.setColour(float(i) < float(n) * 0.6f ? of(kLadderOn)
                                                   : of(kLadderOff));
            g.fillRect(box.getX(), top, box.getWidth(), step * 0.7f);
        }
        break;
    }
    case Kind::display: {
        g.setColour(of(kDisplayInk));
        g.fillRoundedRectangle(box, 0.8f * s);
        // **The window's furniture, from the same arithmetic the mockup uses.**
        // A display drawn as a filled rectangle is 17 % of this sheet in black
        // and reads as a hole. The numbers are published in `PanelLayout.h` by
        // the composer rather than repeated here: `painter_check` compares the
        // two painters pixel for pixel, so content stated twice is a
        // disagreement waiting to happen.
        if (std::strcmp(part.id, "program.display") == 0) {
            const float pad = kLegendCapMm * 0.6f;
            const float head = kLegendCapMm + pad * 1.6f;
            const float pitch =
                (part.height - head - pad) / float(kBrowserRows);

            g.setColour(of(kDisplayRow));
            const float top = box.getY() + (head + float(kBrowserSelected)
                                            * pitch) * s;
            g.fillRect(juce::Rectangle<float>(box.getX() + pad * 0.5f * s, top,
                                              box.getWidth() - pad * s,
                                              pitch * s));

            g.setColour(of(kDisplayRule));
            const float rule = juce::jmax(1.0f, 0.2f * s);
            for (int i = 0; i <= kBrowserRows; ++i) {
                const float y = box.getY() + (head + float(i) * pitch) * s;
                g.fillRect(box.getX() + pad * 0.5f * s, y,
                           box.getWidth() - pad * s, rule);
            }

            float edge = pad;
            for (int i = 0; i < kBrowserColumnCount; ++i) {
                if (i > 0) {
                    g.fillRect(box.getX() + (edge - pad * 0.4f) * s,
                               box.getY() + pad * 0.6f * s, rule,
                               (part.height - pad * 1.1f) * s);
                }
                edge += (part.width - pad * 2.0f) * kBrowserColumns[i];
            }

            g.setColour(of(kDisplayHead));
            g.setFont(juce::Font(juce::FontOptions(
                kLegendCapMm * 0.82f / kCapRatio * s)));
            edge = pad;
            for (int i = 0; i < kBrowserColumnCount; ++i) {
                g.drawText(kBrowserHeader[i],
                           juce::Rectangle<float>(
                               box.getX() + edge * s, box.getY() + pad * 0.5f * s,
                               (part.width - pad * 2.0f) * kBrowserColumns[i] * s,
                               kLegendCapMm * 1.4f * s),
                           juce::Justification::topLeft, false);
                edge += (part.width - pad * 2.0f) * kBrowserColumns[i];
            }
        } else if (std::strcmp(part.id, "synth.envelope") == 0) {
            // A / D / R with the sustain implied — the section's own model,
            // ticket 16 — at the resting pose the composer publishes.
            const float pad = kLegendCapMm * 0.6f;
            const float x0 = box.getX() + pad * s;
            const float y0 = box.getY() + pad * s;
            const float w = box.getWidth() - pad * 2.0f * s;
            const float h = box.getHeight() - pad * 2.0f * s;
            const float a = kEnvelopePose[0], d = kEnvelopePose[1];
            const float r = kEnvelopePose[2];
            const float sustain = y0 + h * (1.0f - kEnvelopeSustain);
            const float hold = 1.0f - (a + d + r);

            g.setColour(of(kDisplayRule));
            g.fillRect(x0, y0 + h, w, juce::jmax(1.0f, 0.2f * s));

            juce::Path curve;
            curve.startNewSubPath(x0, y0 + h);
            curve.lineTo(x0 + w * a, y0);
            curve.lineTo(x0 + w * (a + d), sustain);
            curve.lineTo(x0 + w * (a + d + hold), sustain);
            curve.lineTo(x0 + w, y0 + h);
            g.setColour(of(kDisplayHead));
            g.strokePath(curve, juce::PathStrokeType(juce::jmax(1.0f,
                                                               0.35f * s)));
        }
        break;
    }
    }
}

void paintPanel(juce::Graphics& g, juce::Rectangle<float> into,
                const PanelSkin* skin, const float* values) {
    const float s = scaleOf(into);

    // **Under a rendered sheet the ground is dark, not red.** The sheet is
    // punched, so its openings are transparent, and whatever is painted first
    // shows through all 71 of them. A hole in a Nord's faceplate shows the
    // inside of the instrument; filling the body's red behind it ringed every
    // cap with a red halo, which is what the first skinned render came back
    // with. The sheet carries the body itself now, so nothing of this shows
    // except through the holes.
    const bool haveSheet = skin != nullptr && skin->sheet.isValid();
    g.setColour(haveSheet ? of(kCapCut) : of(kBody));
    g.fillRect(into);

    // **The rendered sheet stands in for all of it.** The bands, their edges
    // and every legend are on it already — drawn under one light rig from the
    // same table — so painting them underneath would be painting twice and
    // the second one would show through the first's antialiasing.
    if (haveSheet)
        g.drawImage(skin->sheet, into, juce::RectanglePlacement::stretchToFit);

    for (const auto& band : kBands) {
        if (haveSheet) break;
        const auto box = mmRect(into, band.x, band.y, band.width, band.height);
        // The plate's edge is what separates it from the body — a shadow above
        // and a lit catch below. Plate against body measures 1.02 : 1 on the
        // hardware, so a value difference is not carrying that separation and
        // must not be asked to.
        g.setColour(of(kSeam));
        g.fillRoundedRectangle(box.expanded(0.75f * s), 2.0f * s);
        g.setColour(of(kCatch));
        g.fillRoundedRectangle(
            box.expanded(0.75f * s).withTop(box.getY() + 0.75f * s), 2.0f * s);
        g.setColour(of(kPlate));
        g.fillRoundedRectangle(box, 2.0f * s);
    }

    // **A section reproduced from flat art is blitted, not drawn.** LAYER EFFECTS
    // carries the Stage 4's own diagram — cards, borders, silkscreen and our sprites
    // already in its holes — so its `ArtPanel` names an image that is scaled into the
    // rect, over the ground and under nothing (it has no composed controls of its
    // own). Loaded once from the same directory the skin comes from, so the flat and
    // the skinned render agree.
    for (const auto& ap : kArtPanels) {
        static const juce::Image art =
            loadImage(PanelSkin::findDirectory(), ap.asset);
        if (art.isValid())
            g.drawImage(art, mmRect(into, ap.x, ap.y, ap.width, ap.height),
                        juce::RectanglePlacement::stretchToFit);
    }

    // **A rule round the compound groups.** Two Nord photographs draw a thin
    // light outline round the select group and round nothing else on the
    // section; the title crosses its top edge, so the line is broken where the
    // legend sits. Under the tabs and the controls, over the band.
    for (const auto& rule : kRules) {
        if (haveSheet) break;
        const auto box = mmRect(into, rule.x, rule.y, rule.width, rule.height);
        const float top = box.getY() + (kBoxTitleTopMm + kLegendCapMm * 0.5f) * s;
        g.setColour(of(kRule));
        juce::Rectangle<float> frame(box.getX(), top, box.getWidth(),
                                     box.getBottom() - top);
        g.drawRoundedRectangle(frame, 2.0f * s, juce::jmax(1.0f, 0.3f * s));
    }

    // The section tabs, over the bands and under every control. Same proud
    // treatment as a band, one size down — six photographs over four
    // instruments put a Nord's section name on a light plate rather than on
    // the metal.
    for (const auto& tab : kTabs) {
        if (haveSheet) break;
        const auto box = mmRect(into, tab.x, tab.y, tab.width, tab.height);
        g.setColour(of(kSeam));
        g.fillRoundedRectangle(box.expanded(0.4f * s), 1.2f * s);
        g.setColour(of(kPale));
        g.fillRoundedRectangle(box, 1.2f * s);
    }

    std::size_t index = 0;
    for (const auto& part : kOpenings) {
        paintPart(g, into, part, skin,
                  values != nullptr ? values[index] : 0.5f);
        ++index;
    }

    if (haveSheet) return;   // the ink is on the sheet

    for (const auto& legend : kLegends) {
        g.setColour(of(legend.pale ? kInkDark : kInkLight));
        const auto box =
            mmRect(into, legend.x, legend.y, legend.width, legend.height);
        // **Squeezed to the width the composer reserved.** Every gap on this
        // panel was packed against Arial Narrow's metrics; a font half a
        // millimetre wider per word would walk through clearances the punch
        // list guarantees. The recorded ink rectangle is the contract, so the
        // glyphs are scaled into it rather than trusted to measure the same.
        auto font = juce::Font(juce::FontOptions(
            legend.cap / kCapRatio * s,
            legend.bold ? juce::Font::bold : juce::Font::plain));
        const float natural = juce::GlyphArrangement::getStringWidth(
            font, juce::String(legend.text));
        if (natural > 0.0f)
            font = font.withHorizontalScale(box.getWidth() / natural);
        g.setFont(font);
        g.drawText(juce::String(legend.text), box,
                   juce::Justification::centredLeft, false);
    }
}

}  // namespace nordvst::panel
