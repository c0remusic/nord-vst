#pragma once
// The layer effects, as one module: what the plugin hands its layers' audio to.
//
// prepare / set / layer / process, and nothing else crosses this seam. The
// rack owns one stereo buffer per layer: a section renders into `layer(i)`,
// adding as the players do, and `process` runs each layer's chain, adds the
// layers into the output and leaves the used frames of the buffers silent for
// the next span.
//
// **One cadence, one latency.** The firmware routines run on blocks of four
// frames, so the rack gathers four frames of every layer, runs each chain once
// on them and releases them four frames later. The output is therefore always
// latencyFrames() late, whichever units are on: switching one on or off never
// shifts a layer in time, and the host is told the delay once per prepare.
//
// **The firmware's rate.** Every word of every unit is per frame at
// F = 43 402.34 Hz. Where RateMatch supports the host rate (44 kHz and up),
// each layer is resampled to F, its chain runs there, and it is
// resampled back (rate_match.h), so corners, rates and taps sit where the
// hardware puts them. Elsewhere the chains run at the host rate, the LFO
// phase steps rescaled and every filter fs / F off, as before.
//
// A layer that renders at F already (feedAtF: the ANALOG section, analog-port
// ticket 02) skips the descent. Its frames are taken on the host frames the
// descent would emit them, and the up kernel reads it back by what the
// descent would have added less its renderer's own latency, to the sample,
// so every layer keeps latencyFrames().
//
// Every layer takes that path whichever units are on, so the latency never
// moves; the dry sound is therefore band-limited to F / 2 = 21.7 kHz, as the
// hardware's own output is, which only shows at 88.2 kHz and above.
//
// Behind it, so far: one chain per layer, MOD 1, MOD 2 (every type of each),
// AMP SIM/EQ (every model, the filters and the EQ), COMP, DELAY, then REVERB: COMP
// after the amp as nd-matrix-1 places it, its position against DELAY unknown
// (docs/effects-spec.md), taken from nd-matrix-1's chain. The rest
// of the Stage 4 chain (docs/effects-spec.md) lands here unit by unit
// (ticket 21).
//
// **Five layers** (analog-port ticket 21, two-pianos ticket 01): PIANO A and B
// and the SYNTH layers A, B and C, one FX part each as the firmware has them
// (nd-matrix-1 fx-contexts.md, VERIFIED constructor), each chain fed by its
// layer alone.
//
// **A layer with no voice sounding** (setLayerVoiced: every one ended,
// its ON lit or not) keeps its chain running until its input and its output
// have both stayed under kSilence for kTailFrames, the delay's longest echo
// twice over; then its units are passed over, the block going through as it
// is, until either moves again or a voice sounds. A layer holding a voice is
// never passed over, however quiet. The threshold and the length
// are this project's (ASSUMED): a tail under -120 dBFS is cut, and a frozen
// unit resumes where it stopped (an LFO's phase included) when the layer comes
// back. The resampling keeps running, so the layers stay on one schedule, and
// an idle layer 0 still lets out the GLOBAL bus (only its units are passed over).
//
// **GLOBAL** (setGlobal): a unit put GLOBAL runs once, on the sum of the
// layers' chains, in place of each layer's own, with one source's settings.
// The Stage 4 has it for REVERB (the manual's "after the layer faders",
// docs/effects-spec.md), DELAY and COMP; ticket 23 extends it to every unit and
// puts each on the sum, by the user's decision of 2026-12-14 (the firmware
// keeps a unit per layer under GLOBAL DELAY and COMP: a routing departure,
// the units themselves unchanged). The units GLOBAL leaves in the layers run
// there, then the layers are summed, then the GLOBAL units run on the sum in
// the chain's own order: a GLOBAL MOD 1 follows a layer's own COMP. The bus
// gathers each layer's processed block at F and runs the shared units on the
// four frames when the block is released, so its frames keep the layers'
// latency. A layer fed at F is summed in that many F frames later as its own
// up kernel would read it back, rounded to the frame (ASSUMED: under a third of
// an F frame off, 7 us); the bus rides layer 0's up kernel, which reads nothing
// further back, so layer 0 is processed last and must take the host rate.
// Switching a unit GLOBAL or back cuts its tail, as a MODE switch cuts a voice.
//
// **A layer apart** (setApart; the settings page's own outputs, nord-plugin ticket
// 25) goes to an output of its own, and leaves the GLOBAL bus: its chain runs every
// unit it has on, GLOBAL or not, and the bus, which sums the other layers, goes to
// the main output (the user's decision of 2026-12-19). PIANO A apart, the bus no
// longer rides its up kernel: it rides a copy of it that keeps its schedule, so
// its frames keep the layers' latency. Moving a layer apart or back cuts the tails
// it changes, as GLOBAL does.
//
// **SPRING in lanes**: the SYNTH layers run a frame at a time each, together,
// so their blocks fill on the same frame; their chains then run together, and
// those on REVERB SPRING run their SPRINGs side by side (SpringLanes, spring.h),
// each chain's words those of its SPRING alone. A block's chain runs before
// the layer's next frame, as before: a layer takes at most one frame at F per
// host frame (asserted). Under GLOBAL REVERB no layer runs its own REVERB,
// so the SYNTH layers run one after the other, as before, the bus summing
// them in that order (the same sum either way: each layer adds once into
// each bus frame, in layer order).

