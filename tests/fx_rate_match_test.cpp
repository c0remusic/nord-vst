// RateMatch: the port against nd-matrix-1's own RateMatch, word for word
// (golden/rate_match_rust.h, tools/ndm1_rate_match_dump.rs), and the
// properties nd-matrix-1 tests on it: the rates it accepts, a flat passband,
// silence in, silence out, and a bounded latency.
//
// The word check is calibrated: rerun with one input sample nudged by one ulp,
// it must differ.

#include "fx/mod2.h"
#include "fx/rack.h"
#include "fx/rate_match.h"
#include "golden/rate_match_rust.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <limits>
#include <memory>
#include <tuple>
#include <utility>
#include <vector>

namespace {

namespace fx = nordvst::fx;
namespace g = nordvst::golden::rate_match;
// GLOBAL REVERB alone (fx::Rack::Unit order)
constexpr fx::Rack::Global kGlobalReverb{false, false, false, false, false, true};

int failures = 0;

void check(bool ok, const char* what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}

// Seeded noise, the dump's LCG.
float next(std::uint32_t& s) {
    s = s * 1664525u + 1013904223u;
    return float(s >> 8) / 16777216.0f - 0.5f;
}

// Output words of RateMatch at `fs` on the dump's noise; `nudge` changes one
// input sample by one ulp.
std::vector<std::uint32_t> run(float fs, bool onePole, bool nudge = false) {
    const fx::RateMatch::Tables tables(fs);
    fx::RateMatch rm;
    rm.reset(&tables);
    std::uint32_t state = 12345u;
    float y[2] = {0.0f, 0.0f};
    std::vector<std::uint32_t> out;
    for (int n = 0; n < g::kFrames; ++n) {
        float in[2];
        in[0] = next(state);
        in[1] = next(state);
        if (nudge && n == 100) in[0] = std::nextafter(in[0], 1.0f);
        float o[2];
        rm.processFrame(in, o, [&](float* f) {
            if (!onePole) return;
            y[0] = y[0] + 0.3f * (f[0] - y[0]);
            y[1] = y[1] + 0.3f * (f[1] - y[1]);
            f[0] = y[0];
            f[1] = y[1];
        });
        out.push_back(std::bit_cast<std::uint32_t>(o[0]));
        out.push_back(std::bit_cast<std::uint32_t>(o[1]));
    }
    return out;
}

int differing(const std::vector<std::uint32_t>& got, const std::uint32_t* want) {
    int n = 0;
    for (std::size_t i = 0; i < got.size(); ++i) n += got[i] != want[i];
    return n;
}

// Amplitude of a steady sine of `hz` through RateMatch at `fs`, identity stage.
double sineGain(double fs, double hz, float stageGain = 1.0f) {
    const fx::RateMatch::Tables tables(fs);
    fx::RateMatch rm;
    rm.reset(&tables);
    double s = 0, c = 0, p = 0;
    for (int i = 0; i < 20000; ++i) {
        const double ph = 2.0 * 3.14159265358979323846 * hz * i / fs;
        const float in[2] = {float(std::sin(ph)), float(std::sin(ph))};
        float o[2];
        rm.processFrame(in, o, [stageGain](float* f) {
            f[0] *= stageGain;
            f[1] *= stageGain;
        });
        if (i > 2000) {
            s += o[0] * std::sin(ph);
            c += o[0] * std::cos(ph);
            p += 1;
        }
    }
    return 2.0 * std::sqrt(s * s + c * c) / p;
}

} // namespace

