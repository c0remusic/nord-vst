#pragma once
// The Stage 4 arpeggiator (analog-port ticket 14): the ARM's clock, pattern player, RANGE law and
// note walk, ported in direct C++ from the OS v1.66 image (content/firmware/ns4_bank0_CODE.bin),
// same operations in the same order, held to the firmware run on unicorn word for word
// (tests/synth_arp_test.cpp, golden/synth_arp_oracle.h, tools/ndm1_arp_oracle.py):
//
// - ArpClock: the Glue's rate update 0xC011A51C (the RATE dial through the table R at
//   0xC02BC3F0 to a phase rate in units of the 24 kHz counter, the start time re-based so the
//   phase goes on) and the clock tick 0xC01E6368 (the double phase, rate x (now - start), kept
//   below 2^36; its integer part handed on when it moves). The firmware ticks every 16 counter
//   units, 1,500 times a second.
// - MST CLK (kArpClkEnable, patch-nav ticket 21): the same player, its phase the Master Clock's
//   position (the updater 0xC023DE74, which hands its listeners a running sum of a 24-bit counter)
//   and its grid the one of nine RATE picks (0xC011A5F0). ASSUMED: 2^19 units a quarter note, as
//   the free clock's (nd-matrix-1 arp-fw-vs-native.md s3: the one scale that makes a division
//   sound what the display calls it), and that the updater is called as often as the tick.
// - ArpPlayer: the pattern player 0xC023B3EC, one record (arp_patterns.h) per grid point
//   crossed, the events the Glue listener 0xC0123A18 turns into the engine's note-on 0xC01E81DC
//   and note-off 0xC01E80B8.
// - arpRange: the RANGE law of the Glue (0xC011BC50): the whole octaves and the notes of a
//   partial octave above the keys.
// - arpStep: the note-on 0xC01E81DC and the walk 0xC01DC280 it calls (arp_walk.h): the pool
//   entries a step plays, each the key it comes from moved up its octaves, folded below note
//   121. ARP and POLY; UP, DOWN, UP/DOWN and RANDOM, ZIG ZAG on and off. GATE is not ported
//   (ticket 14's decision 9).
//
// - Arpeggiator's key path: the arp engine's key-on 0xC01DCD04, key-off 0xC01DCBA0 and RUN
//   0xC01E8518 (vtable 0xC02FC520), held to their unicorn run word for word (the key paths of
//   golden/synth_arp_oracle.h): the pool tracks every key, RUN on or off; with RUN off a key
//   passes on to the voices; with RUN on a key-up, the last one included, releases nothing (the
//   step ends at its own off record); RUN switched releases the sounding step (to off), then
//   sends the voices all-notes-off (the engine's slot 0, 0xC01E8104, is its own all-notes-off),
//   and the pool stays. RUN switched on, or ARP and POLY switched under it, also restarts the
//   clock, KB SYNC on or off (0xC011E6B8). KB HOLD is upstream of it: key_state.h's KbHold.
// - KB SYNC (patch-nav ticket 20): the gate filter 0xC02BBB54, behind KB HOLD and in front of the
//   engine, counts the keys down; at the first one, once the pool has it, the clock restarts and
//   the pattern's sounding step is released (0xC023CA20), so the next tick plays step 0. Held to
//   its unicorn run (kKeySync of the same golden).
//
// Arpeggiator, around them, is the engine's (ASSUMED, ticket 14's decisions): the counter starts
// at 0 at prepare(), the clock and player always run, a call's instant is placed on the host
// sample nearest 16 k / 24000 s, the keys are walked in pitch order, each pool note keeps its
// key's velocity, and RANDOM's generators (globals of the firmware, seeded at boot) are the
// arpeggiator's own, seeded when it is built and never again. A key-on to an empty pool can play a step at once in the firmware
// (0xC01DCE20..0xC01DCE3C): not ported.

#include "fx/master_clock.h"
#include "synth/arp_patterns.h"
#include "synth/arp_walk.h"
#include "synth/key_state.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace nordvst::synth {