#include "fx/amp.h"
#include "fx/comp.h"
#include "fx/delay.h"
#include "fx/mod1.h"
#include "fx/mod2.h"
#include "fx/rate_match.h"
#include "fx/reverb.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <cmath>
#include <memory>
#include <utility>
#include <vector>

namespace nordvst::fx {

// One layer's settings, as the program stores them: 0..127 values and types.
struct LayerFx {
    bool mod1On = false;
    int mod1Type = Mod1::kApan;
    int mod1Rate = 64;
    int mod1Amount = 64;
    int mod1Presses = 0;   // the pump pedal's, counted
    bool mod1Clocked = false;     // MST CLK: the Master Clock's subdivisions, Rack::setClock
    bool mod2On = false;
    int mod2Type = Mod2::kPhaser;
    int mod2Rate = 64;
    int mod2Amount = 64;
    bool ampOn = false;
    int ampModel = Amp::kNone;
    bool ampVariation = false;
    int ampDrive = 64;
    int ampBass = 0;     // counts, -60..60
    int ampMid = 0;
    int ampTreble = 0;
    int ampMidFreq = 64;
    bool compOn = false;
    int compAmount = 64;
    bool delayOn = false;
    int delayTempo = 8192;     // kDlyRateClkDiv, 0..16383
    double delayClockBpm = 0.0;   // MST CLK: the Master Clock's tempo; 0, TEMPO runs free
    int delayTaps = 0;         // TAP/SET's, counted
    int delayFeedback = 64;
    int delayMix = 64;
    int delayEffect = 0;       // Delay's numbering: none, CHOR, VIBE, ENS, FLAM, SPACE
    bool delayVariation = false;
    int delayFilter = 0;       // none, HP, LP, BP
    bool delayPingPong = false;
    bool delayAnalog = false;
    bool reverbOn = false;
    int reverbType = Reverb::kSpring;
    bool reverbVariation = false;   // VARIATION or CHORALE
    int reverbMix = 64;      // DRY WET
    int reverbColor = Reverb::kNormal;
};

class Rack {
public:
    static constexpr int kLayers = 5;   // PIANO A, B, SYNTH A, B, C
    static constexpr int kSynth = 2;    // SYNTH A
    // The units, in the chain's order; which of them are GLOBAL.
    enum Unit { kMod1, kMod2, kAmp, kComp, kDelay, kReverb, kUnits };
    using Global = std::array<bool, kUnits>;
    // A voiceless layer's chain is passed over once its input and output
    // stayed under kSilence for kTailFrames F frames (see above, ASSUMED).
    static constexpr float kSilence = 1.0e-6f;
    static constexpr int kTailFrames = 2 * int(delay_law::kMaxSamples);
    // The cadence: every unit's call size must divide it (the firmware
    // routines run on 2 or 4 frames).
    static constexpr int kBlock = 4;
    static_assert(kBlock % Mod1::kBlockFrames == 0 && kBlock % Mod2::kBlockFrames == 0
                  && kBlock % Amp::kBlockFrames == 0 && kBlock % Comp::kBlockFrames == 0
                  && kBlock % Delay::kBlockFrames == 0 && kBlock % Reverb::kBlockFrames == 0);

