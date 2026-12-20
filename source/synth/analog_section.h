#pragma once
// The SYNTH section in ANALOG mode (analog-port ticket 03): a pool of voices
// (analog_voice.h, eight to a group) rendered at the firmware's stage rate 2F,
// their sum
// brought down to F through RateMatch's own down kernel at a ratio of 2
// (synth-analog ticket 09; decimator.h, eight F frames to a register), then the 0.979 gain de-zipper at F (gain_dezip.h,
// ASSUMED on ANALOG), and handed to the rack's SYNTH layer at F. latencyF()
// is the decimator's delay, for Rack::feedAtF.
//
// Engine-only, taken as explicit exceptions (synth-analog ticket 05): the voice
// going idle once released below kIdle.
//
// The voices (analog-port ticket 19): every new voice takes a slot of the Stage 4's pool of 48
// (voice_pool.h), the firmware's allocation and stealing, shared by the layers of a SynthLayers
// (synth_layers.h) or the section's own when it plays alone. The section keeps 48 voices of its
// own, the first idle one taken, so a layer's voices pack into its first groups; the slot names
// which. A stolen voice fades out, and the one that takes its slot starts when it has (adr.h
// kStealRecord, VERIFIED run): up to 5.07 ms later, dropped if its key is up by then (VERIFIED
// run; a known gap: the DSP then stops the fade, and the old voice releases from there). In SAMPLES
// the same law is ASSUMED: its voices run on another DSP, not traced. So as many again may be fading:
// the section has twice the voices. A voice still waiting gives a steal the level 0 (ASSUMED). The level byte a steal reads is round(127 x the voice's
// amp envelope level), clamped 0..127 (ASSUMED, the user's approval of 2026-12-03: the DSP's own
// byte is not decoded). A second note-on of a key held down does nothing in poly (VERIFIED on the
// harness); MONO and LEGATO keep the engine's (a held key's note-on plays again). A MONO or LEGATO
// note on its kept voice keeps its slot, a key-off stroke takes one (both ASSUMED).
//
// The layer's LEVEL and PAN (ticket 19): (v / 127)^2 at the gain, then the left channel times
// (1 - x)(3 + x) / 3 and the right times (1 + x)(3 - x) / 3, x = PAN / 60 (the words VERIFIED,
// nd-matrix-1 synth-knob-laws.csv, all 120 values; where they apply INFERRED: the layer's sums
// after the voices). At PAN 0 both are 1 exactly.
// Each voice builds its own cutoff every call from the shared filter knobs
// (analog_voice.h, ticket 04), and plays the panel's wave (ticket 05).
//
// Settings come in the firmware's units; the panel converts.
//
// SAMPLES (analog-port ticket 11, synth-analog ticket 06): the same pool of
// voices plays a sample instrument's strokes at F, as SY1SY2 does, through
// the same filter and envelopes (analog_voice.h renderSampleLanes); the sum
// skips the decimator and goes to the gain de-zipper at F. Kept from
// nsmp::Player: the zone by key and velocity, the pitch from its root,
// Hermite reads, the loop (nsmp::Playback), and the key-off
// strokes, played at the release (at the pedal's lift under the pedal) at the
// note-on's velocity, until their end. The section is in one mode at a time.
//
// SAMPLES' sample filter (wave2-port ticket 75, the user's choice of 2026-12-12: host parameters):
// the Wave 2's (w2_sample_filter.h, VERIFIED against its oracle) on each stroke's reads, before
// the Stage 4's filter, as the Wave 2's voice routine runs it before its channel filter. Its words
// and cutoff are taken at a stroke's start (key-off strokes too), from the key word's note and
// velocity. VERIFIED (wave2-port ticket 79, ARM runs): the key word's note is the played key
// with OCTAVE SHIFT's octaves (and the transposes, which the plugin has not); its velocity is
// the ARM's curve of the MIDI velocity (w2::keyWordVelocity). It runs at the Wave 2's rate (ticket
// 91): a pass takes 2 stream frames, its interpolator doubles them and the filter runs on 4 at 2F
// (VERIFIED, wave2-firmware.md 2.2.73, 2.2.79; that the stream is at F ASSUMED). The plugin's own, the user's choice: every second
// frame is kept, back to F for the Stage 4's filter (the Wave 2 stays at 2F), and with ENABLE off
// neither runs, where the Wave 2 still interpolates. ASSUMED: the strokes' full scale is the Wave
// 2's stream words' (its band state clips at 1.0; its voice takes the words at unity gain, clipped
// to 3.0; the hardware's scale is not visible from the DSP).
//
// Stereo (analog-port ticket 17, the user's decisions of 2026-12-03; analog_voice.h's header):
// at UNISON 1..3 every voice gives its lane y as the right channel, summed and decimated on its
// own (downRight_). At UNISON 0 the right channel is the left's frames, copied after the
// decimator: no lane y, no second filter or decimator (lane y's words mirror lane x's there;
// what the copy drops is MULTI's small level-0 lane difference in its fade region). A voice the
// arpeggiator's step pans (trigger's `lanes`) needs the right channel at UNISON 0 too: while
// one sounds, the voices copy their left into the right before their switch, and both sums run.
// OSC TYPE W2 gives its own right channel at every UNISON (OscSettings::stereo, DUAL's lanes).
// The right decimator takes the left's history when it starts (the right was its copy); when
// it stops, its tail is dropped (a step of at most a few F frames' sound, ASSUMED harmless).
// SAMPLES: the right channel of a stereo stroke, or of a voice whose gains are not unity.
//
// SAMPLES' UNISON (nsmp/unison.hpp): a note plays up to three voices, its own zone and its
// neighbours', each with its gains and fine tune (VERIFIED: the ARM starts a voice for each).
// ASSUMED: each takes a slot of the pool, scored there as any voice; the setting acts on the
// next note; MONO starts a note's voices on the ones the last note's copies had; LEGATO moves
// every gated one, its zone, gains and fine tune kept.

#include "fx/rate_match.h"
#include "nsmp/unison.hpp"
#include "synth/analog_voice.h"
#include "synth/decimator.h"
#include "synth/gain_dezip.h"
#include "synth/group_pool.h"
#include "synth/key_state.h"
#include "synth/lfo.h"
#include "synth/voice_pool.h"
#include "synth/w2_routine.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <utility>
#include <vector>

namespace nordvst::synth {

class AnalogSection : private VoicePool::Owner {
public:
    static constexpr int kVoices = VoicePool::kSlots;
    static_assert(NoiseStreams::kSlots == VoicePool::kSlots, "the noise streams' slots are the pool's");

    AnalogSection() { ownPool_.attach(0, this); }

    // Plays as layer `layer` of `pool`, its voices rendered on `threads` (another section's
    // workers: the layers render one after the other), its noise voices on `noise` (misc.h). Before
    // prepare(); the owner of the pool and the streams clears them, moves the pool's counter and
    // begins the streams' renders (noiseSteps).
    void share(VoicePool& pool, int layer, GroupPool& threads, NoiseStreams& noise) {
        voicePool_ = &pool;
        layer_ = layer;
        pool.attach(layer, this);
        threads_ = &threads;
        noise_ = &noise;
    }

