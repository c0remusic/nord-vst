// The Wave 2 wave table routine 0x12406F (source/synth/w2_osc.h, Routine::WaveTable) against the
// oracle's goldens (docs/research/data/wave2/wavetable.json; tools/wave2/w2_wavetable.py), word for
// word: each case's half-rate table samples (both oscillators and lanes, before the mix),
// increments, phases, eight samples and filter state, every pass from 296 to 999.
// The tables come from the user's Wave 2 ARM image (argv[1], content/wave2/bank0_CODE.bin), read by
// w2::WaveTableImage; nothing of it is in the repository.
//
// Each case starts from the oracle's words at the end of pass 295 (phases, filter state), runs the
// routine on the pitch increment the oracle stored that pass, and binds the voice at the key on's
// pass 300, which the routine skips. Negative controls, which must fail: the wrong record (the next
// wave), the wrong key entry (the directory shifted by one key), and the interpolation table as the
// boot capture has it (17 words lost by w2_ports.pairs, read as 0), and oscillator 2 of lane 1 (which
// the default mix weights at 0) started behind; and the samples sign-extended, as the hardware loads
// them and the plugin plays them, where the oracle zero-extends (w2_osc.h).

#include "synth/w2_osc.h"
#include "synth/w2_wavetable.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

namespace w2 = nordvst::synth::w2;

