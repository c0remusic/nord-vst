// SAMPLES through the shared voice at F (analog-port ticket 11).
//
// - Notes of a sample instrument through AnalogSection in SAMPLES mode are, word
//   for word, nsmp::Playback's reads at F, the filter envelope, the cutoff index
//   (raised kAtFSemitones), the sample at its level through the voice core's input stage, the filter on each pass's coefficients (the right
//   channel on its own state), the amp level, two passes a call, summed and
//   scaled by the gain de-zipper at F, written out here stage by stage. On a
//   built instrument (stereo, a loop, a stroke that ends) for every
//   filter type, and on a Nord Sample Library file when content/samples is
//   there. Calibrated: the index not raised, the envelopes once a call, the
//   filter skipped and the level one pass late each show.
// - UNISON (nsmp/unison.hpp, held to the firmware by sample_unison_test): each note's copies, with
//   their zone, fine tune and gains, by hand word for word on stereo and mono strokes; calibrated
//   without the fine tune and with the gains swapped. Its copies release together, and MONO and
//   LEGATO carry them from key to key. Then a sound with one zone a key, and a zone that does not
//   track the key.
// - The 48-voice pool, the zone by velocity, key-off strokes (at the pedal's
//   lift under the pedal), a stroke's end, a MODE switch.
// - On the library file: a chord sounds, and each control that now acts on
//   SAMPLES moves it; OSC CTRL, an ANALOG control, does not.
// - A sample's level (Instrument::levelOf): the ARM's own words on a sound with a level per key, from
//   the file's fields; on a file the test builds (nsmp_file.h), the level of neighbouring keys across
//   a zone, and fields at 0, which play at unity; a level is the note-on's.
// - The attack a sample gives its soft notes (nsmp::SoftAttack, held to the firmware by synth_stages_test), at
//   the section's key and key byte.
// - Latency: an impulse stroke leaves the section on its own frame (no
//   decimator), against ANALOG's 16.5 F frames.
// - The cost of 8, 16 and 48 SAMPLES voices, against nsmp::Player's.

#include "bench.h"
#include "fx/rack.h"
#include "golden/synth_level_oracle.h"
#include "nsmp_file.h"
#include "synth/analog_section.h"
#include "synth/w2_sample_filter.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <utility>
#include <vector>