    // Each live voice's noise steps a call (misc.h NoiseStreams::begin) into its slot of `steps`.
    void noiseSteps(std::array<int, NoiseStreams::kSlots>& steps) const {
        const int n = samples_ ? 0 : noiseStepsOf(settings_.osc.wave);
        for (int i = 0; i < kHeld; ++i)
            if (active(i)) {   // a fading voice and the one waiting for its slot, of any layer
                int& slot = steps[std::size_t(voices_[std::size_t(i)].slot)];
                slot = std::max(slot, n);
            }
    }
    GroupPool& threads() { return pool_; }
    static constexpr double kStageRate = 2.0 * fx::sharc::kFirmwareRateHz;
    static constexpr double kSamplesRate = fx::sharc::kFirmwareRateHz;   // F: SAMPLES' stage rate

    struct Settings {
        AdrBytes adr;                 // the amp envelope
        AdrBytes filterAdr;           // the filter envelope
        AdrBytes oscAdr;              // the oscillator envelope
        FilterType filterType = FilterType::Lp24;
        int cutoffKnob = 127;         // FREQ, 0..127 (filter.h cutoffIndexForKnob)
        float resonance = 0.0f;       // RES, 0..1 (lp24.h resonancePosition)
        int envAmount = 0;            // ENV AMT, 0..127
        int kbdTrack = 0;             // KBD TRK, 0..3
        bool velocity = false;        // VEL
        OscSettings osc;              // WAVEFORM SELECT, OSC CTRL and the osc envelope's amount
        float level = 1.0f;           // the gain at F
        int voiceMode = kPoly;        // VOICE: kPoly, kMono, kLegato
        int priority = kLast;         // LO / HI (Shift + VOICE): kLast, kLo, kHi
        int glide = 0;                // GLIDE, the knob's 0..127 byte; 0 is off (glideRate)
        int vibrato = kVibOff;        // VIBRATO's mode, the panel's order (kVibOff ..)
        int vibratoRate = 64;         // RATE, the knob's 0..127 byte (vibratoHz)
        int vibratoAmount = 25;       // AMOUNT, 0 .. kVibratoAmountMax (the display's 0..10)
        int vibratoDelay = 6;         // DLY TIME, 0..29 (vibratoDelaySeconds)
        int octave = 0;               // OCTAVE SHIFT, -2 .. +2 octaves, at a note's start
        int lfoWave = 0;              // LFO WAVE, 0 .. LfoShaper::kWaves - 1 (lfo.h)
        int lfoDest = 0;              // LFO DEST, LfoDest's order (OFF, OSC CTRL, PITCH, FILTER)
        int lfoRate = 64;             // RATE, the knob's 0..127 byte (lfo_words::kRate)
        bool lfoClock = false;        // the LFO's MST CLK: RATE picks a subdivision of the Master Clock
        int lfoAmount = 0;            // AMOUNT, 0..127
        // A Stage program's (analog-port ticket 15): the oscillator's tune, COARSE -24..24 semitones
        // and FINE -50..50 cents (tuneSemitones); the amp envelope's VELOCITY 0..3 (adr.h
        // ampVelocityGain); FILTER ON; the layer's LEVEL 0..127 (layerGain)
        int tuneCoarse = 0;
        int tuneFine = 0;
        int ampVelocity = kAmpVelocityDefault;
        int ampSustain = VoiceAdrs::kSustainOff;  // SUSTAIN 0..127 or OFF (analog_voice.h, ticket 24)
        int filterSustain = VoiceAdrs::kSustainOff;  // the filter envelope's, the same
        bool envInvert = false;       // the filter envelope's INV ENV (FilterSettings)
        int oscEnvMode = VoiceAdrs::kOscEnvStage4;  // OSC ENV MODE: OFF (the Stage 4's), AD, AR
        bool ampFast = false;         // the amp envelope's TRANSIENT (wave2-port ticket 68)
        bool skipAttack = false;      // SKIP ATK: SAMPLES' notes without the key-on start (ticket 72)
        // SAMPLES' sample filter (wave2-port ticket 75): the Wave 2's SmpFlt ids in panel units,
        // ENABLE, TYPE 0..1, FREQ 0..127, KBD TRK 0..3, VEL AMT 0..127, taken at a note's start
        struct SampleFilter {
            bool on = false;
            int type = 0, freq = 127, kbd = 0, velAmt = 0;
        } sampleFilter;
        bool filterOn = true;
        int filterDrive = 0;          // DRIVE 0..3 (ticket 20, drive.h)
        int layerLevel = 127;
        int layerPan = 0;             // the layer's PAN, -60..60 (panGains)
    };
    static constexpr int kPoly = 0, kMono = 1, kLegato = 2;
    static constexpr int kLast = KeyState::kLast, kLo = KeyState::kLo, kHi = KeyState::kHi;
    // VIBRATO's modes in the panel's order (OFF, ON, WHEEL, DLY, PEDAL, A.T.)
    static constexpr int kVibOff = 0, kVibOn = 1, kVibWheel = 2, kVibDly = 3, kVibPedal = 4, kVibAt = 5;
    // VIBRATO's AMOUNT range, 0..50 for the display's 0..10 (kVibAmt)
    static constexpr int kVibratoAmountMax = 50;

    // The performance controllers VIBRATO's WHEEL, A.T. and PEDAL read, 0..1: CC 1, channel
    // pressure, CC 11.
    void setControllers(float wheel, float aftertouch, float pedal) {
        controllers_ = {wheel, aftertouch, pedal};
    }

    // F frames by which the section delays its sound: the 2F decimator's half
    // width, 33 stage samples, in ANALOG; none in SAMPLES. Read after prepare().
    double latencyF() const { return samples_ ? 0.0 : down_.latencyF(); }

    static FilterSettings filterFor(const Settings& s) {
        const auto type = FilterType(std::clamp(int(s.filterType), 0, int(FilterType::Hp)));
        return {.baseIndex = cutoffIndexForKnob(s.cutoffKnob),
                .res = FilterRes::make(type, TablePos::fromValue(resonancePosition(s.resonance))),
                .envAmount = s.envAmount,
                .kbdTrack = s.kbdTrack,
                .velocity = s.velocity,
                .on = s.filterOn,
                .drive = s.filterDrive,
                .envInvert = s.envInvert};
    }

    // Worker threads that render voice groups beside the audio thread (group_pool.h): the sound
    // is the same words whatever the count, since each group renders alone and the section sums
    // them in order. Takes effect at prepare().
    void setWorkers(int workers) { workers_ = std::max(0, workers); }

    // Allocates and starts the workers; not on the audio thread.
    void prepare() {
        down_.reset(fx::RateMatch::Tables(kStageRate));
        downRight_ = down_;
        right_ = false;
        voices_ = {};
        keys_.clear();   // no key down either: a key held into a prepare would refuse its next note-on
        held_.clear();
        // rebuilt in place on the heap: a group holds every stage's state (tens of KB), too much
        // for a temporary on the stack
        groups_.clear();
        groups_.resize(kGroups);
        lanes_.assign(std::size_t(kGroups * kChunk * 4 * kLanes), 0.0f);
        lanesRight_.assign(lanes_.size(), 0.0f);
        sounded_.assign(std::size_t(kGroups * kChunk), 0u);
        sums_.assign(std::size_t(kChunk), _mm_setzero_ps());
        sumsRight_.assign(std::size_t(kChunk), _mm_setzero_ps());
        atF_[0].assign(std::size_t(4 * kChunk), 0.0f);
        atF_[1].assign(std::size_t(4 * kChunk), 0.0f);
        pendingAt_ = pending_ = 0;
        if (threads_ == &pool_ && pool_.workers() != workers_) pool_.start(workers_);
        if (voicePool_ == &ownPool_) ownPool_.clear();
        if (noise_ == &ownNoise_) ownNoise_.clear();
        lastNote_ = -1;
        vibPhase_ = 0.0;
        lfo_ = {};
        lfoClock_ = {};
        lfo_.phase.restart(settings_.lfoWave);   // as if the wave were just chosen (ASSUMED: boot's phase not traced)
        gain_ = {};
    }

