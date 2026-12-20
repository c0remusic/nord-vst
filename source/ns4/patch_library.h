#pragma once
// The patch library: every program and section preset the plugin can open, by source, each at its
// place on the Stage 4's grid (patch-nav spec, decisions 2 to 5 and 10; ticket 02).
//
// Sources: "Usine", the RevK factory in the content folder (content/ns4p/revk, content/ns4n/revk,
// content/ns4y/revk; revh, an older copy of the same programs, is not listed), read only; then one
// source per first-level subfolder of the patch folder (Documents\Nord VST), in name order; then
// "Divers" for the files at its root. A folder holding no patch is no source.
//
// In a source, each kind (programs: .ns4p and .nordprog; piano presets: .ns4n; synth presets:
// .ns4y) is a grid of banks of kSlotsPerBank slots, and a file sits at the place its CBIN header
// gives (slot.h). Files are taken in name order: one whose place another already holds, or that has
// none (a .nordprog), goes to the first free slot, from bank A. Programs always have banks A..H;
// presets as many banks as their files reach. A grid grows a bank when it is full, so no file is
// dropped.
//
// Framework-free: the editor calls scanLibrary when it opens, on a worker, and when the browser closes.

#include "ns4/slot.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace nordvst::ns4 {

using Bank = std::array<std::filesystem::path, kSlotsPerBank>;   // an empty path: an empty slot
using Grid = std::vector<Bank>;

struct Source {
    std::string name;
    bool readOnly = false;
    std::array<Grid, kPatchKinds> grids;   // by PatchKind

    [[nodiscard]] const Grid& of(PatchKind kind) const { return grids[std::size_t(kind)]; }
};

// The place a patch says it holds. The caller's reads a `.nordprog` too (the plugin's own program, its
// state as JUCE writes it; patch-nav ticket 08), and may know a file by the size and time its entry has.
using SlotReader = std::function<std::optional<Slot>(const std::filesystem::directory_entry&)>;
// A Nord file's, from its header; none for a `.nordprog`.
[[nodiscard]] inline std::optional<Slot> headerSlot(const std::filesystem::directory_entry& e) { return readSlot(e.path()); }

namespace detail {

// `files` (one kind) on a grid: each at its place unless taken, then the rest at the first free slots.
inline Grid place(std::vector<std::filesystem::directory_entry> files, PatchKind kind, const SlotReader& slotOf) {
    std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) {
        return a.path().filename() != b.path().filename() ? a.path().filename() < b.path().filename() : a < b;
    });
    Grid grid(kind == PatchKind::program ? std::size_t(kProgramBanks) : 0);
    std::vector<std::filesystem::path> unplaced;
    for (const auto& f : files) {
        auto at = slotOf(f);
        // a header of another kind places nothing; presets' banks are bounded as programs' are
        // (ASSUMED: the manual gives no preset bank count; the factory uses 6), so a stray header
        // cannot grow the grid to 65 535 banks
        if (at && (at->kind != kind || at->bank < 0 || at->bank >= kProgramBanks || at->slot < 0 || at->slot >= kSlotsPerBank))
            at.reset();
        if (at && std::size_t(at->bank) >= grid.size()) grid.resize(std::size_t(at->bank) + 1);
        if (at && grid[std::size_t(at->bank)][std::size_t(at->slot)].empty())
            grid[std::size_t(at->bank)][std::size_t(at->slot)] = f;
        else
            unplaced.push_back(f);
    }
    std::size_t bank = 0, slot = 0;
    for (const auto& f : unplaced) {
        for (;; ++slot) {
            if (slot == std::size_t(kSlotsPerBank)) slot = 0, ++bank;
            if (bank == grid.size()) grid.emplace_back();
            if (grid[bank][slot].empty()) break;
        }
        grid[bank][slot] = f;
    }
    return grid;
}

// `visit` on each entry of `folder` (to any depth when `deep`), skipping what cannot be read: a scan
// of the user's folder never throws.
template <typename Visit>
void forEachEntry(const std::filesystem::path& folder, bool deep, Visit visit) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!fs::is_directory(folder, ec)) return;
    const auto walk = [&](auto it) {
        for (; !ec && it != decltype(it){}; it.increment(ec)) visit(*it);
    };
    if (deep)
        walk(fs::recursive_directory_iterator(folder, fs::directory_options::skip_permission_denied, ec));
    else
        walk(fs::directory_iterator(folder, fs::directory_options::skip_permission_denied, ec));
}