    struct Layer {
        float* left;
        float* right;
    };

    // The SYNTH layers' REVERBs play SPRING in the lanes, layer A in lane 0.
    Rack() {
        for (int k = kSynth; k < kLayers; ++k) reverb_[std::size_t(k)].runSpringIn(&springLanes_, k - kSynth);
    }

    // Allocates; not on the audio thread. `maxFrames` bounds one `process`.
    void prepare(double hostRate, int maxFrames) {
        maxFrames_ = std::max(1, maxFrames);
        audio_.assign(std::size_t(2 * kLayers * maxFrames_), 0.0f);
        hostRate_ = hostRate;
        tables_ = RateMatch::supports(hostRate) ? std::make_unique<RateMatch::Tables>(hostRate) : nullptr;
        const double unitRate = tables_ ? RateMatch::kFrameRateHz : hostRate;
        for (auto& m : mod1_) m.prepare(unitRate);
        for (auto& m : mod2_) m.prepare(unitRate);
        for (auto& a : amp_) a.prepare(unitRate);
        for (auto& c : comp_) c.prepare(unitRate);
        for (auto& d : delay_) d.prepare(unitRate);
        for (auto& r : reverb_) r.prepare(unitRate);
        shared_.mod1.prepare(unitRate);
        shared_.mod2.prepare(unitRate);
        shared_.amp.prepare(unitRate);
        shared_.comp.prepare(unitRate);
        shared_.delay.prepare(unitRate);
        shared_.reverb.prepare(unitRate);
        // the bus: a span's F frames (never more than its host frames), the
        // longest read-back and two blocks
        std::size_t ring = 1;
        while (ring < std::size_t(maxFrames_) + 64) ring *= 2;
        bus_.resize(2 * ring);
        clear();
    }

    // Host frames from a layer's input to the mix at `hostRate`: the
    // kernels', then the block's four frames at F; the block alone where the
    // chains run at the host rate.
    static int latencyFrames(double hostRate) {
        if (!RateMatch::supports(hostRate)) return kBlock;
        return RateMatch::latencyFrames(hostRate) + int(std::lround(kBlock * RateMatch::ratioOf(hostRate)));
    }
    int latencyFrames() const { return latencyFrames(hostRate_); }

    void set(int layer, const LayerFx& fx) {
        fx_[std::size_t(layer)] = fx;
        apply(layer);
    }

    // Where the Master Clock is at the next frame processed, in quarter notes, its tempo, and whether it
    // jumped there. A layer at F and the bus read it at their own frames, the few of the rate match away.
    void setClock(double beats, double beatsPerSecond, bool jumped) {
        for (auto& m : mod1_) m.setClock(beats, beatsPerSecond, jumped);
        shared_.mod1.setClock(beats, beatsPerSecond, jumped);
    }

    // The units `global` names GLOBAL, each with `source`'s settings as the one unit on the
    // layers' sum; every layer's own unit of them is off.
    void setGlobal(const Global& global, const LayerFx& source) {
        setUnits(source, global, shared_.mod1, shared_.mod2, shared_.amp, shared_.comp, shared_.delay, shared_.reverb);
        if (global == global_) return;
        global_ = global;
        const bool summed = std::find(global.begin(), global.end(), true) != global.end();
        if (summed != summed_) {
            summed_ = summed;
            // what an earlier spell left for frames ahead (a 64 KB clear at most)
            std::fill(bus_.begin(), bus_.end(), 0.0f);
            std::fill(std::begin(busBlock_), std::end(busBlock_), 0.0f);
            syncBus();
        }
        for (int k = 0; k < kLayers; ++k) apply(k);
    }

