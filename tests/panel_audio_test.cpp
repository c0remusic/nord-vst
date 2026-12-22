// A control on the panel changes what comes out of the plugin.
//
// The seam is the host's: set a parameter, send MIDI, render, measure the
// buffer. Nothing here reaches inside the processor — which is the point, and
// the reason this survives the engine being rewritten under it.
//
// One case per family of control, not one per control. The families are level,
// toggle and choice, and what a family needs proving is that the tree reaches
// the audio at all; `tests/panel_bridge_test.cpp` is where each control's own
// meaning is argued, without rendering anything.
//
// **This test needs `content/samples`**, like `nsmp_golden` does. The library
// is gitignored and fetched separately, so a machine without it cannot run
// this — it says so and fails rather than passing on an empty buffer, because
// silence is exactly what one of these cases asserts.

#include "golden/synth_level_oracle.h"
#include "panel_defaults.h"
#include "../source/plugin/PanelGesture.h"
#include "../source/plugin/PluginProcessor.h"
#include "../source/plugin/RackGesture.h"
#include "../source/plugin/StageImport.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <initializer_list>
#include <utility>
#include <vector>

namespace {

int failures = 0;

// The lock a load takes when no audio runs, to hold it here: an explicit instantiation may name a private
// member.
template <class Tag, typename Tag::Type M>
struct Expose {
    friend typename Tag::Type member(Tag) { return M; }
};
struct Swap {
    using Type = std::mutex NordVstProcessor::*;
    friend Type member(Swap);
};
template struct Expose<Swap, &NordVstProcessor::swap_>;

// The sample every render plays: a fresh instance loads the library's first, which moves as the
// library grows (2026-12-09, 101 Bass 1 before it: the ticket 21 hash and the KBD bound broke).
// The hashes and bounds here were taken on this one.
constexpr const char* kSample = "12-Violin Legato_SO 3.1";

// A processor on the panel's defaults, with kSample where its constructor loads the first (the focused layer, A).
std::unique_ptr<NordVstProcessor> makeProcessor() {
    auto p = std::make_unique<NordVstProcessor>();
    panelDefaults(*p);
    for (const auto& f : NordVstProcessor::availableSamples())
        if (f.getFileNameWithoutExtension() == kSample) {
            p->loadSample(f);
            return p;
        }
    std::cerr << "  " << kSample << " is not in content/samples: the hashes and bounds here need it\n";
    std::exit(2);
}

// A SYNTH part's parameter on layer A, which a fresh instance plays and SYNTH FOCUS edits (ticket
// 19: `synth.filter.freq` is `synth.a.filter.freq`); any other id as it is.
juce::String layerA(const juce::String& id) {
    return juce::String(nordvst::panel::focusedId(id.toStdString(), {"synth", "a"}));
}

void check(bool ok, const std::string& what) {
    if (ok) return;
    std::cerr << "  FAIL  " << what << '\n';
    ++failures;
}

// The RMS of `a` over `b`'s from frame `at` to the end: no number where both are silent, which
// passes no check.
float levelRatio(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, int at = 0) {
    return a.getRMSLevel(0, at, a.getNumSamples() - at) / b.getRMSLevel(0, at, b.getNumSamples() - at);
}

// The most a sample of `a` is away from `b`'s.
float diff(const std::vector<float>& a, const std::vector<float>& b) {
    float d = 0.0f;
    for (std::size_t i = 0; i < a.size(); ++i) d = std::max(d, std::fabs(a[i] - b[i]));
    return d;
}

/** Peak over `blocks` blocks with one note held, under a named zone. */
float peakOfNote(NordVstProcessor& processor, int note, bool split,
                 int zoneIndex, int blocks = 30) {
    constexpr int kFrames = 512;
    if (auto* param = processor.state().getParameter("master.level"))
        param->setValueNotifyingHost(1.0f);
    if (auto* param = processor.state().getParameter("split.on"))
        param->setValueNotifyingHost(split ? 1.0f : 0.0f);
    if (auto* param = processor.state().getParameter(layerA("synth.zone")))
        param->setValueNotifyingHost(param->convertTo0to1(float(zoneIndex)));
    // the filter open and the attack short: SAMPLES goes through the section's filter and amp
    // envelope since ticket 11, and at their defaults a high note is all but filtered away and
    // a note is still rising after these blocks; these cases are about the zone
    if (auto* param = processor.state().getParameter(layerA("synth.filter.freq")))
        param->setValueNotifyingHost(1.0f);
    if (auto* param = processor.state().getParameter(layerA("synth.attack")))
        param->setValueNotifyingHost(0.0f);

    processor.prepareToPlay(48000.0, kFrames);
    juce::AudioBuffer<float> buffer(2, kFrames);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, note, 1.0f), 0);

    float peak = 0.0f;
    for (int block = 0; block < blocks; ++block) {
        buffer.clear();
        processor.processBlock(buffer, midi);
        midi.clear();
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            peak = std::max(peak, buffer.getMagnitude(ch, 0, kFrames));
    }
    return peak;
}

/** Peak absolute sample over `blocks` blocks, with a chord held down. */
float peakOf(NordVstProcessor& processor, float master, bool bypass = false,
             int blocks = 40) {
    constexpr int kFrames = 512;

    if (auto* param = processor.state().getParameter("master.level"))
        param->setValueNotifyingHost(master);
    if (auto* param = processor.state().getParameter("plugin.bypass"))
        param->setValueNotifyingHost(bypass ? 1.0f : 0.0f);

    processor.prepareToPlay(48000.0, kFrames);

    juce::AudioBuffer<float> buffer(2, kFrames);
    juce::MidiBuffer midi;
    // Seven voices.
    for (int i = 0; i < 7; ++i)
        midi.addEvent(juce::MidiMessage::noteOn(1, 48 + i * 4, 1.0f), 0);

    float peak = 0.0f;
    for (int block = 0; block < blocks; ++block) {
        buffer.clear();
        processor.processBlock(buffer, midi);
        midi.clear();
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            peak = std::max(peak, buffer.getMagnitude(ch, 0, kFrames));
    }
    return peak;
}

}  // namespace