namespace arp_fw {

// R[dial], the rate table at 0xC02BC3F0 (= 0xC02BBF98 + 0x458): twice the BPM the panel shows
// (VERIFIED: tests/synth_arp_test.cpp reads it from the image).
inline constexpr std::int32_t kRate[128] = {
    32,   32,   36,   40,   48,   52,   56,   60,   68,   72,   76,   84,   88,   92,   96,   100,
    108,  112,  116,  120,  124,  128,  132,  136,  140,  144,  148,  152,  156,  156,  160,  164,
    168,  172,  172,  176,  180,  184,  188,  188,  192,  196,  200,  200,  204,  208,  212,  216,
    216,  220,  224,  228,  232,  236,  240,  244,  248,  252,  256,  260,  264,  268,  276,  280,
    284,  292,  296,  304,  308,  316,  324,  332,  340,  348,  356,  364,  372,  380,  392,  400,
    408,  420,  432,  440,  452,  464,  476,  488,  504,  516,  532,  548,  564,  580,  596,  616,
    636,  656,  676,  700,  724,  752,  784,  820,  856,  900,  944,  988,  1040, 1092, 1148, 1204,
    1264, 1324, 1392, 1456, 1524, 1596, 1668, 1744, 1820, 1900, 1980, 2060, 2144, 2228, 2312, 2400,
};

// The grids: the points of a cycle of 2^21 (4 beats of 2^19), two a step, one grid for each of the
// nine subdivisions (pointers 0xC02BC3A8, straight, and 0xC02BC3CC, the pattern object's boot
// grids: flag [obj+0xC] = 1, set by its constructor and never again, nd-matrix-1 D168). Straight,
// the points are evenly apart; in a boot grid a step's second point, its note's end, is at 2/3 of
// it. Computed here as the image's words are, a step and its parts rounded down (VERIFIED:
// tests/synth_arp_test.cpp reads all eighteen from the image).
struct Grid {
    int points = 0;
    std::array<std::uint64_t, 64> at{};
};
constexpr Grid grid(int points, bool boot) {
    Grid g{.points = points};
    const std::uint64_t step = 0x400000u / std::uint64_t(points), part = boot ? 2 * step / 3 : step / 2;
    for (int k = 0; k < points; ++k) g.at[std::size_t(k)] = step * std::uint64_t(k / 2) + part * std::uint64_t(k % 2);
    return g;
}
template <bool boot>
inline constexpr std::array<Grid, 9> kGrids{grid(4, boot),  grid(6, boot),  grid(8, boot),  grid(12, boot), grid(16, boot),
                                            grid(24, boot), grid(32, boot), grid(48, boot), grid(64, boot)};
inline constexpr int kFreeGrid = 2;   // the free clock's, whatever RATE (state 2 of 0xC011A51C)

inline constexpr std::uint64_t kCallUnits = 16;     // counter units between two ticks
inline constexpr std::uint64_t kUnitsPerSecond = 24000;  // the counter 0x80001DC0

}  // namespace arp_fw

// 0xC011A51C and 0xC01E6368. `now` is the 24 kHz counter.
class ArpClock {
public:
    // `phase`: the double phase [0x48] the first rate update re-bases on (0 for a fresh clock).
    explicit ArpClock(double phase = 0.0) : phase_(phase) {}

    // The rate update for the dial's value 0..127: the rate, and the start time re-based at `now`
    // so the phase the tick last stored goes on (state 2, applied at the next tick).
    void setDial(int dial, std::uint64_t now) {
        const double r = rateOf(dial);
        pendingStart_ = now - std::uint64_t(phase_ / r);
        pendingRate_ = r;
        state_ = 2;
    }

    // KB SYNC's restart (0xC023CA20): the next tick is phase 0 (state 1), and a move, on a clock that
    // has not ticked yet too: the Stage 4's has run since its boot.
    void restart() {
        state_ = 1;
        at_ = ~std::uint64_t{0};
    }