    // Layer `i` on an output of its own, out of the GLOBAL bus (see above), or back on the main one.
    void setApart(int i, bool apart) {
        const auto k = std::size_t(i);
        if (apart_[k] == apart) return;
        apart_[k] = apart;
        if (i == 0) syncBus();
        apply(i);
    }

    // Silent at once: no frame in flight, and every unit off, the GLOBAL ones too. Switched on again by
    // the next set and setGlobal, each starts afresh, no tail left.
    void silence() {
        clear();
        setGlobal({}, {});
        for (int k = 0; k < kLayers; ++k) set(k, {});
    }

    // Whether layer `i` has a voice sounding: a voiceless layer's chain is
    // passed over once its tail is silent (see above). Every layer is voiced
    // until told.
    void setLayerVoiced(int i, bool voiced) {
        voiceless_[std::size_t(i)] = !voiced;
        if (voiced) quiet_[std::size_t(i)] = 0;
    }
    // Whether layer `i`'s units are passed over now.
    bool idle(int i) const { return voiceless_[std::size_t(i)] && quiet_[std::size_t(i)] >= kTailFrames; }

    // Layer `i`'s gain out of its own chain, before the GLOBAL units and the sum; 1 until told.
    void setOutput(int i, float gain) { output_[std::size_t(i)] = gain; }

    // Layer `i`'s highest sample out of its own chain since the last call, before the GLOBAL units
    // and the sum: what its level meter shows. Read by the thread that processes.
    float takePeak(int i) { return std::exchange(peak_[std::size_t(i)], 0.0f); }

    // Layer `i`'s deepest COMP reduction since the last call, as 1 less the gain (0 for none): its own
    // unit's, or the GLOBAL one's, which acts on every layer. Read by the thread that processes.
    float takeReduction(int i) { return std::exchange(reduction_[std::size_t(i)], 0.0f); }

    int maxFrames() const { return maxFrames_; }

    // Where layer `i` renders, `maxFrames()` frames long, silent between spans.
    Layer layer(int i) {
        float* base = audio_.data() + std::size_t(2 * i * maxFrames_);
        return {base, base + maxFrames_};
    }

    // Layer `i` renders at F from now on, or at the host rate again (analog-
    // port ticket 02). A layer at F skips the descent to F, whose kernel
    // delays the other layers by its half width (RateMatch::Down::
    // latencyFrames). `sourceLatencyF` is what the layer's renderer delays
    // its own sound by, in F frames (the ANALOG voice's 2F decimator: 16.5);
    // the rack reads the layer that much less further back, to the sample,
    // so every layer keeps latencyFrames(). A source later than the descent
    // is not held, and lands the difference late (asserted against). Changing
    // a layer's path while it plays is a discontinuity, as a MODE switch is.
    // Below 44 kHz, where there is no F, the layer keeps the host rate.
    void feedAtF(int i, bool on, double sourceLatencyF = 0.0) {
        assert(i != 0 || !on);   // the GLOBAL bus rides layer 0's up kernel at the host rate
        atF_[std::size_t(i)] = on;
        sourceF_[std::size_t(i)] = sourceLatencyF;
    }
    // The rate layer `i` renders at: F, or the host rate.
    double layerRate(int i) const { return takesF(i) ? RateMatch::kFrameRateHz : hostRate_; }

