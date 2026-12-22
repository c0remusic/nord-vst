// The plugin: a Nord Stage 4 panel driving two engines, PIANO and SYNTH.
//
// Deliberately thin. The reader and the player under source/nsmp are
// framework-free and carry their own tests against the whole factory corpus;
// this class only bridges them to JUCE's callbacks. Anything that belongs to
// decoding or playback belongs there, not here.

#pragma once

#include "../fx/master.h"
#include "../fx/master_clock.h"
#include "../fx/rack.h"
#include "../ns4/patch_library.h"
#include "../npno/stream.hpp"
#include "../nsmp/player.hpp"
#include "../synth/arp.h"
#include "../synth/synth_layers.h"
#include "Favourites.h"
#include "LatestJob.h"
#include "PianoTypes.h"
#include "PanelBridge.h"
#include "PanelLayout.h"
#include "Pedals.h"
#include "RackImages.h"
#include "Settings.h"
#include "ZoneTable.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <bitset>
#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <unordered_map>
#include <mutex>
#include <optional>
#include <vector>

namespace nordvst::ns4 {
struct Program;
}
namespace nordvst::panel {
struct Imported;
}

class NordVstProcessor : public juce::AudioProcessor, private juce::AudioProcessorValueTreeState::Listener, private juce::Timer {
public:
    NordVstProcessor();
    ~NordVstProcessor() override { stopTimer(); }

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    /** The host's bypass: BYPASS for this block, whatever the cap says. The sections play on unheard and
        follow the MIDI, so a key let go during it is up after it, and one pressed and still held comes in. */
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.5; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Sample Synth"; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock&) override;
    /** What getStateInformation writes. */
    [[nodiscard]] juce::ValueTree stateTree();
    // A stored program's place in its source and its category, on its tree (saveProgram, scanPatches, categoryOf).
    static inline const juce::Identifier kBankProperty{"bank"}, kSlotProperty{"slot"}, kCategoryProperty{"category"};
    // The Morphs on the state's tree: a child for each control that has one, its depth per source.
    static inline const juce::Identifier kMorphsChild{"MORPHS"};
    void setStateInformation(const void*, int) override;

    // --- content ------------------------------------------------------------

    /** Loads a `.nsmp` into SYNTH layer `layer` (0 A, 1 B, 2 C; -1 the layer SYNTH FOCUS
        chooses). Decoding is not real-time safe, so it happens on the calling thread and the
        result is swapped in under a lock that the audio thread only ever tries — never waits
        on. */
    bool loadSample(const juce::File& file, int layer = -1);

    /** Every `.nsmp` in content/samples, in name order. */
    static juce::Array<juce::File> availableSamples();

    // The sample a layer holds (-1: the layer SYNTH FOCUS chooses).
    [[nodiscard]] juce::String loadedName(int layer = -1) const;

    // --- programs ------------------------------------------------------------

    /** **A program is a file this plugin owns**, not a bank slot.

        Ticket 14: the panel deleted PROGRAM 1..8 and put a browser where they
        were, so banks became a navigation idea with nothing to navigate.
        Programs are files in a directory, exactly as the samples already are,
        and there are as many as the directory holds.

        The host already saves this plugin's state with the project. STORE
        exists for the other thing — recalling a program in a *different*
        project — and only a file the plugin owns can do that.

        `at`, the program's place in its source, goes in the file (patch-nav ticket 08), where
        scanPatches reads it; a file saved without one is placed by name. `category`, a code of
        category::kPatchCategories, goes there too. */
    bool saveProgram(const juce::File& file, std::optional<nordvst::ns4::Place> at = {}, std::optional<int> category = {});
    /** The category code stored in a `.nordprog`; none for one that has none. */
    [[nodiscard]] static std::optional<int> categoryOf(const juce::File& file);
    /** A `.nordprog`, a Nord Stage 4 program (`.ns4p`, importStageProgram) or a Wave 2 program
        (`.nw2p`, importWave2Program). */
    bool loadProgram(const juce::File& file);

    /** Opens a Nord Wave 2 program (wave2-port ticket 92): its slots onto the SYNTH layers
        (Wave2Import.h), each SAMPLES slot's sample loaded. False for a file the reader refuses
        (importNote() says why). Message thread. */
    bool importWave2Program(const juce::File& file);

    /** Opens a Nord Stage 4 program (analog-port tickets 15, 19; two-pianos ticket 03): every SYNTH
        and PIANO layer of scene I onto its layer's parameters and Morphs (StageImport.h), each
        SAMPLES layer's sample and each PIANO layer's piano loaded. False for a file the reader
        refuses (importNote() says why). Message thread. */
    bool importStageProgram(const juce::File& file);

    /** Opens a Nord Stage 4 section preset as the Stage does onto a single layer (patch-nav ticket 06;
        StageImport.h): a `.ns4y` onto SYNTH layer `layer`, a `.ns4n` onto PIANO layer `layer` (-1
        the section's focused one), the sound it names loaded. The other layers and section stay as they are, but the section's GROUP
        and every GLOBAL go off. programName() stays. False, with nothing changed, for a file the reader refuses
        or a sound the library lacks (importNote() says why). Message thread. */
    bool importStagePreset(const juce::File& file, int layer = -1);

    /** The section preset SYNTH or PIANO layer `layer` was last loaded from, or no file: another sound
        or a program loaded since leaves none. Not saved with the state. Message thread. */
    [[nodiscard]] const juce::File& synthPreset(int layer) const { return synthPreset_[std::size_t(layer)]; }
    [[nodiscard]] const juce::File& pianoPreset(int layer) const { return pianoPreset_[std::size_t(layer)]; }
    /** SOUND INIT on a SYNTH layer: its sound is no longer its preset's. */
    void forgetPreset(int layer) { synthPreset_[std::size_t(layer)] = juce::File(); }

    /** What the last opened Stage program or preset leaves out, a line each, for the display; empty
        when it leaves nothing out, and after any other program. */
    [[nodiscard]] juce::String importNote() const { return importNote_; }

    /** The program last opened (or refused), as programKey() names it; empty before any. Saved with the
        state, so the MENU list opens where it was left. */
    [[nodiscard]] juce::String programName() const { return programName_; }
    /** Whether something a program stores changed since the last one was opened or stored: the Stage 4's E
        (manual p. 13). The value put back leaves it on, as there. A host's automation counts as a knob. */
    [[nodiscard]] bool edited() const { return edits_.any.load(); }
    /** Names the program after `file`, where its state was just stored (STORE AS). */
    void nameProgram(const juce::File& file) { programName_ = programKey(file), importNote_.clear(), edits_.any = false; }
    /** A program file's name for programName(): its path under the content folder, or its full path
        for one elsewhere (the patch folder). */
    [[nodiscard]] static juce::String programKey(const juce::File& file);
    /** The file programName() names (programKey's inverse); it may no longer exist. */
    [[nodiscard]] juce::File programFile() const;