    // One tick: true when the integer phase moved (the listeners are called with it then).
    bool tick(std::uint64_t now) {
        double d;
        if (state_ != 0) {
            const bool rebased = state_ == 2;
            start_ = rebased ? pendingStart_ : now;
            d = rebased ? double(std::int64_t(now - pendingStart_)) : 0.0;
            state_ = 0;
            rate_ = pendingRate_;
        } else {
            d = double(std::int64_t(now - start_));
        }
        double p = rate_ * d;
        while (p >= kWrap) p -= kWrap;
        phase_ = p;
        const auto at = std::uint64_t(p);
        if (at == at_) return false;
        at_ = at;
        return true;
    }

    std::uint64_t phase() const { return at_; }

    // R[dial] / 60 * 2^19 / 24000: phase units a counter unit, in the firmware's order.
    static double rateOf(int dial) {
        return double(arp_fw::kRate[std::clamp(dial, 0, 127)]) / 60.0 * 524288.0 / 24000.0;
    }

private:
    static constexpr double kWrap = 68719476736.0;   // 2^36
    std::uint64_t start_ = 0, pendingStart_ = 0;     // [0x20], [0x28]
    double rate_ = 0.0, pendingRate_ = 0.0;          // [0x30], [0x38]
    int state_ = 0;                                  // [0x40]
    double phase_ = 0.0;                             // [0x48]
    std::uint64_t at_ = 0;                           // [0x50]
};

// One event of the player: a note-on (the arp note `index` of the walk) or a note-off.
struct ArpEvent {
    bool on = false;
    std::uint32_t index = 0;
    std::uint32_t pan = 0;      // the record's pan, 0 C, 1 L, 2 R (arpLanes)
    bool accent = false;        // the record's acc == 1 (the pattern editor's)
};

// The lane switch a step's notes start with (analog-port ticket 17): the key word's two low bits
// are 3 - pan, 0x03 both lanes (C), 0x02 left only (L), 0x01 right only (R) (nd-matrix-1
// arp-pan-lanes.md, D175, VERIFIED run: the ARM's key word store and the voice record's lanes).
// The patterns hold no other code.
inline unsigned arpLanes(std::uint32_t pan) { return 3u - std::min(pan, 2u); }

// 0xC023B3EC: the pattern object's listener method, called with the clock's integer phase.
class ArpPlayer {
public:
    // The grid flag [obj+0xC]: a boot grid (true, the firmware's state) or a straight one; and the
    // subdivision, 0..8.
    void setGrid(bool boot, int division = arp_fw::kFreeGrid) {
        grid_ = &(boot ? arp_fw::kGrids<true> : arp_fw::kGrids<false>)[std::size_t(division)];
    }

    // The phase is about to jump: the next play() takes the grid point last crossed there, whatever was
    // last played. The firmware's player, which only ever moves on, takes the first in its window: after a
    // jump that can be the note-end before the step landed on.
    void jump() { jumped_ = true; }

    // `emit(const ArpEvent&)` receives the events of this call, in order.
    template <class Emit>
    void play(std::uint64_t phase, const ArpPattern& pattern, Emit&& emit) {
        const auto lo = std::uint32_t(phase), hi = std::uint32_t(phase >> 32);
        const std::uint32_t p = lo & 0x1FFFFFu;
        const bool wrapped = jumped_ || prev_ > p;
        int hit = -1;
        for (int k = 0; k < grid_->points; ++k) {
            const std::uint64_t g = grid_->at[std::size_t(k)];
            if (!wrapped && g <= prev_) continue;
            if (g > p) continue;
            if (p < g + 0x10000u) {
                hit = k;
                if (!jumped_) break;
            }
        }
        prev_ = p;
        jumped_ = false;
        if (hit < 0) return;
        const std::uint32_t cycle = (lo >> 21) | (hi << 11);
        const std::uint32_t n = cycle * std::uint32_t(grid_->points) + std::uint32_t(hit);
        const auto slots = std::uint32_t(pattern.slots);
        const std::uint32_t quotient = n / slots, slot = n % slots;
        const std::uint8_t* rec = pattern.record[slot];
        const std::uint32_t type = rec[0];
        ArpEvent ev{.on = type != 3, .index = pattern.ticks * quotient + rec[1], .pan = rec[2], .accent = rec[3] == 1};
        const bool retrigger = (slot == 0 && sounding_ && type != 3) || (type == 1);
        if (!retrigger && type == 2) return;
        if (retrigger) {
            // the pseudo event the listeners read as a note-off, then the note-on (GATE mode,
            // [obj+0x28], skips the pseudo event: not ported)
            emit(ArpEvent{});
            ev.on = true;
        }
        emit(ev);
        sounding_ = ev.on;
    }

