#pragma once
// Nord's own category of a sample (.nsmp), type of a piano (.npno) and category of a program or
// section preset (.ns4p, .ns4n, .ns4y), as the Stage 4 firmware files them; the program browser
// groups the sounds by theirs. Every name carries the file offset of its
// string in the OS image (content/firmware/ns4_bank0_CODE.bin, address - 0xC0000000), and
// tests/category_test.cpp reads each one there, so no name is retyped from memory.

#include "ns4/cbin.h"
#include "nsmp/nsmp.hpp"
#include "npno/npno.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace nordvst::category {

struct Name {
    const char* text;
    std::uint32_t at;   // file offset of the firmware's string; 0 for the empty sub-name
};

// The sample category tree the firmware builds in its static initialiser (0xC0047A00..0xC0048200):
// 19 categories, each with its sub-categories, by the index the file's `cat` section stores.
struct SampleCategory {
    Name name;
    Name subs[8];
    int subCount;
};

inline constexpr Name kNone{"", 0};
inline constexpr Name kAcoustic{"Acoustic", 0x28390C}, kElectric{"Electric", 0x283918}, kSynth{"Synth", 0x2836A0},
    kSolo{"Solo", 0x2BF274}, kEnsemble{"Ensemble", 0x2BF254};

inline constexpr SampleCategory kSampleCategories[] = {
    {{"Undefined", 0x28382C}, {kNone}, 1},
    {{"Bass", 0x2D794C}, {kNone, kAcoustic, kElectric, kSynth}, 4},
    {{"Drums", 0x283840}, {kNone, kAcoustic, kElectric, {"Loops", 0x2839A4}}, 4},
    {{"Accordion/Harm", 0x283848}, {kNone, {"Accordion", 0x283958}, {"Harmonica", 0x283964}, {"Organ", 0x2FD254}}, 4},
    {{"Effects", 0x283864}, {kNone}, 1},
    {{"Guitar/Plucked", 0x283870}, {kNone, kAcoustic, kElectric, {"Traditional", 0x283944}}, 4},
    {{"Organ", 0x2FD254}, {kNone, {"Pipe", 0x283924}, {"Transistor", 0x28392C}, {"Tonewheel", 0x283938}}, 4},
    {{"Percussion", 0x28388C}, {kNone, {"Tuned", 0x283990}, {"Percussive", 0x283998}}, 3},
    {{"Piano", 0x283698}, {kNone, kAcoustic, kElectric, kSynth}, 4},
    {{"Strings", 0x2838A0}, {kNone, kSolo, kEnsemble, {"Analog", 0x2BF238}}, 4},
    {{"Synth", 0x2836A0},
     {{"Misc", 0x2838CC}, {"Pad", 0x283970}, {"FX", 0x28386C}, {"Bass", 0x2D794C}, {"Classic", 0x283974},
      {"Rhythmic", 0x2838F0}, {"Brass", 0x2838B0}, {"Lead", 0x283988}},
     8},
    {{"Choir", 0x2838A8}, {kNone, kSolo, kEnsemble}, 3},
    {{"Brass", 0x2838B0}, {kNone, kSolo, kEnsemble}, 3},
    {{"Orchestral", 0x2838B8}, {kNone}, 1},
    {{"Misc", 0x2838CC}, {kNone}, 1},
    {{"User", 0x2838D4}, {kNone}, 1},
    {{"Mellotron", 0x2838DC}, {kNone}, 1},
    {{"Rhythmic", 0x2838F0}, {kNone}, 1},
    {{"Wind", 0x283904}, {kNone, kSolo, kEnsemble}, 3},
};

// A sample's (category, sub-category): bytes 0 and 1 of its `cat` section, which every file of the
// library carries between `hdr` and `map` (816 of 816; bytes 2..7 are zero). None for a file
// without one. `data` may be the file's head: the walk stops at the first section it cannot hold.
[[nodiscard]] inline std::optional<std::pair<int, int>> sampleCode(nsmp::Bytes data) {
    const auto c = nsmp::parseCbin(data);
    if (!c.ok) return std::nullopt;
    for (const auto& s : nsmp::walkSections(data, c.body, data.size(), c.legacy))
        if (s.tag == "cat" && s.size >= 2) return std::make_pair(int(data[s.offset]), int(data[s.offset + 1]));
    return std::nullopt;
}

// The name the firmware gives (category, sub): "Strings Ensemble", or the category alone when its
// sub-name is empty; empty for a code outside the tree.
[[nodiscard]] inline std::string sampleName(int category, int sub) {
    if (category < 0 || category >= int(std::size(kSampleCategories))) return {};
    const auto& c = kSampleCategories[category];
    if (sub < 0 || sub >= c.subCount) return {};
    const std::string s = c.subs[sub].text;
    return s.empty() ? std::string(c.name.text) : std::string(c.name.text) + " " + s;
}

