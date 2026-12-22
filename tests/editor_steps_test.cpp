// The editor's program steps load off the message thread (patch-nav ticket 03, e1030f0).
//
// A click on BANK (and PAGE, and LIST's steps) moves to another program. Since
// e1030f0 the editor's loads decode on a worker (NordVstProcessor::openLater):
// a step that called loadProgram itself would hold the panel for the seconds a
// piano takes to decode, and nothing else would notice. The merge of ticket 03
// with e1030f0 did exactly that, cleanly, so this drives the real editor: the
// click must leave the program as it was and a load pending, and the load must
// then land on another program.
//
// The editor creates its patch folder: the test hands it one of its own, in the
// temporary directory, and deletes it. Skipped without the factory programs.

#include "../source/nsmp/category.hpp"
#include "../source/plugin/PluginEditor.h"
#include "../source/plugin/PluginProcessor.h"
#include "../source/plugin/RackLayout.h"
#include "../source/plugin/StageImport.h"
#include "temp_folder.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    if (ok) return;
    std::cerr << "  FAIL  " << what << '\n';
    ++failures;
}

constexpr int kSynthB = nordvst::places::index(false, 1), kPianoB = nordvst::places::index(true, 1);

// A press at `at`, in the editor's coordinates.
juce::MouseEvent press(juce::Component& on, juce::Point<float> at, juce::ModifierKeys keys = {}) {
    const auto now = juce::Time::getCurrentTime();
    return {juce::Desktop::getInstance().getMainMouseSource(), at, keys,
            juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
            juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX,
            juce::MouseInputSource::defaultTiltY, &on, &on, now, at, now, 1, false};
}

// The editors here: 1600 px wide, of the rack's own proportions, so rack units scale straight to pixels.
constexpr int kWidth = 1600;

// Lamp `id`'s place in such an editor.
juce::Point<float> lampCentre(std::string_view id) {
    const float s = float(kWidth) / nordvst::rack::kRackWidth;
    for (const auto& l : nordvst::rack::kLamps)
        if (l.id == id) return {l.x * s, l.y * s};
    check(false, "no lamp " + std::string(id));
    return {};
}
void size(NordVstEditor& editor) {
    editor.setSize(kWidth, int(float(kWidth) * nordvst::rack::kRackHeight / nordvst::rack::kRackWidth));
}

// Every parameter's value, 0 to 1.
std::vector<float> valuesOf(const NordVstProcessor& processor) {
    std::vector<float> all;
    for (const auto* p : processor.getParameters()) all.push_back(p->getValue());
    return all;
}

// The rack's MOD 1 RATE knob.
const nordvst::rack::Knob& mod1Rate() {
    return *std::find_if(std::begin(nordvst::rack::kKnobs), std::end(nordvst::rack::kKnobs),
                         [](const auto& x) { return x.param != nullptr && std::string_view(x.param) == "mod1.rate"; });
}

// The centre of the rack's `action` key in such an editor; none when the rack has no such key.
std::optional<juce::Point<float>> keyCentre(nordvst::rack::Button action) {
    const float s = float(kWidth) / nordvst::rack::kRackWidth;
    for (const auto& b : nordvst::rack::kButtons)
        if (b.action == action) return juce::Point<float>{(b.x0 + b.x1) / 2 * s, (b.y0 + b.y1) / 2 * s};
    return {};
}

// The arrow printed beside BANK, under PAGE's keys: ► for 1, ◄ for -1.
std::optional<juce::Point<float>> bankArrow(int direction) {
    const float s = float(kWidth) / nordvst::rack::kRackWidth;
    for (const auto& a : nordvst::rack::kKeyArrows)
        if (a.shift && (nordvst::rack::kButtons[a.button].action == nordvst::rack::Button::pageOn) == (direction > 0)) return juce::Point<float>{a.x * s, a.y * s};
    return {};
}

// A click (press and release) at `at`.
void click(juce::Component& on, juce::Point<float> at, juce::ModifierKeys keys = {}) {
    const auto e = press(on, at, keys);
    on.mouseDown(e);
    on.mouseUp(e);
}

// Waits for the load under way (openLater), a minute at most.
void settle(NordVstProcessor& processor) {
    for (int waited = 0; processor.opening() && waited < 60000; waited += 50) juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
}

// Where a scan of `patches` puts `file`; none when it does not list it.
std::optional<nordvst::ns4::Place> placeOf(const juce::File& patches, const juce::File& file) {
    const auto at = nordvst::ns4::find(NordVstProcessor::scanPatches(patches), std::filesystem::path(file.getFullPathName().toWideCharPointer()));
    return at ? std::optional(at->place) : std::nullopt;
}

// A knob, or a stepping encoder one step, turned up: 41 rack pixels (kStepTravelPx).
template <typename Part>
void turnUp(juce::Component& on, const Part& part, juce::ModifierKeys keys = {}) {
    const float k = float(on.getWidth()) / nordvst::rack::kRackWidth;
    const juce::Point<float> from(part.x * k, part.y * k), to = from.translated(0.0f, -41.0f * k);
    const auto now = juce::Time::getCurrentTime();
    on.mouseDown(press(on, from, keys));
    on.mouseDrag({juce::Desktop::getInstance().getMainMouseSource(), to, keys,
                  juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                  juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX,
                  juce::MouseInputSource::defaultTiltY, &on, &on, now, from, now, 1, true});
    on.mouseUp(press(on, to));
}

// The ink of the rack's display `id`, as the editor paints it: its pixels lit or not.
std::string inkOf(juce::Component& editor, std::string_view id) {
    std::string ink;
    const float k = float(editor.getWidth()) / nordvst::rack::kRackWidth;
    for (const auto& s : nordvst::rack::kScreens) {
        if (id != s.id) continue;
        const auto glass = juce::Rectangle<float>(s.x0 * k, s.y0 * k, (s.x1 - s.x0) * k, (s.y1 - s.y0) * k).toNearestInt();
        const auto image = editor.createComponentSnapshot(glass, true, 1.0f);
        for (int y = 0; y < image.getHeight(); ++y)
            for (int x = 0; x < image.getWidth(); ++x) ink += image.getPixelAt(x, y).getBrightness() > 0.5f ? '#' : '.';
    }
    return ink;
}

// Every effect part shows the layer its layer's key was pressed on, SECTION off: the five layers each with its own
// value of every effect parameter, against a second instance whose five all hold that layer's, given the same clicks.
// Known-bad: the parts drawn for the layer before.
void layersShown() {
    namespace panel = nordvst::panel;
    const std::array<std::string, 5> layers{"piano.a.", "piano.b.", "synth.a.", "synth.b.", "synth.c."};
    const auto fill = [&](NordVstProcessor& p, const std::array<int, 5>& as) {
        int n = 0;
        for (const auto& spec : panel::kParameters) {
            const std::string id = spec.id;
            if (!id.starts_with(layers[0]) || !panel::isFocused(id.substr(layers[0].size()))) continue;
            ++n;
            for (std::size_t l = 0; l < layers.size(); ++l) {
                const int k = as[l];
                const float value = spec.optionCount > 0 ? float((k + n) % spec.optionCount) : spec.kind == panel::ParamKind::toggle ? float((k + n) % 2)
                                                                                                                                    : 0.1f + 0.2f * float(k);
                auto* param = p.state().getParameter(layers[l] + id.substr(layers[0].size()));
                param->setValueNotifyingHost(param->convertTo0to1(value));
            }
        }
        return n;
    };
    const float k = float(kWidth) / nordvst::rack::kRackWidth;
    const auto keyOf = [&](const std::string& on) {
        const auto* b = std::find_if(std::begin(nordvst::rack::kButtons), std::end(nordvst::rack::kButtons),
                                     [&](const auto& x) { return x.action == nordvst::rack::Button::layer && x.param != nullptr && on == x.param; });
        check(b != std::end(nordvst::rack::kButtons), "a key for " + on);
        return juce::Point<float>((b->x0 + b->x1) / 2 * k, (b->y0 + b->y1) / 2 * k);
    };
    const auto snapshot = [](NordVstEditor& e) { return e.createComponentSnapshot(e.getLocalBounds(), true, 1.0f); };
    const auto differ = [](const juce::Image& first, const juce::Image& second, juce::Rectangle<int> in) {
        const juce::Image::BitmapData a(first, juce::Image::BitmapData::readOnly), b(second, juce::Image::BitmapData::readOnly);
        int n = 0;
        for (int y = in.getY(); y < in.getBottom(); ++y)
            for (int x = in.getX(); x < in.getRight(); ++x) n += a.getPixelColour(x, y) != b.getPixelColour(x, y);
        return n;
    };
    const auto own = std::make_unique<NordVstProcessor>(), same = std::make_unique<NordVstProcessor>();
    const int params = fill(*own, {0, 1, 2, 3, 4});
    NordVstEditor editor(*own), expected(*same);
    size(editor), size(expected);
    std::array<juce::Image, 5> images;
    for (const std::size_t l : {2, 1, 4, 3, 0}) {   // each step turns every toggle over
        click(editor, keyOf(layers[l] + "on"));
        images[l] = snapshot(editor);
        std::array<int, 5> as;
        as.fill(int(l));
        fill(*same, as);
        click(expected, keyOf(layers[l] + "on"));
        // less the last row, which the plate does not quite cover
        const int off = differ(images[l], snapshot(expected), editor.getLocalBounds().withTrimmedBottom(1));
        check(off == 0, layers[l] + " pressed: " + std::to_string(off) + " pixels not its own");
    }
    // and an edit there is its alone; apart, as a knob turned writes on the display
    for (std::size_t l = 0; l < layers.size(); ++l) {
        click(editor, keyOf(layers[l] + "on"));
        const auto& rate = mod1Rate();
        std::array<float, 5> before, after;
        const auto read = [&](std::array<float, 5>& to) {
            for (std::size_t i = 0; i < layers.size(); ++i) to[i] = own->state().getRawParameterValue(layers[i] + "mod1.rate")->load();
        };
        read(before);
        turnUp(editor, rate);
        read(after);
        for (std::size_t i = 0; i < layers.size(); ++i) check((before[i] != after[i]) == (i == l), layers[l] + " turned: " + layers[i] + (i == l ? " moves" : " stays"));
        fill(*own, {0, 1, 2, 3, 4});
    }
    // calibration: each part of the effects tells one layer from another
    int parts = 0;
    const auto told = [&](const char* param, float x, float y, float half) {
        if (param == nullptr || !panel::isFocused(param)) return;
        ++parts;
        const auto box = juce::Rectangle<float>((x - half) * k, (y - half) * k, 2 * half * k, 2 * half * k).toNearestInt().getIntersection(editor.getLocalBounds());
        bool any = false;
        for (std::size_t l = 1; l < images.size(); ++l) any = any || differ(images[0], images[l], box) > 0;
        check(any, std::string("calibration: ") + param + " drawn otherwise on another layer");
    };
    for (const auto& x : nordvst::rack::kKnobs) told(x.param, x.x, x.y, 45.0f);
    for (const auto& x : nordvst::rack::kLamps)
        if (x.kind != nordvst::rack::Lamp::morph && x.kind != nordvst::rack::Lamp::meter) told(x.param, x.x, x.y, 12.0f);
    std::cout << "  " << params << " effect parameters a layer, " << parts << " knobs and lamps\n";
}

// A double-click on a knob puts it back to its default, as JUCE sends it: press, release, press,
// release, then mouseDoubleClick. Seen red when the reset needed the drag still held.
void doubleClickResets() {
    NordVstProcessor processor;
    NordVstEditor editor(processor);
    size(editor);
    const auto& rate = mod1Rate();
    const auto before = valuesOf(processor);
    turnUp(editor, rate);
    std::vector<juce::AudioProcessorParameter*> moved;
    for (std::size_t i = 0; i < before.size(); ++i)
        if (processor.getParameters()[int(i)]->getValue() != before[i]) moved.push_back(processor.getParameters()[int(i)]);
    check(moved.size() == 1, "a knob turned moves one parameter");
    const float k = float(editor.getWidth()) / nordvst::rack::kRackWidth;
    const auto e = press(editor, {rate.x * k, rate.y * k});
    editor.mouseDown(e), editor.mouseUp(e), editor.mouseDown(e), editor.mouseUp(e), editor.mouseDoubleClick(e);
    for (auto* p : moved) check(p->getValue() == p->getDefaultValue(), "a double-click puts it back to its default");
    // and a double-click away from every knob, after one was turned, moves nothing
    turnUp(editor, rate);
    const float turned = moved.empty() ? 0.0f : moved[0]->getValue();
    const auto away = press(editor, {2.0f, 2.0f});
    editor.mouseDown(away), editor.mouseUp(away), editor.mouseDoubleClick(away);
    check(moved.empty() || moved[0]->getValue() == turned, "a double-click off the knobs leaves the last one turned");
}

// What a host hears of the parameters: a gesture's begin, its changes, its end.
struct HostEar : juce::AudioProcessorListener {
    std::string heard;
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override { heard += 'c'; }
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails&) override {}
    void audioProcessorParameterChangeGestureBegin(juce::AudioProcessor*, int) override { heard += 'b'; }
    void audioProcessorParameterChangeGestureEnd(juce::AudioProcessor*, int) override { heard += 'e'; }
};

