// Nord's sample, piano and patch categories (source/nsmp/category.hpp) against the Stage 4 OS
// image, and the library's files decoded with them.
//
//     category_test <content>
//
// The names: each is the string at its own offset in content/firmware/ns4_bank0_CODE.bin, the
// piano type table is the firmware's u32[16], and its labels are those the pointer table names.
// The patches' sets are read in the code that makes them: each name with the slot it goes to.
// The corpus: every sample and piano decodes, and a handful decode to the category their
// folder in Nord's own backup gives (the whole backup checked once, docs/references.md).

#include "nsmp/category.hpp"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace c = nordvst::category;
namespace fs = std::filesystem;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

std::vector<std::uint8_t> read(const fs::path& p, std::size_t limit = SIZE_MAX) {
    std::ifstream f(p, std::ios::binary);
    std::vector<std::uint8_t> out;
    char buf[65536];
    while (out.size() < limit) {
        f.read(buf, std::streamsize(std::min<std::size_t>(sizeof buf, limit - out.size())));
        if (f.gcount() <= 0) break;
        out.insert(out.end(), buf, buf + f.gcount());
    }
    return out;
}

std::string stringAt(const std::vector<std::uint8_t>& image, std::uint32_t at) {
    std::string s;
    for (std::size_t i = at; i < image.size() && image[i] != 0 && s.size() < 64; ++i) s += char(image[i]);
    return s;
}

std::uint32_t u32le(const std::vector<std::uint8_t>& b, std::size_t o) {
    return std::uint32_t(b[o]) | std::uint32_t(b[o + 1]) << 8 | std::uint32_t(b[o + 2]) << 16 | std::uint32_t(b[o + 3]) << 24;
}

