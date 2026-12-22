#pragma once
// The Master Clock (patch-nav ticket 21): the tempo and the position that what is on MST CLK reads,
// and the subdivisions its knobs pick there. Framework-free.
//
// The subdivisions are the Stage 4 firmware's (OS v1.66): a knob's byte v of 0..127 picks
// floor(count v / 128) of its list, the arpeggiator's nine (0xC011A5F0..0xC011A674), MOD 1's fifteen
// and the LFO's seventeen (the ARM's words under MST CLK, every byte of RATE:
// tools/ndm1_clock_sync_oracle.py, VERIFIED run). Their names are one sequence, its ends apart:
// MOD 1 4/1 .. 1/32 (pointers 0xC02CA918), the LFO 4/1 .. 1/64 (0xC02CA8B0), the arpeggiator
// 1/2 .. 1/32 (0xC02CA930).
//
// The DSPs read the position as a 32-bit word (PNO core 1 DM(0xB016C) for the LFO, FX core 1
// DM(0xC0C70) for MOD 1), times a multiplier the ARM writes for the subdivision: 2, 3, 4, 6 .. 512
// (VERIFIED run, tests/golden/clock_sync_arm.h). A wrap of the word is 32 quarter notes: the
// multiplier beside the name 1/4 is 32, and every other name agrees. That the word is 0 where the
// position is, a wave's cycle starting on the beat, is ASSUMED (nd-matrix-1 OQ36: its writer is not
// traced).
//
// The position: the Stage's is an internal counter; a host gives its own, in quarter notes, while it
// plays. ASSUMED, the plugin's own: stopped, the clock runs on from where it is, so an arpeggio goes
// on; the host's start, or a move of kSlack or more (a loop, a locate), is a jump to its position; a
// smaller difference (a tempo that moved inside the last block) is made up over the block, and the
// clock never goes back for it. A host's tempo is taken as it comes, 30..240 or not, for its position
// moves at it; DELAY alone holds it in the firmware's bounds (delay.h).
//
// Keyboard Sync (KBS, manual p. 40), the firmware's reset 0xC0243F54 (VERIFIED run,
// tests/golden/clock_reset_arm.h): the first key down puts the position at 0, always (On, stored 2) or when
// the position is a quarter note or more from where it was as every key went up (Soft, stored 1); never while
// the clock follows a MIDI clock that runs. ASSUMED: a host that plays is that MIDI clock. Which keys count:
// the caller's (PluginProcessor.cpp layerKey).
//
// TAP (p. 40), and DELAY's own (p. 50): one routine in the firmware, 0xC009F67C (VERIFIED run, OS v1.66,
// 2026-12-22; that its times are ms is read from its arguments, ASSUMED). From the fourth tap on, the mean of the
// last kKept intervals. A run ends kFirstPauseMs after its first tap; later, after twice the mean, kLeastPauseMs at least.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>

namespace nordvst::fx {

inline constexpr int kSlowestBpm = 30, kFastestBpm = 240;   // the program's own tempo (masterClockRate)

enum class KeySync { off, soft, on };   // the program's masterClockKbdSync, as 0xC023D488 takes it (VERIFIED run)

class MasterClock {
public:
    static constexpr double kSlack = 0.125;   // quarter notes: the arpeggiator's window for a late step (0x10000, arp.h)

    explicit MasterClock(double rate = 48000.0) : rate_(rate) {}

    double bpm = 120.0;        // this block's tempo
    double beats = 0.0;        // the position at its first frame, in quarter notes
    double perFrame = 0.0;     // and the quarter notes a frame
    bool jumped = false;       // the position jumped since this was last put out (by its reader)

    // The quarter notes a second of this block: perFrame in time.
    double perSecond() const { return perFrame * rate_; }

    // A block of `frames`: the host's tempo when it gives one above 0, its position while it
    // plays, else `programBpm` and the clock's own run.
    void block(std::optional<double> hostBpm, std::optional<double> hostBeats, double programBpm, int frames) {
        bpm = hostBpm && *hostBpm > 0.0 ? *hostBpm : programBpm;
        perFrame = bpm / 60.0 / rate_;
        beats = next_;
        if (hostBeats) {
            const double ahead = *hostBeats - beats;
            if (!playing_ || std::abs(ahead) >= kSlack) {
                beats = *hostBeats;
                jumped = true;
            } else if (frames > 0) {
                perFrame = std::max(0.0, perFrame + ahead / frames);
            }
        }
        playing_ = hostBeats.has_value();
        next_ = beats + frames * perFrame;
    }

