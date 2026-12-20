// The patch library (source/ns4/patch_library.h): the sources, and each patch at its place in its
// source's grids (patch-nav ticket 02).
//
//     patch_library_test <content>
//
// First on a folder the test builds, where every rule has a case: the factory's revk listed and
// its revh not, one source per first-level subfolder of the patch folder and "Divers" for its
// root, a slot two files claim (the first by name keeps it, the other goes to the first free
// slot), a file with no slot, a folder holding no patch, a missing patch folder. Then on the
// content itself, with content/programs standing for the patch folder: the factory's 384
// programs, 96 piano and 384 synth presets, and each bundle a source with every file at its
// header's place.

#include "ns4/patch_library.h"
#include "temp_folder.h"

#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace ns4 = nordvst::ns4;
namespace fs = std::filesystem;
constexpr auto kProgram = ns4::PatchKind::program;
constexpr auto kPiano = ns4::PatchKind::pianoPreset;
constexpr auto kSynth = ns4::PatchKind::synthPreset;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

// A file holding only a CBIN header with `tag`, `bank` and `slot`.
void patch(const fs::path& p, const char* tag, int bank, int slot) {
    fs::create_directories(p.parent_path());
    const std::uint8_t head[ns4::kCbinPlaceEnd] = {'C', 'B', 'I', 'N', 1, 0, 0, 0,
                                                    std::uint8_t(tag[0]), std::uint8_t(tag[1]),
                                                    std::uint8_t(tag[2]), std::uint8_t(tag[3]),
                                                    std::uint8_t(bank), 0, std::uint8_t(slot), 0};
    std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(head), sizeof head);
}

void text(const fs::path& p) {
    fs::create_directories(p.parent_path());
    std::ofstream(p) << "not a patch";
}

using ns4::named;

// The file name at bank `bank`, slot `slot` of `grid`; "" for an empty slot or one past the grid.
std::string at(const ns4::Grid& grid, int bank, int slot) {
    if (bank >= int(grid.size())) return {};
    return grid[std::size_t(bank)][std::size_t(slot)].filename().string();
}

int count(const ns4::Grid& grid) {
    int n = 0;
    for (const auto& bank : grid)
        for (const auto& cell : bank) n += !cell.empty();
    return n;
}