    /** The program's split points (KB ZONE, ZoneTable.h): program state, not parameters. */
    [[nodiscard]] nordvst::zones::Split split() const { return nordvst::zones::unpack(split_.load()); }
    void setSplit(const nordvst::zones::Split& s) {
        if (const auto packed = nordvst::zones::pack(s); split_.exchange(packed) != packed) edits_.any = true;
    }

    /** The pattern SYNTH layer `layer`'s PATTERN was last on, 1 before any: its lamp brings it back.
        Program state, not a parameter. keepPatterns() notes those on now, before an edit of the rack's:
        one the host alone put on and off is not. */
    [[nodiscard]] int keptPattern(int layer) const { return keptPattern_[std::size_t(layer)].load(); }
    void keepPatterns();

    /** DELAY's TAP/SET has set a TEMPO: the delays go to their times at once, where a turn of TEMPO bends
        ANALOG's repeats (manual p. 50). Call it once the parameter is set. */
    void delayTapped() { delayTaps_.fetch_add(1, std::memory_order_release); }

    /** Every program and section preset, by source (patch-nav ticket 02): the factory in the
        content folder, then `folder`'s (the editor hands patchFolder(), a test its own). Each file's
        head is read once a process, for every instance, and again when its size or time changes; the
        folders are listed at each call. Any thread. Once `stop` says so nothing more is read, and what
        is returned is to be thrown away. */
    static std::vector<nordvst::ns4::Source> scanPatches(const juce::File& folder, const std::function<bool()>& stop = {});
    /** The category (nordvst::category) of a patch, read from its file; empty for none. */
    [[nodiscard]] static juce::String patchCategory(const juce::File& file);
    /** The same as the last scanPatches found it, without reading the file. */
    [[nodiscard]] static juce::String scannedCategory(const juce::File& file);
    /** The first 4 KiB of `file`: a sample's, piano's or program's head holds its category. */
    [[nodiscard]] static std::vector<std::uint8_t> fileHead(const juce::File& file);

    /** The patch folder, where the user drops patches (patch-nav spec, decision 3; the editor creates
        it when missing): the settings page's sound folder (defaultPatchFolder), read at each call so
        that every instance follows a change of it. A test hands its own, so that neither the editor
        nor STORE writes in the user's Documents. */
    [[nodiscard]] juce::File patchFolder() const { return patchFolder_ == juce::File() ? defaultPatchFolder() : patchFolder_; }
    void setPatchFolder(const juce::File& folder) { patchFolder_ = folder; }
    /** The sound folder the settings page names, `Documents\Nord VST` until it names one: also the
        library, whose Samples and Pianos are the sounds the plugin lists before the content's
        (ns4::kLibraryFolders). */
    [[nodiscard]] static juce::File defaultPatchFolder();
    [[nodiscard]] static juce::File documentsFolder() {
        return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Nord VST");
    }

    // --- the settings page (ticket 25, Settings.h) -----------------------------

    /** The layers' MIDI channels and outputs: this instance's, saved with the project. */
    [[nodiscard]] nordvst::settings::Project projectSettings() const;
    void setProjectSettings(const nordvst::settings::Project&);
    /** The pedals' roles, the window and the sound folder, for every instance of the process: read
        from the settings file at the first call, written to it by each set. */
    [[nodiscard]] static nordvst::settings::Global globalSettings();
    static void setGlobalSettings(const nordvst::settings::Global&);
    /** The browser's favourites, for every instance: favourites.xml, beside the settings file (none
        without one: they last as long as the process). Message thread only. */
    [[nodiscard]] static nordvst::Favourites& favourites();
    /** Their followFx alone, cheap enough for every frame. */
    [[nodiscard]] static bool followsFx();
    /** The settings file: the plugin's `%APPDATA%\Nord VST\settings.xml` (on a Mac, under ~/Library/Application
        Support; a test or a tool has none, and
        runs on the defaults) unless a test hands its own; read again at once. */
    static void setSettingsFile(const juce::File&);
    /** The output bus of layer `layer` (places::kPlaces' order): 0 the main one. */
    [[nodiscard]] static constexpr int busOf(int layer) { return 1 + layer; }

    /** Where STORE writes: the patch folder's "Mes programmes", created on demand. */
    [[nodiscard]] juce::File programDirectory() const { return patchFolder().getChildFile("Mes programmes"); }

    // --- the PIANO section ----------------------------------------------------

    /** **The PIANO section plays the Nord Piano Library natively**: layers A and B, each a
        `nsmp::Player` on its own `.npno`, gated by its zone. It replaced the hosted plugin of
        ticket 10 on 2026-11-26; the Nord itself runs its piano and its sample engine as separate
        DSP programs. The Sample player above is SYNTH's engine.

        **Streamed from the file** (piano-streaming ticket 01): each played
        stroke keeps its head and its loop in memory, and the rest is decoded
        from the file on the piano's own thread while the note plays.

        Loads into layer `layer` (0 A, 1 B; -1 the layer PIANO FOCUS chooses), the same way
        as `loadSample`, under the same lock. */
    bool loadPiano(const juce::File& file, int layer = -1);
    /** The name of the last piano chosen on the panel of each type (PianoTypes.h), on either layer, which PIANO
        SELECT comes back to; empty until one is. The editor's, kept here for when its window closes; not
        saved. On the message thread. */
    std::array<juce::String, nordvst::pianotypes::kCount> lastPianos;
    /** No piano in layer `layer`: it is silent (one the library lacks). */
    void clearPiano(int layer);

    /** Every `.npno` in content/piano, in name order. */
    static juce::Array<juce::File> availablePianos();
    /** The repository's content (firmware, factory patches through their junctions), found once. */
    static juce::File contentFolder();

    // The piano a layer holds (-1: the layer PIANO FOCUS chooses).
    [[nodiscard]] juce::String pianoName(int layer = -1) const;
    // What the focused layer's piano offers its keys: how many TIMBRE settings (npno::timbreCount), and
    // whether SOFT RELEASE. With none loaded, the firmware's answer: a grand's settings, no SOFT RELEASE.
    struct PianoOffers {
        int timbres = 4;
        bool softRelease = false;
    };
    [[nodiscard]] PianoOffers pianoOffers() const;

