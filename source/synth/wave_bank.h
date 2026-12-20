#pragma once
// The WAVE bank: kOscBank 3, the Core 2 stage 0x1247B6, and its 46 tables read at run time from
// the user's own OS image (analog-port ticket 08; OSC TYPE WAVE plays it, oscillator.h).
//
// Ported from nd-matrix-1 crates/nord-core/src/synth/ (rev 88cceab, PolyForm Noncommercial 1.0.0),
// keeping the same operations in the same order:
//   the stage   fw_wave.rs wave_bank_sample: SUPER 2..4's band row, 6-word read, 512-phase 8-tap
//               FIR, `a a b b` hold and three biquads (unison.h, shared), with two oscillators
//               instead of four voices, no spread word, and P[16] left to the level table
//   the tables  fw_wave_tables.rs build / tables_from_code: the 28-byte registry records at
//               0xC02FD4B0 (`name, rows_end, 8, rows, 512, data, count`), record k = wave id k,
//               re-laid in the DSP layout
// nd-matrix-1 docs/research/synth-stage-models-13.md is the evidence.
//
// The tables are never committed. tools/ns4_os_extract.py writes the raw bank0_CODE image of the
// user's OS update to content/firmware/ns4_bank0_CODE.bin; loadWaveBank builds the 46 tables
// from it, allocating, before audio starts. Without the image the bank is unavailable
// (`available()` false, `error` says why, for the panel); no placeholder table plays.
//
// Threading: the bank is built once, before the audio thread runs, and is immutable after. A
// stage holds a BandTable view into it (pointers, no ownership); pointing a stage at another
// table is an assignment of `table` on the audio thread (the wave id handed over as a parameter),
// so no table memory is ever written or freed while audio runs. The plugin loads it once per
// process (PluginProcessor.cpp sharedWaveBank): an image written after the host loaded the
// plugin plays from the host's next start.
//
// Stage interface, as unison.h's: process(out, dt, shape), 4 stage samples at 2F, iSy = dt =
// f / 2F; `shape` is unused (the stage has no spread or shape word). forEachState visits the
// biquad states; startLane(lane) zeroes the lane's two integer phases and its biquad states
// (WaveBankState::default, nd-matrix-1's start of a voice). Built at that start on every lane.
//
// Provenance (nd-matrix-1's). VERIFIED: the stage (Python model 320 of 320 oracle words on the
// boot table, 96 of 96 on the rebuilt tables 40, 16, 45 and 7), the pitch clip 0.5 (listing
// 0x248F6C..0x248F7A), the registry and the layout with GUARD 12 (rebuilt record 0 equals the
// ARM's boot copy, 1970 of 1970 samples and 512 of 512 row words), wave id = record index.
// The P words (analog-port ticket 15): type 54's, nd-matrix-1's synth-p-words.csv (VERIFIED by
// run), not fw_wave.rs's placeholder 0.5, 0.5. At UNISON OFF ratios 1, 1 and lane x weights a 1,
// b 0: the two oscillators are one, the same words as the placeholder's; P[16] 0.25 is the level
// table's. UNISON 1..3 play the two-lane form on the variant words, held to nd-matrix-1's Python
// model (synth_stage_wave.py), its level n read as (a, b) = (n, n), ASSUMED as ticket 12's.
// ASSUMED: TAIL_TRIM 2 beyond record 0; the int16 samples sign-extended (as SUPER 2..4); that the
// ARM copies a selected record into the slot as it copies record 0 at boot; that the words do not
// depend on which of the 46 tables is selected (the table id travels in strip word 4).

#include "synth/os_image.h"
#include "synth/osc_unison.h"
#include "synth/unison.h"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace nordvst::synth {

