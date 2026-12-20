#pragma once
// A Nord Stage 4 program (.ns4p) or section preset (.ns4n piano, .ns4y synth), checked and converted
// to 3.13: the rules of tools/ns4_decode.py (which holds them, and writes tests/golden/ns4p_fields.tsv
// and ns4_presets.tsv) on the generated layout.h.
//
// The file: a 44-byte CBIN header (magic, u32 LE 1, the tag, the version as a u32 LE at
// kVersionLeOffset, the CRC-32 of kBodyOffset..EOF at kCrcOffset, zero bytes up to kBodyOffset),
// the version as a u32 BE at kBodyOffset, then the blocks, each a length byte and that many payload
// bytes: a program's 24, or a preset's, its whole section's, every layer in them (ns4p-import
// research 01, VERIFIED on 1 728 factory files). A preset is read into a program whose other blocks
// are zero, so its section's fields are read as a program's.
//
// Programs of versions 3.04 .. 3.13 are read, and the preset versions kFileKinds gives; below a kind's
// current version the conversion (layout.h kLegacyAmp, kVibDly*) is applied to the bytes, which are
// then the model, not a file: the header is left as read.

#include "ns4/cbin.h"
#include "ns4/layout.h"
#include "ns4/slot.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace nordvst::ns4 {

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

// `f` of layer `layer` (0 A, 1 B, 2 C) for a field of synthA, synthASound or synthAFx, or pianoA (A, B):
// the layers' blocks follow each other with one layout.
constexpr Field ofLayer(const Field& f, int layer) {
    Field g = f;
    g.block += layer;
    return g;
}

// `f` of PIANO's effects block of layer `layer` (0 A, 1 B) for a field of synthAFx: pianoAFx and
// pianoBFx hold the SYNTH layers' effects layout (tests/stage_import_fx_test.cpp checks it).
constexpr Field ofPianoFx(const Field& f, int layer) {
    Field g = f;
    g.block = field("pianoAFx.fx1Enable").block + layer;
    return g;
}

// The three layers' blocks follow each other with one layout: every synthA and synthASound field is
// at the same bits in B's and C's blocks, and every synthAFx field (ticket 21); every pianoA field in B's.
// (B's and C's fields come after A's in the table: each search starts at A's, and stops at its find,
// which keeps the check under the compiler's step limit.)
consteval bool layersShareLayout() {
    for (std::size_t i = 0; i < std::size(kFields); ++i) {
        const Field& a = kFields[i];
        const std::string_view key = a.key;
        const bool synth = key.starts_with("synthA.") || key.starts_with("synthASound.") || key.starts_with("synthAFx.");
        const int layers = synth ? 3 : key.starts_with("pianoA.") ? 2 : 0;
        for (int l = 1; l < layers; ++l) {
            bool found = false;
            for (std::size_t j = i + 1; j < std::size(kFields) && !found; ++j) {
                const Field& b = kFields[j];
                found = b.block == a.block + l && b.bit == a.bit && b.width == a.width && b.enc == a.enc
                        && std::string_view(b.key).substr(6) == key.substr(6);
            }
            if (!found) return false;
        }
    }
    return true;
}
static_assert(layersShareLayout());

