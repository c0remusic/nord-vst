#pragma once
// The settings page (nord-plugin ticket 25), after the Stage 4's menus (manual pp. 57 to 63): what it
// sets and where each setting is kept. Framework-free, tested by tests/settings_test.cpp.
//
// Decided by the user on 2026-12-19: the layers' outputs and MIDI channels are the project's (they
// follow the host's routing of the track); the pedals' roles, the window's size and the sound folder
// hold for every instance. A layer on its own output leaves the GLOBAL bus and keeps its own effects;
// MASTER LEVEL acts on every output.

#include "Places.h"

#include <algorithm>
#include <array>
#include <string>
#include <string_view>

namespace nordvst::settings {

inline constexpr int kLayers = places::kCount;   // places::kPlaces' order, which is fx::Rack's
inline constexpr int kChannels = 16;

/** Saved with the host's project. */
struct Project {
    std::array<int, kLayers> channel{};   // 0: every channel, else 1..16 (the Stage 4's MIDI 4 and 5)
    std::array<bool, kLayers> apart{};    // the layer on its own stereo output (Output 4 and 5)
    bool operator==(const Project&) const = default;
};

/** What a pedal does (the Stage 4's Triple Pedal Function, manual p. 60, of its list the functions this
    plugin has). */
enum class Role { unaCorda, sostenuto, pump, off };
inline constexpr std::array<std::string_view, 4> kRoleNames{"Una Corda", "Sostenuto", "Pump", "Off"};

/** The window's width, in percent of the default's. */
inline constexpr std::array<int, 4> kScales{75, 100, 125, 150};

/** Held for every instance. */
struct Global {
    Role left = Role::unaCorda;     // CC 67, the Triple Pedal's left (its default)
    Role middle = Role::sostenuto;  // CC 66, its middle
    int scale = 1;                  // of kScales
    std::string folder;             // the sound folder; empty: Documents\Nord VST
    // FOLLOW FOCUS, on its key and no page: a setting of the firmware's too (kFxFollowEnable), off there until
    // turned on; on here, as the plugin was before the key did anything
    bool followFx = true;
    bool operator==(const Global&) const = default;
};

/** The pedals whose role the page sets: their controller numbers, left then middle. */
inline constexpr std::array<int, 2> kPedalControllers{67, 66};

/** Whether a layer set to `channel` plays a message on MIDI channel `midiChannel` (1..16). */
[[nodiscard]] constexpr bool heard(int channel, int midiChannel) { return channel == 0 || channel == midiChannel; }

// --- the pages ---

enum class Page { system, midi, pedal, output, about };
inline constexpr int kPages = int(Page::about) + 1;
inline constexpr std::array<std::string_view, kPages> kTitles{"SYSTEM", "MIDI", "PEDAL", "OUTPUT", "ABOUT"};

/** What a page's settings reach: this project, or every instance. */
[[nodiscard]] constexpr std::string_view scope(Page p) {
    return p == Page::midi || p == Page::output ? "Project" : p == Page::about ? "" : "Global";
}

/** SYSTEM's rows. */
enum SystemRow { kWindow, kFolder };
/** Whether row `row` is chosen in a file dialog (the sound folder) rather than stepped. */
[[nodiscard]] constexpr bool isFolder(Page p, int row) { return p == Page::system && row == kFolder; }

[[nodiscard]] constexpr int rows(Page p) {
    switch (p) {
    case Page::system: return kFolder + 1;
    case Page::midi:
    case Page::output: return kLayers;
    case Page::pedal: return int(kPedalControllers.size());
    case Page::about: return 0;
    }
    return 0;
}

[[nodiscard]] inline std::string rowName(Page p, int row) {
    switch (p) {
    case Page::system: return row == kWindow ? "Window" : "Folder";
    case Page::midi:
    case Page::output: return places::kPlaces[row].name;
    case Page::pedal: return "CC" + std::to_string(kPedalControllers[std::size_t(row)]) + (row == 0 ? " Left" : " Middle");
    case Page::about: return {};
    }
    return {};
}

/** What the page shows of row `row`; `folder` the sound folder as it is to be read. */
[[nodiscard]] inline std::string rowValue(Page p, int row, const Project& project, const Global& global, const std::string& folder) {
    const auto i = std::size_t(row);
    switch (p) {
    case Page::system: return row == kWindow ? std::to_string(kScales[std::size_t(global.scale)]) + " %" : folder;
    case Page::midi: return project.channel[i] == 0 ? "All" : "Ch " + std::to_string(project.channel[i]);
    case Page::pedal: return std::string(kRoleNames[std::size_t(row == 0 ? global.left : global.middle)]);
    case Page::output: return project.apart[i] ? "Separate" : "Main";   // the host names that output after its layer
    case Page::about: return {};
    }
    return {};
}

/** Row `row`'s value a step on (`direction` 1) or back (-1), held at its ends. The sound folder has no
    steps (it is chosen in a file dialog): false for it, and for a page without rows; true otherwise,
    the value moved or already at its end. */
inline bool step(Page p, int row, int direction, Project& project, Global& global) {
    const auto i = std::size_t(row);
    const auto moved = [direction](int v, int last) { return std::clamp(v + direction, 0, last); };
    switch (p) {
    case Page::system:
        if (isFolder(p, row)) return false;
        global.scale = moved(global.scale, int(kScales.size()) - 1);
        return true;
    case Page::midi: project.channel[i] = moved(project.channel[i], kChannels); return true;
    case Page::pedal: {
        auto& role = row == 0 ? global.left : global.middle;
        role = Role(moved(int(role), int(kRoleNames.size()) - 1));
        return true;
    }
    case Page::output: project.apart[i] = direction > 0; return true;
    case Page::about: return false;
    }
    return false;
}

}  // namespace nordvst::settings
