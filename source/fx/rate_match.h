#pragma once
// Runs a chain at the firmware's frame rate inside a host-rate stream.
//
// Ported from nd-matrix-1 crates/nord-core/src/fx/fw_rate_match.rs (rev
// 88cceab, PolyForm Noncommercial 1.0.0), operation for operation, and held to
// its output words (tests/golden/rate_match_rust.h).
//
// The firmware runs its routines at F = 43 402.34375 Hz, and their words are
// per-frame coefficients, taps and phase steps. Run once per host frame, every
// corner and rate sits fs / F higher (1.106 at 48 kHz). RateMatch resamples
// the host stream down to F with a windowed sinc, calls the stage once per F
// frame, and resamples its output back up.
//
// - Kernels: Blackman-windowed sincs, 16 zero crossings a side, cut-off F / 2,
//   tabulated at 256 sub-sample phases and linearly interpolated. The rate is
//   VERIFIED (nd-matrix-1's dsp-frame-rate.md); the kernel shape is ASSUMED
//   there, chosen for a passband flat within 0.05 dB to 16 kHz.
// - Latency: latencyFrames() host frames, about 0.8 ms at 48 kHz, plus the
//   stage's own. The first outputs are silence.
// - Range: supports(fs), 44 to about 700 kHz. Below F the up kernel would
//   alias. nd-matrix-1's ring of 128 frames stops at about 169 kHz; this one
//   holds 512, storage only (the words do not change), so 176.4 and 192 kHz
//   run at F too.
// - Real time: Tables allocates and is built off the audio thread; RateMatch
//   itself is fixed rings and counters.

#include "fx/sharc.h"

#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace nordvst::fx {

class RateMatch {
public:
    static constexpr double kFrameRateHz = sharc::kFirmwareRateHz;
    static constexpr int kZeroCrossings = 16;
    static constexpr int kPhases = 256;
    static constexpr int kRing = 512;

    // The kernels of one host rate, shared by every RateMatch at that rate.
    struct Tables {
        double ratio = 1.0;   // host frames per stage frame, fs / F
        int hd = 1;           // half width of the down kernel, host frames
        std::vector<float> down;   // (kPhases + 1) x 2 hd
        std::vector<float> up;     // (kPhases + 1) x 2 kZeroCrossings

        // fs as a float, as nd-matrix-1 takes it (f64::from(fs: f32)) and as
        // supports() reads it
        explicit Tables(double hostRate) {
            ratio = ratioOf(hostRate);
            hd = halfWidth(ratio);
            assert(2 * hd <= kRing);
            down.assign(std::size_t((kPhases + 1) * 2 * hd), 0.0f);
            for (int p = 0; p <= kPhases; ++p) {
                const double frac = double(p) / double(kPhases);
                for (int i = 0; i < 2 * hd; ++i) {
                    // tap i reads host frame floor(c) - hd + 1 + i, so t = c - m
                    const double t = frac + double(hd) - 1.0 - double(i);
                    const double k = sinc(t / ratio) / ratio * blackman(t / (double(kZeroCrossings) * ratio));
                    down[std::size_t(p * 2 * hd + i)] = float(k);
                }
            }
            up.assign(std::size_t((kPhases + 1) * 2 * kZeroCrossings), 0.0f);
            for (int p = 0; p <= kPhases; ++p) {
                const double frac = double(p) / double(kPhases);
                for (int i = 0; i < 2 * kZeroCrossings; ++i) {
                    const double t = frac + double(kZeroCrossings) - 1.0 - double(i);
                    up[std::size_t(p * 2 * kZeroCrossings + i)] =
                        float(sinc(t) * blackman(t / double(kZeroCrossings)));
                }
            }
        }
    };

    static bool supports(double fs) {
        return fs >= 44000.0 && 2 * halfWidth(ratioOf(fs)) <= kRing;
    }

    // Input frames per F frame, the rate taken as a float, as nd-matrix-1
    // takes it (f64::from(fs: f32))
    static double ratioOf(double rate) { return double(float(rate)) / kFrameRateHz; }