int main() {
    std::printf("RateMatch against nd-matrix-1\n");
    for (int r = 0; r < int(std::size(g::kRates)); ++r) {
        const float fs = g::kRates[r];
        const int id = differing(run(fs, false), g::kIdentity[r]);
        const int pole = differing(run(fs, true), g::kOnePole[r]);
        const int nudged = differing(run(fs, true, true), g::kOnePole[r]);
        std::printf("  %.0f Hz: identity %d, one-pole %d, nudged %d of %d words differ\n", fs, id, pole,
                    nudged, 2 * g::kFrames);
        check(id == 0 && pole == 0, "the words are nd-matrix-1's");
        check(nudged > 0, "calibration: a one-ulp input change shows");
    }

    std::printf("properties\n");
    check(fx::RateMatch::supports(44100) && fx::RateMatch::supports(48000) && fx::RateMatch::supports(96000) &&
              fx::RateMatch::supports(176400) && fx::RateMatch::supports(192000) && fx::RateMatch::supports(384000),
          "44.1 to 384 kHz are supported");
    check(!fx::RateMatch::supports(22050) && !fx::RateMatch::supports(43000) && !fx::RateMatch::supports(800000),
          "22.05, 43 and 800 kHz are not");
    const auto worstDb = [](float stageGain) {
        double worst = 0;
        for (double hz : {100.0, 1000.0, 5000.0, 10000.0, 16000.0})
            worst = std::fmax(worst, std::abs(20.0 * std::log10(sineGain(48000, hz, stageGain))));
        return worst;
    };
    const double worst = worstDb(1.0f), skewed = worstDb(0.99f);
    std::printf("  identity passband to 16 kHz at 48 kHz: worst %.4f dB (a 0.99 stage: %.4f)\n", worst, skewed);
    check(worst < 0.05, "flat within 0.05 dB");
    check(skewed >= 0.05, "calibration: a 0.09 dB stage fails it");

    const fx::RateMatch::Tables tables(48000.0);
    fx::RateMatch rm;
    rm.reset(&tables);
    const int lat = fx::RateMatch::latencyFrames(48000.0);
    std::printf("  latency at 48 kHz: %d frames\n", lat);
    check(lat >= 30 && lat <= 50, "latency between 30 and 50 frames");
    bool silent = true;
    for (int i = 0; i < 1000; ++i) {
        const float in[2] = {0.0f, 0.0f};
        float o[2];
        rm.processFrame(in, o, [](float*) {});
        silent = silent && o[0] == 0.0f && o[1] == 0.0f;
    }
    check(silent, "silence stays silent");

    // The down half alone (analog-port ticket 01): at an input rate of 2F it
    // is the ANALOG section's 2:1 decimator. Fed the same stream, it emits the
    // very words the round trip's stage sees, at 2F and at 48 kHz.
    std::printf("the down half alone\n");
    const double twoF = 2.0 * fx::RateMatch::kFrameRateHz;
    check(fx::RateMatch::Tables(twoF).ratio == 2.0, "at 2F the ratio is exactly 2");
    // The words a stream of the dump's noise leaves as F frames: through the
    // round trip's stage, or through a Down alone (`nudge` moves input 101).
    const auto downWords = [](double fs, bool roundTrip, bool nudge = false) {
        const fx::RateMatch::Tables t(fs);
        fx::RateMatch rm;
        rm.reset(&t);
        fx::RateMatch::Down down;
        down.reset(&t);
        std::uint32_t state = 12345u;
        std::vector<std::uint32_t> words;
        const auto keep = [&](const float* f) {
            words.push_back(std::bit_cast<std::uint32_t>(f[0]));
            words.push_back(std::bit_cast<std::uint32_t>(f[1]));
        };
        for (int n = 0; n < 4000; ++n) {
            float in[2] = {next(state), next(state)};
            if (nudge && n == 101) in[0] += 1e-3f;
            float o[2];
            if (roundTrip) rm.processFrame(in, o, keep);
            else down.push(in, keep);
        }
        return words;
    };
    for (double fs : {twoF, 48000.0}) {
        const auto trip = downWords(fs, true);
        const auto alone = downWords(fs, false);
        const auto nudged = downWords(fs, false, true);
        const bool same = trip == alone && !alone.empty();
        const int moved = nudged.size() == trip.size() ? differing(nudged, trip.data()) : -1;
        std::printf("  %.2f Hz: %zu words, %s the round trip's down half, nudged %d\n", fs, alone.size(),
                    same ? "the same as" : "NOT", moved);
        check(same, "the down half alone is the round trip's, word for word");
        // the nudge reaches the F frames whose kernel spans input 101 (odd: at
        // 2F the even taps of the half-band kernel are zero off its centre)
        check(moved >= fx::RateMatch::kZeroCrossings, "calibration: a 1e-3 input change reaches the kernel's span");
    }
    {
        // An impulse at input frame 100 through a Down built at `fs`: the F
        // frame it peaks on (the kernel is centred on k * ratio) and the
        // input during which that frame leaves.
        const auto impulse = [](double fs) {
            const fx::RateMatch::Tables t(fs);
            fx::RateMatch::Down down;
            down.reset(&t);
            std::pair<int, int> at{-1, -1};
            float peak = 0.0f;
            for (int n = 0; n < 400; ++n) {
                const float in[2] = {n == 100 ? 1.0f : 0.0f, 0.0f};
                down.push(in, [&](const float* f) {
                    if (std::abs(f[0]) > peak) {
                        peak = std::abs(f[0]);
                        at = {int(down.frames()), n};
                    }
                });
            }
            return at;
        };
        const int downLat = fx::RateMatch::Down::latencyFrames(twoF);
        const auto [frame, leaves] = impulse(twoF);
        const auto [frame48, leaves48] = impulse(48000.0);
        std::printf("  impulse at input 100: at 2F peak on F frame %d, leaves at input %d (latency %d); "
                    "at 48 kHz frame %d, input %d\n", frame, leaves, downLat, frame48, leaves48);
        check(frame == 50 && leaves == 100 + downLat, "at 2F it peaks on F frame 50, latencyFrames() inputs late");
        check(!(frame48 == 50 && leaves48 == 100 + downLat), "calibration: 48 kHz tables fail 2F's claim");
    }

    // The rack at 48 kHz: each layer through its own RateMatch with the
    // four-frame block as the stage, summed layer 0 then layer 1; every unit
    // off, then MOD 2 on layer 0, run at F on the block.
    std::printf("rack at 48 kHz\n");
    {
        constexpr int n = 4096;
        std::vector<float> in[2][2];
        std::uint32_t state = 777u;
        for (auto& layer : in)
            for (auto& ch : layer) {
                ch.resize(n);
                for (float& v : ch) v = next(state);
            }
        const auto phaser = [](fx::Mod2& u) {
            u.prepare(fx::Mod2::kFirmwareRateHz);
            u.set(true, fx::Mod2::kPhaser, 90, 40);
        };
        const auto reference = [&](bool nudge, bool mod2On) {
            fx::Mod2 unit;
            phaser(unit);
            const fx::RateMatch::Tables tab(48000.0);
            std::vector<float> outL(n, 0.0f), outR(n, 0.0f);
            for (int k = 0; k < 2; ++k) {
                fx::RateMatch m;
                m.reset(&tab);
                float ring[fx::Rack::kBlock][2] = {};
                int pos = 0;
                for (int i = 0; i < n; ++i) {
                    float x[2] = {in[k][0][std::size_t(i)], in[k][1][std::size_t(i)]};
                    if (nudge && k == 1 && i == 500) x[0] = std::nextafter(x[0], 1.0f);
                    float y[2];
                    m.processFrame(x, y, [&](float* f) {
                        std::swap(ring[pos][0], f[0]);
                        std::swap(ring[pos][1], f[1]);
                        pos = (pos + 1) % fx::Rack::kBlock;
                        if (pos == 0 && k == 0 && mod2On) unit.processBlock(&ring[0][0]);
                    });
                    outL[std::size_t(i)] += y[0];
                    outR[std::size_t(i)] += y[1];
                }
            }
            return std::pair{outL, outR};
        };
        std::vector<float> L(n), R(n);
        const auto feed = [&](bool mod2On) {
            auto rackHeap = std::make_unique<fx::Rack>();  // too big for the stack
            fx::Rack& rack = *rackHeap;
            rack.prepare(48000.0, 64);
            rack.set(0, {.mod2On = mod2On, .mod2Type = fx::Mod2::kPhaser, .mod2Rate = 90, .mod2Amount = 40});
            std::fill(L.begin(), L.end(), 0.0f);
            std::fill(R.begin(), R.end(), 0.0f);
            // in uneven host blocks, so the four-frame blocks straddle their edges
            for (int done = 0, step = 1; done < n; done += step, step = step % 37 + 7) {
                const int m = std::min(step, n - done);
                for (int k = 0; k < 2; ++k) {
                    const auto layer = rack.layer(k == 0 ? 0 : fx::Rack::kSynth);
                    std::copy_n(in[k][0].data() + done, m, layer.left);
                    std::copy_n(in[k][1].data() + done, m, layer.right);
                }
                rack.process(L.data() + done, R.data() + done, m);
            }
        };
        const auto count = [&](const std::pair<std::vector<float>, std::vector<float>>& want) {
            int off = 0;
            for (int i = 0; i < n; ++i)
                off += L[std::size_t(i)] != want.first[std::size_t(i)] || R[std::size_t(i)] != want.second[std::size_t(i)];
            return off;
        };
        feed(false);
        const int off = count(reference(false, false)), nudged = count(reference(true, false));
        std::printf("  every unit off: %d of %d frames off the reference, nudged %d\n", off, n, nudged);
        check(off == 0, "the rack is RateMatch around the block, per layer");
        check(nudged > 0, "calibration: a one-ulp input change shows");
        feed(true);
        const int on = count(reference(false, true)), unitOff = count(reference(false, false));
        std::printf("  MOD 2 on layer 0: %d of %d frames off the reference (against a dry one: %d)\n", on, n, unitOff);
        check(on == 0, "with a unit on, the rack is RateMatch around the unit at F");
        check(unitOff > 0, "calibration: the unit shows");

        // an impulse on one layer peaks latencyFrames() later
        auto impHeap = std::make_unique<fx::Rack>();  // too big for the stack
        fx::Rack& imp = *impHeap;
        imp.prepare(48000.0, n);
        imp.layer(fx::Rack::kSynth).left[100] = 1.0f;
        std::vector<float> iL(n, 0.0f), iR(n, 0.0f);
        imp.process(iL.data(), iR.data(), n);
        int peak = 0;
        for (int i = 0; i < n; ++i)
            if (std::abs(iL[std::size_t(i)]) > std::abs(iL[std::size_t(peak)])) peak = i;
        std::printf("  latencyFrames %d, impulse peak %d frames late\n", imp.latencyFrames(), peak - 100);
        check(std::abs(peak - 100 - imp.latencyFrames()) <= 1, "the declared latency is the impulse's, within a frame");
        check(std::abs(peak - 100 - (imp.latencyFrames() + 2)) > 1, "calibration: two frames more fails it");

        // where RateMatch does not go (below 44 kHz), the chains run at the
        // host rate: MOD 2 on four-frame blocks, released kBlock frames late,
        // in uneven host blocks
        constexpr double fs = 32000.0;
        fx::Mod2 unit;
        unit.prepare(fs);
        unit.set(true, fx::Mod2::kPhaser, 90, 40);
        std::vector<float> want(2 * std::size_t(n), 0.0f);
        for (int i = 0; i + fx::Rack::kBlock <= n; i += fx::Rack::kBlock) {
            float block[2 * fx::Rack::kBlock];
            for (int f = 0; f < fx::Rack::kBlock; ++f) {
                block[2 * f] = in[0][0][std::size_t(i + f)];
                block[2 * f + 1] = in[0][1][std::size_t(i + f)];
            }
            unit.processBlock(block);
            for (int f = 0; f < fx::Rack::kBlock && i + f + fx::Rack::kBlock < n; ++f) {
                want[2 * std::size_t(i + f + fx::Rack::kBlock)] = block[2 * f];
                want[2 * std::size_t(i + f + fx::Rack::kBlock) + 1] = block[2 * f + 1];
            }
        }
        const auto hostRack = [&](double rate) {
            auto directHeap = std::make_unique<fx::Rack>();  // too big for the stack
            fx::Rack& direct = *directHeap;
            direct.prepare(rate, 64);
            direct.set(0, {.mod2On = true, .mod2Type = fx::Mod2::kPhaser, .mod2Rate = 90, .mod2Amount = 40});
            std::vector<float> dL(n, 0.0f), dR(n, 0.0f);
            for (int done = 0, step = 1; done < n; done += step, step = step % 37 + 7) {
                const int m = std::min(step, n - done);
                std::copy_n(in[0][0].data() + done, m, direct.layer(0).left);
                std::copy_n(in[0][1].data() + done, m, direct.layer(0).right);
                direct.process(dL.data() + done, dR.data() + done, m);
            }
            int bad = direct.latencyFrames() != fx::Rack::kBlock;
            for (int i = 0; i < n; ++i)
                bad += dL[std::size_t(i)] != want[2 * std::size_t(i)] || dR[std::size_t(i)] != want[2 * std::size_t(i) + 1];
            return bad;
        };
        const int direct = hostRack(fs), wrongRate = hostRack(22050.0);
        std::printf("  32 kHz, chains at the host rate: %d frames off the unit (at 22.05 kHz: %d)\n", direct, wrongRate);
        check(direct == 0, "beyond RateMatch the rack is the unit at the host rate, kBlock late");
        check(wrongRate > 0, "calibration: the unit's rate shows");

        // A layer fed at F (analog-port ticket 02). SYNTH A's host stream,
        // brought to F by a Down alone and fed to a rack whose SYNTH A takes
        // F, leaves word for word what the same stream fed at the host rate
        // leaves: the F path skips the descent, and its frames are taken on
        // the host frames the descent would emit them, so both share one
        // latency. MOD 2 runs on SYNTH A in both.
        std::printf("a layer fed at F\n");
        const auto atF = [&](double rate, int shift) {
            const fx::RateMatch::Tables tab(rate);
            fx::RateMatch::Down down;
            down.reset(&tab);
            std::vector<float> fl, fr;   // SYNTH A at F
            for (int i = 0; i < n; ++i) {
                const float x[2] = {in[1][0][std::size_t(i)], in[1][1][std::size_t(i)]};
                down.push(x, [&](const float* f) {
                    fl.push_back(f[0]);
                    fr.push_back(f[1]);
                });
            }
            fl.erase(fl.begin(), fl.begin() + shift);
            fr.erase(fr.begin(), fr.begin() + shift);
            const auto play = [&](bool synthAtF) {
                auto rackHeap = std::make_unique<fx::Rack>();  // too big for the stack
                fx::Rack& rack = *rackHeap;
                rack.prepare(rate, 64);
                // this source is the descent itself: its latency is the
                // descent's, so the rack holds nothing back
                rack.feedAtF(fx::Rack::kSynth, synthAtF, fx::RateMatch::Down::latencyFrames(rate) / tab.ratio);
                rack.set(fx::Rack::kSynth, {.mod2On = true, .mod2Type = fx::Mod2::kPhaser, .mod2Rate = 90, .mod2Amount = 40});
                std::vector<float> oL(n, 0.0f), oR(n, 0.0f);
                std::size_t used = 0;   // F frames handed to SYNTH A
                bool counted = true;
                for (int done = 0, step = 1; done < n; done += step, step = step % 37 + 7) {
                    const int m = std::min(step, n - done);
                    rack.process(oL.data() + done, oR.data() + done, m, [&](int k, fx::Rack::Layer l, int count) {
                        if (k != 0 && k != fx::Rack::kSynth) return;   // the other layers stay silent
                        const auto& src = in[k == 0 ? 0 : 1];
                        const bool f = k != 0 && synthAtF;
                        counted = counted && (f ? count <= m : count == m);
                        const float* srcL = f ? fl.data() + used : src[0].data() + done;
                        const float* srcR = f ? fr.data() + used : src[1].data() + done;
                        const int avail = f ? int(fl.size() - std::min(used, fl.size())) : count;
                        std::copy_n(srcL, std::min(count, avail), l.left);
                        std::copy_n(srcR, std::min(count, avail), l.right);
                        if (f) used += std::size_t(count);
                    });
                }
                return std::tuple{oL, oR, counted, used};
            };
            const auto [hL, hR, hCounted, hUsed] = play(false);
            const auto [fL, fR, fCounted, fUsed] = play(true);
            int off = 0;
            for (int i = 0; i < n; ++i) off += hL[std::size_t(i)] != fL[std::size_t(i)] || hR[std::size_t(i)] != fR[std::size_t(i)];
            const bool counts = hCounted && fCounted && fUsed == fl.size() + std::size_t(shift);
            return std::pair{off, counts};
        };
        const auto [offAtF, countsAtF] = atF(48000.0, 0);
        const auto [offShifted, countsShifted] = atF(48000.0, 1);
        std::printf("  48 kHz: %d of %d frames off the host-fed layer (F frames one early: %d)\n", offAtF, n,
                    offShifted);
        check(offAtF == 0, "a layer fed at F leaves what its host stream leaves, word for word");
        check(countsAtF, "the rack asks exactly the F frames the descent would emit");
        check(offShifted > 0, "calibration: F frames one frame early show");

        // A live source at F, with no latency of its own: an impulse on PIANO
        // at host frame 300 and one on SYNTH in the first F frame taken from
        // host frame 300 on leave the rack together, at latencyFrames().
        // Declared as late as the descent, the SYNTH one is not read back and
        // leaves early, which the check must see.
        const auto peaks = [&](double sourceLatencyF) {
            auto rackHeap = std::make_unique<fx::Rack>();  // too big for the stack
            fx::Rack& rack = *rackHeap;
            rack.prepare(48000.0, 64);
            rack.feedAtF(fx::Rack::kSynth, true, sourceLatencyF);
            std::vector<float> oL(n, 0.0f), oR(n, 0.0f);
            bool placed = false;
            for (int i = 0; i < n; ++i)
                rack.process(oL.data() + i, oR.data() + i, 1, [&](int k, fx::Rack::Layer l, int count) {
                    if (k == 0 && i == 300) l.left[0] = 1.0f;
                    if (k == fx::Rack::kSynth && i >= 300 && !placed && count > 0) {
                        l.right[0] = 1.0f;
                        placed = true;
                    }
                });
            const auto peak = [](const std::vector<float>& v) {
                return int(std::max_element(v.begin(), v.end(), [](float a, float b) { return std::abs(a) < std::abs(b); })
                           - v.begin()) - 300;
            };
            return std::pair{peak(oL), peak(oR)};
        };
        const fx::RateMatch::Tables t48(48000.0);
        const auto [piano, synth] = peaks(0.0);
        const auto [pianoLate, synthLate] = peaks(fx::RateMatch::Down::latencyFrames(48000.0) / t48.ratio);
        const int rackLat = fx::Rack::latencyFrames(48000.0);
        std::printf("  live impulses at 48 kHz: PIANO %d, SYNTH at F %d frames late (latencyFrames %d); "
                    "declared as late as the descent: SYNTH %d\n", piano, synth, rackLat, synthLate);
        check(std::abs(piano - rackLat) <= 1 && std::abs(synth - piano) <= 1,
              "a live layer at F leaves with PIANO, latencyFrames() late");
        check(std::abs(synthLate - pianoLate) > 1, "calibration: a wrong source latency shows");
        {
            // below 44 kHz there is no F: a layer asked to take F takes the host
            // rate, and plays as a host-fed one
            auto aHeap = std::make_unique<fx::Rack>();  // too big for the stack
            fx::Rack& a = *aHeap;
            a.prepare(32000.0, 64);
            a.feedAtF(fx::Rack::kSynth, true);
            std::vector<float> oL(37, 0.0f), oR(37, 0.0f);
            int asked = -1;
            a.process(oL.data(), oR.data(), 37, [&](int k, fx::Rack::Layer, int count) {
                if (k == fx::Rack::kSynth) asked = count;
            });
            check(asked == 37 && a.layerRate(fx::Rack::kSynth) == 32000.0, "below 44 kHz a layer fed at F takes the host rate");
            auto cHeap = std::make_unique<fx::Rack>();  // too big for the stack
            fx::Rack& c = *cHeap;
            c.prepare(48000.0, 64);
            c.feedAtF(fx::Rack::kSynth, true);
            check(c.layerRate(fx::Rack::kSynth) == fx::RateMatch::kFrameRateHz && c.layerRate(0) == 48000.0,
                  "at 48 kHz it takes F, and the other layer the host rate");
        }
    }

    std::printf("the layers (ticket 21)\n");
    {
        constexpr int kA = fx::Rack::kSynth, kB = kA + 1;   // SYNTH A and B
        // A rack at 48 kHz on the heap, `setup` applied, `feed(layer, buffer, first host frame, count)`
        // filling each layer a span at a time, `before(rack, first host frame)` ahead of each span:
        // the mix, and the rack after it.
        struct Played {
            std::vector<float> left, right;
            std::unique_ptr<fx::Rack> rack;
        };
        using Feed = std::function<void(int, fx::Rack::Layer, int, int)>;
        const auto play = [](int n, const std::function<void(fx::Rack&)>& setup, const Feed& feed, int span = 64,
                             const std::function<void(fx::Rack&, int)>& before = {}) {
            auto rack = std::make_unique<fx::Rack>();
            rack->prepare(48000.0, 64);
            setup(*rack);
            std::vector<float> L(std::size_t(n), 0.0f), R(std::size_t(n), 0.0f);
            for (int done = 0; done < n; done += span) {
                const int m = std::min(span, n - done);
                if (before) before(*rack, done);
                rack->process(L.data() + done, R.data() + done, m,
                              [&](int k, fx::Rack::Layer out, int count) { feed(k, out, done, count); });
            }
            return Played{std::move(L), std::move(R), std::move(rack)};
        };
        // the largest difference between two mixes, over host frames [from, to)
        const auto apartBy = [](const Played& a, const Played& b, std::size_t from = 0,
                                std::size_t to = std::size_t(-1)) {
            float d = 0.0f;
            for (std::size_t i = from; i < std::min(to, a.left.size()); ++i)
                d = std::max({d, std::abs(a.left[i] - b.left[i]), std::abs(a.right[i] - b.right[i])});
            return d;
        };
        // two bursts of noise, 2000 host frames long, for SYNTH A and B
        constexpr int kBurst = 2000;
        std::vector<float> noise(4 * kBurst);
        std::uint32_t seed = 777u;
        for (auto& v : noise) v = next(seed);
        const auto burst = [&](int which, int at) {   // `which` 0 or 1, host frame `at`, channel by channel
            return [&, which, at](float* l, float* r, int first, int count, int shift) {
                for (int i = 0; i < count; ++i) {
                    const int t = first + i - at - shift;
                    if (t < 0 || t >= kBurst) continue;
                    l[i] += noise[std::size_t(2 * (which * kBurst + t))];
                    r[i] += noise[std::size_t(2 * (which * kBurst + t) + 1)];
                }
            };
        };
        const auto one = burst(0, 100), two = burst(1, 600);

        // PIANO B (two-pianos ticket 01) has its own chain: a sound in A and one in B, an echo on B
        // alone, are the two played apart, summed; the echo on A instead shows.
        {
            const fx::LayerFx tap{.delayOn = true, .delayTempo = 16000, .delayFeedback = 60, .delayMix = 100};
            const auto pianos = [&](bool a, bool b, int echoOn) {
                return play(
                    8000, [&](fx::Rack& r) { r.set(echoOn, tap); },
                    [&](int k, fx::Rack::Layer out, int first, int count) {
                        if (k == 0 && a) one(out.left, out.right, first, count, 0);
                        if (k == 1 && b) two(out.left, out.right, first, count, 0);
                    });
            };
            const auto both = pianos(true, true, 1), onA = pianos(true, true, 0);
            auto apart = pianos(false, true, 1);
            const auto alone = pianos(true, false, 1);
            for (std::size_t i = 0; i < apart.left.size(); ++i) apart.left[i] += alone.left[i], apart.right[i] += alone.right[i];
            check(apartBy(both, apart) == 0.0f, "PIANO A and B each go through their own chain, word for word");
            check(apartBy(both, onA) > 0.01f, "calibration: the other piano's echo shows");
        }

        // GLOBAL REVERB: one REVERB on the sum of the layers' chains, which is
        // the same REVERB in one layer's chain fed the sum.
        const fx::LayerFx hall{.reverbOn = true, .reverbType = fx::Reverb::kHall, .reverbMix = 100};
        constexpr int n = 24000;
        const auto bus = play(
            n, [&](fx::Rack& r) { r.setGlobal(kGlobalReverb, hall); },
            [&](int k, fx::Rack::Layer out, int first, int count) {
                if (k == kA) one(out.left, out.right, first, count, 0);
                if (k == kB) two(out.left, out.right, first, count, 0);
            });
        const auto summed = [&](int shift) {
            return play(
                n, [&](fx::Rack& r) { r.set(kA, hall); },
                [&](int k, fx::Rack::Layer out, int first, int count) {
                    if (k != kA) return;
                    one(out.left, out.right, first, count, 0);
                    two(out.left, out.right, first, count, shift);
                });
        };
        float peak = 0.0f;
        for (const float v : bus.left) peak = std::max(peak, std::abs(v));
        const float off = apartBy(bus, summed(0)), shifted = apartBy(bus, summed(1));
        std::printf("  GLOBAL REVERB against the sum through one chain: %.3g (peak %.3g), the second layer one frame "
                    "late: %.3g\n", off, peak, shifted);
        check(peak > 0.05f && off <= 1.0e-4f * peak,
              "GLOBAL REVERB is the REVERB on the layers' sum, to rounding");
        check(shifted > 100.0f * off, "calibration: a layer one frame late shows");

        // A layer fed at F reaches the bus as late as it reaches the mix: an
        // impulse on PIANO and one on a SYNTH layer at F, under a GLOBAL bus
        // with no REVERB, leave together, latencyFrames() late.
        const auto peaks = [&](double sourceLatencyF) {
            bool placed = false;
            const auto out = play(
                2000,
                [&](fx::Rack& r) {
                    r.feedAtF(kB, true, sourceLatencyF);
                    r.setGlobal(kGlobalReverb, {});
                },
                [&](int k, fx::Rack::Layer l, int first, int count) {
                    if (k == 0 && first <= 300 && 300 < first + count) l.left[300 - first] = 1.0f;
                    if (k == kB && first >= 300 && !placed && count > 0) {
                        l.right[0] = 1.0f;
                        placed = true;
                    }
                },
                1);   // a frame at a time, so the F impulse lands on host frame 300
            const auto at = [](const std::vector<float>& v) {
                return int(std::max_element(v.begin(), v.end(), [](float a, float b) { return std::abs(a) < std::abs(b); })
                           - v.begin()) - 300;
            };
            return std::pair{at(out.left), at(out.right)};
        };
        const auto [piano, synth] = peaks(0.0);
        const fx::RateMatch::Tables t48(48000.0);
        const auto [pianoLate, synthLate] = peaks(fx::RateMatch::Down::latencyFrames(48000.0) / t48.ratio);
        std::printf("  under GLOBAL: PIANO %d, SYNTH at F %d frames late (latencyFrames %d); declared as late as the "
                    "descent: SYNTH %d\n", piano, synth, fx::Rack::latencyFrames(48000.0), synthLate);
        check(std::abs(piano - fx::Rack::latencyFrames(48000.0)) <= 1 && std::abs(synth - piano) <= 1,
              "under GLOBAL a layer at F reaches the bus with PIANO");
        check(std::abs(synthLate - pianoLate) > 1, "calibration: a wrong source latency shows");

        // A voiceless layer's chain is passed over once its tail is silent,
        // and never before: its DELAY's echoes come out word for word as a
        // voiced layer's, and only the voiceless one ends idle. The voiced one,
        // a held layer whose voice makes no sound, is never passed over.
        const fx::LayerFx echo{.delayOn = true, .delayFeedback = 0, .delayMix = 100};
        const auto tail = [&](bool on) {
            return play(
                200000,
                [&](fx::Rack& r) {
                    r.set(kB, echo);
                    r.setLayerVoiced(kB, on);
                },
                [&](int k, fx::Rack::Layer out, int first, int count) {
                    if (k == kB) two(out.left, out.right, first, count, 0);
                });
        };
        const auto offOut = tail(false), onOut = tail(true);
        const bool offIdle = offOut.rack->idle(kB), onIdle = onOut.rack->idle(kB);
        float echoes = 0.0f;
        for (std::size_t i = 4000; i < onOut.left.size(); ++i) echoes = std::max(echoes, std::abs(onOut.left[i]));
        const float apart = apartBy(offOut, onOut);
        std::printf("  a voiceless layer's DELAY tail against a voiced one's: %.3g (echoes after the burst peak %.3g); "
                    "idle: voiceless %d, voiced %d\n", apart, echoes, int(offIdle), int(onIdle));
        check(echoes > 0.01f && apart == 0.0f, "a voiceless layer's tail plays out word for word");
        check(offIdle && !onIdle, "a voiceless layer goes idle once its tail is silent, a held one never");

        // A layer that went quiet comes back cleanly: every unit on, a burst,
        // the voice gone and the layer idle, then a voice again and, kOnset
        // frames later, a second burst. Clean: every frame finite; nothing out
        // between the resume and the new input (under 1e-5: no stale state
        // let out); and the resumed peak within 6 dB of a layer that never
        // rested (the frozen modulators' phase moves it). Before the layer
        // rests, its words are the never-resting one's.
        const fx::LayerFx all{.mod1On = true, .mod1Type = 8, .mod1Amount = 100, .mod2On = true, .mod2Type = 10,
                              .mod2Amount = 100, .ampOn = true, .compOn = true, .compAmount = 100, .delayOn = true,
                              .delayFeedback = 32, .delayMix = 64, .reverbOn = true, .reverbType = fx::Reverb::kSpring,
                              .reverbMix = 64};
        constexpr int kResume = 700000, kOnset = 2000, kSpan = 64;   // the SPRING's tail takes ~11 s under kSilence
        const auto again = burst(1, kResume + kOnset);
        const auto rest = [&](bool rests, int& firstIdle) {
            firstIdle = -1;
            return play(
                kResume + 16000, [&](fx::Rack& r) { r.set(kB, all); },
                [&](int k, fx::Rack::Layer out, int first, int count) {
                    if (k != kB) return;
                    two(out.left, out.right, first, count, 0);
                    again(out.left, out.right, first, count, 0);
                },
                kSpan,
                [&](fx::Rack& r, int done) {
                    // idle after the span before: its chain was passed over from inside that span
                    if (firstIdle < 0 && r.idle(kB)) firstIdle = done - kSpan;
                    r.setLayerVoiced(kB, !rests || done < 2600 || done >= kResume);
                });
        };
        int restsAt = 0, neverAt = 0;
        const auto rested = rest(true, restsAt), never = rest(false, neverAt);
        const int arrives = kResume + kOnset;   // the kernels' precursor of the burst comes later than this
        const auto clean = [&](const std::vector<float>& out, const std::vector<float>& ref, float* ratio = nullptr) {
            float stale = 0.0f, peak = 0.0f, refPeak = 0.0f;
            for (std::size_t i = kResume; i < out.size(); ++i) {
                if (!std::isfinite(out[i])) return false;
                float& here = int(i) < arrives ? stale : peak;
                here = std::max(here, std::abs(out[i]));
                refPeak = std::max(refPeak, std::abs(ref[i]));
            }
            if (ratio != nullptr) *ratio = peak / refPeak;
            return stale < 1.0e-5f && peak >= 0.5f * refPeak && peak <= 2.0f * refPeak;
        };
        const std::size_t split = std::size_t(std::max(restsAt, 0));
        const float before = apartBy(rested, never, 0, split), after = apartBy(rested, never, split);
        auto nan = rested.left, stale = rested.left, loud = rested.left, gone = rested.left;
        nan[kResume + 100] = std::numeric_limits<float>::quiet_NaN();
        stale[kResume + 10] += 1.0e-4f;
        loud[kResume + kOnset + 100] += 1.0f;
        std::fill(gone.begin() + kResume, gone.end(), 0.0f);
        float ratioL = 0.0f, ratioR = 0.0f;
        const bool cleanL = clean(rested.left, never.left, &ratioL), cleanR = clean(rested.right, never.right, &ratioR);
        std::printf("  a quiet layer: idle from host frame %d (never: %d); words apart before %.3g, after %.3g; "
                    "resumed peak against never rested: %.2f, %.2f\n",
                    restsAt, neverAt, before, after, ratioL, ratioR);
        check(restsAt > 0 && neverAt < 0, "a layer with no voice rests, one held never");
        check(before == 0.0f, "until it rests, a quiet layer's words are a running one's");
        check(cleanL && cleanR, "a rested layer resumes cleanly: finite, no stale burst, within 6 dB");
        check(!clean(nan, never.left) && !clean(stale, never.left) && !clean(loud, never.left) && !clean(gone, never.left),
              "calibration: a NaN, a stale -80 dB frame, a 0 dB burst and a layer that stays silent each fail it");

        // PIANO rests by the same rule, and layer 0 carries the GLOBAL bus: a
        // voiceless PIANO, idle by the time a SYNTH layer's burst reaches the
        // bus, lets that burst's GLOBAL REVERB out word for word as a voiced
        // PIANO does.
        constexpr int kLate = 64 * 2200;   // a span start, past the window of PIANO's silence
        const auto late = burst(1, kLate);
        const auto underGlobal = [&](bool pianoVoiced, bool synthPlays, bool& idleAtBurst) {
            idleAtBurst = false;
            return play(
                kLate + 24000,
                [&](fx::Rack& r) {
                    r.set(0, echo);
                    r.setGlobal(kGlobalReverb, hall);
                    r.setLayerVoiced(0, pianoVoiced);
                },
                [&](int k, fx::Rack::Layer out, int first, int count) {
                    if (k == kB && synthPlays) late(out.left, out.right, first, count, 0);
                },
                64,
                [&](fx::Rack& r, int done) {
                    if (done == kLate) idleAtBurst = r.idle(0);
                });
        };
        bool restIdle = false, heldIdle = false, mutedIdle = false;
        const auto pianoRests = underGlobal(false, true, restIdle), pianoHeld = underGlobal(true, true, heldIdle);
        const auto synthMuted = underGlobal(false, false, mutedIdle);
        float busPeak = 0.0f;
        for (std::size_t i = kLate; i < pianoRests.left.size(); ++i) busPeak = std::max(busPeak, std::abs(pianoRests.left[i]));
        const float busApart = apartBy(pianoRests, pianoHeld), mutedApart = apartBy(pianoRests, synthMuted);
        std::printf("  a resting PIANO under GLOBAL: idle at the burst %d (held: %d); bus against a held PIANO's %.3g "
                    "(peak %.3g); against no burst %.3g\n", int(restIdle), int(heldIdle), busApart, busPeak, mutedApart);
        check(restIdle && !heldIdle, "a voiceless PIANO rests, a held one never");
        check(busPeak > 0.01f && busApart == 0.0f, "an idle PIANO lets the GLOBAL bus out word for word");
        check(mutedApart > 0.01f, "calibration: the bus's burst shows");
    }

    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
