// The arpeggiator of source/synth/arp.h (analog-port ticket 14) against the Stage 4 ARM firmware
// run on unicorn (golden/synth_arp_oracle.h, tools/ndm1_arp_oracle.py):
//
// - the rate table R against the image (argv[1], @0x2BC3F0);
// - the clock and the player end to end, eight scenarios: the integer phase of the first 300
//   calls and every event (call, on/off, arp note index, pan, accent), word for word, rate
//   changes, a phase across 2^36, both grids;
// - the RANGE law, all 128 values;
// - the note-on and walk (arp_walk.h): 10,290 steps of ARP and POLY (caps 0x80 and 1), UP, DOWN,
//   UP/DOWN and RANDOM, ZIG ZAG off and on, five chords (one folded below 121), seven (octaves,
//   partial) pairs;
// - the Glue's kArpDir and kArpZigZag cases: the walk codes the panel's values become;
// - the Arpeggiator's instants on host samples: each tick's events at the sample nearest
//   16 k / 24000 s, at 48 and 44.1 kHz;
// - the key path, KbHold in front of the Arpeggiator: after each key-on, key-off, RUN switch,
//   KB HOLD switch and step, the pool and what reaches the voices (all-notes-off, keys passed on,
//   a step's notes, releases), four scenarios;
// - KB SYNC (patch-nav ticket 20): keys pressed while the pattern runs, KbHold in front of the
//   Arpeggiator, and ARP RUN and the mode switched, five scenarios: every step's notes and
//   releases, at the firmware's calls.
//
// Every check is calibrated: the same golden fails on a known-bad input (the other grid, the clock
// a call late, the next pattern, a rate word one off, RANGE's partial notes past 95, UP/DOWN's
// period one longer, no fold, ZIG ZAG inverted, RANDOM's seed one off, the panel's direction
// taken as the walk's code, the last key up releasing the step, RUN dropping the pool, KB HOLD on
// the arpeggiator only, KB SYNC inverted, KB SYNC without KB HOLD).

#include "golden/synth_arp_oracle.h"
#include "golden/transpose_arm.h"
#include "fx/delay.h"
#include "fx/master_clock.h"
#include "synth/arp.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <chrono>
#include <cstring>
#include <iterator>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