// The piano types, in the firmware's order: the labels its pointer table u32[6] at file 0x2472E4
// names.
inline constexpr std::uint32_t kPianoTypeLabels = 0x2472E4;
inline constexpr Name kPianoTypes[] = {{"Grand", 0x444BC4}, {"Upright", 0x444BCC}, {"Electric", 0x283918},
                                       {"Clav", 0x526464},  {"Digital", 0x2D7F60}, {"Misc", 0x2838CC}};
inline constexpr int kPianoMisc = 5;
// The firmware's type of each sound family 1..16, u32[16] at file 0x444CE8; the getter at
// 0xC023C270 reads it at family - 1 and gives Misc past its end.
inline constexpr std::uint32_t kPianoTypeTable = 0x444CE8;
inline constexpr int kPianoTypeOfFamily[16] = {0, 2, 2, 3, 0, 1, 3, 5, 5, 5, 5, 5, 5, 4, 4, 5};

// A piano's sound family: the byte at CNSP body + 0x18 (npno::kSoundClass), on 5.x files as on
// 6.x (the loader at 0xC00B85B0 copies it whatever the version). -1 for a file that is not one.
[[nodiscard]] inline int pianoFamily(nsmp::Bytes data) {
    const auto c = nsmp::parseCbin(data);
    if (!c.ok || c.tag != "npno" || data.size() <= c.body + npno::kSoundClass) return -1;
    return data[c.body + npno::kSoundClass];
}

// The type index (kPianoTypes) of sound family `family`.
[[nodiscard]] inline int pianoType(int family) {
    const unsigned f = unsigned(family - 1);   // family 0 wraps past the end, as the getter's compare
    return f < 16 ? kPianoTypeOfFamily[f] : kPianoMisc;
}

// The categories a program or a preset is stored under (the Stage 4's Cat sort): the code its file
// holds and the name the firmware gives it. The constructor at 0xC0246AAC makes a set per kind of
// patch (1 organ presets, 2 piano presets, any other: synth presets and programs), each name stored
// at slot `code` of the set; both tables are in the order it makes them.
struct PatchCategory {
    int code;
    Name name;
};
inline constexpr PatchCategory kPianoPresetCategories[] = {
    {21, {"Grand", 0x444BC4}}, {22, {"Upright", 0x444BCC}}, {23, {"Electric", 0x283918}}, {27, {"Clav", 0x526464}},
    {24, {"Digital", 0x2D7F60}}, {40, {"Misc", 0x2838CC}}, {17, {"<None>", 0x526454}}};
inline constexpr PatchCategory kPatchCategories[] = {
    {9, {"Piano Acoustic", 0x5263BC}}, {23, {"Piano Electric", 0x5263CC}}, {7, {"Organ/Acc", 0x5263DC}},
    {2, {"Wind/Brass", 0x5263E8}}, {47, {"Wind/Brass Solo", 0x5263F4}}, {11, {"Strings", 0x2838A0}},
    {48, {"Strings Solo", 0x2BF26C}}, {42, {"Guitar/Plucked", 0x283870}}, {3, {"Tuned Perc", 0x526404}},
    {13, {"Choir/Vocal", 0x526410}}, {1, {"Bass", 0x2D794C}}, {44, {"Synth Bass", 0x2BF27C}},
    {52, {"Synth Brass", 0x52641C}}, {45, {"Synth Classic", 0x2BF288}}, {6, {"Synth Lead", 0x2BF298}},
    {46, {"Synth Pad", 0x2BF2A4}}, {51, {"Synth Piano", 0x526428}}, {49, {"Synth Strings", 0x526434}},
    {30, {"Seq/Arp", 0x526444}}, {50, {"Mellotron", 0x2838DC}}, {41, {"Combi", 0x52644C}},
    {40, {"Misc", 0x2838CC}}, {14, {"User", 0x2838D4}}};

// kPatchCategories by name, as the Stage 4 lists categories (manual p. 41).
inline constexpr auto kProgramCategories = [] {
    auto by = std::to_array(kPatchCategories);
    std::sort(by.begin(), by.end(), [](const PatchCategory& a, const PatchCategory& b) { return std::string_view(a.name.text) < std::string_view(b.name.text); });
    return by;
}();

namespace detail {
[[nodiscard]] constexpr std::string_view named(std::span<const PatchCategory> set, int code) {
    for (const auto& c : set)
        if (c.code == code) return c.name.text;
    return {};
}
}  // namespace detail

// The category a program is stored under as `code`; empty for a code the programs' set does not name.
[[nodiscard]] constexpr std::string_view programCategory(int code) { return detail::named(kPatchCategories, code); }

// The category of a program, piano preset or synth preset, from its file's head; empty for another
// file, or a code its set does not name (17, none, in a program).
[[nodiscard]] inline std::string_view patchCategory(nsmp::Bytes head) {
    if (head.size() <= ns4::kCbinCategoryOffset) return {};
    const auto tag = ns4::cbinTag(head);
    std::span<const PatchCategory> set;
    if (tag == "ns4n") set = kPianoPresetCategories;
    if (tag == "ns4p" || tag == "ns4y") set = kPatchCategories;
    return detail::named(set, head[ns4::kCbinCategoryOffset]);
}

}  // namespace nordvst::category
