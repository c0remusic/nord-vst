// KB ZONE (source/plugin/ZoneTable.h) against nd-matrix-1's ARM-checked model.
//
//   1. The FNV-1a digest of nd-matrix-1's zone_table.rs digest(): the case
//      table, then 8 masks x 12 codes x 2 sel x 18 position triples x 3
//      widths, each range's two bounds and its gains at 8 keys. nd-matrix-1
//      pins 0x32825B100986BEB1 against tools/arm_zone_map.py, which the
//      firmware's own functions checked with 0 mismatches.
//   2. Known-bad: the same stream with every gain read one key higher must
//      give another digest.
//   3. Spot values from zone_table.rs's tests (Mid only at key 60, four
//      zones, the 12-key fade's middle), and the lamps of the demo video
//      (Mid only: code 6 lights zones 3-4, code 0 zones 1-2; split off: dark).

#include "../source/plugin/ZoneTable.h"

#include <cstdio>
#include <string>

using namespace nordvst::zones;

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    if (!ok) {
        ++failures;
        std::printf("  FAIL  %s\n", what.c_str());
    }
}

std::uint64_t digest(int noteShift = 0) {
    std::uint64_t h = 0xCBF29CE484222325ull;
    const auto eat = [&](std::uint32_t v) { h = (h ^ v) * 0x100000001B3ull; };
    for (const auto& row : kCases)
        for (const auto& pair : row) eat(std::uint32_t(pair[0]) * 16 + pair[1]);
    for (int m = 0; m < 8; ++m) {
        const std::array<bool, 3> flags{(m & 1) != 0, (m & 2) != 0, (m & 4) != 0};
        for (int code = 0; code < 12; ++code)
            for (int sel = 0; sel < 2; ++sel)
                for (int a : {0, 5, 10})
                    for (int b : {0, 5, 10})
                        for (int c : {0, 8})
                            for (int w = 0; w < 3; ++w) {
                                const auto r = range(code, flags, {a, b, c}, {w, w, w}, sel);
                                for (int v : {r.lower.key, r.lower.width, r.upper.key, r.upper.width})
                                    eat(std::uint32_t(v));
                                for (int note : {21, 40, 53, 59, 60, 65, 66, 108}) eat(r.gain16(note + noteShift));
                            }
    }
    return h;
}

}  // namespace

int main() {
    const auto d = digest();
    std::printf("digest %016llx (nd-matrix-1: 32825b100986beb1)\n", static_cast<unsigned long long>(d));
    check(d == 0x32825B100986BEB1ull, "digest equals the ARM-checked model's");

    // known-bad: the gains read one key off must give another digest
    check(digest(1) != 0x32825B100986BEB1ull, "known-bad: gains one key off change the digest");

    const std::array<bool, 3> mid{false, true, false}, all{true, true, true};
    const std::array<int, 3> pos{1, 4, 7}, flat{0, 0, 0};
    const auto low = range(0, mid, pos, flat), high = range(6, mid, pos, flat);
    check(low.lower.key == 21 && low.upper.key == 59, "Mid only, code 0: 21..59");
    check(high.lower.key == 60 && high.upper.key == 108, "Mid only, code 6: 60..108");
    check(range(9, all, pos, flat).lower.key == 60 && range(9, all, pos, flat).upper.key == 76,
          "four zones, code 9: zone 3, 60..76");
    check(range(10, all, pos, flat).lower.key == 77, "four zones, code 10: zone 4 from 77");
    check(range(5, {false, false, false}, pos, flat).lower.key == 21, "no split: the keybed");
    const auto faded = range(6, mid, pos, {0, 1, 0});
    check(faded.gain16(60) == 0x8000 && faded.gain16(53) == 0 && faded.gain16(66) == kUnity,
          "Mid width 1: half way at 60, 0 at 53, full at 66");

    Split odd;
    odd.point = {true, false, true};
    odd.position = {10, 3, 0};
    odd.width = {2, 1, 0};
    const auto back = unpack(pack(odd));
    check(back.point == odd.point && back.position == odd.position && back.width == odd.width,
          "a split survives its packed word");

    Split s;  // the firmware's defaults: Mid only
    check(lamps(6, s, true) == 0b1100 && lamps(0, s, true) == 0b0011, "Mid only: code 6 zones 3-4, code 0 zones 1-2");
    check(lamps(6, s, false) == 0, "split off: the lamps are dark");
    check(aloneCode(0) == 0 && aloneCode(1) == 1 && aloneCode(2) == 9 && aloneCode(3) == 10,
          "the codes covering one zone alone: 0, 1, 9, 10");
    const Range open = openEdges(range(5, {false, false, false}, pos, flat));
    check(open.lower.key == 0 && open.upper.key == 127 && open.gain16(0) == kUnity && open.gain16(127) == kUnity,
          "MIDI opens the keybed's edges to 0..127");
    check(openEdges(range(6, {false, true, false}, pos, flat)).lower.key == 60, "and leaves a split point where it is");

    std::printf("%s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