namespace {

namespace s = nordvst::synth;
namespace g = nordvst::golden::synth_arp;

int failures = 0;

void check(bool ok, const char* what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}

enum class Bad { none, grid, late, pattern };

// Words of scenario `sc` off the golden (phases and events), the port run with `bad`.
int scenarioOff(const g::Scenario& sc, Bad bad) {
    s::ArpClock clock(sc.phase);
    s::ArpPlayer player;
    player.setGrid((sc.flag != 0) != (bad == Bad::grid));
    const s::ArpPattern& pattern = s::kArpPattern[(sc.pattern + (bad == Bad::pattern ? 1 : 0)) % s::kArpPatterns];
    std::vector<std::uint32_t> phases, events;
    for (int k = 0; k < sc.calls; ++k) {
        const std::uint64_t now = sc.start + s::arp_fw::kCallUnits * std::uint64_t(k);
        // the rate update at the previous tick's counter, as the oracle runs it; the bad clock
        // re-bases a call late
        for (int c = 0; c < sc.changes; ++c)
            if (sc.dials[c][0] == k)
                clock.setDial(sc.dials[c][1], bad == Bad::late ? now : now - s::arp_fw::kCallUnits);
        if (clock.tick(now))
            player.play(clock.phase(), pattern, [&](const s::ArpEvent& ev) {
                events.insert(events.end(), {std::uint32_t(k), std::uint32_t(ev.on), ev.index, ev.pan,
                                             std::uint32_t(ev.accent)});
            });
        if (k < 300) {
            phases.push_back(std::uint32_t(clock.phase()));
            phases.push_back(std::uint32_t(clock.phase() >> 32));
        }
    }
    int off = 0;
    for (std::size_t i = 0; i < phases.size(); ++i) off += phases[i] != sc.phases[i];
    const std::size_t want = std::size_t(5 * sc.eventCount);
    off += int(events.size() > want ? events.size() - want : want - events.size());
    for (std::size_t i = 0; i < std::min(want, events.size()); ++i) off += events[i] != sc.events[i];
    return off;
}

// RANGE values off the golden; the bad law keeps the partial notes past 95.
int rangeOff(bool bad) {
    int off = 0;
    for (int v = 0; v < 128; ++v) {
        s::ArpRange r = s::arpRange(v);
        if (bad) r.partial = (v >> 3) & 3;
        off += std::uint32_t(r.octaves) != g::kRange[2 * v] || std::uint32_t(r.partial) != g::kRange[2 * v + 1];
    }
    return off;
}

enum class BadWalk { none, period, fold, zigzag, seed };

// Steps off the golden. The bad ones: UP/DOWN over a period one longer; the notes not folded;
// ZIG ZAG inverted; RANDOM's LCG seeded one off.
int walksOff(BadWalk bad) {
    int off = 0;
    const std::uint32_t* w = g::kWalks;
    s::ArpRandom rng;
    for (int i = 0; i < g::kWalkCount; ++i) {
        const auto mode = s::ArpMode(w[0]);
        const auto direction = s::ArpDirection(w[1]);
        const bool zigzag = (w[2] != 0) != (bad == BadWalk::zigzag);
        const int* chord = g::kChords[w[3]];
        int n = 0;
        while (n < 5 && chord[n] != 0) ++n;
        const s::ArpRange range{.octaves = int(w[4]), .partial = int(w[5])};
        const std::uint32_t step = w[6];
        const int cap = int(w[7]);
        const int voices = int(w[8]);
        const std::uint32_t* want = w + 9;
        w += 9 + 2 * voices;
        // the oracle sets the generators to their boot seeds before each sequence's step 0
        if (step == 0) {
            rng = {};
            if (bad == BadWalk::seed) ++rng.lcg;
        }
        s::ArpNote got[s::kArpVoicesMax];
        int count = 0;
        if (bad == BadWalk::period && direction == s::ArpDirection::UpDown && mode == s::ArpMode::Arp) {
            const int size = n * (range.octaves + 1) + std::min(n, range.partial);
            const std::uint32_t r = step % std::uint32_t(2 * size);
            const int index = int(r >= std::uint32_t(size) ? 2u * std::uint32_t(size) - 1 - r : r);
            got[0] = {.note = chord[index % n] + 12 * (index / n), .key = chord[index % n]};
            if (got[0].note > 120) got[0].note -= 12 * ((got[0].note - 120) / 12 + 1);
            count = 1;
        } else if (bad == BadWalk::fold) {
            // the keys an octave down and the notes an octave up: folded below 133, not 121
            int low[5];
            for (int j = 0; j < n; ++j) low[j] = chord[j] - 12;
            count = s::arpStep(mode, direction, zigzag, step, low, n, range, cap, rng, got);
            for (int v = 0; v < count; ++v) got[v] = {.note = got[v].note + 12, .key = got[v].key + 12};
        } else {
            count = s::arpStep(mode, direction, zigzag, step, chord, n, range, cap, rng, got);
        }
        bool same = count == voices;
        for (int v = 0; same && v < count; ++v)
            same = std::uint32_t(got[v].note) == want[2 * v] && std::uint32_t(got[v].key) == want[2 * v + 1];
        off += !same;
    }
    return off;
}

enum class BadInstant { none, late, floor };

// The Arpeggiator at `rate` Hz, one key held, against KB SYNC's scenario 0 (off; dial 100, PATTERN
// off, RUN on at call 0): step 0 at sample 0, which the firmware's player skips as it has not run,
// then each golden note-on a step at the host sample nearest 16 k / 24000 s of its call k (computed
// here in double, not by arp.h), each note-off a release there.
// Returns the instants off. The bad expectations: a call later; the sample below, not the nearest.
int instantsOff(int rate, BadInstant bad) {
    const g::KeySync& sc = g::kKeySync[0];
    s::Arpeggiator arp;
    arp.prepare(rate);
    arp.set({.run = true, .rate = sc.dials[0][1]}, [](int) {}, [] {});
    arp.keyDown(60, 100, [](int, int) {}, [](int) {});
    std::vector<std::uint64_t> on, off;
    std::uint64_t done = 0;
    const auto at = [&](std::uint64_t k) {
        const double t = 16.0 * double(k + (bad == BadInstant::late ? 1 : 0)) * double(rate) / 24000.0;
        return std::uint64_t(bad == BadInstant::floor ? std::floor(t) : std::floor(t + 0.5));
    };
    const std::uint64_t total = at(std::uint64_t(sc.calls));
    for (int block = 0; done < total; block = (block * 7 + 3) % 61) {
        const int frames = int(std::min<std::uint64_t>(std::uint64_t(block + 1), total - done));
        arp.run(frames,
                [&](int offset, int note, int velocity, unsigned) {
                    if (note == 60 && velocity == 100) on.push_back(done + std::uint64_t(offset));
                },
                [&](int offset, int note) {
                    if (note == 60) off.push_back(done + std::uint64_t(offset));
                });
        done += std::uint64_t(frames);
    }
    std::vector<std::uint64_t> wantOn{at(0)}, wantOff;
    for (int e = 0; e < sc.eventCount; ++e) {
        const std::uint32_t* ev = sc.events + 5 * e;
        const std::uint64_t sample = at(ev[0]);
        (ev[1] == 1 ? wantOn : wantOff).push_back(sample);
    }
    int wrong = int(on.size() != wantOn.size()) + int(off.size() != wantOff.size());
    for (std::size_t i = 0; i < std::min(on.size(), wantOn.size()); ++i) wrong += on[i] != wantOn[i];
    for (std::size_t i = 0; i < std::min(off.size(), wantOff.size()); ++i) wrong += off[i] != wantOff[i];
    return wrong;
}

enum class BadPath { none, lastUp, switchDrops, holdArpOnly };

// The key-path actions off the golden: KbHold and the Arpeggiator wired as the processor wires
// them, each action's pool and events against the firmware's. The pool is compared as a set (the
// port walks pitch order, ticket 14's decision 3). The bad ones are the engine before the
// firmware's key path was read: the last key up releases the step; RUN switched drops the pool;
// KB HOLD swallows key-ups with RUN on only. `actions` receives the count of actions walked.
int keyPathsOff(BadPath bad, int* actions = nullptr) {
    int off = 0, walked = 0;
    const std::uint32_t* w = g::kKeyPaths;
    for (int sc = 0; sc < g::kKeyPathCount; ++sc) {
        s::KbHold hold;
        s::Arpeggiator arp;
        arp.prepare(48000);
        s::Arpeggiator::Settings settings;
        std::vector<std::uint32_t> got;
        const auto event = [&](int kind, int key, int velocity) {
            got.insert(got.end(), {std::uint32_t(kind), std::uint32_t(key), std::uint32_t(velocity)});
        };
        const auto release = [&](int key) { event(3, key, 0); };
        const auto up = [&](int key) {
            arp.keyUp(key, release);
            if (bad == BadPath::lastUp && settings.run && !arp.pool().any())
                arp.play(s::ArpEvent{}, [](int, int, unsigned) {}, release);
        };
        const int count = int(*w++);
        walked += count;
        for (int a = 0; a < count; ++a) {
            const std::uint32_t code = w[0], x = w[1], y = w[2];
            w += 3;
            got.clear();
            switch (code) {
            case 0:   // RUN
                if (bad == BadPath::switchDrops) arp.allNotesOff();
                settings.run = x != 0;
                arp.set(settings, release, [&] { event(0, 0, 0); });
                break;
            case 1:   // a key-on
                hold.keyDown(int(x), up);
                arp.keyDown(int(x), int(y), [&](int key, int velocity) { event(2, key, velocity); }, release);
                break;
            case 2:   // a key-off
                if (hold.keyUp(int(x)) || (bad == BadPath::holdArpOnly && !settings.run)) up(int(x));
                break;
            case 3:   // KB HOLD
                hold.set(x != 0, up);
                break;
            default:   // a step
                arp.play(s::ArpEvent{.on = true, .index = x}, [&](int key, int velocity, unsigned) { event(1, key, velocity); },
                         release);
            }
            std::vector<std::uint32_t> pool(w + 1, w + 1 + w[0]), mine;
            w += 1 + pool.size();
            std::sort(pool.begin(), pool.end());
            for (int k = 0; k < 128; ++k)
                if (arp.pool().down(k)) mine.push_back(std::uint32_t(k));
            const std::vector<std::uint32_t> want(w + 1, w + 1 + 3 * w[0]);
            w += 1 + want.size();
            off += mine != pool || got != want;
        }
    }
    if (actions) *actions = walked;
    return off;
}

enum class BadSync { none, inverted, noHold };

// KB SYNC's scenarios off the golden: at 24 kHz each call is 16 samples, so what sounds at which call
// compares with the player's events as they are. An event's notes are the step's over the keys down at
// its call, KB HOLD's among them. `restarts` receives the events the golden has at a key's own call.
int keySyncOff(BadSync bad, int* restarts = nullptr) {
    int off = 0, restarted = 0;
    for (const auto& sc : g::kKeySync) {
        std::vector<std::array<int, 3>> got, want;   // call, on, note
        s::Arpeggiator::Settings settings{.pattern = sc.pattern,
                                          .kbSync = (sc.sync != 0) != (bad == BadSync::inverted)};
        {
            s::KbHold hold;
            s::Arpeggiator arp;
            arp.prepare(24000);
            const auto step = [&](int call, int frames) {
                arp.run(frames, [&](int, int note, int, unsigned) { got.push_back({call, 1, note}); },
                        [&](int, int note) { got.push_back({call, 0, note}); });
            };
            for (int k = 0; k < sc.calls; ++k) {
                for (int c = 0; c < sc.changes; ++c)
                    if (sc.dials[c][0] == k) settings.rate = sc.dials[c][1];
                arp.set(settings, [](int) {}, [] {});
                const auto up = [&](int key) { arp.keyUp(key, [](int) {}); };
                for (int i = 0; i < sc.keyCount; ++i) {
                    const auto& [call, kind, value] = sc.keys[i];
                    if (call != k) continue;
                    if (kind == 0) {
                        settings.run = value != 0;
                        settings.mode = value == 2 ? s::ArpMode::Poly : s::ArpMode::Arp;
                        arp.set(settings, [&](int note) { got.push_back({k, 0, note}); }, [] {});
                    } else if (kind == 1) {
                        if (bad != BadSync::noHold) hold.keyDown(value, up);
                        arp.keyDown(value, 100, [](int, int) {}, [&](int note) { got.push_back({k, 0, note}); });
                    } else if (kind == 2) {
                        if (bad == BadSync::noHold || hold.keyUp(value)) up(value);
                    } else {
                        hold.set(value != 0, up);
                    }
                }
                step(k, k == 0 ? 1 : 16);   // to call k's sample, 16 k, its own included
            }
        }
        // the golden's events, over the keys down
        s::KeyState down;
        bool held = false;
        int next = 0, sounding = -1;
        const auto release = [&](int call) {
            if (sounding >= 0) want.push_back({call, 0, sounding});
            sounding = -1;
        };
        for (int e = 0; e < sc.eventCount; ++e) {
            const std::uint32_t* ev = sc.events + 5 * e;
            for (; next < sc.keyCount && sc.keys[next][0] <= int(ev[0]); ++next) {
                const auto& [call, kind, value] = sc.keys[next];
                if (kind == 0) release(call);   // the engine's, which the player's events do not have
                else if (kind == 1) down.press(value, 100);
                else if (kind == 2 && !held) down.lift(value);
                else if (kind == 3) held = value != 0;
                restarted += call == int(ev[0]);
            }
            if (ev[1] == 0) {
                release(int(ev[0]));
                continue;
            }
            std::vector<int> keys;
            for (int key = 0; key < 128; ++key)
                if (down.down(key)) keys.push_back(key);
            if (keys.empty()) continue;
            sounding = keys[ev[2] % keys.size()];   // ARP, UP, RANGE 0
            want.push_back({int(ev[0]), 1, sounding});
        }
        off += got != want;
    }
    if (restarts) *restarts = restarted;
    return off;
}

}  // namespace