    // --- loads off the message thread -------------------------------------------

    /** Opens `file` as the editor does — a sample, a piano or a section preset into layer `layer` of its
        section (-1 the one focused at the call, wherever the focus goes meanwhile), or a program —
        with its decoding done on a worker thread first, so the panel keeps painting while it runs; a
        piano is only opened there, and plays once swapped in while its strokes decode on threads of their
        own, a stroke a note asks for first (post-v1 ticket 01). Then, on the message thread, the ordinary load runs
        (loadSample, loadPiano, importStagePreset, loadProgram), finds the decoded sounds and only swaps them in, and
        `done` is called with its result. A sound loaded is heard: its layer comes on, a sample's in
        SAMPLES (the user's decision of 2026-12-16; the manual does not say). A newer call overtakes an older one, whose `done` never
        runs (LatestJob.h). A raw sample sets its layer too (SoundInit.h sampleSettings), unless
        `keepEdits`: the Stage 4's KEEP EDITS (manual p. 28). Message thread. */
    void openLater(const juce::File& file, std::function<void(bool)> done, int layer = -1, bool keepEdits = false);
    /** Whether an openLater has not applied yet. Message thread. */
    [[nodiscard]] bool opening() const { return loader_.busy(); }

    // --- morph ---------------------------------------------------------------

    /** **A Morph is a signed depth per source per control**, and it is program
        state rather than a parameter. Ticket 13.

        Not a parameter for the reason the hardware gives: depth is set by
        holding MORPH ASSIGN and moving the control, not by automating a
        separate knob. Three sources over the panel's level controls would also
        put a few hundred more entries in a host's list, most of them zero.

        Levels only. An offset on a cap is a step and on a list is a jump;
        neither is a morph, and the panel's own red outlines on the Stage
        photographs ring knobs. */
    // `id` is one of the controls the constructor gives an entry (MASTER LEVEL, and the Morph
    // targets a Stage program's import writes); any other id is ignored, so the audio thread
    // never reads a map that grows.
    void setMorphDepth(nordvst::panel::MorphSource, const juce::String& id,
                       float depth);
    // Writes what an import or SOUND INIT gives, values then Morphs, as given: no GROUP or GLOBAL shares it.
    void writeImported(std::initializer_list<const nordvst::panel::Imported*> imports);
    [[nodiscard]] float morphDepth(nordvst::panel::MorphSource,
                                   const juce::String& id) const;
    /** Whether MORPH ASSIGN takes parameter `id`: one of the manual's destinations (p. 38), MASTER LEVEL not among them. */
    [[nodiscard]] bool morphable(const juce::String& id) const { return id != "master.level" && morphOf(id) != nullptr; }
    /** Layer parameter `id` and its Morphs, its sources as its layer hears them; an empty one when no Morph moves it. */
    [[nodiscard]] nordvst::panel::Morph morph(const juce::String& id) const;
    /** Clears every Morph of `source`, for every layer (CLEAR MORPH, manual p. 39). */
    void clearMorphs(nordvst::panel::MorphSource source);

    /** Where each source is right now, 0 .. 1, as the last message of any channel set it. Driven by MIDI. */
    [[nodiscard]] float morphSource(nordvst::panel::MorphSource) const;
    /** The panel's layers with a level ladder: PIANO A and B, SYNTH A, B and C, rack::kLadders' order. */
    static constexpr int kMeteredLayers = 5;
    /** Layer `i`'s highest output sample since the last call, after its fader and its own
        effects, before the GLOBAL ones and MASTER LEVEL. One reader: the editor. */
    [[nodiscard]] float takeLayerPeak(int i) { return layerPeak_[std::size_t(i)].exchange(0.0f, std::memory_order_relaxed); }

    /** Layer `i`'s deepest COMP reduction since the last call (Rack::takeReduction). One reader: the editor. */
    [[nodiscard]] float takeLayerReduction(int i) { return layerReduction_[std::size_t(i)].exchange(0.0f, std::memory_order_relaxed); }

    /** The layer whose effects the panel edits (FX FOCUS, then its section's FX layer focus), in the
        metered layers' order. */
    [[nodiscard]] int fxFocusedLayer() const;

    // --- the panel's parameters ---------------------------------------------

    /** One parameter per control the panel carries, built from
        `PanelLayout.h` — the same generated table the editor paints. That is
        the whole point of it: a host automating `piano.timbre` is automating
        the control the drawing calls `piano.timbre`, and the two cannot drift
        because neither is written by hand.

        **None of them is read by anything yet.** The audio path is the sample
        player and the sample player has no idea these exist. They are declared
        so the panel's controls are real — a host sees them, a session saves
        them — and wiring each to what it should do is the work after this. */
    juce::AudioProcessorValueTreeState& state() { return state_; }
    // Why the WAVE type's tables are not there, or empty (ticket 08).
    [[nodiscard]] const std::string& waveBankError() const { return waveBank_.error; }
    // W2 WAVE TABLE's tables, or why they are not there (wave2-port ticket 90).
    [[nodiscard]] const nordvst::synth::w2::WaveTableImage& w2Tables() const { return w2Tables_; }
    // W2 FM's words, or why they are not there (wave2-port ticket 96).
    [[nodiscard]] const nordvst::synth::w2::FmBank& w2Fm() const { return w2Fm_; }
    // False below 44.1 kHz, where there is no F: SYNTH is silent in both modes.
    [[nodiscard]] bool synthSounds() const { return synthAtF_.load(); }

    /** Notes the Standalone's computer keyboard plays (PluginEditor), merged
        into the host's MIDI at the top of each block. A stopgap until a MIDI
        input works there. */
    juce::MidiKeyboardState& keyboard() { return keyboard_; }

    /** The host's tempo, which the Master Clock follows; 0 while it gives none. */
    [[nodiscard]] double hostTempo() const { return hostBpm_.load(); }
    /** Which quarter note of four the Master Clock is on, 0 to 3. */
    [[nodiscard]] int clockBeat() const { return clockBeat_.load(); }

    /** Blocks rendered so far: whether the audio device is calling at all. */
    [[nodiscard]] std::uint32_t blocksRendered() const { return blocks_.load(); }
    /** Blocks played silent because a load held the swap lock (processBlock's try_lock failed). */
    [[nodiscard]] std::uint32_t blocksDropped() const { return dropped_.load(); }

