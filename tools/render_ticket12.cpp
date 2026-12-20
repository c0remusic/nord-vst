// Listening renders of analog-port ticket 12: the plugin's processor driven offline at 48 kHz,
// written as stereo 24-bit WAVs into renders/ticket12/ (not committed: renders/ is ignored).
// Panel defaults otherwise; the PIANO section held out of the way (split on, PIANO's zone HI,
// every note below it). Each file prints its peak and flags one over -1 dBFS.
//
// SYNC 1 before / after is not the processor: it is the stage alone (no filter, a plain gate),
// at 2F, on the signed phase the port reads now and on the unsigned one it read before
// c45bc32, the old reading kept here only, then taken to 48 kHz by one resampler for both.
//
//   render_ticket12 <out dir>

#include "../source/plugin/PluginProcessor.h"
#include "../source/synth/sync.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

constexpr double kRate = 48000.0;
constexpr int kBlock = 512;
namespace sy = nordvst::synth;

struct Event {
    double time;  // seconds
    int note;
    bool on;
};

using Params = std::vector<std::pair<const char*, float>>;  // id, value (a list's index)

void setParam(NordVstProcessor& p, const char* id, float value) {
    auto* param = p.state().getParameter(id);
    if (param == nullptr) {
        std::fprintf(stderr, "no parameter %s\n", id);
        std::exit(2);
    }
    // a list takes its index, a knob or switch its 0..1 value
    const bool list = dynamic_cast<juce::AudioParameterChoice*>(param) != nullptr;
    param->setValueNotifyingHost(list ? param->convertTo0to1(value) : value);
}

bool writeWav(const juce::File& file, const juce::AudioBuffer<float>& buffer) {
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream(file.createOutputStream());
    if (stream == nullptr) return false;
    juce::WavAudioFormat wav;
    const auto writer = wav.createWriterFor(
        stream, juce::AudioFormatWriterOptions{}.withSampleRate(kRate).withNumChannels(2).withBitsPerSample(24));
    if (writer == nullptr) return false;
    return writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples());
}

void report(const juce::File& file, const juce::AudioBuffer<float>& buffer, const char* listen) {
    float peak = 0.0f;
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch) peak = std::max(peak, buffer.getMagnitude(ch, 0, buffer.getNumSamples()));
    const double db = peak > 0.0f ? 20.0 * std::log10(double(peak)) : -999.0;
    std::printf("%-22s peak %7.2f dBFS %s  | %s\n", file.getFileName().toRawUTF8(), db, db > -1.0 ? "OVER -1" : "ok     ",
                listen);
}

// The processor from its defaults, `params` set, the events played over `seconds`.
juce::AudioBuffer<float> play(const Params& params, const std::vector<Event>& events, double seconds) {
    auto processor = std::make_unique<NordVstProcessor>();
    setParam(*processor, "split.on", 1.0f);
    setParam(*processor, "piano.zone", 3.0f);  // HI: C5 up, above every note here
    for (const auto& [id, v] : params) setParam(*processor, id, v);
    processor->prepareToPlay(kRate, kBlock);
    const int total = int(seconds * kRate);
    juce::AudioBuffer<float> out(2, total);
    juce::AudioBuffer<float> block(2, kBlock);
    juce::MidiBuffer midi;
    for (int start = 0; start < total; start += kBlock) {
        const int n = std::min(kBlock, total - start);
        midi.clear();
        for (const Event& e : events) {
            const int at = int(e.time * kRate) - start;
            if (at < 0 || at >= n) continue;
            midi.addEvent(e.on ? juce::MidiMessage::noteOn(1, e.note, juce::uint8(100))
                               : juce::MidiMessage::noteOff(1, e.note), at);
        }
        block.setSize(2, n, false, false, true);
        block.clear();
        processor->processBlock(block, midi);
        for (int ch = 0; ch < 2; ++ch) out.copyFrom(ch, start, block, ch, 0, n);
    }
    return out;
}

