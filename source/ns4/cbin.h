#pragma once
// The CBIN header every Nord Stage 4 file opens with: "CBIN", a u32 LE 1, a four-letter tag ("ns4p"
// program, "ns4n" piano preset, "ns4y" synth preset), then the bank and the slot the instrument
// stored it in, a u16 LE each (patch-nav ticket 01), and its category's code, a byte (ticket 10).
// program.h reads a program's rest, slot.h the place, nsmp/category.hpp the category.

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace nordvst::ns4 {

inline constexpr std::size_t kCbinBankOffset = 0x0C;
inline constexpr std::size_t kCbinSlotOffset = 0x0E;
inline constexpr std::size_t kCbinPlaceEnd = 0x10;   // what the tag, bank and slot need of the file
inline constexpr std::size_t kCbinCategoryOffset = 0x10;

namespace detail {
inline std::uint16_t le16(std::span<const std::uint8_t> d, std::size_t at) {
    return std::uint16_t(d[at] | d[at + 1] << 8);
}
inline std::uint32_t le32(std::span<const std::uint8_t> d, std::size_t at) {
    return std::uint32_t(d[at]) | std::uint32_t(d[at + 1]) << 8 | std::uint32_t(d[at + 2]) << 16
           | std::uint32_t(d[at + 3]) << 24;
}
}  // namespace detail

// The file's tag; empty for a file that is not CBIN.
[[nodiscard]] inline std::string_view cbinTag(std::span<const std::uint8_t> d) {
    const auto text = [&](std::size_t at) { return std::string_view(reinterpret_cast<const char*>(d.data() + at), 4); };
    if (d.size() < 12 || text(0) != "CBIN" || detail::le32(d, 4) != 1) return {};
    return text(8);
}

}  // namespace nordvst::ns4
