#pragma once
// The soft and sostenuto pedals (nord-plugin ticket 25), as the settings page assigns them to CC 67 and
// CC 66 (Settings.h). Framework-free, tested by tests/settings_test.cpp.
//
// Neither is the firmware's: the Stage 4's were not traced. Una Corda is nd-matrix-1's gain on a PIANO
// note started with the pedal down (crates/nord-core/src/piano.rs, `una_corda_scale`, tagged ASSUMED
// there), taken by the user's decision of 2026-12-19. Sostenuto is the pedal's usual behaviour (the MIDI
// 1.0 specification's CC 66): the keys down when it goes down sound on after their key-up until it comes
// up; a key pressed after it went down is not held.

#include "Settings.h"

#include <array>
#include <bitset>

namespace nordvst::pedals {

inline constexpr float kUnaCorda = 0.76f;   // nd-matrix-1's, ASSUMED

class Sostenuto {
public:
    /** A key down on MIDI channel `channel` (1..16). */
    void keyDown(int channel, int key) { down_[index(channel)].set(std::size_t(key)); }
    /** A key up: true when the pedal holds it, its key-up to come when the pedal is released. */
    bool keyUp(int channel, int key) {
        const auto c = index(channel), k = std::size_t(key);
        down_[c].reset(k);
        if (!on_ || !held_[c].test(k)) return false;
        waiting_[c].set(k);
        return true;
    }
    /** The pedal down: the keys down now are held. A press while it is down changes nothing. */
    void press() {
        if (on_) return;
        on_ = true;
        held_ = down_;
    }
    /** The pedal up: `up(channel, key)` for each held key that went up meanwhile and is not down again. */
    template <class Up>
    void release(Up&& up) {
        if (!on_) return;
        on_ = false;
        for (int c = 0; c < kChannels; ++c)
            for (std::size_t k = 0; k < kKeys; ++k)
                if (waiting_[std::size_t(c)].test(k) && !down_[std::size_t(c)].test(k)) up(c + 1, int(k));
        held_ = {};
        waiting_ = {};
    }
    /** Every key forgotten, the pedal up (a panic, a prepare). */
    void clear() { *this = {}; }

private:
    static constexpr int kChannels = settings::kChannels;
    static_assert((kChannels & (kChannels - 1)) == 0, "index() masks the channel");
    static constexpr std::size_t kKeys = 128;
    static std::size_t index(int channel) { return std::size_t((channel - 1) & (kChannels - 1)); }
    std::array<std::bitset<kKeys>, kChannels> down_{}, held_{}, waiting_{};
    bool on_ = false;
};

}  // namespace nordvst::pedals
