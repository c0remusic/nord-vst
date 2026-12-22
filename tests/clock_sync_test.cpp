// What follows the Master Clock's position (patch-nav ticket 21), block by block under a host that
// starts, stops, loops, jumps and changes its tempo: fx/master_clock.h and, on it, the arpeggiator
// (synth/arp.h), the LFO (synth/lfo.h) and MOD 1 (fx/mod1.h). Framework-free.
//
// The arpeggiator: one key held and one note a step, so each note-on must fall where the host's own
// position, known at every sample here, crosses a step of RATE's subdivision, once each.
//
// Seen red through its own bad runs: a clock that hides the jumps, and one that takes the host's
// position as it comes at every block.

#include "fx/master_clock.h"
#include "fx/mod1.h"
#include "golden/clock_reset_arm.h"
#include "golden/clock_sync_arm.h"
#include "synth/arp.h"
#include "synth/lfo.h"

#include <cmath>
#include <cstdio>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace fx = nordvst::fx;
namespace law = nordvst::fx::clock_law;
namespace s = nordvst::synth;

constexpr int kRate = 48000;
constexpr int kTick = 33;   // host samples between two calls of the player, and the rounding
constexpr double kStepBeats[law::kArpDivisions] = {2.0, 4.0 / 3.0, 1.0, 2.0 / 3.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125};

int failures = 0;