namespace {

int kFirst = 0, kOn = 0;  // the golden's "first" and "on_pass"
constexpr int kPasses = 1000, kWords = 89;
// Words of DM(0xC2370..) the routine writes: half-rate samples (0xC2370 + 4o + 2h + l), pitch
// increment (0xC23A5), increments, phases, samples, filter state.
constexpr int kHalf = 0, kPitch = 0x35, kIncrement = 0x37, kPhase = 0x3B, kSamples = 0x43, kState = 0x4D;

struct Case {
    int wave = 0, note = 0;
    std::vector<std::string> out;  // per pass from kFirst, kWords x 8 hex digits, or dashes
};

std::vector<Case> load(const std::string& s) {
    std::vector<Case> cases;
    std::size_t at = s.find("\"cases\"");
    while ((at = s.find("\"wave\":", at)) != std::string::npos) {
        Case c;
        c.wave = std::stoi(s.substr(at + 7));
        c.note = std::stoi(s.substr(s.find("\"note\":", at) + 7));
        std::size_t p = s.find('[', s.find("\"out\":", at));
        const std::size_t end = s.find(']', p);
        while ((p = s.find('"', p + 1)) < end) {
            const std::size_t q = s.find('"', p + 1);
            c.out.push_back(s.substr(p + 1, q - p - 1));
            p = q;
        }
        cases.push_back(std::move(c));
        at = end;
    }
    return cases;
}

std::uint32_t wordOf(const std::string& pass, int j) { return std::uint32_t(std::stoul(pass.substr(8 * j, 8), nullptr, 16)); }

enum class Spoil { None, NextRecord, NextKey, CapturedInterpolation, LateOscillator2Lane1, SignExtended };

// The first pass whose words differ, -1 if none.
int firstDiff(const Case& c, const w2::WaveTableImage& image, Spoil spoil) {
    w2::WaveTable table = image.tables[std::size_t(c.wave + (spoil == Spoil::NextRecord ? 1 : 0))];
    if (spoil == Spoil::NextKey)
        for (int i = 511; i >= 4; --i) table.directory[std::size_t(i)] = table.directory[std::size_t(i - 4)];
    auto interp = image.interpolation;
    if (spoil == Spoil::CapturedInterpolation)  // DM(0x96710..0x96715), DM(0x96B0E..0x96B11), DM(0x96F0A..0x96F10)
        for (const auto& [from, to] : {std::pair{0x400, 0x405}, {0x7FE, 0x801}, {0xBFA, 0xC00}})
            for (int i = from; i <= to; ++i) interp[std::size_t(i)] = 0;
    w2::Oscillator osc;
    osc.setRoutine(w2::Oscillator::Routine::WaveTable);
    osc.setWaveTable(table, interp);
    osc.setSignExtend(spoil == Spoil::SignExtended);
    const std::string& start = c.out[0];
    for (int o = 0; o < 2; ++o)
        for (int l = 0; l < 2; ++l)
            osc.setPhase(o, l, wordOf(start, kPhase + 2 * o + l) -
                                   (spoil == Spoil::LateOscillator2Lane1 && o == 1 && l == 1 ? 0x100000u : 0u));
    for (int s = 0; s < 3; ++s)
        for (int l = 0; l < 2; ++l)
            osc.setSectionState(s, l, std::bit_cast<float>(wordOf(start, kState + 4 * s + l)),
                                std::bit_cast<float>(wordOf(start, kState + 4 * s + 2 + l)));
    for (int p = kFirst + 1; p < kPasses; ++p) {
        const std::string& want = c.out[std::size_t(p - kFirst)];
        if (p == kOn) {
            osc.noteOn();
            continue;
        }
        const auto& out = osc.step(std::bit_cast<float>(wordOf(want, kPitch)));
        bool same = true;
        for (int o = 0; o < 2; ++o)
            for (int h = 0; h < 2; ++h)
                for (int l = 0; l < 2; ++l)
                    same = same && std::bit_cast<std::uint32_t>(osc.tableSample(o, h, l)) ==
                                       wordOf(want, kHalf + 4 * o + 2 * h + l);
        for (int o = 0; o < 2; ++o)
            for (int l = 0; l < 2; ++l)
                same = same && osc.increment(o, l) == wordOf(want, kIncrement + 2 * o + l) &&
                       osc.phase(o, l) == wordOf(want, kPhase + 2 * o + l);
        for (int k = 0; k < 4; ++k)
            for (int l = 0; l < 2; ++l) same = same && std::bit_cast<std::uint32_t>(out[l][k]) == wordOf(want, kSamples + 2 * k + l);
        for (int s = 0; s < 3; ++s)
            for (int w = 0; w < 2; ++w)
                for (int l = 0; l < 2; ++l)
                    same = same && std::bit_cast<std::uint32_t>(osc.sectionState(s, w, l)) ==
                                       wordOf(want, kState + 4 * s + 2 * w + l);
        if (!same) return p;
    }
    return -1;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: w2_wavetable_test WAVE2_BANK0_CODE\n");
        return 2;
    }
    std::ifstream img(argv[1], std::ios::binary);
    const std::vector<unsigned char> code{std::istreambuf_iterator<char>(img), {}};
    std::string why;
    const w2::WaveTableImage image = w2::WaveTableImage::read(code, &why);
    if (image.tables.size() != 55) {
        std::printf("%s: not the Wave 2 OS v1.24 image (%s)\n", argv[1], why.c_str());
        return 1;
    }
    int bad = 0;
    // Every directory entry's reach (start + cycle + 7 taps) stays inside its record.
    for (std::size_t t = 0; t < image.tables.size(); ++t)
        for (int key = 0; key < 128; ++key) {
            const auto& d = image.tables[t].directory;
            if (d[std::size_t(4 * key)] + d[std::size_t(4 * key + 1)] + 7 > image.tables[t].samples.size()) {
                std::printf("table %zu key %d reads past its record\n", t, key);
                ++bad;
            }
        }
    std::ifstream in(std::string(W2_WAVETABLE_DATA) + "wavetable.json", std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string json = ss.str();
    kFirst = std::stoi(json.substr(json.find("\"first\":") + 8));
    kOn = std::stoi(json.substr(json.find("\"on_pass\":") + 10));
    const std::vector<Case> cases = load(json);
    for (const Case& c : cases) {
        const bool sized = c.out.size() == std::size_t(kPasses - kFirst) && c.out[0].size() == std::size_t(8 * kWords);
        const int at = sized ? firstDiff(c, image, Spoil::None) : -2;
        std::printf("wave %2d (%s) note %3d: %s", c.wave, image.tables[std::size_t(c.wave)].name.c_str(), c.note,
                    at == -1 ? "equal\n" : at == -2 ? "bad golden\n" : "FAIL at pass ");
        if (at >= 0) std::printf("%d\n", at);
        bad += at != -1;
    }
    std::printf("wavetable.json: %zu cases of %d passes, %d failed\n", cases.size(), kPasses - kFirst - 2, bad);
    if (cases.size() != 9) {
        std::printf("wavetable.json: expected 9 cases\n");
        ++bad;
    }
    const auto control = [&](Spoil spoil, const char* what) {
        int failed = 0;
        for (const Case& c : cases) failed += firstDiff(c, image, spoil) >= 0;
        std::printf("negative control (%s): %d of %zu cases differ\n", what, failed, cases.size());
        bad += failed == 0;
    };
    control(Spoil::NextRecord, "the next wave's record");
    control(Spoil::NextKey, "the key entry below");
    control(Spoil::CapturedInterpolation, "the boot capture's interpolation table");
    control(Spoil::LateOscillator2Lane1, "oscillator 2 lane 1 started 2^20 behind, mixed at 0");
    control(Spoil::SignExtended, "the samples sign-extended, as the hardware's");
    // What the sign is worth, per table at key 60's cycle: the largest step between neighbours over the
    // largest sample. Read unsigned, every table jumps by nearly its full scale where it crosses 0.
    int smooth = 0, wraps = 0;
    for (const auto& t : image.tables) {
        const std::uint32_t start = t.directory[4 * 60], n = t.directory[4 * 60 + 1];
        int signedStep = 0, unsignedStep = 0;
        for (std::uint32_t i = start; i + 1 < start + n; ++i) {
            const std::uint16_t a = t.samples[i], b = t.samples[i + 1];
            signedStep = std::max(signedStep, std::abs(int(std::int16_t(a)) - int(std::int16_t(b))));
            unsignedStep = std::max(unsignedStep, std::abs(int(a) - int(b)));
        }
        smooth += signedStep < 40000;
        wraps += unsignedStep > 60000;
    }
    std::printf("samples at key 60: %d of 55 tables step under 40000 signed, %d step over 60000 unsigned\n", smooth, wraps);
    bad += smooth != 55 || wraps != 55;
    return bad == 0 ? 0 : 1;
}
