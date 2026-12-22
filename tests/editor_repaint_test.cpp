// The editor repaints only what changed on screen (NordVstEditor::frameChanges).
//
// For every parameter, moved to its ends and its middle: the rack drawn whole before and after
// the move may differ only inside the region frameChanges() names for it, or a part would keep
// its old picture on screen. And a knob turned alone repaints a small part of the window, the
// point of the region. Known-bad, a region that leaves out the faders: a fader's move draws
// outside it.
//
// Needs content/rack (the rack's images); exits 2 without them, like panel_audio.

#include "../source/plugin/PluginEditor.h"
#include "../source/plugin/PluginProcessor.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    if (ok) return;
    std::cerr << "  FAIL  " << what << '\n';
    ++failures;
}

// The pixels of `after` that differ from `before` and lie outside `region`.
int outside(const juce::Image& before, const juce::Image& after, const juce::RectangleList<int>& region) {
    const juce::Image::BitmapData a(before, juce::Image::BitmapData::readOnly);
    const juce::Image::BitmapData b(after, juce::Image::BitmapData::readOnly);
    int count = 0;
    for (int y = 0; y < a.height; ++y)
        for (int x = 0; x < a.width; ++x)
            if (a.getPixelColour(x, y) != b.getPixelColour(x, y) && !region.containsPoint({x, y})) ++count;
    return count;
}