// The wheel on a knob, a fader and a list: a notch is four of the firmware's 127 steps, one with Shift, an
// option of a list, or as far on a long one; a fader keeps turning once its cap has left the mouse; off the parts, and on PROGRAM
// (a notch there would open a program over the edits), nothing moves.
void wheelTurns() {
    namespace rack = nordvst::rack;
    NordVstProcessor processor;
    NordVstEditor editor(processor);
    size(editor);
    const float k = float(editor.getWidth()) / rack::kRackWidth;
    const auto turn = [&](float x, float y, float notches, juce::ModifierKeys keys = {}) {
        editor.mouseWheelMove(press(editor, {x * k, y * k}, keys), {0.0f, notches * 0.234375f, false, false, false});
    };
    const auto heard = [&](float x, float y, float notches) {   // by the host
        HostEar host;
        processor.addListener(&host);
        turn(x, y, notches);
        processor.removeListener(&host);
        return host.heard;
    };
    const auto value = [&](const char* id) { return processor.state().getParameter(id)->getValue(); };
    const auto near = [](float a, float b) { return std::abs(a - b) < 1e-4f; };

    const auto& rate = mod1Rate();
    const auto before = valuesOf(processor);
    const auto gesture = heard(rate.x, rate.y, 1.0f);
    check(gesture == "bce", "the host hears a notch as a gesture: " + gesture);
    const auto once = valuesOf(processor);
    std::size_t at = 0;
    int moved = 0;
    for (std::size_t i = 0; i < before.size(); ++i)
        if (once[i] != before[i]) at = i, ++moved;
    check(moved == 1 && near(once[at] - before[at], 4.0f / 127), "a notch up turns the knob four steps, and it alone");
    turn(rate.x, rate.y, -1.0f, juce::ModifierKeys::shiftModifier);
    check(near(once[at] - valuesOf(processor)[at], 1.0f / 127), "with Shift a notch down turns it back one");

    const auto& fader = rack::kFaders[0];
    processor.state().getParameter(fader.param)->setValueNotifyingHost(0.0f);
    for (int i = 0; i < 40; ++i) turn(fader.x, fader.bottom, 1.0f);
    check(value(fader.param) == 1.0f, "a fader goes end to end with the mouse still, and stops there");

    // every knob, and the display's dials on each of their pages: a list goes by whole options
    int lists = 0, longs = 0;
    const auto listed = [&](float x, float y) {
        const auto raw = [&](std::string_view id) { return processor.state().getRawParameterValue(juce::String(id.data(), id.size()))->load(); };
        const auto id = rack::wheeled(x, y, raw, nordvst::panel::Focus("synth"));
        const auto* spec = nordvst::panel::parameter(id);
        if (spec == nullptr || spec->optionCount < 2) return turn(x, y, 1.0f);
        ++lists;
        processor.state().getParameter(id)->setValueNotifyingHost(0.0f);
        if (spec->optionCount == 129) {   // SUSTAIN: 0 to 127 under its OFF
            ++longs;
            turn(x, y, 1.0f);
            check(raw(id) == 4.0f, id + ": a notch is four options of a long list");
            turn(x, y, -1.0f, juce::ModifierKeys::shiftModifier);
            check(raw(id) == 3.0f, id + ": and one with Shift");
            return;
        }
        if (spec->optionCount > 64) return;
        turn(x, y, 0.5f);
        check(raw(id) == 0.0f, id + ": half a notch waits");
        const auto gesture = heard(x, y, 0.5f);
        check(raw(id) == 1.0f, id + ": a notch is an option");
        check(gesture == "bce", id + ": in a gesture: " + gesture);
    };
    for (const auto& x : rack::kKnobs) listed(x.x, x.y);
    for (const auto& c : nordvst::panel::kDialContexts) {
        for (const auto& other : nordvst::panel::kDialContexts) processor.state().getParameter(other.cap)->setValueNotifyingHost(&other == &c ? 1.0f : 0.0f);
        for (const auto& e : rack::kEncoders)
            if (e.kind == rack::Encoder::dial) listed(e.x, e.y);
    }
    check(lists > longs && longs > 0, "a list among them, and a long one");
    std::cout << "  the wheel: " << lists << " lists" << std::endl;

    const auto still = valuesOf(processor);
    turn(2.0f, 2.0f, 3.0f);
    for (const auto& e : rack::kEncoders)
        if (e.kind != rack::Encoder::dial) turn(e.x, e.y, 3.0f);
    check(valuesOf(processor) == still && !processor.opening(), "off the parts, and on the dials that open a sound, nothing moves");
}

}  // namespace