// The source named `name` holding every patch in `folders` (searched to any depth when `deep`);
// none when they hold no patch.
inline std::optional<Source> source(std::string name, const std::vector<std::filesystem::path>& folders, bool deep,
                                    bool readOnly, const SlotReader& slotOf) {
    namespace fs = std::filesystem;
    std::array<std::vector<fs::directory_entry>, kPatchKinds> found;
    bool any = false;
    for (const auto& folder : folders)
        forEachEntry(folder, deep, [&](const fs::directory_entry& e) {
            std::error_code ec;
            if (const auto kind = patchKind(e.path()); kind && e.is_regular_file(ec)) {
                found[std::size_t(*kind)].push_back(e);
                any = true;
            }
        });
    if (!any) return {};
    Source s{std::move(name), readOnly, {}};
    for (std::size_t k = 0; k < found.size(); ++k) s.grids[k] = place(std::move(found[k]), PatchKind(k), slotOf);
    return s;
}

// The Wave 2 programs in `folder` (to any depth) as a program grid, read only: in the order of the
// place their CBIN header gives (bank, then slot: the Wave 2's banks hold 25), then by name, from
// bank A slot 1 on, with no gap; none when it holds none (wave2-port ticket 92).
inline std::optional<Source> wave2Source(std::string name, const std::filesystem::path& folder) {
    struct Entry {
        int bank, slot;
        std::filesystem::path path;
    };
    std::vector<Entry> found;
    forEachEntry(folder, true, [&](const std::filesystem::directory_entry& e) {
        std::error_code ec;
        if (e.path().extension() != ".nw2p" || !e.is_regular_file(ec)) return;
        std::array<std::uint8_t, kCbinPlaceEnd> head{};
        std::ifstream in(e.path(), std::ios::binary);
        if (!in.read(reinterpret_cast<char*>(head.data()), std::streamsize(head.size())) || cbinTag(head) != "nw2p") return;
        found.push_back({detail::le16(head, kCbinBankOffset), detail::le16(head, kCbinSlotOffset), e.path()});
    });
    if (found.empty()) return {};
    std::sort(found.begin(), found.end(), [](const Entry& a, const Entry& b) {
        return a.bank != b.bank ? a.bank < b.bank : a.slot != b.slot ? a.slot < b.slot : a.path.filename() < b.path.filename();
    });
    Source s{std::move(name), true, {}};
    Grid& grid = s.grids[std::size_t(PatchKind::program)];
    grid.resize(std::max(std::size_t(kProgramBanks), (found.size() + kSlotsPerBank - 1) / kSlotsPerBank));
    for (std::size_t i = 0; i < found.size(); ++i) grid[i / kSlotsPerBank][i % kSlotsPerBank] = found[i].path;
    return s;
}

}  // namespace detail

// The patch folder is the user's library (decided 2026-12-19): beside the bundles and the user's own
// patches, these folders hold the factory's, and the plugin reads them there before `content`.
inline constexpr std::array<std::string_view, 4> kLibraryFolders{"Usine", "Wave 2", "Samples", "Pianos"};

// Every source: Usine, then a "W2" source per folder of the Wave 2 programs (wave2-port ticket 92),
// each from the patch folder's library folder when there is one, else from `content` (ns4p/ns4n/ns4y
// revk, nw2p); then the patch folder's other folders (`patchFolder` may not exist). Each Stage patch
// is placed where `slotOf` says, by name where it says none.
[[nodiscard]] inline std::vector<Source> scanLibrary(const std::filesystem::path& content,
                                                     const std::filesystem::path& patchFolder,
                                                     const SlotReader& slotOf = headerSlot) {
    namespace fs = std::filesystem;
    std::vector<Source> sources;
    const auto add = [&](std::optional<Source> s) {
        if (s) sources.push_back(std::move(*s));
    };
    std::error_code ec;
    const auto usine = patchFolder / kLibraryFolders[0];
    add(fs::is_directory(usine, ec)
            ? detail::source("Usine", {usine}, true, true, slotOf)
            : detail::source("Usine", {content / "ns4p" / "revk", content / "ns4n" / "revk", content / "ns4y" / "revk"}, true, true, slotOf));
    const auto wave2Root = fs::is_directory(patchFolder / kLibraryFolders[1], ec) ? patchFolder / kLibraryFolders[1] : content / "nw2p";
    std::vector<fs::path> wave2;
    detail::forEachEntry(wave2Root, false, [&](const fs::directory_entry& e) {
        std::error_code ec;
        if (e.is_directory(ec)) wave2.push_back(e.path());
    });
    std::sort(wave2.begin(), wave2.end());
    for (const auto& f : wave2) add(detail::wave2Source("W2 " + f.filename().string(), f));
    std::vector<fs::path> subfolders;
    detail::forEachEntry(patchFolder, false, [&](const fs::directory_entry& e) {
        std::error_code ec;
        const auto name = e.path().filename().string();
        if (e.is_directory(ec) && std::find(kLibraryFolders.begin(), kLibraryFolders.end(), name) == kLibraryFolders.end())
            subfolders.push_back(e.path());
    });
    std::sort(subfolders.begin(), subfolders.end());
    for (const auto& f : subfolders) add(detail::source(f.filename().string(), {f}, true, false, slotOf));
    add(detail::source("Divers", {patchFolder}, false, false, slotOf));
    return sources;
}

