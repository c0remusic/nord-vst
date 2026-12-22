// Wave 2 bank 1 (FM) waves as the voice core sees them (wave2-port ticket 96): the oscillator words a
// bank 1 wave N edit writes on channel 0, read at run time from content/wave2/fm_words.bin (never
// committed). tools/wave2/w2_fm_words.py writes that file from its run of the Wave 2 OS v1.24 ARM
// (VERIFIED, ARM run: each of the 640 wave edits writes the same 535 core-1 words; the format is in that
// tool's doc). The words a bank 1 edit writes that OscWords does not hold (other voices' key-on offsets
// DM(0xC212E..0xC2169), words no oscillator routine reads) are left out here, as w2_bank0.h leaves
// channels 1 and 2 out. ctest w2_osc holds the file's waves to the goldens' (the waves osc.json plays).
// - The bank is ten objects of 64 waves (wave >> 6), and an object holds the Stage 4's FM waves
//   (VERIFIED, ARM run): objects 0..4 have 25 distinct waves, their ratio word DM(0xC1D35) the partial
//   0.5, 1 .. 24, as FM-H's; objects 5..9 have 61, the ratio 0.5 x 2^(w / 12), the semitones -12..+48
//   as FM-I's (fm.h kWaves, waveName). An object's waves past those repeat its last's words, all of
//   them: the panel lists the distinct ones, a position past them reads the last.
// - The ten W2 FM categories are those objects, named as the image's browse groups (0xC01D8F18..):
//   A..E Harmonic, then A..E Inharm. VERIFIED (snapshot after the boot, tools/wave2/w2_browse.py;
//   wave2-firmware.md 2.2.85): the ARM's own sound list files object k's waves under the k-th of these
//   names, and lists 25 and 61 of them. Objects k and k + 5 share the variant (wave >> 6) % 5, so the
//   same letter of both groups the same algorithm.
#pragma once

#include "synth/fm.h"
#include "synth/os_image.h"
#include "synth/w2_bank0.h"

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace nordvst::synth::w2 {

inline constexpr int kFmCategories = 2 * fm::kCategories, kFmObjectWaves = 64, kBank1Waves = kFmCategories * kFmObjectWaves;
// The image's browse group names, 0xC01D8F18.. (category c: object c's).
inline constexpr const char* kFmCategoryNames[kFmCategories] = {"A Harmonic", "B Harmonic", "C Harmonic", "D Harmonic", "E Harmonic",
                                                                "A Inharm",   "B Inharm",   "C Inharm",   "D Inharm",   "E Inharm"};

struct FmBank {
    std::vector<OscWords> waves;   // bank 1 waves 0..639, decoded
    std::string error;             // why there are none (loadFmBank)

    bool available() const { return !waves.empty(); }

    // No waves (and `why` set) when `bytes` is not w2_fm_words.py's file of 640 FM waves.
    static FmBank read(const std::vector<std::uint8_t>& bytes, std::string* why = nullptr) {
        FmBank out;
        const auto fail = [&](const std::string& m) {
            if (why) *why = m;
            out.waves.clear();
            return out;
        };
        const auto word = [&](std::size_t i) {
            std::uint32_t w;
            std::memcpy(&w, bytes.data() + 4 * i, 4);   // little-endian, as the platforms built for
            return w;
        };
        if (bytes.size() < 16 || std::memcmp(bytes.data(), "W2FM", 4) != 0 || word(1) != 1) return fail("not a W2FM file of version 1");
        const std::size_t waves = word(2), count = word(3);
        if (waves != kBank1Waves || bytes.size() != 4 * (4 + count * (1 + waves))) return fail("not 640 waves, or a short file");
        out.waves.resize(waves);
        for (std::size_t w = 0; w < waves; ++w) {
            OscWords& o = out.waves[w];
            for (std::size_t i = 0; i < count; ++i) o.set(word(4 + i), word(4 + count * (1 + w) + i));
            if (o.routine != Oscillator::Routine::Fm && o.routine != Oscillator::Routine::FmChain)
                return fail("wave " + std::to_string(w) + " names no FM routine");
        }
        return out;
    }
};

// The bank of the file at `path` (content/wave2/fm_words.bin): none, and `error` set, without it.
// Built once, before the audio thread runs, and immutable after: the voices keep a pointer to it.
inline FmBank loadFmBank(const std::filesystem::path& path) {
    FmBank bank;
    const auto bytes = readOsImage(path, "run tools/wave2/w2_fm_words.py --content on the Nord Wave 2 OS v1.24", bank.error);
    if (!bank.error.empty()) return bank;
    std::string why;
    bank = FmBank::read(bytes, &why);
    if (!bank.available()) bank.error = shownPath(path) + ": " + why;
    return bank;
}

}  // namespace nordvst::synth::w2
