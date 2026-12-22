#pragma once
// The oscillator of a voice (analog-port tickets 05 to 10): the stage of the
// panel's wave (waves.h), chosen by the wave's firmware category and index,
// on 4 stage samples per call at 2F. One instance of each ported stage, so a
// wave changed under a sounding voice resumes that stage's own phase
// (ASSUMED: the firmware's behaviour on a wave change is not traced).
//
// The shape word: OSC CTRL 0..1, k / 127. VERIFIED by run, from the ARM's word to both copies of the
// strip's that the stages read (tools/ndm1_synth_shape_word_oracle.py).
//
// T is float, or FV for eight voices (lanes.h), as the stages are.

#include "synth/fm.h"
#include "synth/misc.h"
#include "synth/pure.h"
#include "synth/wave_level.h"
#include "synth/shapes.h"
#include "synth/sub_osc.h"
#include "synth/sync.h"
#include "synth/unison.h"
#include "synth/w2_bank1.h"
#include "synth/w2_wavetable.h"
#include "synth/wave_bank.h"
#include "synth/waves.h"

#include <algorithm>
#include <string>

namespace nordvst::synth {

// WAVEFORM SELECT's TYPE, CAT and WAVE (the panel's positions, read in TYPE's context) as the
// oscillator's wave: an index in kWaves for ANALOG, kWaveCount + an index in wave_bank::kWaves
// for WAVE; then FM's and W2's. A position past a category's last wave reads its last.
// W2 (wave2-port ticket 84) is the Wave 2's oscillator, a stage AnalogVoices plays itself
// (processW2), not one of this oscillator's: OscillatorT is silent on it.
inline constexpr int kTypeAnalog = 0, kTypeWave = 1, kTypeFm = 2, kTypeW2 = 3;

// The FM type's CAT list: FM-H's five categories (types 49..53, 25 waves each: the partials),
// then FM-I's (61 waves each: the semitones), in synth-fm-select.csv's order (fm.h).
inline constexpr int kFmHWaves = fm::kWaves[0], kFmIWaves = fm::kWaves[1], kFmCategories = 2 * fm::kCategories;
inline constexpr int kFmWaves = fm::kCategories * (kFmHWaves + kFmIWaves);
inline constexpr int kFirstFm = kWaveCount + wave_bank::kTables;
// W2's CAT list: ANALOG, the Wave 2's bank 0 waves that have a routine and all its words (w2_bank0.h;
// tickets 88, 93), in the Wave 2's order, and WAVE TABLE, the Wave 2 image's records in their order
// (Routine::WaveTable, w2_wavetable.h; ticket 90). ANALOG leaves out waves 6, 11, 12 and 32, whose
// routine is the firmware's silence (0x1249A2, wave2-firmware.md 2.2.34), and 45..60, not ported.
// Waves 41, 42 and 44 play a table of the Wave 2 image (ticket 94): silent without it, as WAVE TABLE.
// Then FM, bank 1's ten objects (w2_bank1.h; ticket 96), each object's distinct waves laid as the
// FM type's: A..E Harmonic's 25, A..E Inharm's 61. Silent without content/wave2/fm_words.bin.
inline constexpr int kW2Analog[] = {0,  1,  2,  3,  4,  5,  7,  8,  9,  10, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23,
                                    24, 25, 26, 27, 28, 29, 30, 31, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44};
inline constexpr int kW2AnalogWaves = int(std::size(kW2Analog));
inline constexpr int kFirstW2 = kFirstFm + kFmWaves, kW2Saw = kFirstW2 + 2, kFirstW2Table = kFirstW2 + kW2AnalogWaves;
inline constexpr int kFirstW2Fm = kFirstW2Table + w2::kWaveTables, kW2FmCat = 2;   // W2's CAT of the first FM category
inline constexpr int kW2Waves = kW2AnalogWaves + w2::kWaveTables + kFmWaves;
inline constexpr int kSelectableWaves = kFirstW2 + kW2Waves;
static_assert(kW2Analog[kW2Saw - kFirstW2] == 2, "the saw is bank 0 wave 2");
// Their names in the Wave 2's sound list, the group first where the name alone is not enough (Basic
// and Misc go without, as the Stage's MISC). VERIFIED: ctest w2_osc holds them to the list
// (docs/research/data/wave2/browse.txt, wave2-firmware.md 2.2.85).
inline constexpr const char* kW2AnalogNames[] = {
    "Sine", "Triangle", "Saw", "Square", "Pulse 33", "Pulse 10",                                  // 0..5
    "Shape Triangle", "Shape Saw", "Shape Square", "Shape Sine Pulse",                            // 7..10
    "Multi Dual Saw", "Multi Triple Saw", "Multi Dual Saw 5th", "Multi Dual Saw 5th+",            // 13..16
    "Multi Triple Saw 5th+", "Super Saw", "Sync Sine", "Sync Triangle", "Sync Saw",               // 17..21
    "Sync Square", "Sync Pulse 33", "Sync Pulse 10", "Sync Chop Saw", "Sync Chop Saw 2",          // 22..26
    "Sync Chop Square", "Shape Sine ESaw", "Shape Sine ESquare", "Shape Sine Saw",                // 27..30
    "Shape Sine Square", "Shape Sine Squeeze", "Shape Sine Fold", "Shape Half Sine",              // 31, 33..35
    "Shape Parabolic", "Bell", "White Noise", "Pink Noise", "Super Square", "Super Organ",        // 36..41
    "Super Bright Saw", "Red Noise", "Super Bright Square"};                                      // 42..44
static_assert(std::size(kW2AnalogNames) == std::size(kW2Analog));
// The Wave 2 bank 0 wave of a W2 ANALOG selectedWave.
[[nodiscard]] constexpr int w2AnalogWave(int wave) { return kW2Analog[wave - kFirstW2]; }

// The panel's positions: CAT the most categories of a type (W2's 12: ANALOG, WAVE TABLE and FM's ten;
// ticket 96), WAVE the largest category (FM-I's 61).
inline constexpr int kCatPositions = kW2FmCat + w2::kFmCategories, kWavePositions = kFmIWaves;
static_assert(kCatPositions >= kFmCategories && kWavePositions >= std::max(kW2AnalogWaves, w2::kWaveTables));

// FM wave `i` (0 .. kFmWaves) as fm.h's (bank, category, wave).
struct FmWave {
    int bank, category, wave;
};
[[nodiscard]] inline FmWave fmWave(int i) {
    if (i < fm::kCategories * kFmHWaves) return {1, i / kFmHWaves, i % kFmHWaves};
    i -= fm::kCategories * kFmHWaves;
    return {2, i / kFmIWaves, i % kFmIWaves};
}
// An FM wave's place in the FM CAT list (FM-H's five, then FM-I's), and a Wave 2 bank 1 object's.
[[nodiscard]] constexpr int fmObject(FmWave f) { return (f.bank - 1) * fm::kCategories + f.category; }
// The Wave 2 bank 1 wave of a W2 FM selectedWave: its object's (64 apart), at its place there.
[[nodiscard]] inline int w2FmWave(int wave) {
    const FmWave f = fmWave(wave - kFirstW2Fm);
    return w2::kFmObjectWaves * fmObject(f) + f.wave;
}
[[nodiscard]] inline int selectedWave(int type, int cat, int wave) {
    if (type == kTypeW2) {
        if (cat <= 0) return kFirstW2 + std::clamp(wave, 0, kW2AnalogWaves - 1);
        if (cat == 1) return kFirstW2Table + std::clamp(wave, 0, w2::kWaveTables - 1);
        return kFirstW2Fm + selectedWave(kTypeFm, cat - kW2FmCat, wave) - kFirstFm;   // laid as the FM type's
    }
    if (type == kTypeFm) {
        const int c = std::clamp(cat, 0, kFmCategories - 1);
        if (c < fm::kCategories) return kFirstFm + c * kFmHWaves + std::clamp(wave, 0, kFmHWaves - 1);
        return kFirstFm + fm::kCategories * kFmHWaves + (c - fm::kCategories) * kFmIWaves
               + std::clamp(wave, 0, kFmIWaves - 1);
    }
    if (type != kTypeWave) return waveAt(cat, wave);
    const auto& cats = wave_bank::kCategories;
    const auto& c = cats[std::clamp(cat, 0, int(std::size(cats)) - 1)];
    return kWaveCount + c.first + std::clamp(wave, 0, c.count - 1);
}

// The OSC TYPE of a selectedWave.
[[nodiscard]] constexpr int typeOf(int wave) {
    return wave < kWaveCount ? kTypeAnalog : wave < kFirstFm ? kTypeWave : wave < kFirstW2 ? kTypeFm : kTypeW2;
}

// A wave as the firmware names it (kOscBank, kOscCat, kOscWave: bank 0 ANALOG, 1 FM-H, 2 FM-I,
// 3 WAVE), and as the panel places it (selectedWave's TYPE, CAT and WAVE).
struct FirmwareWave {
    int bank = 0, cat = 0, wave = 0;
};
struct WavePosition {
    int type = 0, cat = 0, wave = 0;
};

// The firmware's name of a selectedWave of the Stage 4 (below kFirstW2: W2's have none).
[[nodiscard]] inline FirmwareWave firmwareWaveOf(int wave) {
    if (typeOf(wave) == kTypeAnalog) return {0, kWaves[wave].firmwareCat, kWaves[wave].firmwareWave};
    if (typeOf(wave) == kTypeWave) {
        const auto& w = wave_bank::kWaves[wave - kWaveCount];
        return {3, w.category, w.wave};
    }
    const FmWave f = fmWave(wave - kFirstFm);
    return {f.bank, f.category, f.wave};
}

// The panel's position of the firmware's wave `f`; false when the panel has no such wave.
// selectedWave of the position is the wave firmwareWaveOf names (stage_import_test).
[[nodiscard]] inline bool wavePosition(FirmwareWave f, WavePosition& out) {
    if (f.bank == 0) {
        for (int c = 0; c < int(std::size(kWaveCategories)); ++c) {
            const auto& category = kWaveCategories[c];
            if (category.firmwareCat != f.cat) continue;
            for (int w = 0; w < category.count; ++w)
                if (kWaves[category.first + w].firmwareWave == f.wave) {
                    out = {kTypeAnalog, c, w};
                    return true;
                }
        }
        return false;
    }
    if (f.bank == 3) {
        for (const auto& w : wave_bank::kWaves)
            if (w.category == f.cat && w.wave == f.wave) {
                // the panel's WAVE position is the wave's place in its category's run
                out = {kTypeWave, f.cat, int(&w - wave_bank::kWaves) - wave_bank::kCategories[f.cat].first};
                return true;
            }
        return false;
    }
    if (f.bank == 1 || f.bank == 2) {   // FM-H, FM-I: the panel's CAT runs FM-H's five, then FM-I's
        if (f.cat < 0 || f.cat >= fm::kCategories || f.wave < 0 || f.wave >= fm::kWaves[f.bank - 1]) return false;
        out = {kTypeFm, (f.bank - 1) * fm::kCategories + f.cat, f.wave};
        return true;
    }
    return false;
}

// The generator words a selectedWave's stage draws a call on each lane (misc.h noiseSteps): 0 for
// a wave that draws no noise.
[[nodiscard]] constexpr int noiseStepsOf(int wave) {
    return typeOf(wave) == kTypeAnalog ? noiseSteps(kWaves[wave].firmwareCat, kWaves[wave].firmwareWave) : 0;
}

// Whether a selectedWave reads the WAVE tables (the WAVE type, ANALOG SUPER 2..4): silent without
// the OS image.
[[nodiscard]] constexpr bool readsWaveBank(int wave) {
    return typeOf(wave) == kTypeWave || (typeOf(wave) == kTypeAnalog && kWaves[wave].waveTable >= 0);
}

// A wave table is read by SUPER 2..4's stage alone (process), and is one of the bank's.
static_assert(std::ranges::all_of(kWaves, [](const PlayableWave& w) {
    const bool super24 = w.firmwareCat == 6 && w.firmwareWave >= 2;
    return super24 == (w.waveTable >= 0) && w.waveTable < wave_bank::kTables;
}));

// Every SYNC wave the panel lists has its level words (wave_level.h syncLevel).
static_assert(std::ranges::all_of(kWaves, [](const PlayableWave& w) {
    return w.firmwareCat != 2 || (w.firmwareWave >= 0 && w.firmwareWave < int(std::size(sync_level_words::kSyncLevelBits)));
}));

// The level a selectedWave's stage output takes before the filter: its P[16] (wave_level.h). That
// table's cutoff factors are not applied (the user's choice: the filter keeps the firmware's index
// law).
[[nodiscard]] constexpr float selectedLevel(int wave) {
    switch (typeOf(wave)) {
        case kTypeAnalog: return analogWaveLevel(kWaves[wave].firmwareCat, kWaves[wave].firmwareWave);
        case kTypeWave: return waveLevel(LevelRow::Wave);
        case kTypeFm: return waveLevel(LevelRow::Fm);
        // W2: no row and no factor, the Wave 2 record's own output gain 0.25 is its level
        // (wave2-port ticket 88, the user's choice 2026-12-14)
        default: return 1.0f;
    }
}

// What the display names for a selectedWave: its type, category and wave (FM: the partial, or
// the semitones).
struct WaveNames {
    const char* type;
    const char* category;
    std::string wave;
};
[[nodiscard]] inline WaveNames waveNames(int wave) {
    if (typeOf(wave) == kTypeAnalog) return {"ANALOG", categoryOf(wave).name, kWaves[wave].name};
    if (typeOf(wave) == kTypeWave) {
        const auto& w = wave_bank::kWaves[wave - kWaveCount];
        return {"WAVE", wave_bank::kCategories[w.category].name, w.name};
    }
    if (typeOf(wave) == kTypeW2 && wave < kFirstW2Table) return {"W2", "ANALOG", kW2AnalogNames[wave - kFirstW2]};
    if (wave >= kFirstW2Fm) {   // the image's group, the FM type's partial or semitones (its ratio word)
        const FmWave f = fmWave(wave - kFirstW2Fm);
        return {"W2", w2::kFmCategoryNames[fmObject(f)], fm::waveName(f.bank, f.wave)};
    }
    // the record's own name is in the user's image (w2::WaveTable::name)
    if (typeOf(wave) == kTypeW2) return {"W2", "WAVE TABLE", "Table " + std::to_string(wave - kFirstW2Table + 1)};
    const FmWave f = fmWave(wave - kFirstFm);
    return {"FM", fm::kCategoryNames[f.bank - 1][f.category], fm::waveName(f.bank, f.wave)};
}

template <class T>
struct OscillatorT {
    SubOsc0T<T> sub;
    // PURE and MISC (tickets 10, 16): the firmware's stages, PURE 3..5 one (0x121B99)
    Pure0T<T> pure0;
    Pure1T<T> pure1;
    Pure2T<T> pure2;
    PurePulseT<T> pulse;
    Pure6T<T> pure6;
    Misc0T<T> misc0;
    Misc1T<T> misc1;
    Misc2T<T> misc2;
    Sync1T<T> sync1;
    Sync2T<T> sync2;
    Sync3T<T> sync3;
    Sync4T<T> sync4;
    Sync5T<T> sync5;
    Sync6T<T> sync6;
    Sync7T<T> sync7;
    Sync8T<T> sync8;
    Shape0T<T> shape0;
    Shape1T<T> shape1;
    Shape2T<T> shape2;
    Shape3T<T> shape3;
    Shape4T<T> shape4;
    ShapeSine0T<T> sine0;
    ShapeSine1T<T> sine1;
    ShapeSine2T<T> sine2;
    ShapeSine3T<T> sine3;
    ShapeSine4T<T> sine4;
    ShapeSine5T<T> sine5;
    // the unison stages read their P words (unison.h); MULTI's are its wave's (select)
    MultiT<T> multi{*stageWords(5, 0)};
    Super0T<T> super0{*stageWords(6, 0)};
    Super1T<T> super1{*stageWords(6, 1)};
    // SUPER 2..4: one stage, pointed at the selected wave's WAVE table each call, as `bank`
    Super24T<T> super24{*stageWords(6, 2)};
    // the WAVE type: one stage, pointed at the selected wave's table each call
    WaveBankT<T> bank{unison_words::kBootTable};
    // select's: the wave, UNISON's level, the single-oscillator stages' level words (none at 0)
    int wave_ = 0, unison_ = 0;
    const OscUnisonWords* uni_ = nullptr;
    // the FM type: one stage, its table built when the wave changes (fm.h select, not per call)
    FmStageT<T> fm;

