// Holds the C++ decoder to exactly what the Python one produces.
//
// The Python decoder is the specification (see source/nsmp/nsmp.hpp). This
// reads the golden TSV written by tools/make_golden.py and re-decodes every
// stroke of every file in the corpus, comparing all of it: root key, channel
// count, sample rate, sample count, extremes, loop points, and a checksum over
// the samples themselves.
//
// The checksum is the part that earns its keep. A predictor or bit reader that
// drifts only after a few thousand samples still passes "compare the first
// hundred", and that is exactly the defect a port introduces.
//
// The loop points are also held to the audio, which no reading of the header can
// satisfy by accident: the frames before the loop's start equal the stroke's last
// ones on every looped stroke. A start one frame off must fail that.
//
// Usage:
//     nsmp_golden_test <sample-dir> <golden.tsv>

#include "../source/nsmp/nsmp.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {

constexpr std::uint64_t kFnvOffset = 0xCBF29CE484222325ull;
constexpr std::uint64_t kFnvPrime = 0x100000001B3ull;

// Byte-for-byte the same walk as make_golden.py: channel-interleaved, each
// sample masked to 32 bits and folded in little-endian byte order.
std::uint64_t checksum(const std::vector<std::vector<nordvst::nsmp::Sample>>& channels) {
    std::uint64_t h = kFnvOffset;
    std::size_t n = channels.empty() ? 0 : channels[0].size();
    for (const auto& c : channels) n = std::min(n, c.size());
    for (std::size_t i = 0; i < n; ++i) {
        for (const auto& c : channels) {
            const auto v = std::uint32_t(std::uint64_t(c[i]) & 0xFFFFFFFFull);
            for (int shift : {0, 8, 16, 24}) {
                h ^= std::uint64_t((v >> shift) & 0xFFu);
                h *= kFnvPrime;
            }
        }
    }
    return h;
}

// How many frames before `start` equal the stroke's last ones, on every channel, up to 4: the
// order of the predictor whose state the codec matches at the two ends.
int framesMatched(const std::vector<std::vector<nordvst::nsmp::Sample>>& channels, std::ptrdiff_t start) {
    int k = 0;
    for (; k < 4; ++k)
        for (const auto& c : channels)
            if (start - 1 - k < 0 || c[std::size_t(start - 1 - k)] != c[c.size() - 1 - std::size_t(k)]) return k;
    return k;
}

struct Row {
    std::string file;
    int stroke = 0, root = 0, channels = 0, rate = 0;
    long long samples = 0, lo = 0, hi = 0;
    std::string checksum;
    long long loopStart = -1, loopEnd = -1;
    int oneShot = 0;
};

std::vector<Row> readGolden(const std::string& path) {
    std::vector<Row> rows;
    std::ifstream in(path);
    std::string line;
    std::getline(in, line);  // header
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        std::istringstream ss(line);
        Row r;
        std::string field;
        auto next = [&]() { std::getline(ss, field, '\t'); return field; };
        r.file = next();
        r.stroke = std::stoi(next());
        r.root = std::stoi(next());
        r.channels = std::stoi(next());
        r.rate = std::stoi(next());
        r.samples = std::stoll(next());
        r.lo = std::stoll(next());
        r.hi = std::stoll(next());
        r.checksum = next();
        r.loopStart = std::stoll(next());
        r.loopEnd = std::stoll(next());
        r.oneShot = std::stoi(next());
        rows.push_back(r);
    }
    return rows;
}