    static juce::AudioProcessorValueTreeState::ParameterLayout panelLayout();

private:
    /** The saved state's format: 3 since ticket 19, whose SYNTH parameters are a layer's
        (`synth.a.attack`); 4 since ticket 21, whose SYNTH effects are a layer's
        (`synth.a.mod2.rate`); 5 since KB ZONE, whose zones are the firmware's codes; 6 since ticket 23,
        whose MOD 1, MOD 2 and AMP have a GLOBAL flag. A state from
        before opens what changed on its defaults (the user's decision 2 of 2026-12-03: no
        migration). 7 since PIANO A and B hold a piano each (`piano.a.touch`): one from before is
        rewritten to sound as it did (splitPiano; the user's decision of 2026-12-16). 8 since KB HOLD
        is the SYNTH section's: one from before keeps which layers hold (joinKbHold). 9 since SUSTPED
        and PSTICK act: one from before holds SUSTPED off, unread, and opens with it on, its pedal as
        it was, and PSTICK on its defaults. 10 since TRANSP acts: one from before opens with it off. */
    static constexpr int kStateVersion = 10;
    static constexpr int kPianoLayers = int(std::size(nordvst::panel::kPianoLayers));
    static constexpr int kSynthLayers = nordvst::synth::SynthLayers::kLayers;
    // The rack's layers: PIANO A and B, then SYNTH A, B, C from kSynthRack.
    static constexpr int kSynthRack = nordvst::fx::Rack::kSynth;
    static_assert(kPianoLayers == kSynthRack && nordvst::fx::Rack::kLayers == kSynthRack + kSynthLayers
                  && nordvst::settings::kLayers == nordvst::fx::Rack::kLayers);   // the settings page's layers are the rack's

    // The layer SYNTH FOCUS chooses, 0..2.
    [[nodiscard]] int focusedLayer() const;
    // The layer PIANO FOCUS chooses, 0 or 1.
    [[nodiscard]] int focusedPiano() const;
    // Both sections' focused layers: where a sound goes.
    struct Focused { int piano, synth; };
    [[nodiscard]] Focused focused() const { return {focusedPiano(), focusedLayer()}; }
    // Layer `layer` of whichever section a file is for, -1 its focused one.
    [[nodiscard]] Focused at(int layer) const { return layer < 0 ? focused() : Focused{layer, layer}; }

    /** Read every wired parameter and set the engine from it. */
    void applyPanel();

    /** The gain KB ZONE gives a key on a layer whose zone code is `code`, under SPLIT and the
        program's split points: 0 outside its range, the firmware's crossfade at a point, else 1. */
    [[nodiscard]] float zoneGain(const std::atomic<float>* code, const nordvst::zones::Split& split, bool splitOn,
                                 int note) const;

    /** Where the block goes: the main output, and each layer's, the main one unless it is apart
        (projectSettings) and the host gave its bus. */
    struct Outputs {
        nordvst::fx::Rack::Layer main;
        nordvst::fx::Rack::Outputs layers;
        [[nodiscard]] Outputs from(std::size_t frame) const;   // the same, `frame` frames on
        [[nodiscard]] bool apart(int layer) const { return layers[std::size_t(layer)].left != main.left; }
    };
    /** Renders both sections for `frames` frames, each into its own layer of
        the rack, which runs the layer effects and adds them into their
        outputs, MASTER LEVEL on each. With `play` false the sections stay
        silent and the rack only releases what it holds. */
    void renderSections(const Outputs& outs, std::size_t frames, bool play = true);
    /** Whether layer `layer` plays a note on MIDI channel `channel`. */
    [[nodiscard]] bool heard(int layer, int channel) const {
        return nordvst::settings::heard(channel_[std::size_t(layer)].load(std::memory_order_relaxed), channel);
    }
    /** The role the settings page gives pedal `pedal` (of settings::kPedalControllers): safe on the audio thread. */
    [[nodiscard]] static nordvst::settings::Role pedalRole(std::size_t pedal);
    /** The layers that hear MIDI channel `channel`, each by heard(). */
    using Hearing = std::bitset<nordvst::settings::kLayers>;
    [[nodiscard]] Hearing hearing(int channel) const;
    /** A press of pedal `pedal` (of settings::kPedalControllers) by its role, or its release by the role it
        was pressed with, on each layer `hears` marks: a role changed under the pedal still lets go of
        what the press held. */
    void pedal(std::size_t pedal, const Hearing& hears, bool down, int at);
    void pumpPedal(int layer, bool down);   // MOD 1's PED: a press ducks the layer's PUMP
    void releasePedals();        // the settings page's pedals up, nothing held (prepare, PANIC)
    /** The key-up of `key` on layer `layer` (places::kPlaces' order). */
    void endKey(int layer, int key, int at);
    // One MIDI message of the block, at its sample (processBlock has rendered up to it, holding
    // swap_).
    void handleMidi(const juce::MidiMessage& message, int at);   // `at`: its frame of the block
    // A SYNTH key-up of `layer` past its KB HOLD: out of its arpeggiator's pool, and to its section
    // with RUN off.
    void synthKeyUp(int layer, int note, int at);
    /** `key` comes up on SYNTH layer `layer`: the note it went down on ends, KB HOLD allowing. */
    void endSynthKey(int layer, int key, int at);
    // Runs `swap`, a load's exchange of a layer's sound, between two blocks: the audio thread itself, as its
    // next block starts, or this thread under swap_ when no audio runs. A load that only took swap_ got it as
    // a block ended, and the next block, when it followed at once, found it held and played silent. `swap`
    // runs on the audio thread: it exchanges pointers, and neither allocates nor frees.
    void swapSound(const std::function<void()>& swap);
    // Swaps `instrument` (none: silence) and its name into SYNTH layer `layer` (swapSound).
    void setLayerInstrument(int layer, std::unique_ptr<nordvst::nsmp::Instrument> instrument,
                            const juce::String& name);

    /** A control's position with its Morphs added, at layer `layer`'s sources (kAnyChannel: MASTER LEVEL's). */
    [[nodiscard]] float morphedValue(const std::atomic<float>* raw, const std::array<float, 3>* depths, int layer) const;
    /** Morph source `source` as layer `layer` hears it (kAnyChannel: from every channel). */
    [[nodiscard]] float morphSource(nordvst::panel::MorphSource source, int layer) const {
        return morphSource_[std::size_t(layer)][std::size_t(source)].load();
    }
    /** morph_'s entry for `id`, or nullptr: a pointer that stays valid (no key is added or
        removed after the constructor). */
    [[nodiscard]] const std::array<float, 3>* morphOf(const juce::String& id) const;

