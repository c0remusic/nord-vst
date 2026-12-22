// The panel: the Blender rack (2026-11-30).
//
// The design session rendered a rack version of the Stage 4 in Blender and cut it
// into parts (`.scratch/stage4-3d/mod1/parts/`): a background, sprites for knobs,
// faders, lamps and arrows, and a manifest placing them. `tools/emit_rack.py` turns
// the manifest and what each part moves into `RackLayout.h`, and installs the images
// in `content/rack/`; `RackGesture.h` decides what each part shows and does. This
// editor draws them and hands the presses to the host.
//
// The parameters themselves still come from `PanelLayout.h` (tools/emit_layout.py).

#pragma once

#include "DotsPicture.h"
#include "HoverText.h"
#include "HoverTip.h"
#include "LatestJob.h"
#include "MenuPages.h"
#include "MenuScreen.h"
#include "PanelGesture.h"
#include "PanelLayout.h"
#include "Places.h"
#include "PluginProcessor.h"
#include "ProgramBrowser.h"
#include "RackGesture.h"
#include "SettingsScreen.h"
#include "SynthScreen.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <unordered_map>
#include <vector>

namespace nordvst::panel {
/** The normalised value a toggle, a step or a pick (PanelGesture.h) leaves on
    `param`: what one press of the part does to the host's parameter. */
[[nodiscard]] float pressedValue(const juce::RangedAudioParameter& param, const Gesture& gesture);
}  // namespace nordvst::panel

class NordVstEditor : public juce::AudioProcessorEditor, public juce::TooltipClient {
public:
    explicit NordVstEditor(NordVstProcessor&);
    ~NordVstEditor() override { releaseKeys(); }