// Whether `set` is what the constructor's code [from, to) makes: `ldr r1, [pc, #n]` loads a name and
// `str r6|r7, [r4, #4 * code]` stores it (the set's count and order are at 0xD4 and past).
bool madeBy(const std::vector<std::uint8_t>& image, std::uint32_t from, std::uint32_t to, std::span<const c::PatchCategory> set) {
    std::size_t made = 0;
    std::uint32_t name = 0;
    for (std::uint32_t at = from; at < to; at += 4) {
        const auto op = u32le(image, at);
        const auto n = op & 0xFFF;
        if ((op & 0xFFFFF000) == 0xE59F1000) name = u32le(image, at + 8 + n) - 0xC0000000u;
        if (((op & 0xFFFFF000) != 0xE5846000 && (op & 0xFFFFF000) != 0xE5847000) || n >= 0xD4) continue;
        if (made == set.size() || set[made].code * 4 != int(n) || set[made].name.at != name || stringAt(image, name) != set[made].name.text) {
            std::printf("    at %#x the image stores '%s' as %u\n", at, stringAt(image, name).c_str(), n / 4);
            return false;
        }
        ++made;
    }
    return made == set.size();
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: category_test <content>\n");
        return 2;
    }
    const fs::path content = argv[1];
    const auto image = read(content / "firmware" / "ns4_bank0_CODE.bin");
    std::printf("Names against the OS image\n");
    if (image.size() < 0x530000) {
        std::printf("  FAIL  no OS image at content/firmware/ns4_bank0_CODE.bin\n");
        return 1;
    }
    int wrong = 0, names = 0;
    const auto name = [&](const c::Name& n) {
        if (n.at == 0) return;
        ++names;
        if (stringAt(image, n.at) != n.text) {
            std::printf("    %s: the image holds '%s' at %#x\n", n.text, stringAt(image, n.at).c_str(), n.at);
            ++wrong;
        }
    };
    for (const auto& cat : c::kSampleCategories) {
        name(cat.name);
        for (int s = 0; s < cat.subCount; ++s) name(cat.subs[s]);
    }
    for (const auto& t : c::kPianoTypes) name(t);
    check(wrong == 0 && names > 60, "every sample category, sub-name and piano type is the image's string at its offset");
    check(stringAt(image, c::kSampleCategories[1].name.at) != "Bassoon", "calibration: a name compares in full");
    int labels = 0;
    for (int t = 0; t < int(std::size(c::kPianoTypes)); ++t)
        labels += u32le(image, c::kPianoTypeLabels + 4 * t) - 0xC0000000u == c::kPianoTypes[t].at;
    check(labels == int(std::size(c::kPianoTypes)), "the piano types are the labels the firmware's pointer table names, in order");
    int table = 0;
    for (int f = 0; f < 16; ++f) table += int(u32le(image, c::kPianoTypeTable + 4 * f)) == c::kPianoTypeOfFamily[f];
    check(table == 16, "the type of each sound family is the firmware's table");
    check(c::pianoType(0) == c::kPianoMisc && c::pianoType(17) == c::kPianoMisc && c::pianoType(5) == 0,
          "family 0 and families past 16 are Misc, 5 is Grand");

    check(madeBy(image, 0x246B34, 0x246CC0, c::kPianoPresetCategories), "the piano presets' categories are those the firmware makes, in its order");
    check(madeBy(image, 0x246DDC, 0x2472E0, c::kPatchCategories), "so are the programs' and synth presets'");

    std::printf("The library\n");
    int samples = 0, decoded = 0;
    std::map<std::string, std::string> seen;
    for (const auto& e : fs::directory_iterator(content / "samples")) {
        if (e.path().extension().string().rfind(".nsmp", 0) != 0) continue;
        ++samples;
        const auto head = read(e.path(), 4096);
        const auto code = c::sampleCode({head.data(), head.size()});
        const auto n = code ? c::sampleName(code->first, code->second) : std::string();
        decoded += !n.empty();
        seen[e.path().stem().string()] = n;
    }
    check(samples > 0 && decoded == samples, std::to_string(decoded) + " of " + std::to_string(samples) + " samples have a category the tree names");
    // the folders Nord's backup (Factory Restore RevK v1.66) files these under
    const std::pair<const char*, const char*> folders[] = {
        {"101 Bass 1_SH101 CL 4.1", "Synth Bass"}, {"16 Violins Mellotron_M400 4.1", "Mellotron"},
        {"Saxophone_CL 4.1", "Brass Solo"},       {"Tuba_ST 4.1", "Brass Solo"},
        {"Full Orchestra 1_SR 4.1", "Orchestral"}, {"Jazz Clarinet_ST 4.1", "Wind Solo"}};
    int filed = 0;
    for (const auto& [stem, folder] : folders) filed += seen[stem] == folder;
    check(filed == int(std::size(folders)), "samples decode to the folder Nord's backup files them under");
    check(seen["101 Bass 1_SH101 CL 4.1"] != "Bass Synth", "calibration: the sub-name follows the category");

    int pianos = 0, typed = 0;
    std::map<std::string, int> type;
    for (const auto& e : fs::directory_iterator(content / "piano")) {
        if (e.path().extension() != ".npno") continue;
        ++pianos;
        const auto head = read(e.path(), 4096);
        const int family = c::pianoFamily({head.data(), head.size()});
        typed += family > 0;
        type[e.path().stem().string()] = c::pianoType(family);
    }
    check(pianos > 0 && typed == pianos, std::to_string(typed) + " of " + std::to_string(pianos) + " pianos carry a sound family");
    check(type["Amber Upright XL 6.2"] == 1 && type["Astoria Grand XL 6.1"] == 0, "an upright is Upright, a grand Grand");
    check(type["Ballad EP2  Sml 5.2"] == 4, "a 5.x file reads its family at the same place (Ballad EP2: Digital)");

    int patches = 0, named = 0;
    std::map<std::string, std::string> stored;
    for (const char* kind : {"ns4p", "ns4n", "ns4y"}) {
        const auto folder = content / kind / "revk";
        if (!fs::is_directory(folder)) {
            check(false, "no folder " + folder.string());
            continue;
        }
        for (const auto& e : fs::recursive_directory_iterator(folder)) {
            if (e.path().extension() != "." + std::string(kind)) continue;
            ++patches;
            const auto category = c::patchCategory(read(e.path(), nordvst::ns4::kCbinCategoryOffset + 1));
            named += !category.empty();
            stored[e.path().filename().string()] = category;
        }
    }
    check(patches > 0 && named == patches, std::to_string(named) + " of " + std::to_string(patches) + " factory programs and presets have a category");
    const std::pair<const char*, const char*> known[] = {
        {"Felt Upright.ns4p", "Piano Acoustic"}, {"Finger Bass.ns4y", "Bass"},       {"Cathedral Organ.ns4y", "Organ/Acc"},
        {"Soft Pad 3.ns4y", "Synth Pad"},        {"Snappy Brass.ns4y", "Synth Brass"}, {"1920s Upright.ns4n", "Upright"},
        {"Classic Wurly.ns4n", "Electric"},      {"Wah Clav 1.ns4n", "Clav"},          {"Stage Marimba.ns4n", "Misc"}};
    int right = 0;
    for (const auto& [file, category] : known) {
        right += stored[file] == category;
        if (stored[file] != category) std::printf("    %s: '%s'\n", file, stored[file].c_str());
    }
    check(right == int(std::size(known)), "patches are stored under the category their name says");
    const auto program = read(content / "ns4p" / "revk" / "Bank A" / "Felt Upright.ns4p", nordvst::ns4::kCbinCategoryOffset + 1);
    check(c::patchCategory(read(content / "piano" / "Amber Upright XL 6.2.npno", 64)).empty()
              && !c::patchCategory(program).empty() && c::patchCategory(std::span(program).first(program.size() - 1)).empty(),
          "another file, or a program cut before the byte, has none");

    std::printf("%s\n", failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