    // Every state word of every stage, for a voice starting on one lane.
    template <class F>
    void forEachState(F f) {
        sub.forEachState(f);
        pure0.forEachState(f);
        pure1.forEachState(f);
        pure2.forEachState(f);
        pulse.forEachState(f);
        pure6.forEachState(f);
        misc0.forEachState(f);
        misc1.forEachState(f);
        misc2.forEachState(f);
        sync1.forEachState(f);
        sync2.forEachState(f);
        sync3.forEachState(f);
        sync4.forEachState(f);
        sync5.forEachState(f);
        sync6.forEachState(f);
        sync7.forEachState(f);
        sync8.forEachState(f);
        shape0.forEachState(f);
        shape1.forEachState(f);
        shape2.forEachState(f);
        shape3.forEachState(f);
        shape4.forEachState(f);
        sine0.forEachState(f);
        sine1.forEachState(f);
        sine2.forEachState(f);
        sine3.forEachState(f);
        sine4.forEachState(f);
        sine5.forEachState(f);
        multi.forEachState(f);
        super0.forEachState(f);
        super1.forEachState(f);
        super24.forEachState(f);
        bank.forEachState(f);
    }

    // A voice starting on `lane`: every state word of the lane zeroed, then the unison
    // stages' phases at their staggered start (unison.h). The noise generator words go on (misc.h).
    void startLane(int lane) {
        forEachState([lane](auto& s) { setWord(s, lane, 0); });
        multi.startLane(lane);
        super0.startLane(lane);
        super1.startLane(lane);
        super24.startLane(lane);
        bank.startLane(lane);
        fm.startLane(lane);
        misc0.startLane(lane);
    }