namespace {

namespace s = nordvst::synth;
namespace fx = nordvst::fx;
namespace nsmp = nordvst::nsmp;

int failures = 0;

void check(bool ok, const char* what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}

constexpr double kF = s::AnalogSection::kSamplesRate;

// A stroke of `frames` frames at `rate`, its channels from `wave(channel, i)` (int16 units).
template <class Wave>
nsmp::Stroke stroke(int frames, int rate, int channels, Wave wave) {
    nsmp::Stroke s;
    s.channels = channels;
    s.sampleRate = rate;
    s.audio.channels.assign(std::size_t(channels), std::vector<nsmp::Sample>(std::size_t(frames)));
    for (int c = 0; c < channels; ++c)
        for (int i = 0; i < frames; ++i) s.audio.channels[std::size_t(c)][std::size_t(i)] = nsmp::Sample(wave(c, i));
    s.ok = true;
    return s;
}

nsmp::Zone zone(int low, int high, int root, int velocityLow, int velocityHigh, int strokeIndex) {
    nsmp::Zone z;
    z.keyLow = low;
    z.keyHigh = high;
    z.rootKey = root;
    z.velocityLow = velocityLow;
    z.velocityHigh = velocityHigh;
    z.stroke = strokeIndex;
    return z;
}

// A built instrument: below key 60 a looped stroke, soft and loud strokes apart, whose loops run to
// the stroke's end; from 60 a one-shot that ends; a key-off stroke for every key.
nsmp::Instrument built(int channels) {
    nsmp::Instrument inst;
    const auto tone = [](double hz, double rate) {
        return [=](int c, int i) {
            const double t = double(i) / rate;
            return 6000.0 * std::sin(6.2831853 * hz * (c ? 1.01 : 1.0) * t) + 1500.0 * std::sin(6.2831853 * 3.7 * hz * t);
        };
    };
    inst.strokes.push_back(stroke(6000, 32000, channels, tone(220.0, 32000)));   // 0: looped, soft
    inst.strokes[0].loopStart = 2000;
    inst.strokes[0].loopEnd = 6000;
    inst.strokes.push_back(stroke(6000, 35002, channels, tone(330.0, 35002)));   // 1: looped, loud
    inst.strokes[1].loopStart = 1000;
    inst.strokes[1].loopEnd = 6000;
    inst.strokes.push_back(stroke(3000, 34000, channels, tone(500.0, 34000)));   // 2: one-shot
    inst.strokes[2].oneShot = true;
    inst.strokes.push_back(stroke(900, 30000, channels, tone(900.0, 30000)));    // 3: key-off
    inst.strokes[3].oneShot = true;
    inst.map.zones = {zone(0, 59, 48, 0, 63, 0), zone(0, 59, 50, 64, 127, 1), zone(60, 127, 72, 0, 127, 2)};
    inst.releaseZones = {zone(0, 127, 60, 0, 127, 3)};
    // levels: the sound's, and the strokes' at 0.75, 1 and 4, the last over the input stage's clip
    inst.map.level = 0x120000;
    inst.strokes[0].level = 0x0C0000;
    inst.strokes[2].exponent = nsmp::kUnityExponent + 2;
    inst.ok = true;
    return inst;
}

// built() with the map of a sound whose copies play neighbour zones: keys 45, 64 and 72 stand in
// the looped zone and the one-shot's.
nsmp::Instrument builtUnison(int channels) {
    auto inst = built(channels);
    inst.map.notes.resize(nsmp::kNotes);
    for (int k = 0; k < int(nsmp::kNotes); ++k) inst.map.notes[std::size_t(k)].partners = {k < 60 ? 64 : 45, 72, 0, 0};
    inst.map.unison = nsmp::UnisonHeader{.neighbours = true, .topKey = 108,
                                         .settings = {{{0, 0.9f, 0.4f, 0.5f}, {15, 0.9f, 0.4f, 0.5f}, {40, 0.8f, 0.6f, 0.45f}}}};
    return inst;
}

std::vector<std::uint8_t> readFile(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

struct Note {
    int key, velocity;
};

struct Stereo {
    std::vector<float> l, r;
};

// What byHand leaves out or shifts, each a calibration of the comparison.
enum class Fault { none, noOffset, onePass, noFilter, lateLevel, noLevel, noClip, noSampleFilter, midiVelocity, playedKey, stageCurve,
                   noFine, swappedGains, noDrive, raisedGain, noSoftAttack, stageAttack };

// The notes stage by stage, one float voice each, in the section's order: per call of 4 frames
// at F the stroke's reads, then two passes of 2 frames, each the filter envelope's level, the
// cutoff index + 12, the filter (the right channel on its own state when `stereo`), the DRIVE block
// at the amp level (synth_drive_test holds it to the firmware), the ladder's f16 at the index without the 12; the voices summed in the order they started, a voice dropped after the call its
// stroke ended in; the gain de-zipper per frame. With the sample filter on (wave2-port ticket 75),
// w2::Interpolator and w2::SampleFilter take the call's reads first, two passes at 2F of 2 reads
// each, and every second frame is kept (ticket 91), both channels (a mono stroke's left in both),
// from the key word's note and velocity: the key with OCTAVE SHIFT's octaves, the ARM's curve
// of the velocity (ticket 79). OCTAVE SHIFT scales the increment by 2^octave.
Stereo byHand(const s::AnalogSection::Settings& set, const nsmp::Instrument& inst, const std::vector<Note>& notes,
              int frames, bool stereo, Fault fault) {
    struct Voice {
        nsmp::Playback play;
        s::Filter left, right;
        s::AmpAdr amp;
        s::FilterAdr env;
        s::w2::SampleFilter sample;
        s::w2::Interpolator twice;
        float kbd = 0.0f, vel = 1.0f, ampVel = 1.0f, previous = 0.0f;
        float gainL = 1.0f, gainR = 1.0f;   // UNISON's gains
        float stored = 1.0f;                // its sample's level
        bool live = true;
    };
    std::vector<Voice> voices;
    for (const Note& n : notes) {
      const auto copies = nsmp::unisonCopies(inst.map, n.key, set.osc.unison);
      for (int c = 0; c < copies.count; ++c) {
        const nsmp::UnisonCopy& copy = copies.copy[std::size_t(c)];
        const nsmp::Zone* z = inst.zoneFor(copy.key, n.velocity);
        const nsmp::Stroke* st = inst.strokeFor(*z);
        Voice v;
        v.play = nsmp::Playback::of(*st, std::ldexp(nsmp::Playback::incrementFor(n.key, *z, *st, kF), set.octave)
                                             * (fault == Fault::noFine ? 1.0 : copy.ratio()));
        v.stored = fault == Fault::noLevel ? 1.0f : inst.levelOf(copy.key, *st);
        v.gainL = fault == Fault::swappedGains ? copy.right : copy.left;
        v.gainR = fault == Fault::swappedGains ? copy.left : copy.right;
        // the key byte the section feeds the voice: the Wave 2 curve (the user's choice, ticket 79)
        const int key = fault == Fault::stageCurve ? s::keyByteOf(n.velocity) : s::w2::keyWordVelocity(n.velocity);
        // the sample's own attack of soft notes, by the key word's note
        const bool soft = inst.own && fault != Fault::noSoftAttack;
        v.amp.noteOn(set.adr.attack, set.adr.decay, set.adr.release,
                     soft ? inst.own->softAttack.index(fault == Fault::playedKey ? n.key : n.key + 12 * set.octave) : s::kNoSoftAttack,
                     fault == Fault::stageAttack ? s::keyByteOf(n.velocity) : key);
        v.env.noteOn(set.filterAdr.attack, set.filterAdr.decay, set.filterAdr.release);
        v.kbd = s::kbdTrackSemitones(set.kbdTrack, n.key);
        v.vel = set.velocity ? s::velocityFactor(key, true) : 1.0f;
        v.ampVel = s::ampVelocityGain(s::kAmpVelocityDefault, key);
        const auto& sf = set.sampleFilter;
        v.sample.noteOn({.type = s::w2::sampleFilterTypeWord(sf.on, sf.type), .kbd = *s::w2::sampleFilterKbdWord(sf.kbd),
                         .freq = s::w2::sampleFilterFreqWord(sf.freq), .velAmt = s::w2::sampleFilterVelAmtWord(sf.velAmt)},
                        fault == Fault::playedKey ? n.key : n.key + 12 * set.octave,
                        fault == Fault::midiVelocity ? n.velocity : s::w2::keyWordVelocity(n.velocity));
        voices.push_back(std::move(v));
      }
    }
    const float base = s::cutoffIndexForKnob(set.cutoffKnob);
    const auto pos = s::TablePos::fromValue(s::resonancePosition(set.resonance));
    const float offset = fault == Fault::noOffset ? 0.0f : s::AnalogVoices::kAtFSemitones;
    s::GainDezip gain;
    Stereo out;
    while (int(out.l.size()) < frames) {
        float sl[4] = {}, sr[4] = {};
        for (Voice& v : voices) {
            if (!v.live) continue;
            float l[4] = {}, r[4] = {};
            bool ended = false;
            for (int i = 0; i < 4 && !ended; ++i) {
                float a, b;
                v.play.read(a, b);
                l[i] = a * (1.0f / nsmp::kFullScale);
                r[i] = b * (1.0f / nsmp::kFullScale);
                ended = !v.play.advance();
            }
            if (set.sampleFilter.on && fault != Fault::noSampleFilter) {
                for (int i = 0; i < 4; i += 2) {
                    const float* right = stereo ? r : l;
                    const auto& y = v.sample.step(v.twice.step({{{l[i], l[i + 1]}, {right[i], right[i + 1]}}}));
                    l[i] = y[0][1], l[i + 1] = y[0][3];
                    r[i] = y[1][1], r[i + 1] = y[1][3];
                }
            }
            // the voice core's input stage (PNO core 2, 0x124C3A)
            for (float* x : {l, r})
                for (int i = 0; i < 4; ++i) {
                    x[i] = x[i] * v.stored;
                    if (fault != Fault::noClip) x[i] = std::clamp(x[i], -golden::synth_level::kSampleClip, golden::synth_level::kSampleClip);
                    x[i] = x[i] * golden::synth_level::kSampleIn;
                }
            s::FilterCoefs co;
            float level = 0.0f, gainIn = 1.0f;
            for (int h = 0; h < 2; ++h) {
                if (h == 0 || fault != Fault::onePass) {
                    const float e = v.env.pass(true);
                    const float index = base + v.kbd + s::envSemitones(set.envAmount, e * v.vel) + offset;
                    co = s::FilterCoefs::make(set.filterType, s::stageR(set.filterType, index), pos);
                    const float at = fault == Fault::raisedGain ? index : index - offset;
                    gainIn = s::FilterCoefs::make(set.filterType, s::stageR(set.filterType, at), pos).gainIn();
                }
                if (fault != Fault::noFilter && set.filterOn) {
                    v.left.process<2>(l + 2 * h, co);
                    if (stereo) v.right.process<2>(r + 2 * h, co);
                }
                if (h == 0 || fault != Fault::onePass) level = v.amp.pass(true);
                const float applied = fault == Fault::lateLevel ? v.previous : level;
                v.previous = level;
                const float g = applied * v.ampVel;
                for (int i = 2 * h; i < 2 * h + 2; ++i)
                    for (float* x : {l, r})
                        x[i] = fault == Fault::noDrive
                                   ? x[i] * g
                                   : s::driveSample(x[i], set.filterOn ? gainIn : 1.0f, g, s::kDriveA,
                                                    s::driveRecord(set.filterType, set.filterDrive, set.filterOn),
                                                    set.filterOn ? co.gainOut : 1.0f,
                                                    s::driveCurve(set.filterType, set.filterDrive, set.filterOn));
            }
            for (int i = 0; i < 4; ++i) {
                sl[i] += l[i] * v.gainL;
                sr[i] += (stereo ? r[i] : l[i]) * v.gainR;
            }
            if (ended) v.live = false;
        }
        for (int i = 0; i < 4 && int(out.l.size()) < frames; ++i) {
            const float g = gain.process(set.level);
            out.l.push_back(0.0f + sl[i] * g);
            out.r.push_back(0.0f + sr[i] * g);
        }
    }
    return out;
}

// The section in SAMPLES mode playing `notes` from the start, rendered in uneven slices.
Stereo section(const s::AnalogSection::Settings& set, const nsmp::Instrument& inst, const std::vector<Note>& notes,
               int frames, int workers = 2, bool firstInPoly = false) {
    s::AnalogSection sec;
    sec.setWorkers(workers);
    sec.prepare();
    sec.setSamples(true);
    sec.setInstrument(&inst);
    auto first = set;
    if (firstInPoly) first.voiceMode = s::AnalogSection::kPoly;
    sec.set(first);
    for (const Note& n : notes) sec.noteOn(n.key, n.velocity), sec.set(set);
    Stereo out{std::vector<float>(std::size_t(frames), 0.0f), std::vector<float>(std::size_t(frames), 0.0f)};
    for (int done = 0, step = 1; done < frames; done += step, step = step % 29 + 3)
        sec.render(out.l.data() + done, out.r.data() + done, std::min(step, frames - done));
    return out;
}

int wordsOff(const Stereo& got, const Stereo& want) {
    int off = 0;
    for (std::size_t i = 0; i < got.l.size(); ++i)
        off += std::bit_cast<std::uint32_t>(got.l[i]) != std::bit_cast<std::uint32_t>(want.l[i])
               || std::bit_cast<std::uint32_t>(got.r[i]) != std::bit_cast<std::uint32_t>(want.r[i]);
    return off;
}

double rms(const std::vector<float>& v) {
    double e = 0.0;
    for (float x : v) e += double(x) * x;
    return std::sqrt(e / double(std::max<std::size_t>(v.size(), 1)));
}

// rms of a - b over both channels, relative to a's
double moved(const Stereo& a, const Stereo& b) {
    double d = 0.0, e = 0.0;
    for (std::size_t i = 0; i < a.l.size(); ++i) {
        d += double(a.l[i] - b.l[i]) * (a.l[i] - b.l[i]) + double(a.r[i] - b.r[i]) * (a.r[i] - b.r[i]);
        e += double(a.l[i]) * a.l[i] + double(a.r[i]) * a.r[i];
    }
    return e > 0.0 ? std::sqrt(d / e) : 0.0;
}

constexpr s::FilterType kTypes[] = {s::FilterType::Lp12, s::FilterType::Lp24, s::FilterType::Ladder,
                                    s::FilterType::LpHp, s::FilterType::Bp,   s::FilterType::Hp};
constexpr const char* kTypeNames[] = {"LP12", "LP24", "LP M", "LP+HP", "BP", "HP"};

// Settings that move every stage: an envelope on the cutoff, KBD TRK, VEL, an amp attack.
s::AnalogSection::Settings moving() {
    s::AnalogSection::Settings set;
    set.adr = {.attack = 20, .decay = 70, .release = 30};
    set.filterAdr = {.attack = 25, .decay = 55, .release = 25};
    set.cutoffKnob = 72;
    set.resonance = 0.35f;
    set.envAmount = 45;
    set.kbdTrack = 2;
    set.velocity = true;
    return set;
}

// The words of `inst` against byHand for `notes`, every filter type; returns the worst.
int worstOff(const nsmp::Instrument& inst, bool stereo, const std::vector<Note>& notes, int frames) {
    auto set = moving();
    int worst = 0;
    for (int t = 0; t < 6; ++t) {
        set.filterType = kTypes[t];
        const auto got = section(set, inst, notes, frames);
        const int off = wordsOff(got, byHand(set, inst, notes, frames, stereo, Fault::none));
        std::printf("    %-5s %d of %d frames off, rms %.4f / %.4f\n", kTypeNames[t], off, frames, rms(got.l), rms(got.r));
        worst = std::max(worst, off + (rms(got.l) > 0.0 ? 0 : frames));
    }
    return worst;
}

// The frame of the peak of LP24's response to an impulse, its cutoff at FREQ's top at F.
int filterPeak() {
    s::Filter f;
    const float index = s::cutoffIndexForKnob(127) + s::AnalogVoices::kAtFSemitones;
    const auto co = s::FilterCoefs::make(s::FilterType::Lp24, s::stageR(s::FilterType::Lp24, index),
                                         s::TablePos::fromValue(s::resonancePosition(0.0f)));
    int peak = 0;
    float best = 0.0f;
    for (int i = 0; i < 64; i += 2) {
        float x[2] = {i == 0 ? 1.0f : 0.0f, 0.0f};
        f.process<2>(x, co);
        for (int j = 0; j < 2; ++j)
            if (std::fabs(x[j]) > best) best = std::fabs(x[j]), peak = i + j;
    }
    return peak;
}

// Frames from the note-on to the peak of an impulse stroke, less the impulse's own place (stroke
// frame 40, played at its root at F: increment 1), filter open, the note-on after `before`
// frames; `latency` receives the section's latencyF.
// The impulse instrument (one stroke at F, its impulse at frame 40, one-shot, every key rooted
// at 60) and a SAMPLES section on it, filter open, attack at its fastest, DECAY held.
struct ImpulseSection {
    nsmp::Instrument inst;
    s::AnalogSection sec;

    ImpulseSection() {
        inst.strokes.push_back(stroke(400, int(kF), 1, [](int, int i) { return i == 40 ? 8000 : 0; }));
        inst.strokes[0].oneShot = true;
        inst.map.zones = {zone(0, 127, 60, 0, 127, 0)};
        inst.ok = true;
        s::AnalogSection::Settings set;
        set.adr = {.attack = 0, .decay = 127, .release = 64};
        set.filterType = s::FilterType::Lp24;
        set.cutoffKnob = 127;
        sec.prepare();
        sec.setSamples(true);
        sec.setInstrument(&inst);
        sec.set(set);
    }
};

int impulseFrames(int before, double& latency) {
    ImpulseSection imp;
    auto& sec = imp.sec;
    latency = sec.latencyF();
    constexpr int n = 400;
    std::vector<float> l(n, 0.0f), r(n, 0.0f);
    sec.render(l.data(), r.data(), before);
    sec.noteOn(60, 127);
    sec.render(l.data() + before, r.data() + before, n - before);
    int peak = 0;
    for (int i = 0; i < n; ++i)
        if (std::fabs(l[std::size_t(i)]) > std::fabs(l[std::size_t(peak)])) peak = i;
    return peak - before - 40;
}

// Through the rack at 48 kHz, as the processor feeds it: the SYNTH layer from the section in
// SAMPLES at F (feedAtF with `declaredF`, the section's latencyF in the processor), an impulse
// stroke played at frame 300; then PIANO alone, an impulse on the host frame of the SYNTH
// impulse's F frame. Returns the two output peaks' host frames, PIANO's and SYNTH's.
std::pair<int, int> rackPeaks(double declaredF) {
    ImpulseSection imp;
    auto& sec = imp.sec;
    constexpr int n = 1200;
    const auto peakOf = [](const std::vector<float>& v) {
        return int(std::max_element(v.begin(), v.end(), [](float a, float b) { return std::fabs(a) < std::fabs(b); })
                   - v.begin());
    };
    // one host frame a process, as the rack's own live-source test: stream holds the section's F
    // frames, takenAt the host frame each was taken on
    std::vector<float> synthOut(n, 0.0f), dummy(n, 0.0f), stream;
    std::vector<int> takenAt;
    {
        const auto rackHeap = std::make_unique<fx::Rack>();   // too big for the stack
        fx::Rack& rack = *rackHeap;
        rack.prepare(48000.0, 64);
        rack.feedAtF(fx::Rack::kSynth, true, declaredF);
        for (int i = 0; i < n; ++i) {
            if (i == 300) sec.noteOn(60, 127);
            rack.process(synthOut.data() + i, dummy.data() + i, 1, [&](int k, fx::Rack::Layer l, int count) {
                if (k != fx::Rack::kSynth) return;
                sec.render(l.left, l.right, count);
                stream.insert(stream.end(), l.left, l.left + count);
                takenAt.insert(takenAt.end(), std::size_t(count), i);
            });
        }
    }
    // PIANO's impulse on the host frame the SYNTH impulse's F frame was taken on
    const int host = takenAt[std::size_t(peakOf(stream))];
    std::vector<float> pianoOut(n, 0.0f);
    {
        const auto rackHeap = std::make_unique<fx::Rack>();   // too big for the stack
        fx::Rack& rack = *rackHeap;
        rack.prepare(48000.0, 64);
        rack.feedAtF(fx::Rack::kSynth, true, declaredF);
        for (int i = 0; i < n; ++i)
            rack.process(pianoOut.data() + i, dummy.data() + i, 1, [&](int k, fx::Rack::Layer l, int) {
                if (k == 0 && i == host) l.left[0] = 1.0f;
            });
    }
    return {peakOf(pianoOut), peakOf(synthOut)};
}

// Seconds of rendering `voices` held notes for one second of audio: the section at F, or
// nsmp::Player at 48 kHz; one run (bench.h rounds them).
double benchSection(const nsmp::Instrument& inst, int voices, int workers, bool sampleFilter = false) {
    auto set = moving();
    set.sampleFilter = {.on = sampleFilter, .type = 1, .freq = 90};
    set.filterType = s::FilterType::Lp24;
    set.filterAdr = {.attack = 90, .decay = 90, .release = 64};   // still moving
    s::AnalogSection sec;
    sec.setWorkers(workers);
    sec.prepare();
    sec.setSamples(true);
    sec.setInstrument(&inst);
    sec.set(set);
    for (int v = 0; v < voices; ++v) sec.noteOn(36 + v, 100);
    std::vector<float> bl(512, 0.0f), br(512, 0.0f);
    const auto t0 = std::chrono::steady_clock::now();
    for (int done = 0; done < int(kF); done += 452) sec.render(bl.data(), br.data(), 452);
    const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    if (sec.activeVoices() != voices) std::printf("    (only %d voices held)\n", sec.activeVoices());
    return t;
}

double benchPlayer(const nsmp::Instrument& inst, int voices) {
    nsmp::Player p;
    p.prepare(48000.0, 512);
    p.setInstrument(&inst);
    for (int v = 0; v < voices; ++v) p.noteOn(36 + v, 100);
    std::vector<float> bl(512, 0.0f), br(512, 0.0f);
    const auto t0 = std::chrono::steady_clock::now();
    for (int done = 0; done < 48000; done += 512) p.render(bl.data(), br.data(), 512);
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

// Fretless Bass MM_ST 4.1's fields for three keys, against the words the ARM gives their voices:
// 64 x the level (tools/ndm1_sample_unison_oracle.py).
void storedLevels() {
    const struct { int key; std::uint32_t row, gain; int exponent; std::uint32_t bits; } keys[] = {
        {36, 0x21D0D9, 0x0B642F, 11, 0x42FAE500u}, {60, 0x195BB8, 0x0C7F9F, 11, 0x42CE6E40u}, {84, 0x0E428F, 0x0CEB36, 10, 0x41EFF980u}};
    bool exact = true, alone = false;
    for (const auto& k : keys) {
        nsmp::Instrument inst;
        inst.map.level = 0x14D7A4;
        inst.map.notes.resize(nsmp::kNotes);
        inst.map.notes[std::size_t(k.key)].level = k.row;
        nsmp::Stroke s;
        s.level = k.gain;
        s.exponent = k.exponent;
        const float word = std::bit_cast<float>(k.bits);
        std::printf("  key %d: level %.6f x 64 = %.6f, the ARM's %.6f\n", k.key, double(inst.levelOf(k.key, s)),
                    64.0 * double(inst.levelOf(k.key, s)), double(word));
        exact = exact && 64.0f * inst.levelOf(k.key, s) == word;
        alone = alone || 64.0f * inst.levelOf(k.key + 1, s) == word;
    }
    check(exact, "a key's level is the ARM's word, bit for bit");
    check(!alone, "calibration: without its row it is not");

    // the ARM's clamp, and which fields at 0 it takes as they are
    nsmp::Instrument inst;
    inst.map.notes.resize(nsmp::kNotes);
    nsmp::Stroke s;
    check(inst.levelOf(60, s) == 1.0f, "unity is 1");
    s.exponent = 0;
    check(inst.levelOf(60, s) == 1.0f / 2048.0f, "an exponent of 0 is 66 dB down");
    s.level = 0;
    check(inst.levelOf(60, s) == 1.0f, "a stroke's level at 0 is unity, its exponent too");
    s.level = 0xFFFFFF, s.exponent = nsmp::kUnityExponent;
    inst.map.level = inst.map.notes[60].level = 0xFFFFFF;
    check(inst.levelOf(60, s) == float(0x7FFFFF) / 262144.0f, "the product is clamped at 32 times unity");
}

// Two zones that meet between keys 59 and 60, a looped sine in each, under levels that differ.
void levelsAcrossAZone() {
    nsmp_file::Zone low{.root = 48, .low = 0, .high = 59, .level = 0x0C0000, .exponent = 12};
    nsmp_file::Zone high{.root = 72, .low = 60, .high = 127, .level = 0x180000, .exponent = 10};
    low.samples.resize(9600);
    for (std::size_t i = 0; i < low.samples.size(); ++i)
        low.samples[i] = std::int16_t(std::lround(4000.0 * std::sin(6.283185307179586 * double(i % 64) / 64.0)));
    low.loopStart = low.fastAttack = 4800;
    high.samples = low.samples;
    high.loopStart = high.fastAttack = 4800;
    std::vector<std::uint32_t> rows(128, 0x100000);
    rows[58] = 0x0D0000, rows[59] = 0x130000, rows[60] = 0x0B0000, rows[61] = 0x140000;

    s::AnalogSection::Settings set;
    set.filterOn = false;
    set.adr.attack = 0;
    const auto level = [&](const nsmp::Instrument& inst, int key) {
        auto out = section(set, inst, {{key, 100}}, int(kF) / 2);
        out.l.erase(out.l.begin(), out.l.begin() + std::ptrdiff_t(kF) / 10);
        return rms(out.l);
    };
    const auto stored = nsmp::loadInstrument(nsmp_file::file({low, high}, 0x140000, rows));
    const auto plain = nsmp::loadInstrument(nsmp_file::file({{.root = 48, .high = 59, .samples = low.samples, .fastAttack = 4800, .loopStart = 4800},
                                                             {.root = 72, .low = 60, .samples = low.samples, .fastAttack = 4800, .loopStart = 4800}}));
    check(stored.ok && plain.ok, "the two files read");
    double worst = 0.0, spread = 0.0;
    for (const int key : {58, 59, 60, 61}) {
        const double want = 1.25 * double(rows[std::size_t(key)]) / 0x100000 * (key < 60 ? 1.5 : 0.75);
        const double got = level(stored, key) / level(plain, key);
        std::printf("    key %d: %.4f of the sample as it is, the file's fields give %.4f\n", key, got, want);
        worst = std::max(worst, std::abs(20.0 * std::log10(got / want)));
        spread = std::max(spread, std::abs(20.0 * std::log10(want)));
    }
    check(worst < 0.01, "neighbouring keys across a zone play at their stored levels");
    check(spread > 3.0, "calibration: the sample as it is misses them");

    // fields at 0: a file that never had them
    nsmp_file::Zone lowZero = low, highZero = high;
    lowZero.level = highZero.level = 0;
    lowZero.exponent = highZero.exponent = 0;
    const auto zeros = nsmp::loadInstrument(nsmp_file::file({lowZero, highZero}, 0, std::vector<std::uint32_t>(128, 0)));
    const std::vector<Note> two = {{59, 100}, {60, 100}};
    const auto want = section(set, plain, two, 4000);
    check(rms(want.l) > 0.0 && wordsOff(section(set, zeros, two, 4000), want) == 0, "fields at 0 play the samples as they are, not silence");
    auto old = stored;
    old.container.legacy = true;
    check(wordsOff(section(set, old, two, 4000), want) == 0, "so does a file of version 1 or 2, whatever its bytes");
    check(wordsOff(section(set, stored, two, 4000), want) > 0, "calibration: stored levels show there");

    // the level is the note-on's: the file's moving under a held note leaves it, and the next note takes it
    auto moving = stored;
    const auto held = [&](bool move, bool again) {
        moving.map.level = stored.map.level;
        s::AnalogSection sec;
        sec.prepare();
        sec.setSamples(true);
        sec.setInstrument(&moving);
        sec.set(set);
        sec.noteOn(59, 100);
        Stereo out{std::vector<float>(8000), std::vector<float>(8000)};
        sec.render(out.l.data(), out.r.data(), 4000);
        if (move) moving.map.level = 0x080000;
        if (again) sec.noteOn(60, 100);
        sec.render(out.l.data() + 4000, out.r.data() + 4000, 4000);
        return out;
    };
    const auto still = held(false, false), next = held(false, true);
    check(wordsOff(held(true, false), still) == 0, "a held note keeps the level of its note-on");
    check(wordsOff(held(true, true), next) > 0, "calibration: the next note takes the new one");
}

}  // namespace

int main(int argc, char** argv) {
    std::printf("SAMPLES through the shared voice at F\n");
    storedLevels();
    levelsAcrossAZone();
    const auto stereoInst = built(2);
    const auto monoInst = built(1);
    // ten notes: two groups; soft and loud zones below 60, a one-shot above that ends
    const std::vector<Note> notes = {{40, 30}, {45, 90}, {52, 50}, {57, 120}, {64, 100},
                                     {71, 70}, {48, 64}, {55, 63}, {79, 127}, {36, 1}};
    constexpr int frames = 6000;

    std::printf("  built instrument, stereo\n");
    check(worstOff(stereoInst, true, notes, frames) == 0, "ten SAMPLES voices are the stages by hand, both channels, word for word");
    std::printf("  built instrument, mono\n");
    check(worstOff(monoInst, false, notes, frames) == 0, "and on a mono instrument, its right channel its left");
    {
        auto set = moving();
        set.filterType = s::FilterType::Lp24;
        const auto got = section(set, stereoInst, notes, frames);
        const auto threads = section(set, stereoInst, notes, frames, 0);
        check(wordsOff(got, threads) == 0, "the same words with no workers");
        const int noOffset = wordsOff(got, byHand(set, stereoInst, notes, frames, true, Fault::noOffset));
        const int onePass = wordsOff(got, byHand(set, stereoInst, notes, frames, true, Fault::onePass));
        const int noFilter = wordsOff(got, byHand(set, stereoInst, notes, frames, true, Fault::noFilter));
        const int late = wordsOff(got, byHand(set, stereoInst, notes, frames, true, Fault::lateLevel));
        const int stage = wordsOff(got, byHand(set, stereoInst, notes, frames, true, Fault::stageCurve));
        const int noLevel = wordsOff(got, byHand(set, stereoInst, notes, frames, true, Fault::noLevel));
        const int noClip = wordsOff(got, byHand(set, stereoInst, notes, frames, true, Fault::noClip));
        std::printf("    without the sample's level %d, without the input stage's clip %d\n", noLevel, noClip);
        check(noLevel > 0 && noClip > 0, "calibrated: a sample at its stored level, or past the clip, shows");
        std::printf("  calibration, frames off: index not raised %d, envelopes once a call %d, filter skipped %d, "
                    "level a pass late %d, the Stage 4 key byte %d\n", noOffset, onePass, noFilter, late, stage);
        check(noOffset > 0 && onePass > 0 && noFilter > 0 && late > 0 && stage > 0,
              "calibration: each fault of the reference shows");
    }
    {
        // DRIVE on every filter type, and FILTER ON off, which takes DRIVE 0's record at any DRIVE
        int worst = 0, without = frames, lower = frames;
        auto set = moving();
        for (int t = 0; t < 6; ++t)
            for (int drive = 1; drive <= 3; ++drive) {
                set.filterType = kTypes[t];
                set.filterDrive = drive;
                const auto got = section(set, stereoInst, notes, frames);
                worst = std::max(worst, wordsOff(got, byHand(set, stereoInst, notes, frames, true, Fault::none)));
                worst = std::max(worst, wordsOff(section(set, monoInst, notes, frames),
                                                 byHand(set, monoInst, notes, frames, false, Fault::none)));
                without = std::min(without, wordsOff(got, byHand(set, stereoInst, notes, frames, true, Fault::noDrive)));
                set.filterDrive = drive - 1;
                lower = std::min(lower, wordsOff(got, byHand(set, stereoInst, notes, frames, true, Fault::none)));
            }
        std::printf("  DRIVE 1..3, every type: worst %d frames off; with no block at least %d, one DRIVE lower %d\n", worst,
                    without, lower);
        check(worst == 0, "DRIVE's block runs on a SAMPLES voice, stereo and mono, word for word");
        check(without > 0 && lower > 0, "calibration: no block, or one DRIVE lower, shows");
        // the ladder's f16 where its row falls: FREQ high, RES up
        set.filterType = s::FilterType::Ladder;
        set.cutoffKnob = 100;
        set.resonance = 0.9f;
        const auto open = section(set, stereoInst, notes, frames);
        const int raised = wordsOff(open, byHand(set, stereoInst, notes, frames, true, Fault::raisedGain));
        std::printf("  the ladder at FREQ 100, RES 0.9: with its f16 an octave up %d frames off\n", raised);
        check(wordsOff(open, byHand(set, stereoInst, notes, frames, true, Fault::none)) == 0 && raised > 0,
              "the ladder's f16 is the 2F index's");
        set.filterOn = false;
        const auto off = [&](int drive) {
            set.filterDrive = drive;
            return section(set, stereoInst, notes, frames);
        };
        const auto bypassed = off(3);
        check(rms(bypassed.l) > 0.0 && wordsOff(bypassed, off(0)) == 0
                  && wordsOff(bypassed, byHand(set, stereoInst, notes, frames, true, Fault::none)) == 0,
              "FILTER ON off: DRIVE does nothing");
    }
    {
        // DRIVE 0 to 3 under a held note: the gains move at once (3.0 x 0.4), the curve at the next note-on.
        // ATTACK keeps the note under 1 / 3, where the line itself clips.
        const auto moved = [&](bool move, bool again) {
            auto set = moving();
            set.adr.attack = 60;
            set.filterType = s::FilterType::Lp24;
            s::AnalogSection sec;
            sec.prepare();
            sec.setSamples(true);
            sec.setInstrument(&stereoInst);
            sec.set(set);
            sec.noteOn(52, 20);
            Stereo out{std::vector<float>(4000, 0.0f), std::vector<float>(4000, 0.0f)};
            sec.render(out.l.data(), out.r.data(), 2000);
            if (move) set.filterDrive = 3;
            sec.set(set);
            if (again) sec.noteOff(52), sec.noteOn(52, 20);
            sec.render(out.l.data() + 2000, out.r.data() + 2000, 2000);
            out.l.erase(out.l.begin(), out.l.begin() + 2000);
            return out.l;
        };
        double loudest = 0.0;
        const auto offLine = [&](bool again) {
            const auto was = moved(false, again), now = moved(true, again);
            double most = 0.0, top = 0.0;
            for (std::size_t i = 0; i < was.size(); ++i) {
                most = std::max(most, std::fabs(double(now[i]) - 1.2 * double(was[i])));
                top = std::max(top, std::fabs(double(was[i])));
            }
            loudest = std::max(loudest, top);
            return most / top;
        };
        const double held = offLine(false), next = offLine(true);
        std::printf("  DRIVE 0 to 3 under a held note: %.2g of its peak off the line x 1.2, the next note %.2g; it peaks at %.3f\n", held, next,
                    loudest);
        check(held < 1e-5 && next > 1e-2, "a held SAMPLES note keeps its curve, the next takes DRIVE's");
    }
    {
        // a sample that slows the attack of its soft notes (nsmp::SoftAttack): its own, at OCTAVE SHIFT's key
        auto inst = built(2);
        inst.own = nsmp::OwnSettings{.softAttack = {54, 42, 24}};
        auto set = moving();
        set.filterType = s::FilterType::Lp24;
        set.adr.attack = 5;
        set.octave = 1;
        const auto got = section(set, inst, notes, frames);
        const auto off = [&](Fault f) { return wordsOff(got, byHand(set, inst, notes, frames, true, f)); };
        const int none = off(Fault::none), without = off(Fault::noSoftAttack), played = off(Fault::playedKey), stage = off(Fault::stageAttack);
        std::printf("  a sample's soft attack: %d frames off; in the reference without it %d, at the played key %d, "
                    "on the Stage 4 key byte %d\n", none, without, played, stage);
        check(none == 0, "a sample's attack of soft notes is its own, at the key with OCTAVE SHIFT");
        check(without > 0 && played > 0 && stage > 0, "calibrated: without it, or at another key or key byte, it differs");
    }
    {
        // the sample filter (wave2-port ticket 75): both its types, key tracking and velocity amount
        auto set = moving();
        set.filterType = s::FilterType::Lp24;
        // with OCTAVE SHIFT at 0 and +1 (ticket 79: the key word's note carries it)
        int worst = 0, calibration = frames, midiVel = frames, played = frames;
        for (int type : {0, 1}) {
            set.sampleFilter = {.on = true, .type = type, .freq = 40, .kbd = 2, .velAmt = 64};
            for (const int octave : {0, 1}) {
                set.octave = octave;
                for (const bool st : {true, false}) {
                    const auto& inst = st ? stereoInst : monoInst;
                    const auto got = section(set, inst, notes, frames);
                    worst = std::max(worst, wordsOff(got, byHand(set, inst, notes, frames, st, Fault::none)));
                    calibration = std::min(calibration,
                                           wordsOff(got, byHand(set, inst, notes, frames, st, Fault::noSampleFilter)));
                    midiVel = std::min(midiVel, wordsOff(got, byHand(set, inst, notes, frames, st, Fault::midiVelocity)));
                    if (octave != 0)
                        played = std::min(played, wordsOff(got, byHand(set, inst, notes, frames, st, Fault::playedKey)));
                }
            }
        }
        std::printf("  sample filter: worst %d frames off; in the reference without it, at least %d; with the MIDI "
                    "velocity %d; with the played key at OCTAVE +1 %d\n", worst, calibration, midiVel, played);
        check(worst == 0, "the sample filter's types are w2::SampleFilter on the reads, both channels, word for word");
        check(calibration > 0, "calibration: the reference without the sample filter differs");
        check(midiVel > 0 && played > 0,
              "calibration: the MIDI velocity, or the key without OCTAVE SHIFT, in the reference differs (ticket 79)");

        // and on UNISON's copies, at every setting (ticket 91)
        set.octave = 0;
        const auto copies = builtUnison(2);
        int off = 0, without = frames;
        for (int u = 1; u <= 3; ++u) {
            set.osc.unison = u;
            const auto got = section(set, copies, notes, frames);
            off += wordsOff(got, byHand(set, copies, notes, frames, true, Fault::none));
            without = std::min(without, wordsOff(got, byHand(set, copies, notes, frames, true, Fault::noSampleFilter)));
        }
        std::printf("  sample filter under UNISON 1..3: %d frames off; without it at least %d\n", off, without);
        check(off == 0 && without > 0, "UNISON's copies each run their sample filter, word for word");
        set.osc.unison = 0;

        // ENABLE, TYPE and FREQ switched under held notes: they act on the next note, so the held ones
        // go on word for word, with no step (ticket 91)
        const auto switched = [&](bool from, bool to, bool another) {
            s::AnalogSection sec;
            sec.setWorkers(0);
            sec.prepare();
            sec.setSamples(true);
            sec.setInstrument(&stereoInst);
            set.sampleFilter = {.on = from, .type = 1, .freq = 60};
            sec.set(set);
            sec.noteOn(40, 100);
            sec.noteOn(52, 100);
            Stereo out{std::vector<float>(4000, 0.0f), std::vector<float>(4000, 0.0f)};
            sec.render(out.l.data(), out.r.data(), 1801);
            set.sampleFilter.on = to;
            sec.set(set);
            if (another) sec.noteOn(45, 100);
            sec.render(out.l.data() + 1801, out.r.data() + 1801, 2199);
            return out;
        };
        for (const bool from : {false, true}) {
            const auto held = switched(from, from, false);
            check(wordsOff(switched(from, !from, false), held) == 0 && rms(held.l) > 0.0,
                  from ? "ENABLE off under held notes: not a word moves" : "ENABLE on under held notes: not a word moves");
            check(wordsOff(switched(from, !from, true), switched(from, from, true)) > 0,
                  "calibration: the next note takes the switch");
        }
    }

    // UNISON: each note's copies by hand, then their life in the pool
    for (const int channels : {2, 1}) {
        const auto inst = builtUnison(channels);
        auto set = moving();
        set.filterType = s::FilterType::Lp24;
        const std::vector<Note> three = {{40, 100}, {52, 30}, {71, 90}};
        for (int u = 0; u < nsmp::kUnisonSettings; ++u) {
            set.osc.unison = u;
            const auto got = section(set, inst, three, frames);
            const int off = wordsOff(got, byHand(set, inst, three, frames, channels == 2, Fault::none));
            const int fine = wordsOff(got, byHand(set, inst, three, frames, channels == 2, Fault::noFine));
            const int swapped = wordsOff(got, byHand(set, inst, three, frames, channels == 2, Fault::swappedGains));
            std::printf("  UNISON %d, %d channel(s): %d frames off; without the fine tune %d, gains swapped %d\n", u,
                        channels, off, fine, swapped);
            check(off == 0, "UNISON's copies by hand, word for word");
            check((fine > 0) == (u >= 2) && (swapped > 0) == (u >= 1), "calibration: the fine tune and the gains show");
        }
        for (const int mode : {s::AnalogSection::kPoly, s::AnalogSection::kMono, s::AnalogSection::kLegato}) {
            auto unison = inst;
            unison.releaseZones.clear();
            set.osc.unison = 3;
            set.voiceMode = mode;
            s::AnalogSection sec;
            sec.prepare();
            sec.setSamples(true);
            sec.setInstrument(&unison);
            sec.set(set);
            std::vector<float> l(512, 0.0f), r(512, 0.0f);
            sec.noteOn(40, 100);
            sec.render(l.data(), r.data(), 64);
            const int first = sec.activeVoices();
            sec.noteOn(42, 100);
            sec.render(l.data(), r.data(), 64);
            const int second = sec.activeVoices();
            sec.noteOff(42);
            sec.noteOff(40);
            const bool released = !sec.sounding(40) && !sec.sounding(42);
            for (int i = 0; i < 200; ++i) sec.render(l.data(), r.data(), 512);
            std::printf("  UNISON 3, voice mode %d: %d voices on a key, %d on two, %d once released\n", mode, first, second,
                        sec.activeVoices());
            check(first == 3 && second == (mode == s::AnalogSection::kPoly ? 6 : 3), "a key has three voices, MONO and LEGATO carry them");
            check(released && sec.activeVoices() == 0, "the copies release with their key");
            if (mode == s::AnalogSection::kPoly) continue;
            if (mode == s::AnalogSection::kLegato) {
                // 42's own partners are others, not heard: 40's strokes play on at 42's pitch, at once
                // since 40 was struck in poly (LEGATO glides at GLIDE 0 too, for 0.7 ms an octave)
                auto moved = unison;
                moved.map.notes[42].partners = {45, 72, 0, 0};
                auto flat = set;
                flat.kbdTrack = 0;
                const auto got = section(flat, moved, {{40, 100}, {42, 100}}, frames, 2, true);
                const int kept = wordsOff(got, byHand(flat, unison, {{42, 100}}, frames, channels == 2, Fault::none));
                const int own = wordsOff(got, byHand(flat, moved, {{42, 100}}, frames, channels == 2, Fault::none));
                std::printf("    LEGATO 40 to 42: %d frames off 40's strokes, %d off 42's own\n", kept, own);
                check(kept == 0 && own > 0, "LEGATO keeps each copy's zone, fine tune and gains at the new pitch");
                continue;
            }
            // a key above the top one has one voice: the two copies it has no place for release
            unison.map.unison->topKey = 41;
            sec.noteOn(40, 100);
            sec.render(l.data(), r.data(), 64);
            const int before = sec.activeVoices();
            sec.noteOn(42, 100);
            for (int i = 0; i < 200; ++i) sec.render(l.data(), r.data(), 512);
            std::printf("    from a key of %d voices to one above the top key: %d\n", before, sec.activeVoices());
            check(before == 3 && sec.activeVoices() == 1 && sec.sounding(42), "MONO to a key of fewer copies releases the others");
            sec.noteOff(42);
            sec.noteOff(40);
            for (int i = 0; i < 200; ++i) sec.render(l.data(), r.data(), 512);
            unison.map.unison->topKey = 108;
            // the note's own stroke ends (the one-shot) before its copies' (looped)
            sec.noteOn(40, 100);
            sec.noteOn(71, 100);
            for (int i = 0; i < 20; ++i) sec.render(l.data(), r.data(), 512);
            const int left = sec.activeVoices();
            sec.noteOff(71);
            std::printf("    the one-shot over, %d voices left; its key up, the held key sounds: %d\n", left, sec.sounding(40));
            check(left > 0 && left < 3 && sec.sounding(40) && !sec.sounding(71),
                  "MONO falls back to a held key when only a note's copies still sound");
        }
    }

    // a sound with one zone a key (mode 0), and a zone that does not track the key
    {
        auto inst = builtUnison(2);
        inst.map.unison->neighbours = false;
        auto set = moving();
        const std::vector<Note> three = {{40, 100}, {52, 30}, {71, 90}};
        for (int u = 0; u < nsmp::kUnisonSettings; ++u) {
            set.osc.unison = u;
            const auto got = section(set, inst, three, frames);
            const int off = wordsOff(got, byHand(set, inst, three, frames, true, Fault::none));
            const int fine = wordsOff(got, byHand(set, inst, three, frames, true, Fault::noFine));
            std::printf("  UNISON %d, one zone a key: %d frames off; without the fine tune %d\n", u, off, fine);
            check(off == 0 && (fine > 0) == (u >= 1), "UNISON of a sound with one zone a key, by hand");
        }
        set.osc.unison = 0;
        set.kbdTrack = 0;
        auto up = set;
        up.octave = 1;
        const int tracked = wordsOff(section(up, inst, {{42, 100}}, frames), section(set, inst, {{40, 100}}, frames));
        for (auto& z : inst.map.zones) z.tracksKey = false;
        const int fixed = wordsOff(section(up, inst, {{42, 100}}, frames), section(set, inst, {{40, 100}}, frames));
        std::printf("  key 42 an octave up against key 40: %d frames off, %d in a zone that does not track\n", tracked, fixed);
        check(tracked > 0 && fixed == 0, "a zone that does not track the key plays one pitch");
    }

    // the pool, zones, key-off strokes, a stroke's end, MODE
    {
        s::AnalogSection sec;
        sec.prepare();
        sec.setSamples(true);
        sec.setInstrument(&stereoInst);
        sec.set(moving());
        std::vector<float> l(256, 0.0f), r(256, 0.0f);
        for (int n = 0; n < 49; ++n) sec.noteOn(10 + n, 100);
        sec.render(l.data(), r.data(), 256);
        check(sec.activeVoices() == s::AnalogSection::kVoices, "49 held SAMPLES notes keep 48 voices");
        sec.allNotesOff();
        for (int i = 0; i < 400; ++i) sec.render(l.data(), r.data(), 256);
        check(sec.activeVoices() == 0, "released, they fall idle");

        sec.noteOn(40, 100);
        sec.render(l.data(), r.data(), 64);
        sec.noteOff(40);
        const int afterRelease = sec.activeVoices();
        sec.setSustain(true);
        sec.noteOn(41, 100);
        sec.render(l.data(), r.data(), 64);
        sec.noteOff(41);
        const int underPedal = sec.activeVoices();
        sec.setSustain(false);
        const int lifted = sec.activeVoices();
        std::printf("  key-off: %d voices after a release, %d under the pedal, %d once lifted\n", afterRelease,
                    underPedal, lifted);
        check(afterRelease == 2 && underPedal == 3 && lifted == 4,
              "a released key plays its key-off stroke, under the pedal at the lift");
        for (int i = 0; i < 400; ++i) sec.render(l.data(), r.data(), 256);
        check(sec.activeVoices() == 0, "key-off strokes play to their end");

        // MONO and LEGATO: one voice of a key, the key-off stroke a voice of its own. LEGATO
        // keeps the stroke and its zone and moves its pitch: the next key's sound is the held
        // stroke one tone up, not the next key's own stroke started again
        for (const int mode : {s::AnalogSection::kPoly, s::AnalogSection::kMono, s::AnalogSection::kLegato}) {
            auto set = moving();
            set.voiceMode = mode;
            set.adr.attack = 60;   // slow enough that a new start shows
            const auto overlap = [&](bool second) {
                s::AnalogSection m;
                m.prepare();
                m.setSamples(true);
                m.setInstrument(&stereoInst);
                m.set(set);
                Stereo out{std::vector<float>(4096, 0.0f), std::vector<float>(4096, 0.0f)};
                m.noteOn(40, 100);
                m.render(out.l.data(), out.r.data(), 2048);
                if (second) m.noteOn(42, 100);
                m.render(out.l.data() + 2048, out.r.data() + 2048, 2048);
                return std::make_pair(m.activeVoices(), out);
            };
            const auto [voices, both] = overlap(true);
            const auto [one, held] = overlap(false);
            // frames [from, to) of both channels
            const auto slice = [](const Stereo& s, int from, int to) {
                return Stereo{std::vector<float>(s.l.begin() + from, s.l.begin() + to),
                              std::vector<float>(s.r.begin() + from, s.r.begin() + to)};
            };
            const double head = moved(slice(both, 0, 2048), slice(held, 0, 2048));
            std::printf("  SAMPLES voice mode %d: %d voice(s) over two keys, the first key's frames moved %.3f\n",
                        mode, voices, head);
            if (mode == s::AnalogSection::kPoly) {
                check(voices == 2, "calibration: poly plays both keys");
                continue;
            }
            check(voices == 1 && one == 1 && head == 0.0, "SAMPLES MONO / LEGATO: one voice over two keys");
            // the key to go back to is out of the sample's zones: the one let go ends all the same
            auto low = built(2);
            low.map.zones.pop_back();   // none from 60 up
            s::AnalogSection edge;
            edge.prepare();
            edge.setSamples(true);
            edge.setInstrument(&low);
            edge.set(set);
            edge.noteOn(72, 100), edge.noteOn(40, 100);
            const bool played = edge.sounding(40);
            edge.noteOff(40);
            check(played && !edge.sounding(40), "a key let go over one out of the sample's zones ends");
            // the 256 frames after the second key against the first key held on alone
            const auto tail = [&](const Stereo& s) { return slice(s, 2048, 2304); };
            const double level = rms(tail(both).l) / rms(tail(held).l), pitch = moved(tail(held), tail(both));
            std::printf("    after the second key: level %.3f of the held key's, moved %.3f\n", level, pitch);
            if (mode == s::AnalogSection::kLegato)
                check(level > 0.7 && level < 1.4 && pitch > 0.05, "LEGATO: the stroke goes on, at another pitch");
            else {
                // MONO starts the next key's stroke again, its amp attack from the voice's level
                // (the user's decision, 2026-12-02): no drop, and not LEGATO's held stroke moved
                const auto saved = set.voiceMode;
                set.voiceMode = s::AnalogSection::kLegato;
                const auto legato = overlap(true).second;
                set.voiceMode = saved;
                const double apart = moved(tail(legato), tail(both));
                std::printf("    MONO against LEGATO after the second key: moved %.3f\n", apart);
                check(level > 0.7 && apart > 0.05, "MONO: the next key starts again, from the voice's level");
            }
        }

        // GLIDE and VIBRATO on a SAMPLES lane: two passes of the slew a call, the stroke at 2^(g + v)
        {
            const float rate = s::AnalogSection::glideRate(20);   // over within the calls
            s::AnalogVoices group;
            const auto& z = *stereoInst.zoneFor(40, 100);
            group.startSample(2, 40, 100, {}, nsmp::Playback::of(*stereoInst.strokeFor(z), 0.5), 1.0f);
            group.glideFrom(2, 1.0f);
            const float perPass = rate * group.glideSpan[2];
            bool live[s::AnalogVoices::kLanes] = {};
            live[2] = true;
            float g = 1.0f;
            int off = 0;
            for (int call = 0; call < 400; ++call) {
                s::FV fl[4], fr[4];
                float level[s::AnalogVoices::kLanes];
                const double at = group.play[2].position;
                const float vib = 0.02f * std::sin(0.1f * float(call));
                group.processSamples(fl, fr, live, live, s::AnalogSection::filterFor(moving()), true, level, s::CallMods{.glideRate = rate}.with(vib, 0.0f));
                for (int p = 0; p < 2; ++p) g = g > perPass ? g - perPass : 0.0f;
                const float o = g + vib;
                const double ratio = o == 0.0f ? 1.0 : std::exp2(double(o));
                double want = at;
                for (int i = 0; i < 4; ++i) want += 0.5 * ratio;   // no loop end within 400 calls
                off += group.play[2].position != want;
            }
            std::printf("  GLIDE and VIBRATO on a SAMPLES lane: %d of 400 calls off by hand\n", off);
            check(off == 0, "GLIDE and VIBRATO move a SAMPLES stroke at 2^(g + v), two passes a call");
            // the glide over, a call with vibrato then one without: the second is at the stroke's
            // own pitch, not the call before's
            s::FV fl[4], fr[4];
            float level[s::AnalogVoices::kLanes];
            group.processSamples(fl, fr, live, live, s::AnalogSection::filterFor(moving()), true, level, s::CallMods{}.with(0.02f, 0.0f));
            const double before = group.play[2].position;
            group.processSamples(fl, fr, live, live, s::AnalogSection::filterFor(moving()), true, level, {});
            const double moved = group.play[2].position - before;
            std::printf("  a SAMPLES lane after its vibrato stops moves %.6f frames a call (2 at its own pitch)\n", moved);
            check(moved == 2.0, "a SAMPLES lane goes back to its own pitch when every offset is 0");
        }

        // OCTAVE SHIFT on SAMPLES: the stroke's increment times 2^octave, the zone the played key's.
        // The one-shot above 60, held: frames to its end at -1, 0, +1
        {
            int ends[3] = {};
            for (int o = -1; o <= 1; ++o) {
                auto set = moving();
                set.octave = o;
                s::AnalogSection m;
                m.prepare();
                m.setSamples(true);
                m.setInstrument(&stereoInst);
                m.set(set);
                m.noteOn(72, 100);   // the one-shot's root: 3000 frames at 34 kHz
                std::vector<float> fl(4, 0.0f), fr(4, 0.0f);
                int made = 0;
                while (m.activeVoices() > 0 && made < 100000) m.render(fl.data(), fr.data(), 4), made += 4;
                ends[o + 1] = made;
            }
            std::printf("  OCTAVE on SAMPLES: a one-shot ends after %d / %d / %d frames at -1 / 0 / +1\n", ends[0],
                        ends[1], ends[2]);
            check(std::abs(ends[0] - 2 * ends[1]) <= 8 && std::abs(2 * ends[2] - ends[1]) <= 8,
                  "OCTAVE SHIFT plays a SAMPLES stroke an octave down and up");
        }

        sec.noteOn(80, 100);   // the one-shot, held
        for (int i = 0; i < 40; ++i) sec.render(l.data(), r.data(), 256);
        check(sec.activeVoices() == 0, "a held one-shot stops at its stroke's end");

        sec.noteOn(40, 100);
        sec.setSamples(false);
        check(sec.activeVoices() == 0 && sec.latencyF() > 16.0, "MODE to ANALOG stops the voices and brings the decimator back");
        sec.setSamples(true);
        check(sec.latencyF() == 0.0, "SAMPLES skips the decimator");
        const auto soft = section(moving(), stereoInst, {{40, 30}}, 800);
        const auto loud = section(moving(), stereoInst, {{40, 100}}, 800);
        check(moved(soft, loud) > 0.1, "the zone follows the velocity");
    }

    // latency, by impulse
    {
        double latency = -1.0;
        const int own = filterPeak();
        const int onCall = impulseFrames(100, latency), offCall = impulseFrames(101, latency);
        std::printf("  impulse stroke: peak %d frame(s) after its own frame on a call's start, %d one frame into a "
                    "call; LP24's own peak %d; latencyF %.1f (ANALOG 16.5)\n", onCall, offCall, own, latency);
        check(latency == 0.0 && onCall == own, "SAMPLES adds no latency but its filter's: no decimator");
        check(offCall == own + 3, "a note-on inside a call waits for the next one (the section's calls are 4 frames)");
        const auto [piano, synth] = rackPeaks(0.0);
        const auto [pianoA, synthA] = rackPeaks(16.5);   // ANALOG's declared latency, kept by mistake
        std::printf("  through the rack at 48 kHz: PIANO peak at host frame %d, SAMPLES at %d (latencyFrames %d); "
                    "declared as ANALOG's 16.5 F frames: %d against %d\n", piano, synth, fx::Rack::latencyFrames(48000.0),
                    synthA, pianoA);
        check(std::abs(synth - piano) <= 1, "SAMPLES leaves the rack with PIANO, within a frame");
        check(std::abs(synthA - pianoA) > 1, "calibration: ANALOG's latency declared for SAMPLES shows");    }

    // the library
    const std::filesystem::path file = argc > 1 ? argv[1] : "";
    const auto bytes = file.empty() ? std::vector<std::uint8_t>{} : readFile(file);
    nsmp::Instrument lib;
    if (!bytes.empty()) lib = nsmp::loadInstrument(bytes);
    if (!lib.ok) {
        std::printf("  library SKIPPED: %s not found (content/samples)\n", file.string().c_str());
    } else {
        const bool stereo = lib.stereo();
        std::printf("  %s (%s, %zu zones)\n", file.filename().string().c_str(), stereo ? "stereo" : "mono",
                    lib.map.zones.size());
        const std::vector<Note> chord = {{48, 100}, {55, 80}, {60, 110}, {64, 60}, {67, 127}, {72, 90}};
        check(worstOff(lib, stereo, chord, 20000) == 0, "a Nord Sample Library file through the shared filter and envelopes, word for word");

        const int n = 20000;
        const auto base = moving();
        const auto ref = section(base, lib, chord, n);
        std::printf("  chord rms %.4f / %.4f\n", rms(ref.l), rms(ref.r));
        check(rms(ref.l) > 0.01, "the chord sounds");
        struct Move {
            const char* what;
            void (*edit)(s::AnalogSection::Settings&);
        };
        const Move moves[] = {
            {"FREQ", [](s::AnalogSection::Settings& t) { t.cutoffKnob = 40; }},
            {"RES", [](s::AnalogSection::Settings& t) { t.resonance = 0.9f; }},
            {"FILTER type", [](s::AnalogSection::Settings& t) { t.filterType = s::FilterType::Hp; }},
            {"ENV AMT", [](s::AnalogSection::Settings& t) { t.envAmount = 0; }},
            {"KBD TRK", [](s::AnalogSection::Settings& t) { t.kbdTrack = 0; }},
            {"VEL", [](s::AnalogSection::Settings& t) { t.velocity = false; }},
            {"filter ATTACK", [](s::AnalogSection::Settings& t) { t.filterAdr.attack = 90; }},
            {"filter DECAY", [](s::AnalogSection::Settings& t) { t.filterAdr.decay = 20; }},
            {"amp ATTACK", [](s::AnalogSection::Settings& t) { t.adr.attack = 90; }},
            {"amp DECAY", [](s::AnalogSection::Settings& t) { t.adr.decay = 20; }},
        };
        double least = 1e9;
        for (const Move& m : moves) {
            auto set = base;
            m.edit(set);
            const double d = moved(ref, section(set, lib, chord, n));
            std::printf("    %-13s moves the chord by %.3f\n", m.what, d);
            least = std::min(least, d);
        }
        check(least > 0.02, "each filter and envelope control moves the SAMPLES sound");
        auto ctrl = base;
        ctrl.osc.shape = 0.9f;
        check(moved(ref, section(ctrl, lib, chord, n)) == 0.0, "calibration: OSC CTRL, an ANALOG control, leaves it");
        // the release on the amp envelope: a released chord falls away under a short RELEASE
        {
            auto set = base;
            set.adr.release = 20;
            s::AnalogSection sec;
            sec.prepare();
            sec.setSamples(true);
            sec.setInstrument(&lib);
            sec.set(set);
            for (const Note& c : chord) sec.noteOn(c.key, c.velocity);
            std::vector<float> l(4096, 0.0f), r(4096, 0.0f);
            sec.render(l.data(), r.data(), 4096);
            for (const Note& c : chord) sec.noteOff(c.key);
            for (int i = 0; i < 30; ++i) sec.render(l.data(), r.data(), 4096);
            check(sec.activeVoices() == 0, "RELEASE takes the released chord away");
        }

        // this thread pinned (the workers are not), a warm-up round, then seven rounds over the
        // cases: each one's median, min .. max (bench.h)
        constexpr int kRuns = 7;
        std::printf("  cost, one second of audio held, LP24 with its envelope moving (median of %d, min .. max):\n",
                    kRuns);
        static constexpr int kVoiceCounts[3] = {8, 16, s::AnalogSection::kVoices};
        bench::Pinned pinned;
        const auto t = bench::rounds(12, kRuns, [&](int i) {
            if (i >= 9) return 100.0 * benchSection(lib, kVoiceCounts[i - 9], 0, true);
            const int voices = kVoiceCounts[i / 3];
            return 100.0 * (i % 3 == 0 ? benchSection(lib, voices, 2)
                            : i % 3 == 1 ? benchSection(lib, voices, 0)
                                         : benchPlayer(lib, voices));
        });
        for (int k = 0; k < 3; ++k) {
            const bench::Spread &sec2 = t[std::size_t(3 * k)], &sec0 = t[std::size_t(3 * k + 1)],
                                &player = t[std::size_t(3 * k + 2)];
            std::printf("    %2d voices: section at F %.2f %% (no workers %.2f %%, %.2f .. %.2f), nsmp::Player at "
                        "48 kHz %.2f %% (%.2f .. %.2f)\n",
                        kVoiceCounts[k], sec2.median, sec0.median, sec0.lo, sec0.hi, player.median, player.lo,
                        player.hi);
            const bench::Spread& filtered = t[std::size_t(9 + k)];
            std::printf("              with the sample filter, no workers: %.2f %% (%.2f .. %.2f)\n", filtered.median,
                        filtered.lo, filtered.hi);
        }
    }

    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