    // The clock restarts (0xC023C984), the caller releasing the sounding step: step 0 at phase 0.
    void restart() {
        sounding_ = false;
        prev_ = 0x1FFFFFu;   // the cycle's last phase: 0 wraps it, as it does any the firmware's has reached
    }

private:
    const arp_fw::Grid* grid_ = &arp_fw::kGrids<true>[arp_fw::kFreeGrid];  // [obj+0x10]
    std::uint32_t prev_ = 0;                         // [obj+0x14]
    bool jumped_ = false;                            // the host's, not the firmware's
    bool sounding_ = false;                          // [obj+0xBC]
};

// RANGE (0xC011BC50): the stored value 0..127 to the whole octaves [eng+0x848] and the notes of
// a partial octave [eng+0x84C] above the keys.
struct ArpRange {
    int octaves = 0;
    int partial = 0;
};
inline ArpRange arpRange(int value) {
    const auto v = std::uint32_t(std::clamp(value, 0, 127));
    return {.octaves = int(v >> 5), .partial = v <= 0x5F ? int((v >> 3) & 3) : 0};
}

// The walk's mode, the engine object's [0x28] (the direction [0x20] and ZIG ZAG [0x2C] are
// arp_walk.h's).
enum class ArpMode { Arp = 0, Poly = 1 };

// A step's notes: a pool note and the key it comes from (its velocity is the key's).
struct ArpNote {
    int note = 0;
    int key = 0;
};
inline constexpr int kArpVoicesMax = int(std::tuple_size_v<decltype(ArpWalkOutput::index)>);   // 0x80

// 0xC01E81DC with the walk 0xC01DC280: the notes of arp step `step` over `keys` (n of them, in
// the order given), `range` octaves and partial notes above, at most `cap` of the walk's entries:
// the Glue listener passes 0x80, or 1 in POLY while the voice mode is MONO or LEGATO (the engine
// bytes [0x24] and [0x25], 0xC0123BB8; written by the Glue's voice-mode cases at 0xC011C544..,
// read in the listing). RANDOM draws once a step from `rng`. Returns the count written to `out`.
inline int arpStep(ArpMode mode, ArpDirection direction, bool zigzag, std::uint32_t step, const int* keys, int n,
                   ArpRange range, int cap, ArpRandom& rng, ArpNote* out) {
    if (n <= 0 || n > 0x7F) return 0;   // more than 127 keys: the firmware's capped branch, not ported
    const ArpWalkOutput walk = arpWalk({.direction = direction, .poly = mode == ArpMode::Poly, .zigzag = zigzag,
                                        .step = step, .notes = n, .octaves = range.octaves, .partial = range.partial},
                                       rng);
    // each entry is its key moved up its octave blocks, folded below 121 (the firmware's second
    // test of 120 after the fold, which skips the entry, cannot be met and is left out)
    const int count = std::min(walk.count, cap);
    for (int v = 0; v < count; ++v) {
        const int key = keys[walk.index[std::size_t(v)] % n];
        int note = key + 12 * (walk.index[std::size_t(v)] / n);
        if (note > 120) note -= 12 * ((note - 120) / 12 + 1);
        out[v] = {.note = note, .key = key};
    }
    return count;
}

// The host sample of tick k at `sampleRate` samples a second: the nearest to 16 k / 24000 s.
inline std::uint64_t arpSampleOf(std::uint64_t k, int sampleRate) {
    return (2 * arp_fw::kCallUnits * k * std::uint64_t(sampleRate) + arp_fw::kUnitsPerSecond)
           / (2 * arp_fw::kUnitsPerSecond);
}

