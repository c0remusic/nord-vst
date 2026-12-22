// The hover text in the editor (HoverTip.h): shown for every part of the rack and every key of the MENU
// display at several sizes of the window, it lies whole inside the window, off the part it speaks of,
// and its words fit its box; a press puts it away. Known-bad: JUCE's own place for a tooltip covers parts.
//
//   hover-tip-test                          the test
//   hover-tip-test --draw <out.png> <width> <scale> <x> <y>
//                                           the editor with the text of rack pixel (x, y), for the eye
//
// Needs content/rack (the rack's images); exits 2 without them, like editor_repaint.

#include "../source/plugin/PluginEditor.h"
#include "../source/plugin/PluginProcessor.h"

#include <iostream>
#include <set>
#include <string>
#include <vector>

namespace {

namespace rack = nordvst::rack;

int failures = 0;

void check(bool ok, const std::string& what) {
    std::cout << (ok ? "  ok    " : "  FAIL  ") << what << '\n';
    if (!ok) ++failures;
}

nordvst::HoverTip& tipOf(NordVstEditor& editor) {
    for (auto* c : editor.getChildren())
        if (auto* t = dynamic_cast<nordvst::HoverTip*>(c)) return *t;
    std::abort();
}

/** Shows the text of window point `at`, as the rest of the mouse there does. */
NordVstEditor::Hover show(NordVstEditor& editor, juce::Point<float> at) {
    auto h = editor.hoverAt(at);
    auto& tip = tipOf(editor);
    tip.standOff(h.part, h.above);
    if (h.text.isNotEmpty()) tip.displayTip(editor.localPointToGlobal(at.roundToInt()), h.text);
    return h;
}

void press(NordVstEditor& editor, juce::Point<float> at) {
    const auto now = juce::Time::getCurrentTime();
    const juce::MouseEvent e{juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys(),
                             juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                             juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX,
                             juce::MouseInputSource::defaultTiltY, &editor, &editor, now, at, now, 1, false};
    editor.mouseDown(e);
    editor.mouseUp(e);
}

/** The middle of every part of the rack, in its pixels. */
std::vector<juce::Point<float>> middles() {
    std::vector<juce::Point<float>> at;
    for (const auto& k : rack::kKnobs) at.emplace_back(k.x, k.y);
    for (const auto& f : rack::kFaders) at.emplace_back(f.x, f.bottom), at.emplace_back(f.x, f.top);
    for (const auto& l : rack::kLadders) at.emplace_back(l.x[0], l.y[0]);
    for (const auto& e : rack::kEncoders) at.emplace_back(e.x, e.y);
    for (const auto& b : rack::kButtons) at.emplace_back((b.x0 + b.x1) / 2, (b.y0 + b.y1) / 2);
    for (const auto& a : rack::kArrows) at.emplace_back(a.x, a.y);
    for (const auto& a : rack::kKeyArrows) at.emplace_back(a.x, a.y);
    for (const auto& l : rack::kLamps) at.emplace_back(l.x, l.y);
    return at;
}

/** The middle of lamp `id`, in the rack's pixels. */
juce::Point<float> lamp(std::string_view id) {
    for (const auto& l : rack::kLamps)
        if (id == l.id) return {l.x, l.y};
    std::abort();
}

}  // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    NordVstProcessor processor;
    NordVstEditor editor(processor);
    if (!editor.rackInstalled()) {
        std::cerr << "  content/rack is not installed: this test draws the rack\n";
        return 2;
    }
    const auto sized = [&](int width) { editor.setSize(width, juce::roundToInt(float(width) * rack::kRackHeight / rack::kRackWidth)); };
    const auto inWindow = [&](juce::Point<float> p) { return p * (float(editor.getWidth()) / rack::kRackWidth); };

    if (argc == 7 && juce::String(argv[1]) == "--draw") {
        sized(juce::String(argv[3]).getIntValue());
        show(editor, inWindow({juce::String(argv[5]).getFloatValue(), juce::String(argv[6]).getFloatValue()}));
        const auto image = editor.createComponentSnapshot(editor.getLocalBounds(), true, juce::String(argv[4]).getFloatValue());
        const auto out = juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]);
        out.deleteFile();
        juce::FileOutputStream stream(out);
        return stream.openedOk() && juce::PNGImageFormat().writeImageToStream(image, stream) ? 0 : 1;
    }

    auto& tip = tipOf(editor);
    const auto parts = middles();
    for (const int width : {700, 1400, 2100, 3195}) {
        sized(width);
        int silent = 0, over = 0, outside = 0, juces = 0;
        juce::LookAndFeel_V4 plain;
        for (const auto& p : parts) {
            const auto at = inWindow(p);
            const auto h = show(editor, at);
            if (h.text.isEmpty() || !tip.isVisible()) {
                ++silent;
                continue;
            }
            over += tip.getBounds().intersects(h.part);
            outside += !editor.getLocalBounds().contains(tip.getBounds());
            juces += plain.getTooltipBounds(h.text, at.roundToInt(), editor.getLocalBounds()).intersects(h.part);
        }
        const auto size = std::to_string(width) + " px: ";
        check(silent == 0, size + "each of the " + std::to_string(parts.size()) + " parts shows its text");
        check(over == 0, size + "off its part");
        check(outside == 0, size + "inside the window");
        check(juces > 0, size + "known-bad: JUCE's own place covers " + std::to_string(juces) + " parts");
    }

    // the MENU display: its keys in the program's view, then in a list, off the whole display
    sized(1400);
    const auto sweep = [&] {
        std::set<std::string> texts;
        const auto glass = rack::kScreens[1];
        int over = 0;
        for (float y = glass.y0; y <= glass.y1; y += 8.0f)
            for (float x = glass.x0; x <= glass.x1; x += 8.0f)
                if (const auto h = show(editor, inWindow({x, y})); h.text.isNotEmpty()) {
                    texts.insert(h.text.toStdString());
                    over += tip.getBounds().intersects(h.part);
                }
        check(over == 0, "a display key's text is off the display");
        return texts;
    };
    const auto holds = [](const std::set<std::string>& texts, std::string_view start) {
        return std::any_of(texts.begin(), texts.end(), [&](const std::string& t) { return t.starts_with(start); });
    };
    const auto program = sweep();
    check(holds(program, "LIST") && holds(program, "BROWSE") && !holds(program, "EXIT"), "the program's view: LIST and BROWSE, no EXIT");
    press(editor, editor.menuParts().list.getCentre());
    const auto list = sweep();
    check(holds(list, "EXIT") && holds(list, "Num") && holds(list, "Cat") && !holds(list, "BROWSE"), "a list: EXIT, Num and Cat, no BROWSE");

    // its pages, each opened by its lamp: every key they have, and no other's
    const auto page = [&](const char* what, std::string_view id, std::initializer_list<std::string_view> keys) {
        press(editor, inWindow(lamp(id)));
        const auto texts = sweep();
        check(texts.size() == keys.size() && std::all_of(keys.begin(), keys.end(), [&](auto k) { return holds(texts, k); }),
              std::string(what) + ": " + std::to_string(texts.size()) + " texts, its own");
    };
    page("KEYBOARD SPLIT", "menu/SET KEY", {"EXIT", "Choisit ce point", "La note o", "Sur combien", "Change la valeur"});
    page("MASTER CLOCK", "menu/TAP/SET▼", {"EXIT", "Le tempo", "Un battement", "TAP", "KBS"});
    page("STORE AS", "menu/STORE AS...", {"EXIT", "Del", "Ins", "Passe des majuscules", "Choisit la cat", "\xc3\x89" "crit cette lettre"});
    for (const auto& [box, text] : {std::pair{editor.menuParts().erase, "Del"}, std::pair{editor.menuParts().insert, "Ins"}})
        check(editor.hoverAt(box.getCentre()).text.startsWith(text), std::string(text) + " is on its own key");
    press(editor, editor.menuParts().category.getCentre());
    check(holds(sweep(), "Donne cette cat"), "STORE AS's categories");

    // a press puts it away, at once
    const auto mono = inWindow(lamp("synth/MONO"));
    show(editor, mono);
    const bool shown = tip.isVisible();
    press(editor, mono);
    check(shown && !tip.isVisible(), "a press puts the text away");
    // the mouse on another part that shares the text: away too, for it may cover that one
    show(editor, mono);
    const auto key = editor.hoverAt(inWindow(lamp("synth/LEGATO")));
    const bool same = key.text == editor.hoverAt(mono).text;
    tip.standOff(key.part, key.above);
    check(same && !tip.isVisible(), "a part that shares the text puts it away first");

    // a control a Morph moves says its values, on the knob and on its lamp, and follows the source; any other its text
    {
        const juce::String freq = "synth.a.filter.freq";
        processor.prepareToPlay(48000.0, 64);
        processor.state().getParameter("synth.focus")->setValueNotifyingHost(0.0f);
        const auto onLamp = inWindow(lamp("synth/FREQ"));
        const auto& k = *std::find_if(std::begin(rack::kKnobs), std::end(rack::kKnobs), [](const auto& x) { return std::string_view(x.id) == "synth/FREQ"; });
        const auto onKnob = inWindow({k.x, k.y});
        const auto plain = editor.hoverAt(onKnob);
        processor.setMorphDepth(nordvst::panel::MorphSource::wheel, freq, processor.state().getParameter(freq)->getValue() > 0.5f ? -0.4f : 0.4f);
        const auto rest = show(editor, onKnob);
        juce::AudioBuffer<float> audio(2, 64);
        juce::MidiBuffer cc;
        cc.addEvent(juce::MidiMessage::controllerEvent(1, 1, 127), 0);
        processor.processBlock(audio, cc);
        const auto full = show(editor, onKnob);
        check(!plain.live && rest.live && plain.text != rest.text && rest.text != full.text, "FREQ says its Morph, as the wheel moves: " + full.text.toStdString());
        check(editor.hoverAt(onLamp).text == full.text, "and so does its lamp");
        check(!tip.getBounds().intersects(full.part) && editor.getLocalBounds().contains(tip.getBounds()), "its text off the knob, in the window");
        // while its text waits to show, JUCE is told the first; then each, and another part's, or after a press, its own
        const auto other = editor.hoverAt(inWindow(lamp("synth/MONO")));
        tip.standOff(other.part, other.above);
        tip.standOff(rest.part, rest.above);
        check(tip.told("one", true) == "one" && tip.told("two", true) == "one", "a text that moves waits as it first was");
        show(editor, onKnob);
        check(tip.told("three", true) == "three" && tip.told("four", true) == "four", "and follows once it shows");
        tip.putAway();
        check(tip.told("five", true) == "five" && tip.told("six", false) == "six" && tip.told("seven", true) == "seven", "put away, or still, it starts afresh");
        processor.clearMorphs(nordvst::panel::MorphSource::wheel);
        check(editor.hoverAt(onKnob).text == plain.text, "no Morph: its text again");
    }

    return failures == 0 ? 0 : 1;
}
