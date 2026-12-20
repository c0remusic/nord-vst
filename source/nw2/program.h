#pragma once
// A Nord Wave 2 program (.nw2p), checked, on the generated layout.h (wave2-port ticket 92).
//
// The Stage 4's container (ns4/program.h): a 44-byte CBIN header (magic, u32 LE 1, the tag "nw2p",
// bank and slot u16 LE at 0x0C / 0x0E, the category byte at 0x10, the version as a u32 LE at
// kVersionLeOffset, the CRC-32 of kBodyOffset..EOF at kCrcOffset, zero bytes up to kBodyOffset), the
// version as a u32 BE at kBodyOffset, then 41 blocks, each a length byte and that many payload bytes:
// MultiCommon, then the four slots A..D, ten blocks each with one layout. VERIFIED on the 400
// programs under content/nw2p (the Factory Restore RevC v1.14 and two Signature banks): header,
// CRC and chain, and every field in its range (tests/nw2_program_test.cpp). Version 3.01 alone is
// read: the corpus holds no other.

#include "ns4/cbin.h"
#include "ns4/program.h"
#include "nw2/layout.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace nordvst::nw2 {

consteval std::size_t fileSize() {
    std::size_t n = std::size_t(kChainOffset);
    for (const Block& b : kBlocks) n += 1 + std::size_t(b.length);
    return n;
}
inline constexpr std::size_t kFileSize = fileSize();

// The block offsets the layout gives are the chain's lengths summed.
consteval bool offsetsFollowLengths() {
    int at = kChainOffset - kBodyOffset;
    for (const Block& b : kBlocks) {
        if (b.offset != at) return false;
        at += 1 + b.length;
    }
    return true;
}
static_assert(offsetsFollowLengths());
static_assert(kBlockCount == 1 + kSlots * kSlotBlocks);

// `f`, a field of slot A's blocks (slotA...), in slot `slot` (0 A .. 3 D).
constexpr Field ofSlot(const Field& f, int slot) {
    Field g = f;
    g.block += slot * kSlotBlocks;
    return g;
}

// The four slots' blocks share one layout: every slotA field is at the same bits in B's, C's and D's
// blocks, under the same name past the slot's letter. The table lists A's fields, then B's in the same
// order, and so on: slot s's twin of field i is field i + s x (the count of a slot's fields).
consteval bool slotsShareLayout() {
    std::size_t first = 0, stride = 0;
    while (!std::string_view(kFields[first].key).starts_with("slotA")) ++first;
    while (!std::string_view(kFields[first + stride].key).starts_with("slotB")) ++stride;
    for (std::size_t i = first; i < first + stride; ++i) {
        const Field& a = kFields[i];
        const std::string_view key = a.key;
        if (!key.starts_with("slotA")) return false;
        for (int s = 1; s < kSlots; ++s) {
            const std::size_t j = i + std::size_t(s) * stride;
            if (j >= std::size(kFields)) return false;
            const Field& b = kFields[j];
            const std::string_view other = b.key;
            if (b.block != a.block + s * kSlotBlocks || b.bit != a.bit || b.width != a.width || b.enc != a.enc
                || other.size() != key.size() || other[4] != char('A' + s) || other.substr(5) != key.substr(5))
                return false;
        }
    }
    return true;
}
static_assert(slotsShareLayout());

// Empty for a file this reader takes, else why not.
inline std::string validate(std::span<const std::uint8_t> d) {
    using ns4::detail::be32;
    using ns4::detail::le32;
    if (d.size() < std::size_t(kChainOffset) || ns4::cbinTag(d) != "nw2p") return "not a Wave 2 program";
    for (int i = kReservedOffset; i < kBodyOffset; ++i)
        if (d[std::size_t(i)] != 0) return "header reserved bytes not zero";
    const std::uint32_t version = be32(d, kBodyOffset);
    if (le32(d, kVersionLeOffset) != version) return "header and body versions differ";
    if (version != std::uint32_t(kVersion)) return "Wave 2 program version " + std::to_string(version) + " not read";
    if (ns4::crc32(d.subspan(kBodyOffset)) != le32(d, kCrcOffset)) return "CRC mismatch";
    std::size_t p = kChainOffset;
    for (const Block& b : kBlocks) {
        if (p >= d.size() || d[p] != b.length) return std::string("block chain broken at ") + b.key;
        p += 1 + d[p];
    }
    if (p != d.size()) return "block chain does not end at EOF";
    return {};
}

struct Program {
    std::array<std::uint8_t, kFileSize> bytes{};

    std::uint32_t raw(const Field& f) const {
        const std::size_t s = std::size_t(kBodyOffset + kBlocks[f.block].offset + 1) * 8 + std::size_t(f.bit);
        std::uint32_t v = 0;
        for (std::size_t b = s; b < s + std::size_t(f.width); ++b) v = v << 1 | ((bytes[b >> 3] >> (7 - (b & 7))) & 1u);
        return v;
    }

    int get(const Field& f) const {
        const std::uint32_t r = raw(f);
        if (f.enc == Enc::Offset) return int(r) + f.min;
        if (f.enc == Enc::Twos && f.width < 32 && r >= (1u << (f.width - 1))) return int(r) - (1 << f.width);
        return int(r);   // a 32-bit field: its bits as an int32
    }
};

// A program from a file's bytes; none when validate refuses it.
[[nodiscard]] inline std::optional<Program> read(std::span<const std::uint8_t> data) {
    if (!validate(data).empty()) return std::nullopt;
    Program p;
    std::copy(data.begin(), data.end(), p.bytes.begin());   // validate walked the chain to kFileSize
    return p;
}

}  // namespace nordvst::nw2