// The arpeggiator of the SYNTH section: the keys it walks, the clock and the player, and the
// steps it hands on as timed note events.
class Arpeggiator {
public:
    struct Settings {
        bool run = false;                          // ARP RUN
        ArpMode mode = ArpMode::Arp;               // ARP, POLY
        ArpDirection direction = ArpDirection::Up; // the walk's code (arpDirectionFromPanel)
        bool zigzag = false;                       // ZIG ZAG
        int rate = 54;                             // RATE, the dial's 0..127 (54: 120 BPM)
        bool clock = false;                        // MST CLK: RATE picks a subdivision of the Master Clock
        int range = 0;                             // RANGE, 0..127
        int pattern = 0;                           // 0 PATTERN off, 1..28 the presets
        bool monoVoice = false;                    // the section's VOICE on MONO or LEGATO
        bool kbSync = false;                       // KB SYNC
    };

    // The host's rate, an integer of samples a second. Restarts the counter and the clock.
    void prepare(int sampleRate) {
        sampleRate_ = std::max(1, sampleRate);
        sample_ = 0;
        call_ = 0;
        clock_ = ArpClock();
        player_ = {};
        settings_.run = false;   // the next set() switches it on
        dial_ = -1;
        keys_ = {};
        sounding_ = 0;
    }

    // RUN switched, or the mode under it (the Glue's 0xC011DD78, the engine's 0xC01E8518):
    // `release(note)` receives the sounding step's note-offs, from its last voice down, then
    // `allOff()` the voices' all-notes-off. The pool stays; with RUN on the pattern restarts.
    template <class Release, class AllOff>
    void set(const Settings& s, Release&& release, AllOff&& allOff) {
        const bool same = s.run == settings_.run && (!s.run || s.mode == settings_.mode);
        settings_ = s;
        settings_.pattern = std::clamp(s.pattern, 0, kArpPatterns - 1);
        settings_.rate = std::clamp(s.rate, 0, 127);
        if (same) return;
        stop(release);
        allOff();
        if (settings_.run && !settings_.clock) restart();
    }

    // A key goes down (0xC01DCD04) or up (0xC01DCBA0): into or out of the pool, RUN on or off.
    // With RUN off it passes on to the voices, `pass(note, velocity)` and `pass(note)`; with RUN on
    // a key-up releases nothing, the last one included. Under KB SYNC the first key down restarts the
    // pattern, `release(note)` receiving the sounding step's note-offs.
    template <class Pass, class Release>
    void keyDown(int note, int velocity, Pass&& pass, Release&& release) {
        const bool restarts = settings_.kbSync && !settings_.clock && !keys_.any();
        keys_.press(note, velocity);
        if (!settings_.run) pass(note, velocity);
        if (!restarts) return;
        restart();
        stop(release);
    }
    template <class Pass>
    void keyUp(int note, Pass&& pass) {
        keys_.lift(note);
        if (!settings_.run) pass(note);
    }
    // Where the Master Clock is at the next sample run, in quarter notes, and how far it moves a
    // sample; `jumped` when it did not come there by itself. Given before each block; MST CLK reads it.
    void setClock(double beats, double perSample, bool jumped) {
        beats_ = beats;
        perSample_ = perSample;
        if (jumped && settings_.clock) player_.jump();
    }
    // Host samples to the next tick, its own included: a run() of as many reaches it, and no
    // further one (ticket 19: the layers' arpeggiators step together).
    [[nodiscard]] int untilTick() const { return int(arpSampleOf(call_, sampleRate_) - sample_) + 1; }
    // the keys walked
    const KeyState& pool() const { return keys_; }
    // Every key up; the section releases what sounds (its own allNotesOff).
    void allNotesOff() {
        keys_.clear();
        sounding_ = 0;
    }