// C3-E3-G3 held 1.5 s, then C4 alone from 1.7 to 3.0 s.
std::vector<Event> phrase() {
    std::vector<Event> e;
    for (int note : {48, 52, 55}) e.push_back({0.0, note, true}), e.push_back({1.5, note, false});
    e.push_back({1.7, 60, true});
    e.push_back({3.0, 60, false});
    return e;
}

// One line falling C4 G3 E3 C3 then rising E3 G3 C4, each key overlapping the next by 50 ms.
std::vector<Event> line(double t0) {
    std::vector<Event> e;
    const int notes[] = {60, 55, 52, 48, 52, 55, 60};
    for (int i = 0; i < 7; ++i) {
        const double on = t0 + 0.45 * i;
        e.push_back({on, notes[i], true});
        e.push_back({on + (i == 6 ? 0.8 : 0.5), notes[i], false});
    }
    return e;
}

// sync.h's helper before 7d63c5a folded it into Sync1Setup (fw_sync1.rs helper 0x1251D4):
// xo^2 - w^3 k, w = 1 - min(1, |x| r7).
template <class T>
T oldSyncHelper(T p, T r7, T k) {
    const T xo = sy::signedPhase(p + 0.5f);
    return xo * xo - sy::cube(p, r7, k);
}

// SYNC 1 before c45bc32: the slave phase t h, the phase read unsigned (the old fw_sync1.rs
// reading); otherwise the port's Sync1Setup.
template <class T>
struct OldSync1Setup : sy::Sync1Setup<T> {
    using sy::Sync1Setup<T>::Sync1Setup;
    T raw(T t, T) const {
        const T p = t * this->h;
        const T d = oldSyncHelper(p, this->r7, this->k1) - oldSyncHelper(p + 0.5f, this->r7, this->k1b);
        return (0.5f - 0.5f * sy::sinePoly(2.0f * sy::signedPhase(t))) * d;
    }
};