    // The WAVE type's tables, once (immutable, outliving the section); an unavailable bank or
    // none leaves WAVE silent.
    void setWaveBank(const WaveBank& bank) { bank_ = bank.available() ? &bank : nullptr; }
    // W2 WAVE TABLE's tables, on the same terms.
    void setW2Tables(const w2::WaveTableImage& image) { w2Tables_ = image.available() ? &image : nullptr; }
    // W2 FM's words (content/wave2/fm_words.bin), on the same terms.
    void setW2Fm(const w2::FmBank& bank) { w2Fm_ = bank.available() ? &bank : nullptr; }

    // Where the Master Clock is at the next frame rendered, in quarter notes, its tempo, and whether it
    // jumped there.
    void setClock(double beats, double beatsPerSecond, bool jumped) { lfoClock_.set(beats, beatsPerSecond, jumped); }

    void set(const Settings& s) {
        const int wave = settings_.lfoWave;
        if (!mono() && s.voiceMode != kPoly) lastNote_ = -1;   // MONO's and LEGATO's first key jumps (play)
        // a key struck under LO or HI is forgotten when VOICE goes to POLY or the priority moves, one struck under LAST
        // is not (the same run as noteOff's)
        if (monoPriority_ != kLast && (s.voiceMode == kPoly || s.priority != monoPriority_)) monoNote_ = -1;
        settings_ = s;
        settings_.lfoWave = std::clamp(s.lfoWave, 0, LfoShaper::kWaves - 1);
        settings_.lfoDest = std::clamp(s.lfoDest, 0, int(LfoDest::Filter));
        settings_.lfoRate = std::clamp(s.lfoRate, 0, 127);
        settings_.lfoAmount = std::clamp(s.lfoAmount, 0, 127);
        if (settings_.lfoWave != wave) lfo_.phase.restart(settings_.lfoWave);   // the ARM's write (lfo.h)
        settings_.osc.wave = std::clamp(s.osc.wave, 0, kSelectableWaves - 1);
        settings_.octave = std::clamp(s.octave, -2, 2);
        settings_.osc.unison = std::clamp(s.osc.unison, 0, kUnisonLevels - 1);
        settings_.osc.dual = std::clamp(s.osc.dual, 0, w2::kDualModes - 1);
        settings_.tuneCoarse = std::clamp(s.tuneCoarse, -24, 24);
        settings_.tuneFine = std::clamp(s.tuneFine, -50, 50);
        settings_.osc.bank = bank_;
        settings_.osc.w2Tables = w2Tables_;
        settings_.osc.w2Fm = w2Fm_;
        filter_ = filterFor(s);
        glide_ = glideRate(s.glide);
        // SUSTAIN reaches the notes it holds, as the ARM's word reaches the Wave 2's voices
        for (AnalogVoices& g : groups_) g.setSustain(s.ampSustain, s.filterSustain);
    }

    // VIBRATO's rate in Hz for the RATE knob's byte: the word the ARM writes to PNO core 1
    // DM(0xB00E6) (VERIFIED run, nd-matrix-1 synth-knob-laws.csv, every byte), over 0x30500
    // (ASSUMED unit: 2.0 .. 7.9 Hz, the manual's range; the clips read the display x 1.01).
    static double vibratoHz(int knob) {
        static constexpr std::uint32_t kWords[128] = {
        0x060A00, 0x060A00, 0x065600, 0x065600, 0x06A200, 0x06A200, 0x06EE00, 0x06EE00,
        0x073A00, 0x073A00, 0x078600, 0x078600, 0x07D200, 0x07D200, 0x081E00, 0x081E00,
        0x086A00, 0x086A00, 0x08B600, 0x08B600, 0x08B600, 0x090200, 0x090200, 0x094E00,
        0x094E00, 0x099A00, 0x099A00, 0x09E600, 0x09E600, 0x0A3200, 0x0A3200, 0x0A7E00,
        0x0A7E00, 0x0ACA00, 0x0ACA00, 0x0B1600, 0x0B1600, 0x0B1600, 0x0B6200, 0x0B6200,
        0x0BAF00, 0x0BAF00, 0x0BFB00, 0x0BFB00, 0x0C4700, 0x0C4700, 0x0C9300, 0x0C9300,
        0x0CDF00, 0x0CDF00, 0x0D2B00, 0x0D2B00, 0x0D7700, 0x0D7700, 0x0DC300, 0x0DC300,
        0x0DC300, 0x0E0F00, 0x0E0F00, 0x0E5B00, 0x0E5B00, 0x0EA700, 0x0EA700, 0x0EF300,
        0x0EF300, 0x0F3F00, 0x0F3F00, 0x0F8B00, 0x0F8B00, 0x0FD700, 0x0FD700, 0x102300,
        0x102300, 0x102300, 0x106F00, 0x106F00, 0x10BB00, 0x10BB00, 0x110700, 0x110700,
        0x115300, 0x115300, 0x119F00, 0x119F00, 0x11EB00, 0x11EB00, 0x123700, 0x123700,
        0x128400, 0x128400, 0x12D000, 0x12D000, 0x12D000, 0x131C00, 0x131C00, 0x136800,
        0x136800, 0x13B400, 0x13B400, 0x140000, 0x140000, 0x144C00, 0x144C00, 0x149800,
        0x149800, 0x14E400, 0x14E400, 0x153000, 0x153000, 0x153000, 0x157C00, 0x157C00,
        0x15C800, 0x15C800, 0x161400, 0x161400, 0x166000, 0x166000, 0x16AC00, 0x16AC00,
        0x16F800, 0x16F800, 0x174400, 0x174400, 0x179000, 0x179000, 0x17DC00, 0x17DC00,
        };
        return double(kWords[std::clamp(knob, 0, 127)]) / double(0x30500);
    }

    // The oscillator's tune in semitones: coarse + fine / 100, the word the ARM writes to common word 0
    // ((coarse + fine / 100) x 2^24, VERIFIED run, nd-matrix-1 synth-knob-laws.md). Read at a note's
    // start, as OCTAVE SHIFT is (ASSUMED: where the DSP adds the word is not traced), in both modes.
    static double tuneSemitones(const Settings& s) { return s.tuneCoarse + s.tuneFine / 100.0; }

    // The layer LEVEL's gain: (v / 127)^2, the word the ARM's handler 0xC011BB48 stores (VERIFIED run,
    // nd-matrix-1 D87; a linear fit was its rival). ASSUMED: that the DSP multiplies the layer by it.
    static float layerGain(int level) {
        const float v = float(std::clamp(level, 0, 127)) / 127.0f;
        return v * v;
    }