void built() {
    std::printf("a built folder\n");
    const TempFolder temp("patch_library_test");
    const fs::path& root = temp.path;
    const fs::path content = root / "content", user = root / "Nord VST";
    patch(content / "ns4p" / "revk" / "Bank A" / "White Grand.ns4p", "ns4p", 0, 8);
    patch(content / "ns4p" / "revh" / "Bank A" / "Old Grand.ns4p", "ns4p", 0, 9);
    patch(content / "ns4n" / "revk" / "Bank 2" / "Felt.ns4n", "ns4n", 1, 3);
    patch(content / "ns4y" / "revk" / "Bank 1" / "Pad.ns4y", "ns4y", 0, 0);
    patch(user / "Bundle" / "Bank G" / "Alpha.ns4p", "ns4p", 6, 0);
    patch(user / "Bundle" / "Bank G" / "Beta.ns4p", "ns4p", 6, 0);   // Alpha's slot
    text(user / "Bundle" / "Mine.nordprog");                          // no slot
    text(user / "Bundle" / "readme.txt");
    patch(user / "Bundle" / "Far.ns4y", "ns4y", 200, 0);              // a bank past any the instrument has
    patch(user / "Loose.ns4y", "ns4y", 2, 5);
    text(user / "Empty" / "notes.txt");

    const auto sources = ns4::scanLibrary(content, user);
    check(sources.size() == 3, "three sources: Usine, Bundle, Divers (" + std::to_string(sources.size()) + ")");
    check(!sources.empty() && sources.front().name == "Usine" && sources.front().readOnly, "Usine first, read only");

    if (const auto* f = named(sources, "Usine")) {
        check(at(f->of(kProgram), 0, 8) == "White Grand.ns4p", "Usine: White Grand at A:21");
        check(count(f->of(kProgram)) == 1, "Usine: revh not listed");
        check(int(f->of(kProgram).size()) == ns4::kProgramBanks, "Usine: programs have banks A..H");
        check(at(f->of(kPiano), 1, 3) == "Felt.ns4n", "Usine: the piano preset at 2:14");
        check(at(f->of(kSynth), 0, 0) == "Pad.ns4y", "Usine: the synth preset at 1:11");
    } else {
        check(false, "Usine listed");
    }
    if (const auto* b = named(sources, "Bundle")) {
        check(!b->readOnly, "Bundle: writable");
        check(at(b->of(kProgram), 6, 0) == "Alpha.ns4p", "Bundle: Alpha keeps G:11, the slot it and Beta claim");
        check(at(b->of(kProgram), 0, 0) == "Beta.ns4p", "Bundle: Beta to the first free slot, A:11");
        check(at(b->of(kProgram), 0, 1) == "Mine.nordprog", "Bundle: the slotless .nordprog next, A:12");
        check(count(b->of(kProgram)) == 3, "Bundle: three programs, readme.txt not one");
        check(at(b->of(kSynth), 0, 0) == "Far.ns4y" && b->of(kSynth).size() == 1,
              "Bundle: a preset of bank 201 to the first free slot, the grid one bank (" + std::to_string(b->of(kSynth).size()) + ")");
    } else {
        check(false, "Bundle listed");
    }
    if (const auto* d = named(sources, "Divers"))
        check(at(d->of(kSynth), 2, 5) == "Loose.ns4y" && d->of(kSynth).size() == 3, "Divers: the root's synth preset at 3:16, three banks");
    else
        check(false, "Divers listed");
    check(named(sources, "Empty") == nullptr, "a folder holding no patch is no source");

    const auto alone = ns4::scanLibrary(content, root / "missing");
    check(alone.size() == 1 && alone.front().name == "Usine", "a missing patch folder: Usine alone");

    // the library's folders in the patch folder: read there before the content, never a bundle
    patch(user / "Usine" / "Programs" / "Library Grand.ns4p", "ns4p", 1, 0);
    patch(user / "Wave 2" / "Pack" / "Lead.nw2p", "nw2p", 0, 1);
    text(user / "Samples" / "Strings.nsmp3");
    const auto library = ns4::scanLibrary(content, user);
    const auto* usine = named(library, "Usine");
    check(usine && count(usine->of(kProgram)) == 1 && at(usine->of(kProgram), 1, 0) == "Library Grand.ns4p" && count(usine->of(kPiano)) == 0,
          "Usine from the patch folder's Usine, not the content's");
    const auto* pack = named(library, "W2 Pack");
    check(pack && count(pack->of(kProgram)) == 1, "a Wave 2 pack from the patch folder's Wave 2");
    check(library.size() == 4 && named(library, "Wave 2") == nullptr && named(library, "Samples") == nullptr,
          "the library's folders are no bundles: Usine, W2 Pack, Bundle, Divers (" + std::to_string(library.size()) + ")");
}