    // Runs `frames` host frames (at most `maxFrames()`). First, for each
    // layer, `render(int layer, Layer buffer, int count)` adds the layer's
    // next `count` frames at its rate: `frames` at the host rate, at most as
    // many at F. Then each layer's chain runs, layer 0 (PIANO A) last (it
    // carries the GLOBAL bus), and each layer's frames of latencyFrames()
    // earlier are added into its output, `outs[layer]`, the bus's into `main`.
    using Outputs = std::array<Layer, kLayers>;
    template <class Render>
    void process(const Outputs& outs, Layer main, int frames, Render&& render) {
        assert(frames <= maxFrames_);
        for (int k = 0; k < kLayers; ++k) render(k, layer(k), takesF(k) ? match_[std::size_t(k)].framesAtF(frames) : frames);
        assert(!takesF(0));   // the bus rides layer 0's up kernel, which reads nothing further back
        run(1, 1, outs, frames);   // PIANO B
        // SYNTH A, B and C together; under GLOBAL REVERB, where no SPRING runs
        // in a layer, one after the other, so the bus sums them in that order
        if (global_[kReverb])
            for (int k = kSynth; k < kLayers; ++k) run(k, k, outs, frames);
        else
            run(kSynth, kLayers - 1, outs, frames);
        run(0, 0, outs, frames);
        if (summed_ && apart_[0]) busOut(main, frames);
    }
    // Every layer into one output.
    template <class Render>
    void process(float* outLeft, float* outRight, int frames, Render&& render) {
        Outputs outs;
        outs.fill({outLeft, outRight});
        process(outs, {outLeft, outRight}, frames, std::forward<Render>(render));
    }
    // The layers already written through layer(), each at the host rate.
    void process(float* outLeft, float* outRight, int frames) {
        process(outLeft, outRight, frames, [this](int k, Layer, int) {
            assert(!takesF(k));   // a layer at F renders through the callback
            (void)k;
        });
    }

private:
    // Every frame in flight dropped, in the resamplers, the blocks and the bus; nothing is allocated.
    void clear() {
        for (auto& rm : match_) rm.reset(tables_.get());
        for (auto& b : blocks_) std::fill(std::begin(b), std::end(b), 0.0f);
        pos_.fill(0);
        count_.fill(0);
        quiet_.fill(0);
        peak_.fill(0.0f);
        reduction_.fill(0.0f);
        std::fill(bus_.begin(), bus_.end(), 0.0f);
        std::fill(std::begin(busBlock_), std::end(busBlock_), 0.0f);
        pending_.fill(false);
        syncBus();
    }

    // Where the bus runs out of PIANO A's path (busOut), it takes PIANO A's schedule from here on, its
    // up kernel's frames silenced: those it holds are PIANO A's own.
    void syncBus() {
        if (!summed_ || !apart_[0]) return;
        busMatch_ = match_[0];
        busMatch_.forgetStage();
        busCount_ = count_[0];
    }

    bool takesF(int i) const { return tables_ && atF_[std::size_t(i)]; }

    // Layer `layer`'s units, those GLOBAL off unless it is apart.
    void apply(int layer) {
        const auto k = std::size_t(layer);
        Global own;
        for (std::size_t u = 0; u < own.size(); ++u) own[u] = !global_[u] || apart_[k];
        setUnits(fx_[k], own, mod1_[k], mod2_[k], amp_[k], comp_[k], delay_[k], reverb_[k]);
    }

    // The units' settings from `fx`, each on only where `on` lets it.
    static void setUnits(const LayerFx& fx, const Global& on, Mod1& mod1, Mod2& mod2, Amp& amp, Comp& comp,
                         Delay& delay, Reverb& reverb) {
        mod1.set(fx.mod1On && on[kMod1], fx.mod1Type, fx.mod1Rate, fx.mod1Amount, fx.mod1Presses, fx.mod1Clocked);
        mod2.set(fx.mod2On && on[kMod2], fx.mod2Type, fx.mod2Rate, fx.mod2Amount);
        amp.set(fx.ampOn && on[kAmp], fx.ampModel, fx.ampVariation, fx.ampDrive, fx.ampBass, fx.ampMid, fx.ampTreble,
                fx.ampMidFreq);
        comp.set(fx.compOn && on[kComp], fx.compAmount);
        delay.set(fx.delayOn && on[kDelay], fx.delayTempo, fx.delayFeedback, fx.delayMix, fx.delayEffect,
                  fx.delayVariation, fx.delayFilter, fx.delayPingPong, fx.delayAnalog, fx.delayClockBpm,
                  fx.delayTaps);
        reverb.set(fx.reverbOn && on[kReverb], fx.reverbType, fx.reverbVariation, fx.reverbMix, fx.reverbColor);
    }

