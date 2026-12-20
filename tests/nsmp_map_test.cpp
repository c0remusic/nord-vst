// Holds the C++ `map` reader to the Python one.
//
// Separate from the stroke test because this needs no audio decode and so runs
// in a second — which matters, since the layout is the part that fails
// silently. A wrong split still produces zones; they simply cover the wrong
// keys, and an instrument built from them plays the wrong sample for a note
// without ever erroring.
//
// Usage:
//     nsmp_map_test <sample-dir> <zones.tsv>

#include "../source/nsmp/map.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {

struct Row {
    std::string file, layout;
    int zone = 0, root = 0, keyLow = 0, keyHigh = 0;
    int globalId = 0, velLow = 0, velHigh = 0;
};

std::vector<Row> readGolden(const std::string& path) {
    std::vector<Row> rows;
    std::ifstream in(path);
    std::string line;
    std::getline(in, line);  // header
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        std::istringstream ss(line);
        std::string field;
        auto next = [&]() { std::getline(ss, field, '\t'); return field; };
        Row r;
        r.file = next();
        r.layout = next();
        r.zone = std::stoi(next());
        r.root = std::stoi(next());
        r.keyLow = std::stoi(next());
        r.keyHigh = std::stoi(next());
        r.globalId = std::stoi(next());
        r.velLow = std::stoi(next());
        r.velHigh = std::stoi(next());
        rows.push_back(r);
    }
    return rows;
}

std::vector<std::uint8_t> readFile(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cerr << "usage: nsmp_map_test <sample-dir> <zones.tsv>\n";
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

    std::size_t checked = 0, failures = 0;
    std::map<std::string, std::size_t> layoutCounts;

    for (const auto& [name, rows] : byFile) {
        const auto bytes = readFile(dir / name);
        if (bytes.empty()) {
            std::cerr << "MISSING " << name << "\n";
            ++failures;
            continue;
        }
        nordvst::nsmp::Bytes data(bytes);
        const auto container = nordvst::nsmp::parseCbin(data);
        const auto sections = nordvst::nsmp::walkSections(
            data, container.body, data.size(), container.legacy);

        std::vector<nordvst::nsmp::Section> strokes;
        const nordvst::nsmp::Section* mapSection = nullptr;
        for (const auto& s : sections) {
            if (s.tag == "stk") strokes.push_back(s);
            else if (s.tag == "map" && !mapSection) mapSection = &s;
        }
        if (strokes.empty() || !mapSection) {
            std::cerr << "NO SECTIONS " << name << "\n";
            ++failures;
            continue;
        }

        std::vector<int> roots;
        for (const auto& s : strokes) roots.push_back(data[s.offset + 0x05]);
        const auto parsed = nordvst::nsmp::parseMap(
            data.subspan(mapSection->offset, mapSection->size), roots,
            container.codec4);
        if (!parsed.ok) {
            std::cerr << "NO LAYOUT " << name << "\n";
            ++failures;
            continue;
        }
        ++layoutCounts[parsed.layout.name];

        for (const Row* row : rows) {
            ++checked;
            if (row->layout != parsed.layout.name) {
                std::cerr << "FAIL " << name << " layout: expected " << row->layout
                          << " got " << parsed.layout.name << "\n";
                ++failures;
                break;
            }
            if (row->zone >= int(parsed.zones.size())) {
                std::cerr << "FAIL " << name << " missing zone " << row->zone << "\n";
                ++failures;
                continue;
            }
            const auto& z = parsed.zones[std::size_t(row->zone)];
            if (z.rootKey != row->root || z.keyLow != row->keyLow
                || z.keyHigh != row->keyHigh || z.globalId != row->globalId
                || z.velocityLow != row->velLow || z.velocityHigh != row->velHigh) {
                std::cerr << "FAIL " << name << " zone " << row->zone
                          << "  expected root=" << row->root
                          << " keys=" << row->keyLow << ".." << row->keyHigh
                          << " id=" << row->globalId
                          << "  got root=" << z.rootKey
                          << " keys=" << z.keyLow << ".." << z.keyHigh
                          << " id=" << z.globalId << "\n";
                ++failures;
                if (failures > 20) {
                    std::cerr << "... stopping after 20 failures\n";
                    return 1;
                }
            }
        }
    }

    std::cout << checked << " zones checked, " << failures << " failures\n";
    for (const auto& [layout, count] : layoutCounts)
        std::cout << "  " << layout << ": " << count << " files\n";
    return failures ? 1 : 0;
}