    void paint(juce::Graphics&) override;
    void resized() override;
    // **The rack is played with the mouse** (RackGesture.h decides what each part
    // does): a knob, a fader or a display dial drags up and down, Shift for fine,
    // a double click returning it to its default, or turns with the wheel; a button
    // presses; a lamp of a Shift function and an arrow of a selector click.
    void mouseMove(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    /** A no-entry sign over a part whose function is not built. */
    juce::MouseCursor getMouseCursor() override;

    // **Temporary: the Standalone plays from the computer keyboard**, laid out
    // for AZERTY on Ableton's pattern: Q S D F G H J K L M the white keys from
    // C, Z E T Y U O P the black ones, W and X an octave down and up. Off in a
    // host, which owns its keyboard.
    bool keyPressed(const juce::KeyPress&) override;
    bool keyStateChanged(bool isKeyDown) override;
    void focusOfChildComponentChanged(FocusChangeType) override;

    /** Shows the browser window, as a click on the MENU display's BROWSE key does (and
        rack-render's --browse). */
    void openBrowser();
    /** Where the program STORE AS replaces goes. A test hands its own, so that it leaves nothing in the
        user's Recycle Bin. */
    std::function<void(const juce::File&)> putAside = [](const juce::File& replaced) { replaced.moveToTrash(); };
    /** Whether the sounds' groups or the programs are still being read (heads_, libraryReader_). */
    [[nodiscard]] bool readingHeads() const { return heads_.busy() || libraryReader_.busy(); }
    /** Whether the rack's images are installed (content/rack/); without them the window says so. */
    [[nodiscard]] bool rackInstalled() const { return background_.isValid(); }
    /** Polls the parameters and names what moved on screen since the last call: each part whose
        picture changed (old and new place), and the screens. Empty when nothing moved; onFrame
        repaints it, and tests/editor_repaint_test.cpp holds it to the pictures. */
    [[nodiscard]] juce::RectangleList<int> frameChanges();
    /** PANIC is an action: its lamp goes out kPanicMs after the press (ASSUMED: how long the Stage 4
        lights it is not read). Once a display frame. */
    void endPanic();
    static constexpr juce::uint32 kPanicMs = 250;

    /** Once a display frame (vblank_): repaints what the host or a program moved (frameChanges), and acts
        on a button held long enough. */
    void onFrame();

    /** The MENU display's parts, in window pixels (MenuScreen.h menuBoxes; empty when the view shown
        has none): the program view's title (a click lists the programs) with ◄ ► (the previous and
        next program), and a row a layer (Places.h): a click chooses it, and lists its sounds when it is
        the one chosen, whose ◄ ► step them; its square turns it on and off. BROWSE and NOTE; the list
        view's rows, the layers its sounds can go to, ▲ ▼ and Num, Abc and Cat; LIST (EXIT over a list,
        and alone over a page). mouseDown hits them where the screen draws them. */
    struct MenuParts {
        struct Place {
            juce::Rectangle<float> row, lamp, back, on;
        };
        juce::Rectangle<float> title, back, on, up, down, list, browse, note;
        std::array<Place, nordvst::places::kCount> places;
        std::array<juce::Rectangle<float>, 3> layers;
        std::array<juce::Rectangle<float>, nordvst::menu::kRows> rows;
        std::array<juce::Rectangle<float>, nordvst::menu::kSorts> sorts;
        std::array<juce::Rectangle<float>, 3> points, notes, fades;   // KEYBOARD SPLIT's, with ▲ ▼
        juce::Rectangle<float> number, tap, sync;                     // MASTER CLOCK's, with ◄ ►; TRANSPOSE's number, likewise
        // STORE PROGRAM AS's characters and soft keys; STORE PROGRAM TO's STORE, with ◄ ► ▲ ▼
        std::array<juce::Rectangle<float>, nordvst::oled::kLetterRows * nordvst::oled::kLetterColumns> letters;
        juce::Rectangle<float> letterCase, category, erase, insert, store;
        // the program view's MENU; the settings page's rows, its row's ◄ ►, RESET, NO and YES (with the title's ◄ ►)
        juce::Rectangle<float> menu;
        std::array<juce::Rectangle<float>, nordvst::settings::kLayers> settings;
        juce::Rectangle<float> less, more, reset, no, yes;
    };
    [[nodiscard]] MenuParts menuParts() const;

    /** What the panel says of the part at a point of the window (HoverText.h), empty for none, the box the text
        leaves clear, and whether it goes above it. */
    struct Hover {
        juce::String text;
        juce::Rectangle<int> part;
        bool above = false;
        bool unbuilt = false;   // its function is not built (HoverText.h)
        bool live = false;      // a Morph's values, which move with its sources
    };
    [[nodiscard]] Hover hoverAt(juce::Point<float>) const;
    /** The part under the mouse's, which hoverTip_ asks for. */
    juce::String getTooltip() override;

private:
    nordvst::HoverTip hoverTip_{*this};
    /** What a click at a point of the MENU display hits: mouseDown's parts, in its order. */
    [[nodiscard]] nordvst::hover::Display displayAt(juce::Point<float>) const;

    /** Release every note the computer keyboard holds. */
    void releaseKeys();

    static constexpr char kNoteKeys[] = "QZSEDFTGYHUJKOLPM";   // C upwards
    const bool standalone_;
    int octave_ = 4;                                           // C4 = note 60
    std::array<int, sizeof(kNoteKeys) - 1> held_{};            // note per key, -1 when up

    /** The Standalone's audio: stopped when no block has been rendered for kAudioStoppedMs, which the
        MENU display says. */
    static constexpr juce::uint32 kAudioStoppedMs = 1000;
    std::uint32_t lastBlocks_ = 0;
    juce::uint32 lastBlockAt_ = juce::Time::getMillisecondCounter();
    bool audioRunning_ = true;

    /** A message over the MENU display, in pages of kMessageLines: a click turns them and then closes
        it, and it closes by itself at `until` (0: never). */
    struct Message {
        juce::String title;
        std::vector<std::string> lines;
        std::size_t first = 0;
        juce::uint32 until = 0;
    };
    std::optional<Message> message_;
    void say(const juce::String& title, const juce::String& text, juce::uint32 forMs);
    static constexpr juce::uint32 kErrorMs = 4000, kOctaveMs = 1200;
    bool editedShown_ = false;   // the MENU display's E, as last drawn
    /** Until when the SYNTH display says KEEP EDITS, after a sample that kept them; 0 for not. */
    juce::uint32 keptUntil_ = 0;
    static constexpr juce::uint32 kKeptMs = 2000;
    /** The knob being turned, or OCTAVE SHIFT or GLOBAL pressed, as the MENU display names it, until rack::kHintMs
        after its last move. */
    std::optional<nordvst::rack::Hint> hint_;
    juce::uint32 hintUntil_ = 0;
    void showHint(const std::string& param, std::optional<nordvst::panel::MorphSource> source = {});

    /** The page open on the MENU display over the program or a list (MenuPages.h). */
    enum class Page { none, pianoInfo, split, clock, transpose, storeAs, storeCategory, storeTo, bend, settings, morph };
    Page page_ = Page::none;
    int splitPoint_ = 1;       // KEYBOARD SPLIT's cell the dial moves: a point (Low, Mid, High)
    bool splitFade_ = false;   // and its crossfade rather than its note
    [[nodiscard]] nordvst::oled::SplitView splitView() const { return {processor_.split(), splitPoint_, splitFade_}; }
    /** Writes the split and tells the host, whose project changed though no parameter did. */
    void setSplit(const nordvst::zones::Split&);
    void stepSplit(int direction);
    void splitDown(juce::Point<float> at);
    // a Page as its lamp names it (RackLayout.h Lamp::page): STORE AS's is lit until the program is stored
    static constexpr std::array<std::string_view, 11> kPageNames{"", "piano.info", "split", "clock", "transpose", "store.as", "store.as", "store.as", "bend", "settings", "morph"};
    /** The settings page (ticket 25, SettingsScreen.h): the page and row shown, and RESET asking. */
    nordvst::settings::Page settingsPage_ = nordvst::settings::Page::system;
    int settingsRow_ = 0;
    bool confirming_ = false;
    [[nodiscard]] nordvst::oled::SettingsView settingsView() const;
    void settingsDown(juce::Point<float> at);
    void turnSettingsPage(int direction);   // the title's ◄ ►, PAGE and BANK
    void stepSetting(int direction);        // the row's ◄ ►, the PROGRAM dial
    void chooseFolder();
    /** The sound folder the settings name (the processor's patch folder follows it): its programs and sounds listed again. */
    void useFolder();
    /** The samples and pianos (content's and the library's), their heads read off the message thread. */
    void listSounds();
    /** The window at the size the settings say. */
    void applyScale();
    std::unique_ptr<juce::FileChooser> folderChooser_;
    static Page pageNamed(std::string_view);
    void showPage(Page);
    std::string_view section_;   // Focus::section while FOLLOW FOCUS is off
    bool followShown_;           // FOLLOW FOCUS, as last seen: any instance's key turns it
    /** Whether FOLLOW FOCUS was turned since; `section_` is then FX FOCUS's. */
    bool takeFollow();
    /** MASTER CLOCK (patch-nav ticket 21): TAP/SET opens it, and taps the tempo. `clockShown_`: what the
        page last showed of the clock. */
    nordvst::fx::TapTempo taps_;
    std::pair<double, int> clockShown_{};
    juce::String pianoShown_;   // the piano PIANO SELECT's arrow was last of
    void pressTapSet();
    void tapTempo();
    /** DELAY's TAP/SET (manual p. 50), a run of taps of its own: the TEMPO of the effects shown. */
    nordvst::fx::TapTempo delayTaps_;
    void tapDelay();
    void clockDown(juce::Point<float> at);
    /** `steps` bpm on; nothing under the host's tempo. */
    void stepTempo(int steps);
    /** TRANSPOSE (manual p. 40): TRANSP opens it as it goes on. */
    void transposeDown(juce::Point<float> at);
    /** PITCH STICK RANGE (manual p. 28): PSTICK/RNG's lamp held opens it, for the SYNTH layer in focus. */
    [[nodiscard]] std::string bendRange() const { return nordvst::rack::resolved("synth.pedal.range", focus()); }
    void bendDown(juce::Point<float> at);
    /** Choice `id` moved `steps` along its list, to its ends. */
    void stepChoice(const std::string& id, int steps);
    /** STORE AS under way (manual p. 41), from its lamp to the second STORE: the name and the place. */
    struct Storing {
        nordvst::oled::NameView as;
        std::optional<nordvst::ns4::Place> to;   // once STORE PROGRAM TO has opened
    };
    std::optional<Storing> storing_;
    void leavePage();   // EXIT: from the categories back to the name, else the page away
    void storeDown(juce::Point<float> at);
    bool storeKey(const juce::KeyPress&);
    /** STORE on one of these pages: on to the place, then the program stored there. */
    void storeOn();
    void stepPlace(int slots);
    /** The PROGRAM dial's step on the page that is open; false when the page has no use for it. */
    bool stepPage(int direction);
    /** Whether the SAMPLE LIBRARY page shows the sample's version and size in place of its category. */
    bool sampleInfo_ = false;

    /** The dark half of a focused layer's blink (Focus::blinkDark), as frameChanges() last set it;
        each half lasts kBlinkHalfMs (ASSUMED: the Stage 4's rate is not read). */
    bool blinkDark_ = false;
    static constexpr juce::uint32 kBlinkHalfMs = 250;

    /** What the rack shows of each moving part, in the order of RackLayout.h's tables: paint()
        draws from it and frameChanges() compares it frame to frame, so the two cannot disagree. */
    struct Shown {
        std::vector<int> knobs;            // a knob's film frame
        std::vector<float> faders;         // a fader cap's rack y
        std::vector<bool> arrows;          // lit
        std::vector<int> lamps;            // how bright, 0 to kLampFull: a Morph's follows it, any other is dark or full
        std::vector<std::pair<std::size_t, juce::String>> morphs;   // the Morph lamps: each its place in `lamps`, and its parameter
    };
    static constexpr int kLampFull = 64;
    [[nodiscard]] static int lampLevel(float glow) { return int(std::lround(glow * float(kLampFull))); }
    [[nodiscard]] Shown shown() const;
    Shown shown_;   // as frameChanges() last saw it, its Morph lamps read again at every frame, as the meters
    /** The level ladders, in rack::kLadders' order: each layer's level (rack::ladderFall, dB) and the
        segments it lights. frameChanges() alone moves them, apart from Shown: they move at every
        frame of a sound, and the rest need not be read again for it. */
    struct Meter {
        float db = nordvst::rack::kLadderSilenceDb;
        int lit = 0;
    };
    std::array<Meter, std::size(nordvst::rack::kLadders)> meters_;
    juce::uint32 metersAt_ = juce::Time::getMillisecondCounter();
    /** When each layer's COMP last reduced by rack::kCompActiveReduction, and whether the ACTIVE lamp holds
        it for the layer FX FOCUS names (Focus::compActive), as frameChanges() last set them. */
    std::array<juce::uint32, NordVstProcessor::kMeteredLayers> reducedAt_{};
    bool compActive_ = false;
    juce::uint32 panicAt_ = 0;   // the last frame PANIC was out (endPanic)
    /** The two displays' pictures as last painted (RackLayout.h kScreens' order), made again when the
        dots or the size change; frameChanges() compares their dots with the screens'. */
    std::array<nordvst::DotsPicture, std::size(nordvst::rack::kScreens)> pictures_;
    /** Where a sprite centred on rack point (x, y) lands in the window; empty when not installed. */
    [[nodiscard]] juce::Rectangle<float> spriteBox(std::string_view sprite, float x, float y) const;
    [[nodiscard]] juce::Rectangle<float> knobBox(const nordvst::rack::Knob&) const;
    [[nodiscard]] juce::Rectangle<float> faderBox(const nordvst::rack::Fader&, float y) const;

    /** A parameter's raw value: a list's index, a toggle's 0 or 1, a level 0..1. */
    [[nodiscard]] float raw(std::string_view id) const;
    [[nodiscard]] nordvst::rack::Values values() const;
    /** The layers FX FOCUS and SYNTH FOCUS choose. */
    [[nodiscard]] nordvst::panel::Focus focus() const;
    /** The source the lit MORPH ASSIGN key assigns, none with its page away. */
    [[nodiscard]] std::optional<nordvst::panel::MorphSource> litMorph() const;
    /** The Morph that turning parameter `id` sets: the lit MORPH ASSIGN key's, on a control that takes one. */
    [[nodiscard]] std::optional<nordvst::panel::MorphSource> assigning(const juce::String& id) const;
    /** Where a turn of `knob` starts: its place, or the end of its Morph `source`. */
    [[nodiscard]] float standing(const juce::RangedAudioParameter& knob, std::optional<nordvst::panel::MorphSource> source) const;
    /** Moves `knob` to `value` (0 to 1), or the end of its Morph `source`, and says it on the display. */
    void turn(juce::RangedAudioParameter& knob, float value, std::optional<nordvst::panel::MorphSource> source);
    /** Tells the host its project changed though no parameter did. */
    void tellHost();
    /** CLEAR MORPH: clears `sources` (RackGesture.h kMorphKeys' bits) and says which; with none, says how. */
    void clearMorphs(int sources);
    /** SOUND INIT on the layer SYNTH FOCUS chooses (SoundInit.h). */
    void soundInit();
    /** Hand edits to the host, each as one gesture. */
    void apply(const std::vector<nordvst::rack::Edit>& edits);

    /** A point of the window in the rack's pixels, and a rack rectangle in the window. */
    [[nodiscard]] juce::Point<float> toRack(juce::Point<float>) const;
    [[nodiscard]] juce::Rectangle<float> fromRack(float x0, float y0, float x1, float y1) const;

    void paintScreens(juce::Graphics&);
    /** What the displays show, from the parameters and what is loaded (SynthScreen.h, MenuScreen.h). */
    [[nodiscard]] nordvst::oled::Oled synthScreen() const;
    [[nodiscard]] nordvst::oled::Oled menuScreen() const;
    /** The screen of kScreens[i]. */
    [[nodiscard]] nordvst::oled::Oled screen(std::size_t i) const;
    /** The 128 x 64 dots of the display `id` ("synth", "menu"), in the window: the largest that fit it. */
    [[nodiscard]] juce::Rectangle<float> dots(std::string_view id) const;

    /** What the lists and the browser walk: the programs, the raw sounds, or the section presets. */
    enum class Walk { programs, samples, pianos, pianoPresets, synthPresets };
    // a Walk as the rack's LIST lamps and PRESET LIBRARY keys name it (RackLayout.h Lamp::list)
    static constexpr std::array<std::string_view, 5> kWalkNames{"programs", "samples", "pianos", "presets.piano", "presets.synth"};
    // what each browser tab walks, in oled::kBrowserTabs order, the favourites' aside
    static constexpr std::array<Walk, nordvst::oled::kFavouritesTab> kTabWalks{Walk::programs, Walk::pianos, Walk::pianoPresets, Walk::samples,
                                                                                    Walk::synthPresets};
    /** The browser's tab that walks `w`. */
    [[nodiscard]] static int tabOf(Walk w) { return int(std::find(kTabWalks.begin(), kTabWalks.end(), w) - kTabWalks.begin()); }
    /** The kind of patch `w` walks, in the sources' banks; none for a raw sound. */
    [[nodiscard]] static std::optional<nordvst::ns4::PatchKind> patchKind(Walk w);
    /** What the PROGRAM dial walks: the open list's, else the programs. */
    [[nodiscard]] Walk walk() const { return list_.value_or(Walk::programs); }
    /** The layer `w`'s sounds go to (Places.h kPlaces); -1 for the programs. */
    [[nodiscard]] int placeOf(Walk w) const;
    /** The letters of the layers the list of `w` offers ("ABC" for the synth presets); none for the others. */
    [[nodiscard]] static std::string layerTabs(Walk w);
    /** What the ◄ ► and the list of place `place` walk: presets when it plays one or is ANALOG, which has
        no raw sound, else its raw sounds. */
    [[nodiscard]] Walk walkOf(int place) const;
    /** The section preset place `place` plays; no file when it plays none. */
    [[nodiscard]] const juce::File& presetOf(int place) const;
    /** Place `place`'s raw sound, as the processor names it. */
    [[nodiscard]] juce::String rawOf(int place) const;
    /** The focus as if SYNTH place `place` had it. */
    [[nodiscard]] nordvst::panel::Focus focusOn(int place) const;
    /** What place `place` plays: its preset's name, as the Stage shows it (manual p. 42, PRESET NAME), else its sound's. */
    [[nodiscard]] std::string soundOf(int place) const;
    std::optional<Walk> list_;   // the list open on the MENU display, if one is
    nordvst::menu::Sort sort_ = nordvst::menu::Sort::num;   // its sort, which every list keeps
    bool picking_ = false;       // the list shows sort_'s groups (letters, categories) instead of its items
    /** Opens a list on the MENU display, or puts it away. */
    void showList(std::optional<Walk> list);
    /** Takes hold of parameter `id`, which the mouse then drags. */
    void grab(const juce::String& id);
    /** turn(), as a gesture of its own. */
    void turnTo(juce::RangedAudioParameter& knob, float value, std::optional<nordvst::panel::MorphSource> source);
    /** What the open list shows: indexes into walked(walk()), in sort_'s order. A program's list is
        its source's (as PAGE and BANK move), so an address is there once. Kept until the list, the
        sort, the source or the files' categories change: the display asks every frame. */
    [[nodiscard]] const nordvst::menu::Listed& listed() const;
    struct Kept {
        Walk walk;
        nordvst::menu::Sort sort;
        std::size_t source;
        nordvst::menu::Listed list;
    };
    mutable std::optional<Kept> listed_;
    /** The next (direction 1) or previous item of the open list, or the first of the next group, opened. */
    void stepList(int direction, bool byGroup, bool keepEdits = false);
    /** What the browser walks, and the loaded item's place in it (-1 when it is not there), or the
        item on its way (opening_). */
    struct Listing {
        const juce::Array<juce::File>& files;
        int current;
    };
    [[nodiscard]] Listing listing(Walk) const;
    [[nodiscard]] const juce::Array<juce::File>& walked(Walk) const;
    [[nodiscard]] Listing listing() const { return listing(walk()); }
    /** Opens item `index` of what `w` walks, decoded off the message thread (openLater); a raw sample
        leaves its layer's settings as they are when `keepEdits` (Shift + its row, or the SAMPLE dial). */
    void open(Walk w, int index, bool keepEdits = false);
    /** The next (direction 1) or previous item of what `w` walks, opened: in the open list's order when
        it is `w`'s, by group while it shows its groups. */
    void step(Walk w, int direction, bool keepEdits = false);
    /** The SAMPLE LIBRARY page's dials: the next (or previous) sample in the order of Nord's
        categories, and the first of the next category. */
    void stepSample(int direction, bool byGroup, bool keepEdits);
    /** The type (PianoTypes.h) of pianos_[piano]; -1 for -1, and while the pianos' types are being read. */
    [[nodiscard]] int pianoType(int piano) const { return piano >= 0 && piano < int(pianoTypes_.size()) ? pianoTypes_[std::size_t(piano)] : -1; }
    /** PIANO SELECT (PianoTypes.h): loads a piano of type `type` (its word), or of the next type that has one
        for an empty word, into the layer PIANO FOCUS chooses. Nothing while the pianos' types are being read. */
    void selectPianoType(std::string_view type);
    void keepPiano(int piano);   // as the last chosen of its type (NordVstProcessor::lastPianos)
    /** A move through the programs, or a section's presets (patch-nav ticket 03): LIST's dial by one, PAGE by a page
        of the loaded one's bank, BANK by a bank, forward (1) or back (-1), in the loaded one's source (the first when it is in
        none); empty slots skipped. */
    enum class Move { patch, page, bank };
    void move(Move, int direction, Walk);   // nothing for a raw sound's
    void storeProgram();
    /** Stores the program under `name` at `at` of "Mes programmes", a row of kProgramCategories or -1, and makes
        it the one loaded; false, and said so, when it could not be written. */
    bool storeAt(const juce::String& name, int category, const nordvst::ns4::Place& at);
    /** The programs' grid of the folder STORE writes in, "Mes programmes". */
    [[nodiscard]] const nordvst::ns4::Grid& ownPrograms() const;
    /** The program at `at` there; no file at an empty place. */
    [[nodiscard]] juce::File ownAt(const nordvst::ns4::Place& at) const;
    /** The first free place there from the loaded program's bank; none when it is full. */
    [[nodiscard]] std::optional<nordvst::ns4::Place> freePlace() const;
    /** The file of program `name` in that folder, its name made unique unless it is `replaced`'s. */
    [[nodiscard]] juce::File ownFile(const juce::String& name, const juce::File& replaced = {}) const;
    /** The name of what is loaded: the program's, else the sample's, else the piano's. */
    [[nodiscard]] juce::String loadedTitle() const;

    /** Every source's grid of a kind, in place order: the files, each one's source and place, and its
        category. */
    struct Patches {
        juce::Array<juce::File> files;
        std::vector<nordvst::ns4::Found> places;
        std::vector<juce::String> groups;
        /** File `index`'s address, "A:21" or "4:27". */
        [[nodiscard]] std::string address(int index) const {
            const auto& at = places[std::size_t(index)];
            return nordvst::ns4::address({at.kind, at.place.bank, at.place.slot});
        }
    };
    struct Library {
        std::vector<nordvst::ns4::Source> sources;
        std::array<Patches, nordvst::ns4::kPatchKinds> patches;   // by PatchKind
        [[nodiscard]] const Patches& of(nordvst::ns4::PatchKind kind) const { return patches[std::size_t(kind)]; }
    };
    /** Every patch there is (NordVstProcessor::scanPatches). Any thread. */
    [[nodiscard]] static Library readLibrary(const juce::File& folder, const std::function<bool()>& stop = {});
    mutable std::optional<Library> library_;   // none until libraryReader_ has read it
    /** It, read here and now when libraryReader_ has not finished: whoever asks finds every patch. Only
        the paint does without, and looks at library_. */
    [[nodiscard]] const Library& library() const;
    [[nodiscard]] const Patches& programs() const { return library().of(nordvst::ns4::PatchKind::program); }

    /** The files the browser walks, listed once (the patches again after STORE and when the browser
        closes). */
    juce::Array<juce::File> samples_, pianos_;
    juce::StringArray sampleNames_, pianoNames_;   // per file of samples_, pianos_: as the processor names it loaded
    /** Reads the patches again: after STORE, and when the browser closes. */
    void listPrograms();

    /** The browser window (ProgramBrowser.h): what is walked, grouped by Nord's sample
        categories, piano types, or the programs' folders. The samples' and pianos' groups are read
        from their files' heads on a worker when the editor opens; until they are, the window
        lists those items in one group, and shows the groups when they come. */
    nordvst::ProgramBrowser browser_;
    Walk browsing_ = Walk::programs;   // what the window lists; on the favourites' tab, what the open group's are of
    bool starred_ = false;             // it is on the favourites' tab
    Walk synthTab_ = Walk::synthPresets;   // the last of SYNTH's two tabs it had open
    /** The window's layers, loaded item and stars, as they are now. */
    void refreshBrowser();
    /** An item of the window, in the order of the names handed to it: file `index` of what `walk` walks (-1
        missing: a favourite gone from the library), and the favourite it is, or would be. */
    struct Item {
        nordvst::Favourite favourite;
        Walk walk;
        int index;
        bool star;
    };
    std::vector<Item> items_;
    int starsShown_ = 0;             // the favourites' revision the window shows; 0 to show them again
    juce::uint32 starsReadAt_ = 0;   // when their file was last looked at
    static constexpr juce::uint32 kStarsMs = 500;
    /** Each file `w` walks, as a favourite. */
    [[nodiscard]] std::vector<nordvst::Favourite> asFavourites(Walk w) const;
    /** Hands the window the items' stars; on the favourites' tab, the items too. */
    void showStars();
    void toggleStar(int item);
    // The item open() asked for and the processor has not opened yet (openLater decodes it on a
    // worker), or refused: listing() puts it as the current one, so the next step goes on from it.
    struct Opening {
        Walk walk;
        juce::File file;
        int place;   // the layer it goes to
    };
    std::optional<Opening> opening_;
    std::vector<juce::String> sampleGroups_, pianoGroups_;   // per file of samples_, pianos_
    std::vector<int> pianoTypes_;                            // per file of pianos_ (PianoTypes.h); empty while read
    /** The groups of `w`'s files, in walked(w)'s order; empty while their heads are being read. */
    [[nodiscard]] const std::vector<juce::String>& groupNames(Walk w) const;
    std::vector<nordvst::oled::SoundFacts> sampleFacts_, pianoFacts_;   // per file of samples_, pianos_
    // the sounds' heads and the patches, read when the window opens
    nordvst::LatestJob heads_{[](nordvst::LatestJob::Task t) { juce::MessageManager::callAsync(std::move(t)); }};
    nordvst::LatestJob libraryReader_{[](nordvst::LatestJob::Task t) { juce::MessageManager::callAsync(std::move(t)); }};
    [[nodiscard]] std::vector<nordvst::ProgramBrowser::Group> browserGroups(Walk) const;
    std::vector<nordvst::ProgramBrowser::Group> sampleTree_;   // the samples' groups, once the heads are read
    void showBrowser();   // fills the window with what browsing_ walks

    NordVstProcessor& processor_;

    /** The rack's images, by sprite name (RackLayout.h kSprites), loaded from
        `content/rack/`; empty when it is not there, and the editor says so. */
    juce::Image background_, scaledBackground_;   // the second at the window's size, made in paint
    std::map<std::string, juce::Image, std::less<>> sprites_;

    /** Every parameter's raw value, looked up once, and the values last drawn. */
    std::unordered_map<std::string_view, std::atomic<float>*> rawById_;   // ids of kParameters
    std::vector<std::atomic<float>*> polled_;   // kParameters' raw values, in its order (onFrame)
    std::vector<float> drawn_;

    /** What is being dragged: a parameter, or a stepping encoder. */
    juce::RangedAudioParameter* dragging_ = nullptr;
    float dragStart_ = 0.0f;
    std::optional<nordvst::panel::MorphSource> dragMorph_;   // the drag moves this Morph's end, not the parameter
    // The knob the last press grabbed, kept past its release: JUCE sends a double-click after the
    // second mouseUp, which has let go of dragging_
    juce::RangedAudioParameter* pressedKnob_ = nullptr;
    nordvst::rack::Command stepping_ = nordvst::rack::Command::none;   // a stepping encoder being dragged
    int stepped_ = 0;                  // steps already taken in this drag
    std::string wheeled_;              // what the wheel last turned, and the part of an option a list there has yet to take
    float options_ = 0.0f;
    juce::MouseCursor noEntry_;        // getMouseCursor()'s sign
    const nordvst::rack::ButtonPart* pressed_ = nullptr;
    const nordvst::rack::LampPart* pressedLamp_ = nullptr;
    juce::uint32 pressedAt_ = 0;   // when either went down, for rack::hold()
    bool holdDone_ = false;        // whether hold() has acted on this press

    juce::Rectangle<float> rackBounds_;

    // Last: its callback reads every member above. A frame at most kFrameHz (a little over 60, so
    // a 60 Hz screen's jitter does not skip one), from the display's timestamps.
    static constexpr double kFrameHz = 64.0;
    double lastFrame_ = 0.0;
    juce::VBlankAttachment vblank_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NordVstEditor)
};
