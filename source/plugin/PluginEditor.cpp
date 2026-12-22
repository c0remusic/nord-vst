#include "PluginEditor.h"

#include "PanelBridge.h"
#include "PanelGesture.h"
#include "RackGesture.h"
#include "SoundInit.h"
#include "nsmp/category.hpp"
#include "RackLayout.h"
#include "nordvst_build_info.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <utility>

#if defined(NORDVST_RACK_EMBEDDED)
#include "RackAssets.h"
#endif

namespace {

using namespace nordvst::panel;
namespace rack = nordvst::rack;
namespace menu = nordvst::menu;
namespace oled = nordvst::oled;
namespace places = nordvst::places;

constexpr float kDefaultWidthPx = 1400.0f;
// Rack pixels of mouse travel that sweep a knob or a fader end to end (about a knob's
// height and a half at the rack's scale); a tenth of that with Shift.
constexpr float kDragTravelPx = 300.0f;
// Rack pixels of travel per step of an encoder that steps (PIANO SELECT, PROGRAM).
constexpr float kStepTravelPx = 40.0f;
// The title of the message the Standalone puts up while its audio is stopped.
constexpr const char* kAudioTitle = "AUDIO";

// The sign getMouseCursor() shows, 22 px across.
juce::MouseCursor noEntrySign() {
    constexpr float size = 22.0f, scale = 2.0f;
    juce::Image image(juce::Image::ARGB, int(size * scale), int(size * scale), true);
    juce::Graphics g(image);
    g.addTransform(juce::AffineTransform::scale(scale));
    juce::Path sign;
    const auto ring = juce::Rectangle<float>(size, size).reduced(3.5f);
    sign.addEllipse(ring);
    const float r = ring.getWidth() / 2 * std::sqrt(0.5f);
    sign.startNewSubPath(size / 2 - r, size / 2 - r);
    sign.lineTo(size / 2 + r, size / 2 + r);
    g.setColour(juce::Colours::white);   // an edge that shows on the dark parts
    g.strokePath(sign, juce::PathStrokeType(5.0f));
    g.setColour(juce::Colours::black);
    g.strokePath(sign, juce::PathStrokeType(2.5f));
    return juce::MouseCursor(juce::ScaledImage(image, scale), juce::Point<float>(size / 2, size / 2).toInt());
}

// The row of category `name` in the list a program is stored under; -1 for none.
int categoryRow(std::string_view name) {
    const auto& all = nordvst::category::kProgramCategories;
    const auto at = std::find_if(all.begin(), all.end(), [&](const auto& c) { return c.name.text == name; });
    return at == all.end() ? -1 : int(at - all.begin());
}

// `content/rack/`, found upwards from the executable as the skin was.
juce::File rackDirectory() {
    auto dir = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
    for (int i = 0; i < 8 && dir.exists(); ++i) {
        dir = dir.getParentDirectory();
        const auto candidate = dir.getChildFile("content").getChildFile("rack");
        if (candidate.isDirectory()) return candidate;
    }
    return {};
}

// One of the rack's images: built into the plugin when the build had them, else from
// content/rack/ found upwards from the executable.
juce::Image rackImage(const char* file) {
#if defined(NORDVST_RACK_EMBEDDED)
    int size = 0;
    if (const char* data = RackAssets::getNamedResource(
            juce::String(file).replaceCharacter('.', '_').replaceCharacter('-', '_').toRawUTF8(), size))
        return juce::ImageFileFormat::loadFrom(data, std::size_t(size));
#endif
    static const juce::File dir = rackDirectory();
    return dir.isDirectory() ? juce::ImageFileFormat::loadFrom(dir.getChildFile(file)) : juce::Image();
}

// What the head of each of `files`, sounds, says: its group, and what INFO shows.
struct SoundHeads {
    std::vector<juce::String> groups;
    std::vector<oled::SoundFacts> facts;
};
template <typename Name>
SoundHeads soundHeads(const juce::Array<juce::File>& files, Name name) {
    SoundHeads h;
    for (const auto& f : files) {
        const auto bytes = NordVstProcessor::fileHead(f);
        const auto cbin = nordvst::nsmp::parseCbin(bytes);
        h.groups.emplace_back(std::string(name(bytes)));
        h.facts.push_back({cbin.ok ? oled::versionText(cbin.version) : "-", oled::sizeText(f.getSize())});
    }
    return h;
}

// A sample's: its Nord category and sub-category.
std::string sampleGroup(nordvst::nsmp::Bytes bytes) {
    namespace cat = nordvst::category;
    const auto code = cat::sampleCode(bytes);
    const auto n = code ? cat::sampleName(code->first, code->second) : std::string();
    return n.empty() ? "Undefined" : n;
}

// A piano's: its piano type.
std::string pianoGroup(nordvst::nsmp::Bytes bytes) {
    namespace cat = nordvst::category;
    return cat::kPianoTypes[cat::pianoType(cat::pianoFamily(bytes))].text;
}

}  // namespace

float nordvst::panel::pressedValue(const juce::RangedAudioParameter& param, const Gesture& g) {
    if (g.action == Action::toggle) return param.getValue() > 0.5f ? 0.0f : 1.0f;
    const auto* list = dynamic_cast<const juce::AudioParameterChoice*>(&param);
    if (list == nullptr) return param.getValue();
    const int index = g.action == Action::pick ? g.option
                                               : stepped(list->getIndex(), list->choices.size(), g.step, g.wrap);
    return list->convertTo0to1(float(index));
}

NordVstEditor::NordVstEditor(NordVstProcessor& processor)
    : AudioProcessorEditor(&processor),
      standalone_(processor.wrapperType == juce::AudioProcessor::wrapperType_Standalone),
      processor_(processor),
      browser_(juce::Colour::fromRGB(kInkLight.r, kInkLight.g, kInkLight.b)) {
    held_.fill(-1);
    setWantsKeyboardFocus(standalone_);
    for (const auto& spec : kParameters) {
        auto* v = processor_.state().getRawParameterValue(spec.id);
        rawById_[spec.id] = v;
        polled_.push_back(v);
    }
    drawn_.assign(polled_.size(), std::numeric_limits<float>::quiet_NaN());   // the first frame paints
    section_ = focus().fx;
    followShown_ = NordVstProcessor::followsFx();
    noEntry_ = noEntrySign();
    addChildComponent(browser_);
    browser_.onOpen = [this](int index, bool shift) {
        if (const auto& item = items_[std::size_t(index)]; item.index >= 0) open(item.walk, item.index, shift);
        refreshBrowser();
    };
    browser_.onStar = [this](int item) { toggleStar(item); };
    browser_.onPlace = [this](int place) {
        apply(places::choose(place, focus()));
        // to its tab, unless the one open loads on it already
        if (placeOf(browsing_) != place) browsing_ = places::kPlaces[place].piano ? Walk::pianos : synthTab_;
        showBrowser();
    };
    browser_.onLamp = [this](int place) {
        apply(places::toggled(place, values(), focus()));
        refreshBrowser();
    };
    browser_.onTab = [this](int tab) {
        starred_ = tab == oled::kFavouritesTab;
        if (!starred_) browsing_ = kTabWalks[std::size_t(tab)];
        showBrowser();
    };
    browser_.onGroup = [this](int group) {
        if (starred_) browsing_ = kTabWalks[std::size_t(group)];
        refreshBrowser();
    };
    browser_.onFolder = [this] {
        processor_.patchFolder().createDirectory();
        processor_.patchFolder().startAsProcess();   // Explorer, on Windows
    };
    browser_.onHover = [this](juce::Rectangle<int> part) { hoverTip_.standOff(part + browser_.getPosition(), false); };
    browser_.onTyping = [this] { releaseKeys(); };   // keyStateChanged() hears no more of them
    browser_.onClose = [this] {
        browser_.setVisible(false);
        listPrograms();   // a patch dropped in the patch folder while the window was open
        repaint();
    };
    processor_.patchFolder().createDirectory();   // there for the user to drop patches in
    auto read = std::make_shared<Library>();
    libraryReader_.request(
        [this, read, folder = processor_.patchFolder()] { *read = readLibrary(folder, [this] { return libraryReader_.overtaken(); }); },
        [this, read] {
            if (!library_) library_ = std::move(*read);   // library() has not been asked for it meanwhile
            repaint();   // the program's address
        });
    listSounds();
    const juce::SharedResourcePointer<nordvst::RackImages> images;   // each instance keeps them (PluginProcessor.h)
    background_ = images->get(rack::kBackground, rackImage);
    for (const auto& s : rack::kSprites) sprites_[s.name] = images->get(s.file, rackImage);
    setResizable(true, true);
    const double aspect = double(rack::kRackWidth) / double(rack::kRackHeight);
    getConstrainer()->setFixedAspectRatio(aspect);
    applyScale();
    // what played before the window opened is not on the ladders, nor on ACTIVE
    for (int i = 0; i < NordVstProcessor::kMeteredLayers; ++i) {
        (void)processor_.takeLayerPeak(i);
        (void)processor_.takeLayerReduction(i);
    }
    // Paced by the display, not a 30 Hz timer, at most kFrameHz: automation and program changes
    // move in step with the screen, and a 144 Hz screen does not paint five times what 30 Hz did.
    vblank_ = juce::VBlankAttachment(this, [this](double seconds) {
        if (seconds - lastFrame_ < 1.0 / kFrameHz) return;
        lastFrame_ = seconds;
        onFrame();
    });
}

void NordVstEditor::listSounds() {
    samples_ = NordVstProcessor::availableSamples();
    pianos_ = NordVstProcessor::availablePianos();
    sampleNames_.clear(), pianoNames_.clear();
    sampleGroups_.clear(), sampleFacts_.clear(), pianoGroups_.clear(), pianoFacts_.clear(), pianoTypes_.clear();   // until the heads are read again
    for (const auto& f : samples_) sampleNames_.add(f.getFileNameWithoutExtension());
    for (const auto& f : pianos_) pianoNames_.add(f.getFileNameWithoutExtension());
    listed_.reset();
    starsShown_ = 0;
    auto heads = std::make_shared<std::pair<SoundHeads, SoundHeads>>();
    heads_.request(
        [heads, samples = samples_, pianos = pianos_] {
            *heads = {soundHeads(samples, sampleGroup), soundHeads(pianos, pianoGroup)};
        },
        [this, heads] {
            sampleGroups_ = std::move(heads->first.groups), sampleFacts_ = std::move(heads->first.facts);
            pianoGroups_ = std::move(heads->second.groups), pianoFacts_ = std::move(heads->second.facts);
            const auto& types = nordvst::category::kPianoTypes;
            for (const auto& g : pianoGroups_)
                pianoTypes_.push_back(int(std::find_if(std::begin(types), std::end(types), [&](const auto& t) { return g == t.text; }) - std::begin(types)));
            sampleTree_ = browserGroups(Walk::samples);
            listed_.reset();
            repaint();   // SAMPLE LIBRARY's category
            if (browser_.isVisible() && !patchKind(browsing_)) showBrowser();
        });
}

void NordVstEditor::onFrame() {
    // The Standalone's window opens without giving the panel the keyboard.
    // Only while this window has it, so the audio settings dialog keeps its own.
    if (auto* peer = getPeer(); standalone_ && peer != nullptr && peer->isFocused()
                                && !hasKeyboardFocus(true))
        grabKeyboardFocus();
    for (const auto& r : frameChanges()) repaint(r);
    endPanic();
    if (const bool lit = rack::litMorphs(values()) != 0; !storing_ && lit != (page_ == Page::morph)) showPage(lit ? Page::morph : Page::none);   // the host moved a key
    if (browser_.isVisible()) refreshBrowser();   // the host or the panel moved a layer
    // a button or a lamp held down long enough (a SYNTH layer's button flips its ON), once a press
    const auto hold = [this](const auto& part) {
        if (const auto page = rack::heldPage(part); page.empty() || !storing_) {   // held during a STORE, SPLIT is only pressed
            apply(rack::hold(part, values(), focus()));
            if (!page.empty()) showPage(pageNamed(page));
        }
    };
    if (!holdDone_ && juce::Time::getMillisecondCounter() - pressedAt_ >= juce::uint32(rack::kHoldMs)) {
        holdDone_ = true;
        if (pressed_ != nullptr) hold(*pressed_);
        if (pressedLamp_ != nullptr) hold(*pressedLamp_);
    }
}