int main() {
    namespace rack = nordvst::rack;
    juce::ScopedJuceInitialiser_GUI gui;
    layersShown();   // needs no program
    doubleClickResets();
    wheelTurns();
    const TempFolder temp("nordvst_editor_steps");
    const juce::File patches(temp.path.wstring().c_str());

    NordVstProcessor processor;
    processor.setPatchFolder(patches);
    const auto library = NordVstProcessor::scanPatches(patches);
    juce::File first;
    if (!library.empty())
        for (const auto& bank : library[0].of(nordvst::ns4::PatchKind::program))
            for (const auto& slot : bank)
                if (first == juce::File() && !slot.empty()) first = juce::File(slot.wstring().c_str());
    if (first == juce::File()) {
        std::cout << "  the rest skipped: no factory programs\n";
        return failures == 0 ? 0 : 1;
    }
    processor.loadProgram(first);

    const auto bank = bankArrow(1);
    check(bank.has_value(), "the rack has a BANK key");

    if (bank) {
        NordVstEditor editor(processor);
        size(editor);
        const auto before = processor.programFile();
        click(editor, *bank);
        check(processor.programFile() == before, "the click itself loads nothing on the message thread");
        check(processor.opening(), "the click leaves a load pending (openLater)");

        settle(processor);
        check(!processor.opening(), "the load lands within a minute");
        check(processor.programFile() != before && processor.programFile().existsAsFile(),
              "and BANK moved to another program: " + processor.programFile().getFileName().toStdString());
    }

    // The Stage 4's E (manual p. 13): a sound opened lights it, though no parameter moves, and the program view has it.
    {
        NordVstEditor editor(processor);
        size(editor);
        processor.loadProgram(first);
        const auto pianos = processor.availablePianos();
        const auto plain = inkOf(editor, "menu");
        processor.setMorphDepth(nordvst::panel::MorphSource::wheel, "synth.a.filter.freq", processor.morphDepth(nordvst::panel::MorphSource::wheel, "synth.a.filter.freq") > 0.0f ? -0.5f : 0.5f);
        check(!editor.rackInstalled() || inkOf(editor, "menu") != plain, "edited: the MENU display has the E");
        processor.state().getParameter("piano.a.on")->setValueNotifyingHost(1.0f);
        processor.nameProgram(first);
        check(!processor.edited() && pianos.size() > 1, "calibration: no E, PIANO A on");
        processor.openLater(pianos[pianos[0].getFileNameWithoutExtension() == processor.pianoName(0) ? 1 : 0], {}, 0);
        settle(processor);
        check(processor.edited(), "a sound opened lights the E");
    }

    // The MENU's arrows (ticket 04), the program view's ◄ ► and the list view's ▲ ▼ (LIST opens it, EXIT
    // closes it): each glyph drawn inside the box its press hits, no box over another part, and each
    // press a move of ticket 03 (the place the library's own step gives).
    {
        namespace ns4 = nordvst::ns4;
        NordVstEditor editor(processor);
        const int width = 1600;
        editor.setSize(width, int(float(width) * rack::kRackHeight / rack::kRackWidth));
        auto& state = processor.state();
        const auto chooseB = [&] {
            for (const auto& e : nordvst::places::choose(kSynthB, "synth")) state.getParameter(e.param)->setValueNotifyingHost(state.getParameter(e.param)->convertTo0to1(e.raw));
        };
        chooseB();   // so the row under the title is not inverted, and its light is no arrow's
        const auto m = editor.menuParts();
        const auto image = editor.createComponentSnapshot(editor.getLocalBounds(), true, 1.0f);
        click(editor, m.list.getCentre());   // LIST
        const auto l = editor.menuParts();
        const auto listImage = editor.createComponentSnapshot(editor.getLocalBounds(), true, 1.0f);
        check(l.title.isEmpty() && l.on.isEmpty() && !l.rows[3].isEmpty(), "LIST: the list's parts in the program view's place");
        click(editor, l.list.getCentre());   // EXIT
        check(!editor.menuParts().title.isEmpty() && editor.menuParts().rows[0].isEmpty(), "EXIT: the program view again");
        const auto& grid = library[0].of(ns4::PatchKind::program);
        using Step = std::optional<ns4::Place> (*)(const ns4::Grid&, std::optional<ns4::Place>);
        struct Arrow {
            const char* name;
            juce::Rectangle<float> box;
            Step step;   // where ticket 03 says its press goes
        };
        const Arrow arrows[] = {
            {"down", l.down, [](const ns4::Grid& g, std::optional<ns4::Place> p) { return ns4::stepPatch(g, p, 1); }},
            {"up", l.up, [](const ns4::Grid& g, std::optional<ns4::Place> p) { return ns4::stepPatch(g, p, -1); }},
            {"program on", m.on, [](const ns4::Grid& g, std::optional<ns4::Place> p) { return ns4::stepPatch(g, p, 1); }},
            {"program back", m.back, [](const ns4::Grid& g, std::optional<ns4::Place> p) { return ns4::stepPatch(g, p, -1); }},
        };
        // the ink of an arrow's glyph (pixels near kInkLight, looked for a margin around its box) inside
        // the box, and the box clear of `others`
        const auto glyphInside = [](const juce::Image& shot, const std::string& name, juce::Rectangle<float> box,
                                    std::initializer_list<juce::Rectangle<float>> others) {
            juce::Rectangle<int> ink;
            const auto around = box.toNearestInt().expanded(3).getIntersection(shot.getBounds());
            for (int y = around.getY(); y < around.getBottom(); ++y)
                for (int x = around.getX(); x < around.getRight(); ++x)
                    if (shot.getPixelAt(x, y).getBrightness() > 0.6f)
                        ink = ink.isEmpty() ? juce::Rectangle<int>(x, y, 1, 1) : ink.getUnion({x, y, 1, 1});
            std::cout << "  " << name << ": hit " << box.toNearestInt().toString() << "  glyph " << ink.toString() << '\n';
            check(!ink.isEmpty() && box.toNearestInt().contains(ink), name + ": glyph drawn inside its hit box");
            for (const auto& other : others) check(!box.intersects(other), name + ": hit box clear of the other parts");
        };
        const auto listed = [&](const juce::Rectangle<float>& box) { return box == l.down || box == l.up; };
        for (const auto& [name, box, step] : arrows) {
            if (listed(box)) glyphInside(listImage, name, box, {l.rows[0], l.rows[1], l.rows[2], l.rows[3], l.list, l.sorts[2]});
            else glyphInside(image, name, box, {m.title, m.places[0].row, m.places[0].lamp});
        }
        check(!m.title.intersects(m.back) && !m.title.intersects(m.on), "the header's title is clear of its arrows");

        const auto place = [&] {
            const auto f = ns4::find(library, std::filesystem::path(processor.programFile().getFullPathName().toWideCharPointer()));
            return f ? std::optional(f->place) : std::nullopt;
        };
        const auto pressAndLoad = [&](juce::Rectangle<float> box) {
            const auto click = press(editor, box.getCentre());
            editor.mouseDown(click);
            editor.mouseUp(click);
            settle(processor);
        };
        for (const auto& [name, box, step] : arrows) {
            if (listed(box) == !editor.menuParts().title.isEmpty()) click(editor, m.list.getCentre());   // LIST, or EXIT
            const auto to = step(grid, place());
            pressAndLoad(box);
            const auto now = place();
            check(to && now && *now == *to, std::string(name) + ": the press lands where ticket 03's step goes");
        }

        // The layers' rows (tickets 07 and 11): the one chosen alone has ◄ ►, and a press loads the next
        // sound onto it alone. SYNTH B chosen again (a program brings its own) and every layer in SAMPLES,
        // so a load that went to the first layer, or to every layer, shows.
        chooseB();
        for (const char* layer : {"a", "b", "c"})
            state.getParameter(std::string("synth.") + layer + ".mode")->setValueNotifyingHost(0.0f);
        const auto s = editor.menuParts();
        for (int i = 0; i < nordvst::places::kCount; ++i) {
            auto p = s.places[std::size_t(i)];
            check(p.on.isEmpty() == (i != kSynthB) && p.back.isEmpty() == (i != kSynthB), std::string(nordvst::places::kPlaces[i].name) + (i == kSynthB ? " has ◄ ►" : " has none"));
            p.row = p.row.reduced(0.5f);   // they touch
            check(!p.row.intersects(p.lamp) && !p.row.intersects(p.on) && !p.row.intersects(p.back) && !p.back.reduced(0.5f).intersects(p.on), "its parts are clear of each other");
        }

        const auto indexOf = [](const juce::Array<juce::File>& files, const juce::String& stem) {
            for (int i = 0; i < files.size(); ++i)
                if (files[i].getFileNameWithoutExtension() == stem) return i;
            return -1;
        };
        const auto next = [&](const juce::Array<juce::File>& files, const juce::String& stem) {
            const int i = indexOf(files, stem);
            return files[i < 0 ? 0 : (i + 1) % files.size()].getFileNameWithoutExtension();
        };
        const auto pianos = NordVstProcessor::availablePianos();
        const auto samples = NordVstProcessor::availableSamples();
        if (pianos.size() < 2 || samples.size() < 2) {
            std::cout << "  rows skipped: fewer than two pianos or samples\n";
        } else {
            const auto program = processor.programFile();
            const auto a = processor.loadedName(0), c = processor.loadedName(2);
            const auto wantPiano = next(pianos, processor.pianoName(1));
            const auto onA = processor.pianoName(0);
            pressAndLoad(s.places[kPianoB].row);
            check(processor.pianoName(1) != wantPiano && !editor.menuParts().title.isEmpty(), "PIANO B's row: chosen, nothing loaded, no list yet");
            pressAndLoad(editor.menuParts().places[kPianoB].on);
            check(processor.pianoName(1) == wantPiano && processor.pianoName(0) == onA, "PIANO B ►: the next piano, " + wantPiano.toStdString() + ", and A's untouched");
            const auto wantSample = next(samples, processor.loadedName(1));
            pressAndLoad(s.places[kSynthB].row);
            pressAndLoad(editor.menuParts().places[kSynthB].on);
            check(processor.loadedName(1) == wantSample, "SYNTH ►: the next sample on the focused layer B, " + wantSample.toStdString());
            check(processor.loadedName(0) == a && processor.loadedName(2) == c, "SYNTH ►: layers A and C untouched");
            check(processor.pianoName() == wantPiano && processor.programFile() == program,
                  "SYNTH ►: the piano and the program untouched");

            // a second click on PIANO's row lists the pianos; a row loads its piano; EXIT, then the
            // title lists the programs
            pressAndLoad(s.places[kPianoB].row);
            pressAndLoad(s.places[kPianoB].row);
            const auto shown = pianos[nordvst::menu::itemAt(0, indexOf(pianos, processor.pianoName()), pianos.size())];
            pressAndLoad(l.rows[0]);
            check(processor.pianoName(1) == shown.getFileNameWithoutExtension() && processor.pianoName(0) == onA,
                  "PIANO's name, then the list's first row: that piano, " + shown.getFileNameWithoutExtension().toStdString());
            check(processor.programFile() == program, "and the program untouched");
            click(editor, l.list.getCentre());   // EXIT
            pressAndLoad(s.title);
            pressAndLoad(l.down);
            check(processor.programFile() != program, "EXIT, the title, then ▼: the list walks the programs");
            click(editor, l.list.getCentre());

            // the panel's LIST (patch-nav ticket 13), piano's under MODEL: its list on the MENU display, and away
            const auto list = [&](const char* id) {
                for (const auto& lamp : rack::kLamps)
                    if (std::string(lamp.id) == id) {
                        const float k = float(width) / rack::kRackWidth;
                        click(editor, {(lamp.label[0] + lamp.label[2]) / 2 * k, (lamp.label[1] + lamp.label[3]) / 2 * k});
                    }
            };
            const auto pianoBefore = processor.pianoName();
            const auto programBefore = processor.programFile();
            list("piano/LIST");
            check(!editor.menuParts().rows[0].isEmpty(), "piano/LIST opens a list");
            pressAndLoad(editor.menuParts().down);
            check(processor.pianoName() != pianoBefore && processor.programFile() == programBefore, "and it is the pianos'");
            // PIANO B (two-pianos ticket 04): its key focuses it, and the piano steps B's, A's kept; one on
            // its way to A is not B's current
            const auto key = [&](const char* on) {
                for (const auto& b : rack::kButtons)
                    if (b.param != nullptr && std::string(b.param) == on) {
                        const float k = float(width) / rack::kRackWidth;
                        click(editor, {(b.x0 + b.x1) / 2 * k, (b.y0 + b.y1) / 2 * k});
                    }
            };
            const auto pianoA = processor.pianoName(0);
            key("piano.b.on");
            const auto wantB = next(pianos, processor.pianoName(1));
            pressAndLoad(editor.menuParts().down);
            check(processor.pianoName(1) == wantB && processor.pianoName(0) == pianoA, "PIANO B's key, then ▼: B's next piano, " + wantB.toStdString());
            key("piano.a.on");
            click(editor, editor.menuParts().down.getCentre());   // A's next, on its way
            key("piano.b.on");
            const auto afterB = next(pianos, wantB);
            pressAndLoad(editor.menuParts().down);
            check(processor.pianoName(1) == afterB, "a piano on its way to A, then B's key and ▼: B's own next, " + afterB.toStdString());
            key("piano.a.on");
            list("menu/LIST");
            check(!editor.menuParts().rows[0].isEmpty(), "menu/LIST: the programs' in its place");
            list("menu/LIST");
            check(editor.menuParts().rows[0].isEmpty(), "menu/LIST again: the program view");

            // SAMPLE LIBRARY's dials (WAVEFORM SELECT on a SAMPLES layer): SAMPLE goes on inside the
            // category, CAT to the first sample of another one.
            for (int waited = 0; editor.readingHeads() && waited < 60000; waited += 10)
                juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
            state.getParameter("synth.focus")->setValueNotifyingHost(state.getParameter("synth.focus")->convertTo0to1(1.0f));
            state.getParameter("synth.b.mode")->setValueNotifyingHost(0.0f);
            state.getParameter("synth.waveform")->setValueNotifyingHost(1.0f);
            const auto turn = [&](int dial, juce::ModifierKeys keys = {}) {
                for (const auto& e : rack::kEncoders)
                    if (e.kind == rack::Encoder::dial && e.dial == dial) turnUp(editor, e, keys);
                settle(processor);
            };
            const auto category = [&] {
                const auto file = samples[indexOf(samples, processor.loadedName(1))];
                juce::FileInputStream in(file);
                std::vector<std::uint8_t> bytes(4096, 0);
                bytes.resize(std::size_t(juce::jmax(0, in.read(bytes.data(), int(bytes.size())))));
                return nordvst::category::sampleCode({bytes.data(), bytes.size()});
            };
            const auto sampleA = processor.loadedName(0);
            turn(1);
            const auto first = processor.loadedName(1);
            const auto code = category();
            turn(2);
            check(processor.loadedName(1) != first && category() == code, "SAMPLE: " + first.toStdString() + ", then in its category "
                                                                             + processor.loadedName(1).toStdString());
            turn(1);
            check(category() != code, "CAT: another category, " + processor.loadedName(1).toStdString());
            const auto byCategory = inkOf(editor, "synth");
            turn(0);
            check(!editor.rackInstalled() || inkOf(editor, "synth") != byCategory, "the left dial: the sample's version and size (ticket 19)");
            turn(0);
            check(inkOf(editor, "synth") == byCategory, "and its category back");
            check(processor.loadedName(0) == sampleA, "the dials leave layer A's sample alone");
            state.getParameter("synth.waveform")->setValueNotifyingHost(0.0f);

            // a raw sample on a layer in ANALOG, or off, is heard: the layer comes on, in SAMPLES. It goes to
            // the layer chosen when it was clicked, wherever SYNTH FOCUS goes while it loads.
            const auto set = [&](const char* id, float raw) { state.getParameter(id)->setValueNotifyingHost(state.getParameter(id)->convertTo0to1(raw)); };
            const auto get = [&](const char* id) { return state.getRawParameterValue(id)->load(); };
            set("synth.focus", 1.0f), set("synth.b.mode", 1.0f), set("synth.b.on", 0.0f);
            const auto wasA = processor.loadedName(0);
            const auto other = samples[(indexOf(samples, processor.loadedName(1)) + 1) % samples.size()];
            processor.openLater(other, {});
            set("synth.focus", 0.0f);
            settle(processor);
            check(processor.loadedName(1) == other.getFileNameWithoutExtension() && processor.loadedName(0) == wasA, "a sample lands on the layer it was asked for");
            check(get("synth.b.mode") < 0.5f && get("synth.b.on") > 0.5f, "which comes on, in SAMPLES");
            // Shift + a sample's row: KEEP EDITS (ticket 28), the sample alone; a click brings its settings
            {
                const auto shiftClick = [&](juce::Rectangle<float> box) {
                    const auto e = press(editor, box.getCentre(), juce::ModifierKeys::shiftModifier);
                    editor.mouseDown(e);
                    editor.mouseUp(e);
                    settle(processor);
                };
                const auto sound = [&] {
                    std::vector<float> all;
                    for (auto* param : processor.getParameters()) all.push_back(param->getValue());
                    all.push_back(processor.morphDepth(nordvst::panel::MorphSource::wheel, "synth.b.filter.freq"));
                    return all;
                };
                const auto edit = [&] {
                    set("synth.focus", 1.0f), set("synth.b.filter.freq", 0.25f), set("synth.b.attack", 0.5f), set("synth.b.filter.on", 1.0f);
                    processor.setMorphDepth(nordvst::panel::MorphSource::wheel, "synth.b.filter.freq", 0.5f);
                };
                edit();
                for (int i = 0; i < 2 && editor.menuParts().rows[0].isEmpty(); ++i) click(editor, editor.menuParts().places[kSynthB].row.getCentre());   // chosen, then listed
                check(!editor.menuParts().rows[0].isEmpty(), "SYNTH B's row: the samples' list");
                for (int i = 0; i < 6; ++i) pressAndLoad(editor.menuParts().down);   // off the list's ends
                edit();
                const auto before = sound();
                const auto was = processor.loadedName(1);
                const auto shown = inkOf(editor, "synth");
                shiftClick(editor.menuParts().rows[0]);
                check(processor.loadedName(1) != was && sound() == before, "Shift + a row: " + processor.loadedName(1).toStdString() + ", and every setting stays");
                const auto said = inkOf(editor, "synth");
                juce::MessageManager::getInstance()->runDispatchLoopUntil(2500);
                editor.onFrame();
                check(!editor.rackInstalled() || (said != shown && inkOf(editor, "synth") != said), "the SYNTH display says KEEP EDITS, for a moment");
                shiftClick(editor.menuParts().rows[0]);
                const auto again = inkOf(editor, "synth");
                click(editor, editor.menuParts().sorts[0].getCentre());
                check(!editor.rackInstalled() || inkOf(editor, "synth") != again, "or until the next press");
                {   // loading while SYNTH FOCUS goes to A: A's sample did not come, and nothing says it did
                    const auto e = press(editor, editor.menuParts().rows[0].getCentre(), juce::ModifierKeys::shiftModifier);
                    const auto b = processor.loadedName(1);
                    editor.mouseDown(e);
                    editor.mouseUp(e);
                    set("synth.focus", 0.0f);
                    const auto onA = inkOf(editor, "synth");
                    settle(processor);
                    check(processor.loadedName(1) != b && inkOf(editor, "synth") == onA, "landed on B with A in focus: A's display as it was");
                    set("synth.focus", 1.0f);
                }
                pressAndLoad(editor.menuParts().rows[0]);
                check(get("synth.b.filter.freq") == 1.0f && get("synth.b.attack") == 0.0f, "a row clicked: the sample's own settings");
                // the categories: Shift changes nothing there, the category's first sample comes as from a click
                click(editor, editor.menuParts().sorts[2].getCentre());
                click(editor, editor.menuParts().sorts[2].getCentre());
                edit();
                const auto from = processor.loadedName(1);
                shiftClick(editor.menuParts().rows[0]);
                check(processor.loadedName(1) != from && get("synth.b.filter.freq") == 1.0f, "Shift + a category: as a click, " + processor.loadedName(1).toStdString());
                click(editor, editor.menuParts().sorts[0].getCentre());
                click(editor, editor.menuParts().list.getCentre());   // EXIT
                // the SAMPLE dial: likewise
                set("synth.waveform", 1.0f);
                edit();
                turn(2);
                check(get("synth.b.filter.freq") == 1.0f, "the SAMPLE dial: the sample's own settings");
                edit();
                const auto atDial = sound();
                const auto turned = processor.loadedName(1);
                turn(2, juce::ModifierKeys::shiftModifier);
                check(processor.loadedName(1) != turned && sound() == atDial, "Shift + the SAMPLE dial: " + processor.loadedName(1).toStdString() + ", and every setting stays");
                const auto saidAt = inkOf(editor, "synth");
                click(editor, editor.menuParts().title.getCentre());
                click(editor, editor.menuParts().list.getCentre());
                check(!editor.rackInstalled() || inkOf(editor, "synth") != saidAt, "which the SYNTH display says too");
                // the category's dial brings a sample as a click on its row
                turn(1, juce::ModifierKeys::shiftModifier);
                check(get("synth.b.filter.freq") == 1.0f, "Shift + CAT: the sample's own settings");
                set("synth.waveform", 0.0f);
            }
            set("piano.a.on", 0.0f), set("piano.b.on", 0.0f), set("piano.focus", 1.0f);
            const auto held = processor.pianoName(0);
            const auto onB = next(pianos, processor.pianoName(1));
            processor.openLater(pianos[indexOf(pianos, onB)], {});
            set("piano.focus", 0.0f);
            settle(processor);
            check(processor.pianoName(1) == onB && processor.pianoName(0) == held, "a piano lands on the layer it was asked for");
            check(get("piano.b.on") > 0.5f && get("piano.a.on") < 0.5f, "which comes on, alone");
            // the same beside a layer that plays, which stays on with its piano
            set("piano.b.on", 0.0f), set("piano.a.on", 1.0f), set("piano.focus", 1.0f);
            processor.openLater(pianos[indexOf(pianos, next(pianos, onB))], {});
            settle(processor);
            check(processor.pianoName(1) != onB && get("piano.b.on") > 0.5f, "a piano beside one that plays: its layer comes on");
            check(processor.pianoName(0) == held && get("piano.a.on") > 0.5f, "the other stays on, with its piano");
        }
    }

    // The PRESET LIBRARY's keys (ticket 07, manual p. 41): SYNTH lists its presets, A B C in the title
    // say which layer they go to; a row loads there; the key again puts the list away.
    if (const auto& presets = library[0].of(nordvst::ns4::PatchKind::synthPreset); !presets.empty()) {
        processor.loadProgram(first);
        NordVstEditor editor(processor);
        size(editor);
        const auto key = [&](std::string_view id) {
            const float k = float(kWidth) / rack::kRackWidth;
            for (const auto& b : rack::kButtons)
                if (b.id == id) click(editor, {(b.x0 + b.x1) / 2 * k, (b.y0 + b.y1) / 2 * k});
        };
        const auto load = [&](juce::Rectangle<float> box) {
            click(editor, box.getCentre());
            settle(processor);
        };
        const auto held = [&] { return std::array{processor.synthPreset(0), processor.synthPreset(1), processor.synthPreset(2)}; };
        check(held() == std::array<juce::File, 3>{}, "a program leaves no preset");
        // a project saved when these keys were toggles, with both on: no list is open
        for (const char* id : {"preset.piano", "preset.synth"}) processor.state().getParameter(id)->setValueNotifyingHost(1.0f);
        juce::MemoryBlock saved;
        processor.getStateInformation(saved);
        processor.setStateInformation(saved.getData(), int(saved.getSize()));
        check(processor.state().getRawParameterValue("preset.synth")->load() > 0.5f && NordVstEditor(processor).menuParts().rows[0].isEmpty(),
              "an old project with the keys on opens with no list");
        key("menu/SYNTH");
        const auto list = editor.menuParts();
        check(!list.rows[0].isEmpty() && !list.layers[2].isEmpty(), "SYNTH's key: a list, with A B C");
        for (const int layer : {1, 2, 0}) {
            const std::string name(1, char('A' + layer));
            click(editor, list.layers[std::size_t(layer)].getCentre());
            check(int(processor.state().getRawParameterValue("synth.focus")->load() + 0.5f) == layer && !processor.opening(), name + " pressed: chosen, nothing loaded");
            auto want = held();
            load(list.rows[2]);
            want[std::size_t(layer)] = juce::File(presets[0][2].wstring().c_str());
            check(held() == want, "the third preset, on " + name + " alone");
            load(list.down);
            want[std::size_t(layer)] = juce::File(presets[0][3].wstring().c_str());
            check(held() == want, "▼: the next one, on " + name);
        }
        // a preset the plugin refuses (a wave it lacks) is stepped past
        for (std::size_t b = 0; b < presets.size(); ++b)
            for (std::size_t i = 0; i + 1 < presets[b].size(); ++i) {
                const juce::File refused(presets[b][i].wstring().c_str());
                if (refused.getFileNameWithoutExtension() != "Sub Sine Pad") continue;
                processor.importStagePreset(juce::File(presets[b][i - 1].wstring().c_str()), 0);
                load(list.down);
                check(processor.synthPreset(0) != refused, "Sub Sine Pad is refused");
                click(editor, list.down.getCentre());   // its message away
                load(list.down);
                check(processor.synthPreset(0) == juce::File(presets[b][i + 1].wstring().c_str()), "and ▼ goes on past it");
            }
        const auto program = processor.programFile();
        if (const auto k = bankArrow(1)) load(juce::Rectangle<float>(1.0f, 1.0f).withCentre(*k));
        check(presets.size() < 2 || (processor.synthPreset(0).getParentDirectory() != juce::File() && processor.programFile() == program
                                     && processor.synthPreset(0) != juce::File(presets[0][3].wstring().c_str())),
              "BANK over the presets: the next bank's first, " + processor.synthPreset(0).getFileName().toStdString());
        key("menu/SYNTH");
        check(editor.menuParts().rows[0].isEmpty(), "the key again: the program view");
        const auto was = processor.synthPreset(0);
        load(editor.menuParts().places[std::size_t(nordvst::places::index(false, 0))].on);
        check(processor.synthPreset(0) != was && processor.synthPreset(0).hasFileExtension("ns4y"), "A's ► steps the presets it was loaded from");
        key("menu/PIANO");
        const auto onPiano = editor.menuParts();
        check(!onPiano.rows[0].isEmpty() && !onPiano.layers[1].isEmpty() && onPiano.layers[2].isEmpty(), "PIANO's key: a list, with A B");
        for (const int layer : {1, 0}) {
            const auto other = processor.pianoPreset(1 - layer);
            const auto on = [&](int l) { return processor.state().getParameter(l == 1 ? "piano.b.on" : "piano.a.on"); };
            on(layer)->setValueNotifyingHost(0.0f), on(1 - layer)->setValueNotifyingHost(1.0f);
            click(editor, onPiano.layers[std::size_t(layer)].getCentre());
            load(onPiano.rows[layer == 1 ? 1 : 2]);
            check(on(layer)->getValue() > 0.5f && on(1 - layer)->getValue() > 0.5f, "a piano preset: its layer comes on, the other stays on");
            check(processor.pianoPreset(layer).hasFileExtension("ns4n") && processor.pianoPreset(1 - layer) == other,
                  std::string("a piano preset on ") + char('A' + layer) + " alone, " + processor.pianoPreset(layer).getFileName().toStdString());
        }
        processor.loadProgram(first);
        check(held() == std::array<juce::File, 3>{} && processor.pianoPreset(0) == juce::File() && processor.pianoPreset(1) == juce::File(), "a program again: none");
    }

    // LIST's sorts (ticket 14): Abc and Cat walk the loaded program's source in their order, a second
    // press shows their groups, a group's row goes to its first program, PAGE to the next category.
    {
        // another source, whose programs would come next by name: its lists are its own
        const auto other = patches.getChildFile("Zz other");
        other.createDirectory();
        const auto bis = other.getChildFile(first.getFileNameWithoutExtension() + " bis.ns4p"),
                   ter = other.getChildFile(first.getFileNameWithoutExtension() + " ter.ns4p");
        check(first.copyFileTo(bis) && first.copyFileTo(ter), "two programs in another source");
        processor.loadProgram(first);
        NordVstEditor editor(processor);
        size(editor);
        for (int waited = 0; editor.readingHeads() && waited < 60000; waited += 10)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        const auto press = [&](juce::Point<float> at) {
            click(editor, at);
            settle(processor);
        };
        // the source's programs under Cat, as the test sorts them: category, then name, whatever the case
        struct Program {
            std::string category;
            juce::String name;
            juce::File file;
        };
        std::vector<Program> programs;
        for (const auto& b : library[0].of(nordvst::ns4::PatchKind::program))
            for (const auto& slot : b)
                if (!slot.empty()) {
                    const juce::File file(slot.wstring().c_str());
                    juce::MemoryBlock bytes;
                    file.loadFileAsData(bytes);
                    const std::span data(static_cast<const std::uint8_t*>(bytes.getData()), bytes.getSize());
                    programs.push_back({std::string(nordvst::category::patchCategory(data)), file.getFileNameWithoutExtension().toUpperCase(), file});
                }
        const auto sortBy = [&](bool category) {
            std::sort(programs.begin(), programs.end(), [&](const Program& a, const Program& b) {
                if (category && a.category != b.category) return a.category < b.category;
                return a.name.compare(b.name) < 0;
            });
        };
        const auto at = [&] {
            for (std::size_t i = 0; i < programs.size(); ++i)
                if (programs[i].file == processor.programFile()) return i;
            return programs.size();
        };
        const auto name = [&] { return processor.programFile().getFileName().toStdString(); };
        press(editor.menuParts().list.getCentre());
        const auto parts = editor.menuParts();
        sortBy(false);
        press(parts.sorts[1].getCentre());   // Abc
        check(processor.programFile() == first, "Abc loads nothing");
        auto was = at();
        press(parts.down.getCentre());
        check(at() == (was + 1) % programs.size(), "Abc, then ▼: the next name, " + name());
        sortBy(true);
        press(parts.sorts[2].getCentre());   // Cat
        was = at();
        press(parts.up.getCentre());
        check(at() == (was + programs.size() - 1) % programs.size(), "Cat, then ▲: the one before in its category's order, " + name());
        const auto firstOfNext = [&] {
            const auto category = programs[at()].category;
            for (std::size_t i = at(); i < programs.size(); ++i)
                if (programs[i].category != category) return i;
            return std::size_t(0);
        };
        auto to = firstOfNext();
        const auto before = at();
        if (const auto page = keyCentre(rack::Button::pageOn)) press(*page);
        check(at() == to, "PAGE ►: the next category's first program, " + name());
        if (const auto page = keyCentre(rack::Button::pageBack)) press(*page);
        check(programs[at()].category == programs[before].category, "PAGE ◄: back in the category before, " + name());
        if (const auto page = keyCentre(rack::Button::pageOn)) press(*page);
        press(parts.sorts[2].getCentre());   // Cat again: the categories, the current one in the second row or above
        to = firstOfNext();
        press(parts.down.getCentre());
        check(at() == to, "over the categories ▼ goes to the next one's first program, " + name());
        to = firstOfNext();
        const auto groupsShot = editor.createComponentSnapshot(editor.getLocalBounds(), true, 1.0f);
        press(parts.rows[2].getCentre());
        check(at() == to, "a category's row: its first program, " + name());
        const auto differs = [&](const juce::Image& a, const juce::Image& b) {
            const auto title = parts.rows[0].withY(parts.rows[0].getY() - parts.rows[0].getHeight()).toNearestInt();
            for (int x = title.getX(); x < title.getRight(); ++x)
                for (int y = title.getY(); y < title.getBottom(); ++y)
                    if (a.getPixelAt(x, y) != b.getPixelAt(x, y)) return true;
            return false;
        };
        check(differs(groupsShot, editor.createComponentSnapshot(editor.getLocalBounds(), true, 1.0f)), "and the list is back over the categories");
        press(parts.sorts[2].getCentre());
        press(parts.list.getCentre());
        check(!editor.menuParts().rows[0].isEmpty(), "EXIT over the categories: the list");
        press(parts.list.getCentre());
        check(editor.menuParts().rows[0].isEmpty(), "EXIT again: the program view");

        // STORE lists the programs again, "Mes programmes" before the source of the one on its way:
        // the next step still goes on from that one
        processor.loadProgram(bis);
        press(parts.list.getCentre());
        press(parts.sorts[1].getCentre());
        click(editor, parts.down.getCentre());
        check(processor.opening(), "▼: the other source's second program on its way");
        if (const auto store = keyCentre(rack::Button::store)) click(editor, *store);
        press(parts.down.getCentre());
        check(processor.programFile() == bis, "STORE meanwhile, then ▼: round to the source's first, " + name());
        patches.getChildFile("Mes programmes").deleteRecursively();
        other.deleteRecursively();
    }

    // STORE (ticket 08): from the factory, a new file in "Mes programmes" at the first free slot of
    // the program's bank; from that file, the file again at its place; a full bank spills to the next.
    {
        namespace ns4 = nordvst::ns4;
        const auto store = keyCentre(rack::Button::store);
        check(store.has_value(), "the rack has a STORE key");
        const auto mine = patches.getChildFile("Mes programmes");
        const auto stored = [&] { return mine.findChildFiles(juce::File::findFiles, false, "*.nordprog"); };
        processor.loadProgram(first);   // the factory's first program, bank A
        const auto from = placeOf(patches, first);
        const int bank = from ? from->bank : -1;
        if (store) {
            NordVstEditor editor(processor);
            size(editor);
            mine.deleteRecursively();
            click(editor, *store);
            const auto files = stored();
            check(files.size() == 1 && placeOf(patches, files[0]) == ns4::Place{bank, 0},
                  "STORE from the factory: one new program, at the first slot of the program's bank");
            if (files.size() == 1) {
                juce::MemoryBlock head;
                first.loadFileAsData(head);
                const auto category = nordvst::category::patchCategory({static_cast<const std::uint8_t*>(head.getData()), head.getSize()});
                const auto code = NordVstProcessor::categoryOf(files[0]);
                check(!category.empty() && code && nordvst::category::programCategory(*code) == category, "in the program's category");
                check(files[0].getFileNameWithoutExtension() == first.getFileNameWithoutExtension(), "under its name");
                check(processor.programFile() == files[0], "and it is the one loaded");
                auto* attack = processor.state().getParameter("synth.a.attack");
                attack->setValueNotifyingHost(attack->getValue() > 0.5f ? 0.0f : 1.0f);
                check(processor.edited(), "calibration: a knob turned");
                click(editor, *store);
                check(stored().size() == 1 && placeOf(patches, files[0]) == ns4::Place{bank, 0},
                      "STORE on a stored program: the same file again, at its place");
                check(!processor.edited(), "and its E goes out");
                // a folder has its name: it cannot be written again
                const auto before = inkOf(editor, "menu");
                files[0].deleteFile();
                files[0].createDirectory();
                click(editor, *store);
                check(processor.programFile() == files[0] && (!editor.rackInstalled() || inkOf(editor, "menu") != before),
                      "STORE on a stored program that cannot be written says so");
            }
            // a file has the folder's name: no new one can be
            mine.deleteRecursively();
            mine.create();
            processor.loadProgram(first);
            NordVstEditor blocked(processor);
            size(blocked);
            const auto before = inkOf(blocked, "menu");
            click(blocked, *store);
            check(mine.existsAsFile() && processor.programFile() == first && (!blocked.rackInstalled() || inkOf(blocked, "menu") != before),
                  "STORE from the factory that cannot write says so, and the factory's stays the one loaded");
            mine.deleteFile();
        }
        if (store) {   // a name STORE AS's page would shorten, and letters its fonts lack
            mine.deleteRecursively();
            const auto named = patches.getChildFile(juce::String::fromUTF8("\xc3\x89t\xc3\xa9 au bord de la mer.ns4p"));
            first.copyFileTo(named);
            processor.loadProgram(named);
            NordVstEditor editor(processor);
            size(editor);
            click(editor, *store);
            check(stored().size() == 1 && stored()[0].getFileNameWithoutExtension() == named.getFileNameWithoutExtension(),
                  "STORE keeps a long name whole, as it is spelt");
            named.deleteFile();
            // the MENU display, the program's view and the list: an underscore shows as a space
            const auto drawn = [&](const char* name) {
                mine.deleteRecursively();
                const auto file = mine.getChildFile(juce::String(name) + ".nordprog");
                processor.saveProgram(file, ns4::Place{0, 0});
                processor.loadProgram(file);
                NordVstEditor shows(processor);
                size(shows);
                const auto view = inkOf(shows, "menu");
                click(shows, shows.menuParts().list.getCentre());
                return std::array{view, inkOf(shows, "menu")};
            };
            const auto underscore = drawn("Pad_One"), space = drawn("Pad One"), other = drawn("Pad-One");
            check(!editor.rackInstalled() || (space[0] != other[0] && space[1] != other[1]), "calibration: the names are drawn");
            check(underscore == space, "an underscore in a name shows as a space, loaded and listed");
            processor.loadProgram(first);
        }
        if (store && bank >= 0) {
            mine.deleteRecursively();
            for (int i = 0; i < ns4::kSlotsPerBank; ++i)
                processor.saveProgram(mine.getChildFile("full " + juce::String(i) + ".nordprog"), ns4::Place{bank, i});
            processor.loadProgram(first);
            NordVstEditor editor(processor);   // lists the full bank
            size(editor);
            click(editor, *store);
            juce::File added;
            for (const auto& f : stored())
                if (!f.getFileName().startsWith("full ")) added = f;
            check(added.existsAsFile() && placeOf(patches, added) == ns4::Place{(bank + 1) % ns4::kProgramBanks, 0},
                  "STORE with the bank full: the next bank's first slot");
        }
    }

    // STORE AS (ticket 24): its lamp asks for a name, STORE for the place, STORE again stores.
    {
        namespace ns4 = nordvst::ns4;
        const auto store = *keyCentre(rack::Button::store);
        const auto mine = patches.getChildFile("Mes programmes");
        mine.deleteRecursively();
        processor.loadProgram(first);
        const int bank = placeOf(patches, first)->bank;
        const auto kept = mine.getChildFile("Kept.nordprog");
        processor.saveProgram(kept, ns4::Place{bank, 0});
        NordVstEditor editor(processor);
        // the replaced program goes in a folder of the test's, not in the user's Recycle Bin
        const TempFolder asideTemp("nordvst_editor_steps_aside");
        const juce::File aside(asideTemp.path.wstring().c_str());
        aside.createDirectory();
        int putAside = 0;
        bool writtenFirst = false;
        editor.putAside = [&](const juce::File& replaced) {
            ++putAside;
            writtenFirst = mine.getChildFile("New.nordprog").existsAsFile();
            replaced.moveFileTo(aside.getChildFile(replaced.getFileName()));
        };
        size(editor);
        for (int waited = 0; editor.readingHeads() && waited < 60000; waited += 10)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        const auto stored = [&] { return mine.findChildFiles(juce::File::findFiles, false, "*.nordprog").size(); };
        const auto naming = [&] { return !editor.menuParts().letters[0].isEmpty(); };
        const auto placing = [&] { return !editor.menuParts().store.isEmpty(); };
        const auto type = [&](const char* text) {
            for (const char* c = text; *c != 0; ++c) editor.keyPressed(juce::KeyPress(*c, juce::ModifierKeys(), juce::juce_wchar(*c)));
        };
        const auto key = [&](int code) { editor.keyPressed(juce::KeyPress(code)); };
        const auto encoder = [&] {
            for (const auto& e : rack::kEncoders)
                if (e.kind == rack::Encoder::programStep) turnUp(editor, e);
        };

        // EXIT on either page stores nothing
        click(editor, lampCentre("menu/STORE AS..."));
        check(naming(), "STORE AS opens STORE PROGRAM AS");
        check(editor.getWantsKeyboardFocus(), "which takes the computer's keyboard");
        click(editor, editor.menuParts().list.getCentre());
        check(!naming() && stored() == 1, "EXIT puts it away");
        check(!editor.getWantsKeyboardFocus(), "and gives the keyboard back to the host");
        click(editor, lampCentre("menu/STORE AS..."));
        click(editor, store);
        check(placing() && stored() == 1, "STORE: the place, nothing stored yet");
        key(juce::KeyPress::escapeKey);
        check(!placing() && !naming() && stored() == 1, "Escape there too");

        // TAP/SET and TRANSP do nothing while a STORE is under way, and SPLIT's press, held or not, is its ON's:
        // the name typed stays, on either page (as the Stage 4, run)
        {
            const auto on = [&](const char* id) { return processor.state().getRawParameterValue(id)->load() > 0.5f; };
            const auto keyOf = [&](std::string_view param) {
                const auto& b = *std::find_if(std::begin(rack::kButtons), std::end(rack::kButtons), [&](const auto& k) { return k.param != nullptr && param == k.param; });
                return juce::Point<float>((b.x0 + b.x1) / 2, (b.y0 + b.y1) / 2) * (float(editor.getWidth()) / rack::kRackWidth);
            };
            const auto hold = [&](juce::Point<float> at) {
                const auto held = press(editor, at);
                editor.mouseDown(held);
                juce::Thread::sleep(rack::kHoldMs + 50);
                editor.onFrame();
                editor.mouseUp(held);
            };
            const auto tempo = processor.state().getRawParameterValue("clock.tempo")->load();
            click(editor, lampCentre("menu/STORE AS..."));
            type("Zz");
            const auto typed = inkOf(editor, "menu");
            const bool split = on("split.on"), transp = on("transp.on");
            click(editor, *keyCentre(rack::Button::clock));
            check(naming() && processor.state().getRawParameterValue("clock.tempo")->load() == tempo, "TAP/SET during STORE AS: nothing");
            click(editor, keyOf("transp.on"));
            check(naming() && on("transp.on") == transp, "TRANSP: nothing");
            hold(keyOf("transp.on"));
            check(naming() && on("transp.on") == transp, "TRANSP held: nothing");
            hold(lampCentre("synth/PSTICK/RNG▼"));
            check(naming(), "PSTICK/RNG held: the name stays");
            click(editor, lampCentre("synth/PSTICK/RNG▼"));
            click(editor, keyOf("split.on"));
            check(naming() && on("split.on") != split, "SPLIT: its ON, no page");
            hold(keyOf("split.on"));
            check(naming() && on("split.on") == split, "SPLIT held: its ON again, no page");
            check(inkOf(editor, "menu") == typed, "the name typed is still there");
            click(editor, store);
            hold(keyOf("split.on")), click(editor, keyOf("transp.on")), click(editor, *keyCentre(rack::Button::clock));
            check(placing(), "nor on the place's page");
            click(editor, keyOf("split.on"));
            key(juce::KeyPress::escapeKey);
        }

        // a name typed, characters of a path refused, a category, and the first free place
        const auto clear = [&] {
            key(juce::KeyPress::endKey);
            for (int i = 0; i < 20; ++i) key(juce::KeyPress::backspaceKey);
        };
        click(editor, lampCentre("menu/STORE AS..."));
        clear();
        click(editor, store);
        check(naming(), "no name: STORE goes no further");
        type("..\\x/y:Pad");
        key(juce::KeyPress::homeKey);
        key(juce::KeyPress::deleteKey);
        key(juce::KeyPress::deleteKey);
        click(editor, editor.menuParts().letters[0].getCentre());   // A over the x
        click(editor, editor.menuParts().letterCase.getCentre());
        click(editor, editor.menuParts().letters[1].getCentre());   // b over the y
        encoder();                                                  // past the P
        type("o");
        click(editor, editor.menuParts().category.getCentre());
        check(!naming() && !editor.menuParts().rows[0].isEmpty(), "Cat lists the categories");
        click(editor, editor.menuParts().rows[0].getCentre());
        check(naming(), "one picked: the name again");
        click(editor, store);
        check(placing() && stored() == 1, "STORE: the place");
        click(editor, store);
        const auto made = mine.getChildFile("AbPod.nordprog");
        check(made.existsAsFile() && stored() == 2, "STORE again: the program, under the name typed");
        check(placeOf(patches, made) == ns4::Place{bank, 1}, "at the first free place");
        check(NordVstProcessor::categoryOf(made).has_value(), "in the category picked");
        check(processor.programFile() == made, "which is now the one loaded");
        check(!editor.menuParts().title.isEmpty(), "back to the program");
        const auto category = NordVstProcessor::categoryOf(made);
        click(editor, store);
        check(stored() == 2 && NordVstProcessor::categoryOf(made) == category, "STORE alone stores it again, in its category");

        // Return on the category list goes back to the name; a program on its way, once open, puts the page away
        click(editor, lampCentre("menu/STORE AS..."));
        click(editor, editor.menuParts().category.getCentre());
        key(juce::KeyPress::downKey);
        key(juce::KeyPress::returnKey);
        check(naming(), "Return on a category: the name again");
        click(editor, editor.menuParts().list.getCentre());
        click(editor, editor.menuParts().on.getCentre());
        check(processor.opening(), "calibration: a program on its way");
        click(editor, lampCentre("menu/STORE AS..."));
        check(naming(), "STORE AS meanwhile");
        settle(processor);
        check(!naming(), "it opened: no name of the one before left to store it under");
        processor.loadProgram(made);

        // the same name at another place: a second file; ▲ ▼, ◄ ►, PAGE, BANK and the dial choose it
        click(editor, lampCentre("menu/STORE AS..."));
        click(editor, store);
        const auto m = editor.menuParts();
        click(editor, m.down.getCentre());
        click(editor, m.down.getCentre());
        click(editor, m.up.getCentre());
        encoder();   // two further than the first free, the third
        for (int i = 0; i < 2; ++i) click(editor, *keyCentre(rack::Button::pageOn)), click(editor, *bankArrow(1));
        click(editor, *keyCentre(rack::Button::pageBack));
        click(editor, *bankArrow(-1));
        click(editor, m.on.getCentre());
        click(editor, m.back.getCentre());
        check(!processor.opening() && processor.programFile() == made, "none of them loads a program");
        key(juce::KeyPress::returnKey);
        const auto second = mine.getChildFile("AbPod 2.nordprog");
        check(made.existsAsFile() && second.existsAsFile() && placeOf(patches, second) == ns4::Place{(bank + 1) % ns4::kProgramBanks, 2 + 2 + 8},
              "the same name elsewhere makes a second program");
        check(NordVstProcessor::categoryOf(second) == NordVstProcessor::categoryOf(made) && stored() == 3, "with the first one's category");

        // an occupied place, and a file that cannot be written (a folder has its name): the program there stays
        const auto blocked = mine.getChildFile("Blocked.nordprog");
        blocked.createDirectory();
        click(editor, lampCentre("menu/STORE AS..."));
        clear();
        type("Blocked");
        click(editor, store);
        for (int i = 0; i < ns4::kSlotsPerBank; ++i) key(juce::KeyPress::upKey);   // from the next bank's first place
        click(editor, editor.menuParts().store.getCentre());
        check(placing() && kept.existsAsFile() && stored() == 3 && processor.programFile() == second, "a write that fails: nothing lost, the page still there");
        check(putAside == 0, "and nothing put aside, then or before");
        blocked.deleteRecursively();
        const auto refused = inkOf(editor, "menu");
        click(editor, editor.menuParts().store.getCentre());
        check(placing() && stored() == 3, "a click puts its message away, and stores nothing");
        check(!editor.rackInstalled() || inkOf(editor, "menu") != refused, "calibration: there was a message");
        key(juce::KeyPress::escapeKey);

        // the program there is replaced
        click(editor, lampCentre("menu/STORE AS..."));
        clear();
        type("New");
        click(editor, store);
        for (int i = 0; i < ns4::kSlotsPerBank; ++i) key(juce::KeyPress::upKey);   // from the next bank's first place
        click(editor, editor.menuParts().store.getCentre());
        check(mine.getChildFile("New.nordprog").existsAsFile() && !kept.existsAsFile() && stored() == 3, "stored over Kept, which is gone");
        check(putAside == 1 && aside.getChildFile("Kept.nordprog").existsAsFile(), "put aside where the editor was told");
        check(writtenFirst, "once the new one was written");
        check(placeOf(patches, mine.getChildFile("New.nordprog")) == ns4::Place{bank, 0}, "at its place");

        click(editor, lampCentre("menu/STORE AS..."));
        click(editor, lampCentre("menu/STORE AS..."));
        check(!naming(), "STORE AS again puts it away");
        mine.deleteRecursively();
        processor.loadProgram(first);
    }

    // INFO (ticket 19): the piano's page opens, says its file, and goes away by EXIT, its lamp or a list
    {
        NordVstEditor editor(processor);
        size(editor);
        for (int waited = 0; editor.readingHeads() && waited < 60000; waited += 10)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        const auto paged = [&] { return editor.menuParts().title.isEmpty() && editor.menuParts().rows[0].isEmpty(); };
        const auto program = inkOf(editor, "menu");
        click(editor, lampCentre("piano/INFO"));
        check(paged(), "PIANO's INFO opens its page");
        check(!editor.rackInstalled() || inkOf(editor, "menu") != program, "and the display shows it");
        click(editor, editor.menuParts().list.getCentre());
        check(!paged(), "EXIT puts it away");
        click(editor, lampCentre("piano/INFO"));
        click(editor, lampCentre("piano/INFO"));
        check(!paged(), "INFO again too");
        click(editor, lampCentre("piano/INFO"));
        click(editor, lampCentre("piano/LIST"));
        check(!editor.menuParts().rows[0].isEmpty(), "LIST over it opens the list");
    }

    // PATTERN's lamp off and on again keeps the pattern chosen, as the firmware's does (Shift + ARP MODE
    // moves kArpPtnEnable alone, kArpPtnPreset stays: pressed on OS v1.66), in the saved state too
    {
        NordVstEditor editor(processor);
        size(editor);
        const auto pattern = [](NordVstProcessor& p) {
            return int(p.state().getRawParameterValue("synth.b.arp.pattern")->load());
        };
        const auto choose = [&](const char* id, float value) {
            auto* param = processor.state().getParameter(id);
            param->setValueNotifyingHost(param->convertTo0to1(value));
        };
        choose("synth.focus", 1.0f);
        click(editor, lampCentre("synth/VOICE"));
        check(pattern(processor) == 1, "PATTERN on: the first pattern, none chosen before");
        choose("synth.b.arp.pattern", 7.0f);
        click(editor, lampCentre("synth/VOICE"));
        check(pattern(processor) == 0, "PATTERN again: off");
        juce::MemoryBlock saved;
        processor.getStateInformation(saved);
        click(editor, lampCentre("synth/VOICE"));
        check(pattern(processor) == 7, "and on: the pattern chosen, " + std::to_string(pattern(processor)));
        processor.setStateInformation(saved.getData(), int(saved.getSize()));
        check(pattern(processor) == 0 && processor.keptPattern(1) == 7 && processor.keptPattern(0) == 1,
              "a saved state keeps it, for its layer alone");
        choose("synth.focus", 0.0f);
    }

    // KEYBOARD SPLIT (ticket 22): SET KEY opens its page, whose parts move the program's split
    {
        NordVstEditor editor(processor);
        size(editor);
        processor.setSplit({});
        click(editor, lampCentre("menu/SET KEY"));
        const auto m = editor.menuParts();
        check(!m.points[0].isEmpty(), "SET KEY opens KEYBOARD SPLIT");
        click(editor, m.up.getCentre());
        check(processor.split().position[1] == 5 && processor.split().point == std::array{false, true, false}, "up moves Mid, the point at first");
        click(editor, m.points[2].getCentre());
        check(!processor.split().point[2], "High pressed: chosen, still off");
        click(editor, m.points[2].getCentre());
        check(processor.split().point[2], "and again: on");
        click(editor, m.fades[2].getCentre());
        click(editor, m.up.getCentre());
        check(processor.split().width == std::array{0, 0, 1}, "its crossfade a step up");
        click(editor, m.notes[1].getCentre());
        click(editor, m.down.getCentre());
        check(processor.split().position[1] == 4, "Mid's note chosen by its cell, a step down");
        // the PROGRAM dial: a step of the cell, no other program
        const auto program = processor.programFile();
        for (const auto& e : rack::kEncoders)
            if (e.kind == rack::Encoder::programStep) turnUp(editor, e);
        check(processor.split().position[1] == 5 && !processor.opening() && processor.programFile() == program, "the PROGRAM dial: a step up");
        click(editor, editor.menuParts().list.getCentre());
        check(editor.menuParts().points[0].isEmpty() && !editor.menuParts().title.isEmpty(), "EXIT back to the program");
        // on the MASTER CLOCK page the dial is the tempo's (manual p. 40)
        const auto tempo = [&] { return processor.state().getRawParameterValue("clock.tempo")->load(); };
        const float before = tempo();
        click(editor, *keyCentre(rack::Button::clock));
        for (const auto& e : rack::kEncoders)
            if (e.kind == rack::Encoder::programStep) turnUp(editor, e);
        check(tempo() == before + 1.0f && !processor.opening() && processor.programFile() == program, "the PROGRAM dial: the tempo a bpm up");
        click(editor, editor.menuParts().list.getCentre());
        // DELAY's TAP/SET (manual p. 50): the TEMPO of the effects shown, from the fourth tap on, at the taps' time;
        // the Master Clock stays, and Shift flips ANALOG
        {
            const auto of = [&](const char* id) { return processor.state().getRawParameterValue(id)->load(); };
            const auto turn = [&](const char* id, float to) { processor.state().getParameter(id)->setValueNotifyingHost(to); };
            const float section = of("fx.focus"), layer = of("synth.fx.focus"), clock = tempo();
            turn("fx.focus", 1.0f), turn("synth.fx.focus", 0.5f);   // SYNTH B's
            for (const char* id : {"synth.a.delay.tempo", "synth.b.delay.tempo"}) turn(id, 0.25f);
            const auto key = *keyCentre(rack::Button::tap);
            const auto now = [] { return juce::Time::getMillisecondCounterHiRes(); };
            const double first = now();
            for (int i = 0; i < 3; ++i) click(editor, key), juce::Thread::sleep(250);
            check(of("synth.b.delay.tempo") == 0.25f, "DELAY's TAP/SET, three taps: nothing");
            const double before = now();
            click(editor, key);
            const double after = now();
            const double shown = nordvst::fx::delay_law::index(int(std::lround(of("synth.b.delay.tempo") * float(nordvst::fx::delay_law::kMaxRate))));
            check(shown >= (before - first) / 3 - 2.0 && shown <= (after - first) / 3 + 2.0, "the fourth: the time between them, " + std::to_string(shown) + " ms");
            check(of("synth.a.delay.tempo") == 0.25f && tempo() == clock && of("synth.b.delay.analog") < 0.5f, "layer A's, the clock and ANALOG as they were");
            click(editor, key, juce::ModifierKeys::shiftModifier);
            check(of("synth.b.delay.analog") > 0.5f, "Shift + TAP/SET: ANALOG");
            turn("synth.b.delay.analog", 0.0f), turn("fx.focus", section), turn("synth.fx.focus", layer / 2.0f);
        }
        // FOLLOW FOCUS: its key turns it off for every instance, a layer chosen then leaves the effects shown, and the
        // MENU display's row still goes to it; on again, they join it
        {
            const auto of = [&](const char* id) { return int(processor.state().getRawParameterValue(id)->load() + 0.5f); };
            const auto key = *keyCentre(rack::Button::follow);
            const auto row = [&](bool piano, int layer) { return editor.menuParts().places[std::size_t(nordvst::places::index(piano, layer))]; };
            click(editor, row(true, 0).row.getCentre());
            check(of("fx.focus") == 0 && !row(true, 0).on.isEmpty(), "PIANO A chosen, its effects with it");
            click(editor, key);
            check(!NordVstProcessor::followsFx(), "FOLLOW FOCUS's key: off");
            click(editor, row(false, 1).row.getCentre());
            check(of("fx.focus") == 0 && of("synth.focus") == 1 && !row(false, 1).on.isEmpty() && row(true, 0).on.isEmpty(), "SYNTH B chosen, its row with it, PIANO A's effects still shown");
            NordVstEditor other(processor);
            size(other);
            check(!other.menuParts().places[std::size_t(nordvst::places::index(true, 0))].on.isEmpty(), "an editor opened then starts on the effects' section");
            click(editor, key);
            check(NordVstProcessor::followsFx() && of("synth.fx.focus") == 1, "again: on, SYNTH's effects those of B");
            click(editor, row(false, 0).row.getCentre());   // SYNTH A, which the next ones look at
        }
        // TRANSP (manual p. 40): its press turns it on and opens the page, which sets the value; EXIT leaves it
        // on, and the next press turns it off
        {
            const auto transp = [&] { return processor.state().getRawParameterValue("transp.on")->load() > 0.5f; };
            const auto semitones = [&] { return int(processor.state().getRawParameterValue("transp.value")->load()) - 6; };
            const auto& keyPart = *std::find_if(std::begin(rack::kButtons), std::end(rack::kButtons),
                                                [](const auto& b) { return b.param != nullptr && std::string_view(b.param) == "transp.on"; });
            const float scale = float(kWidth) / rack::kRackWidth;
            const juce::Point<float> at((keyPart.x0 + keyPart.x1) / 2 * scale, (keyPart.y0 + keyPart.y1) / 2 * scale);
            const auto open = [&] { return !editor.menuParts().number.isEmpty() && editor.menuParts().tap.isEmpty(); };
            check(!transp() && semitones() == 1 && !open(), "TRANSP off, at +1");
            click(editor, at);
            check(transp() && open(), "pressed: on, with its page");
            click(editor, editor.menuParts().on.getCentre());
            check(semitones() == 2, "its arrow: a semitone up");
            for (int i = 0; i < 9; ++i) click(editor, editor.menuParts().back.getCentre());
            check(semitones() == -6, "and down to -6, no further");
            for (const auto& e : rack::kEncoders)
                if (e.kind == rack::Encoder::programStep) turnUp(editor, e);
            check(semitones() == -5 && !processor.opening() && processor.programFile() == program, "the PROGRAM dial: a semitone up");
            const auto grip = press(editor, editor.menuParts().number.getCentre());
            editor.mouseDown(grip);
            editor.mouseDrag(grip.withNewPosition(grip.position.translated(0.0f, -400.0f)));
            editor.mouseUp(grip);
            check(semitones() == 6, "its number dragged up: to +6, " + std::to_string(semitones()));
            click(editor, editor.menuParts().list.getCentre());
            check(transp() && !open(), "EXIT closes the page, TRANSP left on");
            click(editor, at);
            check(!transp() && !open(), "pressed again: off, no page");
            click(editor, at), click(editor, at);
            check(!transp() && !open(), "on, then off with the page open: closed with it");
            const auto held = press(editor, at);
            click(editor, at), click(editor, editor.menuParts().list.getCentre());   // on, its page closed
            editor.mouseDown(held);
            juce::Thread::sleep(rack::kHoldMs + 50);
            editor.onFrame();
            editor.mouseUp(held);
            check(transp() && open() && semitones() == 6, "held: on as it was, with its page");
            click(editor, at);
        }
        // PSTICK/RNG's lamp, or its name: a click turns it on or off, held it is on with its list of ranges
        {
            const auto value = [&](const char* id) { return processor.state().getRawParameterValue(juce::String("synth.a.pedal.") + id)->load(); };
            const auto& lamp = *std::find_if(std::begin(rack::kLamps), std::end(rack::kLamps), [](const auto& l) { return l.id == std::string_view("synth/PSTICK/RNG▼"); });
            const float scale = float(kWidth) / rack::kRackWidth;
            const auto open = [&] { return !editor.menuParts().rows[0].isEmpty() && editor.menuParts().title.isEmpty(); };
            for (const auto at : {lampCentre(lamp.id), juce::Point<float>((lamp.label[0] + lamp.label[2]) / 2 * scale, (lamp.label[1] + lamp.label[3]) / 2 * scale)}) {
                check(value("pstick") == 1.0f && value("range") == 1.0f && !open(), "PSTICK on, at 2 semitones");
                click(editor, at);
                check(value("pstick") == 0.0f && !open(), "clicked: off, no page");
                click(editor, at);
                const auto held = press(editor, at);
                editor.mouseDown(held);
                juce::Thread::sleep(rack::kHoldMs + 50);
                editor.onFrame();
                editor.mouseUp(held);
                check(value("pstick") == 1.0f && open(), "held: on, with its page");
                click(editor, editor.menuParts().down.getCentre());
                check(value("range") == 2.0f && open(), "its arrow: the next range");
                for (int i = 0; i < 12; ++i) click(editor, editor.menuParts().down.getCentre());
                check(value("range") == 9.0f, "and to the last, no further");
                click(editor, editor.menuParts().rows[0].getCentre());
                check(value("range") == 6.0f && open(), "a row: its range, " + std::to_string(value("range")));
                for (const auto& e : rack::kEncoders)
                    if (e.kind == rack::Encoder::programStep) turnUp(editor, e);
                check(value("range") == 7.0f && !processor.opening() && processor.programFile() == program, "the PROGRAM dial: the next one");
                for (int i = 0; i < 6; ++i) click(editor, editor.menuParts().up.getCentre());
                check(processor.state().getRawParameterValue("synth.b.pedal.range")->load() == 1.0f, "another layer's is its own");
                click(editor, editor.menuParts().list.getCentre());
                check(!open() && value("pstick") == 1.0f, "EXIT closes the page, PSTICK left on");
            }
        }
        // a layer's key held with its section off: the press turns both on, and the hold leaves them
        {
            auto& state = processor.state();
            const auto on = [&](const char* id) { return state.getRawParameterValue(id)->load() > 0.5f; };
            const auto set = [&](const char* id, float v) { state.getParameter(id)->setValueNotifyingHost(v); };
            const auto& b = *std::find_if(std::begin(rack::kButtons), std::end(rack::kButtons),
                                          [](const auto& x) { return x.param != nullptr && std::string_view(x.param) == "synth.b.on"; });
            const float s = float(kWidth) / rack::kRackWidth;
            const auto key = press(editor, {(b.x0 + b.x1) / 2 * s, (b.y0 + b.y1) / 2 * s});
            const auto hold = [&] {
                editor.mouseDown(key);
                juce::Thread::sleep(rack::kHoldMs + 50);
                editor.onFrame();
                editor.mouseUp(key);
            };
            set("synth.section.on", 0.0f), set("synth.a.on", 1.0f), set("synth.b.on", 0.0f);
            hold();
            check(on("synth.section.on") && on("synth.b.on") && !on("synth.a.on"), "B held, SYNTH off: SYNTH on with B alone");
            hold();
            check(on("synth.section.on") && !on("synth.b.on"), "held again: B off");
            set("synth.a.on", 1.0f);
        }
        // SPLIT's key held: the page, and the host told of an edit, which is no parameter
        processor.setSplit({});
        struct Told : juce::AudioProcessorListener {
            int changes = 0;
            void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
            void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& d) override { changes += d.nonParameterStateChanged; }
        } told;
        const auto* split = std::find_if(std::begin(rack::kButtons), std::end(rack::kButtons),
                                         [](const auto& b) { return b.param != nullptr && std::string_view(b.param) == "split.on"; });
        const float s = float(kWidth) / rack::kRackWidth;
        const auto key = press(editor, {(split->x0 + split->x1) / 2 * s, (split->y0 + split->y1) / 2 * s});
        editor.mouseDown(key);
        editor.onFrame();
        check(editor.menuParts().points[0].isEmpty(), "SPLIT pressed: no page yet");
        juce::Thread::sleep(rack::kHoldMs + 50);
        editor.onFrame();
        editor.mouseUp(key);
        check(!editor.menuParts().points[0].isEmpty() && processor.state().getRawParameterValue("split.on")->load() > 0.5f, "held: KEYBOARD SPLIT, SPLIT on");
        processor.addListener(&told);
        click(editor, editor.menuParts().up.getCentre());
        click(editor, editor.menuParts().points[1].getCentre());
        check(!processor.split().point[1], "Mid pressed again: off");
        const auto low = editor.menuParts().points[0], mid = editor.menuParts().points[1];
        click(editor, low.getCentre());
        click(editor, {(mid.getX() + low.getRight()) / 2, low.getCentreY()});
        click(editor, editor.menuParts().up.getCentre());
        check(processor.split().point == std::array{true, false, false} && processor.split().position[0] == 2,
              "the border Low and Mid share presses Low alone: on, and still the point that moves");
        processor.removeListener(&told);
        check(told.changes >= 2, "the host told of each edit");
        processor.setSplit({});
        processor.state().getParameter("split.on")->setValueNotifyingHost(0.0f);
    }

    // SOUND INIT (ticket 16): what the firmware's own key wrote, read off it on 2026-12-15, over a layer
    // set away from every default; what it left, and the other layers, stay as they were.
    for (const auto [analog, fmWave] : {std::pair{true, false}, {true, true}, {false, true}}) {
        const bool fm = analog && fmWave;   // a SAMPLES layer keeps its FM wave unheard
        NordVstEditor editor(processor);
        size(editor);
        const std::map<std::string, float> written{
            {"pan", 0.5f}, {"unison", 0.0f}, {"vibrato.rate", 74 / 127.0f}, {"vibrato.amount", 0.5f},
            {"lfo.dest", 0.0f}, {"lfo.wave", 0.0f}, {"lfo.rate", 64 / 127.0f}, {"lfo.amount", 32 / 127.0f},
            {"osc.ctrl", 0.0f}, {"osc.tune.coarse", 24.0f}, {"osc.tune.fine", 50.0f}, {"osc.env.attack", 0.0f},
            {"osc.env.decay", 59 / 127.0f}, {"osc.env.release", fm ? 30 / 127.0f : 0.0f}, {"osc.env.amt", fm ? 80 / 120.0f : 0.5f},
            {"osc.env.pitch", 0.0f}, {"osc.env.vel", 0.0f}, {"attack", 10 / 127.0f}, {"decay", 1.0f}, {"release", fm ? 5 / 127.0f : 0.0f},
            {"ampenv.vel", 0.0f}, {"filter.on", fm ? 0.0f : 1.0f}, {"filter.type", 1.0f}, {"filter.freq", 1.0f}, {"filter.res", 0.0f},
            {"filter.kbd", 2.0f}, {"filter.drive", 0.0f}, {"filter.env", 0.0f}, {"filter.vel", 0.0f}, {"fenv.attack", 0.0f},
            {"fenv.decay", 67 / 127.0f}, {"fenv.release", 0.0f}};
        const std::set<std::string> kept{"on", "mode", "osc.type", "osc.cat", "osc.wave", "level", "octave", "zone", "kb.exclude", "voice",
                                         "voice.prio", "glide", "vibrato", "vibrato.delay", "arp.run", "arp.mode", "arp.dir",
                                         "arp.zigzag", "arp.kbsync", "arp.rate", "arp.range", "arp.pattern", "pedal.sustped", "pedal.pstick",
                                         "pedal.range"};
        const auto rawOf = [&](const std::string& id) { return processor.state().getRawParameterValue(id)->load(); };
        const auto set = [&](const std::string& id, float raw) {
            auto* p = processor.state().getParameter(id);
            p->setValueNotifyingHost(p->convertTo0to1(raw));
        };
        set("synth.focus", 1.0f);
        std::map<std::string, float> before;
        for (const auto& spec : nordvst::panel::kParameters) {
            const std::string id = spec.id;
            if (!id.starts_with("synth.b.") && !id.starts_with("synth.a.")) continue;
            processor.state().getParameter(id)->setValueNotifyingHost(0.3f);
        }
        set("synth.b.mode", analog ? 1.0f : 0.0f);
        set("synth.b.osc.type", fmWave ? 2.0f : 0.0f);
        // layers A and B apart under every GROUP, as a program may store them (patch-nav ticket 18)
        const nordvst::panel::Imported groups{.values = {{"synth.filter.group", 1.0f}, {"synth.lfo.group", 1.0f}, {"synth.arp.group", 1.0f}, {"synth.a.filter.on", 0.0f}}};
        processor.writeImported({&groups});
        for (const char* on : {"synth.b.filter.on", "synth.b.unison", "synth.b.filter.vel"}) set(on, rawOf(on) > 0.5f ? 0.0f : 1.0f);
        for (const auto& spec : nordvst::panel::kParameters) before[spec.id] = rawOf(spec.id);
        using nordvst::panel::MorphSource;
        for (const char* id : {"synth.b.filter.freq", "synth.b.arp.rate", "synth.b.level", "synth.a.filter.freq"})
            processor.setMorphDepth(MorphSource::pedal, id, 0.5f);
        click(editor, lampCentre("synth/INIT"));
        int wrong = 0, checked = 0;
        for (const auto& [id, was] : before) {
            const bool own = id.starts_with("synth.b.");
            const std::string name = own ? id.substr(8) : std::string();
            float want = was;
            if (const auto w = written.find(name); own && w != written.end()) want = w->second, ++checked;
            else if (own && !kept.contains(name) && !nordvst::panel::isFocused(name)) want = nordvst::panel::parameter(id)->defaultValue;   // the plugin's own
            else if (analog && (id == "synth.filter.group" || id == "synth.lfo.group")) want = 0.0f;   // the arpeggiator's stays, and all three in SAMPLES
            if (std::abs(rawOf(id) - want) > 1e-4f) ++wrong, std::cout << "    " << id << " " << rawOf(id) << ", not " << want << "\n";
        }
        check(wrong == 0 && checked == int(written.size()), std::string("SOUND INIT on layer B, ") + (analog ? "ANALOG" : "SAMPLES") + (fmWave ? ", an FM wave" : "") + ": what the firmware writes, nothing else");
        const auto depth = [&](const char* id) { return processor.morphDepth(MorphSource::pedal, id); };
        check(depth("synth.b.filter.freq") == 0.0f && depth("synth.b.arp.rate") == 0.5f && depth("synth.b.level") == 0.5f
                  && depth("synth.a.filter.freq") == 0.5f, "its sound's Morphs go; its arpeggiator's, its LEVEL's and layer A's stay");
    }

    // CLEAR MORPH (ticket 17): the sources whose key is lit, in every layer; the others' depths stay, and
    // the knob's lamp goes dark on the screen.
    {
        using nordvst::panel::MorphSource;
        NordVstEditor editor(processor);
        size(editor);
        const auto turn = [&](const char* id, float to) { processor.state().getParameter(id)->setValueNotifyingHost(to); };
        constexpr const char* kIds[] = {"synth.a.filter.freq", "synth.c.filter.freq", "piano.b.delay.mix", "master.level"};
        for (const auto source : {MorphSource::wheel, MorphSource::aftertouch, MorphSource::pedal})
            for (const char* id : kIds) processor.setMorphDepth(source, id, 0.5f);
        const auto left = [&](MorphSource source) {
            int n = 0;
            for (const char* id : kIds) n += processor.morphDepth(source, id) != 0.0f;
            return n;
        };
        const auto clear = lampCentre("menu/CLEAR MORPH");
        for (const char* id : {"morph.wheel", "morph.at", "morph.ctrlped"}) turn(id, 0.0f);
        click(editor, clear);
        check(left(MorphSource::wheel) == 4 && left(MorphSource::pedal) == 4, "CLEAR MORPH with no key lit clears nothing");
        turn("morph.wheel", 1.0f);
        turn("morph.ctrlped", 1.0f);
        click(editor, clear);
        check(left(MorphSource::wheel) == 0 && left(MorphSource::pedal) == 0 && left(MorphSource::aftertouch) == 4,
              "with WHEEL and CTRLPED lit: their Morphs gone in every layer, A.T.'s kept");
        turn("synth.focus", 0.0f);
        const auto freq = lampCentre("synth/FREQ");
        const auto brightness = [&] { return editor.createComponentSnapshot(editor.getLocalBounds(), true, 1.0f).getPixelAt(int(freq.x), int(freq.y)).getBrightness(); };
        const float lit = brightness();   // at least the floor's, A.T. still moving it
        turn("morph.at", 1.0f);
        click(editor, clear);
        check(left(MorphSource::aftertouch) == 0, "A.T. cleared too");
        check(!editor.rackInstalled() || brightness() < lit, "and FILTER FREQ's lamp dark, which it was not");
    }

    // MORPH ASSIGN with the mouse: a key lit, a knob turned is its Morph's end, in the depths an import writes;
    // the key again, Escape or another page ends it, and a turn undone leaves no Morph.
    {
        using nordvst::panel::MorphSource;
        NordVstEditor editor(processor);
        size(editor);
        const float k = float(kWidth) / rack::kRackWidth;
        const auto param = [&](const char* id) { return processor.state().getParameter(id); };
        const auto key = [&](const char* id) {
            for (const auto& b : rack::kButtons)
                if (b.param != nullptr && b.param == std::string_view(id)) click(editor, {(b.x0 + b.x1) / 2 * k, (b.y0 + b.y1) / 2 * k});
        };
        const auto knobOf = [](const char* id) -> const rack::Knob& {
            return *std::find_if(std::begin(rack::kKnobs), std::end(rack::kKnobs), [&](const auto& x) { return x.param != nullptr && x.param == std::string_view(id); });
        };
        const auto& freq = knobOf("synth.filter.freq");
        const auto depths = [&](const char* id) {
            return std::array{processor.morphDepth(MorphSource::wheel, id), processor.morphDepth(MorphSource::aftertouch, id), processor.morphDepth(MorphSource::pedal, id)};
        };
        const auto lit = [&] { return std::array{param("morph.wheel")->getValue(), param("morph.at")->getValue(), param("morph.ctrlped")->getValue()}; };
        const std::array none{0.0f, 0.0f, 0.0f};
        for (const auto source : {MorphSource::wheel, MorphSource::aftertouch, MorphSource::pedal}) processor.clearMorphs(source);
        for (const char* id : {"synth.focus", "morph.wheel", "morph.at", "morph.ctrlped", "synth.filter.group"}) param(id)->setValueNotifyingHost(0.0f);
        param("synth.a.filter.freq")->setValueNotifyingHost(0.25f);
        const auto values = valuesOf(processor);
        const auto page = inkOf(editor, "menu");
        const auto near = [](float a, float b) { return std::abs(a - b) < 1e-4f; };

        key("morph.wheel");
        check(lit() == std::array{1.0f, 0.0f, 0.0f} && (!editor.rackInstalled() || inkOf(editor, "menu") != page), "WHEEL lights, and the display says it");
        HostEar host;
        processor.addListener(&host);
        turnUp(editor, freq);
        processor.removeListener(&host);
        const auto set = depths("synth.a.filter.freq");
        const float step = set[0];   // turnUp()'s 41 pixels of a knob's 300, to the window's pixel
        check(std::abs(step - 41.0f / 300.0f) < 0.01f && set[1] == 0.0f && set[2] == 0.0f, "a knob turned sets the wheel's Morph on it: " + std::to_string(step));
        check(depths("synth.b.filter.freq") == none && processor.edited(), "on the focused layer alone, an edit of the program");
        check(host.heard.empty(), "no parameter moves for the host: " + host.heard);
        turnUp(editor, freq);
        check(near(depths("synth.a.filter.freq")[0], 2.0f * step), "turned again: from the Morph's end");
        key("morph.wheel");
        check(lit() == none && valuesOf(processor) == values && inkOf(editor, "menu") == page, "WHEEL again: out, every parameter where it was");
        turnUp(editor, freq);
        check(near(param("synth.a.filter.freq")->getValue(), 0.25f + step) && near(depths("synth.a.filter.freq")[0], 2.0f * step), "and the knob is itself again, its Morph kept");
        param("synth.a.filter.freq")->setValueNotifyingHost(0.25f);

        // one source at a time; the mouse's wheel, and a double-click that takes the Morph off
        key("morph.wheel"), key("morph.ctrlped");
        check(lit() == std::array{0.0f, 0.0f, 1.0f}, "CTRLPED puts WHEEL out");
        const auto at = press(editor, {freq.x * k, freq.y * k});
        editor.mouseWheelMove(at, {0.0f, -0.234375f, false, false, false});
        check(near(depths("synth.a.filter.freq")[2], -4.0f / 127.0f), "a notch down: four steps under the start");
        editor.mouseDown(at), editor.mouseUp(at), editor.mouseDown(at), editor.mouseUp(at), editor.mouseDoubleClick(at);
        check(depths("synth.a.filter.freq")[2] == 0.0f && near(depths("synth.a.filter.freq")[0], 2.0f * step), "a double-click: no Morph from it, WHEEL's kept");

        // a control no Morph moves turns as ever
        const float master = param("master.level")->getValue();
        param("master.level")->setValueNotifyingHost(0.5f);
        turnUp(editor, knobOf("master.level"));
        check(near(param("master.level")->getValue(), 0.5f + step) && depths("master.level") == none, "MASTER LEVEL is no destination: it turns");
        param("master.level")->setValueNotifyingHost(master);

        // nothing turned, nothing stored: Escape, a second click; and another page ends it
        processor.clearMorphs(MorphSource::wheel);
        key("morph.at");
        check(editor.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)) && lit() == none && inkOf(editor, "menu") == page, "Escape puts it out");
        key("morph.at"), key("morph.at");
        check(lit() == none && depths("synth.a.filter.freq") == none && valuesOf(processor) == values, "neither it nor a second click stores a thing");
        check(!editor.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)), "calibration: with none lit Escape is not ours");
        key("morph.at");
        click(editor, editor.menuParts().list.getCentre());
        check(lit() == none, "EXIT puts it out");
        key("morph.at");
        click(editor, lampCentre("menu/SET KEY"));
        check(lit() == none && !editor.menuParts().points[0].isEmpty(), "another page too");
        click(editor, editor.menuParts().list.getCentre());

        // the host moves a key: the page follows it
        param("morph.at")->setValueNotifyingHost(1.0f);
        editor.onFrame();
        turnUp(editor, freq);
        check(near(depths("synth.a.filter.freq")[1], step), "a key the host lights assigns too");
        param("morph.at")->setValueNotifyingHost(0.0f);
        editor.onFrame();
        check(!editor.menuParts().title.isEmpty(), "and put out, the program is back");
        processor.clearMorphs(MorphSource::aftertouch);
    }

    // the knob that turns, by its name and value under the loaded program, whatever the MENU display had open
    // Known-bad: a page drawn before it; the program named by its place in the open list of pianos.
    {
        const auto raws = [&] {
            std::vector<float> all;
            for (const auto* p : processor.getParameters()) all.push_back(p->getValue());
            return all;
        };
        const auto hint = [&](std::string_view open) {
            NordVstEditor editor(processor);
            size(editor);
            while (editor.readingHeads()) juce::MessageManager::getInstance()->runDispatchLoopUntil(10);   // the program's address comes with it
            const float k = float(kWidth) / rack::kRackWidth;
            for (const auto& l : rack::kLamps)
                if (!open.empty() && l.id == open) click(editor, {l.x * k, l.y * k});
            const auto under = inkOf(editor, "menu");
            for (const auto& p : processor.getParameters())
                if (auto* tempo = dynamic_cast<juce::RangedAudioParameter*>(p); tempo != nullptr && tempo->getParameterID().endsWith("delay.tempo"))
                    tempo->setValueNotifyingHost(0.3f);
            for (const auto& knob : rack::kKnobs)
                if (knob.param != nullptr && knob.param == std::string_view("delay.tempo")) turnUp(editor, knob);
            const auto shown = inkOf(editor, "menu");
            check(shown != under, "a knob turned shows over " + (open.empty() ? std::string("the program") : std::string(open)));
            const auto before = raws();
            click(editor, editor.menuParts().list.getCentre());
            check(raws() == before && inkOf(editor, "menu") == under, "a click there puts it away, and does nothing else");
            click(editor, *keyCentre(rack::Button::clock));
            check(inkOf(editor, "menu") != shown, "and a page opened over one shows");
            return shown;
        };
        const auto alone = hint("");
        for (const char* open : {"menu/LIST", "piano/LIST", "synth/LIST 2", "piano/INFO", "menu/SET KEY", "menu/TAP/SET▼"})
            check(hint(open) == alone, std::string(open) + " open: the same, under the loaded program");
        // TIMBRE steps through what the loaded piano has: from OFF to SOFT, but on a Clav
        if (const auto pianos = NordVstProcessor::availablePianos(); !pianos.isEmpty()) {
            NordVstEditor keys(processor);
            size(keys);
            const auto steps = [&](const juce::String& name) {
                const juce::File file = pianos[0].getSiblingFile(name + ".npno");
                if (!file.existsAsFile()) return std::string("no file");
                const juce::String own = processor.state().getRawParameterValue("piano.focus")->load() > 0.5f ? "piano.b.timbre" : "piano.a.timbre";
                auto* timbre = processor.state().getParameter(own);
                timbre->setValueNotifyingHost(0.0f);
                check(processor.loadPiano(file), name.toStdString() + " loads");
                std::string out;
                const float k = float(kWidth) / rack::kRackWidth;
                for (int i = 0; i < 6; ++i)
                    for (const auto& b : rack::kButtons)
                        if (b.param != nullptr && b.param == std::string_view("piano.timbre")) {
                            click(keys, {(b.x0 + b.x1) / 2 * k, (b.y0 + b.y1) / 2 * k});
                            out += std::to_string(int(std::lround(processor.state().getRawParameterValue(own)->load())));
                        }
                return out;
            };
            const auto clav = steps("Clavinet D6  6.1"), electric = steps("EP1 Deep Timbre Lrg 6.1"), grand = steps("Grand Imperial Lrg 6.1");
            check(clav == "000000" && electric == "321450" && grand == "321032", "TIMBRE's key on a Clav, an electric piano, a grand: " + clav + " " + electric + " " + grand);
            // SOFT REL on the Grand Imperial, which has none, then on a Velvet Grand, which has it
            const auto released = [&] {
                const juce::String own = processor.state().getRawParameterValue("piano.focus")->load() > 0.5f ? "piano.b.acoustics.soft_rel" : "piano.a.acoustics.soft_rel";
                processor.state().getParameter(own)->setValueNotifyingHost(0.0f);
                const float k = float(kWidth) / rack::kRackWidth;
                bool ever = false;
                for (int i = 0; i < 4; ++i)
                    for (const auto& b : rack::kButtons)
                        if (b.param != nullptr && b.param == std::string_view("piano.acoustics.soft_rel")) {
                            click(keys, {(b.x0 + b.x1) / 2 * k, (b.y0 + b.y1) / 2 * k});
                            ever = ever || processor.state().getRawParameterValue(own)->load() > 0.5f;
                        }
                return ever;
            };
            const bool without = released();
            check(processor.loadPiano(pianos[0].getSiblingFile("Velvet Grand Med 6.1.npno")) && released() && !without,
                  "SOFT REL comes on under its key on a Velvet Grand, never on a Grand Imperial");
            processor.clearPiano(processor.state().getRawParameterValue("piano.focus")->load() > 0.5f ? 1 : 0);
        }
        // OCTAVE SHIFT's keys show theirs too, the last one's at its end stop
        NordVstEditor editor(processor);
        size(editor);
        const auto program = inkOf(editor, "menu");
        // GLOBAL's press shows its state; the host moving it does not
        for (const auto& l : rack::kLamps)
            if (l.param != nullptr && l.param == std::string_view("fx.global.reverb")) {
                const float k = float(kWidth) / rack::kRackWidth;
                auto* global = processor.state().getParameter(l.param);
                global->setValueNotifyingHost(0.0f);
                global->setValueNotifyingHost(1.0f);
                check(inkOf(editor, "menu") == program, "GLOBAL put on by the host: the display keeps the program");
                click(editor, {l.x * k, l.y * k});
                const auto off = inkOf(editor, "menu");
                click(editor, {l.x * k, l.y * k});
                const auto on = inkOf(editor, "menu");
                check(off != program && on != program && off != on, "GLOBAL's lamp clicked: Off shows, then On");
                click(editor, editor.menuParts().list.getCentre());
                global->setValueNotifyingHost(0.0f);
            }
        // Shift + them steps KB ZONE: nothing shown, as on the Stage 4. With no split point, the press that turns SPLIT on gives it Mid
        {
            const auto value = [&](const char* id) { return processor.state().getRawParameterValue(id)->load(); };
            const std::string layer = value("synth.focus") > 1.5f ? "synth.c." : value("synth.focus") > 0.5f ? "synth.b." : "synth.a.";
            const auto its = [&](const char* own) { return value((layer + own).c_str()); };
            const float octave = its("octave");
            auto none = processor.split();
            none.point = {false, false, false};
            processor.setSplit(none);
            processor.state().getParameter("split.on")->setValueNotifyingHost(0.0f);
            const auto shifted = [&] {
                const float k = float(kWidth) / rack::kRackWidth;
                for (const auto& b : rack::kButtons)
                    if (b.action == rack::Button::up && b.param == std::string_view("synth.octave")) {
                        const auto e = press(editor, {(b.x0 + b.x1) / 2 * k, (b.y0 + b.y1) / 2 * k}, juce::ModifierKeys::shiftModifier);
                        editor.mouseDown(e);
                        editor.mouseUp(e);
                    }
            };
            for (const char* id : {"synth.a.zone", "synth.b.zone", "synth.c.zone"}) {
                auto* zone = processor.state().getParameter(id);
                zone->setValueNotifyingHost(zone->convertTo0to1(5.0f));
            }
            const auto before = inkOf(editor, "menu");
            shifted();
            check(value("split.on") == 1.0f && processor.split().point == std::array{false, true, false} && its("zone") == 5.0f, "Shift + OCTAVE SHIFT, SPLIT off and no point: SPLIT on at Mid, the zone as it was");
            shifted();
            check(its("zone") == 6.0f && its("octave") == octave, "and again: the upper zone, the octave as it was: " + std::to_string(its("zone")) + " " + std::to_string(its("octave")));
            check(inkOf(editor, "menu") == before, "nothing shown on the display");
            processor.setSplit({});
            processor.state().getParameter("split.on")->setValueNotifyingHost(0.0f);
        }
        for (const char* param : {"piano.octave", "synth.octave"}) {
            const float k = float(kWidth) / rack::kRackWidth;
            for (const auto& b : rack::kButtons)
                if (b.action == rack::Button::up && b.param == std::string_view(param))
                    for (int i = 0; i < 5; ++i) click(editor, {(b.x0 + b.x1) / 2 * k, (b.y0 + b.y1) / 2 * k});
            check(inkOf(editor, "menu") != program, std::string(param) + "'s key pressed: its value shows");
            click(editor, editor.menuParts().list.getCentre());
        }

        // a host that moves a knob's parameter, as a program loaded does, shows nothing
        auto* freq = processor.state().getParameter("synth.a.filter.freq");
        for (const float to : {0.2f, 0.7f}) freq->setValueNotifyingHost(to);
        (void)editor.frameChanges();
        check(inkOf(editor, "menu") == program, "FREQ moved by the host: the program stays");

        // each knob and fader of the panel, and the program back kHintMs after the last one turned
        struct At { float x, y; };
        std::vector<std::pair<std::string, At>> parts;
        for (const auto& k : rack::kKnobs) parts.push_back({k.id, {k.x, k.y}});
        for (const auto& f : rack::kFaders)
            if (f.param != nullptr) parts.push_back({f.id, {f.x, f.bottom - processor.state().getParameter(f.param)->getValue() * (f.bottom - f.top)}});
        std::set<std::string> seen;
        for (const auto& [id, at] : parts) {
            turnUp(editor, at);
            const auto shown = inkOf(editor, "menu");
            check(shown != program && seen.insert(shown).second, id + " turned: its own name and value");
        }
        juce::Thread::sleep(int(rack::kHintMs) + 100);
        (void)editor.frameChanges();
        check(inkOf(editor, "menu") == program, "then the program again");

        // it never keeps a choice hidden from a hand that comes for it: the mouse back on the display, a press
        // elsewhere, or a letter of a name puts it away
        click(editor, lampCentre("menu/LIST"));
        const auto list = inkOf(editor, "menu");
        turnUp(editor, rack::kKnobs[0]);
        check(inkOf(editor, "menu") != list, "a knob turned over the list");
        editor.mouseMove(press(editor, editor.menuParts().rows[1].getCentre()));
        check(inkOf(editor, "menu") == list, "the mouse on the display: the list again, before any click");
        turnUp(editor, rack::kKnobs[0]);
        editor.mouseDown(press(editor, {1.0f, 1.0f}));
        editor.mouseUp(press(editor, {1.0f, 1.0f}));
        check(inkOf(editor, "menu") == list, "a press elsewhere: the list again");
        click(editor, lampCentre("menu/STORE AS..."));
        turnUp(editor, rack::kKnobs[0]);
        const auto hidden = inkOf(editor, "menu");
        editor.keyPressed(juce::KeyPress('Z', juce::ModifierKeys(), juce::juce_wchar('Z')));
        const auto typed = inkOf(editor, "menu");
        editor.mouseMove(press(editor, editor.menuParts().list.getCentre()));
        check(typed != hidden && typed == inkOf(editor, "menu"), "a letter typed: the name shows it");
        click(editor, editor.menuParts().list.getCentre());
    }

    check(patches.isDirectory(), "the editor made its patch folder where it was told");
    std::cout << (failures == 0 ? "  PASS\n" : "  FAILED\n");
    return failures == 0 ? 0 : 1;
}