    // One event of the player, as the Glue listener 0xC0123A18 hands it on: a note-off releases
    // the voice list to `off(note)`; a note-on, while RUN is on, plays the step's notes to
    // `on(note, velocity, lanes)`, lanes the step's switch (arpLanes).
    template <class On, class Off>
    void play(const ArpEvent& ev, On&& on, Off&& off) {
        if (!ev.on) {
            stop(off);
            return;
        }
        if (!settings_.run) return;
        int held[128];
        int n = 0;
        for (int k = 0; k < 128; ++k)
            if (keys_.down(k)) held[n++] = k;
        // every note of the step sounds; the engine's voice list keeps those it has room for
        // (0xC01E82E4), and a note-off empties it
        const int cap = settings_.mode == ArpMode::Poly && settings_.monoVoice ? 1 : kArpVoicesMax;
        std::array<ArpNote, kArpVoicesMax> step;
        const int count = arpStep(settings_.mode, settings_.direction, settings_.zigzag, ev.index, held, n,
                                  arpRange(settings_.range), cap, rng_, step.data());
        for (int v = 0; v < count; ++v) {
            on(step[std::size_t(v)].note, keys_.velocity(step[std::size_t(v)].key), arpLanes(ev.pan));
            if (sounding_ < int(notes_.size())) notes_[std::size_t(sounding_++)] = step[std::size_t(v)];
        }
    }

    // Advances `frames` host samples. Each step's notes go to `on(offset, note, velocity, lanes)`
    // and `off(offset, note)` (the section's trigger and untrigger), `offset` the sample of this
    // run they fall on, in time order.
    template <class On, class Off>
    void run(int frames, On&& on, Off&& off) {
        const std::uint64_t end = sample_ + std::uint64_t(std::max(0, frames));
        for (std::uint64_t at; (at = arpSampleOf(call_, sampleRate_)) < end; ++call_) {
            const int offset = int(at - sample_);
            const auto call = [&](std::uint64_t phase) {
                player_.play(phase, kArpPattern[settings_.pattern], [&](const ArpEvent& ev) {
                    play(ev, [&](int note, int velocity, unsigned lanes) { on(offset, note, velocity, lanes); },
                         [&](int note) { off(offset, note); });
                });
            };
            if (settings_.clock) {
                dial_ = -1;   // the free clock stands still, and goes on from its phase when it is back
                player_.setGrid(true, fx::clock_law::division(settings_.rate, fx::clock_law::kArpDivisions));
                call(std::uint64_t(std::int64_t(std::floor((beats_ + offset * perSample_) * 0x1p19))));
                continue;
            }
            updateRate();
            if (clock_.tick(arp_fw::kCallUnits * call_)) call(clock_.phase());
        }
        beats_ += double(end - sample_) * perSample_;
        sample_ = end;
    }

private:
    // The Glue's rate update falls between two ticks: placed at the previous one's counter
    // (ASSUMED), so the tick after it moves the phase a whole call.
    void updateRate() {
        if (dial_ == settings_.rate) return;
        dial_ = settings_.rate;
        player_.setGrid(true);
        clock_.setDial(dial_, arp_fw::kCallUnits * call_ - arp_fw::kCallUnits);
    }
    // Step 0 at the next tick, at the rate set() gave. The layer's own clock's alone: on MST CLK the pattern
    // hangs on the Master Clock and not on it (0xC02421FC), so neither KB SYNC nor RUN restarts it there, and
    // Keyboard Sync does, by setClock() (VERIFIED run for a first key, tests/golden/clock_reset_arm.h; RUN's
    // 0xC011E6B8 goes through the same clock, read).
    void restart() {
        updateRate();
        clock_.restart();
        player_.restart();
    }
    // The listener's note-off (0xC0123A18): the voice list from its last entry down.
    template <class Release>
    void stop(Release&& release) {
        for (int v = sounding_ - 1; v >= 0; --v) release(notes_[std::size_t(v)].note);
        sounding_ = 0;
    }

    Settings settings_;
    int sampleRate_ = 48000;
    std::uint64_t sample_ = 0;   // host samples run
    std::uint64_t call_ = 0;     // the next tick
    int dial_ = -1;              // the dial the clock runs at; -1 before the first update
    double beats_ = 0.0, perSample_ = 0.0;   // the Master Clock's position at sample_, and its step
    ArpClock clock_;
    ArpPlayer player_;
    ArpRandom rng_;              // RANDOM's generators: seeded once, as the firmware at boot
    KeyState keys_;              // the pool: the keys walked, those KB HOLD keeps among them
    std::array<ArpNote, 2 * kArpVoicesMax> notes_{};
    int sounding_ = 0;           // the notes of the steps since the last note-off
};

}  // namespace nordvst::synth