    // Held by unique_ptr so a newly loaded instrument can replace the old one
    // without the audio thread ever seeing a half-built object. One a SYNTH layer.
    std::array<std::unique_ptr<nordvst::nsmp::Instrument>, kSynthLayers> instrument_;
    mutable std::mutex swap_;
    // swapSound's: the exchange the next block makes, on the stack of the load that waits for it.
    struct Swap {
        const std::function<void()>& make;
        std::atomic<bool> made{false};
    };
    std::mutex swaps_;   // one load's at a time
    std::atomic<Swap*> swapping_{nullptr};
    std::atomic<std::uint32_t> lastBlockMs_{0};   // when the last block started (Time::getMillisecondCounter)
    std::atomic<std::uint32_t> silentMs_{50};     // no block for this long: no audio runs (prepareToPlay)
    // What the editor shows of the loaded sounds, under their own lock, which the audio thread never
    // takes. A load writes them once its sound is in.
    mutable std::mutex names_;
    std::array<juce::String, kSynthLayers> loadedName_;
    std::array<juce::String, kPianoLayers> pianoName_;
    std::array<PianoOffers, kPianoLayers> pianoOffers_;
    juce::MidiKeyboardState keyboard_;
    std::atomic<std::uint32_t> blocks_{0};
    std::atomic<std::uint32_t> dropped_{0};
    // The MIDI of the blocks dropped since the last that played, at sample 0 in their order:
    // played at the start of the next block that plays, so a key-up in a dropped block still
    // releases its key. Audio thread only; its room is reserved in prepareToPlay.
    juce::MidiBuffer carried_;

    // Declared after the members it does not touch and before nothing: the
    // tree owns its parameters and the host queries them from construction, so
    // it is built in the initialiser list rather than filled in later.
    juce::AudioProcessorValueTreeState state_;