namespace wave_bank {
inline constexpr std::uint32_t kLoadBase = 0xC0000000u;
inline constexpr std::uint32_t kRegistry = 0xC02FD4B0u;
inline constexpr std::uint32_t kRecordBytes = 28;
inline constexpr int kRowsWords = 0x200;
inline constexpr int kTableBands = 128;
inline constexpr int kGuard = 12;     // VERIFIED (run): cyclic samples appended to every band
inline constexpr int kTailTrim = 2;   // ASSUMED beyond record 0: the last guard two samples short
// A band of c samples is read up to start + c - 1 + 7 (firSumLane's 8-halfword load), inside its
// c + kGuard samples even after the trim: no layout the loader builds reads past its table.
static_assert(kGuard - kTailTrim >= 8);
inline constexpr int kTables = 46;    // wave ids 0..45// UNISON OFF's words (type 54, a = b = 0, VERIFIED by run; osc_unison.h kWaveUnisonBits): the
// ratios and lane x weights of oscillators a and b, and lane y's cross weights, 0 (one lane).
// Their P[16] is the level table's (wave_level.h LevelRow::Wave).
inline constexpr float kRatios[2] = {std::bit_cast<float>(osc_unison_words::kWaveUnisonBits[0][0]),
                                     std::bit_cast<float>(osc_unison_words::kWaveUnisonBits[0][2])};
inline constexpr float kWeights[2] = {std::bit_cast<float>(osc_unison_words::kWaveUnisonBits[0][4]),
                                      std::bit_cast<float>(osc_unison_words::kWaveUnisonBits[0][6])};
static_assert(osc_unison_words::kWaveUnisonBits[0][5] == 0 && osc_unison_words::kWaveUnisonBits[0][7] == 0,
              "UNISON OFF mixes lane y: the one-lane form misses it");
// fw_wave.rs PITCH_CLIP (VERIFIED) is bandRow's fmin(2 iSy, 0.5): the same clip.

// The panel's WAVE type: (category, wave in category) -> wave id = table, and the name
// (nd-matrix-1 docs/research/data/synth-wave-categories.csv, Wave rows, VERIFIED there by a
// walk of the firmware's wave tree).
struct Wave {
    int category;  // 0 Bells/Tines, 1 Acoustic, 2 Digital, 3 Organ, 4 Keys
    int wave;
    const char* name;
    int id;
};
inline constexpr Wave kWaves[kTables] = {
    {0, 0, "Bell", 40},          {0, 1, "Bar 1", 41},         {0, 2, "Bar 2", 42},
    {0, 3, "Tines", 43},         {0, 4, "Marimba", 44},       {0, 5, "Tubular Bells", 45},
    {1, 0, "Flute 1", 10},       {1, 1, "Flute 2", 11},       {1, 2, "Clarinet 1", 12},
    {1, 3, "Clarinet 2", 13},    {1, 4, "Alto Sax", 14},      {1, 5, "Tenor Sax", 15},
    {2, 0, "2nd Spectra", 16},   {2, 1, "3rd Spectra", 17},   {2, 2, "4th Spectra", 18},
    {2, 3, "5th Spectra", 19},   {2, 4, "6th Spectra", 20},   {2, 5, "7th Spectra", 21},
    {2, 6, "8th Spectra", 22},   {2, 7, "Saw Random", 23},    {2, 8, "Saw Bright", 24},
    {2, 9, "Saw NoFund", 26},    {2, 10, "Square Bright", 25}, {2, 11, "Ice 1", 34},
    {2, 12, "Ice 2", 35},        {2, 13, "Triplets", 39},     {3, 0, "Second", 0},
    {3, 1, "Third", 1},          {3, 2, "Jimmy Smith", 2},    {3, 3, "Blues", 3},
    {3, 4, "Gospel", 4},         {3, 5, "Church", 5},         {3, 6, "Squabble", 6},
    {3, 7, "Full Organ", 7},     {3, 8, "Full Organ+", 8},    {3, 9, "Principal", 9},
    {4, 0, "EPiano 1", 27},      {4, 1, "EPiano 2", 28},      {4, 2, "EPiano 3", 29},
    {4, 3, "DX 1", 30},          {4, 4, "DX 2", 31},          {4, 5, "Full Tines", 32},
    {4, 6, "AcPiano", 33},       {4, 7, "Clavinet 1", 36},    {4, 8, "Clavinet 2", 37},
    {4, 9, "Clavinet 3", 38},
};

// Every id 0..45 once.
consteval bool idsArePermutation() {
    bool seen[kTables] = {};
    for (const Wave& w : kWaves) {
        if (w.id < 0 || w.id >= kTables || seen[w.id]) return false;
        seen[w.id] = true;
    }
    return true;
}
static_assert(idsArePermutation());

// The panel's CAT list under OSC TYPE WAVE, each over a run of kWaves.
struct Category {
    const char* name;
    int first, count;
};
inline constexpr Category kCategories[] = {
    {"BELLS/TINES", 0, 6}, {"ACOUSTIC", 6, 6}, {"DIGITAL", 12, 14}, {"ORGAN", 26, 10}, {"KEYS", 36, 10},
};
consteval bool categoriesCoverWaves() {
    int next = 0;
    for (int c = 0; c < int(std::size(kCategories)); ++c) {
        if (kCategories[c].first != next) return false;
        for (int i = next; i < next + kCategories[c].count; ++i)
            if (kWaves[i].category != c) return false;
        next += kCategories[c].count;
    }
    return next == kTables;
}
static_assert(categoriesCoverWaves());
}  // namespace wave_bank