void NordVstEditor::endPanic() {
    const auto now = juce::Time::getMillisecondCounter();
    if (raw("plugin.panic") <= 0.5f) panicAt_ = now;
    else if (now - panicAt_ >= kPanicMs) apply({{"plugin.panic", 0.0f}});
}

bool NordVstEditor::takeFollow() {
    if (NordVstProcessor::followsFx() == followShown_) return false;
    followShown_ = !followShown_;
    section_ = focus().fx;
    return true;
}

juce::RectangleList<int> NordVstEditor::frameChanges() {
    bool moved = false;
    for (std::size_t i = 0; i < drawn_.size(); ++i) {
        const float now = polled_[i] != nullptr ? polled_[i]->load() : 0.0f;
        moved = moved || now != drawn_[i];
        drawn_[i] = now;
    }
    if (standalone_) {
        const auto blocks = processor_.blocksRendered();
        const auto now = juce::Time::getMillisecondCounter();
        if (blocks != lastBlocks_) lastBlockAt_ = now;
        lastBlocks_ = blocks;
        const bool running = now - lastBlockAt_ < kAudioStoppedMs;
        if (running != audioRunning_) {
            audioRunning_ = running;
            if (!running) say(kAudioTitle, "Audio stopped: no output is playing. Choose one in Options, Audio settings.", 0);
            else if (message_ && message_->title == kAudioTitle) message_.reset();
            moved = true;
        }
    }
    if (message_ && message_->until != 0 && juce::Time::getMillisecondCounter() >= message_->until) {
        message_.reset();
        moved = true;
    }
    if (keptUntil_ != 0 && juce::Time::getMillisecondCounter() >= keptUntil_) {
        keptUntil_ = 0;
        moved = true;
    }
    if (hint_ && juce::Time::getMillisecondCounter() >= hintUntil_) {
        hint_.reset();
        moved = true;
    }
    const auto piano = processor_.pianoName();   // it can change with no parameter
    moved = moved || piano != pianoShown_;
    pianoShown_ = piano;
    if (const bool edited = processor_.edited(); std::exchange(editedShown_, edited) != edited) moved = true;
    if (takeFollow()) moved = true;
    if (page_ == Page::clock) {
        const std::pair clock{processor_.hostTempo(), processor_.clockBeat()};
        moved = moved || clock != clockShown_;
        clockShown_ = clock;
    }
    // a section's focused layer's lamp blinks while another of its layers is on: each half is a change shown()
    // sees (lit() reads Focus::blinkDark), so only that lamp's box repaints
    const bool dark = juce::Time::getMillisecondCounter() / kBlinkHalfMs % 2 != 0;
    if (dark != blinkDark_) {
        moved = moved || rack::blinking(values());
        blinkDark_ = dark;
    }
    juce::RectangleList<int> region;
    // a drawn image can bleed a pixel past its float box: two of margin
    const auto add = [&](juce::Rectangle<float> r) {
        const auto box = r.getSmallestIntegerContainer().expanded(2);
        // under the browser window nothing shows, and closing it repaints everything
        if (!r.isEmpty() && !(browser_.isVisible() && browser_.getBounds().contains(box))) region.add(box);
    };
    const auto metersNow = juce::Time::getMillisecondCounter();
    const float since = float(metersNow - metersAt_) * 0.001f;
    metersAt_ = metersNow;
    static_assert(std::size(rack::kLadders) == NordVstProcessor::kMeteredLayers);
    for (std::size_t i = 0; i < meters_.size(); ++i) {
        const auto& ladder = rack::kLadders[i];
        auto& meter = meters_[i];
        meter.db = rack::ladderFall(meter.db, processor_.takeLayerPeak(int(i)), since);
        const int was = std::exchange(meter.lit, rack::ladderLit(meter.db, ladder.count, meter.lit));
        // the segments between the two counts: one column, one box
        if (const int from = std::min(was, meter.lit), to = std::max(was, meter.lit) - 1; from <= to)
            add(spriteBox("segment", ladder.x[from], ladder.y[from])
                    .getUnion(spriteBox("segment", ladder.x[to], ladder.y[to])));
    }
    // COMP's ACTIVE is the audio's too: a change shown() sees, as the blink's
    for (std::size_t i = 0; i < reducedAt_.size(); ++i)
        if (processor_.takeLayerReduction(int(i)) >= rack::kCompActiveReduction) reducedAt_[i] = metersNow;
    const bool reduces = metersNow - reducedAt_[std::size_t(processor_.fxFocusedLayer())] < rack::kCompActiveHoldMs;
    moved = moved || reduces != compActive_;
    compActive_ = reduces;
    const auto addLamp = [&](std::size_t i) { add(spriteBox(rack::kLamps[i].sprite, rack::kLamps[i].x, rack::kLamps[i].y)); };
    for (const auto& [i, id] : shown_.morphs)
        if (const int level = lampLevel(processor_.morph(id).glow()); std::exchange(shown_.lamps[i], level) != level) addLamp(i);
    if (!moved) return region;
    auto now = shown();
    if (shown_.knobs.empty()) {
        region.add(getLocalBounds());   // nothing compared yet
    } else {
        for (std::size_t i = 0; i < std::size(rack::kArrows); ++i)
            if (now.arrows[i] != shown_.arrows[i]) {
                const auto& a = rack::kArrows[i];
                add(spriteBox(a.side < 0 ? "arrow_left" : "arrow_right", a.x, a.y));
            }
        for (std::size_t i = 0; i < std::size(rack::kLamps); ++i)
            if (now.lamps[i] != shown_.lamps[i]) addLamp(i);
        for (std::size_t i = 0; i < std::size(rack::kKnobs); ++i)
            if (now.knobs[i] != shown_.knobs[i]) add(knobBox(rack::kKnobs[i]));
        for (std::size_t i = 0; i < std::size(rack::kFaders); ++i)
            if (now.faders[i] != shown_.faders[i]) {
                add(faderBox(rack::kFaders[i], shown_.faders[i]));
                add(faderBox(rack::kFaders[i], now.faders[i]));
            }
        for (std::size_t i = 0; i < pictures_.size(); ++i)
            if (const auto& glass = rack::kScreens[i]; !(screen(i) == pictures_[i].dots))
                add(fromRack(glass.x0, glass.y0, glass.x1, glass.y1));
    }
    shown_ = std::move(now);
    return region;
}

NordVstEditor::Shown NordVstEditor::shown() const {
    const auto values = this->values();
    const auto layer = focus();
    const auto level = [&](const char* param) {
        const auto p = rack::resolved(param, layer);
        return p.empty() ? 0.0f : raw(p);
    };
    Shown s;
    for (const auto& arrow : rack::kArrows) s.arrows.push_back(rack::arrowLit(arrow, values, layer));
    for (const auto& lamp : rack::kLamps) {
        if (lamp.kind == rack::Lamp::morph) s.morphs.emplace_back(s.lamps.size(), rack::resolved(lamp.param, layer));
        s.lamps.push_back(lampLevel(rack::glow(lamp, values, layer)));
    }
    for (const auto& knob : rack::kKnobs)
        s.knobs.push_back(knob.param != nullptr ? int(std::lround(level(knob.param) * float(rack::kKnobFrames - 1)))
                                                : knob.frame);
    for (const auto& f : rack::kFaders) s.faders.push_back(rack::faderY(f, values, layer));
    return s;
}

juce::Rectangle<float> NordVstEditor::spriteBox(std::string_view sprite, float x, float y) const {
    const auto it = sprites_.find(sprite);
    if (it == sprites_.end() || !it->second.isValid()) return {};
    const float w = float(it->second.getWidth()), h = float(it->second.getHeight());
    return fromRack(x - w * 0.5f, y - h * 0.5f, x + w * 0.5f, y + h * 0.5f);
}

juce::Rectangle<float> NordVstEditor::knobBox(const rack::Knob& knob) const {
    const float half = rack::kKnobFrame * 0.5f;
    return fromRack(knob.x - half, knob.y - half, knob.x + half, knob.y + half);
}

juce::Rectangle<float> NordVstEditor::faderBox(const rack::Fader& f, float y) const {
    const auto it = sprites_.find("fader");
    if (it == sprites_.end() || !it->second.isValid()) return {};
    const float x0 = f.x - rack::kFaderAnchorX, y0 = y - rack::kFaderAnchorY;
    return fromRack(x0, y0, x0 + float(it->second.getWidth()), y0 + float(it->second.getHeight()));
}

float NordVstEditor::raw(std::string_view id) const {
    const auto it = rawById_.find(id);
    return it != rawById_.end() && it->second != nullptr ? it->second->load() : 0.0f;
}

rack::Values NordVstEditor::values() const {
    return [this](std::string_view id) { return raw(id); };
}

Focus NordVstEditor::focus() const {
    const auto chosen = [this](const char* id, std::span<const char* const> names) {
        const int i = int(raw(id) + 0.5f);
        return i >= 0 && i < int(names.size()) ? names[std::size_t(i)] : names[0];
    };
    Focus f{chosen(kFocusParameter, kFocusLayers), chosen(kSynthFocusParameter, kSynthLayers),
            chosen(kSynthFxFocusParameter, kSynthLayers), chosen(kPianoFocusParameter, kPianoLayers),
            chosen(kPianoFxFocusParameter, kPianoLayers)};
    f.follow = NordVstProcessor::followsFx();
    if (!f.follow) f.section = section_;
    f.split = processor_.split();
    f.pattern = processor_.keptPattern(f.synth[0] - 'a');
    f.blinkDark = blinkDark_;
    f.compActive = compActive_;
    const auto offers = processor_.pianoOffers();
    f.pianoTimbres = offers.timbres, f.pianoSoftRelease = offers.softRelease;
    f.glow = [this](const std::string& id) { return processor_.morph(id).glow(); };
    if (const int type = pianoType(pianoNames_.indexOf(processor_.pianoName())); type >= 0) f.pianoType = nordvst::pianotypes::kOptions[type];
    if (list_) f.list = kWalkNames[std::size_t(*list_)];
    f.page = kPageNames[std::size_t(page_)];
    return f;
}

std::optional<nordvst::panel::MorphSource> NordVstEditor::litMorph() const {
    const int lit = rack::litMorphs(values());
    if (page_ != Page::morph || lit == 0) return {};
    return nordvst::panel::MorphSource(std::countr_zero(unsigned(lit)));
}

std::optional<nordvst::panel::MorphSource> NordVstEditor::assigning(const juce::String& id) const {
    return processor_.morphable(id) ? litMorph() : std::nullopt;
}

float NordVstEditor::standing(const juce::RangedAudioParameter& knob, std::optional<nordvst::panel::MorphSource> source) const {
    return juce::jlimit(0.0f, 1.0f, knob.getValue() + (source ? processor_.morphDepth(*source, knob.paramID) : 0.0f));
}

void NordVstEditor::clearMorphs(int sources) {
    static_assert(std::size(rack::kMorphKeys) == nordvst::panel::kMorphSourceCount);
    juce::StringArray cleared;
    for (int i = 0; i < int(std::size(rack::kMorphKeys)); ++i)
        if (sources >> i & 1) {
            processor_.clearMorphs(nordvst::panel::MorphSource(i));
            cleared.add(rack::kMorphKeys[i].name);
        }
    say("CLEAR MORPH", cleared.isEmpty() ? juce::String("Light WHEEL, A.T. or CTRLPED first.") : cleared.joinIntoString(", "), kErrorMs);
}

void NordVstEditor::soundInit() {
    const auto f = focus();
    const int layer = f.synth[0] - 'a';
    const bool analog = rack::synthAnalog(values(), f);
    const bool fm = analog && int(raw(rack::resolved("synth.osc.type", f)) + 0.5f) == nordvst::synth::kTypeFm;
    const auto init = nordvst::panel::soundInit(layer, analog, fm);
    processor_.writeImported({&init});
    repaint();
    processor_.forgetPreset(layer);
    say("SOUND INIT", "Layer " + juce::String(nordvst::panel::ksynth_focus_options[layer]), kErrorMs);
}