    // Layers `first` to `last` over the span, a frame at a time each, their
    // full blocks' chains together after each frame; each into its output,
    // their buffers left silent.
    void run(int first, int last, const Outputs& outs, int frames) {
        std::array<Pass, kLayers> passes;
        for (int k = first; k <= last; ++k) passes[std::size_t(k)] = begin(k);
        for (int i = 0; i < frames; ++i) {
            for (int k = first; k <= last; ++k) step(passes[std::size_t(k)], i, outs[std::size_t(k)]);
            chains();
        }
        for (int k = first; k <= last; ++k) end(passes[std::size_t(k)], frames);
    }

    // A layer's walk over a span: its buffer, the frames handed to its
    // resampler so far, and where its up kernel reads back.
    struct Pass {
        int l = 0;
        Layer buffer{};
        int taken = 0;
        double delayF = 0.0;
    };

    Pass begin(int l) {
        const auto c = std::size_t(l);
        Pass pass{l, layer(l)};
        busDelay_[c] = 0;
        if (takesF(l)) {
            double delayF = double(RateMatch::Down::latencyFrames(hostRate_)) / tables_->ratio - sourceF_[c];
            // A source later than the descent lands late, by under one
            // host frame at most: the ANALOG voice's 16.5 F frames at
            // 192 kHz land 0.99 frame late (the descent's half width is
            // 16.28 F frames there), and 0.07 at 176.4 kHz.
            assert(delayF * tables_->ratio > -1.0);
            delayF = std::max(0.0, delayF);
            busDelay_[c] = int(std::lround(delayF));
            pass.delayF = delayF;
        }
        return pass;
    }

    // Host frame `i` of the layer: through its chain, into its output.
    void step(Pass& pass, int i, Layer out) {
        const int l = pass.l;
        const auto c = std::size_t(l);
        const auto stage = [this, l](float* frame) { gather(l, frame); };
        float y[2];
        if (takesF(l)) {
            const auto pull = [&pass](float* frame) {
                frame[0] = pass.buffer.left[pass.taken];
                frame[1] = pass.buffer.right[pass.taken];
                ++pass.taken;
            };
            match_[c].processFrameAtF(y, pull, stage, pass.delayF);
        } else {
            y[0] = pass.buffer.left[i];
            y[1] = pass.buffer.right[i];
            if (tables_)
                match_[c].processFrame(y, y, stage);
            else
                stage(y);
        }
        out.left[i] += y[0];
        out.right[i] += y[1];
    }

    // PIANO A apart: the bus's frames into `main`, through the copy of its up kernel.
    void busOut(Layer main, int frames) {
        const auto stage = [this](float* frame) {
            frame[0] = frame[1] = 0.0f;
            fromBus(busCount_++, frame);
        };
        for (int i = 0; i < frames; ++i) {
            float y[2] = {0.0f, 0.0f};
            if (tables_)   // on PIANO A's schedule, its silent descent skipped
                busMatch_.processFrameAtF(y, [](float*) {}, stage, 0.0);
            else
                stage(y);
            main.left[i] += y[0];
            main.right[i] += y[1];
        }
    }

    // The layer's buffer left silent for the next span.
    void end(const Pass& pass, int frames) {
        std::fill_n(pass.buffer.left, frames, 0.0f);
        std::fill_n(pass.buffer.right, frames, 0.0f);
    }