    // `lane`'s noise stages start their next call after the generator words x, y and jump `skip`
    // after each call (misc.h NoiseLanesT::set; the section's stream).
    void setNoise(int lane, std::uint32_t x, std::uint32_t y, NoiseJump skip) {
        pure6.noise.set(lane, x, y, skip);
        misc0.noise.set(lane, x, y, skip);
        misc1.noise.set(lane, x, y, skip);
    }

    // The note a voice starting on `lane` plays: the FM stage's position word W.
    void setNote(int lane, float midi) { fm.setNote(lane, midi); }

    // The wave (selectedWave) and UNISON's level 0..3 (kUnisonLevels) the next calls play: the
    // level's words resolved here, once a change, for every stage that reads them (osc_unison.h
    // oscUnisonWords, unison.h unisonWords, fm.h's level rows). The stages with UNISON are the
    // tables' (analog_section_test fails a listed stage this does not wire).
    void select(int wave, int unison) {
        if (wave == wave_ && unison == unison_) return;
        wave_ = wave;
        unison_ = unison;
        uni_ = nullptr;
        if (typeOf(wave) == kTypeW2) return;   // no stage here (kTypeW2)
        if (typeOf(wave) == kTypeFm) {
            const FmWave f = fmWave(wave - kFirstFm);
            fm.select(f.bank, f.category, f.wave, unison);   // builds the table only on a change
            return;
        }
        if (typeOf(wave) == kTypeWave) {
            uni_ = waveUnisonWords(unison);
            return;
        }
        const PlayableWave& w = kWaves[wave];
        uni_ = oscUnisonWords(w.firmwareCat, w.firmwareWave, unison);
        if (w.firmwareCat == 5) multi.words = &unisonWords(unison, unison_words::kMultiFirst + w.firmwareWave);
        super0.words = &unisonWords(unison, 0);
        super1.words = &unisonWords(unison, 1);
        if (w.waveTable >= 0) super24.words = &unisonWords(unison, w.firmwareWave);
    }