void NordVstEditor::apply(const std::vector<rack::Edit>& edits) {
    processor_.keepPatterns();
    for (const auto& edit : edits) {
        auto* param = processor_.state().getParameter(edit.param);
        if (param == nullptr) continue;
        param->beginChangeGesture();
        param->setValueNotifyingHost(param->convertTo0to1(edit.raw));
        param->endChangeGesture();
        for (std::size_t s = 0; s < std::size(nordvst::panel::kLayerSections); ++s)
            if (edit.param == nordvst::panel::kLayerSections[s].focus) section_ = kFocusLayers[s];
    }
    if (!edits.empty()) repaint();
}

juce::Point<float> NordVstEditor::toRack(juce::Point<float> p) const {
    const float s = rack::kRackWidth / rackBounds_.getWidth();
    return {(p.x - rackBounds_.getX()) * s, (p.y - rackBounds_.getY()) * s};
}

juce::Rectangle<float> NordVstEditor::fromRack(float x0, float y0, float x1, float y1) const {
    const float s = rackBounds_.getWidth() / rack::kRackWidth;
    return {rackBounds_.getX() + x0 * s, rackBounds_.getY() + y0 * s, (x1 - x0) * s, (y1 - y0) * s};
}

void NordVstEditor::resized() {
    const auto b = getLocalBounds().toFloat();
    const float aspect = rack::kRackWidth / rack::kRackHeight;
    float w = b.getWidth(), h = w / aspect;
    if (h > b.getHeight()) {
        h = b.getHeight();
        w = h * aspect;
    }
    rackBounds_ = juce::Rectangle<float>(w, h).withCentre(b.getCentre());
    const float dot = dots("menu").getWidth() / float(oled::kWidth);   // the window's dots are the displays'
    browser_.setBounds(rackBounds_.withSizeKeepingCentre(dot * float(oled::kBrowserWidth), dot * float(oled::kBrowserHeight)).toNearestInt());
}

void NordVstEditor::paint(juce::Graphics& g) {
    g.fillAll(juce::Colour::fromRGB(24, 24, 26));
    if (!background_.isValid()) {
        g.setColour(juce::Colours::white);
        g.drawFittedText("The rack is not installed: run  py -3.13 -I tools/emit_rack.py --install",
                         getLocalBounds(), juce::Justification::centred, 2);
        return;
    }
    const auto s = shown();
    const float pixels = g.getInternalContext().getPhysicalPixelScaleFactor();
    const int bw = juce::roundToInt(rackBounds_.getWidth() * pixels), bh = juce::roundToInt(rackBounds_.getHeight() * pixels);
    if (scaledBackground_.getWidth() != bw || scaledBackground_.getHeight() != bh)
        scaledBackground_ = background_.rescaled(bw, bh, juce::Graphics::highResamplingQuality);
    g.drawImage(scaledBackground_, rackBounds_);
    // a sprite centred on a rack point, at the rack's scale
    const auto at = [&](std::string_view name, float x, float y) {
        if (const auto box = spriteBox(name, x, y); !box.isEmpty()) g.drawImage(sprites_.find(name)->second, box);
    };

    paintScreens(g);
    for (std::size_t i = 0; i < std::size(rack::kLadders); ++i)
        for (int j = 0; j < meters_[i].lit; ++j) at("segment", rack::kLadders[i].x[j], rack::kLadders[i].y[j]);
    for (std::size_t i = 0; i < std::size(rack::kArrows); ++i)
        if (const auto& arrow = rack::kArrows[i]; s.arrows[i]) at(arrow.side < 0 ? "arrow_left" : "arrow_right", arrow.x, arrow.y);
    for (std::size_t i = 0; i < std::size(rack::kLamps); ++i)
        if (s.lamps[i] > 0) {
            g.setOpacity(float(s.lamps[i]) / float(kLampFull));   // the sprite is the lamp lit, over the sheet's dark one
            at(rack::kLamps[i].sprite, rack::kLamps[i].x, rack::kLamps[i].y);
        }
    g.setOpacity(1.0f);
    if (const auto it = sprites_.find("knob"); it != sprites_.end() && it->second.isValid()) {
        const int side = rack::kKnobFrame;
        for (std::size_t i = 0; i < std::size(rack::kKnobs); ++i) {
            const int frame = s.knobs[i];
            const auto dest = knobBox(rack::kKnobs[i]);
            g.drawImage(it->second, int(dest.getX()), int(dest.getY()), int(dest.getWidth()), int(dest.getHeight()),
                        (frame % rack::kKnobColumns) * side, (frame / rack::kKnobColumns) * side, side, side);
        }
    }
    if (const auto it = sprites_.find("fader"); it != sprites_.end() && it->second.isValid())
        for (std::size_t i = 0; i < std::size(rack::kFaders); ++i)
            g.drawImage(it->second, faderBox(rack::kFaders[i], s.faders[i]));
    if (pressed_ != nullptr) {   // a button going down: its own picture, a little smaller and darker
        const auto r = fromRack(pressed_->x0, pressed_->y0, pressed_->x1, pressed_->y1);
        const auto src = juce::Rectangle<int>(int(pressed_->x0), int(pressed_->y0), int(pressed_->x1 - pressed_->x0),
                                              int(pressed_->y1 - pressed_->y0));
        const auto down = r.reduced(r.getWidth() * 0.01f, r.getHeight() * 0.0075f).translated(0.0f, r.getHeight() * 0.0075f);
        g.drawImage(background_.getClippedImage(src), down);
        g.setColour(juce::Colours::black.withAlpha(0.16f));
        g.fillRect(down);
    }
}

oled::Oled NordVstEditor::synthScreen() const {
    oled::SynthView v;
    v.value = values();
    v.focus = focus();
    // the section runs at F, which a host below 44.1 kHz does not reach (fx::RateMatch)
    v.sounds = processor_.synthSounds();
    if (const auto& error = processor_.waveBankError(); !error.empty())   // the loader's reason, shortened for the screen
        v.waveError = error.find("absent") != std::string::npos ? "no OS image" : "unsupported OS";
    v.w2Tables = &processor_.w2Tables();
    v.w2Fm = &processor_.w2Fm();
    v.sample = processor_.loadedName().toStdString();
    v.keepEdits = keptUntil_ != 0;
    if (v.keepEdits || rack::samplePage(v.value, v.focus)) {
        const int sample = listing(Walk::samples).current;
        if (const auto at = nordvst::ProgramBrowser::find(sampleTree_, sample)) {
            v.group = sampleTree_[at->first].name.toStdString();
            v.place = int(at->second) + 1;
            v.count = int(sampleTree_[at->first].items.size());
        } else {   // the heads are still being read, or no file of the library is loaded
            v.place = sample + 1;
            v.count = samples_.size();
        }
        if (sampleInfo_ && sample >= 0) {
            const auto facts = std::size_t(sample) < sampleFacts_.size() ? sampleFacts_[std::size_t(sample)] : oled::SoundFacts();
            v.version = facts.version, v.size = facts.size;
        }
    }
    return oled::synthScreen(v);
}

oled::Oled NordVstEditor::menuScreen() const {
    oled::MenuView v;
    if (message_) {
        v.messageTitle = message_->title.toStdString();
        const auto& lines = message_->lines;
        v.message.assign(lines.begin() + std::ptrdiff_t(message_->first),
                         lines.begin() + std::ptrdiff_t(std::min(lines.size(), message_->first + std::size_t(oled::kMessageLines))));
        return oled::menuScreen(v);
    }
    if (hint_) v.hintLabel = hint_->label, v.hintValue = hint_->value, v.hintSlider = hint_->slider;
    const auto shown = [](const juce::String& s) { return oled::shown(s.toStdString()); };
    const auto page = hint_ ? Page::none : page_;   // the knob that turns shows over a page, as over a list
    if (page == Page::split) return oled::splitScreen(splitView());
    if (page == Page::settings) return oled::settingsScreen(settingsView());
    if (page == Page::clock) {
        const double host = processor_.hostTempo();
        return oled::clockScreen({.bpm = int(std::lround(host > 0.0 ? host : nordvst::fx::kSlowestBpm + double(raw("clock.tempo")))), .external = host > 0.0,
                                  .beat = processor_.clockBeat(), .sync = int(raw("clock.kbs") + 0.5f)});
    }
    if (const auto lit = litMorph(); page == Page::morph && lit) return oled::morphScreen(rack::kMorphKeys[int(*lit)].name);
    if (page == Page::transpose) return oled::transposeScreen(int(raw("transp.value") + 0.5f) + nordvst::ns4::field("common.transposeValue").min);
    if (page == Page::storeAs) return oled::nameScreen(storing_->as);
    if (page == Page::storeCategory) return oled::categoryScreen(storing_->as.category);
    if (page == Page::bend) return oled::bendScreen(char(focus().synth[0] - 'a' + 'A'), int(raw(bendRange()) + 0.5f));
    if (page == Page::storeTo) {
        const auto& to = *storing_->to;
        return oled::placeScreen({nordvst::ns4::address({nordvst::ns4::PatchKind::program, to.bank, to.slot}),
                                  shown(processor_.programDirectory().getFileName()), shown(ownAt(to).getFileNameWithoutExtension()),
                                  storing_->as.name});
    }
    if (page == Page::pianoInfo) {
        const auto [pianos, piano] = listing(Walk::pianos);
        if (piano < 0) return oled::infoScreen({"PIANO INFO", "No piano loaded", {}});
        const bool read = std::size_t(piano) < pianoFacts_.size();
        const auto facts = read ? pianoFacts_[std::size_t(piano)] : oled::SoundFacts();
        return oled::infoScreen({"PIANO INFO", shown(pianos[piano].getFileNameWithoutExtension()),
                                 {{"Type", read ? pianoGroups_[std::size_t(piano)].toStdString() : "-"}, {"Version", facts.version}, {"Size", facts.size}}});
    }
    if (list_ && !hint_) {
        const auto [files, current] = listing();
        const auto w = walk();
        const auto& list = listed();
        const int at = menu::rowOf(list, current, picking_);
        const auto& groups = groupNames(w);
        v.listing = true;
        v.sort = sort_;
        v.title = oled::kBrowserTabs[std::size_t(tabOf(w))];
        if (const int place = placeOf(w); place >= 0) {
            if (!patchKind(w)) v.title += std::string(" ") + places::kPlaces[place].letter;
            v.layers = layerTabs(w);
            v.layer = places::kPlaces[place].layer;
        }
        if (current >= 0 && std::size_t(current) < groups.size()) v.category = groups[std::size_t(current)].toStdString();
        if (picking_) v.category = std::exchange(v.title, sort_ == menu::Sort::abc ? "Letter" : "Category");
        v.count = menu::rows(list, picking_);
        for (int r = 0; r < menu::kRows; ++r) {
            const int i = menu::itemAt(r, at, v.count);
            if (i < 0) break;
            if (i == at) v.current = r;
            if (picking_) {
                v.rows[std::size_t(r)] = list.groups[std::size_t(i)].name;
                v.counts[std::size_t(r)] = std::to_string(list.groups[std::size_t(i)].count);
                continue;
            }
            const int file = menu::itemOf(list, i, false);
            const auto stem = shown(files[file].getFileNameWithoutExtension());
            const auto kind = patchKind(w);
            v.rows[std::size_t(r)] = kind ? library().of(*kind).address(file) + " " + stem : stem;
        }
        return oled::menuScreen(v);
    }
    if (!library_) {   // the places are still being read (libraryReader_)
        if (const auto loaded = processor_.programFile(); loaded != juce::File())
            v.address = "...", v.name = shown(loaded.getFileNameWithoutExtension());
    } else if (const auto [files, current] = listing(Walk::programs); current >= 0) {
        v.address = programs().address(current);
        v.name = shown(files[current].getFileNameWithoutExtension());
    }
    v.edited = processor_.edited();
    v.to = places::chosen(focus());
    for (int i = 0; i < places::kCount; ++i) v.places[std::size_t(i)] = {soundOf(i), places::lit(i, values())};
    v.note = processor_.importNote().isNotEmpty();
    return oled::menuScreen(v);
}