    // One frame of layer `l` at the chains' rate, in place: the slot holds the
    // processed frame of one block ago, which goes out, and this frame goes in.
    // A full block runs the layer's chain on it. Under GLOBAL the block
    // goes to the bus instead, and layer 0 lets out the bus's frame.
    // A full block waits for the other layers' frames of the host frame
    // (chains); layer 0's runs at once, the bus reading it back.
    void gather(int l, float* frame) {
        const auto k = std::size_t(l);
        assert(!pending_[k]);   // one frame at F per host frame: the block's chain ran
        const std::uint64_t at = count_[k]++;
        float* slot = blocks_[k] + 2 * pos_[k];
        std::swap(slot[0], frame[0]);
        std::swap(slot[1], frame[1]);
        if (++pos_[k] == kBlock) {
            pos_[k] = 0;
            pending_[k] = true;
            start_[k] = at + 1 - kBlock;
            if (l == 0) chains();
        }
        if (l == 0 && summed_ && !apart_[0]) fromBus(at, frame);
    }

    // The waiting blocks through their chains, the SPRINGs among them in
    // lanes; under GLOBAL each block into the bus.
    void chains() {
        std::array<float*, SpringLanes::kLanes> lanes{};
        std::array<bool, kLayers> ran{};
        bool any = false;
        for (std::size_t k = 0; k < kLayers; ++k) {
            if (!pending_[k]) continue;
            ran[k] = front(k);
            if (!ran[k]) continue;
            if (reverb_[k].inLanes()) {
                lanes[k - kSynth] = blocks_[k];
                any = true;
            } else {
                reverb_[k].processBlock(blocks_[k]);
            }
        }
        if (any) springLanes_.process(lanes);
        for (std::size_t k = 0; k < kLayers; ++k) {
            if (!pending_[k]) continue;
            back(k, ran[k]);
            if (summed_ && !apart_[k]) toBus(k, start_[k]);
            pending_[k] = false;
        }
    }

    // Layer `k`'s chain on its block is front, its REVERB, back: front runs
    // the units before the REVERB and says whether the chain runs at all,
    // passed over while the layer is idle.
    static_assert(Reverb::kBlockFrames == kBlock);   // one REVERB call a block, in lanes or alone
    bool front(std::size_t k) {
        float* block = blocks_[k];
        in_[k] = voiceless_[k] ? peak(block) : 0.0f;
        if (idle(int(k)) && in_[k] < kSilence) return false;
        over(mod1_[k], block);
        over(mod2_[k], block);
        over(amp_[k], block);
        over(comp_[k], block);
        reduction_[k] = std::max(reduction_[k], comp_[k].reduction());
        over(delay_[k], block);
        return true;
    }
    // A unit over a block, in its own call size.
    template <class U>
    static void over(U& unit, float* block) {
        for (int f = 0; f < kBlock; f += U::kBlockFrames) unit.processBlock(block + 2 * f);
    }
    // After the REVERB: the layer's output gain, its peak kept, a voiceless
    // layer's silence counted. Passed over, it is silent and neither moves.
    void back(std::size_t k, bool ran) {
        if (!ran) return;
        for (float& x : blocks_[k]) x *= output_[k];
        const float out = peak(blocks_[k]);
        peak_[k] = std::max(peak_[k], out);
        if (voiceless_[k])
            quiet_[k] = in_[k] < kSilence && out < kSilence ? std::min(quiet_[k] + kBlock, kTailFrames) : 0;
    }
    static float peak(const float* block) {
        float p = 0.0f;
        for (int i = 0; i < 2 * kBlock; ++i) p = std::max(p, std::abs(block[i]));
        return p;
    }

    // Layer `k`'s processed block, F frames `start` on, added into the bus
    // that many frames later as its up kernel would read it back; the layer
    // itself lets out silence.
    void toBus(std::size_t k, std::uint64_t start) {
        const std::size_t mask = bus_.size() / 2 - 1;
        for (int f = 0; f < kBlock; ++f) {
            float* b = bus_.data() + 2 * ((start + std::uint64_t(f + busDelay_[k])) & mask);
            b[0] += blocks_[k][2 * f];
            b[1] += blocks_[k][2 * f + 1];
        }
        std::fill(std::begin(blocks_[k]), std::end(blocks_[k]), 0.0f);
    }