// Every processor here lives on the heap. One is ~210 KB, and MSVC may give each scoped local
// of main its own frame slot rather than sharing them: on the ticket 15 merge, main asked for
// 3 MB of a 1 MB stack and overflowed in its prologue, before printing anything.
int main() {
    juce::ScopedJuceInitialiser_GUI juce;   // a message thread, as in a host: GROUP and GLOBAL share from it
    if (NordVstProcessor::availableSamples().isEmpty()) {
        std::cerr << "  content/samples is empty — this test renders audio and"
                     " cannot run without the library\n";
        return 2;
    }

    // --- the editor's reads never drop a block ----------------------------
    // A paint reads the loaded names and zone count; with them under the swap lock, a read that
    // overlaps processBlock's try_lock made the block play silent. Another thread reads them
    // without pause while this one renders: no block may drop.
    {
        const auto owner = makeProcessor();
        NordVstProcessor& p = *owner;
        constexpr int kFrames = 64;
        p.prepareToPlay(48000.0, kFrames);
        juce::AudioBuffer<float> buffer(2, kFrames);
        juce::MidiBuffer midi;
        std::atomic<bool> stop{false};
        std::atomic<long> reads{0};
        std::thread reader([&] {
            int sink = 0;
            while (!stop.load()) {
                sink += p.loadedName().length() + p.pianoName().length();
                reads.fetch_add(1, std::memory_order_relaxed);
            }
            (void)sink;
        });
        while (reads.load() == 0) std::this_thread::yield();   // the reader runs before the blocks
        const auto before = p.blocksDropped();
        for (int block = 0; block < 20000; ++block) {
            buffer.clear();
            p.processBlock(buffer, midi);
        }
        stop = true;
        reader.join();
        const auto dropped = p.blocksDropped() - before;
        std::cout << "  blocks dropped while another thread reads the loaded names: " << dropped << " of 20000 ("
                  << reads.load() << " reads)\n";
        // a reader that hardly ran would pass a getter back under the swap lock
        check(reads.load() >= 20000, "the reader read at least once a block");
        check(dropped == 0, "the editor's reads of the loaded names and zones never make processBlock drop a block");
    }

    // --- a dropped block's MIDI is played, not lost -----------------------
    // Keys go down and up, each key-up in a block that finds the swap lock held by another thread.
    // Known-bad, a dropped block skips its MIDI and the key sounds for ever. Once the releases
    // have run, nothing may still sound.
    {
        const auto owner = makeProcessor();
        NordVstProcessor& p = *owner;
        if (auto* param = p.state().getParameter("master.level")) param->setValueNotifyingHost(1.0f);
        if (auto* param = p.state().getParameter(layerA("synth.release"))) param->setValueNotifyingHost(0.0f);
        constexpr int kFrames = 64;
        p.prepareToPlay(48000.0, kFrames);
        juce::AudioBuffer<float> buffer(2, kFrames);
        juce::MidiBuffer midi;
        constexpr int kKeys = 8;
        const auto before = p.blocksDropped();
        for (int note = 60; note < 60 + kKeys; ++note)   // in the violin's range
            for (int block = 0; block < 4; ++block) {
                midi.clear();
                if (block == 0) midi.addEvent(juce::MidiMessage::noteOn(1, note, 1.0f), 0);
                if (block < 3) {
                    p.processBlock(buffer, midi);
                    continue;
                }
                midi.addEvent(juce::MidiMessage::noteOff(1, note), kFrames / 2);
                std::atomic<bool> held{false}, played{false};
                std::thread holder([&] {
                    std::lock_guard<std::mutex> lock(p.*member(Swap{}));
                    held = true;
                    while (!played) std::this_thread::yield();
                });
                while (!held) std::this_thread::yield();
                p.processBlock(buffer, midi);
                played = true;
                holder.join();
            }
        const int stranded = int(p.blocksDropped() - before);
        midi.clear();
        float tail = 0.0f;
        for (int block = 0; block < 3000; ++block) {   // four seconds at 48 kHz
            buffer.clear();
            p.processBlock(buffer, midi);
            tail = std::max(buffer.getMagnitude(0, 0, kFrames), buffer.getMagnitude(1, 0, kFrames));
        }
        std::cout << "  keys played whose key-up fell in a dropped block: " << stranded
                  << " of " << kKeys << "; peak four seconds after: " << tail << '\n';
        check(stranded == kKeys, "calibration: every key-up fell in a dropped block");
        check(tail < 1.0e-4f, "a key-up in a dropped block still releases its key");
    }

    // --- a load costs no block ---------------------------------------------
    // Blocks one straight after the other, as a host makes up for lateness, while this thread loads sounds on
    // the B layers, as fast as it can. Known-bad, a load that waits for the swap lock gets it as a block ends,
    // and the next one finds it held and plays silent.
    {
        const auto pianos = NordVstProcessor::availablePianos();
        const auto samples = NordVstProcessor::availableSamples();
        juce::File clavinet, harpsichord;
        for (const auto& f : pianos) {
            if (f.getFileNameWithoutExtension() == "Clavinet D6  6.1") clavinet = f;
            if (f.getFileNameWithoutExtension() == "Ital Harpsich 1D Lute  6.1") harpsichord = f;
        }
        check(clavinet.existsAsFile() && harpsichord.existsAsFile(), "calibration: the two pianos are there");
        constexpr int kFrames = 64, kBlocks = 3000;   // 4 s
        struct Played {
            std::vector<float> sound;
            unsigned dropped = 0;
            int loads = 0;
        };
        // A chord held on PIANO A and SYNTH A, `load(i)` again and again meanwhile.
        const auto play = [&](const std::function<void(NordVstProcessor&, int)>& load) {
            const auto owner = makeProcessor();
            NordVstProcessor& p = *owner;
            p.loadPiano(clavinet, 0);
            p.setNonRealtime(true);   // a bounce: the streamed piano waits for the disk
            // half a second a block announced, for swapSound to give the blocks a second before it takes the
            // audio for stopped: on a busy machine this thread may wait long between two
            p.prepareToPlay(48000.0, 24000);
            Played out;
            std::atomic<bool> playing{true};
            std::thread audio([&] {
                juce::AudioBuffer<float> buffer(2, kFrames);
                for (int block = 0; block < kBlocks; ++block) {
                    juce::MidiBuffer midi;
                    if (block == 0)
                        for (int note : {60, 64, 67}) midi.addEvent(juce::MidiMessage::noteOn(1, note, 0.8f), 0);
                    p.processBlock(buffer, midi);
                    for (int ch = 0; ch < 2; ++ch) out.sound.insert(out.sound.end(), buffer.getReadPointer(ch), buffer.getReadPointer(ch) + kFrames);
                }
                playing = false;
            });
            while (p.blocksRendered() < 10) std::this_thread::yield();
            for (; playing && load; ++out.loads) load(p, out.loads);
            audio.join();
            out.dropped = p.blocksDropped();
            return out;
        };
        const auto alone = play(nullptr);
        const std::pair<const char*, std::function<void(NordVstProcessor&, int)>> kinds[] = {
            {"a piano", [&](NordVstProcessor& p, int i) { p.loadPiano(i % 2 ? harpsichord : clavinet, 1); }},
            {"no piano", [](NordVstProcessor& p, int) { p.clearPiano(1); }},
            {"a sample", [&](NordVstProcessor& p, int i) { p.loadSample(samples[i % 3], 1); }},
        };
        for (const auto& [what, load] : kinds) {
            const auto with = play(load);
            std::cout << "  " << with.loads << " loads of " << what << " on layer B: " << with.dropped << " blocks of " << kBlocks << " dropped\n";
            check(with.loads >= 2, std::string("calibration: ") + what + " loads again and again");
            check(with.dropped == 0, std::string("loading ") + what + " drops no block");
            check(with.sound == alone.sound, std::string("the A layers play on through a load of ") + what + ", word for word");
        }
    }

    // --- level: MASTER LEVEL --------------------------------------------
    // The same chord at velocity 127, where amp_gain adds +6 dB (ticket 11), in each mode, at the
    // panel's defaults and with the filter open, the attack short and (ANALOG) SUPER 0, the
    // loudest wave of the level table (1)
    {
        const auto chord = [](float mode, bool open) {
            const auto processorOwner = makeProcessor();
            NordVstProcessor& processor = *processorOwner;
            const auto set = [&](const char* id, float v) {
                if (auto* p = processor.state().getParameter(layerA(id))) p->setValueNotifyingHost(v);
            };
            set("synth.mode", mode);
            if (open) {
                set("synth.filter.freq", 1.0f);
                set("synth.attack", 0.0f);
                const auto& cats = nordvst::synth::kWaveCategories;
                for (std::size_t i = 0; i < std::size(cats); ++i)
                    if (std::string_view(cats[i].name) == "SUPER")
                        set("synth.osc.cat", float(i) / float(nordvst::synth::kCatPositions - 1));
            }
            return peakOf(processor, 1.0f);
        };
        const float samples = chord(0.0f, false), samplesOpen = chord(0.0f, true);
        const float analog = chord(1.0f, false), analogOpen = chord(1.0f, true);
        std::cout << "  seven-voice chord peak at velocity 127, full master: SAMPLES " << samples << " (open "
                  << samplesOpen << "), ANALOG " << analog << " (open, SUPER 0 " << analogOpen << ")\n";
        check(samples <= 1.0f && samplesOpen <= 1.0f && analog <= 1.0f && analogOpen <= 1.0f,
              "seven voices at velocity 127 and full master stay under full scale, both modes");
    }
    {
        const auto processorOwner = makeProcessor();
        NordVstProcessor& processor = *processorOwner;
        const float loud = peakOf(processor, 1.0f);
        std::cout << "  seven-voice chord peak at full master " << loud << '\n';
        check(loud > 0.05f, "a chord at full master makes sound");
        check(loud <= 1.0f, "seven voices at full master stay under full "
                            "scale");
    }
    // what MASTER does between its ends: tests/master_level_test.cpp

    // --- toggle: BYPASS --------------------------------------------------
    {
        const auto processorOwner = makeProcessor();
        NordVstProcessor& processor = *processorOwner;
        const float silent = peakOf(processor, 1.0f, true);
        check(silent < 1.0e-4f, "bypass at full master is silence");
    }

    // --- choice: KB ZONE, and the split that gates it ---------------------
    // The engine under this processor is the SYNTH section, so SYNTH's zone is
    // the one that gates it. The firmware's default split is Mid alone, at C4
    // (60): code 0 is the keys under it, code 6 the keys from it (ZoneTable.h),
    // so C3 (48) is in 0 and out of 6.
    {
        const auto aOwner = makeProcessor();
        const auto bOwner = makeProcessor();
        const auto cOwner = makeProcessor();
        NordVstProcessor &a = *aOwner, &b = *bOwner, &c = *cOwner;
        const float unsplit = peakOfNote(a, 48, false, 6);   // upper, split off
        const float inside = peakOfNote(b, 48, true, 0);     // lower, split on
        const float outside = peakOfNote(c, 48, true, 6);    // upper, split on

        std::cout << "  zone peaks: unsplit " << unsplit << ", inside " << inside << ", outside " << outside << '\n';
        // 0.02: since ticket 15 a fresh panel's amp envelope VELOCITY is 0, gain 1 at velocity 127 (it was
        // setting 3's 2.0); the note peaks about 0.027
        check(unsplit > 0.02f, "with SPLIT off the zone does not gate");
        check(inside > 0.02f, "a note inside its zone sounds");
        check(outside < 1.0e-4f, "and a note outside it does not");
    }
    {
        // Code 5 is the whole keyboard, the firmware's default and where the
        // parameter starts.
        const auto processorOwner = makeProcessor();
        NordVstProcessor& processor = *processorOwner;
        check(processor.state().getParameter(layerA("synth.zone"))->convertFrom0to1(
                  processor.state().getParameter(layerA("synth.zone"))->getValue()) == 5.0f,
              "KB ZONE starts on code 5");
        const float any = peakOfNote(processor, 100, true, 5);
        check(any > 0.01f, "code 5 is the whole keyboard, split or not");
        // The keybed's edges, bounds of every code in the firmware, are open to MIDI
        // (zones::openEdges): a key under 21 still plays. Known-bad, the firmware's range
        // itself refuses it, or the check is not looking at the edges.
        const auto edgeOwner = makeProcessor();
        check(peakOfNote(*edgeOwner, 20, false, 5) > 1.0e-3f, "a key under the keybed plays from MIDI");
        check(nordvst::zones::range(5, nordvst::zones::Split{}, false).gain(20) == 0.0f,
              "known-bad: the firmware's own range refuses key 20");
        // The split points travel with the saved state.
        {
            nordvst::zones::Split kept;
            kept.point = {true, true, false};
            kept.position = {2, 6, 7};
            kept.width = {1, 0, 2};
            const auto from = makeProcessor();
            from->setSplit(kept);
            juce::MemoryBlock saved;
            from->getStateInformation(saved);
            const auto to = makeProcessor();
            to->setStateInformation(saved.getData(), int(saved.getSize()));
            const auto back = to->split();
            check(back.point == kept.point && back.position == kept.position && back.width == kept.width,
                  "the split points survive a saved state");
        }
    }

    // --- the envelope: DECAY holds at its top and falls to silence below it ---
    // The firmware's amp ADR (adr.h): at the top (Inf) the held note keeps its
    // level, anywhere below it falls at the knob's rate, to silence. Nothing is
    // released here — the key stays down throughout — so RELEASE cannot
    // account for either reading; both renders are the same sample under the
    // same filter, so their ratio is the amp level's.
    {
        auto heldPeakAfter = [](float decayPosition) {
            constexpr int kFrames = 512;
            const auto processorOwner = makeProcessor();
            NordVstProcessor& processor = *processorOwner;
            auto set = [&](const char* id, float v) {
                if (auto* p = processor.state().getParameter(layerA(id)))
                    p->setValueNotifyingHost(v);
            };
            set("master.level", 1.0f);
            set("synth.attack", 0.0f);
            set("synth.decay", decayPosition);
            processor.prepareToPlay(48000.0, kFrames);

            juce::AudioBuffer<float> buffer(2, kFrames);
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
            // About two seconds of held note at 48 kHz.
            for (int block = 0; block < 190; ++block) {
                buffer.clear();
                processor.processBlock(buffer, midi);
                midi.clear();
            }
            return std::max(buffer.getMagnitude(0, 0, kFrames),
                            buffer.getMagnitude(1, 0, kFrames));
        };

        const float held = heldPeakAfter(1.0f);
        const float decayed = heldPeakAfter(0.25f), nearly = heldPeakAfter(126.0f / 127.0f);
        check(held > 0.02f, "DECAY at the top holds the note — got "
                                + std::to_string(held));
        check(decayed < 1.0e-4f * held, "a short DECAY falls to silence under the key — got "
                                             + std::to_string(decayed) + " against " + std::to_string(held));
        // One step below the top the level falls to c^N after N passes of F / 2, over 2 s: against the
        // top (the same sample, filter and gain) that ratio says the top lost nothing; it would be 1 if
        // the top fell too.
        const double passes = (189.5 * 512.0 / 48000.0) * nordvst::fx::sharc::kFirmwareRateHz / 2.0;
        const double want = std::pow(double(nordvst::synth::decayCoeff(62)), passes);
        const double ratio = held > 0.0f ? double(nearly) / double(held) : 0.0;
        std::cout << "  DECAY 126 against 127: " << ratio << ", the law " << want << '\n';
        check(std::fabs(ratio - want) < 0.01, "at the top the level stays, where a step below it falls");
    }

    // --- morph: a wheel reaches a control that is not the wheel's ---------
    // Ticket 13. The depth is program state, so the test sets it through the
    // processor rather than through a parameter — which is the point: a host
    // never sees it, exactly as a Nord's own depth is set by holding MORPH
    // ASSIGN rather than by automating a second knob.
    {
        auto peakWithWheel = [](float depth, int wheel) {
            constexpr int kFrames = 512;
            const auto processorOwner = makeProcessor();
            NordVstProcessor& processor = *processorOwner;
            if (auto* p = processor.state().getParameter("master.level"))
                p->setValueNotifyingHost(0.4f);
            processor.setMorphDepth(nordvst::panel::MorphSource::wheel,
                                    "master.level", depth);
            processor.prepareToPlay(48000.0, kFrames);

            juce::AudioBuffer<float> buffer(2, kFrames);
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, wheel), 0);
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 1);
            float peak = 0.0f;
            // 1 s: the sample still swells at 0.3 s, where its peak moves with the pitch it is read at
            for (int block = 0; block < 94; ++block) {
                buffer.clear();
                processor.processBlock(buffer, midi);
                midi.clear();
                peak = std::max(peak, buffer.getMagnitude(0, 0, kFrames));
            }
            return peak;
        };

        const float flat = peakWithWheel(0.0f, 127);
        const float down = peakWithWheel(0.5f, 0);
        const float up = peakWithWheel(0.5f, 127);

        check(flat > 0.005f, "the note sounds with no morph on it");
        check(std::fabs(down - flat) < flat * 0.05f,
              "a wheel at rest changes nothing whatever the depth");
        check(up > flat * 1.5f,
              "and a wheel at the top adds its depth — got "
                  + std::to_string(up) + " against " + std::to_string(flat));
    }

    // --- the Wave 2's wheel directions (wave2-port ticket 66) --------------
    // FILTER FREQ WHEEL on moves the knob's byte toward 127 by the Wave 2's law (w2_wheel.h):
    // FREQ 13 under the wheel at 127 plays as FREQ 126, sample for sample; off, or with the
    // wheel at rest, the layer plays as before. LFO AMOUNT WHEEL with it changes nothing on
    // FREQ (the mode table gives the wheel the filter alone).
    {
        const auto render = [](float freq, int wheel, std::initializer_list<const char*> on) {
            constexpr int kFrames = 512;
            const auto processorOwner = makeProcessor();
            NordVstProcessor& processor = *processorOwner;
            processor.state().getParameter(layerA("synth.filter.freq"))->setValueNotifyingHost(freq);
            for (const char* id : on) processor.state().getParameter(layerA(id))->setValueNotifyingHost(1.0f);
            processor.prepareToPlay(48000.0, kFrames);
            juce::AudioBuffer<float> buffer(2, kFrames);
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, wheel), 0);
            midi.addEvent(juce::MidiMessage::noteOn(1, 48, 1.0f), 1);
            std::vector<float> out;
            for (int block = 0; block < 12; ++block) {
                buffer.clear();
                processor.processBlock(buffer, midi);
                midi.clear();
                out.insert(out.end(), buffer.getReadPointer(0), buffer.getReadPointer(0) + kFrames);
            }
            return out;
        };
        const float low = 13.0f / 127.0f, moved = 126.0f / 127.0f;
        const auto off = render(low, 127, {});
        check(render(low, 0, {"synth.filter.freq.wheel"}) == render(low, 0, {}),
              "FILTER FREQ WHEEL with the wheel at rest leaves the layer as it was");
        check(off == render(low, 0, {}), "OFF, the wheel does not move FREQ");
        const auto on = render(low, 127, {"synth.filter.freq.wheel"});
        check(on != off, "ON, the wheel at the top moves FREQ");
        check(on == render(moved, 127, {}), "and FREQ 13 under the wheel at 127 plays as FREQ 126");
        check(render(low, 127, {"synth.filter.freq.wheel", "synth.lfo.amount.wheel"}) == on,
              "LFO AMOUNT WHEEL with FILTER FREQ WHEEL: the wheel drives the filter alone");
    }

    // --- the Wave 2's TRANSIENT (wave2-port ticket 68) ---------------------
    // AMP ENV TRANSIENT on a layer whose AMP ENV SUSTAIN is set, attack 0: the Wave 2's fast
    // attack boosts the note's start (up to 2.5 for its first ~10 ms, inside the first block), so it is
    // louder than with it off; FILTER ON off, so the filter envelope's own attack does not hide
    // it. With SUSTAIN OFF (the Stage 4's ADR) it changes nothing, sample for sample.
    {
        const auto render = [](bool sustain, bool transient) {
            constexpr int kFrames = 512;
            const auto processorOwner = makeProcessor();
            NordVstProcessor& processor = *processorOwner;
            processor.state().getParameter(layerA("synth.attack"))->setValueNotifyingHost(0.0f);
            processor.state().getParameter(layerA("synth.filter.on"))->setValueNotifyingHost(0.0f);
            if (sustain)   // SUSTAIN's list is OFF, then 0..127: 100
                processor.state().getParameter(layerA("synth.ampenv.sustain"))->setValueNotifyingHost(101.0f / 128.0f);
            if (transient) processor.state().getParameter(layerA("synth.ampenv.transient"))->setValueNotifyingHost(1.0f);
            processor.prepareToPlay(48000.0, kFrames);
            juce::AudioBuffer<float> buffer(2, kFrames);
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
            std::vector<float> out;
            for (int block = 0; block < 2; ++block) {
                buffer.clear();
                processor.processBlock(buffer, midi);
                midi.clear();
                out.insert(out.end(), buffer.getReadPointer(0), buffer.getReadPointer(0) + kFrames);
            }
            return out;
        };
        const auto firstBlockPeak = [](const std::vector<float>& x) {
            float p = 0.0f;
            for (std::size_t i = 0; i < 512; ++i) p = std::max(p, std::fabs(x[i]));
            return p;
        };
        const auto plain = render(true, false), fast = render(true, true);
        const float before = firstBlockPeak(plain), after = firstBlockPeak(fast);
        std::printf("  TRANSIENT, SUSTAIN 100, attack 0: peak %.4f against %.4f\n", after, before);
        check(fast != plain, "AMP ENV TRANSIENT changes a SUSTAIN layer");
        check(after > before * 1.5f, "its boost lifts the note's start");
        check(render(false, true) == render(false, false), "with SUSTAIN OFF, TRANSIENT changes nothing");
    }

    // --- the Wave 2's key-on start and SKIP ATK (wave2-port tickets 67, 72) ---
    // SAMPLES, attack 0, AMP ENV SUSTAIN set: the key-on start (amp at 0.9, not from 0) makes the
    // note's head louder (its sound comes out after ~50 frames); SKIP ATK takes it away. ANALOG
    // never sets the flag, so there SKIP ATK changes nothing.
    {
        const auto render = [](float mode, bool skip) {
            constexpr int kFrames = 128;
            const auto processorOwner = makeProcessor();
            NordVstProcessor& processor = *processorOwner;
            processor.state().getParameter(layerA("synth.mode"))->setValueNotifyingHost(mode);
            processor.state().getParameter(layerA("synth.attack"))->setValueNotifyingHost(0.0f);
            processor.state().getParameter(layerA("synth.filter.on"))->setValueNotifyingHost(0.0f);
            processor.state().getParameter(layerA("synth.ampenv.sustain"))->setValueNotifyingHost(101.0f / 128.0f);
            if (skip) processor.state().getParameter(layerA("synth.skipatk"))->setValueNotifyingHost(1.0f);
            processor.prepareToPlay(48000.0, kFrames);
            juce::AudioBuffer<float> buffer(2, kFrames);
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
            processor.processBlock(buffer, midi);
            return std::vector<float>(buffer.getReadPointer(0), buffer.getReadPointer(0) + kFrames);
        };
        const auto energy = [](const std::vector<float>& x) {   // the first 96 frames: the note's head
            double e = 0.0;
            for (std::size_t i = 0; i < 96; ++i) e += double(x[i]) * x[i];
            return e;
        };
        const auto started = render(0.0f, false), skipped = render(0.0f, true);
        std::printf("  SAMPLES, SUSTAIN 100, attack 0: energy of the first 96 frames %.4g, with SKIP ATK %.4g\n",
                    energy(started), energy(skipped));
        check(started != skipped, "SKIP ATK changes a SAMPLES layer with SUSTAIN set");
        check(energy(started) > energy(skipped), "the key-on start makes the note's head louder");
        check(render(1.0f, true) == render(1.0f, false), "in ANALOG, SKIP ATK changes nothing: no start flag");
    }

    // --- SAMPLES' sample filter (wave2-port ticket 75) ---
    // SMP FILTER ON with FREQ at 0 (the cutoff at its -0.5 clip) takes the highs off a SAMPLES
    // note, on each layer (ticket 91); OFF, or FREQ alone, changes nothing; in ANALOG it changes nothing
    // (no sample voice).
    {
        const auto render = [](float mode, bool on, float freq, char layer = 'a') {
            constexpr int kFrames = 1024;
            const auto processorOwner = makeProcessor();
            NordVstProcessor& processor = *processorOwner;
            const juce::String id = juce::String("synth.") + juce::String::charToString(layer);
            if (layer != 'a')   // makeProcessor loads layer A's
                for (const auto& f : NordVstProcessor::availableSamples())
                    if (f.getFileNameWithoutExtension() == kSample) processor.loadSample(f, layer - 'a');
            processor.state().getParameter("synth.a.on")->setValueNotifyingHost(layer == 'a' ? 1.0f : 0.0f);
            processor.state().getParameter(id + ".on")->setValueNotifyingHost(1.0f);
            processor.state().getParameter(id + ".mode")->setValueNotifyingHost(mode);
            processor.state().getParameter(id + ".filter.on")->setValueNotifyingHost(0.0f);
            if (on) processor.state().getParameter(id + ".smpflt.on")->setValueNotifyingHost(1.0f);
            processor.state().getParameter(id + ".smpflt.type")->setValueNotifyingHost(1.0f);
            processor.state().getParameter(id + ".smpflt.freq")->setValueNotifyingHost(freq);
            processor.prepareToPlay(48000.0, kFrames);
            juce::AudioBuffer<float> buffer(2, kFrames);
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::noteOn(1, 72, 1.0f), 0);
            processor.processBlock(buffer, midi);
            return std::vector<float>(buffer.getReadPointer(0), buffer.getReadPointer(0) + kFrames);
        };
        const auto energy = [](const std::vector<float>& x) {
            double e = 0.0;
            for (float v : x) e += double(v) * v;
            return e;
        };
        for (const char layer : {'a', 'b', 'c'}) {
            const double off = energy(render(0.0f, false, 1.0f, layer)), shut = energy(render(0.0f, true, 0.0f, layer));
            std::printf("  SAMPLES, layer %c, energy of a note: sample filter off %.4g, on at FREQ 0 %.4g\n", layer, off, shut);
            check(off > 0.0 && shut < off, "SMP FILTER ON at FREQ 0 takes energy off the layer's SAMPLES note");
        }
        const auto open = render(0.0f, false, 1.0f);
        check(render(0.0f, false, 0.0f) == open, "SMP FILTER FREQ alone, the filter off, changes nothing");
        check(render(1.0f, true, 0.0f) == render(1.0f, false, 1.0f), "in ANALOG, the sample filter changes nothing");
    }

    // --- a level that moves does not step --------------------------------
    // A gain written straight into the engine once a block scales the whole
    // block by the new value, so the sample either side of a block boundary
    // jumps by whatever the signal happened to be — a click, once per
    // automation step. The test is a discontinuity: the step across the
    // boundary against the biggest step the waveform itself takes inside the
    // block before it, which is what "no louder than the material" means
    // without knowing anything about the material.
    {
        const auto processorOwner = makeProcessor();
        NordVstProcessor& processor = *processorOwner;
        constexpr int kFrames = 512;

        if (auto* param = processor.state().getParameter("master.level"))
            param->setValueNotifyingHost(1.0f);
        processor.prepareToPlay(48000.0, kFrames);

        juce::AudioBuffer<float> buffer(2, kFrames);
        juce::MidiBuffer midi;
        for (int i = 0; i < 7; ++i)
            midi.addEvent(juce::MidiMessage::noteOn(1, 48 + i * 4, 1.0f), 0);

        for (int block = 0; block < 20; ++block) {
            buffer.clear();
            processor.processBlock(buffer, midi);
            midi.clear();
        }

        // The steadiest measure of the material: the largest step it takes
        // between two samples while nothing is being moved.
        const auto* settled = buffer.getReadPointer(0);
        float inside = 0.0f;
        for (int i = 1; i < kFrames; ++i)
            inside = std::max(inside, std::fabs(settled[i] - settled[i - 1]));
        const float last = settled[kFrames - 1];

        if (auto* param = processor.state().getParameter("master.level"))
            param->setValueNotifyingHost(0.0f);
        buffer.clear();
        processor.processBlock(buffer, midi);
        const float first = buffer.getReadPointer(0)[0];

        const float jump = std::fabs(first - last);
        // **No harder than the waveform's own largest step**, which is the
        // criterion that needs to know nothing about the material. Three times
        // that was the threshold first written here, and it passed before any
        // smoothing existed — 0.064 against 0.034 — so it was measuring
        // nothing at all.
        check(jump <= inside,
              "master dropped between blocks steps no harder than the "
              "waveform does — jump " + std::to_string(jump) + " against "
                  + std::to_string(inside));
    }

    // --- PIANO: its own engine, its own zone, the pedal, the saved state ---
    // The smallest file of content/piano, so the decode stays short. SYNTH is
    // gated out with the split (code 6, note C3) so what sounds is PIANO's.
    {
        const auto pianos = NordVstProcessor::availablePianos();
        if (pianos.isEmpty()) {
            check(false, "content/piano is empty — the PIANO cases cannot run");
        } else {
            struct Peaks { float first, last; };
            // Peak of the late blocks after a C3 struck and released at block 0,
            // with the pedal down or not, under PIANO's zone.
            const auto late = [&](NordVstProcessor& processor, int pianoZone,
                                  bool pedal) {
                constexpr int kFrames = 512;
                // Plain values: 1 for the level and the toggle, a zone index.
                for (const auto& [id, value] :
                     {std::pair{"master.level", 1.0f}, {"split.on", 1.0f},
                      {"synth.zone", 6.0f}, {"piano.zone", float(pianoZone)}})
                    if (auto* param = processor.state().getParameter(layerA(id)))
                        param->setValueNotifyingHost(param->convertTo0to1(value));
                // rendered faster than real time, as a bounce: the streamed piano waits
                processor.setNonRealtime(true);
                processor.prepareToPlay(48000.0, kFrames);
                juce::AudioBuffer<float> buffer(2, kFrames);
                juce::MidiBuffer midi;
                if (pedal) midi.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 0);
                midi.addEvent(juce::MidiMessage::noteOn(1, 48, 1.0f), 0);
                midi.addEvent(juce::MidiMessage::noteOff(1, 48), 256);
                float first = 0.0f, last = 0.0f;
                for (int block = 0; block < 200; ++block) {  // about two seconds
                    buffer.clear();
                    processor.processBlock(buffer, midi);
                    midi.clear();
                    for (int ch = 0; ch < 2; ++ch) {
                        const float m = buffer.getMagnitude(ch, 0, kFrames);
                        if (block < 10) first = std::max(first, m);
                        if (block >= 190) last = std::max(last, m);
                    }
                }
                return Peaks{first, last};
            };

            const auto smallest = *std::min_element(
                pianos.begin(), pianos.end(),
                [](const auto& x, const auto& y) { return x.getSize() < y.getSize(); });
            const auto aOwner = makeProcessor();
            NordVstProcessor& a = *aOwner;
            check(a.loadPiano(smallest), "a piano file loads");
            check(a.pianoName() == smallest.getFileNameWithoutExtension(),
                  "the loaded piano is named after its file");
            const auto inside = late(a, 0, false);
            check(inside.first > 0.05f,
                  "PIANO sounds inside its own zone with SYNTH gated out");
            check(inside.last < inside.first * 0.01f,
                  "a released key falls silent without the pedal");
            const auto held = late(a, 0, true);
            check(held.last > inside.last * 10.0f && held.last > 1.0e-3f,
                  "with the pedal down a released key keeps sounding");
            const auto outside = late(a, 6, false);
            check(outside.first < 1.0e-4f, "and PIANO is silent outside its zone");

            // PIANO's layer controls: ON A / B, LEVEL A / B through the firmware's (v / 127)^2,
            // OCTAVE moving the note. A key held 40 blocks, the split off (C3 and C4 both reach
            // PIANO) and SYNTH A off; the settings put back to the defaults after.
            {
                const auto play = [&](int note, std::vector<std::pair<const char*, float>> settings, float velocity = 1.0f) {
                    constexpr int kFrames = 512;
                    settings.insert(settings.begin(), {{"master.level", 1.0f}, {"split.on", 0.0f}, {"synth.a.on", 0.0f}});
                    for (const auto& [id, value] : settings)
                        if (auto* param = a.state().getParameter(layerA(id)))
                            param->setValueNotifyingHost(param->convertTo0to1(value));
                    a.setNonRealtime(true);
                    a.prepareToPlay(48000.0, kFrames);
                    juce::AudioBuffer<float> buffer(2, kFrames);
                    juce::MidiBuffer midi;
                    midi.addEvent(juce::MidiMessage::noteOn(1, note, velocity), 0);
                    std::vector<float> out;
                    for (int block = 0; block < 40; ++block) {
                        buffer.clear();
                        a.processBlock(buffer, midi);
                        midi.clear();
                        for (int ch = 0; ch < 2; ++ch)
                            out.insert(out.end(), buffer.getReadPointer(ch), buffer.getReadPointer(ch) + kFrames);
                    }
                    return out;
                };
                const auto energy = [](const std::vector<float>& x) {
                    double e = 0.0;
                    for (float v : x) e += double(v) * v;
                    return std::sqrt(e);
                };
                const std::vector<std::pair<const char*, float>> unity{
                    {"piano.a.on", 1.0f}, {"piano.b.on", 0.0f}, {"piano.a.level", 1.0f},
                    {"piano.b.level", 1.0f}, {"piano.octave", 2.0f}, {"piano.dyncomp", 0.0f}};
                const auto with = [&](std::vector<std::pair<const char*, float>> more) {
                    auto all = unity;
                    all.insert(all.end(), more.begin(), more.end());
                    return all;
                };
                const auto c3 = play(48, unity);
                const auto c4 = play(60, unity);
                check(play(48, with({{"piano.octave", 3.0f}})) == c4, "PIANO OCTAVE +1 plays C3 as C4, word for word");
                const double half = energy(play(48, with({{"piano.a.level", 0.5f}}))) / energy(c3);
                std::cout << "  PIANO LEVEL A 0.5 over 1: " << half << " of the energy (the law gives 0.25)\n";
                check(std::abs(half - 0.25) < 0.0025, "PIANO LEVEL follows (v / 127)^2");
                check(a.loadPiano(smallest, 1), "PIANO B takes a piano of its own");
                check(play(48, with({{"piano.a.on", 0.0f}, {"piano.b.on", 1.0f}})) == c3,
                      "PIANO layer B alone plays its piano as A does");
                // the layer that plays is the one whose meter moves (takeLayerPeak: 0 is A, 1 is B)
                const auto meters = [&] { return std::pair{a.takeLayerPeak(0), a.takeLayerPeak(1)}; };
                (void)meters();
                (void)play(48, unity);
                const auto onA = meters();
                (void)play(48, with({{"piano.a.on", 0.0f}, {"piano.b.on", 1.0f}}));
                const auto onB = meters();
                std::cout << "  PIANO meters, A lit: " << onA.first << " / " << onA.second << ", B lit: " << onB.first << " / "
                          << onB.second << '\n';
                check(onA.first > 0.01f && onA.second == 0.0f, "PIANO A's note moves A's meter alone");
                check(onB.second > 0.01f && onB.first == 0.0f, "PIANO B's note moves B's meter alone");
                check(energy(play(48, with({{"piano.a.on", 0.0f}}))) == 0.0, "PIANO with no layer lit is silent");
                a.clearPiano(1);
                // KB TOUCH at velocity 64 on this 6.x piano: MED untouched is the firmware's default,
                // LIGHT plays louder and HEAVY softer (npno_touch_test holds the levels themselves).
                const auto med = play(60, unity, 0.5f);
                check(play(60, with({{"piano.touch", 1.0f}}), 0.5f) == med, "KB TOUCH defaults to MED");
                const double light = energy(play(60, with({{"piano.touch", 0.0f}}), 0.5f));
                const double heavy = energy(play(60, with({{"piano.touch", 2.0f}}), 0.5f));
                std::cout << "  KB TOUCH at velocity 64, LIGHT / MED / HEAVY: " << light << " / " << energy(med)
                          << " / " << heavy << "\n";
                check(light > energy(med) && energy(med) > heavy, "KB TOUCH LIGHT plays louder than MED, HEAVY softer");
                a.state().getParameter("piano.a.touch")->setValueNotifyingHost(a.state().getParameter("piano.a.touch")->convertTo0to1(1.0f));
                // DYN COMP 3 at velocity 64 lowers X from 66 to 46 (npno/touch.hpp, held to the ARM in
                // npno_touch_test): the note rises by 2 x 20 sixtieths of an octave. Known-bad: the
                // same ratio read at DYN COMP 1 must miss.
                const int t64 = nordvst::npno::velocityPosition(nordvst::npno::Touch::medium, 64);
                const auto rise = [&](int setting) {
                    return std::exp2(2.0 * (nordvst::npno::levelX(t64, 0) - nordvst::npno::levelX(t64, setting)) / 60.0);
                };
                const double dyn = energy(play(60, with({{"piano.dyncomp", 3.0f}}), 0.5f)) / energy(med);
                std::cout << "  DYN COMP 3 over OFF, Clavinet at velocity 64: " << dyn << " (law " << rise(3) << ")\n";
                check(std::abs(dyn - rise(3)) < 1.0e-3, "DYN COMP 3 raises a soft note by the firmware's X");
                check(std::abs(dyn - rise(1)) > 1.0e-2, "known-bad: DYN COMP 1's rise is not DYN COMP 3's");
                // UNISON adds the next root's voice and pans the pair apart (npno/unison.hpp; the
                // voices themselves are held to the ARM in npno_unison_test): each setting plays
                // differently from OFF and from the others.
                const auto u1 = play(60, with({{"piano.unison", 1.0f}}), 0.5f);
                const auto u3 = play(60, with({{"piano.unison", 3.0f}}), 0.5f);
                std::cout << "  UNISON 1 / 3 over OFF, Clavinet at velocity 64: " << energy(u1) / energy(med)
                          << " / " << energy(u3) / energy(med) << " of the energy\n";
                check(u1 != med && u3 != med && u1 != u3, "UNISON 1 and 3 each change the note");
                a.state().getParameter("piano.a.unison")->setValueNotifyingHost(0.0f);
                // TIMBRE (OFF, BRIGHT, MID, SOFT, DYNO 1, DYNO 2). The Clavinet's class maps every position
                // to a mode with no gain tables, so SOFT plays it unchanged. A harpsichord takes the generic
                // map: SOFT at velocity 64 is mode 0x10's flat -6.02 dB, exactly half the amplitude
                // (npno_timbre_test holds the gains themselves).
                check(play(60, with({{"piano.timbre", 0.0f}}), 0.5f) == med, "TIMBRE defaults to OFF");
                check(play(60, with({{"piano.timbre", 3.0f}}), 0.5f) == med, "TIMBRE SOFT leaves the Clavinet as it is");
                check(a.loadPiano(smallest.getSiblingFile("Ital Harpsich 1D Lute  6.1.npno")), "a harpsichord loads");
                const double off = energy(play(60, with({{"piano.timbre", 0.0f}}), 0.5f));
                const double soft = energy(play(60, with({{"piano.timbre", 3.0f}}), 0.5f)) / off;
                std::cout << "  TIMBRE SOFT over OFF, harpsichord at velocity 64: " << soft << " of the amplitude\n";
                check(std::abs(soft - 0.5) < 1.0e-3, "TIMBRE SOFT halves the harpsichord at velocity 64");
                a.state().getParameter("piano.a.timbre")->setValueNotifyingHost(0.0f);
                // KB ZONE's crossfade: Mid at C4 with width 1 (6 keys each side); code 6 (the keys from
                // the point up) takes C4 at the 12-key curve's middle, 0x8000, half the amplitude.
                nordvst::zones::Split faded;
                faded.width = {0, 1, 0};
                a.setSplit(faded);
                const double whole = energy(play(60, with({{"split.on", 1.0f}, {"piano.zone", 5.0f}}), 0.5f));
                const double fade = energy(play(60, with({{"split.on", 1.0f}, {"piano.zone", 6.0f}}), 0.5f)) / whole;
                std::cout << "  KB ZONE code 6 at its point, Mid width 1: " << fade << " of the amplitude\n";
                check(std::abs(fade - 0.5) < 1.0e-3, "KB ZONE's crossfade halves PIANO at the point");
                check(energy(play(53, with({{"split.on", 1.0f}, {"piano.zone", 6.0f}}), 0.5f)) == 0.0,
                      "and a key past the fade does not reach it");
                a.setSplit({});
                a.state().getParameter("piano.a.zone")->setValueNotifyingHost(
                    a.state().getParameter("piano.a.zone")->convertTo0to1(5.0f));
                a.state().getParameter("split.on")->setValueNotifyingHost(0.0f);
                check(a.loadPiano(smallest), "the Clavinet loads back");
                for (const auto& [id, value] : unity)
                    a.state().getParameter(layerA(id))->setValueNotifyingHost(a.state().getParameter(layerA(id))->convertTo0to1(value));
                a.state().getParameter("synth.a.on")->setValueNotifyingHost(1.0f);
            }

            // The piano travels with the saved state, by name.
            juce::MemoryBlock saved;
            a.getStateInformation(saved);
            const auto bOwner = makeProcessor();
            NordVstProcessor& b = *bOwner;
            check(b.pianoName().isEmpty(), "a fresh processor loads no piano");
            b.setStateInformation(saved.getData(), int(saved.getSize()));
            check(b.pianoName() == a.pianoName(), "the saved state restores the piano");

            // GLOBAL REVERB toggled on a held piano key (pedal down, every REVERB off, so nothing
            // else plays): the PIANO level stays, as the firmware's (effects-spec.md): the RMS from
            // the toggle on, against the same key never toggled.
            const auto pedalled = [&](bool toggles) {
                constexpr int kFrames = 512;
                b.setNonRealtime(true);
                for (const auto& [id, value] :
                     {std::pair{"master.level", 1.0f}, {"split.on", 1.0f}, {"synth.zone", 6.0f}, {"piano.zone", 0.0f}})
                    if (auto* param = b.state().getParameter(layerA(id)))
                        param->setValueNotifyingHost(param->convertTo0to1(value));
                b.state().getParameter("fx.global.reverb")->setValueNotifyingHost(0.0f);
                b.prepareToPlay(48000.0, kFrames);
                juce::AudioBuffer<float> buffer(2, kFrames), all(2, kFrames * 40);
                juce::MidiBuffer midi;
                midi.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 0);
                midi.addEvent(juce::MidiMessage::noteOn(1, 48, 1.0f), 0);
                for (int block = 0; block < 40; ++block) {
                    if (toggles && block == 20) b.state().getParameter("fx.global.reverb")->setValueNotifyingHost(1.0f);
                    buffer.clear();
                    b.processBlock(buffer, midi);
                    midi.clear();
                    for (int ch = 0; ch < 2; ++ch) all.copyFrom(ch, block * kFrames, buffer, ch, 0, kFrames);
                }
                return all;
            };
            const auto plain = pedalled(false), toggled = pedalled(true);
            const float level = levelRatio(toggled, plain, 20 * 512);
            std::cout << "  GLOBAL REVERB toggled on a held piano key: level x" << level << '\n';
            check(std::abs(level - 1.0f) < 0.01f, "GLOBAL REVERB on a held piano key leaves the PIANO level");
        }
    }

    // PIANO's level at the Stage 4's converter (effects-spec.md), everything at full and no effect on:
    // the peak of C4 at velocity 100 on the FX core's input in nd-matrix-1's run of the firmware
    // (program-ranking.csv, ring dBFS), then the fixed gains after it, 1.14 x 2.5 and 2 x 0.1866.
    const juce::File content = NordVstProcessor::contentFolder();
    const double fixedDb = 20.0 * std::log10(1.14 * 2.5 * 2.0 * 0.1866);
    for (const auto& [name, ringDb] : {std::pair{"Velvet Grand", -17.21}, {"White Grand", -16.69}}) {
        const auto owner = std::make_unique<NordVstProcessor>();
        const juce::File program = content.getChildFile("ns4p/revh/Bank A/" + juce::String(name) + ".ns4p");
        check(owner->loadProgram(program), std::string("loads ") + name);
        owner->state().getParameter("master.level")->setValueNotifyingHost(1.0f);
        owner->setNonRealtime(true);
        owner->prepareToPlay(48000.0, 480);
        juce::AudioBuffer<float> buffer(2, 480);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 60, juce::uint8(100)), 0);
        float peak = 0.0f;
        for (int block = 0; block < 100; ++block) {
            owner->processBlock(buffer, midi);
            midi.clear();
            peak = std::max(peak, buffer.getMagnitude(0, 480));
        }
        const double db = 20.0 * std::log10(double(peak)), stage = ringDb + fixedDb;
        std::cout << "  " << name << " C4 at velocity 100: " << db << " dBFS, the Stage 4's " << stage << '\n';
        check(std::abs(db - stage) < 0.2, std::string(name) + " plays at the Stage 4's level");
    }

    // SYNTH's level at the Stage 4's converter (effects-spec.md): a PURE saw at C4 with the filter off
    // and the amp at V = 1 is golden::synth_level::kSawRms on the SYNTH bus (the voice core's own run),
    // then 0.25 x 3.25 x 2 x 0.1866; the Wave 2's saw, its record's 0.25 too, plays the same.
    for (const bool wave2 : {false, true}) {
        const auto owner = makeProcessor();
        const auto set = [&](const char* id, float v) {
            auto* p = owner->state().getParameter(layerA(id));
            p->setValueNotifyingHost(p->convertTo0to1(v));
        };
        namespace sy = nordvst::synth;
        set("synth.mode", 1.0f);
        set("synth.osc.type", float(wave2 ? sy::kTypeW2 : sy::kTypeAnalog));
        sy::WavePosition saw;   // W2: ANALOG's saw, bank 0 wave 2
        check(sy::wavePosition({.bank = 0, .cat = 0, .wave = 2}, saw), "the panel has the PURE saw");
        set("synth.osc.cat", wave2 ? 0.0f : float(saw.cat));
        set("synth.osc.wave", float(wave2 ? sy::kW2Saw - sy::kFirstW2 : saw.wave));
        set("synth.filter.on", 0.0f);
        set("synth.attack", 0.0f);
        set("synth.decay", 1.0f);
        owner->state().getParameter("synth.a.level")->setValueNotifyingHost(1.0f);
        owner->state().getParameter("master.level")->setValueNotifyingHost(1.0f);
        owner->prepareToPlay(48000.0, 480);
        juce::AudioBuffer<float> buffer(2, 480);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 60, juce::uint8(127)), 0);
        double sum = 0.0;
        for (int block = 0; block < 25; ++block) {
            owner->processBlock(buffer, midi);
            midi.clear();
            if (block < 5) continue;   // from 50 ms to 250: DECAY at its top still falls, 0.1 a second
            for (int i = 0; i < 480; ++i) sum += double(buffer.getSample(0, i)) * buffer.getSample(0, i);
        }
        const double db = 10.0 * std::log10(sum / 9600.0);
        const double stage = 20.0 * std::log10(golden::synth_level::kSawRms * 0.25 * 3.25 * 2.0 * 0.1866);
        std::cout << "  " << (wave2 ? "W2" : "PURE") << " saw C4: " << db << " dBFS RMS, the Stage 4's saw " << stage << '\n';
        check(std::abs(db - stage) < 0.2, wave2 ? "the Wave 2 saw plays at the ANALOG saw's level" : "ANALOG plays at the Stage 4's level");
    }

    // --- the Standalone's computer keyboard -------------------------------
    // A key the editor turns into a note reaches the engine through the
    // processor's keyboard state, with the panel as a fresh instance has it:
    // no parameter touched, which is what the Standalone opens with.
    {
        const auto processorOwner = makeProcessor();
        NordVstProcessor& processor = *processorOwner;
        constexpr int kFrames = 512;
        processor.prepareToPlay(48000.0, kFrames);
        juce::AudioBuffer<float> buffer(2, kFrames);
        juce::MidiBuffer midi;
        processor.keyboard().noteOn(1, 60, 0.8f);
        float peak = 0.0f;
        for (int block = 0; block < 190; ++block) {
            buffer.clear();
            processor.processBlock(buffer, midi);
            midi.clear();
            for (int ch = 0; ch < 2; ++ch)
                peak = std::max(peak, buffer.getMagnitude(ch, 0, kFrames));
        }
        std::cout << "  keyboard note peak " << peak << '\n';
        check(peak > 0.03f, "a computer-keyboard note sounds on the default panel, master at full");
        auto* focus = dynamic_cast<juce::AudioParameterChoice*>(
            processor.state().getParameter("fx.focus"));
        check(focus != nullptr && focus->getCurrentChoiceName() == "SYNTH",
              "FX FOCUS opens on SYNTH, the layer a fresh instance sounds on");
    }

    // --- MOD 1, MOD 2 and AMP SIM/EQ per layer -----------------------------
    // The sample plays on SYNTH layer A, so layer A's units change it and
    // PIANO's do not. Measured as the difference against a dry render.
    // `extra`: parameters set before the unit's (GROUP, GLOBAL). `pedals`: controllers and values sent
    // under the note, half a second in, 100 samples apart.
    {
        using Extra = std::vector<std::pair<const char*, float>>;
        using Pedals = std::vector<std::pair<int, int>>;
        const auto render = [](const char* layer, const char* unit = "mod2", float typeIndex = 2.0f,
                               const char* turnedUp = "amount", const Extra& extra = {},
                               const Pedals& pedals = {}) {
            const auto processorOwner = makeProcessor();
            NordVstProcessor& processor = *processorOwner;
            for (const auto& [id, v] : extra) processor.state().getParameter(id)->setValueNotifyingHost(v);
            if (layer != nullptr) {
                const juce::String prefix = juce::String(layer) + "." + unit + ".";
                processor.state().getParameter(prefix + "on")->setValueNotifyingHost(1.0f);
                // DELAY has no type list: its knobs stay at their middles
                if (auto* type = processor.state().getParameter(prefix + "type"))
                    type->setValueNotifyingHost(type->convertTo0to1(typeIndex));
                // the knob turned full up: AMOUNT, or REVERB's DRY WET; AMP has neither
                // and its knobs stay at their middles (DRIVE 64, EQ flat)
                if (auto* amount = processor.state().getParameter(prefix + turnedUp))
                    amount->setValueNotifyingHost(1.0f);
            }
            constexpr int kFrames = 512;
            processor.prepareToPlay(48000.0, kFrames);
            juce::AudioBuffer<float> buffer(2, kFrames), all(2, kFrames * 120);
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
            for (int block = 0; block < 120; ++block) {
                buffer.clear();
                if (block == 47)
                    for (int i = 0; i < int(pedals.size()); ++i) midi.addEvent(juce::MidiMessage::controllerEvent(1, pedals[std::size_t(i)].first, pedals[std::size_t(i)].second), 100 * i);
                processor.processBlock(buffer, midi);
                midi.clear();
                for (int ch = 0; ch < 2; ++ch)
                    all.copyFrom(ch, block * kFrames, buffer, ch, 0, kFrames);
            }
            return all;
        };
        const auto difference = [](const juce::AudioBuffer<float>& a,
                                   const juce::AudioBuffer<float>& b) {
            float peak = 0.0f;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < a.getNumSamples(); ++i)
                    peak = std::max(peak, std::abs(a.getSample(ch, i) - b.getSample(ch, i)));
            return peak;
        };
        const auto dry = render(nullptr);
        const float synth = difference(dry, render("synth.a"));
        const float piano = difference(dry, render("piano.a"));
        std::cout << "  MOD 2 CHOR difference: synth " << synth << ", piano " << piano << '\n';
        check(synth > 0.01f, "SYNTH's MOD 2 changes the sample");
        check(piano < 1.0e-6f, "PIANO's MOD 2 leaves the sample alone");
        // MOD 1's TREM, index 1 of A-PAN, TREM, RM, A-WAH, WAH, PUMP
        const float trem = difference(dry, render("synth.a", "mod1", 1.0f));
        const float tremPiano = difference(dry, render("piano.a", "mod1", 1.0f));
        std::cout << "  MOD 1 TREM difference: synth " << trem << ", piano " << tremPiano << '\n';
        check(trem > 0.01f, "SYNTH's MOD 1 changes the sample");
        // AMP's TWIN, index 3 of OFF, SMALL, JC, TWIN, LP, HP
        const float twin = difference(dry, render("synth.a", "amp", 3.0f));
        const float twinPiano = difference(dry, render("piano.a", "amp", 3.0f));
        std::cout << "  AMP TWIN difference: synth " << twin << ", piano " << twinPiano << '\n';
        check(twin > 0.01f, "SYNTH's AMP changes the sample");
        check(twinPiano < 1.0e-6f, "PIANO's AMP leaves the sample alone");
        // DELAY, every knob at its middle: echoes of the note
        const float echo = difference(dry, render("synth.a", "delay"));
        const float echoPiano = difference(dry, render("piano.a", "delay"));
        std::cout << "  DELAY difference: synth " << echo << ", piano " << echoPiano << '\n';
        check(echo > 0.01f, "SYNTH's DELAY changes the sample");
        check(echoPiano < 1.0e-6f, "PIANO's DELAY leaves the sample alone");
        // COMP at AMOUNT 127 (the render turns AMOUNT up): its makeup moves the level
        const float comp = difference(dry, render("synth.a", "comp"));
        const float compPiano = difference(dry, render("piano.a", "comp"));
        std::cout << "  COMP difference: synth " << comp << ", piano " << compPiano << '\n';
        check(comp > 0.01f, "SYNTH's COMP changes the sample");
        check(compPiano < 1.0e-6f, "PIANO's COMP leaves the sample alone");
        // REVERB's HALL, index 4 of SPRING, BOOTH, ROOM, STAGE, HALL, CATH, fully wet
        const float hall = difference(dry, render("synth.a", "reverb", 4.0f, "mix"));
        const float hallPiano = difference(dry, render("piano.a", "reverb", 4.0f, "mix"));
        std::cout << "  REVERB HALL difference: synth " << hall << ", piano " << hallPiano << '\n';
        check(hall > 0.01f, "SYNTH's REVERB changes the sample");
        check(hallPiano < 1.0e-6f, "PIANO's REVERB leaves the sample alone");
        check(tremPiano < 1.0e-6f, "PIANO's MOD 1 leaves the sample alone");
        // PED, PUMP's and WAH's VARIATION (patch-nav ticket 23): CC 87 ducks PUMP, a press at a time, and
        // CC 11 moves WAH's filter, in PED alone
        const auto pump = [&](bool ped, const Pedals& pedals) { return render("synth.a", "mod1", 5.0f, "amount", {{"synth.a.mod1.variation", ped ? 1.0f : 0.0f}}, pedals); };
        const auto wah = [&](bool ped, const Pedals& pedals) { return render("synth.a", "mod1", 4.0f, "amount", {{"synth.a.mod1.variation", ped ? 1.0f : 0.0f}}, pedals); };
        const auto pressed = pump(true, {{87, 127}});
        std::cout << "  PUMP in PED: " << difference(dry, pressed) << " at a press\n";
        check(difference(dry, pump(true, {})) < 1.0e-6f, "PUMP in PED, no press: the sample alone");
        check(difference(dry, pressed) > 0.01f, "CC 87 ducks it");
        check(difference(dry, pump(true, {{87, 63}, {66, 127}, {67, 127}, {11, 127}})) < 1.0e-6f, "CC 87 under 64 does not, nor another pedal");
        check(difference(pressed, pump(true, {{87, 127}, {87, 100}})) < 1.0e-6f, "a pedal still down is one press");
        check(difference(pressed, pump(true, {{87, 127}, {87, 0}})) < 1.0e-6f, "and its release none");
        check(difference(pressed, pump(true, {{87, 127}, {87, 0}, {87, 127}})) > 1.0e-6f, "down again: another");
        check(difference(pump(false, {}), pump(false, {{87, 127}})) < 1.0e-6f, "PUMP out of PED takes no press");
        {   // the pedal down when the host stops, its release never sent: the next press is one
            const auto count = [](bool stopped) {
                const auto owner = makeProcessor();
                NordVstProcessor& processor = *owner;
                for (const char* id : {"synth.a.mod1.on", "synth.a.mod1.variation", "synth.a.mod1.amount"}) processor.state().getParameter(id)->setValueNotifyingHost(1.0f);
                auto* type = processor.state().getParameter("synth.a.mod1.type");
                type->setValueNotifyingHost(type->convertTo0to1(5.0f));
                juce::AudioBuffer<float> buffer(2, 512);
                juce::MidiBuffer midi;
                processor.prepareToPlay(48000.0, 512);
                if (stopped) {
                    midi.addEvent(juce::MidiMessage::controllerEvent(1, 87, 127), 0);
                    processor.processBlock(buffer, midi);
                    processor.prepareToPlay(48000.0, 512);
                }
                midi.clear();
                midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
                midi.addEvent(juce::MidiMessage::controllerEvent(1, 87, 127), 0);
                float first = 0.0f;
                for (int block = 0; block < 4; ++block) {
                    processor.processBlock(buffer, midi);
                    midi.clear();
                    first = std::max(first, buffer.getMagnitude(0, 512));
                }
                return first;
            };
            check(std::abs(count(true) - count(false)) < 1.0e-6f, "a press after a stop ducks, the release before it lost");
        }
        const float moved = difference(wah(true, {}), wah(true, {{11, 127}}));
        std::cout << "  WAH in PED: " << moved << " from CC 11\n";
        check(moved > 0.01f, "CC 11 moves WAH in PED");
        check(difference(wah(false, {}), wah(false, {{11, 127}})) < 1.0e-6f, "and not WAH's LFO");

        // Ticket 21: one chain per SYNTH layer, each fed by its own layer. Layer B's MOD 2 leaves
        // layer A's sample alone with GROUP off; with GROUP on the edit writes every
        // layer's chain, layer A's included.
        const float bApart = difference(dry, render("synth.b", "mod2", 2.0f, "amount", {{"synth.fx.group", 0.0f}}));
        const float bGrouped = difference(dry, render("synth.b", "mod2", 2.0f, "amount", {{"synth.fx.group", 1.0f}}));
        std::cout << "  layer B MOD 2 CHOR difference on layer A's sample: GROUP off " << bApart
                  << ", GROUP on " << bGrouped << '\n';
        check(bApart < 1.0e-6f, "GROUP off: layer B's MOD 2 leaves layer A's sample alone");
        check(bGrouped > 0.01f, "GROUP on: an edit of layer B's MOD 2 writes layer A's chain");
        // GLOBAL REVERB: one reverb after the faders, at the layers' own level. Layer A's HALL still
        // sounds, through another unit than its own chain's, fed a fraction of a frame apart.
        const auto local = render("synth.a", "reverb", 4.0f, "mix");
        const auto global = render("synth.a", "reverb", 4.0f, "mix", {{"fx.global.reverb", 1.0f}});
        const float globalVsDry = difference(dry, global), globalVsLocal = difference(local, global);
        std::cout << "  GLOBAL REVERB HALL difference: against dry " << globalVsDry << ", against the layer's own "
                  << globalVsLocal << '\n';
        check(globalVsDry > 0.01f, "GLOBAL REVERB: layer A's HALL sounds");
        check(globalVsLocal > 1.0e-6f, "GLOBAL REVERB moves the reverb out of layer A's chain");
        const float loudness = levelRatio(global, local);
        std::cout << "  GLOBAL REVERB HALL level against the layer's own: x" << loudness << '\n';
        check(std::abs(loudness - 1.0f) < 0.01f, "at the level of layer A's own HALL");
        // GLOBAL AMP (ticket 23): FX FOCUS on PIANO, PIANO's AMP TWIN runs once on the layers' sum, so it
        // changes SYNTH layer A's sample, which PIANO's own AMP leaves alone (twinPiano above), as layer
        // A's own TWIN would, but for the bus's read-back of a layer fed at F, rounded to the F frame
        // (rack.h, ASSUMED): measured as the same bus with every unit off against the dry render; and for
        // the drive: the bus's AMP hears the layer after kSynthOut, 1.7 dB hotter than the layer's own
        const auto twinGlobal = render("piano.a", "amp", 3.0f, "amount", {{"fx.focus", 0.0f}, {"fx.global.amp", 1.0f}});
        const float ampGlobalVsDry = difference(dry, twinGlobal);
        const float ampGlobalVsOwn = difference(render("synth.a", "amp", 3.0f), twinGlobal);
        const float busVsDry = difference(dry, render(nullptr, "amp", 0.0f, "amount", {{"fx.global.amp", 1.0f}}));
        std::cout << "  GLOBAL AMP TWIN from PIANO's panel: against dry " << ampGlobalVsDry << ", against layer A's own "
                  << ampGlobalVsOwn << "; the bus alone against dry " << busVsDry << '\n';
        check(ampGlobalVsDry > 0.01f, "GLOBAL AMP: PIANO's AMP TWIN plays on layer A's sample");
        check(ampGlobalVsOwn < 0.2f * ampGlobalVsDry,
              "and as layer A's own TWIN would, layer A alone sounding, but for the bus's read-back and drive");

        // GLOBAL REVERB toggled on a held note (every REVERB off, so nothing else plays): the SYNTH
        // level stays, as the firmware's (effects-spec.md): the RMS from the toggle on, against the
        // same note never toggled.
        const auto held = [](bool toggles) {
            const auto owner = makeProcessor();
            NordVstProcessor& processor = *owner;
            constexpr int kFrames = 512;
            processor.prepareToPlay(48000.0, kFrames);
            juce::AudioBuffer<float> buffer(2, kFrames), all(2, kFrames * 80);
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
            for (int block = 0; block < 80; ++block) {
                if (toggles && block == 60) processor.state().getParameter("fx.global.reverb")->setValueNotifyingHost(1.0f);
                buffer.clear();
                processor.processBlock(buffer, midi);
                midi.clear();
                for (int ch = 0; ch < 2; ++ch) all.copyFrom(ch, block * kFrames, buffer, ch, 0, kFrames);
            }
            return all;
        };
        const auto plain = held(false), toggled = held(true);
        const float level = levelRatio(toggled, plain, 60 * 512);
        std::cout << "  GLOBAL REVERB toggled on a held note: level x" << level << '\n';
        check(std::abs(level - 1.0f) < 0.01f, "GLOBAL REVERB on a held note leaves the SYNTH level");
    }

    // A GLOBAL put on copies the FX-focused layer's unit into every layer (ticket 23; the manual's
    // "When turning Global mode off all Layers will share the same settings"), PIANO's when FX FOCUS
    // lights PIANO; the other units stay each layer's own.
    {
        const auto owner = makeProcessor();
        auto& state = owner->state();
        const auto set = [&](const char* id, float raw) {
            auto* p = state.getParameter(id);
            p->setValueNotifyingHost(p->convertTo0to1(raw));
        };
        const auto raw = [&](const char* id) { return state.getRawParameterValue(id)->load(); };
        set("fx.focus", 0.0f);   // PIANO
        set("piano.a.amp.type", 3.0f);   // TWIN
        set("piano.a.mod2.type", 1.0f);
        const bool apart = raw("synth.b.amp.type") == 0.0f;
        set("fx.global.amp", 1.0f);
        check(apart && raw("synth.a.amp.type") == 3.0f && raw("synth.c.amp.type") == 3.0f,
              "GLOBAL AMP put on: PIANO's AMP, FX-focused, into every SYNTH layer");
        check(raw("synth.b.mod2.type") == 0.0f, "calibration: MOD 2, not GLOBAL, stays each layer's");

        // a state from before ticket 23 (version 5, no flag for MOD 1, MOD 2, AMP) opens them off, not
        // as this instance had them; one of this version keeps them
        juce::MemoryBlock saved;
        owner->getStateInformation(saved);
        auto old = juce::ValueTree::readFromData(saved.getData(), saved.getSize());
        old.setProperty("stateVersion", 5, nullptr);
        juce::MemoryOutputStream oldBytes;
        old.writeToStream(oldBytes);
        const auto reloaded = makeProcessor();
        reloaded->setStateInformation(saved.getData(), int(saved.getSize()));
        const bool kept = reloaded->state().getRawParameterValue("fx.global.amp")->load() > 0.5f;
        reloaded->setStateInformation(oldBytes.getData(), int(oldBytes.getDataSize()));
        check(kept && reloaded->state().getRawParameterValue("fx.global.amp")->load() < 0.5f,
              "a state of this version keeps GLOBAL AMP; one from before ticket 23 opens it off");
    }

    // FILTER's, the LFO's and the arpeggiator's GROUP (patch-nav ticket 18): put on, the focused layer's
    // values and Morphs go to the two others, that group's alone; an edit is shared while it is on; put off,
    // nothing moves. A program or a state stored with differing layers under a GROUP keeps them.
    {
        namespace panel = nordvst::panel;
        using panel::MorphSource;
        const auto owner = makeProcessor();
        NordVstProcessor& p = *owner;
        const auto idOf = [](const char* layer, std::string_view part) { return juce::String(panel::layeredId(part, layer)); };
        const auto at = [&](const juce::String& id) { return p.state().getParameter(id)->getValue(); };
        const auto to = [&](const juce::String& id, float v) { p.state().getParameter(id)->setValueNotifyingHost(v); };
        constexpr std::array<std::string_view, 3> kMorphed{"synth.filter.freq", "synth.lfo.rate", "synth.arp.rate"};
        to("synth.focus", 0.5f);   // B
        for (int g = 0; g < int(std::size(panel::kSynthGroupParameters)); ++g) {
            const std::string name = panel::kSynthGroupParameters[g];
            for (const char* flag : panel::kSynthGroupParameters) to(flag, 0.0f);
            for (const char* l : panel::kSynthLayers) {
                for (const std::string_view part : panel::kSynthLayered) to(idOf(l, part), l[0] == 'b' ? 1.0f : 0.0f);
                for (const auto part : kMorphed) p.setMorphDepth(MorphSource::pedal, idOf(l, part), l[0] == 'b' ? 0.25f : 0.0f);
            }
            const auto wrong = [&](float a, float b, float c, float own) {   // the group's values; the others' stay 0, `own`, 0
                int n = 0, shared = 0;
                for (const std::string_view part : panel::kSynthLayered) {
                    const bool its = panel::synthGroup(part.substr(6)) == g;
                    shared += its;
                    n += at(idOf("a", part)) != (its ? a : 0.0f) || at(idOf("b", part)) != (its ? b : own) || at(idOf("c", part)) != (its ? c : 0.0f);
                }
                return shared < 5 ? -1 : n;
            };
            const auto morphsWrong = [&](float its) {
                int n = 0;
                for (std::size_t m = 0; m < kMorphed.size(); ++m)
                    for (const char* l : panel::kSynthLayers)
                        n += p.morphDepth(MorphSource::pedal, idOf(l, kMorphed[m])) != (int(m) == g ? its : l[0] == 'b' ? 0.25f : 0.0f);
                return n;
            };
            check(wrong(0.0f, 1.0f, 0.0f, 1.0f) == 0, name + ": the layers apart");
            to(name, 1.0f);
            check(wrong(1.0f, 1.0f, 1.0f, 1.0f) == 0 && morphsWrong(0.25f) == 0, name + " on: the focused layer's values and Morphs, its own alone");
            for (const std::string_view part : panel::kSynthLayered)
                if (panel::synthGroup(part.substr(6)) == g) to(idOf("c", part), 0.0f);
            p.setMorphDepth(MorphSource::pedal, idOf("c", kMorphed[std::size_t(g)]), -0.5f);
            check(wrong(0.0f, 0.0f, 0.0f, 1.0f) == 0 && morphsWrong(-0.5f) == 0, name + " on: an edit of any layer reaches the three");
            to(name, 0.0f);
            check(wrong(0.0f, 0.0f, 0.0f, 1.0f) == 0, name + " off: nothing moves");
            to(idOf("b", kMorphed[std::size_t(g)]), 1.0f);
            check(at(idOf("a", kMorphed[std::size_t(g)])) == 0.0f, name + " off: an edit stays its layer's");
        }

        check(panel::synthGroup("lfo.mstclk") == panel::kLfoGroup && panel::synthGroup("arp.mstclk") == panel::kArpGroup,
              "MST CLK of the LFO and of the arpeggiator are among what their GROUPs shared above");

        // stored apart under the three, as a program writes them and as a state brings them back
        const panel::Imported apart{.values = {{"synth.filter.group", 1.0f}, {"synth.lfo.group", 1.0f}, {"synth.arp.group", 1.0f},
                                               {"synth.a.filter.freq", 0.25f}, {"synth.b.filter.freq", 0.5f}, {"synth.c.filter.freq", 0.75f}},
                                    .morphs = {{"synth.a.filter.freq", MorphSource::wheel, 0.5f}, {"synth.b.filter.freq", MorphSource::wheel, 0.125f}}};
        const auto keeps = [&](NordVstProcessor& q) {
            const auto v = [&](const char* id) { return q.state().getRawParameterValue(id)->load(); };
            return v("synth.filter.group") == 1.0f && v("synth.a.filter.freq") == 0.25f && v("synth.b.filter.freq") == 0.5f && v("synth.c.filter.freq") == 0.75f
                   && q.morphDepth(MorphSource::wheel, "synth.a.filter.freq") == 0.5f && q.morphDepth(MorphSource::wheel, "synth.b.filter.freq") == 0.125f;
        };
        p.writeImported({&apart});
        check(keeps(p), "a program's layers apart under GROUP stay as stored");
        juce::MemoryBlock saved;
        p.getStateInformation(saved);
        to("synth.b.filter.freq", 0.9f);   // GROUP is on here: the three alike
        check(!keeps(p), "calibration: an edit under GROUP would show");
        p.setStateInformation(saved.getData(), int(saved.getSize()));
        check(keeps(p), "and come back so from a state");
        auto old = juce::ValueTree::readFromData(saved.getData(), saved.getSize());
        for (const char* flag : panel::kSynthGroupParameters) old.removeChild(old.getChildWithProperty("id", flag), nullptr);
        juce::MemoryOutputStream oldBytes;
        old.writeToStream(oldBytes);
        p.setStateInformation(oldBytes.getData(), int(oldBytes.getDataSize()));
        float on = 0.0f;
        for (const char* flag : panel::kSynthGroupParameters) on += at(flag);
        check(on == 0.0f && at("synth.c.filter.freq") == 0.75f, "a state from before the three GROUPs opens them off, its layers as they were");
    }

    // GROUP's sharing on two threads at once: an edit on one thread (the editor's) while another
    // makes a change (the host's automation, on the audio thread): that one is shared too, once the
    // message loop runs. It is made, on a thread of its own, from inside the first one's sharing.
    {
        const auto owner = makeProcessor();
        NordVstProcessor& processor = *owner;
        struct Cross : juce::AudioProcessorValueTreeState::Listener {
            NordVstProcessor& processor;
            bool fired = false;
            explicit Cross(NordVstProcessor& p) : processor(p) {}
            void parameterChanged(const juce::String&, float) override {
                if (fired) return;
                fired = true;
                std::thread([this] {
                    processor.state().getParameter("synth.b.delay.mix")->setValueNotifyingHost(0.9f);
                }).join();
            }
        } cross(processor);
        processor.state().getParameter("synth.fx.group")->setValueNotifyingHost(1.0f);
        processor.state().addParameterListener("synth.c.mod2.amount", &cross);   // a write the sharing makes
        processor.state().getParameter("synth.a.mod2.amount")->setValueNotifyingHost(0.3f);
        processor.state().removeParameterListener("synth.c.mod2.amount", &cross);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(1000);
        const float c = processor.state().getParameter("synth.c.delay.mix")->getValue();
        const float a = processor.state().getParameter("synth.a.delay.mix")->getValue();
        std::cout << "  an edit on another thread during GROUP's sharing: layer A " << a << ", layer C " << c
                  << " (0.9 shared)\n";
        check(cross.fired, "the sharing wrote layer C's MOD 2");
        check(std::abs(a - 0.9f) < 1.0e-4f && std::abs(c - 0.9f) < 1.0e-4f,
              "GROUP shares a change made on another thread while the message thread shares");
    }

    // Ticket 21: layer A alone, every unit on, sounds word for word as before the per-layer chains.
    // The two hashes come from master a80a6bf (one SYNTH chain fed by the three layers summed),
    // rendered by this same block with the FX ids of the time (synth.mod1.on for synth.a.mod1.on).
    // SAMPLES's hash moved twice since, on purpose: wave2-port ticket 79 gave SAMPLES the Wave 2
    // velocity curve as its key byte (0x50af94da5e5a02aa before, at bdb84ac, gated green), and
    // ticket 23 point 10 took a key's pitch from its zone's root, not the map row's level (1 on every
    // key here: 0xb725ca3cc91f4107 before, at 221c223, and again with that ratio alone put back).
    // Both moved on 2026-12-16 (0xafa9d5e2c3217ead and 0x00f31279aee8cd9e before, at 804b574), when DECAY
    // stopped ending at 0.5 (adr.h). These notes with the units off are the same samples as before for
    // 0.2270 s in SAMPLES and 0.2308 s in ANALOG; no decay at 64 gets to 0.5 before 0.2245 s.
    // Both again that day (0xd3472673158bc5cf and 0x4019b307027854ac before, at c303a5e), when the velocity
    // stopped scaling the amp's attack (adr.h). With the units off, the same notes at velocity 127 are the
    // same samples as before, and at 100 they are not, in both modes.
    // Both again for SYNTH's level, the Stage 4's (0x3b513cf75fb03d56 and 0xa1573c4a3e799ae7 before, at
    // 8a435d63): a sample's stored level and the voice core's gain, ANALOG's P[16], the bus after the effects
    // (effects-spec.md). With AMP and COMP off, the renders are the ones before x one gain, within 1e-5 of
    // the peak: 0.6803 in SAMPLES, 0.7581 in ANALOG. With these gains put back, every unit on, both hashes
    // are the ones before.
    // SAMPLES on 2026-12-17 (0x2f5f728961e89c2b before, at bbf44c8f), when its voices took the DRIVE block
    // (drive.h), here at DRIVE 0, the line.
    {
        constexpr std::uint64_t kBeforeSamples = 0x4eb8d5834209c0a3ull, kBeforeAnalog = 0xc26f1e01f97926ccull;
        const auto hashOf = [](float mode) {
            const auto owner = makeProcessor();
            NordVstProcessor& processor = *owner;
            const auto set = [&](const juce::String& id, float v) {
                auto* p = processor.state().getParameter(id);
                if (p == nullptr) {
                    std::cerr << "  no parameter " << id << '\n';
                    ++failures;
                    return;
                }
                p->setValueNotifyingHost(v);
            };
            set("master.level", 1.0f);
            set(layerA("synth.mode"), mode);
            set(layerA("synth.filter.freq"), 1.0f);
            set(layerA("synth.attack"), 0.0f);
            // GROUP off, so layers B and C keep their chains at the defaults and only A's sounds
            set("synth.fx.group", 0.0f);
            const juce::String fx = "synth.a.";
            for (const char* unit : {"mod1", "mod2", "amp", "comp", "delay", "reverb"})
                set(fx + unit + ".on", 1.0f);
            set(fx + "mod1.amount", 0.8f);
            set(fx + "mod2.amount", 0.8f);
            set(fx + "amp.type", 0.6f);
            set(fx + "comp.amount", 0.7f);
            set(fx + "reverb.mix", 0.6f);
            constexpr int kFrames = 512;
            processor.prepareToPlay(48000.0, kFrames);
            juce::AudioBuffer<float> buffer(2, kFrames);
            juce::MidiBuffer midi;
            std::uint64_t hash = 14695981039346656037ull;
            for (int block = 0; block < 80; ++block) {
                if (block == 0)
                    for (int i = 0; i < 4; ++i) midi.addEvent(juce::MidiMessage::noteOn(1, 48 + i * 7, 0.9f), 0);
                if (block == 40)
                    for (int i = 0; i < 4; ++i) midi.addEvent(juce::MidiMessage::noteOff(1, 48 + i * 7), 0);
                buffer.clear();
                processor.processBlock(buffer, midi);
                midi.clear();
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < kFrames; ++i) {
                        std::uint32_t bits;
                        const float v = buffer.getSample(ch, i);
                        std::memcpy(&bits, &v, 4);
                        hash = (hash ^ bits) * 1099511628211ull;
                    }
            }
            return hash;
        };
        const std::uint64_t samples = hashOf(0.0f), analog = hashOf(1.0f);
        std::printf("  layer A alone, every unit on: SAMPLES %016llx ANALOG %016llx\n", (unsigned long long)samples,
                    (unsigned long long)analog);
        check(samples == kBeforeSamples, "layer A alone in SAMPLES sounds word for word as before ticket 21");
        check(analog == kBeforeAnalog, "layer A alone in ANALOG sounds word for word as before ticket 21");
    }

    // DELAY in ANALOG, a new TEMPO under a held note, nothing fed back: a turned one bends the repeats, a tapped
    // one sounds at once as if it had been there all along (manual p. 50)
    {
        const auto after = [](float from, bool tap) {
            const auto owner = makeProcessor();
            const auto set = [&](const char* id, float v) { owner->state().getParameter(id)->setValueNotifyingHost(v); };
            for (const char* id : {"synth.a.delay.on", "synth.a.delay.analog", "synth.a.delay.mix"}) set(id, 1.0f);
            set("synth.a.delay.feedback", 0.0f);
            set("synth.a.delay.tempo", from);
            constexpr int kFrames = 512;
            owner->prepareToPlay(48000.0, kFrames);
            juce::AudioBuffer<float> buffer(2, kFrames);
            std::vector<float> out;
            for (int block = 0; block < 100; ++block) {
                juce::MidiBuffer midi;
                if (block == 0) midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.9f), 0);
                if (block == 90) set("synth.a.delay.tempo", 0.8f);
                if (block == 90 && tap) owner->delayTapped();
                buffer.clear();
                owner->processBlock(buffer, midi);
                if (block > 90) out.insert(out.end(), buffer.getReadPointer(0), buffer.getReadPointer(0) + kFrames);
            }
            return out;
        };
        const auto there = after(0.8f, false);
        const float turned = diff(after(0.7f, false), there), tapped = diff(after(0.7f, true), there);
        std::cout << "  DELAY in ANALOG, a new time: turned " << turned << " away from it, tapped " << tapped << '\n';
        check(turned > 0.01f && tapped < 1.0e-6f, "a tap bends no repeat, a turn of TEMPO does");
    }

    // The layers' meters (takeLayerPeak), as the ladders' segments: a note of 40 blocks on the SYNTH
    // layers named, all in ANALOG. `out` is the plugin's own peak over the same blocks.
    {
        using Lit = std::array<int, NordVstProcessor::kMeteredLayers>;   // PIANO A, B, SYNTH A, B, C
        struct Played {
            Lit lit{};
            std::array<float, NordVstProcessor::kMeteredLayers> peak{};
            float out = 0.0f;
        };
        const auto play = [](std::vector<std::pair<const char*, float>> settings, float velocity) {
            const auto owner = makeProcessor();
            NordVstProcessor& processor = *owner;
            settings.insert(settings.begin(), {{"synth.a.mode", 1.0f}, {"synth.b.mode", 1.0f}, {"synth.c.mode", 1.0f},
                                               {"synth.a.ampenv.vel", 1.0f}, {"synth.a.filter.freq", 1.0f},
                                               {"synth.b.filter.freq", 1.0f}, {"synth.a.attack", 0.0f}, {"synth.b.attack", 0.0f}});
            for (const auto& [id, v] : settings) {
                auto* p = processor.state().getParameter(id);
                check(p != nullptr, std::string("the parameter ") + id);
                if (p != nullptr) p->setValueNotifyingHost(v);
            }
            constexpr int kFrames = 512;
            processor.prepareToPlay(48000.0, kFrames);
            juce::AudioBuffer<float> buffer(2, kFrames);
            juce::MidiBuffer midi;
            if (velocity > 0.0f) midi.addEvent(juce::MidiMessage::noteOn(1, 60, velocity), 0);
            Played played;
            for (int block = 0; block < 40; ++block) {
                processor.processBlock(buffer, midi);
                midi.clear();
                played.out = std::max(played.out, buffer.getMagnitude(0, kFrames));
            }
            for (std::size_t i = 0; i < played.lit.size(); ++i) {
                played.peak[i] = processor.takeLayerPeak(int(i));
                played.lit[i] = nordvst::rack::ladderLit(nordvst::rack::ladderFall(-100.0f, played.peak[i], 0.0f), 12);
            }
            return played;
        };
        const auto show = [](const char* name, const Played& p) {
            std::cout << "  meters, " << name << ":";
            for (int n : p.lit) std::cout << ' ' << n;
            std::cout << " of 12, the plugin's peak " << p.out << '\n';
        };
        const auto onlyLit = [](const Played& p, std::size_t layer) {
            for (std::size_t i = 0; i < p.lit.size(); ++i)
                if ((p.lit[i] > 0) != (i == layer)) return false;
            return true;
        };
        const auto silence = play({}, 0.0f), loud = play({}, 1.0f), soft = play({}, 0.2f);
        const auto b = play({{"synth.a.on", 0.0f}, {"synth.b.on", 1.0f}}, 1.0f);
        const auto down = play({{"synth.a.level", 0.0f}}, 1.0f);
        const auto global = play({{"synth.a.reverb.on", 1.0f}, {"fx.global.reverb", 1.0f}}, 1.0f);
        show("no note", silence), show("SYNTH A loud", loud), show("SYNTH A soft", soft), show("SYNTH B", b);
        show("SYNTH A's fader at 0", down), show("SYNTH A under GLOBAL REVERB", global);
        check(silence.lit == Lit{}, "silence lights no ladder");
        check(onlyLit(loud, 2), "SYNTH A's note lights A's ladder alone");
        check(onlyLit(b, 3), "SYNTH B's note lights B's ladder alone");
        check(soft.lit[2] > 0 && loud.lit[2] > soft.lit[2], "a louder note lights more than a soft one");
        check(down.lit == Lit{}, "a fader at 0 lights none");
        check(onlyLit(global, 2), "under GLOBAL REVERB the layer's own level, before the shared sum");
        // one layer alone, nothing GLOBAL: the meter is the plugin's output, the resampling to the host
        // rate apart
        check(std::abs(loud.peak[2] / loud.out - 1.0f) < 0.1f, "the meter reads what the layer puts out");
    }

    // MODE: ANALOG plays the ANALOG section (analog-port tickets 03 to 05).
    // A note sounds, every FILTER and oscillator control moves it, MODEL (a SAMPLES control)
    // does not, and the sound is not SAMPLES'.
    {
        constexpr int kFrames = 512;
        using Knobs = std::vector<std::pair<const char*, float>>;
        // `second`: a key over the first one from block 5 (VOICE's cases); `right`: the right
        // channel into it
        const auto render = [&](const Knobs& knobs, int second = -1, std::vector<float>* right = nullptr) {
            const auto processorOwner = makeProcessor();
            NordVstProcessor& processor = *processorOwner;
            const auto set = [&](const char* id, float v) {
                if (auto* p = processor.state().getParameter(layerA(id))) p->setValueNotifyingHost(v);
            };
            set("master.level", 1.0f);
            set("synth.mode", 1.0f);
            set("synth.filter.freq", 0.4f);
            set("synth.fenv.attack", 0.0f);   // so DECAY acts within the render
            // CAT on SUB OSC, the category these checks were written on (PURE, first in the
            // firmware's order since ticket 10, opens on a sine OSC CTRL does not move)
            set("synth.osc.cat", 1.0f / float(nordvst::synth::kCatPositions - 1));
            for (const auto& [id, v] : knobs) set(id, v);
            processor.prepareToPlay(48000.0, kFrames);
            juce::AudioBuffer<float> buffer(2, kFrames);
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::noteOn(1, 72, 0.8f), 0);
            std::vector<float> out;
            for (int block = 0; block < 20; ++block) {
                buffer.clear();
                processor.processBlock(buffer, midi);
                midi.clear();
                if (block == 4 && second >= 0) midi.addEvent(juce::MidiMessage::noteOn(1, second, 0.8f), 0);
                if (block == 15) midi.addEvent(juce::MidiMessage::noteOff(1, 72), 0);   // the releases act
                out.insert(out.end(), buffer.getReadPointer(0), buffer.getReadPointer(0) + kFrames);
                if (right != nullptr) right->insert(right->end(), buffer.getReadPointer(1), buffer.getReadPointer(1) + kFrames);
            }
            return out;
        };
        const auto peak = [](const std::vector<float>& a) {
            float p = 0.0f;
            for (float v : a) p = std::max(p, std::fabs(v));
            return p;
        };
        const auto base = render({});
        std::cout << "  ANALOG note peak " << peak(base) << '\n';
        // SUB OSC at the saw's level (wave_level.h, ticket 10)
        check(peak(base) > 0.01f, "MODE ANALOG: a note sounds");
        // a control moves the sound by more than a tenth of a note's peak (levels follow wave_level.h)
        const float moveMin = 0.1f * peak(base);
        // each control alone against the base, in its normalised value
        const std::pair<const char*, float> moves[] = {
            {"synth.filter.freq", 0.9f},  {"synth.filter.res", 0.9f},   {"synth.filter.type", 0.4f},
            {"synth.filter.env", 0.0f},   {"synth.filter.kbd", 1.0f},   {"synth.filter.vel", 1.0f},
            {"synth.fenv.attack", 0.9f},  {"synth.fenv.decay", 0.0f},   {"synth.fenv.release", 0.0f},
            {"synth.osc.ctrl", 1.0f},     {"synth.osc.cat", 1.0f},
            // a Stage program's fields (ticket 15): COARSE +6, FINE +50, the amp envelope's VELOCITY 3,
            // FILTER ON off, layer A's LEVEL at the middle
            {"synth.osc.tune.coarse", 30.0f / 48.0f}, {"synth.osc.tune.fine", 1.0f}, {"synth.ampenv.vel", 1.0f},
            {"synth.filter.on", 0.0f},    {"synth.a.level", 0.5f},
        };
        for (const auto& [id, v] : moves) {
            const float d = diff(base, render({{id, v}}));
            std::cout << "  " << id << " moves it by " << d << '\n';
            check(d > moveMin, "an ANALOG control moves the sound");
        }
        // DRIVE (ticket 20): each step against the one below it. Seen failing with the block
        // skipped (analog_voice.h process without its driveBlock call): every step then moves nothing.
        {
            std::vector<float> below = base;
            for (int step = 1; step <= 3; ++step) {
                auto driven = render({{"synth.filter.drive", float(step) / 3.0f}});
                const float d = diff(below, driven);
                std::cout << "  DRIVE " << step << " moves it from " << step - 1 << " by " << d << '\n';
                check(d > moveMin, "each DRIVE step moves the sound");
                below = std::move(driven);
            }
        }
        // WAVE within SUPER, the last category: its first wave against its last
        const float wave = diff(render({{"synth.osc.cat", 1.0f}}),
                                render({{"synth.osc.cat", 1.0f}, {"synth.osc.wave", 1.0f}}));
        std::cout << "  synth.osc.wave moves it by " << wave << '\n';
        check(wave > moveMin, "an ANALOG oscillator control moves the sound");
        // SYNC (ticket 06) and MULTI (ticket 07) against SUB OSC: CAT's normalised value of a
        // category of waves.h, by name
        const auto cat = [](std::string_view name) {
            const auto& cats = nordvst::synth::kWaveCategories;
            for (std::size_t i = 0; i < std::size(cats); ++i)
                if (name == cats[i].name) return float(i) / float(nordvst::synth::kCatPositions - 1);
            return -1.0f;
        };
        const float sync = diff(base, render({{"synth.osc.cat", cat("SYNC")}}));
        std::cout << "  CAT SYNC moves it by " << sync << '\n';
        check(sync > moveMin, "the SYNC waves play");
        const float multi = diff(base, render({{"synth.osc.cat", cat("MULTI")}}));
        const float multiWave = diff(render({{"synth.osc.cat", cat("MULTI")}}),
                                     render({{"synth.osc.cat", cat("MULTI")}, {"synth.osc.wave", 1.0f}}));
        std::cout << "  CAT MULTI moves it by " << multi << ", its last wave by " << multiWave << '\n';
        check(multi > moveMin && multiWave > moveMin, "the MULTI waves play, each on its own words");
        // PURE and MISC (ticket 10): each category against SUB OSC, and a second wave of each
        for (const char* name : {"PURE", "MISC"}) {
            const float moved = diff(base, render({{"synth.osc.cat", cat(name)}}));
            const float other = diff(render({{"synth.osc.cat", cat(name)}}),
                                     render({{"synth.osc.cat", cat(name)}, {"synth.osc.wave", 1.0f}}));
            std::cout << "  CAT " << name << " moves it by " << moved << ", its last wave by " << other << '\n';
            check(moved > moveMin && other > moveMin, "the PURE and MISC waves play, each its own");
        }
        // the WAVE tables (TYPE WAVE, SUPER 2..4) play with the OS image in content/firmware only
        const auto probeOwner = makeProcessor();
        NordVstProcessor& probe = *probeOwner;
        // the panel knobs of a firmware (category, wave), false for a wave not listed
        const auto knobsOf = [&](int fwCat, int fwWave, Knobs& knobs) {
            namespace sy = nordvst::synth;
            sy::WavePosition pos;
            if (!sy::wavePosition({0, fwCat, fwWave}, pos)) return false;
            knobs = {{"synth.osc.cat", float(pos.cat) / float(sy::kCatPositions - 1)},
                     {"synth.osc.wave", float(pos.wave) / float(sy::kWavePositions - 1)}};
            return true;
        };
        // the waves of ticket 15, found by firmware (category, wave) at their panel position: each
        // sounds and differs from its sibling (a wave not listed, or not dispatched, fails)
        {
            namespace sy = nordvst::synth;
            struct NewWave {
                const char* name;
                int cat, wave, siblingCat, siblingWave;
            };
            // against its neighbour, and SHAPE Saw also against PURE Saw, the stand-in nd-matrix-1's engine plays
            std::vector<NewWave> waves = {{"SYNC Pulse 33", 2, 4, 2, 3}, {"SYNC Pulse 10", 2, 5, 2, 4},
                                          {"SHAPE Saw", 3, 1, 3, 0}, {"SHAPE Saw (PURE Saw)", 3, 1, 0, 2}};
            // SUPER Organ, Saw Bright, Square Bright read WAVE tables: with the OS image only
            if (probe.waveBankError().empty())
                waves.insert(waves.end(), {{"SUPER Organ", 6, 2, 6, 1}, {"SUPER Saw Bright", 6, 3, 6, 2},
                                           {"SUPER Square Bright", 6, 4, 6, 3}});
            else
                std::cout << "  SUPER 2..4: bank unavailable (" << probe.waveBankError() << ")\n";
            for (const NewWave& n : waves) {
                Knobs knobs, sibling;
                if (!(knobsOf(n.cat, n.wave, knobs) && knobsOf(n.siblingCat, n.siblingWave, sibling))) {
                    std::cout << "  " << n.name << ": not listed\n";
                    check(false, "a ticket 15 wave sounds, its own");
                    continue;
                }
                // OSC CTRL at the middle: at its default 0, SHAPE Saw's stage is PURE Saw's
                knobs.push_back({"synth.osc.ctrl", 0.5f});
                sibling.push_back({"synth.osc.ctrl", 0.5f});
                // apart in shape, not level: each render over its own peak (the sibling's stage at
                // another level must fail)
                const auto own = render(knobs), other = render(sibling);
                const float pOwn = peak(own), pOther = peak(other);
                float apart = 0.0f;
                for (std::size_t i = 0; i < own.size(); ++i)
                    apart = std::max(apart, std::fabs(own[i] / pOwn - other[i] / pOther));
                std::cout << "  " << n.name << ": peak " << peak(own) << ", against its sibling (peak-normalised) "
                          << apart << '\n';
                check(peak(own) > 0.01f && apart > 0.1f, "a ticket 15 wave sounds, its own");
            }
        }
        // OSC TYPE's normalised values: an index over its last (ANALOG, WAVE, FM, W2)
        constexpr float kWaveType = float(nordvst::synth::kTypeWave) / float(nordvst::synth::kTypeW2);
        constexpr float kFmType = float(nordvst::synth::kTypeFm) / float(nordvst::synth::kTypeW2);
        // TYPE WAVE (ticket 08): with the OS image in content/firmware, its tables play and CAT
        // and WAVE move them; without it, WAVE is silent
        {
            const bool available = probe.waveBankError().empty();
            const auto onWave = render({{"synth.osc.type", kWaveType}});
            if (available) {
                const float type = diff(base, onWave);
                const float wcat = diff(onWave, render({{"synth.osc.type", kWaveType}, {"synth.osc.cat", 1.0f}}));
                const float wwave = diff(onWave, render({{"synth.osc.type", kWaveType}, {"synth.osc.wave", 1.0f}}));
                std::cout << "  TYPE WAVE moves it by " << type << ", its CAT by " << wcat << ", its WAVE by " << wwave
                          << '\n';
                check(type > moveMin && wcat > moveMin && wwave > moveMin, "the WAVE type plays, CAT and WAVE move it");
                // UNISON 3 on WAVE (ticket 15): its type-54 variant words
                const float wuni = diff(onWave, render({{"synth.osc.type", kWaveType}, {"synth.unison", 1.0f}}));
                std::cout << "  UNISON 3 moves TYPE WAVE by " << wuni << " (its note peaks " << peak(onWave) << ")\n";
                check(wuni > moveMin, "UNISON moves the sound on WAVE");
            } else {
                std::cout << "  TYPE WAVE: bank unavailable (" << probe.waveBankError() << "), peak " << peak(onWave)
                          << '\n';
                check(peak(onWave) == 0.0f, "WAVE without the OS image is silent");
            }
        }
        // TYPE FM (ticket 09): it plays, and CAT, WAVE and OSC CTRL (its depth word x) move it
        {
            // OSC CTRL at the middle: at its default 0 the FM depth is none, and CAT and WAVE cannot move it
            const auto onFm = render({{"synth.osc.type", kFmType}, {"synth.osc.cat", 0.0f}, {"synth.osc.ctrl", 0.5f}});   // Harmonic A
            const float type = diff(base, onFm);
            const float fcat = diff(onFm, render({{"synth.osc.type", kFmType}, {"synth.osc.cat", 1.0f}, {"synth.osc.ctrl", 0.5f}}));
            const float fwave = diff(onFm, render({{"synth.osc.type", kFmType}, {"synth.osc.cat", 0.0f}, {"synth.osc.wave", 0.3f},
                                                   {"synth.osc.ctrl", 0.5f}}));
            const float fctrl = diff(onFm, render({{"synth.osc.type", kFmType}, {"synth.osc.cat", 0.0f}, {"synth.osc.ctrl", 1.0f}}));
            std::cout << "  TYPE FM moves it by " << type << ", its CAT by " << fcat << ", its WAVE by " << fwave
                      << ", OSC CTRL by " << fctrl << '\n';
            check(type > moveMin && fcat > moveMin && fwave > moveMin && fctrl > moveMin,
                  "the FM type plays; CAT, WAVE and OSC CTRL move it");
        }
        // TYPE W2 (wave2-port ticket 88): ANALOG's saw plays; OSC CTRL does not move it
        {
            namespace sy = nordvst::synth;
            const std::pair<const char*, float> w2{"synth.osc.type", 1.0f}, saw{"synth.osc.cat", 0.0f},
                sawWave{"synth.osc.wave", float(sy::kW2Saw - sy::kFirstW2) / float(sy::kWavePositions - 1)};
            const auto onW2 = render({w2, saw, sawWave});
            const float type = diff(base, onW2);
            const float wctrl = diff(onW2, render({w2, saw, sawWave, {"synth.osc.ctrl", 1.0f}}));
            std::cout << "  TYPE W2 moves it by " << type << " (its note peaks " << peak(onW2) << "), OSC CTRL by "
                      << wctrl << '\n';
            check(type > moveMin && peak(onW2) > 0.01f && wctrl == 0.0f, "the W2 type plays SAW; OSC CTRL does nothing");
            // DUAL (ticket 89) moves W2's SAW and no other type
            const float dual = diff(onW2, render({w2, saw, sawWave, {"synth.osc.dual", 1.0f}}));
            const float idle = diff(base, render({{"synth.osc.dual", 1.0f}}));
            std::cout << "  DUAL 3 moves W2 by " << dual << ", ANALOG by " << idle << "\n";
            check(dual > moveMin && idle == 0.0f, "DUAL moves W2 SAW only");
            // ANALOG's wave 9 (ticket 93) reads OSC CTRL's shape word: OSC CTRL moves it
            const float at9 = float(std::ranges::find(sy::kW2Analog, 9) - std::begin(sy::kW2Analog));
            const std::pair<const char*, float> wave9{"synth.osc.wave", at9 / float(sy::kWavePositions - 1)};
            const auto onWave9 = render({w2, saw, wave9});
            const float w9 = diff(onW2, onWave9), w9ctrl = diff(onWave9, render({w2, saw, wave9, {"synth.osc.ctrl", 1.0f}}));
            std::cout << "  W2 ANALOG wave 9 moves the saw by " << w9 << ", OSC CTRL moves it by " << w9ctrl << "\n";
            check(w9 > moveMin && w9ctrl > moveMin, "W2 ANALOG's wave 9 plays, and OSC CTRL moves it");
            // WAVE TABLE (ticket 90), with the Wave 2 OS image in content/wave2; without it, silent
            const std::pair<const char*, float> tables{"synth.osc.cat", 1.0f / float(nordvst::synth::kCatPositions - 1)};
            const auto onTable = render({w2, tables});
            if (probe.w2Tables().available()) {
                const float cat = diff(onW2, onTable);
                const float wave = diff(onTable, render({w2, tables, {"synth.osc.wave", 0.5f}}));
                const float inert = diff(onTable, render({w2, tables, {"synth.osc.ctrl", 1.0f}, {"synth.osc.dual", 1.0f}}));
                std::cout << "  W2 WAVE TABLE moves W2 by " << cat << " (its note peaks " << peak(onTable) << "), WAVE by "
                          << wave << ", OSC CTRL and DUAL by " << inert << "\n";
                check(cat > moveMin && wave > moveMin && inert == 0.0f, "WAVE TABLE plays, WAVE moves it, OSC CTRL and DUAL do not");
            } else {
                std::cout << "  W2 WAVE TABLE: " << probe.w2Tables().error << "\n";
                check(peak(onTable) == 0.0f, "W2 WAVE TABLE without the OS image is silent");
            }
        }
        // the osc envelope (ticket 06): ENV AMT alone, then each of its controls under it
        const std::pair<const char*, float> amt{"synth.osc.env.amt", 1.0f};
        const auto withAmt = render({amt});
        const float amount = diff(base, withAmt);
        std::cout << "  synth.osc.env.amt moves it by " << amount << '\n';
        check(amount > moveMin, "the osc envelope's ENV AMT moves the sound");
        const float pitch = diff(withAmt, render({amt, {"synth.osc.env.pitch", 1.0f}}));
        std::cout << "  synth.osc.env.pitch under ENV AMT moves it by " << pitch << '\n';
        check(pitch > moveMin, "ENV TO PITCH moves the sound");
        // the rest on the pitch route, where they show most, the attack at 0 so DECAY acts
        const std::pair<const char*, float> toPitch{"synth.osc.env.pitch", 1.0f}, fast{"synth.osc.env.attack", 0.0f};
        const auto onPitch = render({amt, toPitch, fast});
        const std::pair<const char*, float> under[] = {
            {"synth.osc.env.vel", 1.0f}, {"synth.osc.env.attack", 0.9f}, {"synth.osc.env.decay", 0.0f},
        };
        for (const auto& [id, v] : under) {
            const float d = diff(onPitch, render({amt, toPitch, fast, {id, v}}));
            std::cout << "  " << id << " under ENV TO PITCH moves it by " << d << '\n';
            check(d > moveMin, "an osc envelope control moves the sound");
        }
        const float idle = diff(base, render({{"synth.osc.env.pitch", 1.0f}}));
        std::cout << "  ENV TO PITCH with ENV AMT at 0 moves it by " << idle << '\n';
        check(idle < 1.0e-6f, "calibration: the osc envelope at ENV AMT 0 leaves the sound");
        const float model = diff(base, render({{"synth.model", 1.0f}}));
        const auto samplesNote = render({{"synth.mode", 0.0f}});
        const float samples = diff(base, samplesNote);
        std::cout << "  MODEL moves it by " << model << ", against SAMPLES " << samples
                  << ", whose peak is " << peak(samplesNote) << '\n';
        check(model < 1.0e-6f, "calibration: MODEL, a SAMPLES control, leaves ANALOG alone");
        // the block's own bound: two sounds' difference need not pass the louder one's peak. Against
        // silence it would be that peak, so the SAMPLES render must sound too
        check(samples > moveMin && peak(samplesNote) > moveMin, "the ANALOG sound is not the SAMPLES one");

        // VOICE (ticket 12), a second key over the first: MONO against poly, LEGATO against
        // MONO, LO against LAST under MONO (LO keeps the lower first key). VOICE's list is OFF,
        // MONO, LEGATO; the priority's LAST, LO, HI.
        {
            const float poly = 0.0f, mono = 0.5f, legato = 1.0f, lo = 0.5f;
            const auto two = [&](float voice, float prio) {
                return render({{"synth.voice", voice}, {"synth.voice.prio", prio}}, 79);
            };
            const float monoMoves = diff(two(poly, 0.0f), two(mono, 0.0f));
            const float legatoMoves = diff(two(mono, 0.0f), two(legato, 0.0f));
            const float loMoves = diff(two(mono, 0.0f), two(mono, lo));
            const float loPoly = diff(two(poly, 0.0f), two(poly, lo));
            std::cout << "  over a second key: MONO moves it by " << monoMoves << ", LEGATO by " << legatoMoves
                      << ", LO by " << loMoves << "; LO in poly " << loPoly << '\n';
            check(monoMoves > moveMin && legatoMoves > moveMin && loMoves > moveMin,
                  "VOICE MONO, LEGATO and LO move the sound");
            check(loPoly < 1.0e-6f, "calibration: the priority leaves a poly section alone");
            // GLIDE: under MONO it moves the second key's pitch; in poly it leaves the sound
            const auto glided = [&](float voice, float glide) {
                return render({{"synth.voice", voice}, {"synth.glide", glide}}, 79);
            };
            const float glideMoves = diff(glided(mono, 0.0f), glided(mono, 0.6f));
            const float glidePoly = diff(glided(poly, 0.0f), glided(poly, 0.6f));
            std::cout << "  GLIDE moves MONO's second key by " << glideMoves << ", poly's by " << glidePoly << '\n';
            check(glideMoves > moveMin, "GLIDE moves the sound under MONO");
            check(glidePoly < 1.0e-6f, "calibration: GLIDE leaves a poly section alone");
        }
        // VIBRATO (ticket 12): its list OFF, ON, WHEEL, DLY, PEDAL, A.T.; RATE, AMOUNT and DLY TIME
        // (the firmware's 30 values) each move it in a mode that reads them. A.T. with no pressure
        // on the keys leaves the sound: the calibration
        {
            const float on = 0.2f, dly = 0.6f, at = 1.0f;
            const auto v = [&](float mode, float rate, float amount, float delay) {
                return render({{"synth.vibrato", mode}, {"synth.vibrato.rate", rate},
                               {"synth.vibrato.amount", amount}, {"synth.vibrato.delay", delay}});
            };
            const float onMoves = diff(base, v(on, 0.5f, 0.5f, 0.0f));
            const float rateMoves = diff(v(on, 0.5f, 0.5f, 0.0f), v(on, 1.0f, 0.5f, 0.0f));
            const float amountMoves = diff(v(on, 0.5f, 0.5f, 0.0f), v(on, 0.5f, 1.0f, 0.0f));
            const float delayMoves = diff(v(dly, 0.5f, 1.0f, 0.0f), v(dly, 0.5f, 1.0f, 6.0f / 29.0f));
            const float atIdle = diff(base, v(at, 0.5f, 1.0f, 0.0f));
            std::cout << "  VIBRATO ON moves it by " << onMoves << ", RATE " << rateMoves << ", AMOUNT " << amountMoves
                      << ", DLY TIME " << delayMoves << "; A.T. with no pressure " << atIdle << '\n';
            check(onMoves > moveMin && rateMoves > moveMin && amountMoves > moveMin && delayMoves > moveMin,
                  "VIBRATO, its RATE, AMOUNT and DLY TIME move the sound");
            check(atIdle < 1.0e-6f, "calibration: A.T. vibrato with no pressure leaves the sound");
        }
        // the LFO (ticket 13): each destination (OSC CTRL, PITCH, FILTER) moves the sound, and so do
        // WAVEFORM, RATE and AMOUNT on FILTER. OFF at full AMOUNT leaves it: the calibration. The
        // lists' normalized positions: OFF, OSC CTRL, PITCH, FILTER; TRI .. S/H
        {
            const float ctrl = 1.0f / 3.0f, lfoPitch = 2.0f / 3.0f, filter = 1.0f;
            const auto l = [&](float dest, float wave, float rate, float amount) {
                return render({{"synth.lfo.dest", dest}, {"synth.lfo.wave", wave},
                               {"synth.lfo.rate", rate}, {"synth.lfo.amount", amount}});
            };
            const auto ref = l(filter, 0.0f, 0.7f, 0.5f);
            float destLeast = diff(base, ref);
            for (const float d : {ctrl, lfoPitch}) destLeast = std::min(destLeast, diff(base, l(d, 0.0f, 0.7f, 0.5f)));
            const float waveMoves = diff(ref, l(filter, 0.75f, 0.7f, 0.5f));
            const float rateMoves = diff(ref, l(filter, 0.0f, 1.0f, 0.5f));
            const float amountMoves = diff(ref, l(filter, 0.0f, 0.7f, 1.0f));
            const float offIdle = diff(base, l(0.0f, 0.0f, 0.7f, 1.0f));
            std::cout << "  LFO: the destinations move it by at least " << destLeast << ", WAVEFORM " << waveMoves
                      << ", RATE " << rateMoves << ", AMOUNT " << amountMoves << "; OFF at full " << offIdle << '\n';
            check(destLeast > moveMin && waveMoves > moveMin && rateMoves > moveMin && amountMoves > moveMin,
                  "the LFO's OSC CTRL, PITCH and FILTER, its WAVEFORM, RATE and AMOUNT move the sound");
            check(offIdle < 1.0e-6f, "calibration: the LFO OFF at full AMOUNT leaves the sound");
        }
        // the arpeggiator (ticket 14): ARP RUN moves the sound (key 72 played as 76.5 ms steps at
        // RATE 0.8, byte 102), and from there RATE, RANGE, the direction (on RANGE's top), the mode (a
        // second key, 76), a PATTERN preset and KB HOLD (the key's release at block 15) each move
        // it. With RUN off and every other arp control but KB HOLD moved, the sound is the base's:
        // the calibration. The lists' normalized positions: ARP, POLY; UP, DOWN, UP/DOWN, RANDOM; OFF,
        // 1 .. 28. RANDOM and ZIG ZAG (on RANGE's top) each move it too: RANDOM away from every
        // other direction, ZIG ZAG on UP
        {
            const float down = 1.0f / 3.0f, upDown = 2.0f / 3.0f, random = 1.0f;
            const auto arp = [&](float run, float rate, float range, float dir, float mode, float pattern,
                                 float hold, int second = -1, float zigzag = 0.0f) {
                return render({{"synth.arp.run", run}, {"synth.arp.rate", rate}, {"synth.arp.range", range},
                               {"synth.arp.dir", dir}, {"synth.arp.mode", mode}, {"synth.arp.pattern", pattern},
                               {"synth.kb.hold", hold}, {"synth.arp.zigzag", zigzag}},
                              second);
            };
            const auto ref = arp(1.0f, 0.8f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
            const float stepMin = 0.1f * peak(ref);
            const float runMoves = diff(base, ref);
            const float rateMoves = diff(ref, arp(1.0f, 0.7f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f));
            const auto wide = arp(1.0f, 0.8f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f);
            const float rangeMoves = diff(ref, wide);
            // UP/DOWN climbs as UP does until the render ends, before its turn: the direction is
            // held on DOWN
            const auto wideDown = arp(1.0f, 0.8f, 1.0f, down, 0.0f, 0.0f, 0.0f);
            const float dirMoves = diff(wide, wideDown);
            const auto wideRandom = arp(1.0f, 0.8f, 1.0f, random, 0.0f, 0.0f, 0.0f);
            const float randomMoves = std::min({diff(wideRandom, wide), diff(wideRandom, wideDown),
                                                diff(wideRandom, arp(1.0f, 0.8f, 1.0f, upDown, 0.0f, 0.0f, 0.0f))});
            const float zigzagMoves = diff(wide, arp(1.0f, 0.8f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, -1, 1.0f));
            const float modeMoves = diff(arp(1.0f, 0.8f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 76),
                                         arp(1.0f, 0.8f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 76));
            const float patternMoves = diff(ref, arp(1.0f, 0.8f, 0.0f, 0.0f, 0.0f, 9.0f / 28.0f, 0.0f));
            // the step pan (ticket 17): Alien Font2's first steps go L, then R (the key word's lane
            // switch), so the channels differ; PATTERN OFF's centre steps leave them equal
            {
                std::vector<float> rPan, rOff;
                const Knobs on = {{"synth.arp.run", 1.0f}, {"synth.arp.rate", 0.8f}};
                Knobs pan = on;
                pan.push_back({"synth.arp.pattern", 2.0f / 28.0f});
                const float panned = diff(render(pan, -1, &rPan), rPan), centred = diff(render(on, -1, &rOff), rOff);
                std::cout << "  ARP PATTERN Alien Font2 (L, R steps): left against right " << panned << ", PATTERN OFF "
                          << centred << '\n';
                check(panned > stepMin && centred == 0.0f, "the pattern's step pan switches the step's lanes");
            }
            const auto held = arp(1.0f, 0.8f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f);
            // KB HOLD keeps the key walked after its release: the steps that follow it differ, at
            // RATE 1.0 (at 0.8 the next step falls after the render's end)
            const float holdMoves = diff(arp(1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
                                         arp(1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f));
            // the key's release (block 16's first sample, 170.7 ms) falls inside a step, whose off
            // record is at 204 ms: until then the step sounds on, released or held (the firmware's
            // key-off releases nothing with RUN on). The window: the output's 1,500 samples from
            // the release, past the rack's 390 (~1,100 samples, 23 ms, after the release itself)
            const auto window = [&](const std::vector<float>& a, const std::vector<float>& b) {
                float d = 0.0f;
                for (std::size_t i = 16 * kFrames; i < 16 * kFrames + 1500; ++i) d = std::max(d, std::fabs(a[i] - b[i]));
                return d;
            };
            const float upMoves = window(ref, held);
            // KB HOLD is upstream of the voices too: with RUN off it holds the plain note. And
            // there a release at once shows in the window: its calibration
            const auto plainHeld = arp(0.0f, 0.8f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f);
            const float holdPlain = diff(base, plainHeld), plainUp = window(base, plainHeld);
            const float offIdle = diff(base, arp(0.0f, 0.7f, 1.0f, random, 1.0f, 9.0f / 28.0f, 0.0f, -1, 1.0f));
            std::cout << "  ARP: RUN moves it by " << runMoves << ", RATE " << rateMoves << ", RANGE " << rangeMoves
                      << ", the direction " << dirMoves << ", RANDOM at least " << randomMoves << ", ZIG ZAG "
                      << zigzagMoves << ", the mode " << modeMoves << ", PATTERN " << patternMoves << ", KB HOLD "
                      << holdMoves << "; RUN off, the rest moved " << offIdle << "; a tenth of the arpeggio's peak "
                      << stepMin << '\n';
            // the steps are short notes, quieter than the held one: their moves are held to a tenth
            // of the arpeggio's own peak (moveMin is the held note's)
            check(runMoves > moveMin && rateMoves > stepMin && rangeMoves > stepMin && dirMoves > stepMin
                      && randomMoves > stepMin && zigzagMoves > stepMin && modeMoves > stepMin
                      && patternMoves > stepMin && holdMoves > stepMin,
                  "ARP RUN, RATE, RANGE, the direction, RANDOM, ZIG ZAG, the mode, PATTERN and KB HOLD move the sound");
            std::cout << "  the window after the last key up, released against held: " << upMoves
                      << " (a plain note's release at once there: " << plainUp
                      << "); KB HOLD with RUN off moves the plain note by " << holdPlain << '\n';
            check(upMoves < 1.0e-6f, "the last key up leaves the sounding step to its own off record");
            check(plainUp > 1.0e-6f, "calibration: a release at once shows in that window");
            check(holdPlain > moveMin, "KB HOLD holds a plain note with RUN off");
            check(offIdle < 1.0e-6f, "calibration: the arpeggiator off leaves the sound, its other controls moved");
        }
        // UNISON (ticket 12): level 3 moves the sound on SUPER and on SUB OSC (the base render's
        // CAT), and since ticket 16 on PURE and on the noise (PURE 6, MISC 0): their firmware
        // stages. Its list is OFF, 1, 2, 3. (Seen failing with the PURE and noise wiring skipped.)
        {
            namespace sy = nordvst::synth;
            const auto catOf = [](std::string_view name) {
                const auto& cats = sy::kWaveCategories;
                for (std::size_t i = 0; i < std::size(cats); ++i)
                    if (cats[i].name == name) return float(i) / float(sy::kCatPositions - 1);
                return -1.0f;
            };
            const auto uniKnobs = [&](Knobs knobs) {
                const auto plain = render(knobs);
                knobs.push_back({"synth.unison", 1.0f});
                return diff(plain, render(knobs));
            };
            const auto uni = [&](float cat) { return uniKnobs({{"synth.osc.cat", cat}}); };
            const auto uniAt = [&](int fwCat, int fwWave) {
                Knobs knobs;
                return knobsOf(fwCat, fwWave, knobs) ? uniKnobs(knobs) : 0.0f;   // a wave not listed fails
            };
            const float onSuper = uni(catOf("SUPER")), onSub = uni(catOf("SUB OSC"));
            float onPure = 1.0e30f;
            for (int w : {0, 1, 2, 3, 4, 5, 6}) onPure = std::min(onPure, uniAt(0, w));
            const float onMisc = std::min(uniAt(7, 0), uniAt(7, 1));
            std::cout << "  UNISON 3 moves SUPER 0 by " << onSuper << ", SUB OSC by " << onSub
                      << ", PURE 0..6 at least by " << onPure << ", MISC 0, 1 at least by " << onMisc << '\n';
            check(onSuper > moveMin && onSub > moveMin, "UNISON moves the sound on SUPER and SUB OSC");
            check(onPure > moveMin && onMisc > moveMin, "UNISON moves the sound on PURE 0..6 and the noise");
            // stereo (ticket 17): at UNISON 3 lane y is the right channel, so SUPER's note differs
            // between the channels; at OFF the right channel is the left
            std::vector<float> r0, r3;
            const auto l0 = render({{"synth.osc.cat", catOf("SUPER")}}, -1, &r0);
            const auto l3 = render({{"synth.osc.cat", catOf("SUPER")}, {"synth.unison", 1.0f}}, -1, &r3);
            const float apart = diff(l3, r3), together = diff(l0, r0);
            std::cout << "  SUPER 0's left against its right: UNISON 3 " << apart << ", OFF " << together << '\n';
            check(apart > moveMin, "UNISON 3 sets the channels apart (lane y on the right)");
            check(together == 0.0f, "UNISON OFF: the right channel is the left");
        }
        // OCTAVE SHIFT (ticket 12): +2 moves the sound; a fresh instance is on 0 (its list -2 .. +2)
        {
            const float up = diff(base, render({{"synth.octave", 1.0f}}));
            const float zero = diff(base, render({{"synth.octave", 0.5f}}));
            std::cout << "  OCTAVE +2 moves it by " << up << ", 0 by " << zero << '\n';
            check(up > moveMin, "OCTAVE SHIFT moves the sound");
            check(zero < 1.0e-6f, "a fresh instance's OCTAVE SHIFT is 0");
            // A state of now keeps every layer's controls, B's as A's (ticket 19; a state from
            // before opens SYNTH on its defaults: no migration, the user's decision 2)
            const auto reloaded = [] {
                auto a = makeProcessor();   // on the heap: two at once overflow the stack
                for (const auto& [id, v] : {std::pair{"synth.a.octave", 0.0f}, {"synth.a.glide", 0.7f},
                                            {"synth.a.voice", 0.5f}, {"synth.b.voice.prio", 1.0f},
                                            {"synth.b.vibrato", 0.2f}, {"synth.c.unison", 1.0f},
                                            {"synth.b.level", 0.5f}, {"synth.c.on", 1.0f}, {"synth.focus", 1.0f}})
                    if (auto* p = a->state().getParameter(id)) p->setValueNotifyingHost(v);
                juce::MemoryBlock saved;
                a->getStateInformation(saved);
                auto b = makeProcessor();
                b->setStateInformation(saved.getData(), int(saved.getSize()));
                juce::String read;
                for (const char* id : {"synth.a.octave", "synth.a.voice", "synth.b.voice.prio", "synth.b.vibrato",
                                       "synth.c.unison", "synth.focus"})
                    if (const auto* p = dynamic_cast<juce::AudioParameterChoice*>(b->state().getParameter(id)))
                        read += p->getCurrentChoiceName() + " ";
                for (const char* id : {"synth.a.glide", "synth.b.level", "synth.c.on"})
                    if (const auto* p = b->state().getParameter(id)) read += juce::String(p->getValue(), 2) + " ";
                return read.trimEnd();
            };
            const auto state = reloaded();
            std::cout << "  a state reloaded: " << state << '\n';
            check(state == "-2 MONO HI ON 3 C 0.70 0.50 1.00", "a state keeps every layer's controls and SYNTH FOCUS");
            // A state from before ticket 19 (version 2) opens SYNTH on its defaults: its layer A ON,
            // stored off as nothing read it, opens on. One of now keeps it off: the calibration.
            const auto open = [](NordVstProcessor& into, const juce::ValueTree& tree) {
                juce::MemoryOutputStream stream;
                tree.writeToStream(stream);
                into.setStateInformation(stream.getData(), int(stream.getDataSize()));
            };
            const auto aOn = [&](int version) {
                auto a = makeProcessor();
                a->state().getParameter("synth.a.on")->setValueNotifyingHost(0.0f);
                auto tree = a->stateTree();
                tree.setProperty("stateVersion", version, nullptr);
                auto b = makeProcessor();
                open(*b, tree);
                return b->state().getParameter("synth.a.on")->getValue();
            };
            const float before19 = aOn(2), now = aOn(3);
            std::cout << "  layer A's ON stored off, reloaded: version 2 " << before19 << ", version 3 " << now << '\n';
            check(before19 == 1.0f && now == 0.0f, "a state from before ticket 19 opens SYNTH on its defaults");
            // A state from before version 8 holds KB HOLD a layer: the section's comes on when one
            // holds, the others on EXCLUDE. The same tree of version 8 is read as it is: the calibration.
            // KB SYNC, of version 8 too, opens off.
            const auto instance = makeProcessor();
            const auto fresh = instance->stateTree();
            const char* const kHolds[] = {"synth.kb.hold", "synth.a.kb.exclude", "synth.b.kb.exclude", "synth.c.kb.exclude",
                                          "synth.b.arp.kbsync"};
            const auto holds = [&](int version, std::array<float, 3> layers) {
                auto tree = fresh.createCopy();
                tree.setProperty("stateVersion", version, nullptr);
                for (const char* id : kHolds) tree.removeChild(tree.getChildWithProperty("id", id), nullptr);
                for (int l = 0; l < 3; ++l) {
                    juce::ValueTree own("PARAM");
                    own.setProperty("id", juce::String("synth.") + "abc"[l] + ".kb.hold", nullptr);
                    own.setProperty("value", layers[std::size_t(l)], nullptr);
                    tree.appendChild(own, nullptr);
                }
                // what the instance had is not kept
                for (const char* id : kHolds) instance->state().getParameter(id)->setValueNotifyingHost(1.0f);
                open(*instance, tree);
                juce::String read;
                for (const char* id : kHolds) read += instance->state().getParameter(id)->getValue() > 0.5f ? "1" : "0";
                return read;
            };
            const auto oneHeld = holds(7, {0.0f, 1.0f, 0.0f}), allHeld = holds(7, {1.0f, 1.0f, 1.0f});
            const auto noneHeld = holds(7, {0.0f, 0.0f, 0.0f}), ofNow = holds(8, {0.0f, 1.0f, 0.0f});
            // A and C hold, B does not; version 6 is also from before the two pianos
            const auto mixed7 = holds(7, {1.0f, 0.0f, 1.0f}), mixed6 = holds(6, {1.0f, 0.0f, 1.0f});
            std::cout << "  KB HOLD, each EXCLUDE and B's KB SYNC from a layer's own: B alone " << oneHeld << ", all " << allHeld
                      << ", none " << noneHeld << ", A and C " << mixed7 << ", of version 6 " << mixed6
                      << "; as version 8 " << ofNow << '\n';
            check(oneHeld == "11010" && allHeld == "10000" && noneHeld == "00000" && mixed7 == "10100" && mixed6 == "10100",
                  "a state with a KB HOLD a layer keeps which layers hold, KB SYNC off");
            check(ofNow[0] == '0', "calibration: a state of now is not read so");
        }

        // SYNTH's layers B and C (ticket 19): each plays when its ON is lit, on its own
        // parameters, which the SYNTH knobs edit while SYNTH FOCUS chooses it (the editor's
        // panel::focusedId). Layer B and C in ANALOG (a fresh one is in SAMPLES with no sample).
        // Seen failing with every layer read from layer A's parameters in applyPanel (both FREQ
        // checks), and with B's and C's ON skipped in handleMidi (all four).
        {
            const auto focused = [](const char* part, const char* layer) {
                return juce::String(nordvst::panel::focusedId(part, {"synth", layer}));
            };
            const auto withLayers = [&](Knobs knobs) {
                knobs.insert(knobs.begin(), {{"synth.b.mode", 1.0f}, {"synth.c.mode", 1.0f}});
                return render(knobs);
            };
            const auto only = withLayers({});
            const float bOn = diff(only, withLayers({{"synth.b.on", 1.0f}}));
            const float cOn = diff(only, withLayers({{"synth.c.on", 1.0f}}));
            std::cout << "  layer ON moves it by: B " << bOn << ", C " << cOn << '\n';
            check(bOn > moveMin, "layer B's ON adds its sound");
            check(cOn > moveMin, "layer C's ON adds its sound");
            // ON put out leaves what KB HOLD keeps (performance_test has every way to hold a key): layer B
            // alone, KB HOLD keeping its key after the key-up, then B's ON out at block 6, or left on.
            // EXCLUDE on B takes it out of KB HOLD, the section's; on C, B keeps its key.
            const auto heldTail = [&](bool putOut, const char* excluded = "synth.c.kb.exclude") {
                const auto owner = makeProcessor();
                NordVstProcessor& processor = *owner;
                for (const auto& [id, v] : {std::pair{"synth.a.on", 0.0f}, {"synth.b.on", 1.0f}, {"synth.b.mode", 1.0f},
                                            {"synth.kb.hold", 1.0f}, {excluded, 1.0f}, {"synth.b.release", 0.0f},
                                            {"master.level", 1.0f}})
                    processor.state().getParameter(id)->setValueNotifyingHost(v);
                processor.prepareToPlay(48000.0, kFrames);
                juce::AudioBuffer<float> buffer(2, kFrames);
                juce::MidiBuffer midi;
                midi.addEvent(juce::MidiMessage::noteOn(1, 72, 0.8f), 0);
                float tail = 0.0f;
                for (int block = 0; block < 40; ++block) {
                    if (block == 2) midi.addEvent(juce::MidiMessage::noteOff(1, 72), 0);
                    if (block == 6 && putOut) processor.state().getParameter("synth.b.on")->setValueNotifyingHost(0.0f);
                    buffer.clear();
                    processor.processBlock(buffer, midi);
                    midi.clear();
                    if (block >= 30) tail = std::max(tail, buffer.getMagnitude(0, 0, kFrames));
                }
                return tail;
            };
            const float out = heldTail(true), kept = heldTail(false);
            std::cout << "  a held layer B's tail: ON put out " << out << ", left on " << kept << '\n';
            check(out == kept && kept > 0.01f, "a layer's ON put out leaves the keys KB HOLD keeps");
            const float excluded = heldTail(false, "synth.b.kb.exclude");
            std::cout << "  and with EXCLUDE on it " << excluded << '\n';
            check(excluded < 1.0e-6f, "EXCLUDE takes a layer out of the section's KB HOLD");
            // KB SYNC: a key played while the pattern runs sounds at once; off, at the pattern's next
            // step. The worst wait over five instants of the pattern, in samples.
            const auto wait = [&](float kbSync) {
                const auto owner = makeProcessor();
                NordVstProcessor& processor = *owner;
                for (const auto& [id, v] : {std::pair{"synth.a.mode", 1.0f}, {"synth.a.attack", 0.0f},
                                            {"synth.a.arp.run", 1.0f}, {"synth.a.arp.kbsync", kbSync}, {"master.level", 1.0f}})
                    processor.state().getParameter(id)->setValueNotifyingHost(v);
                int worst = 0;
                for (const int start : {1, 14, 27, 40, 53}) {
                    processor.prepareToPlay(48000.0, kFrames);   // the clock, the keys and the voices anew
                    juce::AudioBuffer<float> buffer(2, kFrames);
                    juce::MidiBuffer midi;
                    int sounded = -1;
                    for (int block = 0; sounded < 0 && block < start + 200; ++block) {
                        if (block == start) midi.addEvent(juce::MidiMessage::noteOn(1, 72, 0.8f), 0);
                        buffer.clear();
                        processor.processBlock(buffer, midi);
                        midi.clear();
                        for (int i = 0; sounded < 0 && i < kFrames; ++i)
                            if (std::fabs(buffer.getSample(0, i)) > 1.0e-3f) sounded = (block - start) * kFrames + i;
                    }
                    worst = std::max(worst, sounded < 0 ? 1 << 20 : sounded);
                }
                return worst;
            };
            const int synced = wait(1.0f), free = wait(0.0f);
            std::cout << "  a key while the pattern runs sounds within " << synced << " samples under KB SYNC, " << free
                      << " without\n";
            check(synced < 1500 && free > 4000, "KB SYNC starts the pattern at the key; off, the key waits for the pattern");
            for (const char* layer : {"b", "c"}) {
                const juce::String on = juce::String("synth.") + layer + ".on";
                const auto freq = focused("synth.filter.freq", layer).toStdString();
                const auto lit = withLayers({{on.toRawUTF8(), 1.0f}});
                const float moved = diff(lit, withLayers({{on.toRawUTF8(), 1.0f}, {freq.c_str(), 0.9f}}));
                const float off = diff(only, withLayers({{freq.c_str(), 0.9f}}));
                std::cout << "  " << freq << " moves it by " << moved << " with the layer on, " << off << " off\n";
                check(moved > moveMin, std::string("the FREQ knob, SYNTH FOCUS on the layer, moves it: ") + freq);
                check(off < 1.0e-6f, std::string("calibration: the layer's FREQ with the layer off moves nothing: ") + freq);
            }
        }

        // MODE: SAMPLES plays through the same section, at F (analog-port ticket 11), on the
        // render above with MODE at SAMPLES and the amp attack short: a note sounds, every FILTER
        // and envelope control moves it, and OSC CTRL (an ANALOG control) does not. Seen failing
        // with the filter skipped in the voice: FREQ, RES, the type, ENV AMT, KBD TRK, VEL and
        // the filter envelope then move nothing.
        const auto sampled = [&](Knobs knobs) {
            knobs.insert(knobs.begin(), {{"synth.mode", 0.0f}, {"synth.attack", 0.0f}});
            return render(knobs);
        };
        const auto sBase = sampled({});
        std::cout << "  SAMPLES note peak " << peak(sBase) << '\n';
        check(peak(sBase) > 0.01f, "MODE SAMPLES: a note sounds through the section");
        const float sMoveMin = 0.1f * peak(sBase);
        const std::pair<const char*, float> sMoves[] = {
            {"synth.filter.freq", 0.9f}, {"synth.filter.res", 0.9f},  {"synth.filter.type", 0.4f},
            {"synth.filter.env", 0.0f},  {"synth.filter.kbd", 1.0f},  {"synth.filter.vel", 1.0f},
            {"synth.fenv.attack", 0.9f}, {"synth.fenv.decay", 0.0f},  {"synth.fenv.release", 0.0f},
            {"synth.attack", 0.9f},      {"synth.decay", 0.0f},       {"synth.release", 0.0f},
        };
        for (const auto& [id, v] : sMoves) {
            const float d = diff(sBase, sampled({{id, v}}));
            std::cout << "  SAMPLES " << id << " moves it by " << d << '\n';
            check(d > sMoveMin, std::string("a SAMPLES filter or envelope control moves the sound: ") + id);
        }
        const float ctrl = diff(sBase, sampled({{"synth.osc.ctrl", 1.0f}}));
        std::cout << "  SAMPLES synth.osc.ctrl moves it by " << ctrl << '\n';
        check(ctrl < 1.0e-6f, "calibration: OSC CTRL, an ANALOG control, leaves SAMPLES alone");
    }

    if (failures == 0) std::cout << "  PASS\n";
    return failures == 0 ? 0 : 1;
}