oled::Oled NordVstEditor::screen(std::size_t i) const {
    return std::strcmp(rack::kScreens[i].id, "synth") == 0 ? synthScreen() : menuScreen();
}

juce::Rectangle<float> NordVstEditor::dots(std::string_view id) const {
    for (const auto& screen : rack::kScreens)
        if (id == screen.id) {
            const auto glass = fromRack(screen.x0, screen.y0, screen.x1, screen.y1);
            const float dot = std::min(glass.getWidth() / float(oled::kWidth + 4), glass.getHeight() / float(oled::kHeight + 2));
            return glass.withSizeKeepingCentre(dot * float(oled::kWidth), dot * float(oled::kHeight));
        }
    return {};
}

void NordVstEditor::paintScreens(juce::Graphics& g) {
    const auto ink = juce::Colour::fromRGB(kInkLight.r, kInkLight.g, kInkLight.b);
    for (std::size_t i = 0; i < pictures_.size(); ++i)
        if (const auto box = dots(rack::kScreens[i].id); g.clipRegionIntersects(box.getSmallestIntegerContainer()))
            pictures_[i].draw(g, screen(i), box, ink);
}

NordVstEditor::MenuParts NordVstEditor::menuParts() const {
    const auto b = oled::menuBoxes(list_.has_value(), list_ ? int(layerTabs(*list_).size()) : 0, places::chosen(focus()), processor_.importNote().isNotEmpty());
    const auto screen = dots("menu");
    const auto at = [&](const oled::Box& r) { return nordvst::placed(r, screen, oled::kWidth); };
    if (page_ != Page::none) {
        MenuParts m;
        m.list = at(b.list);
        if (page_ == Page::split) {
            const auto& s = oled::kSplitBoxes;
            m.up = at(s.up), m.down = at(s.down);
            for (std::size_t k = 0; k < 3; ++k) m.points[k] = at(s.points[k]), m.notes[k] = at(s.notes[k]), m.fades[k] = at(s.fades[k]);
        }
        if (page_ == Page::clock) {
            const auto c = oled::clockBoxes(processor_.hostTempo() > 0.0);
            m.number = at(c.tempo), m.back = at(c.back), m.on = at(c.on), m.tap = at(c.tap), m.sync = at(c.sync);
        }
        if (page_ == Page::transpose) {
            const auto c = oled::clockBoxes(false);
            m.number = at(c.tempo), m.back = at(c.back), m.on = at(c.on);
        }
        const auto& s = oled::kStoreBoxes;
        if (page_ == Page::storeAs) {
            for (std::size_t i = 0; i < m.letters.size(); ++i) m.letters[i] = at(oled::letterBox(int(i)));
            m.letterCase = at(s.letters), m.category = at(s.category), m.erase = at(s.erase), m.insert = at(s.insert);
        }
        if (page_ == Page::storeCategory || page_ == Page::bend) {
            const auto list = oled::menuBoxes(true, 0, 0, false);
            m.up = at(list.up), m.down = at(list.down);
            for (std::size_t r = 0; r < m.rows.size(); ++r) m.rows[r] = at(list.rows[r]);
        }
        if (page_ == Page::storeTo) m.store = at(s.store), m.back = at(s.back), m.on = at(s.on), m.up = at(s.up), m.down = at(s.down);
        if (page_ == Page::settings) {
            const auto o = oled::settingsBoxes({settingsPage_, settingsRow_, {}, {}, confirming_});   // the boxes need no values
            m.back = at(o.back), m.on = at(o.on), m.less = at(o.less), m.more = at(o.more), m.reset = at(o.reset), m.no = at(o.no), m.yes = at(o.yes);
            if (confirming_) m.list = {};   // NO is the way out
            for (std::size_t r = 0; r < m.settings.size(); ++r) m.settings[r] = at(o.rows[r]);
        }
        return m;
    }
    MenuParts m;
    m.title = at(b.title), m.back = at(b.back), m.on = at(b.on), m.up = at(b.up), m.down = at(b.down);
    m.list = at(b.list), m.browse = at(b.browse), m.menu = at(b.menu), m.note = at(b.note);
    for (std::size_t i = 0; i < m.places.size(); ++i)
        m.places[i] = {at(b.places[i].row), at(b.places[i].lamp), at(b.places[i].back), at(b.places[i].on)};
    for (std::size_t i = 0; i < m.layers.size(); ++i) m.layers[i] = at(b.layers[i]);
    for (std::size_t r = 0; r < m.rows.size(); ++r) m.rows[r] = at(b.rows[r]);
    for (std::size_t s = 0; s < m.sorts.size(); ++s) m.sorts[s] = at(b.sorts[s]);
    return m;
}

std::string NordVstEditor::layerTabs(Walk w) {
    std::string letters;
    if (!patchKind(w) || w == Walk::programs) return letters;
    const auto section = places::ofSection(w == Walk::pianoPresets);
    for (const int i : section) letters += places::kPlaces[i].letter;
    return letters;
}

std::optional<nordvst::ns4::PatchKind> NordVstEditor::patchKind(Walk w) {
    using nordvst::ns4::PatchKind;
    switch (w) {
    case Walk::programs: return PatchKind::program;
    case Walk::pianoPresets: return PatchKind::pianoPreset;
    case Walk::synthPresets: return PatchKind::synthPreset;
    case Walk::samples:
    case Walk::pianos: break;
    }
    return {};
}

int NordVstEditor::placeOf(Walk w) const {
    return w == Walk::programs ? -1 : places::target(w == Walk::pianos || w == Walk::pianoPresets, focus());
}

const juce::File& NordVstEditor::presetOf(int place) const {
    const auto& p = places::kPlaces[place];
    return p.piano ? processor_.pianoPreset(p.layer) : processor_.synthPreset(p.layer);
}

juce::String NordVstEditor::rawOf(int place) const {
    const auto& p = places::kPlaces[place];
    return p.piano ? processor_.pianoName(p.layer) : processor_.loadedName(p.layer);
}

Focus NordVstEditor::focusOn(int place) const {
    auto f = focus();
    f.synth = kSynthLayers[places::kPlaces[place].layer];
    return f;
}

NordVstEditor::Walk NordVstEditor::walkOf(int place) const {
    const auto& p = places::kPlaces[place];
    const bool preset = presetOf(place) != juce::File();
    if (p.piano) return preset ? Walk::pianoPresets : Walk::pianos;
    return preset || rack::synthAnalog(values(), focusOn(place)) ? Walk::synthPresets : Walk::samples;
}

std::string NordVstEditor::soundOf(int place) const {
    if (const auto& preset = presetOf(place); preset != juce::File()) return oled::shown(preset.getFileNameWithoutExtension().toStdString());
    if (!places::kPlaces[place].piano)
        if (const auto f = focusOn(place); rack::synthAnalog(values(), f)) return oled::synth_screen::waveName(oled::synth_screen::selectedWave(values(), f), &processor_.w2Tables());
    return oled::shown(rawOf(place).toStdString());
}

void NordVstEditor::say(const juce::String& title, const juce::String& text, juce::uint32 forMs) {
    message_ = Message{title, oled::wrapped(oled::shown(text.toStdString())), 0,
                       forMs == 0 ? 0 : juce::Time::getMillisecondCounter() + forMs};
    repaint();
}

bool NordVstEditor::keyPressed(const juce::KeyPress& key) {
    if (storing_ && storeKey(key)) {
        hint_.reset();   // it would hide the name
        repaint();
        return true;
    }
    if (page_ == Page::morph && key == juce::KeyPress::escapeKey) {
        showPage(Page::none);
        return true;
    }
    if (!standalone_) return false;
    const auto c = juce::CharacterFunctions::toUpperCase(key.getTextCharacter());
    if (c == 'W' || c == 'X') {
        octave_ = juce::jlimit(0, 8, octave_ + (c == 'X' ? 1 : -1));
        if (!message_ || message_->until != 0)   // one that waits for a click stays
            say("KEYBOARD", "Octave " + juce::String(octave_), kOctaveMs);
        return true;
    }
    return c > 0 && c < 128 && std::strchr(kNoteKeys, int(c)) != nullptr;
}

bool NordVstEditor::keyStateChanged(bool) {
    if (!standalone_ || page_ == Page::storeAs) return false;   // its letters are the name's
    auto& keyboard = processor_.keyboard();
    bool used = false;
    for (std::size_t k = 0; k < held_.size(); ++k) {
        const bool down = juce::KeyPress::isKeyCurrentlyDown(kNoteKeys[k]);
        if (down == (held_[k] >= 0)) continue;
        used = true;
        if (down) {
            held_[k] = juce::jlimit(0, 127, octave_ * 12 + 12 + int(k));
            keyboard.noteOn(1, held_[k], 0.8f);
        } else {
            keyboard.noteOff(1, held_[k], 0.0f);
            held_[k] = -1;
        }
    }
    return used;
}

void NordVstEditor::focusOfChildComponentChanged(FocusChangeType) {
    if (!hasKeyboardFocus(true)) releaseKeys();   // the browser window hands the keys it does not use on
}

void NordVstEditor::releaseKeys() {
    for (auto& note : held_)
        if (note >= 0) {
            processor_.keyboard().noteOff(1, note, 0.0f);
            note = -1;
        }
}

nordvst::hover::Display NordVstEditor::displayAt(juce::Point<float> at) const {
    using D = nordvst::hover::Display;
    if (message_ || hint_) return D::none;   // over the parts
    const auto m = menuParts();   // the boxes of the page that is open: the others' are empty
    const auto any = [&](const auto& boxes) { return std::any_of(boxes.begin(), boxes.end(), [&](const auto& b) { return b.contains(at); }); };
    if (m.list.contains(at)) return page_ != Page::none || list_ ? D::exit : D::list;
    for (const auto& p : m.places) {
        if (p.lamp.contains(at)) return D::layerSquare;
        if (p.back.contains(at) || p.on.contains(at)) return D::layerArrows;
        if (p.row.contains(at)) return D::layer;
    }
    if (any(m.layers)) return D::listLayer;
    if (page_ == Page::settings) {
        if (m.back.contains(at) || m.on.contains(at)) return D::settingsPages;
        if (m.less.contains(at) || m.more.contains(at)) return D::settingsArrows;
        if (m.reset.contains(at)) return D::reset;
        if (m.no.contains(at)) return D::no;
        if (m.yes.contains(at)) return D::yes;
        for (std::size_t r = 0; r < m.settings.size(); ++r)
            if (m.settings[r].contains(at))
                return nordvst::settings::isFolder(settingsPage_, int(r)) ? D::settingsFolder : D::settingsRow;
        return D::none;
    }
    // the parts several pages have
    if (m.back.contains(at) || m.on.contains(at))
        return page_ == Page::clock ? D::tempoArrows : page_ == Page::transpose ? D::transposeArrows : page_ == Page::storeTo ? D::bankArrows : D::programArrows;
    if (m.up.contains(at) || m.down.contains(at))
        return page_ == Page::split ? D::splitArrows : page_ == Page::storeCategory ? D::categoryArrows : page_ == Page::storeTo ? D::slotArrows
             : page_ == Page::bend ? D::bendArrows : D::rowArrows;
    if (m.number.contains(at)) return page_ == Page::clock ? D::tempo : D::transpose;
    for (std::size_t r = 0; r < m.rows.size(); ++r)
        if (m.rows[r].contains(at))
            return page_ == Page::storeCategory ? D::categoryRow : page_ == Page::bend ? D::bendRow : int(r) < menu::rows(listed(), picking_) ? D::row : D::none;
    // one page's alone
    if (m.title.contains(at)) return D::program;
    if (m.browse.contains(at)) return D::browse;
    if (m.menu.contains(at)) return D::menu;
    if (m.note.contains(at)) return D::note;
    if (m.sorts[0].contains(at)) return D::sortNum;
    if (m.sorts[1].contains(at)) return D::sortAbc;
    if (m.sorts[2].contains(at)) return D::sortCat;
    if (any(m.points)) return D::splitPoint;
    if (any(m.notes)) return D::splitNote;
    if (any(m.fades)) return D::splitFade;
    if (m.tap.contains(at)) return D::tap;
    if (m.sync.contains(at)) return D::sync;
    if (m.letterCase.contains(at)) return D::letterCase;
    if (m.category.contains(at)) return D::category;
    if (m.erase.contains(at)) return D::erase;
    if (m.insert.contains(at)) return D::insert;
    if (any(m.letters)) return D::letter;
    return m.store.contains(at) ? D::store : D::none;
}