    // The bus's frame `at` added into `frame`: at each block's first frame the
    // block before it, now gathered from every layer, goes through the GLOBAL
    // units, then lets out a frame at a time, a block late as a layer's does.
    void fromBus(std::uint64_t at, float* frame) {
        const int pos = int(at % kBlock);
        if (pos == 0 && at >= kBlock) {
            const std::size_t mask = bus_.size() / 2 - 1;
            for (int f = 0; f < kBlock; ++f) {
                float* b = bus_.data() + 2 * ((at - kBlock + std::uint64_t(f)) & mask);
                busBlock_[2 * f] = b[0];
                busBlock_[2 * f + 1] = b[1];
                b[0] = b[1] = 0.0f;
            }
            over(shared_.mod1, busBlock_);
            over(shared_.mod2, busBlock_);
            over(shared_.amp, busBlock_);
            over(shared_.comp, busBlock_);
            for (float& r : reduction_) r = std::max(r, shared_.comp.reduction());
            over(shared_.delay, busBlock_);
            over(shared_.reverb, busBlock_);
        }
        frame[0] += busBlock_[2 * pos];
        frame[1] += busBlock_[2 * pos + 1];
    }

    int maxFrames_ = 0;
    std::vector<float> audio_;
    std::array<Mod1, kLayers> mod1_;
    std::array<Mod2, kLayers> mod2_;
    std::array<Amp, kLayers> amp_;
    std::array<Comp, kLayers> comp_;
    std::array<Delay, kLayers> delay_;
    std::array<Reverb, kLayers> reverb_;
    float blocks_[kLayers][2 * kBlock] = {};
    std::array<int, kLayers> pos_{};
    std::array<std::uint64_t, kLayers> count_{};   // F frames each layer has gathered
    std::array<LayerFx, kLayers> fx_{};            // each layer's settings, as set
    std::array<bool, kLayers> voiceless_{};        // setLayerVoiced
    std::array<int, kLayers> quiet_{};             // F frames a voiceless layer has been silent, up to kTailFrames
    std::array<float, kLayers> peak_{};            // takePeak
    std::array<float, kLayers> reduction_{};       // takeReduction
    std::array<float, kLayers> output_ = [] { std::array<float, kLayers> a; a.fill(1.0f); return a; }();   // setOutput
    // GLOBAL: the units it names, one of each on the bus, the bus's ring of F
    // frames and the block it lets out, each layer's read-back in F frames
    Global global_{};
    bool summed_ = false;   // some unit is GLOBAL: the layers go to the bus
    struct {
        Mod1 mod1;
        Mod2 mod2;
        Amp amp;
        Comp comp;
        Delay delay;
        Reverb reverb;
    } shared_;
    std::vector<float> bus_;
    float busBlock_[2 * kBlock] = {};
    std::array<int, kLayers> busDelay_{};
    // setApart: the layers apart, and PIANO A's up kernel copied for the bus, with its F frame count
    std::array<bool, kLayers> apart_{};
    RateMatch busMatch_;
    std::uint64_t busCount_ = 0;
    // SPRING in lanes, and the blocks waiting for their chains
    SpringLanes springLanes_;
    std::array<bool, kLayers> pending_{};
    std::array<std::uint64_t, kLayers> start_{};   // the waiting block's first F frame
    std::array<float, kLayers> in_{};               // its input's peak, for a voiceless layer
    double hostRate_ = 48000.0;
    std::unique_ptr<RateMatch::Tables> tables_;
    std::array<RateMatch, kLayers> match_;
    std::array<bool, kLayers> atF_{};
    std::array<double, kLayers> sourceF_{};
};

} // namespace nordvst::fx
