// Panel audit: does each of the plugin's parameters move the sound? A tool, not a test.
//
// For every parameter the processor registers, one held C4 (velocity 0.8, 1 s, then 1 s of
// release, 48 kHz) is rendered at the panel's defaults and again with the parameter at 0, 0.5 and
// 1 of its range (those away from its default), the largest difference kept, over the default
// render's peak. The context each id needs is set in both renders:
//   - synth.<layer>.*: that layer on and alone (PIANO off), its unit's ON lit for a unit's knob
//     (synth.a.delay.feedback: synth.a.delay.on), rendered once per SYNTH mode (SAMPLES, ANALOG);
//   - piano.*: the smallest piano of the library loaded, SYNTH off;
//   - anything else: the defaults, PIANO and SYNTH A both sounding.
// What one held note cannot show reads 0 here and is named by the reader, not this tool: a
// control that needs a controller (wheel, pedal, aftertouch Morphs), a second note (GLIDE, voice
// modes), another layer's sound (GROUP), or a time past 2 s.
//
//   panel_sweep <out.tsv> [id prefix]    id, context, largest difference over the peak, the peak

#include "../source/plugin/PluginProcessor.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace {

constexpr double kRate = 48000.0;
constexpr int kBlock = 512;
constexpr int kBlocks = int(2.0 * kRate) / kBlock;
constexpr int kOffBlock = kBlocks / 2;

std::vector<float> render(NordVstProcessor& p) {
    p.prepareToPlay(kRate, kBlock);   // every voice and tail of the last render gone
    juce::AudioBuffer<float> buffer(2, kBlock);
    juce::MidiBuffer midi;
    std::vector<float> out;
    out.reserve(std::size_t(2 * kBlock * kBlocks));
    for (int b = 0; b < kBlocks; ++b) {
        midi.clear();
        if (b == 0) midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.8f), 0);
        if (b == kOffBlock) midi.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
        buffer.clear();
        p.processBlock(buffer, midi);
        for (int ch = 0; ch < 2; ++ch)
            out.insert(out.end(), buffer.getReadPointer(ch), buffer.getReadPointer(ch) + kBlock);
    }
    return out;
}

float peakOf(const std::vector<float>& x) {
    float m = 0.0f;
    for (float v : x) m = std::max(m, std::abs(v));
    return m;
}

void set(NordVstProcessor& p, const juce::String& id, float normalised) {
    if (auto* param = p.state().getParameter(id)) param->setValueNotifyingHost(normalised);
}

// the normalised value whose text reads `text` (case ignored), -1 for none
float choiceValue(NordVstProcessor& p, const juce::String& id, const juce::String& text) {
    if (auto* c = dynamic_cast<juce::AudioParameterChoice*>(p.state().getParameter(id)))
        for (int i = 0; i < c->choices.size(); ++i)
            if (c->choices[i].equalsIgnoreCase(text)) return c->convertTo0to1(float(i));
    return -1.0f;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "panel_sweep <out.tsv>\n");
        return 2;
    }
    juce::ScopedJuceInitialiser_GUI juce;
    auto pianos = NordVstProcessor::availablePianos();
    if (pianos.isEmpty() || NordVstProcessor::availableSamples().isEmpty()) {
        std::fprintf(stderr, "no content\n");
        return 2;
    }
    juce::File smallest = pianos[0];
    for (const auto& f : pianos)
        if (f.getSize() < smallest.getSize()) smallest = f;

    const auto p = std::make_unique<NordVstProcessor>();
    if (!p->loadPiano(smallest)) {
        std::fprintf(stderr, "cannot load %s\n", smallest.getFullPathName().toRawUTF8());
        return 2;
    }
    // the defaults, as normalised values, to put back after each context
    std::vector<std::pair<juce::String, float>> defaults;
    for (auto* raw : p->getParameters())
        if (auto* param = dynamic_cast<juce::RangedAudioParameter*>(raw))
            defaults.emplace_back(param->paramID, param->getValue());
    const auto restore = [&] {
        for (const auto& [id, v] : defaults) set(*p, id, v);
    };

    juce::FileOutputStream out{juce::File(juce::String(argv[1]))};
    out.setPosition(0);
    out.truncate();
    out << "id\tcontext\tdifference\tpeak\n";

    const juce::StringArray units{"mod1", "mod2", "amp", "comp", "delay", "reverb", "filter", "arp", "lfo"};
    int done = 0;
    const juce::String only = argc > 2 ? juce::String(argv[2]) : juce::String();   // an id prefix
    for (const auto& [id, def] : defaults) {
        if (!id.startsWith(only)) continue;
        // the contexts: each sets what the id needs, on top of the defaults
        std::vector<std::pair<juce::String, std::vector<std::pair<juce::String, float>>>> contexts;
        const auto parts = juce::StringArray::fromTokens(id, ".", "");
        if (parts[0] == "synth" && parts.size() > 2 && parts[1].length() == 1) {
            const juce::String l = "synth." + parts[1] + ".";
            std::vector<std::pair<juce::String, float>> base{
                {"synth.a.on", 0.0f}, {"synth.b.on", 0.0f}, {"synth.c.on", 0.0f}, {l + "on", 1.0f},
                {"piano.a.on", 0.0f}, {"piano.b.on", 0.0f}};
            if (units.contains(parts[2]) && parts[3] != "on") base.push_back({l + parts[2] + ".on", 1.0f});
            // the attacks at 0, so the decay and SUSTAIN phases fall inside the held second (at the
            // panel's 64 the attack outlasts it); an attack knob keeps its own default to move from
            for (const char* a : {"attack", "fenv.attack"})
                if (id != l + a) base.push_back({l + a, 0.0f});
            for (const char* mode : {"SAMPLES", "ANALOG"}) {
                auto c = base;
                const float v = choiceValue(*p, l + "mode", mode);
                if (v >= 0.0f) c.push_back({l + "mode", v});
                contexts.push_back({mode, c});
            }
        } else if (parts[0] == "piano") {
            std::vector<std::pair<juce::String, float>> c{
                {"synth.a.on", 0.0f}, {"synth.b.on", 0.0f}, {"synth.c.on", 0.0f}, {"piano.a.on", 1.0f}};
            if (parts.size() > 2 && units.contains(parts[1]) && parts[2] != "on")
                c.push_back({"piano." + parts[1] + ".on", 1.0f});
            contexts.push_back({"PIANO", c});
        } else {
            contexts.push_back({"ALL", {{"synth.a.on", 1.0f}, {"piano.a.on", 1.0f}}});
        }
        for (const auto& [name, ctx] : contexts) {
            restore();
            for (const auto& [cid, v] : ctx) set(*p, cid, v);
            const float at = p->state().getParameter(id)->getValue();
            const auto base = render(*p);
            const float peak = peakOf(base);
            float worst = 0.0f;
            for (float v : {0.0f, 0.5f, 1.0f}) {
                if (std::abs(v - at) < 0.01f) continue;
                set(*p, id, v);
                const auto moved = render(*p);
                for (std::size_t i = 0; i < moved.size(); ++i) worst = std::max(worst, std::abs(moved[i] - base[i]));
                set(*p, id, at);
            }
            out << id << "\t" << name << "\t" << juce::String(worst / std::max(peak, 1.0e-9f), 6) << "\t"
                << juce::String(peak, 6) << "\n";
        }
        if (++done % 50 == 0) std::printf("%d of %zu\n", done, defaults.size());
    }
    out.flush();
    std::printf("%zu parameters, piano %s\n", defaults.size(), smallest.getFileName().toRawUTF8());
    return 0;
}