    // Looked up once and read atomically per block. `getParameter` walks a
    // list and allocates a String to compare — neither belongs on the audio
    // thread, and a per-block lookup of 84 ids would be most of the block.
    std::atomic<float>* masterLevel_ = nullptr;
    // MASTER LEVEL, on the layers' sum: the main output's, then each layer's own (the settings page's
    // outputs, which it acts on too: the user's decision of 2026-12-19)
    std::array<nordvst::fx::Master, 1 + nordvst::fx::Rack::kLayers> masters_;
    // projectSettings, read on the audio thread
    std::array<std::atomic<int>, nordvst::settings::kLayers> channel_{};
    std::array<std::atomic<bool>, nordvst::settings::kLayers> apart_{};
    // the MIDI channel of each layer's last note-on of each key, 0 once the key has ended: its key-up is
    // that channel's, whatever the layer's channel has become since; audio thread only
    std::array<std::array<std::uint8_t, 128>, nordvst::fx::Rack::kLayers> struckOn_{};
    // Each layer's pedals: a pedal's message reaches the layers that hear its MIDI channel, as a note
    // does (the Stage 4's channel per layer, the user's decision of 2026-12-19). A layer whose channel
    // changes under a pedal keeps it until a message of its new channel, or PANIC. Audio thread only.
    struct LayerPedals {
        // CC 64, down or up: applyPanel hands it to the layer if its SUSTPED is on. Switched off under
        // the pedal, a layer lets its held notes go, and switched on it takes the pedal as it is
        // (ASSUMED: the ARM's reader of the switch is not traced).
        bool sustain = false;
        bool soft = false;                     // Una Corda (Pedals.h)
        nordvst::pedals::Sostenuto sostenuto;  // Pedals.h
        std::array<nordvst::settings::Role, nordvst::settings::kPedalControllers.size()> pressedAs{
            nordvst::settings::Role::off, nordvst::settings::Role::off};
        int pumpPresses = 0;                   // MOD 1's PED: PUMP's presses of CC 87
        bool pumpDown = false;
    };
    std::array<LayerPedals, nordvst::settings::kLayers> pedals_{};
    std::atomic<bool> masterLoaded_{false};     // a state brought its own: no glide to it
    std::atomic<float>* bypass_ = nullptr;
    bool hostBypassed_ = false;   // inside processBlockBypassed; audio thread only
    std::atomic<float>* splitOn_ = nullptr;
    std::atomic<int> delayTaps_{0};
    std::atomic<float>* fxOn_ = nullptr;   // LAYER EFFECTS ON: off, every unit is, whatever its own ON says
    std::atomic<float>* kbHold_ = nullptr;   // KB HOLD, the SYNTH section's
    std::atomic<float>* synthFocus_ = nullptr;   // SYNTH FOCUS: A, B, C
    // The Master Clock (patch-nav ticket 21): on the host's tempo when it gives one, as an incoming MIDI
    // clock takes the Stage 4's over (manual p. 40), else on the program's; moved on a block at a time.
    void readClock(int frames);
    /** The clock's position at frame `at` of the block, to what follows it. */
    void putClock(int at, bool jumped);
    /** Keyboard Sync, by the layers' keys, as the firmware's listeners have it (0xC01215C0 for SYNTH, 0xC0121754
        and 0xC01243DC for the others; read, not run): a layer that uses the Master Clock counts from its first key
        down to its last one up, SYNTH's behind KB HOLD: a key it keeps is down. The clock may restart (KBS) as the
        first of them starts to count. */
    void layerKey(int layer, int note, bool down, int at);
    void noKeys(int layer, int at);   // the layer's keys up
    void noKeys(int at);              // every layer's
    /** Whether rack layer `layer` has what the firmware counts on MST CLK: ARP, LFO, or a MOD 1 that is on and reads
        the clock (0xC011E0DC, 0xC011F0B0). DELAY is not looked at. */
    [[nodiscard]] bool onClock(int layer) const;
    std::array<std::bitset<128>, nordvst::fx::Rack::kLayers> layerKeys_;   // the keys each layer has down
    unsigned counting_ = 0;                                                // the layers that count, a bit each
    std::atomic<float>*clockTempo_ = nullptr, *clockKeys_ = nullptr;   // clock.tempo, clock.kbs
    std::atomic<double> hostBpm_{0.0};
    std::atomic<int> clockBeat_{0};
    nordvst::fx::MasterClock clock_;
    // A morphable knob: its parameter and its Morph depths (morphOf), resolved once.
    struct Knob {
        std::atomic<float>* raw = nullptr;
        const std::array<float, 3>* depths = nullptr;
    };
    [[nodiscard]] float knob(const Knob& k, int layer) const { return morphedValue(k.raw, k.depths, layer); }
    // A SYNTH layer's parameters, `synth.<layer>.<name>` (ticket 19; the knobs of tickets 03 to 17):
    // the knobs MORPH moves as Knob, with their depths, the rest as their raw value.
    struct SynthParams {
        juce::String prefix;   // `synth.a.`: a Morph's id is the prefix and the name
        std::atomic<float>*on, *pan, *mode, *ampEnvVel, *ampEnvSus, *ampEnvTransient, *skipAtk, *fenvSus, *fenvInv, *oscEnvMode;
        Knob level, attack, decay, release;
        // the Wave 2's mod wheel directions (wave2-port ticket 66)
        std::atomic<float>*oscWheel, *filterWheel, *lfoWheel;
        // SAMPLES' sample filter (wave2-port ticket 75)
        std::atomic<float>*smpFltOn, *smpFltType, *smpFltKbd;
        Knob smpFltFreq, smpFltVel;
        // FILTER and its envelope (ticket 04), FILTER ON (ticket 15), DRIVE (ticket 20)
        std::atomic<float>*filterOn, *filterType, *filterKbd, *filterDrive, *filterVel;
        Knob filterFreq, filterRes, filterEnv, filterAttack, filterDecay, filterRelease;
        // the oscillator (tickets 05 to 07, 15): OSC CTRL, the wave, its envelope, UNISON, the tunes
        std::atomic<float>*oscType, *oscCat, *oscWave, *oscEnvPitch, *oscEnvVel, *unison, *oscDual, *tuneCoarse, *tuneFine;
        Knob oscCtrl, oscEnvAttack, oscEnvDecay, oscEnvRelease, oscEnvAmt;
        // VOICE and its priority, GLIDE, VIBRATO and its menu, OCTAVE SHIFT (ticket 12)
        std::atomic<float>*voiceMode, *voicePrio, *vibrato, *vibratoDelay, *octave;
        Knob glide, vibratoRate, vibratoAmount;
        // the LFO (ticket 13)
        std::atomic<float>*lfoWave, *lfoDest, *lfoClock;
        Knob lfoRate, lfoAmount;
        // the arpeggiator (ticket 14), and the layer out of KB HOLD
        std::atomic<float>*arpRun, *arpMode, *arpDir, *arpZigzag, *arpPattern, *arpClock, *arpKbSync, *kbExclude;
        std::atomic<float>*sustped, *pstick, *bendRange;   // SUSTPED, PSTICK and its range
        Knob arpRate, arpRange;
        std::atomic<float>*zone;   // KB ZONE's code
    };
    std::array<SynthParams, kSynthLayers> synthParams_{};
    bool sectionWired_ = false;              // every SYNTH parameter above found (the constructor)
    // The SYNTH section's layers, ANALOG or SAMPLES each (analog-port tickets 03, 11, 19), rendered
    // at F into the rack's SYNTH layer, one voice pool for the three.
    nordvst::synth::SynthLayers synth_;
    // A layer's keys go through its KB HOLD, then its arpeggiator: with RUN off it passes them on
    // to the layer (noteOn, noteOff); with RUN on they are its own and its steps play the layer
    // (trigger, untrigger), on their host sample between the MIDI events.
    std::array<nordvst::synth::KbHold, kSynthLayers> hold_;
    std::array<nordvst::synth::KeyNotes, kSynthLayers> synthKeys_;   // each key's note, ahead of KB HOLD
    // TRANSPOSE (manual p. 40), the semitones every layer's notes move by: after KB ZONE, which tests the key
    // played, and before KB HOLD and the arpeggiator (VERIFIED, unicorn run: tools/ndm1_transpose_oracle.py).
    std::atomic<float>*transpOn_ = nullptr, *transpValue_ = nullptr;   // transp.on, transp.value
    [[nodiscard]] int transposition() const;
    std::array<nordvst::synth::Arpeggiator, kSynthLayers> arp_;
    // PIANO ON and SYNTH ON: off, a section starts no key. Those held sound on to their key-up, and KB HOLD's
    // notes on (VERIFIED, unicorn run: docs/references.md).
    std::atomic<float>*pianoSection_ = nullptr, *synthSection_ = nullptr;
    // The WAVE type's 46 tables, read once from the user's OS image (ticket 08), immutable
    // afterwards; unavailable without it, and waveBankError() says why.
    // One bank for every instance of the process (loaded by the first).
    const nordvst::synth::WaveBank& waveBank_;
    const nordvst::synth::w2::WaveTableImage& w2Tables_;   // W2 WAVE TABLE's, read and shared likewise
    const nordvst::synth::w2::FmBank& w2Fm_;               // W2 FM's words, likewise
    juce::SharedResourcePointer<nordvst::RackImages> rackImages_;   // kept for the next window, while an instance lives
    std::atomic<bool> synthAtF_{true};   // the host rate has an F (44.1 kHz and up)
    void applyMode();

    // Depths by control id, three to a control. A map rather than a vector
    // because most controls have none and the audio thread only reads the ones
    // it asks for by name — once, at construction, into the pointers above.
    std::unordered_map<juce::String, std::array<float, 3>> morph_;
    const std::array<float, 3>* masterMorph_ = nullptr;   // morph_'s MASTER LEVEL entry
    juce::String importNote_;   // importNote()
    juce::String programName_;  // programName()
    // edited(): hears every parameter a program stores but the FOCUS ones, on the thread that changes it
    struct Edits final : juce::AudioProcessorValueTreeState::Listener {
        std::atomic<bool> any{false};
        void parameterChanged(const juce::String&, float) override { any = true; }
    } edits_;
    std::array<juce::File, kSynthLayers> synthPreset_;
    std::array<juce::File, kPianoLayers> pianoPreset_;
    void forgetPresets();
    void openState(juce::ValueTree state);   // as setStateInformation; an invalid one changes nothing
    // The Morph sources (CC 1, channel pressure, CC 11) as each layer hears them, by its MIDI channel
    // (the user's decision of 2026-12-19, as the Stage 4's channel per layer), and at kAnyChannel as
    // every channel sets them, for MASTER LEVEL, which belongs to no layer.
    static constexpr int kAnyChannel = nordvst::settings::kLayers;
    std::array<std::array<std::atomic<float>, 3>, nordvst::settings::kLayers + 1> morphSource_{};
    // Polyphonic aftertouch, each held key's pressure as each layer hears it (kAnyChannel: every
    // channel's): the aftertouch source is the hardest pressed, as the user decided on 2026-12-19 (no
    // per-note modulation; the Stage 4's reading of it is not known). A key-up takes its pressure away.
    // Audio thread only.
    std::array<std::array<std::uint8_t, 128>, nordvst::settings::kLayers + 1> keyPressure_{};
    // keyPressure_ and the aftertouch source of `row`: true when the source moved
    bool pressKey(int row, int key, int value);