    // One call of the selected wave: 4 stage samples into `out`. A WAVE type wave and SUPER 2..4
    // read `waves`, the available bank, or nullptr: then they are silent (no placeholder table).
    // SUPER 2..4's level is the SUPER row's 1 (wave_level.h): the stage applies its own
    // P[16] 0.125, the rule of the other unison rows.
    // With `outY`, lane y's 4 samples into it (ticket 17), and true, at UNISON 1..3 on a stage with
    // the two-lane form. Otherwise `outY` is left as it was and lane y is lane x's (UNISON 0's lane
    // y mirrors lane x: the right channel is a copy, analog_section.h).
    bool process(T out[4], T dt, T shape, const WaveBank* waves = nullptr, T* outY = nullptr) {
        return processLanes(out, unison_ > 0 ? outY : nullptr, dt, shape, waves);
    }

private:
    // process's dispatch: lane x into `out`, and lane y into a non-null `y` where the stage has its
    // own (true then).
    bool processLanes(T out[4], T* y, T dt, T shape, const WaveBank* waves) {
        const auto two = [&](auto& stage, T s) {   // the stages that read uni_ (osc_unison.h)
            stage.process(out, dt, s, uni_, y);
            return uni_ != nullptr && y != nullptr;
        };
        const auto words = [&](auto& stage) {   // the stages on level words of both lanes
            stage.process(out, dt, shape, y);
            return y != nullptr;
        };
        const auto silent = [&] {
            for (int i = 0; i < 4; ++i) out[i] = 0.0f;
            return false;
        };
        const int wave = wave_;
        if (typeOf(wave) == kTypeW2) return silent();
        if (typeOf(wave) == kTypeFm) return words(fm);
        if (typeOf(wave) == kTypeWave) {
            if (waves == nullptr) return silent();
            bank.table = waves->view(wave_bank::kWaves[wave - kWaveCount].id);
            return two(bank, shape);
        }
        const PlayableWave& w = kWaves[wave];
        switch (w.firmwareCat * 16 + w.firmwareWave) {
            case 0 * 16 + 0: return two(pure0, shape);
            case 0 * 16 + 1: return two(pure1, shape);
            case 0 * 16 + 2: return two(pure2, shape);
            case 0 * 16 + 3:
            case 0 * 16 + 4:
            case 0 * 16 + 5:   // the width from OSC CTRL by the engine's law (pure.h)
                return two(pulse, pulseWidth(w.firmwareWave - 3, shape));
            case 0 * 16 + 6: return two(pure6, shape);
            case 1 * 16 + 0: return two(sub, shape);
            case 2 * 16 + 1: return two(sync1, shape);
            case 2 * 16 + 2: return two(sync2, shape);
            case 2 * 16 + 3: return two(sync3, shape);
            case 2 * 16 + 4: return two(sync4, shape);
            case 2 * 16 + 5: return two(sync5, shape);
            case 2 * 16 + 6: return two(sync6, shape);
            case 2 * 16 + 7: return two(sync7, shape);
            case 2 * 16 + 8: return two(sync8, shape);
            case 3 * 16 + 0: return two(shape0, shape);
            case 3 * 16 + 1: return two(shape1, shape);
            case 3 * 16 + 2: return two(shape2, shape);
            case 3 * 16 + 3: return two(shape3, shape);
            case 3 * 16 + 4: return two(shape4, shape);
            case 4 * 16 + 0: return two(sine0, shape);
            case 4 * 16 + 1: return two(sine1, shape);
            case 4 * 16 + 2: return two(sine2, shape);
            case 4 * 16 + 3: return two(sine3, shape);
            case 4 * 16 + 4: return two(sine4, shape);
            case 4 * 16 + 5: return two(sine5, shape);
            case 5 * 16 + 0:
            case 5 * 16 + 1:
            case 5 * 16 + 2:
            case 5 * 16 + 3:
            case 5 * 16 + 4:
            case 5 * 16 + 5:
                return words(multi);
            case 6 * 16 + 0:
                return words(super0);
            case 6 * 16 + 1:
                return words(super1);
            case 6 * 16 + 2:
            case 6 * 16 + 3:
            case 6 * 16 + 4:
                if (waves == nullptr) return silent();   // silent, as WAVE
                super24.table = waves->view(w.waveTable);
                return words(super24);
            case 7 * 16 + 0: return two(misc0, shape);
            case 7 * 16 + 1: return two(misc1, shape);
            case 7 * 16 + 2: return two(misc2, shape);
        }
        return silent();   // not reached: kWaves lists only these
    }
};

using Oscillator = OscillatorT<float>;

}  // namespace nordvst::synth