    // The down half on its own: an input stream at any supported rate brought
    // down to F. RateMatch runs its own Down, so the two emit the same words.
    class Down {
    public:
        void reset(const Tables* tables) {
            t_ = tables;
            xin_ = {};
            nIn_ = nY_ = 0;
        }

        // The kernel's half width, in input frames: from an input frame's
        // arrival to the F frame centred on it leaving. Exact at an integer
        // ratio (2F); within a frame of it at others.
        static int latencyFrames(double inputRate) {
            return halfWidth(ratioOf(inputRate));
        }

        // One input frame in; `emit(float* frame)` runs on each F frame it
        // completes, zero, one or more times, and may change it in place.
        template <class Emit>
        void push(const float in[2], Emit&& emit) {
            advance(in, [this](float* acc) { convolve(acc); }, emit);
        }

        // One input frame's time passes with no input: `emit` runs on the F
        // frames push() would complete, each starting at zero, so a stage fed
        // at F keeps the down half's schedule. The ring takes silence, so a
        // later push() reads none of the skipped time.
        template <class Emit>
        void skip(Emit&& emit) {
            const float silence[2] = {0.0f, 0.0f};
            advance(silence, [](float*) {}, emit);
        }

        // F frames the next `inputs` input frames complete
        int framesWithin(int inputs) const {
            int n = 0;
            while (complete(nY_ + std::uint64_t(n), nIn_ + std::uint64_t(inputs))) ++n;
            return n;
        }

        const Tables& tables() const { return *t_; }
        // F frames emitted so far; inside `emit`, the index of the one emitted
        std::uint64_t frames() const { return nY_; }

    private:
        // F frame k is centred on input position k * ratio, and complete once
        // `inputs` frames reach half a kernel past it
        bool complete(std::uint64_t k, std::uint64_t inputs) const {
            return std::uint64_t(std::floor(double(k) * t_->ratio)) + std::uint64_t(t_->hd) < inputs;
        }

        template <class Fill, class Emit>
        void advance(const float in[2], Fill&& fill, Emit&& emit) {
            xin_[std::size_t(nIn_ % kRing)] = {in[0], in[1]};
            ++nIn_;
            while (complete(nY_, nIn_)) {
                float acc[2] = {0.0f, 0.0f};
                fill(acc);
                emit(acc);
                ++nY_;
            }
        }

        // the down kernel on F frame nY_
        void convolve(float acc[2]) const {
            const Tables& t = *t_;
            const int hd = t.hd;
            const double c = double(nY_) * t.ratio;
            const std::uint64_t base = std::uint64_t(std::floor(c));
            const Row r = row(t.down, 2 * hd, c - double(base));
            for (int i = 0; i < 2 * hd; ++i) {
                if (base + 1 + std::uint64_t(i) < std::uint64_t(hd)) continue;   // before the first frame
                const std::uint64_t m = base + 1 + std::uint64_t(i) - std::uint64_t(hd);
                const float k = r.at(i);
                const auto& x = xin_[std::size_t(m % kRing)];
                acc[0] += k * x[0];
                acc[1] += k * x[1];
            }
        }

        const Tables* t_ = nullptr;
        std::array<std::array<float, 2>, kRing> xin_{};
        std::uint64_t nIn_ = 0, nY_ = 0;
    };

    void reset(const Tables* tables) {
        down_.reset(tables);
        yout_ = {};
        nOut_ = 0;
    }

    // Host frames of delay of the two kernels at `hostRate`, the stage's own
    // excluded.
    static int latencyFrames(double hostRate) {
        const int l = int(double(Down::latencyFrames(hostRate)) + double(kZeroCrossings) * ratioOf(hostRate));
        return l > 1 ? l : 1;
    }

    // One host frame in, one out. `stage(float* frame)` runs in place on one
    // stage frame, zero, one or two times per host frame.
    template <class Stage>
    void processFrame(const float in[2], float out[2], Stage&& stage) {
        down_.push(in, [&](float* acc) { toStage(acc, stage); });
        up(out, 0.0);
    }