// One table in the DSP layout (fw_super2.rs Super24Tables without the shared FIR and biquads).
struct WaveTable {
    std::vector<std::uint32_t> rows;  // 128 x (offset, count, spare, spare)
    std::vector<std::uint32_t> wave;  // int16 pairs, low half first
};

// The 46 tables of one image, immutable once built. available() false: `error` says why.
struct WaveBank {
    std::vector<WaveTable> tables;
    std::string error = "not loaded";

    bool available() const { return error.empty(); }
    // The table of wave id `id` (0..45) as a stage reads it; the bank must be available.
    unison_words::BandTable view(int id) const {
        const WaveTable& t = tables[std::size_t(id)];
        return {t.rows.data(), int(t.rows.size() / 4), t.wave.data(), int(t.wave.size())};
    }
};

namespace wave_bank {

// fw_wave_tables.rs word: the little-endian word at `addr` of the image loaded at kLoadBase.
inline bool word(const std::uint8_t* code, std::size_t n, std::uint32_t addr, std::uint32_t& out) {
    if (addr < kLoadBase) return false;
    const std::size_t off = addr - kLoadBase;
    if (off + 4 > n) return false;
    out = std::uint32_t(code[off]) | std::uint32_t(code[off + 1]) << 8 | std::uint32_t(code[off + 2]) << 16 |
          std::uint32_t(code[off + 3]) << 24;
    return true;
}

// fw_wave_tables.rs build: the DSP layout of record k, or an error.
inline std::string build(const std::uint8_t* code, std::size_t n, int k, WaveTable& out) {
    const std::string rec = "registry record " + std::to_string(k);
    const std::uint32_t at = kRegistry + kRecordBytes * std::uint32_t(k);
    std::uint32_t f[7];
    for (std::uint32_t j = 1; j < 7; ++j)
        if (!word(code, n, at + 4 * j, f[j])) return rec + " beyond the code image";
    const std::uint32_t end = f[1], eight = f[2], rowsPtr = f[3], rowsWords = f[4], dataPtr = f[5], count = f[6];
    if (eight != 8 || rowsWords != std::uint32_t(kRowsWords) || end != rowsPtr + 4 * kRowsWords)
        return rec + " has a foreign layout";
    std::vector<std::uint32_t> rowsIn(kRowsWords);
    for (int i = 0; i < kRowsWords; ++i)
        if (!word(code, n, rowsPtr + 4 * std::uint32_t(i), rowsIn[std::size_t(i)])) return rec + ": rows beyond the code image";
    if (dataPtr < kLoadBase) return rec + ": table beyond the code image";
    const std::size_t off = dataPtr - kLoadBase, samples = std::size_t(count) + 1;
    if (off > n || 2 * samples > n - off) return rec + ": table beyond the code image";
    const auto src = [&](std::size_t i) { return std::uint16_t(code[off + 2 * i] | code[off + 2 * i + 1] << 8); };

    std::vector<std::pair<std::uint32_t, std::uint32_t>> bands(kTableBands);
    for (int b = 0; b < kTableBands; ++b) bands[std::size_t(b)] = {rowsIn[4 * std::size_t(b)], rowsIn[4 * std::size_t(b) + 1]};
    std::sort(bands.begin(), bands.end());
    bands.erase(std::unique(bands.begin(), bands.end()), bands.end());
    std::vector<std::uint16_t> shorts;
    std::vector<std::uint32_t> starts;
    for (const auto& [o, c] : bands) {
        if (c == 0 || std::size_t(o) + c > samples) return rec + ": band beyond the table";
        starts.push_back(std::uint32_t(shorts.size()));
        for (std::size_t i = 0; i < std::size_t(c) + kGuard; ++i) shorts.push_back(src(o + i % c));
    }
    shorts.resize(shorts.size() - std::min<std::size_t>(shorts.size(), kTailTrim));
    out.rows = rowsIn;
    for (int b = 0; b < kTableBands; ++b) {
        const std::pair<std::uint32_t, std::uint32_t> key{rowsIn[4 * std::size_t(b)], rowsIn[4 * std::size_t(b) + 1]};
        out.rows[4 * std::size_t(b)] = starts[std::size_t(std::lower_bound(bands.begin(), bands.end(), key) - bands.begin())];
    }
    out.wave.assign((shorts.size() + 1) / 2, 0u);
    for (std::size_t i = 0; i < shorts.size(); ++i) out.wave[i / 2] |= std::uint32_t(shorts[i]) << (16 * (i % 2));
    return {};
}

}  // namespace wave_bank

