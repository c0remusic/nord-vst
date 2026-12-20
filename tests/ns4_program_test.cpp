// source/ns4/program.h against tools/ns4_decode.py: every program of the corpus under
// content/ns4p (the Rev H banks and the RevK factory restore, 768 files, never committed) and every
// RevK section preset under content/ns4n and content/ns4y (96 and 384) read, converted, and every
// field's value hashed as tests/golden/ns4p_fields.tsv and ns4_presets.tsv hold it; a preset's source
// layer too. Known-bad
// inputs: a flipped payload bit (the CRC), a block length off by one, a truncated and a padded file
// (the chain, the CRC resealed), another kind's tag, each refused for its own reason; calibration: the Rev H files unconverted miss their digests.
// Skips, and passes, without the corpus.

#include "ns4/program.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

namespace {

namespace n = nordvst::ns4;
int failures = 0;

void check(bool ok, const std::string& what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

std::vector<std::uint8_t> bytesOf(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

// ns4_decode.py digest: FNV-1a 64 of every field's value in layout order, each as an int32 LE.
std::uint64_t digest(const n::Program& p) {
    std::uint64_t h = 0xcbf29ce484222325ull;
    for (const n::Field& f : n::kFields) {
        const auto v = std::uint32_t(p.get(f));
        for (int b = 0; b < 4; ++b) h = (h ^ ((v >> (8 * b)) & 0xFFu)) * 0x100000001b3ull;
    }
    return h;
}

void reseal(std::vector<std::uint8_t>& d) {
    const std::uint32_t c = n::crc32(std::span(d).subspan(n::kBodyOffset));
    for (int b = 0; b < 4; ++b) d[std::size_t(n::kCrcOffset + b)] = std::uint8_t(c >> (8 * b));
}

// Every file a golden lists under `root`, read to its row; `expected` files. A preset's row holds its
// source layer between the version and the digest.
void sweep(const std::filesystem::path& root, const char* goldenPath, bool presets, int expected) {
    const std::string what = presets ? "preset" : "program";
    if (!std::filesystem::is_directory(root / (presets ? "ns4y" : "."))) {
        std::printf("SKIP: no %ss under %s (see docs/references.md)\n", what.c_str(), root.string().c_str());
        return;
    }
    std::ifstream golden(goldenPath);
    std::string line;
    int files = 0, matched = 0, refused = 0, unconvertedMissed = 0, revH = 0, converted = 0;
    while (std::getline(golden, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream row(line);
        std::string rel, version, layer, hex;
        std::getline(row, rel, '\t');
        std::getline(row, version, '\t');
        if (presets) std::getline(row, layer, '\t');
        std::getline(row, hex, '\t');
        ++files;
        if (version.empty() || hex.empty()) {
            std::printf("  a golden row without its columns: %s\n", line.c_str());
            continue;
        }
        auto data = bytesOf(root / std::filesystem::path(rel));
        const auto read = n::read(data);
        if (!read.program) {
            std::printf("  %s: %s\n", rel.c_str(), read.error.c_str());
            continue;
        }
        const auto want = std::stoull(hex, nullptr, 16);
        matched += read.program->version == std::stoi(version) && digest(*read.program) == want
                   && (!presets || layer == std::string(1, char('A' + n::sourceLayer(*read.program))));
        converted += !read.program->converted.empty();
        if (read.program->version < n::fileKind(read.program->kind).currentVersion) {
            ++revH;
            unconvertedMissed += digest(*n::read(data, false).program) != want;
        }
        // known-bad inputs
        auto flipped = data;
        flipped[std::size_t(n::kChainOffset + 10)] ^= 1;
        auto longer = data;
        ++longer[std::size_t(n::kChainOffset)];
        reseal(longer);
        auto shorter = data;
        shorter.pop_back();
        reseal(shorter);
        auto padded = data;
        padded.push_back(0);
        reseal(padded);
        auto other = data;   // another kind's tag: its versions are not this file's
        other[11] = std::uint8_t(data[11] == 'y' ? 'n' : 'y');
        // each refused for its own reason
        const auto first = n::kBlocks[n::fileKind(read.program->kind).firstBlock].key;
        refused += n::read(flipped).error == "CRC mismatch" && n::read(longer).error == std::string("block chain broken at ") + first
                   && n::read(shorter).error == "block chain does not end at EOF"
                   && n::read(padded).error == "block chain does not end at EOF"
                   && n::read(other).error.ends_with(" not read");
    }
    std::printf("ns4 %ss: %d in the golden, %d read to its digests, %d of %d below the current version converted\n", what.c_str(),
                files, matched, converted, revH);
    check(files == expected, "the golden lists the " + std::to_string(expected) + " factory " + what + "s");
    check(matched == files, "every " + what + "'s converted fields are tools/ns4_decode.py's");
    check(refused == files,
          "a flipped bit (CRC), a block length + 1, a truncated and a padded file (chain), and another kind's tag are "
          "refused, on every " + what);
    if (!presets)   // the RevK presets are all current
        check(revH > 0 && unconvertedMissed == revH, "calibration: below 3.13, the unconverted fields miss the digest");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 4) {
        std::printf("usage: ns4_program_test <content> <tests/golden/ns4p_fields.tsv> <tests/golden/ns4_presets.tsv>\n");
        return 2;
    }
    // the sound name hash against .scratch/ns4p-import/research/02-sound-references.py murmur2, the
    // rule that resolves 1 498 of 1 498 factory references (one stem a length of each remainder)
    check(n::soundHash("abc") == 324500635u && n::soundHash("Hello world") == 3940752956u
              && n::soundHash("abcd") == 2803544773u && n::soundHash("abcde") == 1867843324u
              && n::soundHash("abcdef") == 3716102431u,
          "the sound name hash is the research's MurmurHash2");
    // VIBRATO's DLY raw 0 of a 3.09 program reads the default; a preset of the same age keeps it
    n::Program old;
    old.version = n::kVibDlyVersion;
    auto oldPreset = old;
    oldPreset.kind = n::PatchKind::synthPreset;
    oldPreset.version = n::fileKind(oldPreset.kind).minVersion;
    n::convert(old);
    n::convert(oldPreset);
    check(old.get(n::field("synthB.vibDly")) == n::kVibDlyDefault && oldPreset.raw(n::field("synthB.vibDly")) == 0,
          "DLY TIME raw 0 is converted in a 3.09 program, not in a preset");
    const std::filesystem::path content = argv[1];
    sweep(content / "ns4p", argv[2], false, 768);
    sweep(content, argv[3], true, 480);
    std::printf("%s\n", failures == 0 ? "PASS" : "FAILED");
    return failures == 0 ? 0 : 1;
}