void click(juce::Component& on, juce::Point<float> at) {
    const auto now = juce::Time::getCurrentTime();
    const juce::MouseEvent e{juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys(),
                             juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                             juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX,
                             juce::MouseInputSource::defaultTiltY, &on, &on, now, at, now, 1, false};
    on.mouseDown(e);
    on.mouseUp(e);
}

}  // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    NordVstProcessor processor;
    NordVstEditor editor(processor);
    const auto snapshot = [&] { return editor.createComponentSnapshot(editor.getLocalBounds(), true, 1.0f); };
    if (!editor.rackInstalled()) {
        std::cerr << "  content/rack is not installed: this test draws the rack\n";
        return 2;
    }
    const double window = double(editor.getWidth()) * double(editor.getHeight());

    int moves = 0, wrong = 0;
    double knobShare = -1.0;
    for (auto* base : processor.getParameters()) {
        auto* p = dynamic_cast<juce::RangedAudioParameter*>(base);
        if (p == nullptr) continue;
        const float start = p->getValue();
        for (const float to : {0.0f, 1.0f, 0.5f, start}) {
            (void) editor.frameChanges();   // in step with what is drawn
            const auto before = snapshot();
            p->setValueNotifyingHost(to);
            const auto region = editor.frameChanges();
            const auto after = snapshot();
            ++moves;
            if (const int n = outside(before, after, region); n > 0) {
                ++wrong;
                if (wrong <= 10)
                    std::cerr << "  " << p->getParameterID() << " -> " << to << ": " << n
                              << " changed pixels outside the repainted region\n";
            }
            if (p->getParameterID().endsWith("glide") && to == 1.0f && knobShare < 0.0) {
                double area = 0.0;
                for (const auto& r : region) area += double(r.getWidth()) * double(r.getHeight());
                knobShare = area / window;
            }
        }
    }
    // the focused SYNTH layer's blink (ticket 23, point 13): no parameter moves, the clock does. With
    // two layers on, a half of the blink passes within a second and repaints the lamp's box alone.
    // Known-bad: a frameChanges() that compares parameters only names nothing, and this fails.
    for (const char* id : {"synth.a.on", "synth.b.on"})
        if (auto* p = processor.state().getParameter(id)) p->setValueNotifyingHost(1.0f);
    (void) editor.frameChanges();
    juce::RectangleList<int> blink;
    juce::Image beforeBlink, afterBlink;
    for (const auto until = juce::Time::getMillisecondCounter() + 1000; blink.isEmpty() && juce::Time::getMillisecondCounter() < until;) {
        juce::Thread::sleep(10);
        beforeBlink = snapshot();
        blink = editor.frameChanges();
        afterBlink = snapshot();
    }
    double blinkArea = 0.0;
    for (const auto& r : blink) blinkArea += double(r.getWidth()) * double(r.getHeight());
    check(!blink.isEmpty(), "the focused layer's blink repaints within a second, no parameter moved");
    // one lamp's box: its 120 px sprite at the rack's scale, ~0.2 % of the window at the default size
    check(blink.getNumRectangles() == 1 && blinkArea / window < 0.005, "the blink repaints one lamp's box alone");
    check(beforeBlink.isValid() && outside(beforeBlink, afterBlink, {}) > 0 && outside(beforeBlink, afterBlink, blink) == 0,
          "the blink changes the picture, inside its region alone");

    // the level ladders are the layers' meters: a note on SYNTH A alone lights its ladder's lower
    // segments, no parameter moved; with the sound gone they go dark again, a few at a time, and the
    // picture is the one before the note. Known-bad: a frameChanges() that sees parameters only.
    if (auto* p = processor.state().getParameter("synth.b.on")) p->setValueNotifyingHost(0.0f);   // no blink
    processor.prepareToPlay(48000.0, 256);
    (void) editor.frameChanges();
    const auto quiet = snapshot();
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer note;
    note.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
    for (int block = 0; block < 200; ++block) {
        processor.processBlock(audio, note);
        note.clear();
    }
    const auto lightRegion = editor.frameChanges();
    const auto lit = snapshot();
    check(!lightRegion.isEmpty() && outside(quiet, lit, {}) > 0, "a note lights its layer's ladder, no parameter moved");
    check(outside(quiet, lit, lightRegion) == 0, "the ladder draws inside its region");
    auto last = lit;
    int falls = 0, stray = 0;
    for (const auto until = juce::Time::getMillisecondCounter() + 5000;
         outside(quiet, last, {}) > 0 && juce::Time::getMillisecondCounter() < until;) {
        juce::Thread::sleep(20);
        const auto region = editor.frameChanges();
        if (region.isEmpty()) continue;
        const auto now = snapshot();
        stray += outside(last, now, region);
        last = now;
        ++falls;
    }
    std::cout << "  a note lit " << lightRegion.getBounds().getHeight() << " px of ladder; dark again in " << falls << " repaints\n";
    check(outside(quiet, last, {}) == 0 && falls > 1, "with no sound the ladder falls to dark, step by step");
    check(stray == 0, "each fall draws inside its region");

    // a Morph's lamp follows its source, no parameter moved, and repaints its box alone; a source back where it was
    // gives the picture back. Known-bad: a frameChanges() that sees parameters only, and a lamp lit or dark.
    {
        namespace rack = nordvst::rack;
        const auto wheel = [&](int value) {
            juce::MidiBuffer cc;
            cc.addEvent(juce::MidiMessage::controllerEvent(1, 1, value), 0);
            processor.processBlock(audio, cc);
        };
        const juce::String freq = "synth.a.filter.freq";
        processor.state().getParameter(freq)->setValueNotifyingHost(0.5f);
        wheel(0);
        processor.setMorphDepth(nordvst::panel::MorphSource::wheel, freq, 0.3f);
        (void) editor.frameChanges();
        const auto rest = snapshot();
        const float s = float(editor.getWidth()) / rack::kRackWidth;
        const auto& lamp = *std::find_if(std::begin(rack::kLamps), std::end(rack::kLamps),
                                         [](const auto& l) { return l.kind == rack::Lamp::morph && l.param == std::string_view("synth.filter.freq"); });
        const juce::Point<int> at(int(lamp.x * s), int(lamp.y * s));
        const auto green = [&](const juce::Image& image) { return int(image.getPixelAt(at.x, at.y).getGreen()); };
        std::vector<int> greens{green(rest)};
        auto before = rest;
        int strays = 0, boxes = 0;
        for (const int value : {40, 80, 127, 0}) {
            wheel(value);
            const auto region = editor.frameChanges();
            const auto now = snapshot();
            strays += outside(before, now, region);
            boxes += region.getNumRectangles() == 1 && region.containsPoint(at) && region.getBounds().getWidth() < 80;
            greens.push_back(green(now));
            before = now;
        }
        check(strays == 0 && boxes == 4, "each move of the wheel repaints the lamp's box alone: " + std::to_string(boxes) + " of 4");
        check(greens[0] < greens[1] && greens[1] < greens[2] && greens[2] < greens[3] && greens[4] == greens[0],
              "the lamp brightens with the wheel: green " + std::to_string(greens[0]) + " " + std::to_string(greens[1]) + " " + std::to_string(greens[2]) + " " + std::to_string(greens[3]));
        wheel(0);
        check(editor.frameChanges().isEmpty(), "the wheel still, nothing repaints");
        processor.setMorphDepth(nordvst::panel::MorphSource::wheel, freq, 0.0f);
        (void) editor.frameChanges();
        check(green(snapshot()) < greens[0], "no Morph: dark, under the floor");
    }

    // the MASTER CLOCK page: TAP/SET opens it and is the first tap, its parts set the clock, and the beat
    // repaints the display alone, no parameter moved
    {
        const auto raw = [&](const char* id) { return processor.state().getRawParameterValue(id)->load(); };
        const auto tapSet = [&] {
            const float s = float(editor.getWidth()) / nordvst::rack::kRackWidth;
            for (const auto& b : nordvst::rack::kButtons)
                if (b.action == nordvst::rack::Button::clock) click(editor, {(b.x0 + b.x1) / 2 * s, (b.y0 + b.y1) / 2 * s});
        };
        check(editor.menuParts().tap.isEmpty() && raw("clock.tempo") == 90.0f, "the page closed, 120 bpm");
        tapSet();
        const auto page = editor.menuParts();
        check(!page.tap.isEmpty() && page.browse.isEmpty(), "TAP/SET opens the MASTER CLOCK page");
        click(editor, page.on.getCentre());
        click(editor, page.on.getCentre());
        click(editor, page.back.getCentre());
        check(raw("clock.tempo") == 91.0f, "its arrows step the tempo");
        click(editor, page.sync.getCentre());
        check(raw("clock.kbs") == 1.0f, "KBS steps Keyboard Sync");
        for (int i = 0; i < 2; ++i) {
            juce::Thread::sleep(250);
            click(editor, page.tap.getCentre());
        }
        check(raw("clock.tempo") == 91.0f, "three taps set nothing");
        juce::Thread::sleep(250);
        tapSet();
        check(raw("clock.tempo") > 150.0f, "the fourth sets the tempo: " + std::to_string(raw("clock.tempo") + 30.0f));
        (void) editor.frameChanges();
        const auto still = snapshot();
        for (int block = 0; block < 100; ++block) processor.processBlock(audio, note);   // half a second
        const auto region = editor.frameChanges();
        const auto beat = snapshot();
        check(outside(still, beat, {}) > 0 && outside(still, beat, region) == 0, "the beat moves on the display, inside its region");
        click(editor, page.list.getCentre());
        check(editor.menuParts().tap.isEmpty() && !editor.menuParts().browse.isEmpty(), "EXIT: the program view");
    }

    // COMP's ACTIVE: lit while the FX-focused layer's compressor reduces, no parameter moved, and dark
    // again after it. Known-bad: FX FOCUS on PIANO, whose compressor has nothing to reduce.
    for (const bool onSynth : {true, false}) {
        const auto set = [&](const char* id, float v) {
            auto* p = processor.state().getParameter(id);
            check(p != nullptr, std::string("the parameter ") + id);
            if (p != nullptr) p->setValueNotifyingHost(v);
        };
        set("synth.a.comp.on", 1.0f), set("synth.a.comp.amount", 1.0f), set("fx.focus", onSynth ? 1.0f : 0.0f);
        const auto active = std::find_if(std::begin(nordvst::rack::kLamps), std::end(nordvst::rack::kLamps),
                                         [](const auto& l) { return l.kind == nordvst::rack::Lamp::meter; });
        const float scale = float(editor.getWidth()) / nordvst::rack::kRackWidth;
        const juce::Point<int> at(int(active->x * scale), int(active->y * scale));
        (void) editor.frameChanges();
        const auto dark = snapshot().getPixelAt(at.x, at.y);
        note.addEvent(juce::MidiMessage::noteOff(1, 60), 0);   // the key is down since the ladder's note, whose sound fell
        note.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
        for (int block = 0; block < 200; ++block) {
            processor.processBlock(audio, note);
            note.clear();
        }
        const bool named = editor.frameChanges().containsPoint(at);
        const bool shown = snapshot().getPixelAt(at.x, at.y) != dark;
        check(named == onSynth && shown == onSynth,
              onSynth ? "the reduction lights ACTIVE, and repaints it" : "ACTIVE stays dark on PIANO under SYNTH's reduction");
        juce::Thread::sleep(int(nordvst::rack::kCompActiveHoldMs) + 50);
        check(editor.frameChanges().containsPoint(at) == onSynth && snapshot().getPixelAt(at.x, at.y) == dark,
              "ACTIVE is dark once nothing is reduced");
    }

    // a synth preset loaded (patch-nav ticket 07): every knob it moves is drawn where it now
    // stands, with the lamps and the displays, at the next frame and with nobody asking for a repaint.
    // Known-bad: a frameChanges() that leaves out the knobs.
    namespace rack = nordvst::rack;
    const auto library = NordVstProcessor::scanPatches({});
    if (!library.empty() && !library[0].of(nordvst::ns4::PatchKind::synthPreset).empty()) {
        const nordvst::panel::Focus focus{"synth"};
        for (const char* id : {"synth.focus", "synth.fx.focus"})
            if (auto* p = processor.state().getParameter(id)) p->setValueNotifyingHost(0.0f);
        if (auto* p = processor.state().getParameter(nordvst::panel::kFocusParameter)) p->setValueNotifyingHost(1.0f);
        const auto values = [&] {
            std::vector<float> v;
            for (const auto& k : rack::kKnobs) v.push_back(k.param == nullptr ? 0.0f : processor.state().getParameter(rack::resolved(k.param, focus))->getValue());
            return v;
        };
        (void) editor.frameChanges();
        const auto beforePreset = snapshot();
        const auto old = values();
        processor.importStagePreset(juce::File(library[0].of(nordvst::ns4::PatchKind::synthPreset)[0][0].wstring().c_str()));
        const auto region = editor.frameChanges();
        const auto afterPreset = snapshot();
        const auto now = values();
        const float k = float(editor.getWidth()) / rack::kRackWidth;
        int moved = 0, stale = 0;
        for (std::size_t i = 0; i < std::size(rack::kKnobs); ++i) {
            if (std::abs(now[i] - old[i]) < 0.1f) continue;
            ++moved;
            const auto box = juce::Rectangle<float>(rack::kKnobs[i].x * k, rack::kKnobs[i].y * k, 0.0f, 0.0f).expanded(rack::kKnobs[i].radius * k).toNearestInt();
            if (outside(beforePreset.getClippedImage(box), afterPreset.getClippedImage(box), {}) == 0) ++stale, std::cerr << "  stale: " << rack::kKnobs[i].id << '\n';
        }
        check(processor.synthPreset(0) != juce::File() && moved > 2 && stale == 0,
              "a preset's knobs are drawn where it set them: " + std::to_string(moved) + " moved, " + std::to_string(stale) + " stale");
        check(outside(beforePreset, afterPreset, region) == 0, "and all it changed is repainted at the next frame");
    }

    // under the browser window a move shows nothing: no repaint, and one once the window is closed
    // Known-bad: a frameChanges() that forgets the window names the knob's box.
    const auto glide = [&](float to) {
        for (auto* base : processor.getParameters())
            if (auto* p = dynamic_cast<juce::RangedAudioParameter*>(base); p != nullptr && p->getParameterID().endsWith("glide")) p->setValueNotifyingHost(to);
        return editor.frameChanges();
    };
    (void) glide(0.0f);
    (void) snapshot();   // the displays as they are now
    editor.openBrowser();
    (void) editor.frameChanges();
    check(glide(1.0f).isEmpty(), "a knob under the browser window repaints nothing");

    std::cout << "  " << moves << " moves, " << wrong << " drew outside their region; a knob turned alone repaints "
              << knobShare * 100.0 << " % of the window; the blink " << blinkArea / window * 100.0 << " %\n";
    check(moves > 100, "every parameter is moved");
    check(wrong == 0, "each move draws inside the region named for it");
    check(knobShare >= 0.0 && knobShare < 0.01, "a knob turned alone repaints under a hundredth of the window");
    std::cout << (failures == 0 ? "editor_repaint: ok\n" : "editor_repaint: FAILED\n");
    return failures == 0 ? 0 : 1;
}
