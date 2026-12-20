// The Master Clock (patch-nav ticket 21), through the real processor and a host that says what it is
// told to: where the tempo comes from, and what follows it. Needs content/samples, as panel_audio.
//
// DELAY's time is read off the sound: the same note with DRY WET at 0 (the dry alone) and at its top
// (the echoes alone, FEEDBACK 0), and the samples between their two onsets.

#include "panel_defaults.h"

#include "../source/fx/delay.h"
#include "../source/plugin/PluginProcessor.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace law = nordvst::fx::delay_law;

constexpr double kRate = 48000.0;
constexpr int kFrames = 512;

int failures = 0;

void check(bool ok, const std::string& what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

// A host: no position at all, or one with or without a tempo.
struct Host : juce::AudioPlayHead {
    bool silent = false;            // getPosition() gives nothing
    std::optional<double> bpm, beats;   // a position, and it plays
    juce::Optional<PositionInfo> getPosition() const override {
        if (silent) return {};
        PositionInfo info;
        if (bpm) info.setBpm(*bpm);
        if (beats) info.setPpqPosition(*beats), info.setIsPlaying(true);
        return info;
    }
};

using Settings = std::vector<std::pair<const char*, float>>;   // raw values: a list's index, a toggle's 0 or 1

void set(NordVstProcessor& p, const Settings& settings) {
    for (const auto& [id, raw] : settings) {
        auto* param = p.state().getParameter(id);
        check(param != nullptr, std::string("the parameter ") + id);
        if (param != nullptr) param->setValueNotifyingHost(param->convertTo0to1(raw));
    }
}

// The left channel over `blocks` blocks of one note on SYNTH A (ANALOG, a fast attack, held). `before` runs
// ahead of each block.
std::vector<float> render(const Settings& settings, Host* host, int blocks, int noteBlock = 0,
                          const std::function<void(int)>& before = {}) {
    const auto p = std::make_unique<NordVstProcessor>();
    panelDefaults(*p);
    set(*p, {{"synth.a.mode", 1.0f}, {"synth.a.attack", 0.0f}, {"synth.a.decay", 1.0f}, {"synth.a.filter.freq", 1.0f},
             {"synth.a.delay.on", 1.0f}, {"synth.a.delay.feedback", 0.0f}});
    set(*p, settings);
    p->setPlayHead(host);
    p->prepareToPlay(kRate, kFrames);
    std::vector<float> out;
    juce::AudioBuffer<float> buffer(2, kFrames);
    for (int b = 0; b < blocks; ++b) {
        if (before) before(b);
        juce::MidiBuffer midi;
        if (b == noteBlock) midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
        p->processBlock(buffer, midi);
        out.insert(out.end(), buffer.getReadPointer(0), buffer.getReadPointer(0) + kFrames);
    }
    p->setPlayHead(nullptr);
    return out;
}

// The first sample past a hundredth of the loudest; -1 in silence.
int onset(const std::vector<float>& x) {
    float peak = 0.0f;
    for (const float v : x) peak = std::max(peak, std::abs(v));
    for (std::size_t i = 0; i < x.size() && peak > 1.0e-4f; ++i)
        if (std::abs(x[i]) > 0.01f * peak) return int(i);
    return -1;
}

// The samples from the note to its first echo.
int echo(Settings settings, Host* host, int noteBlock = 0, const std::function<void(int)>& before = {}) {
    settings.push_back({"synth.a.delay.mix", 0.0f});
    const int dry = onset(render(settings, host, 120 + noteBlock, noteBlock, before));
    settings.back().second = 1.0f;
    const int wet = onset(render(settings, host, 120 + noteBlock, noteBlock, before));
    return dry < 0 || wet < 0 ? -1 : wet - dry;
}

// A tap word's samples at the host rate.
double samplesOf(float word) { return (double(word) + double(law::kEchoLatency)) * kRate / nordvst::fx::sharc::kFirmwareRateHz; }

bool near(int samples, double expected) { return samples > 0 && std::abs(double(samples) - expected) < 4.0; }

}  // namespace

