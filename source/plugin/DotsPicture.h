#pragma once
// A screen's dots (Oled.h) as a picture, made again when the dots or the size change: the rack's two
// displays and the browser window are drawn with it.

#include "Oled.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>

namespace nordvst {

/** The displays' glass, behind their dots. */
inline const juce::Colour kGlass = juce::Colour::fromRGB(9, 10, 14);

// Where part `b` of a sheet `across` dots wide lies when the sheet is drawn over `sheet`; empty for
// an empty part.
[[nodiscard]] inline juce::Rectangle<float> placed(const oled::Box& b, juce::Rectangle<float> sheet, int across) {
    if (b.empty()) return {};
    const float dot = sheet.getWidth() / float(across);
    return {sheet.getX() + float(b.x0) * dot, sheet.getY() + float(b.y0) * dot, float(b.x1 - b.x0 + 1) * dot, float(b.y1 - b.y0 + 1) * dot};
}

struct DotsPicture {
    oled::Oled dots;
    juce::Image image;

    /** Draws `now` over `box`, at the resolution `g` is drawn at. */
    void draw(juce::Graphics& g, const oled::Oled& now, juce::Rectangle<float> box, juce::Colour ink) {
        const float scale = g.getInternalContext().getPhysicalPixelScaleFactor();
        const int w = juce::roundToInt(box.getWidth() * scale), h = juce::roundToInt(box.getHeight() * scale);
        if (image.getWidth() != w || image.getHeight() != h || !(now == dots)) {
            image = drawn(now, w, h, ink);
            dots = now;
        }
        g.drawImage(image, box);
    }

private:
    // `screen` on `width` x `height` pixels: each pixel inked by the share of it that lit dots
    // cover, so the dots keep one size at any scale.
    static juce::Image drawn(const oled::Oled& screen, int width, int height, juce::Colour ink) {
        juce::Image image(juce::Image::ARGB, width, height, true);
        const juce::Image::BitmapData out(image, juce::Image::BitmapData::writeOnly);
        const float sx = float(screen.across()) / float(width), sy = float(screen.down()) / float(height);
        for (int y = 0; y < height; ++y) {
            const float y0 = float(y) * sy, y1 = float(y + 1) * sy;
            for (int x = 0; x < width; ++x) {
                const float x0 = float(x) * sx, x1 = float(x + 1) * sx;
                float lit = 0.0f;
                for (int dy = int(y0); dy < screen.down() && float(dy) < y1; ++dy)
                    for (int dx = int(x0); dx < screen.across() && float(dx) < x1; ++dx)
                        if (screen.at(dx, dy))
                            lit += (std::min(x1, float(dx + 1)) - std::max(x0, float(dx))) * (std::min(y1, float(dy + 1)) - std::max(y0, float(dy)));
                if (lit > 0.0f) out.setPixelColour(x, y, ink.withAlpha(std::min(1.0f, lit / (sx * sy))));
            }
        }
        return image;
    }
};

}  // namespace nordvst