    std::array<std::atomic<float>, kMeteredLayers> layerPeak_{};   // takeLayerPeak
    std::array<std::atomic<float>, kMeteredLayers> layerReduction_{};   // takeLayerReduction
    static_assert(kMeteredLayers == nordvst::fx::Rack::kLayers);   // in the rack's order
    // PANIC (manual p. 40), asked for by `plugin.panic` put on, done at the next block that plays:
    // every key, KB HOLD, arpeggiator and pedal let go, every voice and effect tail silent, and the
    // Morph sources back at 0. ASSUMED past the manual's "All Notes Off" and "reset incoming CC
    // messages": that the tails stop with the voices, and that the reset is to 0.
    std::atomic<bool> panic_{false};
    void panic();

    // The pitch wheel, -1 .. 1, for the layers whose PSTICK is on: SYNTH's over its range, PIANO's over 2
    // semitones (manual pp. 23, 28). Linear in semitones and unsmoothed, ASSUMED: the firmware's path
    // from the stick to the voices is not traced. Each layer's, from its MIDI channel. On the audio thread.
    std::array<float, nordvst::settings::kLayers> bend_{};

    void publishPeaks();   // the block's, and its reductions, from the rack

    // PIANO's layers A and B: each its own engine, swapped under the same lock as SYNTH's, and its
    // parameters, `piano.<layer>.<name>`.
    struct PianoLayer {
        std::unique_ptr<nordvst::npno::StreamedPiano> piano;
        nordvst::nsmp::Player player;
        nordvst::synth::KeyNotes keys;
        std::atomic<float>*on = nullptr, *octave = nullptr, *touch = nullptr, *timbre = nullptr, *dynComp = nullptr,
            *unison = nullptr, *softRelease = nullptr, *zone = nullptr, *sustped = nullptr, *pstick = nullptr;
        Knob level;
    };
    std::array<PianoLayer, kPianoLayers> pianos_;
    std::atomic<float>* pianoFocus_ = nullptr;   // PIANO FOCUS: A, B
    std::atomic<std::uint32_t> split_{nordvst::zones::pack({})};   // split()
    std::array<std::atomic<int>, kSynthLayers> keptPattern_{1, 1, 1};   // keptPattern()
    // Its LEVEL through the firmware's law, its ON out too: what it holds sounds on (handleMidi).
    [[nodiscard]] float pianoGain(const PianoLayer& p, int layer) const;

    // The layer effects (tickets 21 of both maps): PIANO A and B are layers 0 and 1, SYNTH A, B and C
    // layers 2 to 4.
    // Each layer renders into its own so its chain sees it alone. MOD 1, MOD 2 and AMP SIM/EQ are
    // set from `<layer>.mod1.*`, `<layer>.mod2.*` and `<layer>.amp.*` (`piano.a.`, `synth.a.` ..),
    // which the panel's parts edit for the layer FX FOCUS lights.
    nordvst::fx::Rack rack_;
    struct ModParams {
        std::atomic<float>*on, *type, *variation;
        Knob rate, amount;
        // kFx1Type / kFx2Type: the list's index and VARIATION
        [[nodiscard]] int firmwareType() const {
            return nordvst::fx::Mod2::type(int(type->load() + 0.5f), variation->load() > 0.5f);
        }
    };
    std::array<ModParams, nordvst::fx::Rack::kLayers> mod1_{}, mod2_{};
    std::array<std::atomic<float>*, nordvst::fx::Rack::kLayers> mod1Clock_{};   // MOD 1's MST CLK
    // MOD 1's PED: WAH's control pedal (PUMP's presses are each layer's, pedals_). Audio thread only.
    std::array<nordvst::fx::WahPedal, nordvst::fx::Rack::kLayers> wahPedal_{};
    // AMP SIM/EQ from `<layer>.amp.*`: GAIN is the EQ's MID (`amp.mid`).
    struct AmpParams {
        std::atomic<float>*on, *type, *variation, *bass, *mid, *treble;
        Knob drive, freq;
    };
    std::array<AmpParams, nordvst::fx::Rack::kLayers> amp_{};
    // DELAY from `<layer>.delay.*`.
    struct DelayParams {
        std::atomic<float>*on, *effects, *variation, *filter, *pingpong, *analog;
        Knob tempo, feedback, mix;
        std::atomic<float>* mstclk;
    };
    std::array<DelayParams, nordvst::fx::Rack::kLayers> delay_{};
    // fx::Delay's effect and filter for each option of the panel's lists
    std::array<int, 6> delayEffect_{};
    std::array<int, 4> delayFilter_{};
    // COMP from `<layer>.comp.*`. FAST is stored and read by nothing: the
    // firmware ignores kCmpResponse.
    struct CompParams {
        std::atomic<float>*on, *amount;
    };
    std::array<CompParams, nordvst::fx::Rack::kLayers> comp_{};
    // REVERB from `<layer>.reverb.*`; VARIATION is VAR | CHORALE.
    struct ReverbParams {
        std::atomic<float>*on, *type, *variation, *color;
        Knob mix;
    };
    std::array<ReverbParams, nordvst::fx::Rack::kLayers> reverb_{};