    // The layer PAN's gains on the left and right channels for -kPanSteps..kPanSteps (the header):
    // layerPanSynX's range, -60..60.
    static constexpr int kPanSteps = 60;
    static std::array<float, 2> panGains(int pan) {
        const double x = std::clamp(pan, -kPanSteps, kPanSteps) / double(kPanSteps);
        return {float((1.0 - x) * (3.0 + x) / 3.0), float((1.0 + x) * (3.0 - x) / 3.0)};
    }

    // VIBRATO's depth in cents at full: AMOUNT 0..50 to 0..92 cents at the display's 10
    // (nd-matrix-1's VIBRATO_MAX_CENTS, EMPIRICAL: one clip, the hardware read 97.5).
    static double vibratoCents(int amount) {
        return 92.0 * double(std::clamp(amount, 0, kVibratoAmountMax)) / kVibratoAmountMax;
    }

    // VIBRATO's DLY TIME in seconds for its index 0..29: the firmware's 0.1 .. 3.0 s in 0.1 s
    // (the panel's list prints the same, tools/emit_layout.py).
    static double vibratoDelaySeconds(int index) { return 0.1 * double(std::clamp(index, 0, 29) + 1); }

    // GLIDE's rate for the knob's byte, which the ARM writes as the index knob - 64 of the DSP's table
    // (AnalogVoices::glideSpanOf). At 0 an octave takes 15 passes, 0.7 ms.
    static float glideRate(int knob) { return float(glide_words::kRate[std::clamp(knob, 0, 127)]) / 2147483648.0f; }

    // SAMPLES on or off (ANALOG). A switch stops every voice at once and drops the sound in
    // flight, as the hardware's MODE does; nothing is allocated.
    void setSamples(bool on) {
        if (on == samples_) return;
        samples_ = on;
        stopAll();
    }

    // The instrument SAMPLES plays (outliving its use; none is silence). Its voices stop: they
    // read the strokes of the one before. Not while render() runs.
    void setInstrument(const nsmp::Instrument* instrument) {
        instrument_ = instrument != nullptr && instrument->ok ? instrument : nullptr;
        stereo_ = instrument_ != nullptr && instrument_->stereo();
        if (samples_) stopAll();
    }

    // A MIDI note-on. The voice reads its velocity's key byte: ANALOG the Stage 4 ARM's curve (adr.h
    // keyByteOf), SAMPLES the Wave 2 ARM's (w2::keyWordVelocity; the user's choice of 2026-12-13,
    // wave2-port ticket 79), the Stage 4's laws kept on it;
    // the SAMPLES zone and key-off stroke are chosen by the MIDI velocity itself, the unit Nord's
    // sample maps write their velocity windows in (nd-matrix-1 chooses by key only).
    // MONO and LEGATO play the key their priority picks: the last one pressed, or under LO (HI) none above
    // (below) another that is down or that the pedal holds (manual p. 34; VERIFIED, unicorn run:
    // tools/ndm1_held_keys_oracle.py, as all that follows of their keys).
    // `again`: a key KB HOLD holds, pressed again (KbHold::keyDown): a voice more.
    void noteOn(int note, int velocity, bool again = false) {
        if (!mono() && !again && keys_.down(note)) return;   // the ARM's poly (the header)
        keys_.press(note, velocity);
        held_.press(note, velocity);
        if (mono() && held_.outranked(note, settings_.priority)) return;
        play(note, velocity);
    }

    // The voice path alone (nd-matrix-1's trigger_voice and release_arp_notes), for a note no key
    // holds: the arpeggiator's steps. No key state, so no LO / HI and no fallback (ticket 14's
    // decision 6); MONO, LEGATO, GLIDE, the pedal and the key-off stroke as for a key. `lanes`:
    // the step's lane switch (analog_voice.h kLaneLeft, kLaneRight, kLanesBoth; arp.h arpLanes).
    void trigger(int note, int velocity, unsigned lanes = kLanesBoth) { play(note, velocity, lanes); }
    void untrigger(int note) {
        int velocity = -1;
        for (int i = 0; i < kHeld; ++i)
            if (active(i) && voices_[std::size_t(i)].note == note) {
                if (!sustain_ && gated(i) && !voices_[std::size_t(i)].held)
                    velocity = voices_[std::size_t(i)].velocity;
                voices_[std::size_t(i)].held = sustain_;
                group(i).gate[i % kLanes] = sustain_;
            }
        keyOff(note, velocity);
    }

    // A note's key goes up: its voices release, or wait for the pedal. In SAMPLES a key
    // released now plays its key-off stroke. In MONO and LEGATO, released with no pedal while it
    // sounds, the voice goes back to a key still down, if any (KeyState::fallback); a voice of POLY, VOICE
    // switched under it, just ends. The priority is the one that key was struck under, whatever it has moved to
    // (VERIFIED, unicorn run: tools/ndm1_voice_switch_oracle.py).
    void noteOff(int note) {
        keys_.lift(note);
        if (!sustain_) held_.lift(note);
        if (mono() && !sustain_)
            if (const int i = monoGated(), back = keys_.fallback(monoPriority_, before_); i >= 0 && note == monoNote_ && back >= 0) goBack(i, back);
        untrigger(note);   // what still plays it: a key back to no zone, a voice from before MONO
    }

    // How far MONO's or LEGATO's glide stands off the last note, in octaves (tests).
    float glideLeft() const { return slide_; }

    // CC 64: while down, a released key keeps its voice; lifting it releases them (and plays
    // their key-off strokes, in SAMPLES). MONO and LEGATO go back to a key still down under LO and HI,
    // not under LAST.
    void setSustain(bool down) {
        if (down == sustain_) return;   // set every block
        sustain_ = down;
        if (down) return;
        held_ = keys_;
        if (mono() && monoPriority_ != kLast)
            if (const int i = monoGated(), back = keys_.fallback(monoPriority_, before_); i >= 0 && voices_[std::size_t(i)].note == monoNote_ && voices_[std::size_t(i)].held && back >= 0) goBack(i, back);
        std::array<int, 128> velocity;
        velocity.fill(-1);
        for (int i = 0; i < kHeld; ++i)
            if (voices_[std::size_t(i)].held) {
                const Slot& v = voices_[std::size_t(i)];
                if (v.note >= 0 && v.note < 128) velocity[std::size_t(v.note)] = v.velocity;
                release(i);
            }
        for (int note = 0; note < 128; ++note) keyOff(note, velocity[std::size_t(note)]);
    }

    // LFO GROUP (SynthLayers::groupLfos): whether `o`'s LFO steps as this one's, and taking its phase.
    bool sameLfo(const AnalogSection& o) const {
        return settings_.lfoWave == o.settings_.lfoWave && settings_.lfoRate == o.settings_.lfoRate
               && settings_.lfoClock == o.settings_.lfoClock;
    }
    void takeLfoPhase(const AnalogSection& o) { lfo_.phase = o.lfo_.phase; }

    // The pitch stick, in semitones, on every voice at once, beside VIBRATO and the LFO.
    void setBend(double semitones) { bend_ = float(semitones / 12.0); }

    void allNotesOff() {
        keys_.clear();
        held_.clear();
        for (int i = 0; i < kHeld; ++i) release(i);
    }

    // Every key up, the pedal too, and every voice silent at once (PANIC).
    void silence() {
        keys_.clear();
        held_.clear();
        sustain_ = false;
        stopAll();
    }

    // A gated voice plays `note` (its key down, or held by the pedal).
    bool sounding(int note) const {
        for (int i = 0; i < kHeld; ++i)
            if (active(i) && voices_[std::size_t(i)].note == note && gated(i))
                return true;
        return false;
    }

