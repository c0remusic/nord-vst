// RAM of the ANALOG section and the plugin, measured: the sizes of the section's objects, and the
// process's private bytes and working set (GetProcessMemoryInfo) around each step of a host-less
// load (a section alone, constructed then prepared; the processor constructed, prepared, then
// playing a SAMPLES note and an ANALOG note). A tool, not a test.
//
//   memory_report

#include "../source/plugin/PluginProcessor.h"
#include "../source/synth/analog_section.h"

#define NOMINMAX
#include <windows.h>
#include <psapi.h>

#include <cstdio>
#include <memory>

namespace {

namespace sy = nordvst::synth;
// the section's, as analog_section.h computes them (private there)
constexpr int kLanes = sy::AnalogVoices::kLanes;
constexpr int kGroups = (sy::AnalogSection::kVoices + kLanes - 1) / kLanes;

struct Mem {
    double priv, ws;
};

Mem mem() {
    PROCESS_MEMORY_COUNTERS_EX c{};
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&c), sizeof c);
    return {double(c.PrivateUsage), double(c.WorkingSetSize)};
}

void step(const char* what, Mem& last) {
    const Mem now = mem();
    std::printf("  %-44s private %+10.0f KB (%8.0f KB)  working set %+10.0f KB (%8.0f KB)\n", what,
                (now.priv - last.priv) / 1024.0, now.priv / 1024.0, (now.ws - last.ws) / 1024.0, now.ws / 1024.0);
    last = now;
}

template <class T>
void size(const char* name, int count = 1) {
    std::printf("  %-44s %8zu bytes x %d = %8zu\n", name, sizeof(T), count, sizeof(T) * std::size_t(count));
}

}  // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI juce;
    using FV = sy::FV;
    std::printf("Object sizes (the section's groups hold %d lanes each, %d groups for %d voices)\n",
                kLanes, kGroups, sy::AnalogSection::kVoices);
    size<sy::AnalogSection>("AnalogSection (the object)");
    size<sy::AnalogVoices>("AnalogVoices (a group, on the heap)", kGroups);
    size<sy::OscillatorT<FV>>("OscillatorT<FV> (every stage's state)", kGroups);
    size<sy::FmStageT<FV>>("  of which FmStageT<FV> (its band table)", kGroups);
    size<sy::WaveBankT<FV>>("  of which WaveBankT<FV>", kGroups);
    size<sy::Shape0T<FV>>("  a PhaseStageT<FV> (4 phases)");
    size<sy::Sync1T<FV>>("  Sync1T<FV> (4 phases, high pass)");
    size<sy::FilterT<FV>>("FilterT<FV>", 2 * kGroups);

    {
        // the default SAMPLES instrument, as the processor loads it (the first content/samples file)
        const auto files = NordVstProcessor::availableSamples();
        juce::MemoryBlock raw;
        if (!files.isEmpty() && files.getFirst().loadFileAsData(raw)) {
            const auto inst = nordvst::nsmp::loadInstrument({static_cast<const std::uint8_t*>(raw.getData()), raw.getSize()});
            std::size_t pcm = 0;
            for (const auto& s : inst.strokes)
                for (const auto& ch : s.audio.channels) pcm += ch.size() * sizeof(ch[0]);
            std::printf("  default instrument %-25s file %8zu bytes, decoded PCM %9zu bytes (%zu strokes)\n",
                        files.getFirst().getFileName().toRawUTF8(), raw.getSize(), pcm, inst.strokes.size());
        }
    }
    {
        // the largest piano, first streamed as loadPiano loads it (heads, loops and rings resident),
        // then decoded whole as it was before the streaming (its decoded PCM against its file), and
        // the process's private bytes with each held. Streamed first: what the whole decode frees
        // stays in the heap's segments and would hide what the streamed one takes.
        juce::File largest;
        for (const auto& f : NordVstProcessor::availablePianos())
            if (f.getSize() > largest.getSize()) largest = f;
        if (largest.existsAsFile()) {
            Mem before = mem();
            if (const auto streamed = nordvst::npno::StreamedPiano::open(
                    std::filesystem::path(largest.getFullPathName().toWideCharPointer()))) {
                streamed->waitLoaded();
                std::size_t heads = 0;
                for (const auto& s : streamed->instrument().strokes)
                    for (const auto& ch : s.audio.channels) heads += ch.size() * sizeof(ch[0]);
                const Mem held = mem();
                std::printf("  largest piano %-30s streamed: heads %11zu bytes, held %+.0f KB private\n",
                            largest.getFileName().toRawUTF8(), heads, (held.priv - before.priv) / 1024.0);
            }
            before = mem();
            juce::MemoryBlock raw;
            largest.loadFileAsData(raw);
            const auto inst = std::make_unique<nordvst::nsmp::Instrument>(
                nordvst::npno::loadInstrument({static_cast<const std::uint8_t*>(raw.getData()), raw.getSize()}));
            raw.reset();
            // what the vectors reserve beyond their samples, and the PCM of strokes no zone plays
            std::size_t pcm = 0, reserved = 0, unplayed = 0;
            const auto played = nordvst::npno::playedStrokes(*inst);
            for (const auto& s : inst->strokes)
                for (const auto& ch : s.audio.channels) {
                    pcm += ch.size() * sizeof(ch[0]);
                    reserved += ch.capacity() * sizeof(ch[0]);
                    if (!played[std::size_t(s.index)]) unplayed += ch.size() * sizeof(ch[0]);
                }
            const Mem held = mem();
            std::printf("  largest piano %-30s decoded whole: file %10zu bytes, decoded PCM %11zu bytes (%zu strokes), held %+.0f KB private\n",
                        largest.getFileName().toRawUTF8(), std::size_t(largest.getSize()), pcm, inst->strokes.size(),
                        (held.priv - before.priv) / 1024.0);
            std::printf("    of which reserved beyond the samples %.0f KB; PCM of strokes no zone plays %.0f KB\n",
                        double(reserved - pcm) / 1024.0, double(unplayed) / 1024.0);
        }
    }
    std::printf("Process memory, host-less\n");
    Mem last = mem();
    step("start", last);
    {
        auto section = std::make_unique<sy::AnalogSection>();
        step("AnalogSection constructed", last);
        section->prepare();
        step("AnalogSection prepared", last);
    }
    step("AnalogSection freed", last);
    auto processor = std::make_unique<NordVstProcessor>();
    step("NordVstProcessor constructed", last);
    processor->prepareToPlay(48000.0, 512);
    step("prepareToPlay(48000, 512)", last);
    juce::AudioBuffer<float> buffer(2, 512);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 60, juce::uint8(100)), 0);
    for (int b = 0; b < 200; ++b) {
        buffer.clear();
        processor->processBlock(buffer, midi);
        midi.clear();
    }
    step("SAMPLES, one note, 200 blocks", last);
    if (auto* p = processor->state().getParameter("synth.mode")) p->setValueNotifyingHost(1.0f);
    midi.addEvent(juce::MidiMessage::noteOn(1, 64, juce::uint8(100)), 0);
    for (int b = 0; b < 200; ++b) {
        buffer.clear();
        processor->processBlock(buffer, midi);
        midi.clear();
    }
    step("ANALOG, one more note, 200 blocks", last);
    return 0;
}