    // GROUP, GLOBAL and the FX layer focus (tickets 21, 23). GROUP and GLOBAL share settings by
    // writing them: an edit of a layer's unit under its section's GROUP writes the section's other
    // layers', an edit of a unit under its GLOBAL writes every layer's, GROUP put on copies the section's
    // FX-focused layer's units to its others, and a GLOBAL put on or off copies the FX-focused layer's unit to
    // every layer, as the manual has it for GLOBAL off (parameterChanged). A program or a state
    // loads its blocks as stored (loading_). What plays under GLOBAL is the FX-focused layer's unit
    // (the one the panel shows) as the rack's one unit on the layers' sum (fx::Rack::setGlobal).
    std::atomic<float>* fxFocus_ = nullptr;   // PIANO or SYNTH
    // by section, PIANO and SYNTH (kFocusLayers' order): its FX layer focus
    std::array<std::atomic<float>*, 2> fxLayerFocus_{};
    // The GROUPs: PIANO's and SYNTH's effects (the same order), then from kFirstSynthGroup on FILTER's, the LFO's
    // and the arpeggiator's (panel::SynthGroup, patch-nav ticket 18), whose values the three SYNTH layers share.
    // Each shares its Morphs too.
    static constexpr int kFirstSynthGroup = 2;
    static constexpr std::array<const char*, 5> kGroupIds{
        nordvst::panel::kPianoFxGroupParameter, nordvst::panel::kSynthFxGroupParameter, nordvst::panel::kSynthGroupParameters[0],
        nordvst::panel::kSynthGroupParameters[1], nordvst::panel::kSynthGroupParameters[2]};
    static_assert(kGroupIds.size() == kFirstSynthGroup + std::size(nordvst::panel::kSynthGroupParameters));
    std::array<std::atomic<float>*, kGroupIds.size()> group_{};
    // one a unit, in the chain's order (kFxGlobalParameters, fx::Rack::Unit)
    std::array<std::atomic<float>*, nordvst::fx::Rack::kUnits> fxGlobal_{};
    static_assert(std::size(nordvst::panel::kFxGlobalParameters) == nordvst::fx::Rack::kUnits);
    // every parameter a GROUP shares, by its name in the layer: the effects' (`mod2.rate`), then SYNTH's own
    // (`filter.freq`), null for PIANO
    std::vector<juce::String> sharedNames_;
    std::array<std::vector<juce::RangedAudioParameter*>, nordvst::fx::Rack::kLayers> sharedParams_;
    std::unordered_map<juce::String, std::pair<int, int>> sharedIndex_;   // id: (layer, name)
    std::vector<int> synthGroupOf_;   // by name: its GROUP from kFirstSynthGroup on, or -1 for an effect's
    std::vector<int> globalOf_;   // by name: its GLOBAL flag (fxGlobal_'s index), or -1
    std::array<std::atomic<bool>, kGroupIds.size()> groupOn_{};   // each GROUP at the last change seen
    void readGroups();
    std::atomic<bool> loading_{false};     // a state, a program, a preset or SOUND INIT is being written: no sharing
    void parameterChanged(const juce::String& id, float value) override;
    // Sharing writes other parameters, and JUCE holds a parameter's lock while it tells of its change. So only
    // the message thread shares: the audio thread doing it too, each held what the other waited for and Live
    // froze (2026-12-17). A change the host makes there is kept in late_, by the parameter's index, and shared
    // from timerCallback, once the edits made here, whose echoes the host also sends there, are kEchoMs old.
    static constexpr juce::uint32 kEchoMs = 250;
    void share(const juce::String& id, float value);
    void timerCallback() override;
    std::vector<int> takeLate();
    std::vector<std::atomic<bool>> late_;
    std::atomic<bool> anyLate_{false};
    bool sharing_ = false;          // the message thread's, as sharedAt_: share's own writes share nothing
    juce::uint32 sharedAt_ = 0;     // when parameterChanged last shared
    // A section's rack layers, `first` up to `end`.
    struct Section { int first, end; };
    static constexpr std::array<Section, 2> kSections{{{0, kSynthRack}, {kSynthRack, nordvst::fx::Rack::kLayers}}};
    static constexpr Section kEvery{0, nordvst::fx::Rack::kLayers};
    // The rack layer of section `s`'s FX layer focus.
    [[nodiscard]] int fxFocusedIn(int s) const;
    // The GROUP whose flag `id` is, -1 for any other; GROUP `g`'s layers; the GROUP of name `n` in `layer`,
    // and the layers that one shares it with now, by GLOBAL or GROUP.
    static int groupIndex(const juce::String& id);
    static constexpr Section sectionOfGroup(int g) { return kSections[g == 0 ? 0 : 1]; }
    [[nodiscard]] int groupOf(int layer, int n) const;
    [[nodiscard]] Section sharedWith(int layer, int n) const;
    // Rack layer `source`'s values into the others: one name into `to`'s, unit `unit`'s (fx::Rack::Unit)
    // into every layer, GROUP `g`'s into its section's; the last three its Morphs too, as the firmware's presses do.
    void copyShared(int source, Section to, int n);
    void copyWithMorphs(int source, Section to, int n);
    void copyUnit(int source, int unit);
    void copyGroup(int source, int g);

    juce::File patchFolder_;   // a test's (setPatchFolder); none: the settings page's

    // openLater's sounds, decoded on the loader's worker ahead of the load that takes them, by the
    // file's full path. Under their own lock: the worker fills them, the message thread takes.
    std::mutex decoded_;
    std::map<juce::String, std::unique_ptr<nordvst::nsmp::Instrument>> decodedSamples_;
    // a multimap: both layers may play the same piano, a decode each
    std::multimap<juce::String, std::unique_ptr<nordvst::npno::StreamedPiano>> decodedPianos_;
    // The piano loadPiano last replaced in a layer, by its name, under the same lock: loading it again
    // takes it back instead of decoding it. One piano's heads and loops, and its streamer, kept.
    std::unique_ptr<nordvst::npno::StreamedPiano> recentPiano_;
    juce::String recentPianoName_;
    // Decodes, into the maps above, every sound loading `file` will load that is not loaded yet:
    // the sample, the piano, a section preset's one of them, or a program's samples and pianos. Worker
    // thread. `at`: the focuses when it was asked for.
    void decodeAhead(const juce::File& file, Focused at);
    bool importStagePreset(const juce::File& file, Focused at);
    // importStageProgram's and importStagePreset's: the file read, if it is of the kind asked for
    // (else importNote_ says why not); the library's sound of a hash loaded, unless it is already.
    std::optional<nordvst::ns4::Program> readStage(const juce::File& file, bool preset);
    bool loadSampleByHash(std::uint32_t hash, int layer);
    bool loadPianoByHash(std::uint32_t hash, int layer);
    // The decoded sound for `file` out of `from` (one of the maps), or nullptr: the load then
    // decodes it itself.
    template <class Sounds>
    typename Sounds::mapped_type takeDecoded(Sounds& from, const juce::File& file) {
        std::lock_guard<std::mutex> lock(decoded_);
        const auto it = from.find(file.getFullPathName());
        if (it == from.end()) return nullptr;
        auto taken = std::move(it->second);
        from.erase(it);
        return taken;
    }
    // Last: destroyed first, so its worker is joined while everything it touches still exists.
    nordvst::LatestJob loader_{[](nordvst::LatestJob::Task t) { juce::MessageManager::callAsync(std::move(t)); }};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NordVstProcessor)
};