    // The voices sounding, a stolen one's fade included, or waiting for one to end.
    int activeVoices() const {
        int n = 0;
        for (int i = 0; i < kHeld; ++i) n += active(i);
        return n;
    }

    // Adds the next `count` frames at F into `left` / `right`.
    void render(float* left, float* right, int count) {
        if (voicePool_ == &ownPool_) ownPool_.advance(count);   // a note-on after this render is at its end
        if (noise_ == &ownNoise_) {
            std::array<int, NoiseStreams::kSlots> steps{};
            noiseSteps(steps);
            ownNoise_.begin(steps);
        }
        noiseCall_ = 0;
        const float level = settings_.level * layerGain(settings_.layerLevel);
        const auto [panL, panR] = panGains(settings_.layerPan);
        if (samples_) {
            // a call is 4 frames at F: what a render leaves of its last call is the next one's
            for (int made = 0; made < count;) {
                if (pending_ == 0) {
                    renderChunk(std::min(kChunk, (count - made + 3) / 4));
                    continue;
                }
                const int n = std::min(pending_, count - made);
                const float* l = atF_[0].data() + pendingAt_;
                const float* r = atF_[right_ ? 1 : 0].data() + pendingAt_;
                for (int j = 0; j < n; ++j, ++made) {
                    const float g = gain_.process(level);
                    left[made] += l[j] * g * panL;
                    right[made] += r[j] * g * panR;
                }
                pendingAt_ += n;
                pending_ -= n;
            }
            return;
        }
        for (int made = 0; made < count;) {
            const int ready = down_.ready();
            if (ready == 0) {   // the calls the rest needs, a chunk at most: none rendered ahead
                renderChunk(std::min(kChunk, (down_.inputsFor(count - made) + 3) / 4));
                continue;
            }
            const int n = std::min({8, count - made, ready});
            alignas(32) float f[8], fr[8];
            down_.take(f, n);
            if (right_) downRight_.take(fr, n);
            const float* r = right_ ? fr : f;   // UNISON 0: the right is the left (the header)
            for (int j = 0; j < n; ++j, ++made) {
                const float g = gain_.process(level);
                left[made] += f[j] * g * panL;
                right[made] += r[j] * g * panR;
            }
        }
    }

private:
    static constexpr int kLanes = AnalogVoices::kLanes;
    static constexpr int kHeld = 2 * kVoices;   // the voices of the pool's slots, and the stolen ones fading
    static constexpr int kGroups = (kHeld + kLanes - 1) / kLanes;

    // Voice i is lane i % kLanes of group i / kLanes, which holds its sound, gate and
    // activity; the section keeps what allocation and the pedal need.
    // SAMPLES: the stroke a voice plays, its zone, its gains and fine tune under UNISON, and its level.
    struct Part {
        const nsmp::Zone* zone = nullptr;
        const nsmp::Stroke* stroke = nullptr;
        nsmp::UnisonCopy unison{};
        float level = 1.0f;
    };
    static constexpr int kParts = nsmp::UnisonCopies::kMax;
    struct Slot {
        int note = -1;       // the key whose release releases it; -1 for a key-off stroke
        bool held = false;   // released while the pedal is down
        int velocity = 0;    // the note-on's, for its start and SAMPLES' key-off stroke
        Part part{};         // SAMPLES (a LEGATO note keeps it)
        int copy = 0;        // SAMPLES' UNISON: its place in the note's voices
        int octave = 0;      // the OCTAVE SHIFT it sounds at
        int slot = -1;       // its slot of the pool
        int key = 0;         // the note it plays (note's, or the key of a key-off stroke)
        float glide = 0.0f;  // MONO: where it glides from, in octaves off its pitch
        int wait = 0;        // the calls before it starts, its slot's stolen voice fading until then
    };

    AnalogVoices& group(int i) { return groups_[std::size_t(i / kLanes)]; }
    bool live(int i) const { return groups_[std::size_t(i / kLanes)].active[i % kLanes]; }
    bool active(int i) const { return live(i) || voices_[std::size_t(i)].wait > 0; }
    bool gated(int i) const { return groups_[std::size_t(i / kLanes)].gate[i % kLanes]; }
    void release(int i) {
        voices_[std::size_t(i)].held = false;
        group(i).gate[i % kLanes] = false;
    }

    // VoicePool::Owner: the level byte a steal reads (the header), what holds the voice, and the
    // fade of a voice whose slot is stolen.
    int level(int i) const override {
        if (!live(i)) return 0;
        const float y = groups_[std::size_t(i / kLanes)].amp.y[i % kLanes];
        return int(std::lround(127.0f * std::clamp(y, 0.0f, 1.0f)));
    }
    VoicePool::Hold hold(int i) const override {
        if (!active(i) || !gated(i)) return VoicePool::Hold::released;
        return voices_[std::size_t(i)].held ? VoicePool::Hold::pedal : VoicePool::Hold::key;
    }
    int kill(int i) override {
        const int slot = voices_[std::size_t(i)].slot;
        if (!live(i)) {
            stop(i);
            return 0;
        }
        voices_[std::size_t(i)] = {.slot = slot};   // no key's any more; its noise goes on
        return group(i).fade(i % kLanes);
    }
    void stop(int i) {
        voices_[std::size_t(i)] = {};
        group(i).active[i % kLanes] = group(i).gate[i % kLanes] = false;
    }

    // Every voice silent at once, and the sound in flight dropped (a MODE switch, a new
    // instrument).
    void stopAll() {
        for (int i = 0; i < kHeld; ++i) stop(i);
        down_.clear();
        downRight_.clear();
        right_ = false;
        pendingAt_ = pending_ = 0;
        lastNote_ = -1;   // MONO's next note glides from nothing
    }

    bool mono() const { return settings_.voiceMode != kPoly; }

    // The gated voice of a key, -1 for none.
    int monoGated() {
        for (int i = 0; i < kHeld; ++i)
            if (active(i) && voices_[std::size_t(i)].note >= 0 && gated(i)) return i;
        return -1;
    }

    // MONO's gated voice `i`, its key up, goes back to key `back`: at that key's velocity under LO and HI,
    // under LAST at the one it has. The priority stays that of the key struck (noteOff's run).
    void goBack(int i, int back) {
        const int note = voices_[std::size_t(i)].note, velocity = voices_[std::size_t(i)].velocity;
        const int priority = monoPriority_;
        play(back, priority == kLast ? velocity : keys_.velocity(back));
        monoPriority_ = priority;
        if (voices_[std::size_t(i)].note != note) keyOff(note, velocity);   // else `back` has no zone, and the caller releases it
    }

    // MONO's voice: the gated voice of a key, else a sounding one (a release); -1 for none.
    // Key-off strokes are not MONO's. `copy`: of a SAMPLES UNISON note, which of its voices.
    int monoVoice(int copy) {
        int sounding = -1;
        for (int i = 0; i < kHeld; ++i) {
            const Slot& v = voices_[std::size_t(i)];
            if (!active(i) || v.note < 0 || v.copy != copy) continue;
            if (gated(i)) return i;
            if (sounding < 0) sounding = i;
        }
        return sounding;
    }

