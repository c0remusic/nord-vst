// The Wave 2 mod wheel directions (source/synth/w2_wheel.h) against the booted ARM's goldens
// (docs/research/data/wave2/wheel.json, tools/wave2/w2_wheel.py; wave2-port ticket 66).
//
// - Each word a knob writes under the wheel, its direction at 1, against the knob moved by
//   wheelMoved and then the knob's own encoding, which this test carries as the oracle's (the
//   plugin keeps the Stage 4's encodings): the cutoff base through the image's table 0xC01D3024
//   (listing 0xC01188D8, a 32-bit multiply that wraps, then float32 and back twice), the LFO
//   amount as x * float32(1 / 127) in float32 times 2^30, the oscillator shape as that product
//   minus 0.5.
// - The knobs the wheel at 127 moves at each mask, against wheelTargets.
// Negative controls, which must fail: the knob plus the wheel (x = k + w), and the three switches
// combined freely (no mode table).

#include "synth/w2_wheel.h"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

namespace w2 = nordvst::synth::w2;

namespace {

// The image's cutoff table at 0xC01D3024, 129 words (index 128 is the word after the table: it is
// read only with a zero fraction, at k = 127).
constexpr std::int32_t kCutoff[129] = {
    // (i - 52) << 24 for i = 0..117
#define W(i) std::int32_t(std::uint32_t((i) - 52) << 24)
    W(0),   W(1),   W(2),   W(3),   W(4),   W(5),   W(6),   W(7),   W(8),   W(9),   W(10),  W(11),
    W(12),  W(13),  W(14),  W(15),  W(16),  W(17),  W(18),  W(19),  W(20),  W(21),  W(22),  W(23),
    W(24),  W(25),  W(26),  W(27),  W(28),  W(29),  W(30),  W(31),  W(32),  W(33),  W(34),  W(35),
    W(36),  W(37),  W(38),  W(39),  W(40),  W(41),  W(42),  W(43),  W(44),  W(45),  W(46),  W(47),
    W(48),  W(49),  W(50),  W(51),  W(52),  W(53),  W(54),  W(55),  W(56),  W(57),  W(58),  W(59),
    W(60),  W(61),  W(62),  W(63),  W(64),  W(65),  W(66),  W(67),  W(68),  W(69),  W(70),  W(71),
    W(72),  W(73),  W(74),  W(75),  W(76),  W(77),  W(78),  W(79),  W(80),  W(81),  W(82),  W(83),
    W(84),  W(85),  W(86),  W(87),  W(88),  W(89),  W(90),  W(91),  W(92),  W(93),  W(94),  W(95),
    W(96),  W(97),  W(98),  W(99),  W(100), W(101), W(102), W(103), W(104), W(105), W(106), W(107),
    W(108), W(109), W(110), W(111), W(112), W(113), W(114), W(115), W(116), W(117),
#undef W
    0x42B33333, 0x44666666, 0x4619999A, 0x47CCCCCD, 0x49800000, 0x4B333333, 0x4CE66666, 0x4E99999A,
    0x504CCCCD, 0x52000000, 0x000C1CEB,
};

std::int32_t viaFloat(std::int32_t v) { return std::int32_t(float(v)); }  // i2f nearest, f2i toward 0

std::uint32_t cutoffWord(std::int32_t x) {
    const int i = x >> 16, f = (x >> 8) & 0xFF;
    const std::int32_t step = std::int32_t(std::uint32_t(kCutoff[i + 1] - kCutoff[i]) * std::uint32_t(f));
    return std::uint32_t(viaFloat(viaFloat(kCutoff[i] + (step >> 8))));
}

float lfoProduct(std::int32_t x) { return float(x / 65536.0f) * float(1.0 / 127.0); }
std::uint32_t lfoWord(std::int32_t x) { return std::uint32_t(std::int32_t(lfoProduct(x) * 1073741824.0f)); }
std::uint32_t oscWord(std::int32_t x) { return std::bit_cast<std::uint32_t>(lfoProduct(x) - 0.5f); }

std::string slurp(const char* path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

// The integers of the JSON array after `"key": `, in order (nested arrays flattened).
std::vector<long long> numbers(const std::string& s, const std::string& key) {
    std::vector<long long> out;
    std::size_t at = s.find("\"" + key + "\": [");
    if (at == std::string::npos) return out;
    at = s.find('[', at);
    int depth = 0;
    for (std::size_t i = at; i < s.size(); ++i) {
        if (s[i] == '[') ++depth;
        else if (s[i] == ']' && --depth == 0) break;
        else if (std::isdigit(static_cast<unsigned char>(s[i]))) {
            std::size_t end = 0;
            out.push_back(std::stoll(s.substr(i), &end));
            i += end - 1;
        }
    }
    return out;
}

using Moved = std::function<std::int32_t(int, int)>;

int sweepFailures(const std::string& json, const char* name, std::uint32_t (*encode)(std::int32_t), const Moved& moved,
                  bool print) {
    const std::vector<long long> v = numbers(json, name);
    int failed = 0;
    for (std::size_t r = 0; r + 2 < v.size(); r += 3) {
        const std::uint32_t want = std::uint32_t(v[r + 2]), got = encode(moved(int(v[r]), int(v[r + 1])));
        if (got != want) {
            if (print) std::printf("%s k=%lld w=%lld: want %08x got %08x\n", name, v[r], v[r + 1], want, got);
            ++failed;
        }
    }
    if (print) std::printf("%s: %zu words, %d failed\n", name, v.size() / 3, failed);
    return v.empty() ? -1 : failed;
}

// Per mask 0..7 (filter 1, osc 2, LFO 4), the knobs the wheel at 127 moved against `targets`;
// the masks that differ (-1 without the golden).
int maskFailures(const std::string& json, const std::function<w2::WheelTargets(bool, bool, bool)>& targets,
                 bool print) {
    std::size_t at = json.find("\"mask\": [");
    if (at == std::string::npos) return -1;
    at = json.find('[', at) + 1;
    int failed = 0;
    for (int m = 0; m < 8; ++m) {
        const std::size_t open = json.find('[', at), close = json.find(']', open);
        const std::string moved = json.substr(open, close - open + 1);
        const w2::WheelTargets t = targets(m & 1, m & 2, m & 4);
        const bool filter = moved.find("filter") != std::string::npos, osc = moved.find("osc") != std::string::npos,
                   lfo = moved.find("lfo") != std::string::npos;
        if (filter != t.filter || osc != t.osc || lfo != t.lfo) {
            if (print)
                std::printf("mask %d: the wheel moves %s; the port says filter %d osc %d lfo %d\n", m, moved.c_str(),
                            t.filter, t.osc, t.lfo);
            ++failed;
        }
        at = close + 1;
    }
    if (print) std::printf("mask: 8 masks, %d failed\n", failed);
    return failed;
}

}  // namespace

int main() {
    const std::string json = slurp(W2_WHEEL_DATA "wheel.json");
    if (json.empty()) {
        std::printf("no wheel.json\n");
        return 1;
    }
    const Moved port = [](int k, int w) { return w2::wheelMoved(k, w); };
    int failed = 0;
    failed += sweepFailures(json, "filter", cutoffWord, port, true) != 0;
    failed += sweepFailures(json, "lfo", lfoWord, port, true) != 0;
    failed += sweepFailures(json, "osc", oscWord, port, true) != 0;

    const int maskFailed = maskFailures(json, w2::wheelTargets, true);
    failed += maskFailed != 0;

    // negative controls
    const Moved sum = [](int k, int w) { return std::int32_t(std::min(k + w, 127) << 16); };
    const int sumFailed = sweepFailures(json, "filter", cutoffWord, sum, false);
    std::printf("negative control (x = k + w): %d filter words differ\n", sumFailed);
    if (sumFailed <= 0) ++failed;
    const int freeFailed = maskFailures(json, [](bool f, bool o, bool l) { return w2::WheelTargets{f, o, l}; }, false);
    std::printf("negative control (the switches combined freely): %d masks differ\n", freeFailed);
    if (freeFailed <= 0) ++failed;
    return failed == 0 ? 0 : 1;
}