NordVstEditor::Hover NordVstEditor::hoverAt(juce::Point<float> at) const {
    namespace hover = nordvst::hover;
    Hover h;
    hover::Part part;
    if (const auto screen = dots("menu"); screen.contains(at)) {
        part.name = hover::nameOf(displayAt(at));
        h.part = screen.getSmallestIntegerContainer(), h.above = true;   // off the whole display, which is being read
    } else {
        const auto p = toRack(at);
        part = hover::partAt(p.x, p.y, values(), focus());
        h.part = fromRack(part.x0, part.y0, part.x1, part.y1).getSmallestIntegerContainer(), h.above = part.above;
    }
    if (const auto morph = processor_.morph(part.param); morph.any()) {
        h.text = juce::String::fromUTF8(hover::morphText(hover::textOf(part.control), part.param, values(), morph).c_str());
        h.live = true;
        return h;
    }
    const auto text = hover::textOf(part.name);
    h.text = juce::String::fromUTF8(text.data(), int(text.size()));
    h.unbuilt = hover::unbuilt(text);
    return h;
}

juce::String NordVstEditor::getTooltip() {
    const auto h = hoverAt(getMouseXYRelative().toFloat());
    hoverTip_.standOff(h.part, h.above);
    return hoverTip_.told(h.text, h.live);
}

// The hint leaves as the mouse comes for what it covers.
void NordVstEditor::mouseMove(const juce::MouseEvent& event) {
    if (!hint_ || !dots("menu").contains(event.position)) return;
    hint_.reset();
    repaint();
}

void NordVstEditor::mouseDown(const juce::MouseEvent& event) {
    pressedKnob_ = nullptr;
    hoverTip_.putAway();
    browser_.setTyping(false);
    if (std::exchange(keptUntil_, 0) != 0) repaint();   // what is pressed may show on its display
    if (dots("menu").contains(event.position)) {
        const auto at = event.position;
        if (message_) {   // the message's next page, or away
            message_->first += std::size_t(oled::kMessageLines);
            if (message_->first >= message_->lines.size()) message_.reset();
            repaint();
            return;
        }
        if (hint_) {   // it covers the parts a click would hit: away with it
            hint_.reset();
            repaint();
            return;
        }
        const auto m = menuParts();
        if (page_ != Page::none) {
            if (m.list.contains(at)) leavePage();
            else if (page_ == Page::split) splitDown(at);
            else if (page_ == Page::clock) clockDown(at);
            else if (page_ == Page::transpose) transposeDown(at);
            else if (page_ == Page::bend) bendDown(at);
            else if (page_ == Page::settings) settingsDown(at);
            else if (storing_) storeDown(at);
            return;
        }
        for (int i = 0; i < places::kCount; ++i) {
            const auto& p = m.places[std::size_t(i)];
            if (p.lamp.contains(at)) return apply(places::toggled(i, values(), focus()));
            if (p.back.contains(at)) return step(walkOf(i), -1);
            if (p.on.contains(at)) return step(walkOf(i), 1);
            if (!p.row.contains(at)) continue;
            if (i == places::chosen(focus())) return showList(walkOf(i));
            return apply(places::choose(i, focus()));
        }
        if (const auto layer = std::find_if(m.layers.begin(), m.layers.end(), [&](const auto& l) { return l.contains(at); }); layer != m.layers.end())
            return apply(places::choose(places::ofSection(walk() == Walk::pianoPresets)[std::size_t(layer - m.layers.begin())], focus()));
        if (m.back.contains(at))
            step(Walk::programs, -1);
        else if (m.on.contains(at))
            step(Walk::programs, 1);
        else if (m.title.contains(at))
            showList(Walk::programs);
        else if (m.list.contains(at)) {   // LIST; EXIT over one, and over its groups back to it
            if (picking_) showList(list_);
            else showList(list_ ? std::nullopt : std::optional(Walk::programs));
        } else if (m.browse.contains(at))
            openBrowser();
        else if (m.menu.contains(at)) {
            confirming_ = false;
            showPage(Page::settings);
        } else if (m.note.contains(at))
            say("NOTE", processor_.importNote(), 0);
        else if (m.up.contains(at))
            step(walk(), -1);
        else if (m.down.contains(at))
            step(walk(), 1);
        else if (const auto row = std::find_if(m.rows.begin(), m.rows.end(), [&](const auto& r) { return r.contains(at); });
                 row != m.rows.end()) {
            const auto& list = listed();
            const int i = menu::itemAt(int(row - m.rows.begin()), menu::rowOf(list, listing().current, picking_), menu::rows(list, picking_));
            if (i < 0) return;
            const int file = menu::itemOf(list, i, picking_);
            const bool keepEdits = event.mods.isShiftDown() && !picking_;   // Shift + a group is a click on it
            picking_ = false;   // a group picked: the list, at its first item
            open(walk(), file, keepEdits);
        } else if (const auto key = std::find_if(m.sorts.begin(), m.sorts.end(), [&](const auto& s) { return s.contains(at); });
                   key != m.sorts.end()) {
            const auto sort = menu::Sort(key - m.sorts.begin());
            picking_ = sort == sort_ && menu::grouped(sort) && !picking_;   // Abc or Cat again: its groups, or away
            sort_ = sort;
            repaint();
        }
        return;
    }
    hint_.reset();   // the last one's, over the page the PROGRAM dial may move
    const auto p = toRack(event.position);
    const auto target = rack::hit(p.x, p.y, values(), focus(), event.mods.isShiftDown());
    pressed_ = target.button;
    pressedLamp_ = target.part.kind == rack::PartKind::lamp ? &rack::kLamps[target.part.index] : nullptr;
    pressedAt_ = juce::Time::getMillisecondCounter();
    holdDone_ = pressed_ != nullptr && rack::wakes(*pressed_, values());
    if (!target.drag.empty()) grab(target.drag);
    // during a STORE the Stage 4's TAP/SET and TRANSP do nothing (OS v1.66, run 2026-12-16); PIANO INFO and MORPH ASSIGN
    // likewise, ASSUMED
    if (storing_ && ((target.command == rack::Command::page && pageNamed(target.page) != Page::storeAs) || target.command == rack::Command::morph)) return repaint();
    switch (target.command) {
    // PAGE and BANK move through the banks of what is walked; a raw sound's list has none. Over a
    // sorted list PAGE goes to the next category (manual p. 41), or letter
    case rack::Command::programPage:
        if (page_ == Page::settings) turnSettingsPage(target.step);
        else if (page_ == Page::storeTo) stepPlace(target.step * nordvst::ns4::kSlotsPerPage);
        else if (storing_) stepPage(target.step);   // a program opened would put the name away
        else if (list_ && menu::grouped(sort_)) stepList(target.step, true);
        else move(Move::page, target.step, walk());
        break;
    case rack::Command::programBank:
        if (page_ == Page::settings) turnSettingsPage(target.step);
        else if (page_ == Page::storeTo) stepPlace(target.step * nordvst::ns4::kSlotsPerBank);
        else if (!storing_) move(Move::bank, target.step, walk());
        break;
    case rack::Command::programStore: storing_ ? storeOn() : storeProgram(); break;
    case rack::Command::morph:   // the Stage 4 holds the key, or taps it twice (manual p. 39): a mouse has one click
        apply(target.edits);
        return showPage(rack::litMorphs(values()) != 0 ? Page::morph : Page::none);
    case rack::Command::clearMorph: clearMorphs(target.morphs); break;
    case rack::Command::soundInit: soundInit(); break;
    case rack::Command::page: {
        const auto page = pageNamed(target.page);
        if (page == Page::clock) pressTapSet();
        else if (page != Page::transpose) showPage(page_ == page ? Page::none : page);
        else if (raw("transp.on") <= 0.5f) showPage(page);   // the press turns it on
        else if (page_ == page) showPage(Page::none);        // or off
        break;
    }
    case rack::Command::splitMid: {
        auto split = processor_.split();
        split.point[1] = true;
        setSplit(split);
        break;
    }
    case rack::Command::delayTap: tapDelay(); break;
    case rack::Command::followFx: {
        auto global = NordVstProcessor::globalSettings();
        global.followFx = !global.followFx;
        NordVstProcessor::setGlobalSettings(global);
        takeFollow();
        break;
    }
    case rack::Command::sampleInfo: sampleInfo_ = !sampleInfo_; break;
    case rack::Command::pianoType: selectPianoType(target.pianoType); break;
    case rack::Command::list: {
        const auto w = Walk(std::find(kWalkNames.begin(), kWalkNames.end(), target.list) - kWalkNames.begin());
        showList(list_ && walk() == w ? std::nullopt : std::optional(w));
        break;
    }
    case rack::Command::pianoStep:
    case rack::Command::programStep:
    case rack::Command::sampleStep:
    case rack::Command::sampleGroup:
        stepping_ = target.command;
        stepped_ = 0;
        break;
    case rack::Command::none: break;
    }
    apply(target.edits);
    if (!target.edits.empty()) showHint(target.edits.front().param);   // OCTAVE SHIFT's, GLOBAL's
    repaint();
}

void NordVstEditor::mouseDrag(const juce::MouseEvent& event) {
    const float up = -float(event.getDistanceFromDragStartY()) * rack::kRackWidth / rackBounds_.getWidth();
    if (stepping_ != rack::Command::none) {
        const int steps = int(up / kStepTravelPx);
        const auto move = [this, shift = event.mods.isShiftDown()](int direction) {
            if (stepping_ == rack::Command::sampleStep) return stepSample(direction, false, shift);
            if (stepping_ == rack::Command::sampleGroup) return stepSample(direction, true, false);
            if (stepping_ == rack::Command::programStep && stepPage(direction)) return;
            step(stepping_ == rack::Command::pianoStep ? Walk::pianos : walk(), direction);
        };
        for (; stepped_ < steps; ++stepped_) move(1);
        for (; stepped_ > steps; --stepped_) move(-1);
        return;
    }
    if (dragging_ == nullptr) return;
    const float travel = event.mods.isShiftDown() ? kDragTravelPx / nordvst::panel::kFine : kDragTravelPx;
    turn(*dragging_, juce::jlimit(0.0f, 1.0f, dragStart_ + up / travel), dragMorph_);
}

void NordVstEditor::turn(juce::RangedAudioParameter& knob, float value, std::optional<nordvst::panel::MorphSource> source) {
    if (source) {
        const float gap = value - knob.getValue();   // back on the start, within half a step of 127: no Morph (manual p. 39)
        processor_.setMorphDepth(*source, knob.paramID, std::abs(gap) < 0.5f / 127.0f ? 0.0f : gap);
    } else
        knob.setValueNotifyingHost(value);
    showHint(knob.paramID.toStdString(), source);
    repaint();
}

void NordVstEditor::tellHost() { processor_.updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true)); }

void NordVstEditor::grab(const juce::String& id) {
    auto* param = processor_.state().getParameter(id);
    if (param == nullptr) return;
    dragMorph_ = assigning(id);
    if (!dragMorph_) param->beginChangeGesture();
    dragging_ = pressedKnob_ = param;
    dragStart_ = standing(*param, dragMorph_);
}

void NordVstEditor::pressTapSet() {
    showPage(Page::clock);
    tapTempo();   // the press that opens the page is the first tap
}

void NordVstEditor::tapTempo() {
    if (processor_.hostTempo() > 0.0) return;
    if (const auto ms = taps_.tap(juce::Time::getMillisecondCounterHiRes()))
        apply({{"clock.tempo", float(nordvst::fx::tappedBpm(*ms) - nordvst::fx::kSlowestBpm)}});
}

