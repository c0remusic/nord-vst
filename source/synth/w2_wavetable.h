// Wave 2 wave tables, read from the user's Wave 2 OS v1.24 ARM image at run time (wave2-port tickets 81
// and 83; wave2-firmware.md 2.2.76, 2.2.78). Nothing of the image is committed: the plugin and the
// test read `content/wave2/bank0_CODE.bin` (3,880,504 bytes, SHA-256 602c1355...191294b), linked at
// 0xC0000000. read() checks the record layout, not the digest.
// - The records (listing, VERIFIED by tools/wave2/w2_wavetable.py against the ARM's uploads): 55 of
//   7 words at 0xC01E12E4 {name, header, 8, directory, 0x200, data, halfwords}. The directory has
//   128 keys x 4 words {start in halfwords, cycle length in samples, -, -}; the routine reads the
//   first two only (run). The ARM uploads the start plus 0x160000 (the short-word address of
//   DM(0xB0000)) and the data two samples per word, so sample i of the record is short word
//   0x160000 + i.
// - The interpolation table, 512 phases x 8 taps (DM(0x96310 + 512 tap + phase)): the image's 4096
//   words at 0xC03AE9DC, scaled in place by 0xC01328EC..0xC0132920 and uploaded shifted left by 8
//   (0xC0132940..0xC0132988). VERIFIED (run, tools/wave2/w2_wavetable.py, not by the C++ test): 4079 of 4096 boot-capture words equal, the other 17 are the
//   words `w2_ports.pairs` loses (wave2-firmware.md 2.2.78).
#pragma once

#include "synth/os_image.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace nordvst::synth::w2 {

inline constexpr int kWaveTables = 55;   // the records, OSC TYPE W2's WAVE TABLE positions

struct WaveTable {
    std::string name;
    std::array<std::uint32_t, 512> directory{};  // [4 key + word], the record's (start not offset)
    std::vector<std::uint16_t> samples;           // the record's halfwords
};

struct WaveTableImage {
    std::vector<WaveTable> tables;                    // the 55 records, by wave number
    std::array<std::int32_t, 4096> interpolation{};   // DM(0x96310..0x9730F) as the boot uploads it
    std::string error;                                // why there are no tables (loadWaveTables)

    bool available() const { return !tables.empty(); }

    // Empty tables (and `why` set) when `code` is not the image these addresses belong to.
    static WaveTableImage read(const std::vector<unsigned char>& code, std::string* why = nullptr);
};

namespace wavetable_detail {

inline constexpr std::uint32_t kLoadBase = 0xC0000000u, kRecords = 0xC01E12E4u, kInterpolation = 0xC03AE9DCu;
inline constexpr int kStride = 28;

// 0xC01328EC..0xC0132920 on one word, instruction by instruction (32-bit wrap).
inline std::uint32_t scale(std::uint32_t w) {
    std::uint32_t r3 = std::uint32_t(std::int32_t(w) >> 16);
    r3 += r3 << 1;
    std::uint32_t r2 = w & 0xFFFFu;
    r3 += r3 << 4;
    r2 += r2 << 1;
    r2 += r2 << 4;
    const std::uint32_t lr = (r3 + (r3 << 8)) << 1;
    const std::uint32_t r4 = r2 + (r2 << 8);
    r2 = lr + (r2 << 1);
    r2 += (r4 << 1) >> 16;
    return (r3 << 10) + std::uint32_t(std::int32_t(r2) >> 7);
}

}  // namespace wavetable_detail

inline WaveTableImage WaveTableImage::read(const std::vector<unsigned char>& code, std::string* why) {
    using namespace wavetable_detail;
    WaveTableImage out;
    const auto fail = [&](const std::string& m) {
        if (why) *why = m;
        out.tables.clear();
        return out;
    };
    const auto at = [&](std::uint32_t addr, std::size_t bytes) -> const unsigned char* {
        if (addr < kLoadBase || addr - kLoadBase + bytes > code.size()) return nullptr;
        return code.data() + (addr - kLoadBase);
    };
    const auto word = [](const unsigned char* p) {
        return std::uint32_t(p[0]) | std::uint32_t(p[1]) << 8 | std::uint32_t(p[2]) << 16 | std::uint32_t(p[3]) << 24;
    };
    const unsigned char* poly = at(kInterpolation, 4 * 4096);
    if (!poly) return fail("the image ends before the interpolation table");
    for (int i = 0; i < 4096; ++i) out.interpolation[i] = std::int32_t(scale(word(poly + 4 * i)) << 8);
    for (int r = 0; r < kWaveTables; ++r) {
        const unsigned char* rec = at(kRecords + kStride * r, kStride);
        if (!rec) return fail("the image ends before the wave records");
        std::uint32_t f[7];
        for (int i = 0; i < 7; ++i) f[i] = word(rec + 4 * i);
        const unsigned char* dir = at(f[3], 4 * 512);
        const unsigned char* data = at(f[5], 2 * std::size_t(f[6]));
        const unsigned char* name = at(f[0], 1);
        if (f[2] != 8 || f[4] != 0x200 || !dir || !data || !name)
            return fail("record " + std::to_string(r) + " is not a wave record");
        WaveTable t;
        for (const unsigned char* p = name; p < code.data() + code.size() && *p; ++p) t.name += char(*p);
        for (int i = 0; i < 512; ++i) t.directory[i] = word(dir + 4 * i);
        t.samples.resize(f[6]);
        for (std::uint32_t i = 0; i < f[6]; ++i) t.samples[i] = std::uint16_t(data[2 * i] | data[2 * i + 1] << 8);
        out.tables.push_back(std::move(t));
    }
    return out;
}

// The tables of the image at `path` (content/wave2/bank0_CODE.bin): none, and `error` set, without it.
// Built once, before the audio thread runs, and immutable after: the voices keep pointers into it.
inline WaveTableImage loadWaveTables(const std::filesystem::path& path) {
    WaveTableImage image;
    const auto code = readOsImage(path, "unpack the Nord Wave 2 OS v1.24 update", image.error);
    if (!image.error.empty()) return image;
    std::string why;
    image = WaveTableImage::read(code, &why);
    if (!image.available()) image.error = shownPath(path) + ": not the Nord Wave 2 OS v1.24 (" + why + ")";
    return image;
}

}  // namespace nordvst::synth::w2