    // `note` sounds at `velocity`. MONO and LEGATO (nd-matrix-1's engine, voice_alloc.rs): one
    // voice, every other one of a key released; LEGATO on a gated voice moves its note and
    // pitch only (envelopes, phases and, in SAMPLES, the stroke and its zone go on: ASSUMED),
    // MONO starts the note again on that voice, its filter state kept.
    // GLIDE, from where the last one has got to, its key up or not (slide_): MONO unless the knob is at 0,
    // LEGATO on a gated voice, at 0 too; not the first key after poly (VERIFIED, SHARC run:
    // tools/ns4_glide_oracle.py). Poly never.
    // `lanes`: the note's lane switch (trigger), a LEGATO note's too.
    void play(int note, int velocity, unsigned lanes = kLanesBoth) {
        std::array<Part, kParts> parts;
        const int count = samples_ ? partsOf(note, velocity, parts) : 1;
        if (count == 0) return;
        before_ = std::exchange(played_, note);
        monoNote_ = mono() ? note : -1;
        monoPriority_ = settings_.priority;
        // OCTAVE SHIFT read at the note's start (ASSUMED)
        const int octave = settings_.octave;
        const int last = std::exchange(lastNote_, pitchOf(note, octave));
        float from = 0.0f;   // where this note glides from, in octaves off it
        std::array<int, kParts> keep;
        keep.fill(-1);
        if (mono()) {
            for (int c = 0; c < kParts; ++c) keep[std::size_t(c)] = monoVoice(c);
            const bool legato = settings_.voiceMode == kLegato && keep[0] >= 0 && gated(keep[0]);
            if (last >= 0 && (legato || (settings_.voiceMode == kMono && settings_.glide > 0)))
                from = slide_ + float(last - lastNote_) / 12.0f;
            slide_ = from;
            slideSpan_ = AnalogVoices::glideSpanOf(from);
            for (int i = 0; i < kHeld; ++i) {
                Slot& v = voices_[std::size_t(i)];
                if (!active(i) || v.note < 0) continue;
                if (keep[std::size_t(v.copy)] != i || (!legato && v.copy >= count)) {
                    release(i);
                    continue;
                }
                if (!legato || !gated(i)) continue;
                AnalogVoices& g = group(i);
                const int lane = i % kLanes;
                g.glideFrom(lane, from);
                v.note = v.key = note;
                v.octave = octave;
                v.held = false;
                voicePool_->retarget(v.slot, note);
                g.setLanes(lane, lanes, v.part.unison.left, v.part.unison.right);
                if (samples_)
                    g.retargetSample(lane, note, strokeIncrement(note, v.part, octave));
                else
                    g.retarget(lane, note, kStageRate, shiftOf(octave));
            }
            if (legato) return;
        }
        for (int c = 0; c < count; ++c) {
            // a voice to keep may have lost its slot to the copy before it
            int k = keep[std::size_t(c)];
            if (k >= 0 && (!active(k) || voices_[std::size_t(k)].copy != c)) k = -1;
            startVoice({.note = note, .velocity = velocity, .part = parts[std::size_t(c)], .copy = c, .octave = octave,
                        .key = note, .glide = from}, k, lanes);
        }
    }

    // SAMPLES: the voices `note` starts under UNISON, its own first, with the strokes they play;
    // 0 when its own zone has none. A copy whose zone has none is left out.
    int partsOf(int note, int velocity, std::array<Part, kParts>& parts) const {
        if (instrument_ == nullptr) return 0;
        const nsmp::UnisonCopies copies = nsmp::unisonCopies(instrument_->map, note, settings_.osc.unison);
        int count = 0;
        for (int c = 0; c < copies.count; ++c) {
            const nsmp::UnisonCopy& copy = copies.copy[std::size_t(c)];
            const nsmp::Zone* zone = instrument_->zoneFor(copy.key, velocity);
            const nsmp::Stroke* stroke = zone != nullptr ? instrument_->strokeFor(*zone) : nullptr;
            if (stroke != nullptr) parts[std::size_t(count++)] = {zone, stroke, copy, instrument_->levelOf(copy.key, *stroke)};
            else if (c == 0) return 0;
        }
        return count;
    }

    // The envelopes' knobs and the amp's VELOCITY a note starts with. The key-on start flag: SAMPLES
    // takes the Wave 2's rule for its sample bank 4 (wave2-port ticket 72, the user's mapping);
    // ANALOG plays no Wave 2 oscillator and never sets it (the firmware's type 0 would).
    VoiceAdrs adrs() const {
        using RW = w2::RoutineWords;
        constexpr int kSampleBank = 4;
        const bool startFlag = samples_ && RW::keyOnStartFlag(RW::oscType(kSampleBank, 0, {}),
                                                              RW::skipField(kSampleBank, settings_.skipAttack));
        return {.amp = settings_.adr, .filter = settings_.filterAdr, .osc = settings_.oscAdr,
                .ampVelocity = settings_.ampVelocity, .ampSustain = settings_.ampSustain,
                .filterSustain = settings_.filterSustain, .oscEnvMode = settings_.oscEnvMode,
                .ampFast = settings_.ampFast, .startFlag = startFlag};
    }

    // The semitones `octave` octaves and the tune move a pitch.
    double shiftOf(int octave) const { return 12 * octave + tuneSemitones(settings_); }

    // A key's pitch in semitones, OCTAVE SHIFT's octaves included.
    static int pitchOf(int note, int octave) { return note + 12 * octave; }

    // SAMPLES: the increment of `note` from `part`'s stroke at F, OCTAVE SHIFT's octaves
    // and the tune scaling it (exact at a tune of 0), not choosing the zone (nd-matrix-1), and
    // the fine tune of its UNISON voice.
    double strokeIncrement(int note, const Part& part, int octave) const {
        // a zone that does not track the key takes no octaves either (ASSUMED)
        return std::ldexp(nsmp::Playback::incrementFor(note, *part.zone, *part.stroke, kSamplesRate),
                          part.zone->tracksKey ? octave : 0)
               * std::exp2(tuneSemitones(settings_) / 12.0) * part.unison.ratio();
    }

    // Voice i's sound starts: its filter from rest with `fromRest`, the settings read now.
    void begin(int i, bool fromRest) {
        const Slot& v = voices_[std::size_t(i)];
        AnalogVoices& g = group(i);
        const int lane = i % kLanes;
        if (samples_) {
            VoiceAdrs adr = adrs();
            if (instrument_->own) adr.ampSoftAttack = instrument_->own->softAttack.index(pitchOf(v.key, v.octave));
            g.startSample(lane, v.key, w2::keyWordVelocity(v.velocity), adr,
                          nsmp::Playback::of(*v.part.stroke, strokeIncrement(v.key, v.part, v.octave)), v.part.level,
                          fromRest);
            const Settings::SampleFilter& sf = settings_.sampleFilter;
            g.startSampleFilter(lane,
                                {.type = w2::sampleFilterTypeWord(sf.on, sf.type),
                                 .kbd = *w2::sampleFilterKbdWord(sf.kbd),
                                 .freq = w2::sampleFilterFreqWord(sf.freq),
                                 .velAmt = w2::sampleFilterVelAmtWord(sf.velAmt)},
                                pitchOf(v.key, v.octave), w2::keyWordVelocity(v.velocity));
        } else {
            g.start(lane, v.key, keyByteOf(v.velocity), adrs(), kStageRate, fromRest, shiftOf(v.octave));
        }
        g.glideFrom(lane, v.glide);
    }