// --- moving through a grid (ticket 03) -------------------------------------------------------
// The rack's keys and the screen's arrows step from the loaded patch's place; empty slots are
// skipped. With no place (the loaded patch is in no grid), a step starts before the grid's first
// slot, or after its last going back.

struct Place {
    int bank = 0, slot = 0;
    bool operator==(const Place&) const = default;
};

// Where `file` sits: its source, its kind and its place; none when no source lists it.
struct Found {
    std::size_t source;
    PatchKind kind;
    Place place;
};
[[nodiscard]] inline std::optional<Found> find(const std::vector<Source>& sources, const std::filesystem::path& file) {
    for (std::size_t s = 0; s < sources.size(); ++s)
        for (std::size_t k = 0; k < kPatchKinds; ++k) {
            const auto& grid = sources[s].grids[k];
            for (std::size_t b = 0; b < grid.size(); ++b)
                for (std::size_t i = 0; i < grid[b].size(); ++i)
                    if (grid[b][i] == file) return Found{s, PatchKind(k), {int(b), int(i)}};
        }
    return {};
}

namespace detail {
// The first filled slot of slots [first, first + count) of `bank`.
inline std::optional<Place> firstIn(const Grid& grid, int bank, int first, int count) {
    for (int i = first; i < first + count; ++i)
        if (!grid[std::size_t(bank)][std::size_t(i)].empty()) return Place{bank, i};
    return {};
}
}  // namespace detail

// The patch `direction` (+1 or -1) away over the whole grid, wrapping at its ends.
[[nodiscard]] inline std::optional<Place> stepPatch(const Grid& grid, std::optional<Place> from, int direction) {
    const int n = int(grid.size()) * kSlotsPerBank;
    const int start = from ? from->bank * kSlotsPerBank + from->slot : direction > 0 ? -1 : n;
    for (int k = 1; k <= n; ++k) {
        const int i = ((start + direction * k) % n + n) % n;
        if (!grid[std::size_t(i / kSlotsPerBank)][std::size_t(i % kSlotsPerBank)].empty())
            return Place{i / kSlotsPerBank, i % kSlotsPerBank};
    }
    return {};
}

// The first patch of the bank `direction` banks away that holds one, wrapping.
[[nodiscard]] inline std::optional<Place> stepBank(const Grid& grid, std::optional<Place> from, int direction) {
    const int n = int(grid.size());
    const int start = from ? from->bank : direction > 0 ? -1 : n;
    for (int k = 1; k <= n; ++k)
        if (const auto p = detail::firstIn(grid, ((start + direction * k) % n + n) % n, 0, kSlotsPerBank)) return p;
    return {};
}

// The first patch of the next page in `direction` that holds one, in the same bank (PAGE: page 8 wraps to
// page 1, and back); with no place, the first or last patch of the grid.
[[nodiscard]] inline std::optional<Place> stepPage(const Grid& grid, std::optional<Place> from, int direction) {
    if (!from) return stepPatch(grid, {}, direction);
    constexpr int pages = kSlotsPerBank / kSlotsPerPage;
    const int page = from->slot / kSlotsPerPage;
    for (int k = 1; k <= pages; ++k)
        if (const auto p = detail::firstIn(grid, from->bank, (page + (direction > 0 ? k : pages - k)) % pages * kSlotsPerPage, kSlotsPerPage)) return p;
    return {};
}

// The source called `name`; none when no source is.
[[nodiscard]] inline const Source* named(const std::vector<Source>& sources, const std::string& name) {
    for (const auto& s : sources)
        if (s.name == name) return &s;
    return nullptr;
}

// Where STORE writes a new program (patch-nav ticket 08): the first free slot of program bank
// `bank` of `grid`, then of the banks after it, wrapping; none when every bank is full. A bank
// `grid` does not reach is free.
[[nodiscard]] inline std::optional<Place> firstFree(const Grid& grid, int bank) {
    for (int k = 0; k < kProgramBanks; ++k) {
        const int b = (bank + k) % kProgramBanks;
        for (int i = 0; i < kSlotsPerBank; ++i)
            if (std::size_t(b) >= grid.size() || grid[std::size_t(b)][std::size_t(i)].empty()) return Place{b, i};
    }
    return {};
}

}  // namespace nordvst::ns4