void steps() {
    std::printf("steps over a grid\n");
    // banks A..C: A holds A:11, A:13 and A:21; B is empty; C holds C:88
    ns4::Grid grid(3);
    grid[0][0] = "a11";
    grid[0][2] = "a13";
    grid[0][8] = "a21";
    grid[2][63] = "c88";
    using P = ns4::Place;
    const auto is = [](std::optional<P> p, P want) { return p && *p == want; };
    check(is(ns4::stepPatch(grid, P{0, 0}, 1), {0, 2}), "next program skips the empty A:12");
    check(is(ns4::stepPatch(grid, P{0, 8}, 1), {2, 63}), "next program skips the empty bank B");
    check(is(ns4::stepPatch(grid, P{2, 63}, 1), {0, 0}), "next program wraps from the last to the first");
    check(is(ns4::stepPatch(grid, P{0, 0}, -1), {2, 63}), "previous program wraps from the first to the last");
    check(is(ns4::stepPatch(grid, {}, 1), {0, 0}) && is(ns4::stepPatch(grid, {}, -1), {2, 63}),
          "with no place: the first going on, the last going back");
    check(is(ns4::stepPage(grid, P{0, 2}, 1), {0, 8}), "PAGE from the middle of page 1: page 2's first");
    check(is(ns4::stepPage(grid, P{0, 8}, 1), {0, 0}), "PAGE from the last page holding any: back to page 1");
    auto three = grid;
    three[0][40] = "a61";
    check(is(ns4::stepPage(three, P{0, 41}, -1), {0, 8}) && is(ns4::stepPage(three, P{0, 9}, -1), {0, 0}) && is(ns4::stepPage(three, P{0, 2}, -1), {0, 40}),
          "and back: a page at a time, then the last page holding any");
    check(is(ns4::stepBank(grid, P{0, 2}, 1), {2, 63}), "BANK from A: the empty B skipped, C");
    check(is(ns4::stepBank(grid, P{2, 63}, 1), {0, 0}) && is(ns4::stepBank(grid, P{0, 2}, -1), {2, 63}),
          "BANK wraps both ways");
    const ns4::Grid empty(8);
    check(!ns4::stepPatch(empty, {}, 1) && !ns4::stepBank(empty, {}, 1) && !ns4::stepPage(empty, {}, 1),
          "an empty grid: nowhere to go");

    std::vector<ns4::Source> sources(2);
    sources[1].grids[std::size_t(kSynth)] = grid;
    const auto found = ns4::find(sources, "a21");
    check(found && found->source == 1 && found->kind == kSynth && found->place == P{0, 8}, "find: source, kind and place");
    check(!ns4::find(sources, "elsewhere"), "find: a file no source lists");
}

// STORE's targets (ticket 08): a .nordprog at the place its reader gives, and the first free slot.
void stored() {
    std::printf("STORE: a .nordprog's place, the first free slot\n");
    const TempFolder temp("nordvst_patch_library_store");
    const fs::path& root = temp.path;
    const auto mine = root / "patches" / "Mes programmes";
    text(mine / "aaa.nordprog");   // before ticket 08: no place
    text(mine / "zzz.nordprog");   // says B:13
    const ns4::SlotReader reader = [](const fs::directory_entry& e) -> std::optional<ns4::Slot> {
        if (e.path().filename() == "zzz.nordprog") return ns4::Slot{kProgram, 1, 2};
        return {};
    };
    const auto withReader = ns4::scanLibrary(root / "content", root / "patches", reader);
    const auto* s = named(withReader, "Mes programmes");
    check(s && at(s->of(kProgram), 1, 2) == "zzz.nordprog", "a .nordprog at the place its tree gives (B:13)");
    check(s && at(s->of(kProgram), 0, 0) == "aaa.nordprog", "one with no place: by name, the first free slot");
    const auto without = ns4::scanLibrary(root / "content", root / "patches");
    s = named(without, "Mes programmes");
    check(s && at(s->of(kProgram), 0, 1) == "zzz.nordprog", "calibration: without the reader, placed by name");

    ns4::Grid grid(ns4::kProgramBanks);
    check(ns4::firstFree(grid, 2) == ns4::Place{2, 0}, "an empty grid: the bank's first slot");
    grid[2][0] = "x";
    grid[2][1] = "y";
    check(ns4::firstFree(grid, 2) == ns4::Place{2, 2}, "the first free slot of the bank");
    for (auto& slot : grid[2]) slot = "x";
    check(ns4::firstFree(grid, 2) == ns4::Place{3, 0}, "a full bank spills to the next");
    for (auto& slot : grid[7]) slot = "x";
    check(ns4::firstFree(grid, 7) == ns4::Place{0, 0}, "past H, A");
    check(ns4::firstFree({}, 4) == ns4::Place{4, 0}, "no grid at all (no Mes programmes yet): free");
    for (auto& bank : grid)
        for (auto& slot : bank) slot = "x";
    check(!ns4::firstFree(grid, 0), "every bank full: nowhere");
}