int main() {
    const juce::ScopedJuceInitialiser_GUI juce;
    std::printf("the Master Clock\n");

    constexpr int kQuarter = 34 * 128, kEighthDotted = 41 * 128;   // TEMPO on 1/4 and on 1/8D
    check(std::string(law::kDivisionNames[law::division(kQuarter)]) == "1/4"
              && std::string(law::kDivisionNames[law::division(kEighthDotted)]) == "1/8D",
          "the two divisions measured here are 1/4 and 1/8D");
    const auto at = [](int v) { return float(v) / float(law::kMaxRate); };
    const auto with = [&](int v, float clock, float tempo) {
        return Settings{{"synth.a.delay.tempo", at(v)}, {"synth.a.delay.mstclk", clock}, {"clock.tempo", tempo - 30.0f}};
    };
    const auto shown = [](const char* what, int samples) { std::printf("  %s: %.1f ms\n", what, samples * 1000.0 / kRate); };

    // the program's tempo, when the host has none to give
    const int own = echo(with(kQuarter, 1.0f, 100.0f), nullptr);
    shown("1/4 at the program's 100 bpm", own);
    check(near(own, samplesOf(law::syncWord(kQuarter, 100.0))) && std::abs(own - 0.6 * kRate) < 8.0,
          "no play head: the program's tempo, a quarter note of 600 ms");
    Host host;
    check(echo(with(kQuarter, 1.0f, 100.0f), &host) == own, "a play head that gives no tempo: the program's");
    host.silent = true;
    check(echo(with(kQuarter, 1.0f, 100.0f), &host) == own, "a play head that gives no position: the program's");
    host.silent = false;
    host.bpm = 0.0;
    check(echo(with(kQuarter, 1.0f, 100.0f), &host) == own, "a tempo of 0: the program's");

    // the host's
    host.bpm = 125.5;
    const int hosts = echo(with(kQuarter, 1.0f, 100.0f), &host);
    shown("1/4 at the host's 125.5 bpm", hosts);
    check(near(hosts, samplesOf(law::syncWord(kQuarter, 125.5))), "the host's tempo takes over the program's, its fraction kept");
    check(near(echo(with(kEighthDotted, 1.0f, 100.0f), &host), samplesOf(law::syncWord(kEighthDotted, 125.5))), "TEMPO picks the division");

    // MST CLK off: the free time, whatever the tempo
    const int freeAtHost = echo(with(kQuarter, 0.0f, 100.0f), &host), freeAlone = echo(with(kQuarter, 0.0f, 100.0f), nullptr);
    shown("MST CLK off", freeAlone);
    check(near(freeAlone, samplesOf(law::word(kQuarter))) && freeAtHost == freeAlone, "MST CLK off: TEMPO in ms, the host's tempo not heard");

    // the host changes its tempo: the next note's echo follows the new one
    const int changed = echo(with(kQuarter, 1.0f, 100.0f), &host, 20, [&](int b) { host.bpm = b < 10 ? 90.0 : 140.0; });
    shown("1/4 once the host went from 90 to 140 bpm", changed);
    check(near(changed, samplesOf(law::syncWord(kQuarter, 140.0))), "a host that changes its tempo moves the delay");

    // the arpeggiator: RATE on 1/4, each step a click (no sustain): the samples they start at
    using Position = std::function<std::optional<double>(int, double)>;   // the host's, of block b that would play on at `on`
    const auto heard = [&](Settings settings, Host* h, double from, double bpm, const Position& where = {}) {
        settings.insert(settings.end(), {{"synth.a.delay.on", 0.0f}, {"clock.tempo", 100.0f - 30.0f}});
        // their slopes: a filter that closes leaves a slow swing, which is not a start
        auto x = render(settings, h, 300, 0, [&](int b) {
            if (h == nullptr) return;
            const double on = from + b * kFrames * bpm / 60.0 / kRate;
            h->bpm = bpm, h->beats = where ? where(b, on) : on;
        });
        for (std::size_t i = x.size() - 1; i > 0; --i) x[i] -= x[i - 1];
        float peak = 0.0f;
        for (const float v : x) peak = std::max(peak, std::abs(v));
        std::vector<int> at;
        int quiet = 2000;
        for (std::size_t i = 0; i < x.size(); ++i) {
            const bool loud = std::abs(x[i]) > 0.05f * peak;
            if (loud && quiet >= 2000) at.push_back(int(i));
            quiet = loud ? 0 : quiet + 1;
        }
        std::printf("  clicks:");
        for (const int i : at) std::printf(" %d", i);
        std::printf("\n");
        return at;
    };
    const auto clicks = [&](float clock, Host* h, double from, double bpm, const Position& where = {}) {
        return heard({{"synth.a.arp.run", 1.0f}, {"synth.a.arp.rate", 30.0f / 127.0f}, {"synth.a.arp.mstclk", clock},
                      {"synth.a.decay", 0.0f}, {"synth.a.release", 0.0f}},
                     h, from, bpm, where);
    };
    const auto apart = [](const std::vector<int>& at, double samples) {
        bool even = at.size() >= 4;
        for (std::size_t i = 1; i < at.size(); ++i) even = even && std::abs(double(at[i] - at[i - 1]) - samples) < 80.0;
        return even;
    };
    const auto program = clicks(1.0f, nullptr, 0.0, 0.0);
    check(apart(program, 60.0 / 100.0 * kRate), "ARP MST CLK, no host: a step a quarter note at the program's tempo");
    const auto played = clicks(1.0f, &host, 2.5, 120.0);
    check(apart(played, 24000.0) && std::abs(played[0] - 12000) < 600, "the host plays from 2.5: its quarter notes, the first at 3");
    const auto stopped = clicks(1.0f, &host, 2.5, 120.0, [](int b, double on) { return b < 100 ? std::optional(on) : std::nullopt; });
    check(apart(stopped, 24000.0) && stopped.size() == played.size() && std::abs(stopped.back() - played.back()) < 100,
          "the host stops: the steps go on as they were");
    // from sample 58368, between two notes, it goes on from 8.26, steps of 1/16 at 60 bpm: the one of 8.25 at once (the end of
    // the one before is as near, and comes first in the grid), then 8.5
    const auto moved = heard({{"synth.a.arp.run", 1.0f}, {"synth.a.arp.rate", 90.0f / 127.0f}, {"synth.a.arp.mstclk", 1.0f},
                              {"synth.a.decay", 0.0f}, {"synth.a.release", 0.0f}},
                             &host, 2.5, 60.0, [](int b, double on) { return std::optional(b < 114 ? on : on - 2.5 - 114 * kFrames / 48000.0 + 8.26); });
    const auto clickAt = [&](int sample) { return std::any_of(moved.begin(), moved.end(), [&](int i) { return std::abs(i - sample) < 400; }); };
    check(clickAt(48000) && clickAt(58368) && clickAt(58368 + 11520), "the host jumps: the step it lands on, then its own next");
    const auto free = clicks(0.0f, &host, 2.5, 120.0);
    check(!apart(free, 24000.0) && !apart(free, 28800.0), "MST CLK off: neither tempo");

    // Keyboard Sync: the first key restarts the clock, and the arpeggio at it; not under a host that plays
    const auto keyed = [&](float sync, Host* h, int noteBlock, float kbSync = 0.0f) {
        const auto x = render({{"synth.a.delay.on", 0.0f}, {"clock.tempo", 100.0f - 30.0f}, {"clock.kbs", sync}, {"synth.a.arp.kbsync", kbSync}, {"synth.a.arp.run", 1.0f},
                               {"synth.a.arp.rate", 30.0f / 127.0f}, {"synth.a.arp.mstclk", 1.0f}, {"synth.a.decay", 0.0f}, {"synth.a.release", 0.0f}},
                              h, 200, noteBlock, [&](int b) { if (h) h->bpm = 120.0, h->beats = 2.5 + b * kFrames * 2.0 / kRate; });
        return onset(x) - noteBlock * kFrames;
    };
    // at 100 bpm a quarter note is 28800 samples: block 40 is at 20480, so the next one is 8320 on
    constexpr int kKey = 40;
    check(std::abs(keyed(0.0f, nullptr, kKey) - 8320) < 600, "KBS Off: the arpeggio waits for the clock's quarter note");
    check(std::abs(keyed(2.0f, nullptr, kKey)) < 600, "KBS On: the key is the first quarter note");
    check(std::abs(keyed(1.0f, nullptr, kKey) - 8320) < 600 && std::abs(keyed(1.0f, nullptr, 60)) < 600,
          "KBS Soft: before a quarter note has run it waits, after one the key is the first");
    check(keyed(2.0f, &host, kKey) == keyed(0.0f, &host, kKey), "KBS On under a host that plays: the host's quarter notes");

    // whose keys count: a layer's with ARP, LFO or MOD 1 on MST CLK, from the first down to the last up
    const auto beatAfter = [&](const Settings& settings, std::initializer_list<std::pair<int, juce::MidiMessage>> keys, bool bypassed = false) {
        const auto p = std::make_unique<NordVstProcessor>();
        set(*p, {{"synth.a.mode", 1.0f}, {"synth.b.mode", 1.0f}, {"clock.kbs", 2.0f}});   // On, at 120 bpm
        set(*p, settings);
        p->prepareToPlay(kRate, kFrames);
        juce::AudioBuffer<float> buffer(2, kFrames);
        for (int b = 0; b < 150; ++b) {   // 76800 samples: beat 3 of a clock nobody restarts
            juce::MidiBuffer midi;
            for (const auto& [at, key] : keys)
                if (at == b) midi.addEvent(key, 0);
            if (bypassed) p->processBlockBypassed(buffer, midi);
            else p->processBlock(buffer, midi);
        }
        return p->clockBeat();
    };
    const auto on = juce::MidiMessage::noteOn(1, 60, 1.0f), other = juce::MidiMessage::noteOn(1, 64, 1.0f), off = juce::MidiMessage::noteOff(1, 60);
    check(beatAfter({}, {{120, on}}) == 3, "no MST CLK: a key restarts nothing");
    check(beatAfter({{"synth.a.delay.on", 1.0f}, {"synth.a.delay.mstclk", 1.0f}}, {{120, on}}) == 3, "nor with DELAY's alone");
    check(beatAfter({{"synth.a.arp.mstclk", 1.0f}}, {{120, on}}) == 0, "ARP's: it restarts the clock");
    check(beatAfter({}, {}, true) == 3 && beatAfter({{"synth.a.arp.mstclk", 1.0f}}, {{120, on}}, true) == 0,
          "the host's bypass: the clock goes on, and a key restarts it");
    check(beatAfter({{"synth.a.lfo.mstclk", 1.0f}}, {{120, on}}) == 0, "the LFO's");
    const Settings mod{{"synth.a.mod1.mstclk", 1.0f}, {"synth.a.mod1.type", 1.0f}};
    check(beatAfter(mod, {{120, on}}) == 3, "MOD 1's, MOD 1 off: not");
    auto lit = mod;
    lit.push_back({"synth.a.mod1.on", 1.0f});
    check(beatAfter(lit, {{120, on}}) == 0, "MOD 1's, TREM on");
    lit[1].second = 2.0f;
    check(beatAfter(lit, {{120, on}}) == 3, "RM, which does not read the clock: not");
    check(beatAfter({{"synth.b.on", 1.0f}, {"synth.a.on", 0.0f}, {"synth.a.arp.mstclk", 1.0f}}, {{120, on}}) == 3, "another layer's key: not");
    check(beatAfter({{"synth.a.arp.mstclk", 1.0f}}, {{0, on}, {120, other}}) == 3, "a second key with the first down: not");
    check(beatAfter({{"synth.a.arp.mstclk", 1.0f}}, {{0, on}, {60, off}, {120, other}}) == 0, "one after every key went up");
    const Settings soft{{"clock.kbs", 1.0f}, {"synth.a.arp.mstclk", 1.0f}};
    check(beatAfter(soft, {{0, on}, {60, off}, {120, other}}) == 0, "KBS Soft, more than a quarter note after the last key up");
    auto held = soft;
    held.push_back({"synth.kb.hold", 1.0f});
    check(beatAfter(held, {{0, on}, {60, off}, {120, other}}) == 3, "a key KB HOLD keeps is down until the next one frees it");
    for (const float sync : {0.0f, 1.0f})
        check(std::abs(keyed(0.0f, nullptr, kKey, sync) - 8320) < 600 && std::abs(keyed(2.0f, nullptr, kKey, sync)) < 600,
              "the arpeggio's first step is the Master Clock's, KB SYNC " + std::string(sync > 0.5f ? "on" : "off"));

    // PANIC: the arpeggio's step stops there, the clock does not; then the next key is a first one
    const auto panicked = [&](float sync, int panicAt, std::initializer_list<std::pair<int, juce::MidiMessage>> keys, int blocks) {
        const auto p = std::make_unique<NordVstProcessor>();
        set(*p, {{"synth.a.mode", 1.0f}, {"synth.a.attack", 0.0f}, {"synth.a.filter.freq", 1.0f}, {"synth.a.delay.on", 0.0f}, {"clock.kbs", sync},
                 {"synth.a.arp.run", 1.0f}, {"synth.a.arp.rate", 30.0f / 127.0f}, {"synth.a.arp.mstclk", 1.0f}});
        p->prepareToPlay(kRate, kFrames);
        std::vector<float> out;
        juce::AudioBuffer<float> buffer(2, kFrames);
        for (int b = 0; b < blocks; ++b) {
            if (b == panicAt) set(*p, {{"plugin.panic", 1.0f}});
            juce::MidiBuffer midi;
            for (const auto& [at, key] : keys)
                if (at == b) midi.addEvent(key, 0);
            p->processBlock(buffer, midi);
            out.insert(out.end(), buffer.getReadPointer(0), buffer.getReadPointer(0) + kFrames);
        }
        return std::pair{out, p->clockBeat()};
    };
    const auto loudest = [](const std::vector<float>& x, int from, int to) {
        float peak = 0.0f;
        for (int i = from; i < to; ++i) peak = std::max(peak, std::abs(x[std::size_t(i)]));
        return peak;
    };
    // at 120 bpm a quarter note is 24000 samples: block 100 (51200) is in the third step's note, which starts at 48000
    const auto quiet = panicked(0.0f, 100, {{0, on}, {120, other}}, 150);
    check(loudest(quiet.first, 48000, 51200) > 0.01f && loudest(quiet.first, 51200, 72000 - 400) == 0.0f, "PANIC stops the sounding step, and no other comes");
    check(loudest(quiet.first, 72000, 74000) > 0.01f && quiet.second == 3, "the clock runs on: the next key's step is on its quarter note");
    const auto again = panicked(2.0f, 100, {{0, on}, {120, other}}, 150);
    check(loudest(again.first, 120 * kFrames, 122 * kFrames) > 0.01f && again.second == 0, "KBS On: the key after PANIC is a first one, and restarts it");

    // the wheel and the pedal, inside a block, beside the host's position
    const auto performed = [&](std::initializer_list<std::pair<int, juce::MidiMessage>> events, float switches, bool clicks = false) {
        const auto p = std::make_unique<NordVstProcessor>();
        set(*p, {{"synth.a.mode", 1.0f}, {"synth.a.attack", 0.0f}, {"synth.a.filter.freq", 1.0f}, {"synth.a.arp.run", 1.0f}, {"synth.a.arp.rate", 30.0f / 127.0f},
                 {"synth.a.arp.mstclk", 1.0f}, {"synth.a.mod1.on", 1.0f}, {"synth.a.mod1.type", 1.0f}, {"synth.a.mod1.mstclk", 1.0f}, {"synth.a.mod1.amount", 1.0f},
                 {"synth.a.pedal.pstick", switches}, {"synth.a.pedal.sustped", switches}});
        if (clicks) set(*p, {{"synth.a.decay", 0.0f}, {"synth.a.release", 0.0f}, {"synth.a.mod1.on", 0.0f}, {"synth.a.delay.on", 0.0f}});
        p->setPlayHead(&host);
        p->prepareToPlay(kRate, kFrames);
        std::vector<float> out;
        juce::AudioBuffer<float> buffer(2, kFrames);
        for (int b = 0; b < 150; ++b) {
            host.bpm = 120.0, host.beats = 2.5 + b * kFrames * 2.0 / kRate;
            juce::MidiBuffer midi;
            if (b == 0) midi.addEvent(on, 0);
            if (b == 30)   // in the step of beat 3, which starts at 12000
                for (const auto& [at, event] : events) midi.addEvent(event, at);
            p->processBlock(buffer, midi);
            out.insert(out.end(), buffer.getReadPointer(0), buffer.getReadPointer(0) + kFrames);
        }
        p->setPlayHead(nullptr);
        return out;
    };
    const std::initializer_list<std::pair<int, juce::MidiMessage>> moves{{100, juce::MidiMessage::controllerEvent(1, 64, 127)}, {300, juce::MidiMessage::pitchWheel(1, 16383)}};
    const auto plain = performed({}, 0.0f);
    check(loudest(plain, 12000, 20000) > 0.01f && performed(moves, 0.0f) == plain, "the wheel and the pedal, switches off: the clock's steps and TREM the same, sample for sample");
    const auto still = performed({}, 1.0f), bent = performed(moves, 1.0f);
    const auto parted = std::mismatch(still.begin(), still.end(), bent.begin()).first - still.begin();
    check(parted >= 30 * kFrames + 300 && parted < 31 * kFrames + 300, "PSTICK on: the bend is heard from the wheel's sample on: " + std::to_string(parted - 30 * kFrames));
    const auto steps = [&](const std::vector<float>& x) {   // a click on each beat, silence before it
        return std::ranges::all_of(std::array{12000, 36000, 60000}, [&](int beat) {
            return loudest(x, beat - 4000, beat - 400) < 1.0e-3f && loudest(x, beat, beat + 2000) > 0.01f;
        });
    };
    check(steps(performed({}, 1.0f, true)) && steps(performed({{300, juce::MidiMessage::pitchWheel(1, 16383)}}, 1.0f, true)),
          "and the steps stay on the host's beats");

    // the LFO: a SQUARE of 1/4 that opens the closed filter for the first half of each quarter note
    const auto opened = [&](float clock, double from) {
        return heard({{"synth.a.lfo.mstclk", clock}, {"synth.a.lfo.rate", 64.0f / 127.0f}, {"synth.a.lfo.wave", 3.0f},
                      {"synth.a.lfo.dest", 3.0f}, {"synth.a.lfo.amount", 1.0f}, {"synth.a.filter.freq", 0.0f}, {"synth.a.filter.env", 0.0f}},
                     &host, from, 120.0);
    };
    // after the note's own start, at 2.25: each quarter note from 3
    const auto onQuarters = [](const std::vector<int>& at) {
        bool on = at.size() >= 5;
        for (std::size_t i = 1; i < at.size(); ++i) on = on && std::abs(at[i] - (int(i) * 24000 - 6000)) < 900;
        return on;
    };
    check(onQuarters(opened(1.0f, 2.25)), "LFO MST CLK on 1/4, the host from 2.25: its cycle starts on each quarter note");
    check(!onQuarters(opened(0.0f, 2.25)), "LFO MST CLK off: its own rate");

    // MOD 1: a hard TREM of 1/4 closes for half of each quarter note
    const auto trem = [&](float clock) {
        return heard({{"synth.a.mod1.on", 1.0f}, {"synth.a.mod1.type", 1.0f}, {"synth.a.mod1.variation", 1.0f},
                      {"synth.a.mod1.rate", 73.0f / 127.0f}, {"synth.a.mod1.amount", 1.0f}, {"synth.a.mod1.mstclk", clock}},
                     &host, 2.25, 120.0);
    };
    check(onQuarters(trem(1.0f)), "MOD 1 MST CLK on 1/4: TREM opens once a quarter note of the host's");
    check(!onQuarters(trem(0.0f)), "MOD 1 MST CLK off: its own rate");

    // a host that prepares again (a new block size, a project read back) starts the clock anew, the transport
    // stopped: over the next two quarter notes the same TREM still opens and closes
    const auto againAfter = [&](int blocksBefore) {
        const auto p = std::make_unique<NordVstProcessor>();
        set(*p, {{"synth.a.mode", 1.0f}, {"synth.a.attack", 0.0f}, {"synth.a.decay", 1.0f}, {"synth.a.filter.freq", 1.0f},
                 {"synth.a.mod1.on", 1.0f}, {"synth.a.mod1.type", 1.0f}, {"synth.a.mod1.variation", 1.0f},
                 {"synth.a.mod1.rate", 73.0f / 127.0f}, {"synth.a.mod1.amount", 1.0f}, {"synth.a.mod1.mstclk", 1.0f}});
        p->prepareToPlay(kRate, kFrames);
        juce::AudioBuffer<float> buffer(2, kFrames);
        juce::MidiBuffer midi;
        for (int b = 0; b < blocksBefore; ++b) p->processBlock(buffer, midi);
        p->prepareToPlay(kRate, kFrames);
        std::vector<float> out;
        for (int b = 0; b < 120; ++b) {
            if (b == 0) midi.addEvent(on, 0);
            p->processBlock(buffer, midi);
            midi.clear();
            out.insert(out.end(), buffer.getReadPointer(0), buffer.getReadPointer(0) + kFrames);
        }
        float low = 1.0f, high = 0.0f;
        for (int from = 6000; from + 2000 <= 54000; from += 2000) {
            const float level = loudest(out, from, from + 2000);
            low = std::min(low, level), high = std::max(high, level);
        }
        return high > 0.01f && low < 0.5f * high;
    };
    check(againAfter(0), "MOD 1 MST CLK, prepared: TREM opens and closes");
    check(againAfter(400), "and prepared again after four seconds");

    std::printf("%s\n", failures == 0 ? "PASS" : "FAILED");
    return failures == 0 ? 0 : 1;
}
