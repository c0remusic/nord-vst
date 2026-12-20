#pragma once
// The SYNTH section's three layers A, B and C (analog-port ticket 19), as the Stage 4 plays them:
// each an AnalogSection with its own settings, envelopes, LFO, vibrato, voice mode, glide and
// octave (the firmware has them per layer, INFERRED from its per-layer fields and objects), and
// one voice pool of 48 slots for the three (voice_pool.h, VERIFIED). Each layer's sound goes at F,
// at its LEVEL and PAN (analog_section.h), into its own pair of channels, its effects chain's
// (ticket 21), or the three into one pair.
//
// The layers render one after the other on one set of workers (layer A's). The pool's counter
// moves with the frames rendered. The noise waves' generator streams, one a synth core, are the
// layers' too (misc.h NoiseStreams, analog-port ticket 16). Which layer a key reaches, and its arpeggiator and KB HOLD, are
// the caller's (the processor holds one of each a layer).

#include "synth/analog_section.h"

#include <array>

namespace nordvst::synth {

class SynthLayers {
public:
    static constexpr int kLayers = VoicePool::kLayers;

    SynthLayers() {
        for (int l = 0; l < kLayers; ++l) layers_[std::size_t(l)].share(pool_, l, layers_[0].threads(), noise_);
    }

    AnalogSection& operator[](int layer) { return layers_[std::size_t(layer)]; }
    const AnalogSection& operator[](int layer) const { return layers_[std::size_t(layer)]; }
    const VoicePool& pool() const { return pool_; }

    // Not on the audio thread (the sections start their workers).
    void prepare() {
        pool_.clear();
        noise_.clear();
        for (auto& l : layers_) l.prepare();
    }

    // LFO GROUP (patch-nav ticket 18; manual p. 34: the LFOs' phase is common). Once the sections are set,
    // before a render: a layer whose WAVEFORM, RATE and MST CLK are layer A's takes A's phase as it joins (ASSUMED:
    // A's), and runs the same steps from there. Layers a program stores apart keep their own.
    void groupLfos(bool on) {
        for (std::size_t l = 1; l < kLayers; ++l) {
            const bool with = on && layers_[l].sameLfo(layers_[0]);
            if (with && !withA_[l]) layers_[l].takeLfoPhase(layers_[0]);
            withA_[l] = with;
        }
    }

    // Where a layer's frames go (ticket 21: each to its own effects chain).
    struct Out {
        float* left;
        float* right;
    };

    // Adds the next `count` frames at F of each layer into its `out` (one pair given three times
    // sums them).
    void render(const std::array<Out, kLayers>& out, int count) {
        pool_.advance(count);
        std::array<int, NoiseStreams::kSlots> steps{};
        for (const auto& l : layers_) l.noiseSteps(steps);
        noise_.begin(steps);
        for (int l = 0; l < kLayers; ++l) layers_[std::size_t(l)].render(out[std::size_t(l)].left, out[std::size_t(l)].right, count);
    }
    // Adds the next `count` frames at F of every layer into `left` / `right`.
    void render(float* left, float* right, int count) { render({{{left, right}, {left, right}, {left, right}}}, count); }

private:
    VoicePool pool_;
    NoiseStreams noise_;   // the noise streams of every layer's voices (misc.h)
    std::array<AnalogSection, kLayers> layers_;
    std::array<bool, kLayers> withA_{};   // the layers on A's LFO phase (groupLfos)
};

}  // namespace nordvst::synth