// fw_wave_tables.rs tables_from_code: all 46 tables from a bank0_CODE image.
inline WaveBank loadWaveBank(const std::uint8_t* code, std::size_t n) {
    WaveBank bank;
    bank.tables.resize(wave_bank::kTables);
    for (int k = 0; k < wave_bank::kTables; ++k) {
        std::string e = wave_bank::build(code, n, k, bank.tables[std::size_t(k)]);
        if (!e.empty()) {
            bank.tables.clear();
            bank.error = "unsupported Nord OS version, WAVE registry not found (" + e + ")";
            return bank;
        }
    }
    bank.error.clear();
    return bank;
}

// The bank of the bank0_CODE image at `path` (content/firmware/ns4_bank0_CODE.bin).
inline WaveBank loadWaveBank(const std::filesystem::path& path) {
    WaveBank bank;
    std::string error;
    const auto code = readOsImage(path, "run tools/ns4_os_extract.py on the Nord Stage 4 OS update", error);
    if (!error.empty()) {
        bank.error = error;
        return bank;
    }
    bank = loadWaveBank(code.data(), code.size());
    if (!bank.available()) bank.error = shownPath(path) + ": " + bank.error;
    return bank;
}

// fw_wave.rs wave_bank_sample on the sample type T: two oscillators on one table.
template <class T>
struct WaveBankT {
    using Word = typename PhaseWordOf<T>::type;
    unison_words::BandTable table;
    // oscillator phases, 2^32 a cycle: a of lanes x, y, b of lanes x, y (lane y and b: UNISON's
    // two-lane form, 0 at a voice start as lane x's, ASSUMED)
    Word ph[4];
    T bq[6] = {};   // biquad states s1, s2 of the three sections
    T bqY[6] = {};  // lane y's (ticket 17)