    // Every key is up, or one goes down with none held, `offset` frames into the block: the second
    // returns whether it restarts the clock there (`beats` is then 0 at that frame).
    void keysUp(int offset) { lifted_ = beats + offset * perFrame; }
    bool keyDown(int offset, KeySync sync) {
        const double at = beats + offset * perFrame;
        if (playing_ || sync == KeySync::off || (sync == KeySync::soft && std::abs(at - lifted_) < 1.0)) return false;
        beats -= at;
        next_ -= at;
        return true;
    }

private:
    double rate_;            // frames a second
    double next_ = 0.0;      // the position after the block
    double lifted_ = 0.0;    // and where it was when every key went up
    bool playing_ = false;   // the host played in the last one
};

class TapTempo {
public:
    static constexpr double kFirstPauseMs = 1500.0, kLeastPauseMs = 500.0;
    static constexpr int kNeeded = 3, kKept = 4;   // intervals
    // A tap at `ms`: the time between taps, in ms, from the fourth of a run on.
    std::optional<double> tap(double ms) {
        if (ms - at_[0] > pause_) taps_ = 0;
        std::copy_backward(at_.begin(), at_.end() - 1, at_.end());
        at_[0] = ms;
        const int intervals = std::min(taps_++, kKept);
        pause_ = kFirstPauseMs;
        if (intervals == 0) return {};
        const double mean = (ms - at_[std::size_t(intervals)]) / intervals;
        pause_ = std::max(kLeastPauseMs, 2.0 * mean);
        return intervals >= kNeeded ? std::optional(mean) : std::nullopt;
    }

private:
    std::array<double, kKept + 1> at_{};   // the last taps, the newest first
    double pause_ = 0.0;                   // the longest wait for the next one of the run
    int taps_ = 0;
};

// The Master Clock's tempo of taps `ms` apart, in its list's 30..240.
inline int tappedBpm(double ms) { return int(std::lround(std::clamp(60000.0 / ms, double(kSlowestBpm), double(kFastestBpm)))); }

namespace clock_law {

inline constexpr int kArpDivisions = 9, kMod1Divisions = 15, kLfoDivisions = 17;

// Which of `count` subdivisions the byte v picks.
constexpr int division(int v, int count) { return std::clamp(v, 0, 127) * count / 128; }

// The LFO's and MOD 1's multiplier for subdivision d of their lists: its cycles in a wrap of the word.
constexpr std::uint32_t times(int d) { return (d % 2 != 0 ? 3u : 2u) << (d / 2); }

// The position's word: 2^32 is 32 quarter notes.
inline std::uint32_t word(double beats) { return std::uint32_t(std::int64_t(std::floor(beats * 0x1p27))); }

// The LFO's list; MOD 1's is its first fifteen, the arpeggiator's the nine from 1/2.
inline constexpr const char* kNames[kLfoDivisions] = {"4/1", "4/1T", "2/1", "2/1T", "1/1",   "1/1T", "1/2",   "1/2T", "1/4",
                                                      "1/4T", "1/8", "1/8T", "1/16", "1/16T", "1/32", "1/32T", "1/64"};
inline constexpr const char* const* kArpNames = kNames + 6;

}  // namespace clock_law

// The Master Clock's word as an LFO reads it, pass by pass. Each host block sets the position afresh, and
// the calls rendered ahead of it can have passed that by some frames: the word waits rather than go back,
// which the SYNTH LFO's S/H would read as a wrap, unless the position `jumped` there.
class ClockReader {
public:
    void set(double beats, double beatsPerSecond, bool jumped) {
        if (jumped) last_ = beats;
        beats_ = beats;
        perSecond_ = beatsPerSecond;
    }
    std::uint32_t next(double passesPerSecond) {
        last_ = std::max(last_, beats_);
        beats_ += perSecond_ / passesPerSecond;
        return clock_law::word(last_);
    }

private:
    double beats_ = 0.0, perSecond_ = 0.0, last_ = 0.0;
};

}  // namespace nordvst::fx