void NordVstEditor::tapDelay() {
    namespace law = nordvst::fx::delay_law;
    const auto ms = delayTaps_.tap(juce::Time::getMillisecondCounterHiRes());
    const auto v = ms ? law::tapped(*ms) : std::nullopt;
    if (!v) return;
    const auto tempo = rack::resolved("delay.tempo", focus());
    apply({{tempo, float(*v) / float(law::kMaxRate)}});
    processor_.delayTapped();
    showHint(tempo);
}

void NordVstEditor::stepTempo(int steps) {
    if (processor_.hostTempo() <= 0.0) stepChoice("clock.tempo", steps);
}

void NordVstEditor::stepChoice(const std::string& id, int steps) {
    apply({{id, float(std::clamp(int(raw(id) + 0.5f) + steps, 0, parameter(id)->optionCount - 1))}});
}

void NordVstEditor::bendDown(juce::Point<float> at) {
    const auto m = menuParts();
    const auto id = bendRange();
    if (m.up.contains(at)) stepChoice(id, -1);
    else if (m.down.contains(at)) stepChoice(id, 1);
    else
        for (int r = 0; r < menu::kRows; ++r)
            if (m.rows[std::size_t(r)].contains(at)) return apply({{id, float(menu::itemAt(r, int(raw(id) + 0.5f), parameter(id)->optionCount))}});
}

void NordVstEditor::clockDown(juce::Point<float> at) {
    const auto m = menuParts();
    if (m.back.contains(at)) stepTempo(-1);
    else if (m.on.contains(at)) stepTempo(1);
    else if (m.number.contains(at)) grab("clock.tempo");
    else if (m.tap.contains(at)) tapTempo();
    else if (m.sync.contains(at)) apply(rack::stepOn("clock.kbs", values()));
}

void NordVstEditor::transposeDown(juce::Point<float> at) {
    const auto m = menuParts();
    if (m.back.contains(at)) stepChoice("transp.value", -1);
    else if (m.on.contains(at)) stepChoice("transp.value", 1);
    else if (m.number.contains(at)) grab("transp.value");
}

void NordVstEditor::showHint(const std::string& param, std::optional<nordvst::panel::MorphSource> source) {
    if (auto hint = source ? rack::morphHint(param, values(), standing(*processor_.state().getParameter(param), source)) : rack::knobHint(param, values())) {
        hint_ = std::move(hint);
        hintUntil_ = juce::Time::getMillisecondCounter() + rack::kHintMs;
    }
}

void NordVstEditor::mouseUp(const juce::MouseEvent&) {
    if (dragging_ != nullptr) dragMorph_ ? tellHost() : dragging_->endChangeGesture();
    dragging_ = nullptr;
    stepping_ = rack::Command::none;
    pressedLamp_ = nullptr;
    if (pressed_ != nullptr) {
        pressed_ = nullptr;
        repaint();
    }
}

void NordVstEditor::mouseDoubleClick(const juce::MouseEvent&) {
    // JUCE sends it after the second release: the knob that press grabbed goes to its default,
    // in a gesture of its own; its Morph, back on its start
    if (pressedKnob_ == nullptr) return;
    const auto source = assigning(pressedKnob_->paramID);
    turnTo(*pressedKnob_, source ? pressedKnob_->getValue() : pressedKnob_->getDefaultValue(), source);
}

void NordVstEditor::turnTo(juce::RangedAudioParameter& knob, float value, std::optional<nordvst::panel::MorphSource> source) {
    if (!source) knob.beginChangeGesture();
    turn(knob, value, source);
    source ? tellHost() : knob.endChangeGesture();
}

void NordVstEditor::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) {
    const auto p = toRack(event.position);
    const auto id = rack::wheeled(p.x, p.y, values(), focus());
    auto* param = processor_.state().getParameter(id);
    if (param == nullptr) return AudioProcessorEditor::mouseWheelMove(event, wheel);
    if (dragging_ != nullptr || stepping_ != rack::Command::none) return;
    constexpr float notch = 120.0f * 0.5f / 256.0f;   // JUCE's deltaY for a notch of a Windows wheel
    // as JUCE's Slider reads it: macOS sends a Shift + wheel as a horizontal one
    const float delta = std::abs(wheel.deltaX) > std::abs(wheel.deltaY) ? -wheel.deltaX : wheel.deltaY;
    const float turned = (wheel.isReversed ? -delta : delta) / notch;
    const bool shift = event.mods.isShiftDown();
    const int count = parameter(id)->optionCount;
    if (count < 2) {
        const float steps = shift ? 1.0f : rack::kWheelSteps;
        const auto source = assigning(id);
        if (turned != 0.0f) turnTo(*param, juce::jlimit(0.0f, 1.0f, standing(*param, source) + turned * steps / 127.0f), source);
        return;
    }
    if (std::exchange(wheeled_, id) != id) options_ = 0.0f;   // a list
    options_ += turned * float(rack::wheelOptions(count, shift));
    const int whole = int(options_);
    if (whole == 0) return;
    options_ -= float(whole);
    stepChoice(id, whole);
    showHint(id);
}

juce::MouseCursor NordVstEditor::getMouseCursor() {
    if (dragging_ != nullptr || stepping_ != rack::Command::none) return juce::MouseCursor::NormalCursor;   // a knob dragged over one
    return hoverAt(getMouseXYRelative().toFloat()).unbuilt ? noEntry_ : juce::MouseCursor(juce::MouseCursor::NormalCursor);
}

void NordVstEditor::showList(std::optional<Walk> list) {
    list_ = list;
    picking_ = false;
    showPage(Page::none);   // a page would hide the list
}

NordVstEditor::Page NordVstEditor::pageNamed(std::string_view name) {
    return Page(std::find(kPageNames.begin(), kPageNames.end(), name) - kPageNames.begin());
}

void NordVstEditor::showPage(Page page) {
    if (page != Page::morph) apply(rack::lightMorph(0, values()));   // another page, or none, ends MORPH ASSIGN
    const bool had = storing_ || page_ == Page::morph;   // the keyboard
    page_ = page;
    message_.reset(), hint_.reset();   // either would hide the page
    repaint();
    const bool stores = page == Page::storeAs || page == Page::storeCategory || page == Page::storeTo;
    if (stores && !storing_) {
        // the loaded program's name and category to start from, as the fonts and a file's name have them
        const auto name = juce::File::createLegalFileName(juce::String(oled::plain(loadedTitle().toStdString()))).substring(0, int(oled::kNameLength)).trim();
        // the category from the file: the lists' is the last scan's
        storing_ = Storing{{name.toStdString(), categoryRow(NordVstProcessor::patchCategory(processor_.programFile()).toStdString()), name.length()}, {}};
    } else if (!stores)
        storing_.reset();
    const bool typed = stores || page == Page::morph;   // a name, or Escape
    if (typed && !had) {   // in a host too, which has the keyboard otherwise
        setWantsKeyboardFocus(true);
        if (isShowing()) grabKeyboardFocus();
    } else if (!typed && had) {
        setWantsKeyboardFocus(standalone_);
        if (!standalone_) giveAwayKeyboardFocus();
    }
    if (page == Page::storeAs) releaseKeys();   // keyStateChanged() hears no more of them
}

void NordVstEditor::leavePage() {
    if (page_ == Page::settings && std::exchange(confirming_, false)) return repaint();   // RESET's question: back to SYSTEM
    showPage(page_ == Page::storeCategory ? Page::storeAs : Page::none);
}

// --- the settings page (ticket 25) ---

oled::SettingsView NordVstEditor::settingsView() const {
    const auto global = NordVstProcessor::globalSettings();
    std::string folder;   // SYSTEM's alone: as its parent and itself, "Documents/Nord VST"
    if (settingsPage_ == nordvst::settings::Page::system) {
        const auto library = global.folder.empty() ? NordVstProcessor::documentsFolder() : juce::File(juce::String(global.folder));
        folder = oled::shown((library.getParentDirectory().getFileName() + "/" + library.getFileName()).toStdString());
    }
    return oled::settingsView(settingsPage_, settingsRow_, confirming_, processor_.projectSettings(), global, folder,
                              {"Nord VST " NORDVST_VERSION, "Build " NORDVST_COMMIT, "Stage 4 OS v1.66", "Wave 2 OS v1.24"});   // the firmwares ported (docs/references.md)
}

void NordVstEditor::settingsDown(juce::Point<float> at) {
    namespace s = nordvst::settings;
    const auto m = menuParts();
    if (confirming_) {
        if (m.no.contains(at)) return leavePage();
        if (!m.yes.contains(at)) return;
        confirming_ = false;
        const auto folder = NordVstProcessor::defaultPatchFolder();
        NordVstProcessor::setGlobalSettings({});
        processor_.setProjectSettings({});
        if (NordVstProcessor::defaultPatchFolder() != folder) useFolder();
        applyScale();
        return repaint();
    }
    if (m.back.contains(at)) return turnSettingsPage(-1);
    if (m.on.contains(at)) return turnSettingsPage(1);
    if (m.reset.contains(at)) {
        confirming_ = true;
        return repaint();
    }
    if (m.less.contains(at)) return stepSetting(-1);
    if (m.more.contains(at)) return stepSetting(1);
    for (int r = 0; r < s::rows(settingsPage_); ++r) {
        if (!m.settings[std::size_t(r)].contains(at)) continue;
        if (s::isFolder(settingsPage_, r)) return chooseFolder();
        settingsRow_ = r;
        return repaint();
    }
}

void NordVstEditor::turnSettingsPage(int direction) {
    namespace s = nordvst::settings;
    settingsPage_ = s::Page(stepped(int(settingsPage_), s::kPages, direction, false));
    settingsRow_ = 0;
    repaint();
}

void NordVstEditor::stepSetting(int direction) {
    namespace s = nordvst::settings;
    auto project = processor_.projectSettings();
    auto global = NordVstProcessor::globalSettings();
    if (!s::step(settingsPage_, settingsRow_, direction, project, global)) return;
    if (!(project == processor_.projectSettings())) {
        processor_.setProjectSettings(project);
        tellHost();   // the project changed
    }
    if (!(global == NordVstProcessor::globalSettings())) {
        NordVstProcessor::setGlobalSettings(global);
        applyScale();
    }
    repaint();
}

void NordVstEditor::chooseFolder() {
    folderChooser_ = std::make_unique<juce::FileChooser>("Sound folder", NordVstProcessor::defaultPatchFolder());
    folderChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                [this](const juce::FileChooser& chooser) {
                                    const auto folder = chooser.getResult();
                                    if (!folder.isDirectory()) return;
                                    auto global = NordVstProcessor::globalSettings();
                                    global.folder = folder.getFullPathName().toStdString();
                                    NordVstProcessor::setGlobalSettings(global);
                                    useFolder();
                                    repaint();
                                });
}

void NordVstEditor::useFolder() {
    listPrograms();
    listSounds();
}

void NordVstEditor::applyScale() {
    const auto& scales = nordvst::settings::kScales;
    const float width = kDefaultWidthPx * float(scales[std::size_t(NordVstProcessor::globalSettings().scale)]) / 100.0f;
    setSize(int(width), int(width * float(rack::kRackHeight) / float(rack::kRackWidth)));
}

bool NordVstEditor::stepPage(int direction) {
    switch (page_) {
    case Page::split: stepSplit(direction); return true;
    case Page::clock: stepTempo(direction); return true;   // manual p. 40
    case Page::transpose: stepChoice("transp.value", direction); return true;   // its Value Dial, likewise
    case Page::bend: stepChoice(bendRange(), direction); return true;
    case Page::storeAs: oled::moved(storing_->as, direction); break;
    case Page::storeCategory: {
        auto& row = storing_->as.category;
        row = menu::next(row, int(nordvst::category::kProgramCategories.size()), direction);
        break;
    }
    case Page::storeTo: stepPlace(direction); break;
    case Page::settings: stepSetting(direction); return true;
    case Page::none:
    case Page::morph:
    case Page::pianoInfo: return false;
    }
    repaint();
    return true;
}

void NordVstEditor::stepPlace(int slots) {
    constexpr int kSlots = nordvst::ns4::kProgramBanks * nordvst::ns4::kSlotsPerBank;
    auto& to = *storing_->to;
    const int at = stepped(to.bank * nordvst::ns4::kSlotsPerBank + to.slot, kSlots, slots, true);
    to = {at / nordvst::ns4::kSlotsPerBank, at % nordvst::ns4::kSlotsPerBank};
    repaint();
}