    explicit WaveBankT(const unison_words::BandTable& t) : table(t) {
        for (int lane = 0; lane < kLanesOf<T>; ++lane) startLane(lane);
    }

    template <class F>
    void forEachState(F f) {
        for (T& s : bq) f(s);
        for (T& s : bqY) f(s);
    }

    void startLane(int lane) {
        for (Word& p : ph) setWord(p, lane, 0u);
        for (T& s : bq) setWord(s, lane, 0.0f);
        for (T& s : bqY) setWord(s, lane, 0.0f);
    }

    // The held value: both oscillators advanced by two samples and mixed, times the fade. While
    // kRatios are equal the two phases start and step alike, so the second oscillator's table read
    // is the first's: read once, mixed as nd-matrix-1 mixes the two.
    static_assert(wave_bank::kRatios[0] == wave_bank::kRatios[1], "the oscillators differ: read both");
    T held(T step, T fade2, const Word& offset, const Word& count) {
        ph[0] = advancePhase(ph[0], step);
        const T v = voiceValue(table, ph[0], offset, count);
        T sum = 0.0f;
        sum = sum + wave_bank::kWeights[0] * v;
        sum = sum + wave_bank::kWeights[1] * v;
        return sum * fade2;
    }

    // UNISON's held value (synth_stage_wave.py stage_wave): each oscillator of each lane at its
    // own ratio, oscillators a and b mixed by mixLanes (osc_unison.h), times P[16] over level 0's
    // and the fade; lane x's, and lane y's into `hy` when not null (ticket 17)
    T heldLanes(const T (&steps)[4], T fade2, const Word& offset, const Word& count, const OscUnisonWords& w,
                T* hy) {
        const auto osc = [&](int k) {
            ph[k] = advancePhase(ph[k], steps[k]);
            return voiceValue(table, ph[k], offset, count);
        };
        const T ax = osc(0), ay = osc(1), bx = osc(2), by = osc(3);
        if (hy != nullptr) *hy = mixLanes(w.y, ay, ax, by, bx) * w.p16OverLevel0 * fade2;
        return mixLanes(w.x, ax, ay, bx, by) * w.p16OverLevel0 * fade2;
    }

    // `shape` is unused: the stage reads no shape or spread word. `uni` UNISON's words (none: one
    // lane), and with them lane y's samples into `outY` unless it is null, through its own biquads
    // (ticket 17).
    void process(T out[4], T dt, T /*shape*/, const OscUnisonWords* uni = nullptr, T* outY = nullptr) {
        Word offset, count;
        bandRow(table, dt, offset, count);
        const T fade2 = fade(2.0f * dt);
        if (uni) {
            const T steps[4] = {2.0f * dt * uni->r1x, 2.0f * dt * uni->r1y, 2.0f * dt * uni->r2x, 2.0f * dt * uni->r2y};
            for (int i = 0; i < 4; i += 2) {
                T hy;
                const T h = heldLanes(steps, fade2, offset, count, *uni, outY != nullptr ? &hy : nullptr);
                out[i] = smoothBiquads(bq, h);
                out[i + 1] = smoothBiquads(bq, h);
                if (outY != nullptr) {
                    outY[i] = smoothBiquads(bqY, hy);
                    outY[i + 1] = smoothBiquads(bqY, hy);
                }
            }
            return;
        }
        const T step = 2.0f * dt * wave_bank::kRatios[0];
        for (int i = 0; i < 4; i += 2) {
            const T h = held(step, fade2, offset, count);
            out[i] = smoothBiquads(bq, h);
            out[i + 1] = smoothBiquads(bq, h);
        }
        // all four at ratio 1 at UNISON OFF: a switch to UNISON starts them aligned
        ph[1] = ph[2] = ph[3] = ph[0];
    }
};

}  // namespace nordvst::synth