    // SAMPLES: the key-off stroke of `note` at the note-on's `velocity`, where the instrument
    // has one; nothing for a negative velocity. It plays to its end: no key releases it, and
    // it takes a voice of its own in MONO too. At level 1: no .nsmp has such a stroke (a test's only).
    void keyOff(int note, int velocity) {
        if (!samples_ || velocity < 0 || instrument_ == nullptr) return;
        if (const nsmp::Zone* zone = instrument_->releaseZoneFor(note, velocity))
            if (const nsmp::Stroke* stroke = instrument_->strokeFor(*zone))
                startVoice({.note = -1, .velocity = velocity, .part = {zone, stroke}, .octave = settings_.octave,
                            .key = note}, -1, kLanesBoth);
    }

    // The one allocation path of both modes: `v` on voice `keep` (its filter state kept) or a new one
    // (-1), its lane switch to `lanes` (a key-off stroke's both, ASSUMED: its key word is not traced)
    // at the gains of its part, unity in ANALOG.
    // A new voice takes a slot of the pool for its key (which may steal one of ours), then the first
    // idle voice: there is one, as every voice holds a slot of its own or fades out of one. It starts
    // at once, or once the voice its slot was stolen from has faded (startWaiting).
    void startVoice(Slot v, int keep, unsigned lanes) {
        int i = keep;
        if (keep < 0) {
            v.slot = voicePool_->take(layer_, v.key);
            for (i = 0; active(i); ++i) {}
            voicePool_->bind(v.slot, i);
            const int passes = voicePool_->waitPasses(v.slot);
            v.wait = samples_ ? (passes + 1) / 2 : passes;   // a call at F is two passes
        } else {
            v.slot = voices_[std::size_t(keep)].slot;
            v.wait = voices_[std::size_t(keep)].wait;
        }
        voices_[std::size_t(i)] = v;
        group(i).setLanes(i % kLanes, lanes, v.part.unison.left, v.part.unison.right);
        group(i).gate[i % kLanes] = true;
        if (v.wait == 0) begin(i, keep < 0);
    }

    // How many of the next `calls` render before a waiting voice starts.
    int callsToStart(int calls) const {
        for (const Slot& v : voices_)
            if (v.wait > 0) calls = std::min(calls, v.wait);
        return calls;
    }
    // `calls` have rendered: a voice whose wait ends starts, or never sounds when released meanwhile.
    void startWaiting(int calls) {
        for (int i = 0; i < kHeld; ++i) {
            Slot& v = voices_[std::size_t(i)];
            if (v.wait == 0 || (v.wait -= calls) > 0) continue;
            if (gated(i)) begin(i, true);
            else stop(i);
        }
    }

    // One call: 4 stage samples of every active voice, summed in the voices' order (groups in
    // order, lanes in order). The calls are rendered ahead in chunks, only those this render()
    // takes (the notes change between renders): each active group renders its calls alone, on
    // the workers, then the section sums them in that order.
    //
    // The invariant this rests on: a call reads only its own group's state and what stays
    // constant over a render (filter_, settings_.osc). Anything section-wide that moves per call
    // (a global LFO, ticket 13) must be computed for each call before the groups run, or be a
    // function of the call's index; read live, it would make the words depend on the threads.
    void renderChunk(int calls) {
        chunk_ = callsToStart(calls);
        modulationCalls();
        busyCount_ = 0;
        bool panned = false;
        for (int g = 0; g < kGroups; ++g) {
            if (groups_[std::size_t(g)].liveMask() != 0) busy_[busyCount_++] = g;
            panned = panned || groups_[std::size_t(g)].panned();
        }
        // the chunk's right channel (the header), read by the workers; the right decimator
        // starting takes the left's history, which the right copied
        const bool right = samples_ ? stereo_ || panned : settings_.osc.stereo() || panned;
        if (right && !right_ && !samples_) downRight_ = down_;
        right_ = right;
        if (!samples_) streamNoise();
        // a short chunk (a render cut by a MIDI event) costs more handed over than done here
        const auto job = [](void* ctx, int i) {
            auto& s = *static_cast<AnalogSection*>(ctx);
            s.renderGroup(s.busy_[i]);
        };
        if (chunk_ < kMinThreadedCalls)
            for (int i = 0; i < busyCount_; ++i) job(this, i);
        else
            threads_->run(busyCount_, job, this);
        startWaiting(chunk_);
        // the sum, from +0, groups in order (busy_ ascends; an idle group adds nothing) and lanes
        // in order: each call's own chain, the calls run side by side; then into the decimators
        for (int c = 0; c < chunk_; ++c) sums_[std::size_t(c)] = _mm_setzero_ps();
        if (right)
            for (int c = 0; c < chunk_; ++c) sumsRight_[std::size_t(c)] = _mm_setzero_ps();
        for (int i = 0; i < busyCount_; ++i) {
            const int g = busy_[i];
            for (int c = 0; c < chunk_; ++c) {
                const unsigned sounded = sounded_[std::size_t(g * kChunk + c)];
                sums_[std::size_t(c)] = AnalogVoices::add(sums_[std::size_t(c)], lanesOf(g, c), sounded);
                if (right)
                    sumsRight_[std::size_t(c)] = AnalogVoices::add(sumsRight_[std::size_t(c)], lanesOf(g, c, true), sounded);
            }
        }
        if (samples_) {   // at F already: the de-zipper takes them (render)
            for (int c = 0; c < chunk_; ++c) _mm_storeu_ps(atF_[0].data() + 4 * c, sums_[std::size_t(c)]);
            if (right)   // a mono instrument's right is its left (render)
                for (int c = 0; c < chunk_; ++c) _mm_storeu_ps(atF_[1].data() + 4 * c, sumsRight_[std::size_t(c)]);
            pendingAt_ = 0;
            pending_ = 4 * chunk_;
            return;
        }
        for (int c = 0; c < chunk_; ++c) {
            float block[4];
            _mm_storeu_ps(block, sums_[std::size_t(c)]);
            down_.push(block);
            if (right) {
                _mm_storeu_ps(block, sumsRight_[std::size_t(c)]);
                downRight_.push(block);
            }
        }
    }

