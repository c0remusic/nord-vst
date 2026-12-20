#pragma once
// A Nord Sample Library 4.x file built by a test: a mono stroke per zone, its samples stored
// raw (predictor order 0, 16 bits), so no vendor content is needed. The offsets are the ones
// source/nsmp/nsmp.hpp and source/nsmp/map.hpp read.

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace nsmp_file {

inline constexpr std::size_t kBlock = 32;   // frames per block: a pointer falls on a multiple of it

// A zone from `low` to `high` and the stroke on its root. `fastAttack` and `loopStart` are
// frames; a stroke that loops from its end is a one-shot.
struct Zone {
    int root = 60, low = 0, high = 127;
    std::vector<std::int16_t> samples;
    std::size_t fastAttack = 0, loopStart = 0;
    int rate = 48000;
    std::uint32_t level = 0x100000;   // the stroke's, 0x100000 unity, and its exponent byte, 11 unity
    int exponent = 11;
};

using Bytes = std::vector<std::uint8_t>;

inline void put(Bytes& b, std::size_t at, std::uint32_t v, int bytes) {
    for (int i = 0; i < bytes; ++i) b[at + std::size_t(i)] = std::uint8_t(v >> (8 * (bytes - 1 - i)));
}

inline void append(Bytes& b, std::uint32_t v) {
    b.resize(b.size() + 4);
    put(b, b.size() - 4, v, 4);
}

inline void section(Bytes& file, std::string_view tag, std::uint32_t version, const Bytes& payload) {
    const auto at = file.size();
    file.resize(at + 12);
    for (std::size_t i = 0; i < tag.size(); ++i) file[at + 4 - tag.size() + i] = std::uint8_t(tag[i]);
    put(file, at + 4, version, 4);
    put(file, at + 8, std::uint32_t(payload.size()), 4);
    file.insert(file.end(), payload.begin(), payload.end());
}

// The stroke's section: the header, then blocks of one header word and 16 sample words.
inline Bytes stroke(const Zone& z) {
    constexpr std::size_t kWords = 1 + kBlock / 2;
    const auto word = [](std::size_t frame) { return std::uint32_t(frame / kBlock * kWords); };
    Bytes b(0x6C);
    b[0x05] = std::uint8_t(z.root);
    put(b, 0x06, std::uint32_t(z.rate), 2);
    b[0x08] = 1;
    put(b, 0x09, z.level, 3);
    b[0x0C] = std::uint8_t(z.exponent);
    put(b, 0x1B, word(z.fastAttack), 4);
    put(b, 0x24, word(z.loopStart), 4);
    put(b, 0x2D, word(z.samples.size()), 4);
    for (std::size_t i = 0; i < z.samples.size(); ++i) {
        if (i % kBlock == 0) append(b, std::uint32_t(kBlock) | (15u << 19));
        if (i % 2 == 0) append(b, 0);
        put(b, b.size() - (i % 2 == 0 ? 4 : 2), std::uint16_t(z.samples[i]), 2);
    }
    append(b, 1u << 31);   // the chain's end
    return b;
}

// `sound` and `keys`: the levels of the sound and of each of the 128 keys (none given: unity).
inline Bytes file(const std::vector<Zone>& zones, std::uint32_t sound = 0x100000,
                  const std::vector<std::uint32_t>& keys = {}) {
    Bytes map(6 + 128 * 10 + 32 + 16 * zones.size());
    put(map, 0, sound, 3);
    for (std::size_t k = 0; k < 128; ++k) put(map, 6 + 10 * k, k < keys.size() ? keys[k] : 0x100000, 3);
    for (std::size_t i = 0; i < zones.size(); ++i) {
        const auto at = 6 + 128 * 10 + 32 + 16 * i;
        map[at] = std::uint8_t(zones[i].root);
        map[at + 1] = std::uint8_t(zones[i].high);
        map[at + 2] = std::uint8_t(zones[i].low);
        map[at + 15] = 127;
    }
    Bytes out(0x2C);
    constexpr std::string_view kMagic = "CBIN", kTag = "nsmp";
    for (std::size_t i = 0; i < 4; ++i) out[i] = std::uint8_t(kMagic[i]), out[8 + i] = std::uint8_t(kTag[i]);
    out[4] = 1;
    out[0x14] = 410 & 0xFF;
    out[0x15] = 410 >> 8;
    section(out, "map", 0x15, map);
    for (const auto& z : zones) section(out, "stk", 0x0B, stroke(z));
    return out;
}

}  // namespace nsmp_file