int main(int argc, char** argv) {
    std::printf("synth arp: the Stage 4 arpeggiator against its firmware\n");

    // the rate table against the image
    if (argc > 1) {
        std::ifstream f(argv[1], std::ios::binary);
        std::vector<char> image((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        int off = -1, bad = -1;
        if (image.size() >= 0x2BC3F0 + 512) {
            off = bad = 0;
            for (int i = 0; i < 128; ++i) {
                std::int32_t word = 0;
                std::memcpy(&word, image.data() + 0x2BC3F0 + 4 * i, 4);
                off += word != s::arp_fw::kRate[i];
                bad += word != s::arp_fw::kRate[i] + (i == 54 ? 1 : 0);
            }
        }
        std::printf("  rate table: %d of 128 words off the image; one word one off: %d\n", off, bad);
        check(off == 0, "R[dial] is the image's table at 0x2BC3F0");
        check(bad == 1, "calibration: a rate word one off shows");
        // MST CLK: the eighteen grids, the subdivision RATE picks, and the names of every list
        const auto word = [&](std::uint32_t address) {
            std::uint32_t w = 0;
            if (address >= 0xC0000000u && address - 0xC0000000u + 4 <= image.size())
                std::memcpy(&w, image.data() + (address - 0xC0000000u), 4);
            return w;
        };
        int gridWords = 0, gridOff = 0, gridSwapped = 0;
        for (int d = 0; d < 9; ++d)
            for (const bool boot : {false, true}) {
                const std::uint32_t at = word((boot ? 0xC02BC3CCu : 0xC02BC3A8u) + 4 * std::uint32_t(d));
                const s::arp_fw::Grid& mine = (boot ? s::arp_fw::kGrids<true> : s::arp_fw::kGrids<false>)[std::size_t(d)];
                const s::arp_fw::Grid& other = (boot ? s::arp_fw::kGrids<false> : s::arp_fw::kGrids<true>)[std::size_t(d)];
                gridOff += word(at) != std::uint32_t(mine.points);
                for (int k = 0; k < mine.points; ++k, ++gridWords) {
                    const std::uint32_t p = at + 8 + 8 * std::uint32_t(k);
                    const std::uint64_t g = word(p) | std::uint64_t(word(p + 4)) << 32;
                    gridOff += g != mine.at[std::size_t(k)];
                    gridSwapped += g != other.at[std::size_t(k)];
                }
            }
        std::printf("  grids: %d of %d points off the image; the other set: %d\n", gridOff, gridWords, gridSwapped);
        check(gridOff == 0 && gridWords == 428, "the nine subdivisions' grids, straight and boot, are the image's");
        check(gridSwapped == 428 / 2, "calibration: the other set shows at every step's second point");

        double apart = 0.0;   // 0xC011A6A0: RATE divided by it, rounded down, is the subdivision
        std::memcpy(&apart, image.data() + 0x11A6A0, 8);
        namespace law = nordvst::fx::clock_law;
        int picked = 0;
        for (int v = 0; v < 128; ++v) picked += int(double(v) / apart) == law::division(v, law::kArpDivisions);
        check(picked == 128, "RATE picks the subdivision the firmware's table does, all 128 values");

        const auto named = [&](std::uint32_t list, const char* const* names, int count) {
            int same = 0;
            for (int i = 0; i < count; ++i) {
                const std::uint32_t at = word(list + 4 * std::uint32_t(i)) - 0xC0000000u;
                same += at < image.size() - 8 && std::string(image.data() + at) == names[i];
            }
            return same;
        };
        check(named(0xC02CA930u, law::kArpNames, 9) == 9 && named(0xC02CA918u, law::kNames, 15) == 15
                  && named(0xC02CA8B0u, law::kNames, 17) == 17,
              "the subdivisions' names are the image's: the arpeggiator's, MOD 1's, the LFO's");
        check(named(0xC02C093Cu, nordvst::fx::delay_law::kDivisionNames, 17) == 17, "and DELAY's");
        check(named(0xC02CA918u, law::kArpNames, 9) == 0, "calibration: another list shows");
    } else {
        check(false, "the firmware image is given (argv[1])");
    }

    // the clock and the player
    int worst = 0, late = 0, grid = 0, pattern = 0;
    for (const auto& sc : g::kScenarios) {
        worst = std::max(worst, scenarioOff(sc, Bad::none));
        late += scenarioOff(sc, Bad::late) > 0;
        grid += scenarioOff(sc, Bad::grid) > 0;
        pattern += scenarioOff(sc, Bad::pattern) > 0;
    }
    std::printf("  clock and player: worst %d words off over %d scenarios; scenarios a bad input shows: a call "
                "late %d, the other grid %d, the next pattern %d\n", worst, g::kScenarioCount, late, grid, pattern);
    check(worst == 0, "the clock's phases and the player's events are the firmware's, word for word");
    // the next pattern: scenario 2 (dial 0) plays two events, the same in PATTERN off and preset 1
    check(late == g::kScenarioCount && grid == g::kScenarioCount && pattern == g::kScenarioCount - 1,
          "calibration: every scenario shows the clock a call late and the other grid, all but one the next pattern");

    // RANGE
    const int range = rangeOff(false), rangeBad = rangeOff(true);
    std::printf("  RANGE: %d of 128 values off; the partial notes kept past 95: %d\n", range, rangeBad);
    check(range == 0, "RANGE's octaves and partial notes are the Glue's, all 128 values");
    check(rangeBad > 0, "calibration: the partial notes past 95 show");

    // the walk
    const int walks = walksOff(BadWalk::none), period = walksOff(BadWalk::period), fold = walksOff(BadWalk::fold);
    const int zigzag = walksOff(BadWalk::zigzag), seed = walksOff(BadWalk::seed);
    std::printf("  note-on and walk: %d of %d steps off; UP/DOWN's period one longer: %d; folded below 133: %d; "
                "ZIG ZAG inverted: %d; RANDOM seeded one off: %d\n", walks, g::kWalkCount, period, fold, zigzag, seed);
    check(walks == 0, "each step's notes and keys are the note-on's, ARP and POLY, UP, DOWN, UP/DOWN, RANDOM, ZIG ZAG");
    check(period > 0 && fold > 0 && zigzag > 0 && seed > 0,
          "calibration: UP/DOWN's period one longer, the fold moved, ZIG ZAG inverted and RANDOM's seed show");

    // the Glue's kArpDir and kArpZigZag cases: the walk's direction and ZIG ZAG words
    int glue = 0, glueBad = 0;
    for (int v = 0; v < s::kArpPanelDirections; ++v) {
        glue += std::uint32_t(s::arpDirectionFromPanel(v)) != g::kGlueWalk[v];
        glueBad += std::uint32_t(v) != g::kGlueWalk[v];   // the panel value taken as the code
    }
    int zigzagBad = 0;
    for (int v = 0; v < 2; ++v) {
        glue += std::uint32_t(v) != g::kGlueWalk[s::kArpPanelDirections + v];
        zigzagBad += std::uint32_t(1 - v) != g::kGlueWalk[s::kArpPanelDirections + v];   // ZIG ZAG inverted
    }
    std::printf("  the Glue's direction and ZIG ZAG: %d of 6 words off; the panel value as the code: %d; ZIG ZAG "
                "inverted: %d\n", glue, glueBad, zigzagBad);
    check(glue == 0, "the panel's direction reaches the walk as the Glue writes it, RANDOM as code 4; ZIG ZAG as set");
    check(glueBad > 0 && zigzagBad > 0, "calibration: the panel value taken as the walk's code, and ZIG ZAG inverted, show");

    // the instants on host samples
    const int at48 = instantsOff(48000, BadInstant::none), at44 = instantsOff(44100, BadInstant::none);
    const int lateCall = instantsOff(44100, BadInstant::late), below = instantsOff(44100, BadInstant::floor);
    std::printf("  instants: %d off at 48 kHz, %d at 44.1 kHz; a call late: %d; the sample below: %d\n", at48, at44,
                lateCall, below);
    check(at48 == 0 && at44 == 0, "each step falls on the host sample nearest its tick");
    check(lateCall > 0 && below > 0, "calibration: the instants a call late, and rounded down, show");

    // the key path
    int actions = 0;
    const int paths = keyPathsOff(BadPath::none, &actions), lastUp = keyPathsOff(BadPath::lastUp);
    const int drops = keyPathsOff(BadPath::switchDrops), arpOnly = keyPathsOff(BadPath::holdArpOnly);
    std::printf("  key path: %d of %d actions off; the last key up releasing: %d; RUN switched dropping the pool: %d; "
                "KB HOLD on the arpeggiator only: %d\n", paths, actions, lastUp, drops, arpOnly);
    check(paths == 0, "the pool and what reaches the voices are the firmware's key-on, key-off, RUN and KB HOLD's");
    check(lastUp > 0 && drops > 0 && arpOnly > 0,
          "calibration: the last key up releasing, RUN dropping the pool and KB HOLD on the arp only show");

    // KB SYNC
    int restarts = 0;
    const int sync = keySyncOff(BadSync::none, &restarts), inverted = keySyncOff(BadSync::inverted);
    const int noHold = keySyncOff(BadSync::noHold);
    std::printf("  KB SYNC: %d of %d scenarios off, %d keys at a step's own call; inverted: %d; without "
                "KB HOLD: %d\n", sync, int(std::size(g::kKeySync)), restarts, inverted, noHold);
    check(sync == 0, "KB SYNC's first key down, RUN on and the mode under it restart the pattern as the firmware's do, and nothing else");
    check(inverted == int(std::size(g::kKeySync)) && noHold == 1 && restarts > 0,
          "calibration: KB SYNC inverted shows in every scenario, KB HOLD left out in its own");

    // a key with the first block after prepare(), as a bounce's first note, RUN on before it too: step
    // 0 at once
    const auto firstStep = [](bool kbSync) {
        s::Arpeggiator arp;
        for (int played = 0; played < 2; ++played) {
            arp.prepare(24000);
            arp.set({.run = true, .kbSync = kbSync}, [](int) {}, [] {});
        }
        arp.keyDown(60, 100, [](int, int) {}, [](int) {});
        int at = -1;
        arp.run(48000, [&](int offset, int, int, unsigned) { at = at < 0 ? offset : at; }, [](int, int) {});
        return at;
    };
    const int synced = firstStep(true), free = firstStep(false);
    std::printf("  a key before the first tick: its step at sample %d under KB SYNC, %d without\n", synced, free);
    check(synced == 0 && free == 0, "RUN on starts at step 0, on a clock that has not run");

    // the restart releases the sounding step itself (0xC023C984), before any tick: the scenarios above
    // cannot tell it from the note-off step 0 starts with
    const auto releasedAtKey = [](bool kbSync) {
        s::Arpeggiator arp;
        arp.prepare(24000);
        arp.set({.run = true, .kbSync = kbSync}, [](int) {}, [] {});
        arp.keyDown(60, 100, [](int, int) {}, [](int) {});
        int sounding = -1, released = -1;
        for (int k = 0; k < 24000 && sounding < 0; ++k)
            arp.run(1, [&](int, int note, int, unsigned) { sounding = note; }, [&](int, int) { sounding = -1; });
        arp.keyUp(60, [](int) {});
        arp.keyDown(64, 100, [](int, int) {}, [&](int note) { released = note; });
        return released;
    };
    check(releasedAtKey(true) == 60 && releasedAtKey(false) == -1,
          "the first key down under KB SYNC releases the sounding step, and off it does not");

    // TRANSPOSE (patch-nav ticket 27): the note each key starts and ends, as the ARM played the scenarios.
    // OCTAVE is the section's, 12 semitones on top. `zone` is the run's own: KB ZONE tests the key played, as
    // performance_test has the processor do. Known-bad: a key-up that reads TRANSPOSE as it is now.
    for (const bool latched : {true, false}) {
        namespace g = nordvst::golden::transpose;
        s::KeyNotes keys;
        int at = -1, by = 0, steps = 0, wrong = 0;
        for (const auto& step : g::kSteps) {
            if (step.scenario != at) keys.clear(), at = step.scenario;
            if (step.kind == 0) { by = step.a != 0 ? step.b : 0; continue; }
            const int note = step.kind == 1 ? keys.down(step.a, step.a + by) : latched ? keys.up(step.a) : step.a + by;
            ++steps;
            wrong += (note < 0 ? -1 : note + 12 * step.octave) != step.synth || step.zone != step.a
                     || (step.kind == 1 && note != step.piano);
        }
        const auto what = (latched ? "TRANSPOSE: " : "known-bad, the value at the key-up: ") + std::to_string(steps - wrong)
                          + " of the ARM's " + std::to_string(steps) + " key-downs and key-ups";
        check(latched ? wrong == 0 : wrong > 0, what.c_str());
    }
    // and the keys the arpeggiator walks: the moved ones, each as it was at its key-down
    {
        s::KeyNotes keys;
        s::Arpeggiator arp;
        arp.prepare(48000);
        arp.set({.run = true}, [](int) {}, [] {});
        for (const auto& row : nordvst::golden::transpose::kArps) {
            if (row.down != 0) arp.keyDown(keys.down(row.key, row.key + row.value), 100, [](int, int) {}, [](int) {});
            else arp.keyUp(keys.up(row.key), [](int) {});
            std::vector<int> pool, want;
            for (int n = 0; n < 128; ++n)
                if (arp.pool().down(n)) pool.push_back(n);
            for (int n : row.pool)
                if (n >= 0) want.push_back(n);
            check(pool == want, ("the arpeggiator's keys after " + std::to_string(row.key) + (row.down != 0 ? " down" : " up") + " at " + std::to_string(row.value)).c_str());
        }
    }

    // KB HOLD and RUN behind it, as the processor wires them: the note each step starts, those of the voices
    // it releases, and the arpeggiator's keys. `down` and `voices` are the layer's (AnalogSection::noteOn, POLY).
    // Known-bad: the layer refusing a key KB HOLD holds when it comes again.
    for (const bool again : {true, false}) {
        s::KeyNotes keys;
        s::KbHold hold;
        s::Arpeggiator arp;
        std::array<bool, 128> down{};
        std::array<int, 128> voices{};
        int at = -1, by = 0, steps = 0, wrong = 0;
        for (const auto& step : nordvst::golden::transpose::kKeySteps) {
            if (step.scenario != at) {
                at = step.scenario, by = 0;
                keys = {}, hold = {}, arp = {}, down = {}, voices = {};
                arp.prepare(48000);
            }
            int on = -1;
            std::vector<int> off, pool, wantOff, wantPool;
            const auto up = [&](int note) {
                arp.keyUp(note, [&](int n) {
                    down[std::size_t(n)] = false;
                    off.insert(off.end(), std::size_t(std::exchange(voices[std::size_t(n)], 0)), n);
                });
            };
            if (step.kind == 0) by = step.a;
            if (step.kind == 1)
                if (const int note = keys.down(step.a, step.a + by); note >= 0) {
                    const bool back = hold.keyDown(note, up);
                    arp.keyDown(note, 100, [&](int n, int) {
                        if (std::exchange(down[std::size_t(n)], true) && !(back && again)) return;
                        ++voices[std::size_t(n)], on = n;
                    }, [](int) {});
                }
            if (step.kind == 2)
                if (const int note = keys.up(step.a); note >= 0 && hold.keyUp(note)) up(note);
            if (step.kind == 3) hold.set(step.a != 0, up);
            if (step.kind == 4) arp.set({.run = step.a != 0}, [](int) {}, [&] { down = {}, voices = {}; });
            for (int n = 0; n < 128; ++n)
                if (arp.pool().down(n)) pool.push_back(n);
            std::copy_if(std::begin(step.off), std::end(step.off), std::back_inserter(wantOff), [](int n) { return n >= 0; });
            std::copy_if(std::begin(step.pool), std::end(step.pool), std::back_inserter(wantPool), [](int n) { return n >= 0; });
            std::sort(wantOff.begin(), wantOff.end()), std::sort(off.begin(), off.end());
            ++steps;
            const bool bad = on != step.on || off != wantOff || pool != wantPool;
            wrong += bad;
            if (bad && again) std::printf("  scenario %d, step %d of kind %d\n", step.scenario, steps, step.kind);
        }
        const auto what = (again ? "KB HOLD and RUN: " : "known-bad, a held key refused: ") + std::to_string(steps - wrong) + " of the ARM's "
                          + std::to_string(steps) + " steps";
        check(again ? wrong == 0 : wrong > 0, what.c_str());
    }

    // its cost (printed, not checked): 10 s at 48 kHz in 512-frame blocks, POLY, ten keys, RANGE
    // and RATE at their tops, the notes counted (the section's own cost is analog_section_test's)
    {
        s::Arpeggiator arp;
        arp.prepare(48000);
        arp.set({.run = true, .mode = s::ArpMode::Poly, .rate = 127, .range = 127}, [](int) {}, [] {});
        for (int k = 0; k < 10; ++k) arp.keyDown(48 + 3 * k, 100, [](int, int) {}, [](int) {});
        long notes = 0;
        const auto t0 = std::chrono::steady_clock::now();
        for (int block = 0; block < 48000 * 10 / 512; ++block)
            arp.run(512, [&](int, int, int, unsigned) { ++notes; }, [&](int, int) {});
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::printf("  cost: 10 s of POLY steps (%ld notes) in %.3f ms, %.4f %% of one core\n", notes,
                    1000.0 * seconds, 100.0 * seconds / 10.0);
    }

    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
