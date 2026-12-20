#pragma once
// Where a Nord Stage 4 program or section preset sits on the instrument: the bank and slot its CBIN
// header stores (cbin.h; patch-nav ticket 01).
//
// A bank holds 64 slots, 8 pages of 8; programs have banks A..H (the manual: "8 banks, labeled A-H",
// "up to 64 programs divided into 8 program pages"). VERIFIED on the RevK backup (384 programs, 96
// piano and 384 synth presets) and 11 Signature bundles: each file's bank is its `Bank X` folder's,
// and no two files of a folder share a slot (tests/patch_slot_test.cpp). 0xFFFF is the place a file
// was never given (an .npno from the Piano Library holds it at 0x0C).

#include "ns4/cbin.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace nordvst::ns4 {

enum class PatchKind { program, pianoPreset, synthPreset };
inline constexpr std::size_t kPatchKinds = 3;

struct Slot {
    PatchKind kind;
    int bank;   // from 0: A for programs, the first bank (shown 1) for presets
    int slot;   // 0..63: page slot / 8, position slot % 8
};

inline constexpr int kSlotsPerBank = 64;
inline constexpr int kSlotsPerPage = 8;
inline constexpr int kProgramBanks = 8;

// The kind a CBIN tag names; none for another file's.
[[nodiscard]] constexpr std::optional<PatchKind> patchKindOfTag(std::string_view tag) {
    if (tag == "ns4p") return PatchKind::program;
    if (tag == "ns4n") return PatchKind::pianoPreset;
    if (tag == "ns4y") return PatchKind::synthPreset;
    return {};
}

// The file's place from its first kCbinPlaceEnd bytes; none for another file, or a place the
// instrument has no slot for.
[[nodiscard]] inline std::optional<Slot> readSlot(std::span<const std::uint8_t> head) {
    if (head.size() < kCbinPlaceEnd) return {};
    const auto kind = patchKindOfTag(cbinTag(head));
    if (!kind) return {};
    const int bank = detail::le16(head, kCbinBankOffset);
    const int slot = detail::le16(head, kCbinSlotOffset);
    if (slot >= kSlotsPerBank || bank == 0xFFFF || (kind == PatchKind::program && bank >= kProgramBanks)) return {};
    return Slot{*kind, bank, slot};
}

// readSlot on the head of `file`; none for a file too short or unreadable.
[[nodiscard]] inline std::optional<Slot> readSlot(const std::filesystem::path& file) {
    std::array<std::uint8_t, kCbinPlaceEnd> head{};
    std::ifstream in(file, std::ios::binary);
    if (!in.read(reinterpret_cast<char*>(head.data()), std::streamsize(head.size()))) return {};
    return readSlot(head);
}

// The kind a file's extension says (.nordprog, the plugin's own program, and .nw2p, a Wave 2
// program, included: wave2-port ticket 92); none for a file that is not a patch.
[[nodiscard]] inline std::optional<PatchKind> patchKind(const std::filesystem::path& p) {
    const auto ext = p.extension();
    if (ext == ".ns4p" || ext == ".nordprog" || ext == ".nw2p") return PatchKind::program;
    if (ext == ".ns4n") return PatchKind::pianoPreset;
    if (ext == ".ns4y") return PatchKind::synthPreset;
    return {};
}

// The place as the Stage 4's display writes it: "A:21" (bank A, page 2, position 1) for a program
// (the manual's), "2:21" for a preset of the second bank (ASSUMED: the manual never shows a preset's
// place, so the program's form is kept with the bank's number).
[[nodiscard]] inline std::string address(const Slot& s) {
    std::string a = s.kind == PatchKind::program ? std::string(1, char('A' + s.bank)) : std::to_string(s.bank + 1);
    a += ':';
    a += char('1' + s.slot / kSlotsPerPage);
    a += char('1' + s.slot % kSlotsPerPage);
    return a;
}

}  // namespace nordvst::ns4