void corpus(const fs::path& content) {
    std::printf("the content, content/programs as the patch folder\n");
    const auto sources = ns4::scanLibrary(content, content / "programs");
    const auto* f = named(sources, "Usine");
    check(f && count(f->of(kProgram)) == 384 && count(f->of(kPiano)) == 96 && count(f->of(kSynth)) == 384,
          "Usine: 384 programs, 96 piano and 384 synth presets");
    int bundles = 0, programs = 0, misplaced = 0;
    int wave2Sources = 0, wave2Programs = 0, wave2OutOfOrder = 0;
    for (const auto& s : sources) {
        if (&s == f) continue;
        if (s.name.starts_with("W2 ")) {   // a Wave 2 folder: its programs in their header's order, no gap
            ++wave2Sources;
            const auto& grid = s.of(kProgram);
            int last = -1, filled = 0;
            for (std::size_t i = 0; i < grid.size() * ns4::kSlotsPerBank; ++i) {
                const auto& file = grid[i / ns4::kSlotsPerBank][i % ns4::kSlotsPerBank];
                if (file.empty()) continue;
                std::ifstream in(file, std::ios::binary);
                std::array<std::uint8_t, 16> head{};
                in.read(reinterpret_cast<char*>(head.data()), 16);
                const int place = (head[12] | head[13] << 8) * 64 + (head[14] | head[15] << 8);   // bank, slot
                wave2OutOfOrder += place < last || int(i) != filled;
                last = place, ++filled, ++wave2Programs;
            }
            continue;
        }
        ++bundles;
        const auto& grid = s.of(kProgram);
        programs += count(grid);
        for (std::size_t b = 0; b < grid.size(); ++b)
            for (std::size_t i = 0; i < grid[b].size(); ++i) {
                if (grid[b][i].empty()) continue;
                const auto place = ns4::readSlot(grid[b][i]);
                misplaced += !place || place->bank != int(b) || place->slot != int(i);
            }
    }
    int onDisk = 0, folders = 0;
    if (fs::is_directory(content / "programs")) {
        for (const auto& e : fs::recursive_directory_iterator(content / "programs"))
            onDisk += e.path().extension() == ".ns4p";
        for (const auto& e : fs::directory_iterator(content / "programs")) folders += e.is_directory();
    }
    check(bundles == folders && programs == onDisk,
          std::to_string(bundles) + " bundles, " + std::to_string(programs) + " programs: every folder and file on disk ("
              + std::to_string(folders) + ", " + std::to_string(onDisk) + ")");
    check(misplaced == 0, "every bundle program at its header's place (" + std::to_string(misplaced) + " not)");
    int wave2Folders = 0, wave2OnDisk = 0;
    if (fs::is_directory(content / "nw2p")) {
        for (const auto& e : fs::recursive_directory_iterator(content / "nw2p")) wave2OnDisk += e.path().extension() == ".nw2p";
        for (const auto& e : fs::directory_iterator(content / "nw2p")) wave2Folders += e.is_directory();
    }
    check(wave2Sources == wave2Folders && wave2Programs == wave2OnDisk,
          std::to_string(wave2Sources) + " W2 sources, " + std::to_string(wave2Programs) + " Wave 2 programs: every folder and file on disk ("
              + std::to_string(wave2Folders) + ", " + std::to_string(wave2OnDisk) + ")");
    check(wave2OutOfOrder == 0, "every W2 source in its programs' header order, from A:11 with no gap ("
                                    + std::to_string(wave2OutOfOrder) + " not)");
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: patch_library_test <content>\n");
        return 2;
    }
    built();
    steps();
    stored();
    corpus(argv[1]);
    std::printf("%s\n", failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
