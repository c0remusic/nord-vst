#pragma once
// The layers a sound is loaded on, in the order the MENU display and the browser list them: the one
// table of them, and what choosing one or turning it on and off changes. Framework-free.

#include "RackGesture.h"

#include <iterator>
#include <string>
#include <vector>

namespace nordvst::places {

struct Place {
    bool piano;
    int layer;            // in its section, 0 for A
    const char* letter;   // beside its section's icon
    const char* name;
    const char* on;       // its ON
};
inline constexpr Place kPlaces[] = {
    {true, 0, "A", "Piano A", "piano.a.on"},
    {true, 1, "B", "Piano B", "piano.b.on"},
    {false, 0, "A", "Synth A", "synth.a.on"},
    {false, 1, "B", "Synth B", "synth.b.on"},
    {false, 2, "C", "Synth C", "synth.c.on"},
};
inline constexpr int kCount = int(std::size(kPlaces));

/** The place of a section's layer `layer`. */
[[nodiscard]] constexpr int index(bool piano, int layer) {
    for (int i = 0; i < kCount; ++i)
        if (kPlaces[i].piano == piano && kPlaces[i].layer == layer) return i;
    return -1;
}

/** The places of a section, as indexes into kPlaces. */
[[nodiscard]] inline std::vector<int> ofSection(bool piano) {
    std::vector<int> found;
    for (int i = 0; i < kCount; ++i)
        if (kPlaces[i].piano == piano) found.push_back(i);
    return found;
}

/** Its section's ON. */
[[nodiscard]] inline const char* sectionOn(int place) { return rack::sectionOn(kPlaces[place].piano ? 0 : 1); }

/** Whether it plays: its ON and its section's. */
[[nodiscard]] inline bool lit(int place, const rack::Values& value) { return value(sectionOn(place)) > 0.5f && value(kPlaces[place].on) > 0.5f; }

/** A click on its square: off, or on; its section off, what its layer's button does (rack::wake). */
[[nodiscard]] inline std::vector<rack::Edit> toggled(int place, const rack::Values& value, const panel::Focus& focus) {
    if (lit(place, value)) return {{kPlaces[place].on, 0.0f}};
    if (value(sectionOn(place)) <= 0.5f) return rack::wake(rack::layerAt(kPlaces[place].on), focus.follow);
    return {{kPlaces[place].on, 1.0f}};
}

/** The place of a section its sounds go to: the layer PIANO FOCUS or SYNTH FOCUS chooses. */
[[nodiscard]] inline int target(bool piano, const panel::Focus& focus) {
    return index(piano, (piano ? focus.piano : focus.synth)[0] - 'a');
}

/** The one the panel is on. */
[[nodiscard]] inline int chosen(const panel::Focus& focus) { return target(focus.section == "piano", focus); }

/** Choosing it: the focus its layer's button gives (RackGesture.h); it turns nothing on. */
[[nodiscard]] inline std::vector<rack::Edit> choose(int place, const panel::Focus& focus) { return rack::layerFocus(kPlaces[place].on, focus.follow); }

}  // namespace nordvst::places
