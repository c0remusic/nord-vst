// PIANO SELECT in the editor: the arrow drawn is the type of the piano the focused layer holds, however it
// came there; TYPE's key and a click on an arrow load a piano of another type onto that layer alone, off the
// message thread; and the parameters the arrows had, `piano.a.select` and `piano.b.select`, change neither
// the piano nor the arrow, automated or recalled.
//
// The types are read from the files themselves. Needs content/piano and content/rack; exits 2 without them.

#include "../source/nsmp/category.hpp"
#include "../source/plugin/PianoTypes.h"
#include "../source/plugin/PluginEditor.h"
#include "../source/plugin/PluginProcessor.h"
#include "temp_folder.h"

#include <iostream>
#include <string>
#include <vector>

namespace {

namespace rack = nordvst::rack;
namespace pt = nordvst::pianotypes;

int failures = 0;

void check(bool ok, const std::string& what) {
    std::cout << (ok ? "  ok    " : "  FAIL  ") << what << '\n';
    if (!ok) ++failures;
}

constexpr int kWidth = 1600;
constexpr float kScale = float(kWidth) / rack::kRackWidth;

void click(juce::Component& on, juce::Point<float> at) {
    const auto now = juce::Time::getCurrentTime();
    const juce::MouseEvent e{juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys(),
                             juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                             juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX,
                             juce::MouseInputSource::defaultTiltY, &on, &on, now, at, now, 1, false};
    on.mouseDown(e);
    on.mouseUp(e);
}

int typeOf(const juce::File& file) {
    juce::MemoryBlock head;
    juce::FileInputStream in(file);
    in.readIntoMemoryBlock(head, 4096);
    namespace cat = nordvst::category;
    return cat::pianoType(cat::pianoFamily({static_cast<const std::uint8_t*>(head.getData()), head.getSize()}));
}

// Whether the arrow is drawn lit: its middle near white. The red glow of the one beside it reaches it.
bool drawnLit(NordVstEditor& editor, const rack::Arrow& a) {
    const juce::Rectangle<int> middle(juce::roundToInt(a.x * kScale), juce::roundToInt(a.y * kScale), 1, 1);
    return editor.createComponentSnapshot(middle, true, 1.0f).getPixelAt(0, 0).getGreen() > 150;
}

}  // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    const TempFolder own("nordvst_piano_select");
    NordVstProcessor processor;
    processor.setPatchFolder(juce::File(own.path.wstring().c_str()));
    const auto pianos = NordVstProcessor::availablePianos();
    std::vector<int> types;
    for (const auto& f : pianos) types.push_back(typeOf(f));
    NordVstEditor editor(processor);
    const int from = types.empty() ? -1 : types.front(), to = pt::nextType(from, types);
    if (!editor.rackInstalled() || to < 0 || to == from) {
        std::cerr << "  content/rack, or pianos of two types in content/piano, are not there\n";
        return 2;
    }
    editor.setSize(kWidth, juce::roundToInt(float(kWidth) * rack::kRackHeight / rack::kRackWidth));
    const auto settle = [&] {
        for (int waited = 0; (processor.opening() || editor.readingHeads()) && waited < 60000; waited += 20)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    };
    settle();

    std::vector<const rack::Arrow*> arrows;
    for (const auto& a : rack::kArrows)
        if (rack::pianoTypeArrow(a)) arrows.push_back(&a);
    processor.clearPiano(0);
    processor.clearPiano(1);
    // the panel's words of the arrows lit, "" for none
    const auto lit = [&] {
        std::string words;
        for (const auto* a : arrows)
            if (drawnLit(editor, *a)) words += (words.empty() ? "" : " ") + std::string(a->option);
        return words;
    };
    const auto holds = [&](int layer, int piano) { return processor.pianoName(layer) == pianos[piano].getFileNameWithoutExtension(); };
    const auto press = [&] {
        for (const auto& b : rack::kButtons)
            if (b.action == rack::Button::pianotype) click(editor, {(b.x0 + b.x1) / 2 * kScale, (b.y0 + b.y1) / 2 * kScale});
    };
    const auto clickArrow = [&](int type) {
        for (const auto* a : arrows)
            if (std::string_view(a->option) == pt::kOptions[type]) click(editor, {a->x * kScale, a->y * kScale});
    };
    auto* const focus = processor.state().getParameter("piano.focus");
    const auto focusOn = [&](int layer) { focus->setValueNotifyingHost(focus->convertTo0to1(float(layer))); };

    // --- the arrow ---------------------------------------------------------------------------------
    check(arrows.size() == pt::kCount && lit().empty(), "no piano: no arrow");
    focusOn(0);
    for (int t = 0; t < pt::kCount; ++t)
        if (const int i = pt::pianoOf(t, types); i >= 0) {
            processor.loadPiano(pianos[i], 0);
            check(lit() == pt::kOptions[t], std::string("a piano of ") + pt::kOptions[t] + " loaded: its arrow alone, not \"" + lit() + "\"");
        }
    const int first = pt::pianoOf(from, types), other = pt::pianoOf(to, types);
    processor.loadPiano(pianos[first], 0);
    processor.loadPiano(pianos[other], 1);
    focusOn(1);
    check(lit() == pt::kOptions[to], "PIANO B in focus: its piano's");
    focusOn(0);
    check(lit() == pt::kOptions[from], "and A again: A's");
    (void)editor.frameChanges();
    processor.loadPiano(pianos[other], 0);
    check(!editor.frameChanges().isEmpty(), "a piano loaded with no parameter moved repaints the arrows");
    processor.loadPiano(pianos[first], 0);

    // --- TYPE, and the arrows -----------------------------------------------------------------------
    const auto onB = processor.pianoName(1);
    press();
    check(holds(0, first) && processor.opening(), "TYPE: the load is on its way, the panel not held");
    settle();
    check(holds(0, other) && processor.pianoName(1) == onB && lit() == pt::kOptions[to], "then " + std::string(pt::kOptions[to]) + "'s first piano, on A alone");
    // a second piano of a type, if one has two: what TYPE and the arrow come back to
    int type = -1, second = -1;
    for (int t = 0; t < pt::kCount && second < 0; ++t)
        for (int i = pt::pianoOf(t, types) + 1; i > 0 && i < int(types.size()); ++i)
            if (types[std::size_t(i)] == t) {
                type = t, second = i;
                break;
            }
    check(second >= 0, "a type has two pianos");
    if (second >= 0) {
        processor.loadPiano(pianos[second], 0);
        press();
        settle();
        const int left = pt::nextType(type, types);
        check(lit() == pt::kOptions[left], std::string("TYPE from ") + pt::kOptions[type] + ": on to " + pt::kOptions[left]);
        clickArrow(type);
        settle();
        check(holds(0, second) && lit() == pt::kOptions[type], "a click on its arrow: the last piano of the type, not its first");
        clickArrow(type);
        check(!processor.opening(), "and again: nothing to load");
    }
    for (int t = 0; t < pt::kCount; ++t)
        if (pt::pianoOf(t, types) < 0) {
            const auto before = processor.pianoName(0);
            clickArrow(t);
            settle();
            check(processor.pianoName(0) == before, std::string(pt::kOptions[t]) + " has no piano: its arrow does nothing");
        }
    processor.clearPiano(0);
    press();
    settle();
    check(lit() == pt::kOptions[pt::nextType(-1, types)], "TYPE with no piano: the first type there is");

    // --- the parameters ------------------------------------------------------------------------------
    processor.loadPiano(pianos[first], 0);
    auto* const select = processor.state().getParameter("piano.a.select");
    check(select != nullptr && processor.state().getParameter("piano.b.select") != nullptr, "the parameters are still there");
    for (int option = 0; option < pt::kCount; ++option) {
        select->setValueNotifyingHost(select->convertTo0to1(float(option)));
        settle();
        if (!holds(0, first) || lit() != pt::kOptions[from]) {
            check(false, "option " + std::to_string(option) + " moved the piano or the arrow");
            break;
        }
    }
    const auto stored = select->getText(select->convertTo0to1(0.0f), 64) == pt::kOptions[from] ? 1.0f : 0.0f;
    select->setValueNotifyingHost(select->convertTo0to1(stored));   // what an old project could hold: another type
    juce::MemoryBlock saved;
    processor.getStateInformation(saved);
    processor.loadPiano(pianos[other], 0);
    select->setValueNotifyingHost(1.0f);
    processor.setStateInformation(saved.getData(), int(saved.getSize()));
    settle();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    settle();
    check(holds(0, first) && lit() == pt::kOptions[from] && select->convertFrom0to1(select->getValue()) == stored,
          "a recall of a project holding another type: the piano saved and its arrow");

    // --- the arrow is no edit: the host is told of no change --------------------------------------------
    struct Host : juce::AudioProcessorListener {
        int told = 0;
        void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override { ++told; }
        void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails&) override { ++told; }
    } host;
    processor.addListener(&host);
    processor.loadPiano(pianos[other], 0);
    (void)editor.frameChanges();
    check(lit() == pt::kOptions[to] && host.told == 0, "the arrow moves to a loaded piano's type and the project is not marked as changed");
    select->setValueNotifyingHost(select->convertTo0to1(5.0f - stored));
    check(host.told > 0, "known-bad: a parameter written is seen");
    processor.removeListener(&host);
    return failures == 0 ? 0 : 1;
}