// The stage alone at 2F, gated (5 ms ramps), the phrase's notes summed, then to 48 kHz.
template <class Stage>
juce::AudioBuffer<float> stageAlone(double seconds) {
    const double rate2F = 2.0 * nordvst::fx::sharc::kFirmwareRateHz;
    const int n2F = int(seconds * rate2F) / 4 * 4;
    std::vector<float> mix(std::size_t(n2F), 0.0f);
    for (const Event& on : phrase()) {
        if (!on.on) continue;
        double off = seconds;
        for (const Event& e : phrase())
            if (!e.on && e.note == on.note && e.time > on.time) off = std::min(off, e.time);
        Stage st;
        const float dt = float(440.0 * std::exp2((on.note - 69) / 12.0) / rate2F);
        float y[4];
        for (int i = int(on.time * rate2F) / 4 * 4; i + 4 <= n2F && i < int((off + 0.005) * rate2F); i += 4) {
            st.process(y, dt, 0.5f);
            for (int k = 0; k < 4; ++k) {
                const double t = (i + k) / rate2F;
                const double gate = std::clamp(std::min(t - on.time, off - t) / 0.005, 0.0, 1.0);
                mix[std::size_t(i + k)] += float(0.25 * gate) * y[k];
            }
        }
    }
    const int total = int(seconds * kRate);
    juce::AudioBuffer<float> out(2, total);
    juce::WindowedSincInterpolator resampler;
    resampler.process(rate2F / kRate, mix.data(), out.getWritePointer(0), total);
    out.copyFrom(1, 0, out, 0, 0, total);
    return out;
}

}  // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI juce;
    const juce::File dir(argc > 1 ? juce::String(argv[1]) : juce::File::getCurrentWorkingDirectory().getFullPathName());
    dir.createDirectory();
    const auto save = [&](const char* name, const juce::AudioBuffer<float>& b, const char* listen) {
        const juce::File f = dir.getChildFile(name);
        if (!writeWav(f, b)) {
            std::fprintf(stderr, "cannot write %s\n", f.getFullPathName().toRawUTF8());
            std::exit(1);
        }
        report(f, b, listen);
    };
    // ANALOG, the wave by (type, category, wave): SUPER is category 6, SYNC 2, SHAPE 3, MISC 7;
    // FM A is type 2, category 0, wave 1
    const auto analog = [](float type, float cat, float wave, Params more = {}) {
        Params p = {{"synth.mode", 1.0f}, {"synth.osc.type", type}, {"synth.osc.cat", cat}, {"synth.osc.wave", wave}};
        p.insert(p.end(), more.begin(), more.end());
        return p;
    };
    const char* superListen[] = {"SUPER 0 as before ticket 12 (the reference)",
                                 "UNISON 1: a slight widening, the ladder's first step",
                                 "UNISON 2: thicker, a wider detune than 1",
                                 "UNISON 3: the widest detune of the three"};
    for (int u = 0; u < 4; ++u) {
        const std::string name = "super0_unison" + std::to_string(u) + ".wav";
        save(name.c_str(), play(analog(0, 6, 0, {{"synth.unison", float(u)}}), phrase(), 3.5), superListen[u]);
    }
    save("sync1_before.wav", stageAlone<sy::HighPassT<float, sy::SetupStageT<float, OldSync1Setup<float>>>>(3.5),
         "SYNC 1 stage alone, the old unsigned reading of the second half of each cycle");
    save("sync1_after.wav", stageAlone<sy::Sync1T<float>>(3.5),
         "SYNC 1 stage alone, the firmware's signed reading: compare the timbre with before");
    save("shape0_unison3.wav", play(analog(0, 3, 0, {{"synth.unison", 3.0f}}), phrase(), 3.5),
         "SHAPE 0 (triangle) at UNISON 3: four detuned oscillators, chorus-like beating");
    save("misc2_unison3.wav", play(analog(0, 7, 2, {{"synth.unison", 3.0f}}), phrase(), 3.5),
         "MISC 2 (bell) at UNISON 3: two lanes, each its own modulator; beating between them");
    save("fm_a_unison3.wav", play(analog(2, 0, 1, {{"synth.unison", 3.0f}}), phrase(), 3.5),
         "FM A at UNISON 3: both lanes and passes, detuned; compare with the plain FM sound");
    {
        auto glide40 = play(analog(0, 6, 0, {{"synth.voice", 1.0f}, {"synth.glide", 40.0f / 127.0f}}), line(0.1), 4.0);
        auto glide64 = play(analog(0, 6, 0, {{"synth.voice", 1.0f}, {"synth.glide", 64.0f / 127.0f}}), line(0.1), 4.0);
        juce::AudioBuffer<float> both(2, glide40.getNumSamples() + glide64.getNumSamples());
        for (int ch = 0; ch < 2; ++ch) {
            both.copyFrom(ch, 0, glide40, ch, 0, glide40.getNumSamples());
            both.copyFrom(ch, glide40.getNumSamples(), glide64, ch, 0, glide64.getNumSamples());
        }
        save("mono_glide.wav", both,
             "MONO, GLIDE 40 for 4 s then 64: one voice slides between keys, slower at 64 (unit ASSUMED)");
    }
    save("legato.wav", play(analog(0, 6, 0, {{"synth.voice", 2.0f}}), line(0.1), 4.0),
         "LEGATO: overlapping keys change pitch without restarting the envelopes");
    const std::vector<Event> held = {{0.1, 57, true}, {3.4, 57, false}};
    save("vibrato_on.wav", play(analog(0, 6, 0, {{"synth.vibrato", 1.0f}}), held, 4.0),
         "VIBRATO ON: pitch wobble from the start, RATE and AMOUNT at their defaults");
    save("vibrato_dly.wav", play(analog(0, 6, 0, {{"synth.vibrato", 3.0f}}), held, 4.0),
         "VIBRATO DLY: no wobble for the delay (0.7 s default), then it ramps in");
    save("samples_default.wav", play({{"synth.mode", 0.0f}}, phrase(), 3.5),
         "SAMPLES, the default instrument and panel: the filter and envelope as they open");
    save("samples_open.wav", play({{"synth.mode", 0.0f}, {"synth.filter.freq", 1.0f}, {"synth.attack", 0.0f}}, phrase(), 3.5),
         "SAMPLES, filter open and attack short: the sample's own sound");
    return 0;
}
