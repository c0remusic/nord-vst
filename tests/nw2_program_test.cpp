// source/nw2/program.h against tools/nw2_layout.py: every Wave 2 program under content/nw2p (400,
// never committed) read, every field's value in its range and hashed as tests/golden/nw2p_fields.tsv
// holds it. Known-bad inputs: a flipped payload bit (the CRC), a block length off by one, a truncated
// file, a Stage 4 tag, another version (the CRC resealed), each refused for its own reason.
// Skips, and passes, without the corpus.

#include "nw2/program.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {

namespace w = nordvst::nw2;
int failures = 0;

void check(bool ok, const std::string& what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

std::vector<std::uint8_t> bytesOf(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

// tools/nw2_layout.py digest: FNV-1a 64 of every field's value in layout order, each as an int32 LE.
std::uint64_t digest(const w::Program& p) {
    std::uint64_t h = 0xcbf29ce484222325ull;
    for (const w::Field& f : w::kFields) {
        const auto v = std::uint32_t(p.get(f));
        for (int b = 0; b < 4; ++b) h = (h ^ ((v >> (8 * b)) & 0xFFu)) * 0x100000001b3ull;
    }
    return h;
}

void reseal(std::vector<std::uint8_t>& d) {
    const std::uint32_t c = nordvst::ns4::crc32(std::span(d).subspan(w::kBodyOffset));
    for (int b = 0; b < 4; ++b) d[std::size_t(w::kCrcOffset + b)] = std::uint8_t(c >> (8 * b));
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::printf("usage: nw2_program_test <content/nw2p> <tests/golden/nw2p_fields.tsv>\n");
        return 2;
    }
    const std::filesystem::path root = argv[1];
    if (!std::filesystem::is_directory(root)) {
        std::printf("SKIP: no Wave 2 programs under %s\n", root.string().c_str());
        return 0;
    }
    std::map<std::string, std::string> golden;
    {
        std::ifstream in(argv[2]);
        for (std::string line; std::getline(in, line);) {
            if (line.ends_with('\r')) line.pop_back();   // a checkout may write CRLF
            if (const auto tab = line.find('\t'); tab != std::string::npos) golden[line.substr(0, tab)] = line.substr(tab + 1);
        }
    }

    std::printf("the corpus\n");
    int files = 0, matched = 0, refused = 0, outOfRange = 0;
    std::vector<std::uint8_t> sample;
    for (const auto& e : std::filesystem::recursive_directory_iterator(root)) {
        if (e.path().extension() != ".nw2p") continue;
        ++files;
        const auto bytes = bytesOf(e.path());
        const auto p = w::read(bytes);
        if (!p) {
            ++refused;
            std::printf("    refused %s: %s\n", e.path().string().c_str(), w::validate(bytes).c_str());
            continue;
        }
        if (sample.empty()) sample = bytes;
        for (const w::Field& f : w::kFields)
            if (f.width < 32 && (p->get(f) < f.min || p->get(f) > f.max)) ++outOfRange;
        char hex[17];
        std::snprintf(hex, sizeof hex, "%016llx", static_cast<unsigned long long>(digest(*p)));
        const auto row = golden.find(std::filesystem::relative(e.path(), root).generic_string());
        if (row != golden.end() && row->second == hex) ++matched;
    }
    check(files == int(golden.size()), std::to_string(files) + " programs, the golden lists " + std::to_string(golden.size()));
    check(refused == 0, std::to_string(refused) + " refused");
    check(matched == files, std::to_string(matched) + " of " + std::to_string(files) + " match tools/nw2_layout.py");
    check(outOfRange == 0, std::to_string(outOfRange) + " field values out of their range");

    std::printf("known-bad inputs\n");
    const auto refusal = [](std::vector<std::uint8_t> d) { return w::validate(d); };
    check(refusal(sample).empty(), "the first program reads");
    auto flipped = sample;
    flipped[std::size_t(w::kChainOffset) + 5] ^= 0x10;
    check(refusal(flipped) == "CRC mismatch", "a flipped payload bit: " + refusal(flipped));
    auto longer = sample;
    longer[std::size_t(w::kChainOffset)] += 1;
    reseal(longer);
    check(refusal(longer).starts_with("block chain"), "a block length off by one: " + refusal(longer));
    auto shorter = sample;
    shorter.pop_back();
    reseal(shorter);
    check(refusal(shorter).starts_with("block chain"), "a truncated file: " + refusal(shorter));
    auto stage = sample;
    stage[9] = 's', stage[10] = '4';   // "nw2p" to "ns4p"
    check(refusal(stage) == "not a Wave 2 program", "a Stage 4 tag: " + refusal(stage));
    auto version = sample;
    version[std::size_t(w::kBodyOffset) + 3] += 1;
    version[std::size_t(w::kVersionLeOffset)] += 1;
    reseal(version);
    check(refusal(version).find("not read") != std::string::npos, "another version: " + refusal(version));

    std::printf("%s\n", failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