void NordVstEditor::storeDown(juce::Point<float> at) {
    const auto m = menuParts();
    auto& as = storing_->as;
    if (m.letterCase.contains(at)) as.small = !as.small;
    else if (m.category.contains(at)) showPage(Page::storeCategory);
    else if (m.erase.contains(at)) oled::erased(as);
    else if (m.insert.contains(at)) oled::inserted(as);
    else if (m.store.contains(at)) storeOn();   // `as` may be gone
    else if (m.back.contains(at)) stepPlace(-nordvst::ns4::kSlotsPerBank);
    else if (m.on.contains(at)) stepPlace(nordvst::ns4::kSlotsPerBank);
    else if (m.up.contains(at)) stepPage(-1);
    else if (m.down.contains(at)) stepPage(1);
    else if (const auto key = std::find_if(m.letters.begin(), m.letters.end(), [&](const auto& l) { return l.contains(at); }); key != m.letters.end())
        oled::typed(as, oled::letterAt(int(key - m.letters.begin()), as.small));
    else if (const auto row = std::find_if(m.rows.begin(), m.rows.end(), [&](const auto& r) { return r.contains(at); }); row != m.rows.end()) {
        as.category = menu::itemAt(int(row - m.rows.begin()), as.category, int(nordvst::category::kProgramCategories.size()));
        leavePage();
    }
    repaint();
}

bool NordVstEditor::storeKey(const juce::KeyPress& key) {
    using juce::KeyPress;
    auto& as = storing_->as;
    if (key == KeyPress::escapeKey || (key == KeyPress::returnKey && page_ == Page::storeCategory)) {
        leavePage();
        return true;
    }
    if (key == KeyPress::returnKey) {
        storeOn();
        return true;
    }
    if (key == KeyPress::upKey && page_ != Page::storeAs) return stepPage(-1);
    if (key == KeyPress::downKey && page_ != Page::storeAs) return stepPage(1);
    if (page_ == Page::storeTo) {
        if (key != KeyPress::leftKey && key != KeyPress::rightKey) return false;   // the notes
        stepPlace(key == KeyPress::leftKey ? -nordvst::ns4::kSlotsPerBank : nordvst::ns4::kSlotsPerBank);
        return true;
    }
    if (page_ != Page::storeAs) return true;
    if (key == KeyPress::leftKey) oled::moved(as, -1);
    else if (key == KeyPress::rightKey) oled::moved(as, 1);
    else if (key == KeyPress::homeKey) as.cursor = 0;
    else if (key == KeyPress::endKey) as.cursor = int(as.name.size());
    else if (key == KeyPress::deleteKey) oled::erased(as);
    else if (key == KeyPress::backspaceKey) {
        if (as.cursor > 0) oled::moved(as, -1), oled::erased(as);
    } else if (const auto c = key.getTextCharacter(); c >= ' ') {
        // what the fonts have and a file's name may hold
        const juce::String typed(oled::plain(juce::String::charToString(c).toStdString()));
        if (juce::File::createLegalFileName(typed) == typed) oled::typed(as, char(typed[0]));
    }
    repaint();
    return true;
}

void NordVstEditor::storeOn() {
    namespace ns4 = nordvst::ns4;
    const auto name = juce::String(storing_->as.name).trim();
    if (name.isEmpty()) return;
    if (page_ != Page::storeTo) {
        if (!storing_->to) storing_->to = freePlace().value_or(ns4::Place{});
        return showPage(Page::storeTo);
    }
    if (storeAt(name, storing_->as.category, *storing_->to)) showPage(Page::none);
}

bool NordVstEditor::storeAt(const juce::String& name, int category, const nordvst::ns4::Place& at) {
    const auto there = ownAt(at), file = ownFile(name, there);
    if (!processor_.saveProgram(file, at, category >= 0 ? std::optional(nordvst::category::kProgramCategories[std::size_t(category)].code) : std::nullopt)) {
        say("NOT STORED", name, kErrorMs);
        return false;
    }
    // the one it replaces (manual p. 40) can be had back
    if (there != juce::File() && there != file) putAside(there);
    processor_.nameProgram(file);
    listPrograms();
    return true;
}

void NordVstEditor::setSplit(const nordvst::zones::Split& split) {
    processor_.setSplit(split);
    tellHost();
    repaint();   // the zone lamps follow too
}

void NordVstEditor::stepSplit(int direction) { setSplit(oled::splitStepped(splitView(), direction)); }

void NordVstEditor::splitDown(juce::Point<float> at) {
    const auto m = menuParts();
    if (m.up.contains(at)) return stepSplit(1);
    if (m.down.contains(at)) return stepSplit(-1);
    for (int k = 0; k < 3; ++k) {
        const auto i = std::size_t(k);
        if (m.points[i].contains(at)) {
            if (k == splitPoint_) {   // its soft button again: the point off, or on
                auto split = processor_.split();
                split.point[i] = !split.point[i];
                setSplit(split);
            }
            splitPoint_ = k;
            break;   // two soft buttons share a border
        }
        if (m.notes[i].contains(at)) splitPoint_ = k, splitFade_ = false;
        if (m.fades[i].contains(at)) splitPoint_ = k, splitFade_ = true;
    }
    repaint();
}

const std::vector<juce::String>& NordVstEditor::groupNames(Walk w) const {
    if (const auto kind = patchKind(w)) return library().of(*kind).groups;
    return w == Walk::samples ? sampleGroups_ : pianoGroups_;
}

const menu::Listed& NordVstEditor::listed() const {
    const auto w = walk();
    const auto [files, current] = listing(w);
    const auto kind = patchKind(w);
    const auto at = [&](int i) { return library().of(*kind).places[std::size_t(i)].source; };
    const auto source = !kind || files.isEmpty() ? 0 : at(std::max(current, 0));
    if (listed_ && listed_->walk == w && listed_->sort == sort_ && listed_->source == source) return listed_->list;
    const auto& groups = groupNames(w);
    std::vector<menu::Item> items;
    std::vector<int> file;   // of each item
    for (int i = 0; i < files.size(); ++i) {
        if (kind && at(i) != source) continue;
        items.push_back({oled::plain(files[i].getFileNameWithoutExtension().toStdString()),
                         std::size_t(i) < groups.size() ? groups[std::size_t(i)].toStdString() : std::string()});
        file.push_back(i);
    }
    auto list = menu::listed(items, sort_);
    for (auto& i : list.order) i = file[std::size_t(i)];
    listed_ = Kept{w, sort_, source, std::move(list)};
    return listed_->list;
}

void NordVstEditor::stepList(int direction, bool byGroup, bool keepEdits) {
    const auto& list = listed();
    const int count = menu::rows(list, byGroup);
    if (count > 0) open(walk(), menu::itemOf(list, menu::next(menu::rowOf(list, listing().current, byGroup), count, direction), byGroup), keepEdits);
}

const juce::Array<juce::File>& NordVstEditor::walked(Walk w) const {
    if (const auto kind = patchKind(w)) return library().of(*kind).files;
    return w == Walk::samples ? samples_ : pianos_;
}

NordVstEditor::Listing NordVstEditor::listing(Walk w) const {
    if (opening_ && opening_->walk == w && opening_->place == placeOf(w)) return {walked(w), walked(w).indexOf(opening_->file)};
    switch (w) {
    case Walk::samples: return {samples_, sampleNames_.indexOf(rawOf(placeOf(w)))};
    case Walk::pianos: return {pianos_, pianoNames_.indexOf(rawOf(placeOf(w)))};
    case Walk::pianoPresets:
    case Walk::synthPresets: return {walked(w), walked(w).indexOf(presetOf(placeOf(w)))};
    case Walk::programs: break;
    }
    return {walked(w), walked(w).indexOf(processor_.programFile())};
}

void NordVstEditor::move(Move m, int direction, Walk w) {
    namespace ns4 = nordvst::ns4;
    const auto kind = patchKind(w);
    if (!kind) return;
    const auto& patches = library().of(*kind);
    if (patches.files.isEmpty()) return;
    const int current = listing(w).current;
    const auto& from = patches.places[std::size_t(std::max(current, 0))];
    const auto at = current >= 0 ? std::optional(from.place) : std::nullopt;
    const auto& grid = library().sources[from.source].of(*kind);
    const auto to = m == Move::page   ? ns4::stepPage(grid, at, direction)
                    : m == Move::bank ? ns4::stepBank(grid, at, direction)
                                      : ns4::stepPatch(grid, at, direction);
    if (!to) return;
    // through open(), as the browser and the sound lists: one load path for every pick (off the
    // message thread, editor_steps). The patches are built from these grids, so the file is in it.
    const int index = patches.files.indexOf(juce::File(grid[std::size_t(to->bank)][std::size_t(to->slot)].wstring().c_str()));
    jassert(index >= 0);
    if (index >= 0) open(w, index);
}

void NordVstEditor::open(Walk w, int index, bool keepEdits) {
    const auto file = listing(w).files[index];
    const int place = placeOf(w);
    opening_ = {w, file, place};
    if (w == Walk::pianos) keepPiano(index);
    message_.reset(), keptUntil_ = 0;   // what they say is of what was loaded
    keepEdits = keepEdits && w == Walk::samples;
    if (!(page_ == Page::pianoInfo && (w == Walk::pianos || w == Walk::pianoPresets))) showPage(Page::none);   // a page would hide what opens; PIANO INFO follows the pianos
    processor_.openLater(file, [safe = juce::Component::SafePointer<NordVstEditor>(this), file, w, place, keepEdits](bool opened) {
        if (safe == nullptr) return;
        // a refused sound or preset stays the current one, so the next step goes past it; programName() keeps a program
        if (opened || w == Walk::programs) safe->opening_.reset();
        if (opened && w == Walk::programs && safe->storing_) safe->showPage(Page::none);   // the name under way is the one before's
        if (opened && keepEdits && safe->placeOf(w) == place) safe->keptUntil_ = juce::Time::getMillisecondCounter() + kKeptMs;
        safe->repaint();   // what opened
        if (opened) return;
        // a refused Stage program's note starts with its name and says why; any other note is the loaded one's
        const auto name = file.getFileNameWithoutExtension(), note = safe->processor_.importNote();
        safe->say("NOT LOADED", note.startsWith(name + ":") ? note : name, kErrorMs);
    }, w == Walk::programs ? -1 : places::kPlaces[place].layer, keepEdits);
    repaint();   // the item on its way, current at once
}

void NordVstEditor::step(Walk w, int direction, bool keepEdits) {
    if (list_ && w == walk()) return stepList(direction, picking_, keepEdits);
    if (patchKind(w)) return move(Move::patch, direction, w);
    const auto [files, current] = listing(w);
    if (!files.isEmpty()) open(w, menu::next(current, files.size(), direction), keepEdits);
}

void NordVstEditor::keepPiano(int piano) {
    if (const int type = pianoType(piano); type >= 0) processor_.lastPianos[std::size_t(type)] = pianoNames_[piano];
}

void NordVstEditor::selectPianoType(std::string_view word) {
    namespace types = nordvst::pianotypes;
    if (pianoTypes_.empty()) return;
    const int current = listing(Walk::pianos).current;   // one on its way is where the next press goes from, as MODEL's steps
    keepPiano(current);   // the one left counts as chosen
    const auto named = std::find(std::begin(types::kOptions), std::end(types::kOptions), word);
    const int type = word.empty() ? types::nextType(pianoType(current), pianoTypes_) : int(named - std::begin(types::kOptions));
    const int piano = types::pianoOf(type, pianoTypes_, pianoNames_.indexOf(processor_.lastPianos[std::size_t(type)]));
    if (piano >= 0 && piano != current) open(Walk::pianos, piano);
}