std::vector<std::uint8_t> readFile(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::string hex64(std::uint64_t v) {
    char buf[17];
    std::snprintf(buf, sizeof buf, "%016llx", (unsigned long long)v);
    return buf;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cerr << "usage: nsmp_golden_test <sample-dir> <golden.tsv>\n";
        return 2;
    }
    const std::filesystem::path dir = argv[1];
    const auto golden = readGolden(argv[2]);
    if (golden.empty()) {
        std::cerr << "golden file is empty: " << argv[2] << "\n";
        return 2;
    }

    std::map<std::string, std::vector<const Row*>> byFile;
    for (const auto& r : golden) byFile[r.file].push_back(&r);

    std::size_t checked = 0, failures = 0, missing = 0, looped = 0, shifted = 0;
    for (const auto& [name, rows] : byFile) {
        const auto bytes = readFile(dir / name);
        if (bytes.empty()) {
            std::cerr << "MISSING  " << name << "\n";
            ++missing;
            continue;
        }
        nordvst::nsmp::Bytes data(bytes);
        const auto container = nordvst::nsmp::parseCbin(data);
        if (!container.ok) {
            std::cerr << "BAD CBIN " << name << "\n";
            ++failures;
            continue;
        }
        const auto sections = nordvst::nsmp::walkSections(
            data, container.body, data.size(), container.legacy);

        std::vector<nordvst::nsmp::Section> strokes;
        for (const auto& s : sections)
            if (s.tag == "stk") strokes.push_back(s);

        for (const Row* row : rows) {
            if (row->stroke >= int(strokes.size())) {
                std::cerr << "NO STROKE " << name << " #" << row->stroke << "\n";
                ++failures;
                continue;
            }
            const auto& sec = strokes[std::size_t(row->stroke)];
            const auto stroke = nordvst::nsmp::decodeStroke(
                data.subspan(sec.offset, sec.size), container, row->stroke);
            ++checked;

            if (!stroke.ok) {
                std::cerr << "NO DECODE " << name << " #" << row->stroke << "\n";
                ++failures;
                continue;
            }
            std::size_t samples = stroke.audio.channels[0].size();
            for (const auto& c : stroke.audio.channels)
                samples = std::min(samples, c.size());
            std::int64_t lo = stroke.audio.channels[0][0], hi = lo;
            for (const auto& c : stroke.audio.channels)
                for (const std::int64_t v : c) { lo = std::min(lo, v); hi = std::max(hi, v); }
            const auto sum = hex64(checksum(stroke.audio.channels));

            std::vector<std::string> bad;
            if (stroke.rootKey != row->root) bad.push_back("root");
            if (stroke.channels != row->channels) bad.push_back("channels");
            if (stroke.sampleRate != row->rate) bad.push_back("rate");
            if ((long long)samples != row->samples) bad.push_back("samples");
            if (lo != row->lo) bad.push_back("min");
            if (hi != row->hi) bad.push_back("max");
            if (sum != row->checksum) bad.push_back("checksum");
            if (stroke.loopStart != row->loopStart) bad.push_back("loop_start");
            if (stroke.loopEnd != row->loopEnd) bad.push_back("loop_end");
            if (int(stroke.oneShot) != row->oneShot) bad.push_back("one_shot");
            if (stroke.oneShot != (stroke.loopStart < 0)) bad.push_back("looped_or_one_shot");
            if (!stroke.oneShot && stroke.loopStart >= 0) {
                ++looped;
                if (stroke.loopEnd != (long long)samples) bad.push_back("loop_to_the_end");
                if (framesMatched(stroke.audio.channels, stroke.loopStart) < 4) bad.push_back("loop_seam");
                shifted += framesMatched(stroke.audio.channels, stroke.loopStart + 1) == 4;
            }

            if (!bad.empty()) {
                ++failures;
                std::cerr << "FAIL " << name << " #" << row->stroke << "  ";
                for (const auto& b : bad) std::cerr << b << " ";
                std::cerr << "\n     expected samples=" << row->samples
                          << " sum=" << row->checksum
                          << " loop=" << row->loopStart << ".." << row->loopEnd
                          << "\n     got      samples=" << samples
                          << " sum=" << sum
                          << " loop=" << stroke.loopStart << ".." << stroke.loopEnd
                          << "\n";
                if (failures > 20) {
                    std::cerr << "... stopping after 20 failures\n";
                    return 1;
                }
            }
        }
    }

    std::cout << checked << " strokes checked, " << failures << " failures";
    if (missing) std::cout << ", " << missing << " files missing";
    std::cout << "\n" << looped << " loops: the frames before the start equal the last ones; from a start one frame "
              << "late, on " << shifted << "\n";
    // a near-constant or silent stretch matches at any shift
    if (!looped || shifted * 20 > looped) {
        std::cerr << "FAIL the seam check does not tell a start one frame late\n";
        ++failures;
    }
    return failures ? 1 : 0;
}
