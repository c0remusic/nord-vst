#pragma once
// The keys down on a keyboard and each one's note-on velocity (analog-port ticket 14 prefactor),
// with the two rules MONO and LEGATO read off them: LO / HI's priority (outranked) and the key a
// released mono voice goes back to (fallback), both VERIFIED (unicorn run:
// tools/ndm1_held_keys_oracle.py). The SYNTH section keeps them for the keys it plays; the arpeggiator
// keeps one for the keys it walks, in pitch order (ticket 14's decision 3).

#include <algorithm>
#include <array>
#include <cstddef>
#include <utility>

namespace nordvst::synth {

class KeyState {
public:
    // LO / HI (Shift + VOICE): the last key pressed, the lowest, the highest
    static constexpr int kLast = 0, kLo = 1, kHi = 2;

    // A note outside 0..127 is no key: ignored. (The section's passage test lifts note -12, which
    // wrote a byte before the old keyDown_ array, into padding; inside this type it reached the
    // section's voice clock.)
    void press(int note, int velocity) {
        if (!key(note)) return;
        down_[std::size_t(note)] = true;
        velocity_[std::size_t(note)] = velocity;
    }
    void lift(int note) {
        if (key(note)) down_[std::size_t(note)] = false;
    }
    void clear() { down_.fill(false); }

    bool down(int note) const { return key(note) && down_[std::size_t(note)]; }
    bool any() const { return std::find(down_.begin(), down_.end(), true) != down_.end(); }
    // the note-on velocity of `note`'s last press
    int velocity(int note) const { return velocity_[std::size_t(note)]; }

    // LO (HI): a key below (above) `note` keeps MONO's voice.
    bool outranked(int note, int priority) const {
        if (!key(note)) return false;
        const auto down = down_.begin();
        if (priority == kLo) return std::find(down, down + note, true) != down + note;
        if (priority == kHi) return std::find(down + note + 1, down_.end(), true) != down_.end();
        return false;
    }

    // The key MONO goes back to: the lowest under LO, the highest under HI, and under LAST `before`, the note played
    // before the one that ends, else the highest; -1 for none. No order of the keys is kept: the ARM holds the last two
    // notes (0xC056374C, 0xC056378C, a word a layer; note-off 0xC01DF800, LAST's choice at 0xC01DFB54) and the keys
    // down with their lowest and highest (0xC01EC418).
    int fallback(int priority, int before) const {
        if (priority == kLast && down(before)) return before;
        int best = -1;
        for (int n = 0; n < 128; ++n)
            if (down_[std::size_t(n)] && (best < 0 || priority != kLo)) best = n;
        return best;
    }

private:
    static bool key(int note) { return note >= 0 && note < 128; }

    std::array<bool, 128> down_{};
    std::array<int, 128> velocity_{};
};

// The note each key down on a layer plays, TRANSPOSE (and PIANO's OCTAVE) in it as it was at its key-down,
// so that its key-up ends that one wherever they have moved to since. Two keys can come to one note: the
// second starts nothing, and the first of the two to come up ends it, the other then nothing (VERIFIED,
// unicorn run: tools/ndm1_transpose_oracle.py).
class KeyNotes {
public:
    KeyNotes() { clear(); }

    // `key` goes down on `note` (0..127 both): the note to start, -1 for none. The same key down again
    // is passed on, for the layer to judge (a host's overlapping notes; the firmware drops it).
    int down(int key, int note) {
        const bool again = at(key) == note;
        note_[std::size_t(key)] = note;
        if (sounds_[std::size_t(note)] && !again) return -1;
        sounds_[std::size_t(note)] = true;
        return note;
    }
    // `key` comes up: the note to end, -1 for none.
    int up(int key) {
        const int note = std::exchange(note_[std::size_t(key)], -1);
        return note >= 0 && std::exchange(sounds_[std::size_t(note)], false) ? note : -1;
    }
    // the note `key` went down on, -1 for a key that is up
    int at(int key) const { return note_[std::size_t(key)]; }
    void clear() { note_.fill(-1), sounds_.fill(false); }

private:
    std::array<int, 128> note_;
    std::array<bool, 128> sounds_;
};

// KB HOLD, a filter on the SYNTH section's keys upstream of both the arpeggiator and the voices
// (the Stage 4's filter, vtable 0xC02BBC04, built at 0xC0123340 and wired in front of the arp
// engine at 0xC01233BC..0xC01234A4): with hold on, a key-up is swallowed, RUN on or off. The keys held
// go up at the next first key-down, and at hold off those no longer down. It knows notes, behind KeyNotes:
// with two keys on one, the first to come up counts it as up, the other still down (VERIFIED all, unicorn run:
// tools/ndm1_arp_oracle.py's key paths, tools/ndm1_transpose_oracle.py).
class KbHold {
public:
    // `up(note)` receives each held key it frees.
    template <class Up>
    void set(bool on, Up&& up) {
        if (on_ && !on) free(up);
        on_ = on;
    }
    // true for a note held since its key came up: its layer plays it again, beside the voice it has
    template <class Up>
    bool keyDown(int note, Up&& up) {
        if (!down_.any()) free(up);
        const bool again = held_.down(note) && !down_.down(note);
        down_.press(note, 0);
        held_.press(note, 0);
        return again;
    }
    // true when the key-up passes on
    bool keyUp(int note) {
        down_.lift(note);
        if (on_) return false;
        held_.lift(note);
        return true;
    }
    void clear() {
        down_.clear();
        held_.clear();
    }

private:
    template <class Up>
    void free(Up&& up) {
        for (int k = 0; k < 128; ++k)
            if (held_.down(k) && !down_.down(k)) {
                held_.lift(k);
                up(k);
            }
    }

    bool on_ = false;
    KeyState down_;   // the keys down
    KeyState held_;   // the keys passed on down and not up
};

}  // namespace nordvst::synth