void NordVstEditor::stepSample(int direction, bool byGroup, bool keepEdits) {
    if (sampleTree_.empty()) return step(Walk::samples, direction, keepEdits);   // the heads are still being read
    const auto at = nordvst::ProgramBrowser::find(sampleTree_, listing(Walk::samples).current);
    if (!at) return open(Walk::samples, sampleTree_.front().items.front(), keepEdits);
    const auto& [group, place] = *at;
    const auto& items = sampleTree_[group].items;
    if (!byGroup && direction > 0 && place + 1 < items.size()) return open(Walk::samples, items[place + 1], keepEdits);
    if (!byGroup && direction < 0 && place > 0) return open(Walk::samples, items[place - 1], keepEdits);
    const auto& next = sampleTree_[std::size_t(stepped(int(group), int(sampleTree_.size()), direction, true))].items;
    open(Walk::samples, byGroup || direction > 0 ? next.front() : next.back(), keepEdits);
}

std::vector<nordvst::ProgramBrowser::Group> NordVstEditor::browserGroups(Walk w) const {
    namespace cat = nordvst::category;
    const auto [files, current] = listing(w);
    std::vector<juce::String> names(std::size_t(files.size()));
    std::vector<juce::String> order;   // the groups, in the order they are listed
    switch (w) {
    case Walk::samples:
    case Walk::pianos:
        if (const auto& read = groupNames(w);
            read.size() == std::size_t(files.size())) {
            names = read;
        } else {   // the heads are still being read: everything in one group meanwhile
            std::fill(names.begin(), names.end(), juce::String("Reading..."));
            order.emplace_back("Reading...");
            break;
        }
        if (w == Walk::pianos) {
            for (const auto& t : cat::kPianoTypes) order.emplace_back(t.text);
            break;
        }
        // the firmware's tree order: category, then sub-category
        for (const auto& c : cat::kSampleCategories)
            for (int s = 0; s < c.subCount; ++s)
                order.emplace_back(cat::sampleName(int(&c - cat::kSampleCategories), s));
        break;
    case Walk::programs:
    case Walk::pianoPresets:
    case Walk::synthPresets: {
        // a group per source (Usine, a folder of the patch folder, Divers), its banks slot by slot,
        // each patch at the place readLibrary found it
        const auto kind = *patchKind(w);
        const auto& places = library().of(kind).places;
        std::vector<nordvst::ProgramBrowser::Group> sources;
        for (const auto& s : library().sources)
            sources.push_back({juce::String(s.name), std::vector<int>(s.of(kind).size() * std::size_t(nordvst::ns4::kSlotsPerBank), -1)});
        for (std::size_t i = 0; i < places.size(); ++i) {
            const auto& [source, _, at] = places[i];
            sources[source].items[std::size_t(at.bank * nordvst::ns4::kSlotsPerBank + at.slot)] = int(i);
        }
        // a source with no patch of this kind is not a group
        std::erase_if(sources, [](const nordvst::ProgramBrowser::Group& g) {
            return std::none_of(g.items.begin(), g.items.end(), [](int i) { return i >= 0; });
        });
        return sources;
    }
    }
    std::vector<nordvst::ProgramBrowser::Group> groups;
    for (const auto& name : order) {
        nordvst::ProgramBrowser::Group g{name, {}};
        for (int i = 0; i < files.size(); ++i)
            if (names[std::size_t(i)] == name) g.items.push_back(i);
        if (!g.items.empty()) groups.push_back(std::move(g));
    }
    return groups;
}

std::vector<nordvst::Favourite> NordVstEditor::asFavourites(Walk w) const {
    const auto kind = patchKind(w);
    const juce::String walk(kWalkNames[std::size_t(w)].data());
    const auto& files = walked(w);
    std::vector<nordvst::Favourite> all;
    for (int i = 0; i < files.size(); ++i)
        all.push_back({walk, kind ? juce::String(library().sources[library().of(*kind).places[std::size_t(i)].source].name) : juce::String(), files[i].getFileName()});
    return all;
}

void NordVstEditor::showStars() {
    const auto& favourites = NordVstProcessor::favourites();
    starsShown_ = favourites.revision();
    items_.clear();
    std::vector<nordvst::ProgramBrowser::Group> groups;
    juce::StringArray names;
    if (starred_) {   // a group a kind, each favourite once
        for (const auto w : kTabWalks) {
            groups.push_back({juce::String(std::string(oled::kBrowserTabs[std::size_t(tabOf(w))])), {}});
            const auto files = nordvst::found(favourites.all(), asFavourites(w));
            for (std::size_t f = 0; f < files.size(); ++f) {
                const auto& favourite = favourites.all()[f];
                if (favourite.kind != kWalkNames[std::size_t(w)].data()) continue;
                groups.back().items.push_back(int(items_.size()));
                items_.push_back({favourite, w, files[f].empty() ? -1 : files[f].front(), true});
                names.add(juce::File::createFileWithoutCheckingPath(favourite.name).getFileNameWithoutExtension());
            }
        }
    } else {
        auto files = asFavourites(browsing_);
        const auto of = nordvst::found(favourites.all(), files);
        for (auto& file : files) items_.push_back({std::move(file), browsing_, int(items_.size()), false});
        for (std::size_t f = 0; f < of.size(); ++f)   // as it was kept: one since moved is there under its source before
            for (const int i : of[f]) items_[std::size_t(i)].favourite = favourites.all()[f], items_[std::size_t(i)].star = true;
    }
    std::vector<oled::BrowserView::Mark> marks;
    for (const auto& item : items_) marks.push_back({item.star, item.index < 0, true});
    browser_.setMarks(std::move(marks));
    if (starred_) browser_.refill(std::move(groups), names);
}

void NordVstEditor::toggleStar(int index) {
    const auto item = items_[std::size_t(index)];
    if (!NordVstProcessor::favourites().set(item.favourite, !item.star)) say("NOT STORED", "Favourites", kErrorMs);
    refreshBrowser();
}

void NordVstEditor::openBrowser() {
    browsing_ = walk();
    starred_ = false;
    showBrowser();
    browser_.setVisible(true);
    browser_.grabKeyboardFocus();
}

void NordVstEditor::showBrowser() {
    if (starred_) {
        browser_.show(oled::kFavouritesTab, std::nullopt, std::vector<nordvst::ProgramBrowser::Group>(kTabWalks.size()), {}, -1);
        showStars();
        browser_.choose(tabOf(browsing_));
        return refreshBrowser();
    }
    const auto [files, current] = listing(browsing_);
    juce::StringArray names;
    for (const auto& f : files) names.add(f.getFileNameWithoutExtension());
    if (browsing_ == Walk::samples || browsing_ == Walk::synthPresets) synthTab_ = browsing_;
    refreshBrowser();   // the layers first: they leave the groups less room
    browser_.show(tabOf(browsing_), patchKind(browsing_), browserGroups(browsing_), names, current);
    showStars();
}

void NordVstEditor::refreshBrowser() {
    auto& favourites = NordVstProcessor::favourites();
    if (const auto now = juce::Time::getMillisecondCounter(); now - starsReadAt_ >= kStarsMs) {
        starsReadAt_ = now;
        favourites.refresh();
    }
    if (starsShown_ != favourites.revision()) showStars();   // set in another instance, or the files listed again
    std::vector<oled::BrowserView::Place> shown;
    for (int i = 0; i < places::kCount; ++i) shown.push_back({places::kPlaces[i].name, soundOf(i), places::lit(i, values())});
    browser_.setPlaces(std::move(shown), placeOf(browsing_));
    int current = listing(browsing_).current;
    if (starred_) {
        const auto at = std::find_if(items_.begin(), items_.end(), [&](const Item& i) { return i.walk == browsing_ && i.index == current && current >= 0; });
        current = at == items_.end() ? -1 : int(at - items_.begin());
    }
    browser_.setCurrent(current);
}

NordVstEditor::Library NordVstEditor::readLibrary(const juce::File& folder, const std::function<bool()>& stop) {
    Library library{NordVstProcessor::scanPatches(folder, stop), {}};
    for (std::size_t k = 0; k < library.patches.size(); ++k) {
        auto& p = library.patches[k];
        for (std::size_t s = 0; s < library.sources.size(); ++s) {
            const auto& grid = library.sources[s].grids[k];
            for (std::size_t b = 0; b < grid.size(); ++b)
                for (std::size_t i = 0; i < grid[b].size(); ++i)
                    if (!grid[b][i].empty()) {
                        p.files.add(juce::File(grid[b][i].wstring().c_str()));
                        p.places.push_back({s, nordvst::ns4::PatchKind(k), {int(b), int(i)}});
                        p.groups.push_back(NordVstProcessor::scannedCategory(p.files.getReference(p.files.size() - 1)));
                    }
        }
    }
    return library;
}

const NordVstEditor::Library& NordVstEditor::library() const {
    if (!library_) library_ = readLibrary(processor_.patchFolder());
    return *library_;
}

void NordVstEditor::listPrograms() {
    processor_.patchFolder().createDirectory();
    library_ = readLibrary(processor_.patchFolder());
    listed_.reset();
    starsShown_ = 0;   // the window's are of the files before
}

void NordVstEditor::storeProgram() {
    namespace ns4 = nordvst::ns4;
    // The loaded program, a .nordprog of the patch folder: STORE writes it again, at its place
    // (patch-nav ticket 08, spec decision 10).
    // the program loaded, not one on its way (open()): the state STORE writes is the loaded one's
    const auto loaded = processor_.programFile();
    const int current = programs().files.indexOf(loaded);
    if (current >= 0 && loaded.hasFileExtension("nordprog") && loaded.isAChildOf(processor_.patchFolder())) {
        if (!processor_.saveProgram(loaded, programs().places[std::size_t(current)].place, NordVstProcessor::categoryOf(loaded)))
            return say("NOT STORED", loaded.getFileNameWithoutExtension(), kErrorMs);
        processor_.nameProgram(loaded);   // as stored: its E goes out
        repaint();
        return;
    }
    // Anything else (the factory, a .ns4p, nothing): a new file in "Mes programmes", at the first free
    // slot of the loaded program's bank, then of the next banks.
    const auto at = freePlace();
    if (!at) return;   // 512 programs there already
    // Under the program's own name and in its category, and it is the one loaded from there on, as on the
    // Stage 4 (manual p. 13; its STORE starts from the loaded program's two, 0xC014F6D0)
    storeAt(loadedTitle(), categoryRow(NordVstProcessor::patchCategory(loaded).toStdString()), *at);
    repaint();
}

juce::String NordVstEditor::loadedTitle() const {
    if (const auto loaded = processor_.programFile(); loaded != juce::File()) return loaded.getFileNameWithoutExtension();
    auto name = processor_.loadedName();
    if (name.isEmpty()) name = processor_.pianoName();
    return name.isEmpty() ? juce::String("Program") : name;
}

const nordvst::ns4::Grid& NordVstEditor::ownPrograms() const {
    namespace ns4 = nordvst::ns4;
    static const ns4::Grid none;
    const auto* mine = ns4::named(library().sources, processor_.programDirectory().getFileName().toStdString());
    return mine != nullptr ? mine->of(ns4::PatchKind::program) : none;
}

std::optional<nordvst::ns4::Place> NordVstEditor::freePlace() const {
    const int current = programs().files.indexOf(processor_.programFile());   // the one loaded, not one on its way
    return nordvst::ns4::firstFree(ownPrograms(), current >= 0 ? programs().places[std::size_t(current)].place.bank : 0);
}

juce::File NordVstEditor::ownAt(const nordvst::ns4::Place& at) const {
    const auto& grid = ownPrograms();
    if (std::size_t(at.bank) >= grid.size() || grid[std::size_t(at.bank)][std::size_t(at.slot)].empty()) return {};
    return juce::File(grid[std::size_t(at.bank)][std::size_t(at.slot)].wstring().c_str());
}

juce::File NordVstEditor::ownFile(const juce::String& name, const juce::File& replaced) const {
    // A store that overwrote silently would lose a program to a mis-click, so
    // the name is made unique instead.
    const auto legal = juce::File::createLegalFileName(name);
    const auto folder = processor_.programDirectory();
    auto file = folder.getChildFile(legal + ".nordprog");
    for (int n = 2; file.existsAsFile() && file != replaced; ++n)
        file = folder.getChildFile(legal + " " + juce::String(n) + ".nordprog");
    return file;
}

