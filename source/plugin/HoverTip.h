#pragma once
// The editor's hover text (HoverText.h), in JUCE's TooltipWindow: after kHoverMs of rest, inside the
// editor, so at its size and at the display's scale, in the panel's font and the displays' colours. It
// stands off the part it speaks of, which it never covers, and takes no mouse. A press puts it away.

#include "DotsPicture.h"
#include "PanelLayout.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace nordvst {

class HoverTip : public juce::TooltipWindow {
public:
    static constexpr int kHoverMs = 600;

    explicit HoverTip(juce::Component& editor) : TooltipWindow(&editor, kHoverMs) {
        setLookAndFeel(&look_);
        setInterceptsMouseClicks(false, false);
    }
    ~HoverTip() override { setLookAndFeel(nullptr); }

    /** The part under the mouse, in the editor's pixels, and the side its text goes to when there is room.
        Another part puts the text showing away, though the two share one: it stood off the first alone. */
    void standOff(juce::Rectangle<int> part, bool above) {
        if (part != look_.part) putAway();
        look_.part = part, look_.above = above;
    }
    void putAway() { hideTip(), waiting_.clear(); }
    /** What to give JUCE for that part's `text`. A `live` one, which moves by itself, waits as it first was: JUCE
        starts the wait again at every change. */
    juce::String told(const juce::String& text, bool live) {
        if (!live) return waiting_.clear(), text;
        if (waiting_.isEmpty() || isVisible()) waiting_ = text;
        return waiting_;
    }

private:
    juce::String waiting_;
    struct Look : juce::LookAndFeel_V4 {
        juce::Rectangle<int> part;
        bool above = false;
        juce::TextLayout words;   // as getTooltipBounds, which JUCE asks first, laid them out

        juce::Rectangle<int> getTooltipBounds(const juce::String& text, juce::Point<int>, juce::Rectangle<int> editor) override {
            // 15 px in the 1400 px window, with the window, and still read in a small one
            const float height = juce::jmax(13.0f, 15.0f * float(editor.getWidth()) / 1400.0f);
            // the rack's words are Calibri Bold (.scratch/stage4-3d/mod1/typeset.py); JUCE's own where it is missing
            juce::AttributedString s;
            const auto space = juce::String::charToString(0xa0);   // unbreakable: no line starts with ':' or ';'
            s.append(text.replace(" :", space + ":").replace(" ;", space + ";"), juce::FontOptions("Calibri", height, juce::Font::bold),
                     juce::Colour::fromRGB(panel::kInkLight.r, panel::kInkLight.g, panel::kInkLight.b));
            words.createLayout(s, height * 22.0f);
            const int w = int(std::ceil(words.getWidth() + height)), h = int(std::ceil(words.getHeight() + height * 0.7f));
            const int gap = juce::roundToInt(height * 0.4f);
            const int over = part.getY() - gap - h, under = part.getBottom() + gap;
            const bool up = above ? over >= editor.getY() : under + h > editor.getBottom();
            return juce::Rectangle<int>(part.getCentreX() - w / 2, up ? over : under, w, h).constrainedWithin(editor);
        }

        void drawTooltip(juce::Graphics& g, const juce::String&, int width, int height) override {
            g.fillAll(kGlass);
            g.setColour(juce::Colour::fromRGB(120, 130, 140));
            g.drawRect(0, 0, width, height);
            words.draw(g, juce::Rectangle<float>(float(width), float(height)).withSizeKeepingCentre(words.getWidth(), words.getHeight()));
        }
    };
    Look look_;
};

}  // namespace nordvst