    // The section's moves of each call of the chunk, into mods_ before the groups run (the
    // invariant above): GLIDE's rate and DLY's delay and ramp, in calls of this mode, the same for
    // the chunk; VIBRATO's offset, stepped a call at a time (and the LFO's, ticket 13).
    //
    // VIBRATO (nd-matrix-1's engine render.rs, the user's choices of 2026-12-01): one sine for
    // the section, its phase stepped every call at the rate (vibratoHz) before the sine is read,
    // free-running (ASSUMED: the firmware's vibrato source runs on PNO core 1, not traced); its
    // depth vibratoCents, times the controller in WHEEL, A.T. and PEDAL; each call's offset at
    // full depth, in octaves. DLY's ramp is the lanes' (CallMods).
    //
    // The LFO (lfo.h, ticket 13): the layer's one, free-running whatever its destination (a
    // note-on's reset is not known), the firmware's passes a call (21 701 a second: one at 2F,
    // two at F), the last pass's output read for the call and moved as lfoMove says (PITCH's law
    // ASSUMED there).
    void modulationCalls() {
        CallMods perChunk{.glideRate = glide_};
        const int mode = settings_.vibrato;
        if (mode == kVibDly) {
            perChunk.delayCalls = int(std::lround(vibratoDelaySeconds(settings_.vibratoDelay) * callsPerSecond()));
            // nd-matrix-1's VIBRATO_DELAY_RAMP_SEC (EMPIRICAL, one clip: full depth 0.40 .. 0.45 s later)
            perChunk.rampCalls = int(std::lround(0.45 * callsPerSecond()));
        }
        double depth = mode == kVibOff ? 0.0 : vibratoCents(settings_.vibratoAmount) / 1200.0;
        if (mode == kVibWheel || mode == kVibAt || mode == kVibPedal)
            depth *= double(std::clamp(controllers_[mode == kVibWheel ? 0 : mode == kVibAt ? 1 : 2], 0.0f, 1.0f));
        const double step = vibratoHz(settings_.vibratoRate) / callsPerSecond();
        const auto dest = LfoDest(settings_.lfoDest);
        const std::uint32_t rate = lfo_words::kRate[settings_.lfoRate];
        const float bias = lfoBias(dest);
        const int passes = samples_ ? 2 : 1;
        const std::uint32_t times = fx::clock_law::times(fx::clock_law::division(settings_.lfoRate, fx::clock_law::kLfoDivisions));
        for (int c = 0; c < chunk_; ++c) {
            vibPhase_ += step;
            vibPhase_ -= std::floor(vibPhase_);
            LfoShaper::Out lfo{};
            for (int p = 0; p < passes; ++p) {
                const std::uint32_t word = lfoClock_.next(callsPerSecond() * passes);
                lfo = lfo_.pass(settings_.lfoWave, rate, bias, settings_.lfoClock ? &word : nullptr, times);
            }
            const LfoMove move = lfoMove(dest, settings_.lfoAmount, lfo);
            CallMods& m = mods_[std::size_t(c)];
            m = perChunk.with(float(depth * std::sin(2.0 * std::numbers::pi * vibPhase_)), move.octaves + bend_);
            m.cutoff = move.cutoff;
            m.shape = move.shape;
        }
        slide_ = AnalogVoices::glided(slide_, glide_ * slideSpan_, chunk_ * passes);
    }

    // The noise waves' generator streams (misc.h NoiseStreams, analog-port ticket 16), before the
    // groups render (the invariant above): every live voice's words for the chunk, from the stream
    // of its slot's core, at the chunk's first call of the render; then the render's calls move on
    // past the chunk. A wave that draws no noise sets none.
    void streamNoise() {
        if (noiseStepsOf(settings_.osc.wave) > 0)
            for (int i = 0; i < kHeld; ++i)
                if (live(i)) {
                    const auto w = noise_->of(voices_[std::size_t(i)].slot, noiseCall_);
                    group(i).osc.setNoise(i % kLanes, w.x, w.y, w.skip);
                }
        noiseCall_ += chunk_;
        noise_->rendered(noiseCall_);
    }

    // Calls a second in this mode: 4 samples at 2F (ANALOG) or at F (SAMPLES).
    double callsPerSecond() const { return (samples_ ? kSamplesRate : kStageRate) / 4.0; }

    void renderGroup(int g) {
        auto& voices = groups_[std::size_t(g)];
        for (int c = 0; c < chunk_; ++c)
            sounded_[std::size_t(g * kChunk + c)] =
                samples_ ? voices.renderSampleLanes(lanesOf(g, c), lanesOf(g, c, true), filter_, stereo_,
                                                    mods_[std::size_t(c)], right_)
                         : voices.renderLanes(lanesOf(g, c), filter_, settings_.osc, mods_[std::size_t(c)],
                                              right_ ? lanesOf(g, c, true) : nullptr);
    }

    // Group g's lanes of call c: the left channel, or the right one (right_).
    float (*lanesOf(int g, int c, bool right = false))[4] {
        auto& lanes = right ? lanesRight_ : lanes_;
        return reinterpret_cast<float(*)[4]>(lanes.data() + std::size_t((g * kChunk + c) * 4 * kLanes));
    }

    Settings settings_;
    const WaveBank* bank_ = nullptr;
    const w2::WaveTableImage* w2Tables_ = nullptr;
    const w2::FmBank* w2Fm_ = nullptr;
    FilterSettings filter_ = filterFor(Settings{});
    std::array<Slot, kHeld> voices_{};
    std::vector<AnalogVoices> groups_ = std::vector<AnalogVoices>(kGroups);   // on the heap (prepare)
    Decimator down_;
    Decimator downRight_;   // the right channel's, while right_ (the header)
    bool right_ = false;    // the chunk has a right channel of its own: renderChunk's, read by render
    // renderChunk's calls, per group its lanes and which sounded; the decimator holds a chunk
    static constexpr int kChunk = Decimator::kChunkCalls;   // one hand-off for a usual host block
    static constexpr int kMinThreadedCalls = 16;   // below it, the chunk renders on this thread
    int busy_[kGroups] = {}, busyCount_ = 0;       // the groups with a voice, ascending
    std::vector<float> lanes_, lanesRight_;
    std::vector<unsigned> sounded_;
    std::vector<__m128> sums_, sumsRight_;         // the chunk's calls, summed
    // SAMPLES: the chunk's frames at F, left and right, and those render() has still to take
    std::array<std::vector<float>, 2> atF_;
    int pendingAt_ = 0, pending_ = 0;
    const nsmp::Instrument* instrument_ = nullptr;
    bool samples_ = false;
    bool stereo_ = false;                          // the instrument has a stereo stroke
    int chunk_ = 0;                                // the chunk's calls, read by the workers
    int workers_ = 2;
    GroupPool pool_;
    GroupPool* threads_ = &pool_;          // the workers the groups render on (share)
    VoicePool ownPool_;                    // the slots of a section alone
    VoicePool* voicePool_ = &ownPool_;     // the slots it plays in (share)
    int layer_ = 0;                        // its layer there
    bool sustain_ = false;
    float bend_ = 0.0f;   // setBend, in octaves
    KeyState keys_;                        // the keys down, for MONO's fallback
    KeyState held_;                        // and those the pedal holds, for its priority
    int played_ = -1, before_ = -1;        // the last two notes played, POLY's too: LAST goes back to the first of them
    int monoNote_ = -1;                    // the note MONO or LEGATO played last, the only one that goes back
    int monoPriority_ = kLast;             // and the priority its key was struck under
    int lastNote_ = -1;                    // the last note played, where MONO glides from
    float glide_ = 0.0f;                   // glideRate of settings_.glide
    float slide_ = 0.0f;                   // MONO's and LEGATO's glide, in octaves off lastNote_: it goes on with
    float slideSpan_ = 0.0f;               //   the voice released or ended, as on the DSP; and its span
    double vibPhase_ = 0.0;                // VIBRATO's sine, cycles
    Lfo lfo_;                              // the layer's LFO (modulationCalls)
    fx::ClockReader lfoClock_;             // the Master Clock as it reads it
    NoiseStreams ownNoise_;                // the noise streams of a section alone
    NoiseStreams* noise_ = &ownNoise_;     // the streams it plays on (share, streamNoise)
    int noiseCall_ = 0;                    // the calls rendered in this render (streamNoise)
    std::array<float, 3> controllers_{};   // setControllers: wheel, aftertouch, pedal
    std::array<CallMods, kChunk> mods_{};  // each call's moves (modulationCalls)
    GainDezip gain_;
};

}  // namespace nordvst::synth