    // One host frame out, for a stage fed at F (analog-port ticket 02):
    // `pull(float* frame)` writes the next F frame, on the host frames the
    // down half would emit it, then `stage` runs on it as above. The F path
    // skips the descent; the up kernel reads `delayF` F frames (fractional,
    // at most kRing - 2 kZeroCrossings) further back, so a source can be
    // held back to the round trip's latency to the sample.
    template <class Pull, class Stage>
    void processFrameAtF(float out[2], Pull&& pull, Stage&& stage, double delayF) {
        down_.skip([&](float* acc) {
            pull(acc);
            toStage(acc, stage);
        });
        up(out, delayF);
    }

    // F frames a stage fed at F takes over the next `hostFrames` host frames
    int framesAtF(int hostFrames) const { return down_.framesWithin(hostFrames); }

    // The stage frames the up kernel still reads, silenced: a copy of another RateMatch then keeps its
    // schedule (the same stage frames on the same host frames) without its sound.
    void forgetStage() { yout_ = {}; }

private:
    template <class Stage>
    void toStage(float* acc, Stage& stage) {
        stage(acc);
        yout_[std::size_t(down_.frames() % kRing)] = {acc[0], acc[1]};
    }

    // stage to host: one host frame from the F frames so far. Output n waits
    // for the F frames around stage position n / ratio, and reads them
    // `delayF` frames further back.
    void up(float out[2], double delayF) {
        const Tables& t = down_.tables();
        const std::uint64_t nY = down_.frames();
        const double ready = double(nOut_) / t.ratio;
        if (std::uint64_t(std::floor(ready)) + std::uint64_t(kZeroCrossings) >= nY) {
            out[0] = out[1] = 0.0f;
            return;
        }
        const double u = ready - delayF;
        if (u < 0.0) {   // before the first F frame
            ++nOut_;
            out[0] = out[1] = 0.0f;
            return;
        }
        const std::uint64_t q0 = std::uint64_t(std::floor(u));
        const Row r = row(t.up, 2 * kZeroCrossings, u - double(q0));
        float acc[2] = {0.0f, 0.0f};
        for (int i = 0; i < 2 * kZeroCrossings; ++i) {
            if (q0 + 1 + std::uint64_t(i) < std::uint64_t(kZeroCrossings)) continue;
            const std::uint64_t q = q0 + 1 + std::uint64_t(i) - std::uint64_t(kZeroCrossings);
            const float k = r.at(i);
            const auto& y = yout_[std::size_t(q % kRing)];
            acc[0] += k * y[0];
            acc[1] += k * y[1];
        }
        ++nOut_;
        out[0] = acc[0];
        out[1] = acc[1];
    }

    static int halfWidth(double ratio) {
        return int(std::ceil(double(kZeroCrossings) * (ratio > 1.0 ? ratio : 1.0))) + 1;
    }
    static double sinc(double x) {
        constexpr double pi = 3.14159265358979323846;
        return std::abs(x) < 1e-12 ? 1.0 : std::sin(pi * x) / (pi * x);
    }
    static double blackman(double x) {
        constexpr double pi = 3.14159265358979323846;
        if (std::abs(x) >= 1.0) return 0.0;
        return 0.42 + 0.5 * std::cos(pi * x) + 0.08 * std::cos(2.0 * pi * x);
    }
    // A (kPhases + 1)-row table at fractional phase `frac`: the two rows
    // around it and the weight between them, found once per frame.
    struct Row {
        const float* a;
        const float* b;
        float w;
        float at(int i) const { return a[i] + (b[i] - a[i]) * w; }
    };
    static Row row(const std::vector<float>& table, int width, double frac) {
        const double x = frac * double(kPhases);
        int p = int(x);
        if (p > kPhases - 1) p = kPhases - 1;
        const float* a = table.data() + std::size_t(p * width);
        return {a, a + width, float(x - double(p))};
    }

    Down down_;
    std::array<std::array<float, 2>, kRing> yout_{};
    std::uint64_t nOut_ = 0;
};

} // namespace nordvst::fx
