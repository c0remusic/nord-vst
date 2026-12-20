// Where a Stage 4 program or section preset sits (source/ns4/slot.h), read from its CBIN header,
// against the folders of Nord's own backup and the manual's examples (patch-nav ticket 01).
//
//     patch_slot_test <content>
//
// The corpus: every factory program (content/ns4p/revk, `Bank A`..`Bank F`), every factory
// preset (content/ns4n/revk and content/ns4y/revk, `Bank 1`..), and whatever bundles
// content/programs holds. Each file's bank is the one its `Bank X` folder names, its slot is in
// 0..63, and no two files of one folder share a slot. White Grand is A:21 and Felt Upright A:13
// (Nord Stage 4 manual, "Getting started").

#include "ns4/slot.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace ns4 = nordvst::ns4;
namespace fs = std::filesystem;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

std::vector<std::uint8_t> head(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::vector<std::uint8_t> out(ns4::kCbinPlaceEnd);
    f.read(reinterpret_cast<char*>(out.data()), std::streamsize(out.size()));
    out.resize(std::size_t(f.gcount()));
    return out;
}

// The bank a `Bank X` folder names: a letter for programs (A = 0), a number for presets (1 = 0);
// -1 for any other folder.
int folderBank(const std::string& folder) {
    if (folder.compare(0, 5, "Bank ") != 0) return -1;
    const std::string id = folder.substr(5);
    if (id.size() == 1 && id[0] >= 'A' && id[0] < 'A' + ns4::kProgramBanks) return id[0] - 'A';
    if (!id.empty() && id.find_first_not_of("0123456789") == std::string::npos) return std::stoi(id) - 1;
    return -1;
}

// Every patch under `root`: each read, in its folder's bank, a slot no other file of its folder
// holds. Returns how many were checked.
int sweep(const fs::path& root, const std::string& label) {
    if (!fs::is_directory(root)) {
        check(false, label + ": no folder " + root.string());
        return 0;
    }
    int files = 0, unread = 0, wrongKind = 0, wrongBank = 0, shared = 0;
    // counts one fault, and names the first three files that have it
    const auto flag = [](int& count, const char* why, const fs::path& p) {
        if (count++ < 3) std::printf("        %s: %s\n", why, p.string().c_str());
    };
    std::map<fs::path, std::set<int>> taken;
    for (const auto& e : fs::recursive_directory_iterator(root)) {
        // a .nordprog has no CBIN header: the plugin's own, not the instrument's
        const auto kind = ns4::patchKind(e.path());
        if (!e.is_regular_file() || !kind || e.path().extension() == ".nordprog") continue;
        ++files;
        const auto s = ns4::readSlot(e.path());
        if (!s) {
            flag(unread, "unread", e.path());
            continue;
        }
        const auto folder = e.path().parent_path();
        if (s->kind != *kind) flag(wrongKind, "tag", e.path());
        if (s->bank != folderBank(folder.filename().string())) flag(wrongBank, "bank", e.path());
        if (!taken[folder].insert(s->slot).second) flag(shared, "slot taken", e.path());
    }
    check(files > 0 && unread == 0, label + ": " + std::to_string(files) + " files, " + std::to_string(unread) + " unread");
    check(wrongKind == 0, label + ": the header's tag is the file's type (" + std::to_string(wrongKind) + " not)");
    check(wrongBank == 0, label + ": the bank is the folder's (" + std::to_string(wrongBank) + " not)");
    check(shared == 0, label + ": no slot shared within a folder (" + std::to_string(shared) + " shared)");
    return files;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: patch_slot_test <content>\n");
        return 2;
    }
    const fs::path content = argv[1];

    std::printf("the corpus\n");
    check(sweep(content / "ns4p" / "revk", "factory programs") == 384, "factory programs: 384");
    check(sweep(content / "ns4n" / "revk", "factory piano presets") == 96, "factory piano presets: 96");
    check(sweep(content / "ns4y" / "revk", "factory synth presets") == 384, "factory synth presets: 384");
    if (fs::is_directory(content / "programs")) sweep(content / "programs", "bundles");

    std::printf("the manual's examples\n");
    const auto bank = content / "ns4p" / "revk" / "Bank A";
    for (const auto& [name, want] : {std::pair{"White Grand", "A:21"}, std::pair{"Felt Upright", "A:13"}}) {
        const auto s = ns4::readSlot(head(bank / (std::string(name) + ".ns4p")));
        const std::string got = s ? ns4::address(*s) : "nothing";
        check(got == want, std::string(name) + " is " + want + " (reads " + got + ")");
    }
    check(ns4::address({ns4::PatchKind::synthPreset, 1, 8}) == "2:21", "a preset's bank is a number from 1: 2:21");
    check(ns4::address({ns4::PatchKind::program, 7, 63}) == "H:88", "the last program slot: H:88");

    std::printf("refusals\n");
    const auto good = head(bank / "White Grand.ns4p");
    if (good.size() < ns4::kCbinPlaceEnd) {
        check(false, "White Grand's header, to corrupt");
        return 1;
    }
    // White Grand's header with one change, which must leave it without a place
    const auto refuses = [&](const char* what, auto change) {
        auto bad = good;
        change(bad);
        check(!ns4::readSlot(bad), what);
    };
    using Bytes = std::vector<std::uint8_t>;
    refuses("slot 64: no slot", [](Bytes& b) { b[0x0E] = 64; });
    refuses("program bank 8 (no bank I): no slot", [](Bytes& b) { b[0x0C] = 8; });
    refuses("0xFFFF, the unwritten place: no slot", [](Bytes& b) { b[0x0C] = b[0x0D] = b[0x0E] = b[0x0F] = 0xFF; });
    refuses("tag ns4x: no slot", [](Bytes& b) { b[0x0B] = 'x'; });
    refuses("no CBIN magic: no slot", [](Bytes& b) { b[0] = 'X'; });
    refuses("CBIN word not 1: no slot", [](Bytes& b) { b[4] = 2; });
    refuses("a header cut short: no slot", [](Bytes& b) { b.pop_back(); });

    std::printf("%s\n", failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