void check(bool ok, const std::string& what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

enum class Bad { none, hidden, raw };

// A byte of RATE inside subdivision `d`.
int rateOf(int d) {
    for (int v = 0; v < 128; ++v)
        if (law::division(v, law::kArpDivisions) == d) return v + 3;
    return -1;
}

struct Rig {
    fx::MasterClock clock{double(kRate)};
    s::Arpeggiator arp;
    Bad bad;
    long done = 0;
    double host = 0.0;        // the host's true position
    std::vector<long> ons;    // the note-ons' samples
    std::vector<long> steps;  // the samples the host's position crosses a step at, or lands on one
    double step;

    Rig(int division, Bad b = Bad::none) : bad(b), step(kStepBeats[division]) {
        arp.prepare(kRate);
        arp.set({.run = true, .rate = rateOf(division), .clock = true}, [](int) {}, [] {});
        arp.keyDown(60, 100, [](int, int) {}, [](int) {});
    }

    void play(int frames, std::optional<double> bpm, std::optional<double> beats, double programBpm = 120.0) {
        clock.block(bpm, beats, programBpm, frames);
        if (bad == Bad::hidden) clock.jumped = false;
        if (bad == Bad::raw && beats)
            arp.setClock(*beats, *bpm / 60.0 / kRate, clock.jumped);
        else
            arp.setClock(clock.beats, clock.perFrame, clock.jumped);
        clock.jumped = false;
        arp.run(frames, [&](int offset, int, int, unsigned) { ons.push_back(done + offset); }, [](int, int) {});
        done += frames;
    }

    // The host plays `frames` from `from` (or on from where it is), `bpm` a sample, `said` the tempo it
    // gives (its own at the block's start).
    void playing(int frames, int block, double bpm, std::optional<double> from = {}) {
        if (from) {
            host = *from;
            if (!steps.empty() && steps.back() == done) steps.pop_back();   // it left before that one
            if (std::abs(host / step - std::round(host / step)) < 1.0e-9) steps.push_back(done);
        }
        for (int at = 0; at < frames; at += block) play2(std::min(block, frames - at), bpm, bpm);
    }
    // One block whose tempo goes from `first` to `then` at its middle: the host gives the first.
    void play2(int frames, double first, double then) {
        const double start = host;
        for (int i = 0; i < frames; ++i) {
            const double next = host + (i < frames / 2 ? first : then) / 60.0 / kRate;
            if (std::floor(next / step + 1.0e-9) > std::floor(host / step + 1.0e-9)) steps.push_back(done + i + 1);
            host = next;
        }
        play(frames, first, start);
    }

    // Every step played once, at its sample or the next call after it, `slack` samples more.
    bool onSteps(int slack = 0) const {
        if (ons.size() != steps.size() || ons.empty()) return false;
        for (std::size_t i = 0; i < ons.size(); ++i)
            if (ons[i] < steps[i] - 1 - slack || ons[i] > steps[i] + kTick + slack) return false;
        return true;
    }
    std::string counts() const { return " (" + std::to_string(ons.size()) + " of " + std::to_string(steps.size()) + " steps)"; }
};

void arpeggiator() {
    std::printf("the arpeggiator\n");
    // no host: each subdivision at the program's tempo
    for (int d = 0; d < law::kArpDivisions; ++d) {
        Rig r(d);
        for (int b = 0; b < 1200; ++b) r.play(512, {}, {}, 137.0);
        const double apart = kStepBeats[d] * 60.0 / 137.0 * kRate;
        bool even = r.ons.size() > 8;
        for (std::size_t i = 1; i < r.ons.size(); ++i)
            even = even && std::abs(double(r.ons[i] - r.ons[0]) - double(i) * apart) < kTick;
        check(even, std::string("no host: ") + law::kArpNames[d] + " at the program's 137 bpm, " + std::to_string(r.ons.size()) + " steps");
    }

    // the host plays from its start: the first step on the first sample
    const auto started = [](Bad bad) {
        Rig r(6, bad);
        r.playing(200000, 512, 97.3, 0.0);
        return r;
    };
    const Rig start = started(Bad::none);
    check(start.onSteps() && start.ons[0] <= kTick, "the host starts at 0: every 1/16 of it, the first included" + start.counts());

    // it stops: the arpeggio goes on as it was; it starts again elsewhere: on its grid there
    {
        Rig r(4);
        r.playing(150000, 480, 120.0, 0.0);
        const std::size_t before = r.ons.size();
        for (int b = 0; b < 300; ++b) r.play(480, 120.0, {});
        bool even = r.ons.size() > before + 8;
        for (std::size_t i = before; i < r.ons.size(); ++i) even = even && std::abs(double(r.ons[i] - r.ons[i - 1]) - 12000.0) <= kTick;
        check(even, "the host stops: the steps go on, evenly");
        r.ons.clear(), r.steps.clear();
        r.playing(150000, 480, 120.0, 33.0);
        check(r.onSteps(), "it starts at 33: on its steps, the one it lands on included" + r.counts());
        r.ons.clear(), r.steps.clear();
        r.playing(96000, 480, 120.0, -2.25);
        check(r.onSteps(), "a count-in below 0: on its steps" + r.counts());
    }

    // a loop, its end on a block's edge and not a whole bar
    const auto looped = [](Bad bad) {
        Rig r(4, bad);
        for (int pass = 0; pass < 6; ++pass) r.playing(36000, 500, 120.0, 4.0);   // 1.5 quarter notes
        r.playing(6000, 500, 120.0, 4.0);
        return r;
    };
    const Rig loop = looped(Bad::none);
    check(loop.onSteps(), "a loop of a beat and a half: its first step at each pass" + loop.counts());

    // a locate by whole bars, back onto a step already played, and one off the grid
    const auto located = [](Bad bad) {
        Rig r(2, bad);
        r.playing(96000, 512, 120.0, 8.0);
        r.playing(96000, 512, 120.0, 4.0);
        r.playing(96000, 512, 120.0, 17.3);
        return r;
    };
    const Rig locate = located(Bad::none);
    check(locate.onSteps(), "a jump back onto a bar plays its step, one between two waits for the next" + locate.counts());

    // every subdivision, a start and locates on each beat of the four its grid holds: on a fine one the
    // note-end before the step is close too
    const auto landed = [](int d) {
        Rig r(d);
        for (const double at : {1.0, 2.0, 3.0, 5.0, 0.0}) r.playing(61000, 512, 120.0, at);
        return r;
    };
    for (int d = 0; d < law::kArpDivisions; ++d) {
        const Rig r = landed(d);
        check(r.onSteps(), std::string("landings on each beat, ") + law::kArpNames[d] + r.counts());
    }

    // the tempo changes in the middle of a block, up and down: the host says it a block late
    const auto turned = [](Bad bad) {
        Rig r(8, bad);
        r.playing(24000, 1024, 140.0, 0.0);
        for (int i = 0; i < 40; ++i) {
            const double first = i % 2 ? 60.0 : 180.0, then = 240.0 - first;
            r.play2(1024, first, then);
            r.playing(1024 * 5, 1024, then);
            r.play2(1024, then, first);
        }
        // to the middle of a step: the clock may be a block ahead of the host on one
        while (std::abs(std::fmod(r.host / r.step, 1.0) - 0.5) > 0.1) r.playing(64, 64, 120.0);
        return r;
    };
    const Rig turn = turned(Bad::none);
    check(turn.onSteps(1024), "a tempo that moves inside a block: each step once" + turn.counts());

    // MST CLK off: the host's transport moves nothing
    const auto free = [](bool host) {
        Rig r(2);
        r.arp.set({.run = true, .rate = 54}, [](int) {}, [] {});
        for (int pass = 0; pass < 8; ++pass) {
            if (host) r.playing(25900, 100, 120.0, 4.0);
            else for (int at = 0; at < 25900; at += 100) r.play(100, {}, {});
        }
        return r.ons;
    };
    check(free(true) == free(false) && free(true).size() > 8, "MST CLK off: the host's starts and jumps are not heard");

    check(!started(Bad::hidden).onSteps() && !looped(Bad::hidden).onSteps(), "calibration: a jump not told shows");
    check(!turned(Bad::raw).onSteps(1024), "calibration: the host's position taken as it comes doubles a step" + turned(Bad::raw).counts());
}

void lfo() {
    std::printf("the LFO\n");
    int same = 0, same1 = 0, off = 0;
    for (int v = 0; v < 128; ++v) {
        same += law::times(law::division(v, law::kLfoDivisions)) == nordvst::golden::clock_sync::kLfoTimes[v];
        same1 += law::times(law::division(v, law::kMod1Divisions)) == nordvst::golden::clock_sync::kMod1Times[v];
        off += law::times(law::division(v, law::kMod1Divisions)) == nordvst::golden::clock_sync::kLfoTimes[v];
    }
    check(same == 128 && same1 == 128, "the multiplier of every RATE is the ARM's, the LFO's and MOD 1's");
    check(off < 128, "calibration: one list for the other shows");
    // a cycle of a subdivision is as long as its name says, 1/4 one quarter note
    bool named = true;
    for (int d = 0; d < law::kLfoDivisions; ++d) {
        int part = 0, whole = 0;
        std::sscanf(law::kNames[d], "%d/%d", &whole, &part);
        const bool triplet = std::string(law::kNames[d]).back() == 'T';
        const double beats = 4.0 * whole / part * (triplet ? 2.0 / 3.0 : 1.0);
        named = named && std::abs(32.0 / law::times(d) - beats) < 1.0e-9;
    }
    check(named && law::word(32.0) == 0 && law::word(8.0) == 0x40000000u && law::word(-8.0) == 0xC0000000u,
          "the word wraps in 32 quarter notes, and each multiplier gives its name's length");

    // block by block, the calls running a little ahead of each block's position: S/H steps once a
    // cycle, never at a block's edge; a jump back goes there
    const auto steps = [](bool holds) {
        constexpr double kPasses = 10850.0;
        fx::ClockReader clock;
        s::LfoPhase phase;
        int changes = 0;
        double beats = 0.0;
        for (int b = 0; b < 1000; ++b) {
            if (!holds) clock = {};
            clock.set(beats, 2.0, false);
            for (int p = 0; p < 118 + b % 3; ++p) {   // 0 to 2 passes more than the block holds
                const std::uint32_t word = clock.next(kPasses), before = phase.sh;
                phase.step(0, &word, law::times(8));
                changes += phase.sh != before;
            }
            beats += 118.0 * 2.0 / kPasses;
        }
        return std::pair{changes, beats};
    };
    const auto [held, beats] = steps(true);
    const auto [raw, same2] = steps(false);
    check(std::abs(held - beats) < 1.5, "S/H under 1/4: " + std::to_string(held) + " steps in " + std::to_string(int(beats)) + " quarter notes");
    check(raw > held + 10, "calibration: a word that goes back steps it " + std::to_string(raw) + " times");
    fx::ClockReader jump;
    jump.set(12.0, 2.0, true);
    (void)jump.next(1000.0);
    for (const double to : {4.0, 3.9}) {   // a locate, then a start just behind the clock
        jump.set(to, 2.0, true);
        check(jump.next(1000.0) == law::word(to), "the host's jump back to " + std::to_string(to) + " is followed at once");
    }
}

// What MOD 1 does to a steady input at each call from `beats` on, at 120 bpm: its gain on the left, or
// the sweep of WAH's filter, after two seconds to settle. The pump pedal is pressed half way.
std::vector<float> moved(int type, int rate, bool clocked, double beats, int calls) {
    constexpr double kF = 43402.34375;
    fx::Mod1 m;
    m.prepare(kF);
    m.set(true, type, rate, 127, 0, clocked);
    const int settle = int(2.0 * kF) / fx::Mod1::kBlockFrames;
    const double perCall = 2.0 * fx::Mod1::kBlockFrames / kF;
    std::vector<float> out;
    for (int i = 0; i < settle + calls; ++i) {
        if (i == settle + calls / 2) m.set(true, type, rate, 127, 1, clocked);
        if (i % 32 == 0) m.setClock(beats + (i - settle) * perCall, 2.0, i == 0);
        float f[2 * fx::Mod1::kBlockFrames];
        std::fill(std::begin(f), std::end(f), 0.5f);
        m.processBlock(f);
        if (i >= settle) out.push_back(type / 2 == 4 ? fx::sharc::f(m.context()[fx::sharc::kOrigin - 15]) : 2.0f * f[6]);
    }
    return out;
}

double apartness(const std::vector<float>& a, const std::vector<float>& b) {
    double worst = 0.0;
    for (std::size_t i = 0; i < std::min(a.size(), b.size()); ++i) worst = std::max(worst, double(std::abs(a[i] - b[i])));
    return worst;
}

void mod1() {
    std::printf("MOD 1\n");
    static const char* kTypes[] = {"A-PAN", "TREM", "RM", "A-WAH", "WAH", "PUMP"};
    constexpr int kRateQuarter = 73, kCalls = 5425;   // a quarter note, at 120 bpm
    for (int type = 0; type < fx::Mod1::kTypes; ++type) {
        const std::string name = std::string(kTypes[type / 2]) + (type % 2 ? " VARIATION" : "");
        const auto here = moved(type, kRateQuarter, true, 8.0, kCalls);
        const auto free = moved(type, kRateQuarter, false, 8.0, kCalls);
        if (!fx::Mod1::onClock(type)) {
            check(apartness(here, free) == 0.0, name + ": MST CLK leaves it as it is");
            if (type == fx::Mod1::kPumpPedal)
                check(*std::min_element(here.begin(), here.begin() + kCalls / 2) > 0.99f && *std::min_element(here.begin(), here.end()) < 0.5f,
                      "in PED it ducks at the press, and not on the beat");
            continue;
        }
        // 1/4: the same on every quarter note, another half way; off the clock it is anywhere
        const auto later = moved(type, kRateQuarter, true, 21.0, kCalls), half = moved(type, kRateQuarter, true, 8.5, kCalls);
        const double same = apartness(here, later), other = apartness(here, half), off = apartness(here, free);
        std::printf("  %s: %.4f a bar on, %.4f half a beat on, %.4f off the clock\n", name.c_str(), same, other, off);
        check(same < 0.02 && other > 0.2 && off > 0.2, name + " on 1/4: one cycle a quarter note, placed by the position");
    }
    // PUMP ducks on the beat
    const auto pump = moved(fx::Mod1::kPump, kRateQuarter, true, 7.5, kCalls);
    const auto low = std::min_element(pump.begin(), pump.end()) - pump.begin();
    std::printf("  PUMP: lowest %.3f of a quarter note after the beat\n", double(low) / kCalls - 0.5);
    check(std::abs(double(low) / kCalls - 0.5) < 0.1, "PUMP's lowest is on the beat");
}

void keyboardSync() {
    std::printf("Keyboard Sync and TAP\n");
    // every case the ARM ran: the position there, the key `moved` from where the last one went up
    int wrong = 0, restarts = 0;
    for (const auto& row : nordvst::golden::clock_reset::kRows) {
        fx::MasterClock clock{double(kRate)};
        const double lifted = 6.0, at = lifted + row.moved / double(0x80000);
        const auto from = [&](double beats) {
            clock.block(120.0, {}, 120.0, 0);
            clock.block(120.0, beats, 120.0, 0);   // a host starts there
            clock.block(120.0, row.external != 0 && row.running != 0 ? std::optional(beats) : std::nullopt, 120.0, 0);
        };
        from(lifted);
        clock.keysUp(0);
        from(at);
        const bool restarted = clock.keyDown(0, fx::KeySync(row.value));
        wrong += restarted != (row.restarted != 0) || clock.beats != (restarted ? 0.0 : at);
        restarts += restarted;
    }
    std::printf("  %d of the ARM's %d cases restart the clock\n", restarts, int(std::size(nordvst::golden::clock_reset::kRows)));
    check(wrong == 0 && restarts > 0, "Off, Soft and On restart the clock where the ARM does: " + std::to_string(wrong) + " do not");
    // a layer's first key, a step sounding, at some place in the pattern: one clock decides the first step, the
    // layer's own (KB SYNC) or, on MST CLK, the Master Clock (Keyboard Sync), and that one lets the step go
    for (const auto& row : nordvst::golden::clock_reset::kFirstKeys) {
        fx::MasterClock clock{double(kRate)};
        s::Arpeggiator arp;
        arp.prepare(kRate);
        arp.set({.run = true, .rate = 54, .clock = row.mst != 0, .kbSync = row.kbSync != 0}, [](int) {}, [] {});
        int ons = 0, offs = 0;
        const auto off = [&](int) { ++offs; };
        const auto play = [&](int frames) {
            clock.block(120.0, {}, 120.0, frames);
            arp.setClock(clock.beats, clock.perFrame, clock.jumped);
            clock.jumped = false;
            arp.run(frames, [&](int, int, int, unsigned) { ++ons; }, [&](int, int note) { off(note); });
        };
        arp.keyDown(60, 100, [](int, int) {}, off);
        play(500);
        while (ons < 3) play(500);   // into the third step's note
        arp.keyUp(60, [](int) {});
        clock.keysUp(0);
        ons = offs = 0;
        clock.block(120.0, {}, 120.0, 64);
        if (row.mst != 0 && clock.keyDown(0, fx::KeySync(row.kbs))) arp.setClock(clock.beats, clock.perFrame, true);
        arp.keyDown(64, 100, [](int, int) {}, off);
        arp.run(64, [&](int, int, int, unsigned) { ++ons; }, [&](int, int note) { off(note); });   // two ticks and more
        check((ons == 1) == (row.master + row.own == 1) && (offs == 1) == (row.released == 1),
              "a first key, MST CLK " + std::to_string(row.mst) + ", KB SYNC " + std::to_string(row.kbSync) + ", KBS "
                  + std::to_string(row.kbs) + (row.own != 0 ? ": the layer's clock restarts" : row.master != 0 ? ": the Master Clock does" : ": neither does"));
    }
    // inside a block: 0 at the key's frame, and on from there
    fx::MasterClock clock{double(kRate)};
    clock.block(120.0, {}, 120.0, 500);
    check(clock.keyDown(100, fx::KeySync::on) && std::abs(clock.beats + 100 * clock.perFrame) < 1.0e-12, "the key is the clock's 0");
    clock.block(120.0, {}, 120.0, 500);
    check(std::abs(clock.beats - 400 * clock.perFrame) < 1.0e-12 && !clock.jumped, "which runs on from it");

    const auto tapped = [](std::initializer_list<double> at) {
        fx::TapTempo t;
        std::optional<double> ms;
        for (const double now : at) ms = t.tap(now);
        return ms ? fx::tappedBpm(*ms) : 0;
    };
    check(tapped({0, 500, 1000}) == 0 && tapped({0, 500, 1000, 1500}) == 120, "four taps set the tempo, three do not");
    check(tapped({0, 480, 1010, 1500, 1980, 2480}) == 120 && tapped({0, 1000, 2000, 2500, 3000, 3500, 4000}) == 120,
          "the mean of the last four intervals");
    check(tapped({0, 500, 1000, 1500, 9000, 9400}) == 0 && tapped({0, 500, 1000, 1500, 9000, 9400, 9800, 10200}) == 150,
          "a pause starts anew");
    check(tapped({0, 1500, 3000, 4500}) == 40 && tapped({0, 1501, 3002, 4503}) == 0, "the second tap within 1500 ms");
    check(tapped({0, 200, 700, 1200}) == 150 && tapped({0, 200, 701, 901, 1101}) == 0, "the next ones within twice the mean, or 500 ms");
    check(tapped({0, 1000, 3000, 6000}) == 30 && tapped({0, 100, 200, 300}) == 240, "held in 30..240");
}

}  // namespace

int main() {
    arpeggiator();
    keyboardSync();
    lfo();
    mod1();
    std::printf("%s\n", failures == 0 ? "PASS" : "FAILED");
    return failures == 0 ? 0 : 1;
}