inline std::uint32_t crc32(std::span<const std::uint8_t> data) {
    static const auto table = [] {
        std::array<std::uint32_t, 256> t{};
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = c & 1u ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    std::uint32_t c = 0xFFFFFFFFu;
    for (const std::uint8_t b : data) c = table[(c ^ b) & 0xFFu] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

// MurmurHash2 as Nord names a sound: big-endian 4-byte chunks, seed 0, 0 read as 1 (ns4p-import
// ticket 02, VERIFIED on 1 498 references), of a file's stem.
inline std::uint32_t soundHash(std::string_view stem) {
    constexpr std::uint32_t m = 0x5bd1e995u;
    std::uint32_t h = std::uint32_t(stem.size());
    const auto* p = reinterpret_cast<const unsigned char*>(stem.data());
    std::size_t i = 0;
    for (; i + 4 <= stem.size(); i += 4) {
        std::uint32_t k = std::uint32_t(p[i]) << 24 | std::uint32_t(p[i + 1]) << 16 | std::uint32_t(p[i + 2]) << 8 | p[i + 3];
        k *= m;
        k ^= k >> 24;
        k *= m;
        h *= m;
        h ^= k;
    }
    switch (stem.size() - i) {
        case 3: h ^= std::uint32_t(p[i + 2]) << 16; [[fallthrough]];
        case 2: h ^= std::uint32_t(p[i + 1]) << 8; [[fallthrough]];
        case 1: h ^= p[i]; h *= m;
    }
    h ^= h >> 13;
    h *= m;
    h ^= h >> 15;
    return h == 0 ? 1 : h;
}

namespace detail {
inline std::uint32_t be32(std::span<const std::uint8_t> d, std::size_t at) {
    return std::uint32_t(d[at]) << 24 | std::uint32_t(d[at + 1]) << 16 | std::uint32_t(d[at + 2]) << 8
           | std::uint32_t(d[at + 3]);
}
inline std::size_t startOf(const Field& f) {
    return std::size_t(kBodyOffset + kBlocks[f.block].offset + 1) * 8 + std::size_t(f.bit);
}
}  // namespace detail

consteval bool fileKindsInOrder() {
    for (std::size_t k = 0; k < std::size(kFileKinds); ++k)
        if (patchKindOfTag(kFileKinds[k].tag) != PatchKind(k)) return false;
    return std::size(kFileKinds) == kPatchKinds;
}
static_assert(fileKindsInOrder());
constexpr const FileKind& fileKind(PatchKind k) { return kFileKinds[std::size_t(k)]; }

// Empty for a file this reader takes, else why not (tools/ns4_decode.py validate).
inline std::string validate(std::span<const std::uint8_t> d) {
    using detail::be32;
    using detail::le32;
    if (d.size() < std::size_t(kChainOffset) || cbinTag(d).empty()) return "not a CBIN file";
    const auto patch = patchKindOfTag(cbinTag(d));
    if (!patch) return "not a Stage 4 program or preset";
    const FileKind& kind = fileKind(*patch);
    for (int i = kReservedOffset; i < kBodyOffset; ++i)
        if (d[std::size_t(i)] != 0) return "header reserved bytes not zero";
    const std::uint32_t version = be32(d, kBodyOffset);
    if (le32(d, kVersionLeOffset) != version) return "header and body versions differ";
    if (version < std::uint32_t(kind.minVersion) || version > std::uint32_t(kind.currentVersion))
        return std::string(kind.name) + " version " + std::to_string(version) + " not read";
    if (crc32(d.subspan(kBodyOffset)) != le32(d, kCrcOffset)) return "CRC mismatch";
    std::size_t p = kChainOffset;
    for (const Block& b : std::span(kBlocks).subspan(std::size_t(kind.firstBlock), std::size_t(kind.blockCount))) {
        if (p >= d.size() || d[p] != b.length) return std::string("block chain broken at ") + b.key;
        p += 1 + d[p];
    }
    if (p != d.size()) return "block chain does not end at EOF";
    return {};
}

struct Program {
    PatchKind kind = PatchKind::program;
    int version = 0;
    std::array<std::uint8_t, kFileSize> bytes{};
    std::vector<std::string> converted;   // the fields the conversion wrote (or left unmapped)

    std::uint32_t raw(const Field& f) const {
        std::uint32_t v = 0;
        const std::size_t s = detail::startOf(f);
        for (std::size_t b = s; b < s + std::size_t(f.width); ++b) v = v << 1 | ((bytes[b >> 3] >> (7 - (b & 7))) & 1u);
        return v;
    }

    int get(const Field& f) const {
        const std::uint32_t r = raw(f);
        if (f.enc == Enc::Offset) return int(r) + f.min;
        if (f.enc == Enc::Twos && f.width < 32 && r >= (1u << (f.width - 1))) return int(r) - (1 << f.width);
        return int(r);   // a 32-bit field: its bits as an int32
    }

    void set(const Field& f, int value) {
        const std::uint32_t r = std::uint32_t(f.enc == Enc::Offset ? value - f.min : value);
        const std::size_t s = detail::startOf(f);
        for (int i = 0; i < f.width; ++i) {
            const std::size_t b = s + std::size_t(i);
            const auto mask = std::uint8_t(1u << (7 - (b & 7)));
            bytes[b >> 3] = std::uint8_t((r >> (f.width - 1 - i)) & 1u ? bytes[b >> 3] | mask : bytes[b >> 3] & ~mask);
        }
    }
};

// tools/ns4_decode.py convert: a program or preset below its current version to it, in place.
inline void convert(Program& p) {
    if (p.version >= fileKind(p.kind).currentVersion) return;
    for (const Field& target : kFields) {   // every FX block's ampTypeNew, its legacy field beside it
        const std::string key = target.key;
        if (!key.ends_with("Fx.ampTypeNew")) continue;
        const Field legacy{"", target.block, kLegacyAmpBit, kLegacyAmpWidth, 0, 0, 0, Enc::U};
        const auto code = p.raw(legacy);
        if (code == 0 || p.raw(target) != 0) continue;
        if (kLegacyAmp[code] < 0) {
            p.converted.push_back(key + " unmapped (legacy code " + std::to_string(code) + ")");
            continue;
        }
        p.set(target, kLegacyAmp[code]);
        p.converted.push_back(key);
    }
    if (p.version != kVibDlyVersion) return;
    for (int layer = 0; layer < 3; ++layer) {
        const Field f = ofLayer(field("synthA.vibDly"), layer);
        if (p.raw(f) != 0) continue;
        p.set(f, kVibDlyDefault);
        p.converted.push_back(std::string("synth") + char('A' + layer) + ".vibDly");
    }
}

struct ReadResult {
    std::optional<Program> program;
    std::string error;   // why there is none
};

// A program or a preset (its section's blocks, the others zero) from a file's bytes, converted to
// its current version; `convertVersion` false keeps the bytes as read (the test's calibration).
inline ReadResult read(std::span<const std::uint8_t> data, bool convertVersion = true) {
    if (auto why = validate(data); !why.empty()) return {std::nullopt, why};
    Program p;
    p.kind = *patchKindOfTag(cbinTag(data));
    p.version = int(detail::be32(data, kBodyOffset));
    const auto chain = data.subspan(std::size_t(kChainOffset));   // validate walked it to the file's end
    std::copy(data.begin(), chain.begin(), p.bytes.begin());
    std::copy(chain.begin(), chain.end(), p.bytes.begin() + kBodyOffset + kBlocks[fileKind(p.kind).firstBlock].offset);
    if (convertVersion) convert(p);
    return {std::move(p), {}};
}

// The first layer (0 A, 1 B, 2 C) a section's enables light, A when they light none.
constexpr int firstLit(int enabled) { return enabled == 0 ? 0 : std::countr_zero(unsigned(enabled)); }

// The layer of a preset's section that a load onto a single layer takes: the first its scene I lights
// (the firmware's 0xC00FFFE4, references.md "Section presets").
inline int sourceLayer(const Program& preset) {
    return firstLit(preset.get(preset.kind == PatchKind::pianoPreset ? field("piano.layerEnablePno_I")
                                                                     : field("synth.layerEnableSyn_I")));
}

}  // namespace nordvst::ns4
