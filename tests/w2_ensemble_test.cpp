// The Wave 2 table ensemble routine 0x1241F5 (bank 0 waves 41, 42, 44; source/synth/w2_osc.h,
// Routine::TableEnsemble) against the oracle's goldens (docs/research/data/wave2/ensemble.json;
// tools/wave2/w2_ensemble.py), word for word, every pass from 296 to 999: the four oscillators'
// increments and half-rate samples on both lanes, the eight samples, the filter state, the stack
// phases and the shape word, which w2::Control makes from the case's OSC CTRL base from pass 0.
// Each wave's words are w2::bank0Wave's (w2_bank0.h), its table the user's Wave 2 ARM image's
// (argv[1], content/wave2/bank0_CODE.bin), read by w2::WaveTableImage; nothing of it is in the repository.
//
// Each case starts from the oracle's words at the end of pass 295 (stack phases, filter state) and
// binds the voice at the key on's pass 300, which the routine skips. Negative controls, which must
// fail: the next record of the image, the shape word left at 0, the boot's record (ratios 1, the
// boot's mix), and oscillator 3 of lane 1 started 2^20 behind.

#include "synth/w2_bank0.h"
#include "synth/w2_control.h"
#include "synth/w2_osc.h"
#include "synth/w2_wavetable.h"

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

namespace w2 = nordvst::synth::w2;

namespace {

int kFirst = 0, kOn = 0, kLate = 0;  // the golden's "first", "on_pass" and "late_pass"
constexpr int kPasses = 1000, kWords = 89;
// Words of DM(0xC2370..): increment of oscillator o (0xC238A + 6o + l), its samples (+ 2 + 2h),
// samples, shape word, filter state.
constexpr int kInc = 0x1A, kSamples = 0x43, kShape = 0x4B, kState = 0x4D;

struct Case {
    std::string name;
    int wave = 0, record = 0, note = 0;
    std::uint32_t base = 0xBF000000u, late = 0;  // OSC CTRL's word at pass 0 (the boot's -0.5) and at kLate (0: none)
    std::vector<std::string> out, stack;          // per pass from kFirst
};

std::string str(const std::string& s, const char* key, std::size_t from) {
    const std::size_t a = s.find(key, from) + std::char_traits<char>::length(key);
    if (s.compare(a, 4, "null") == 0) return {};
    const std::size_t q = s.find('"', a);
    return s.substr(q + 1, s.find('"', q + 1) - q - 1);
}

std::vector<std::string> list(const std::string& s, const char* key, std::size_t from) {
    std::vector<std::string> out;
    std::size_t p = s.find('[', s.find(key, from));
    const std::size_t end = s.find(']', p);
    while ((p = s.find('"', p + 1)) < end) {
        const std::size_t q = s.find('"', p + 1);
        out.push_back(s.substr(p + 1, q - p - 1));
        p = q;
    }
    return out;
}

std::vector<Case> load(const std::string& s) {
    std::vector<Case> cases;
    std::size_t at = s.find("\"cases\"");
    while ((at = s.find("\"name\":", at)) != std::string::npos) {
        Case c;
        c.name = str(s, "\"name\":", at);
        c.wave = std::stoi(s.substr(s.find("\"wave\":", at) + 7));
        c.record = std::stoi(s.substr(s.find("\"record\":", at) + 9));
        c.note = std::stoi(s.substr(s.find("\"note\":", at) + 7));
        if (const std::string b = str(s, "\"base\": ", at); !b.empty()) c.base = std::uint32_t(std::stoul(b, nullptr, 16));
        if (const std::string l = str(s, "\"late\": ", at); !l.empty()) c.late = std::uint32_t(std::stoul(l, nullptr, 16));
        c.out = list(s, "\"out\":", at);
        c.stack = list(s, "\"stack\":", at);
        cases.push_back(std::move(c));
        at = s.find("\"stack\":", at) + 1;
    }
    return cases;
}

std::uint32_t wordOf(const std::string& pass, int j) { return std::uint32_t(std::stoul(pass.substr(8 * j, 8), nullptr, 16)); }

enum class Spoil { None, NextRecord, NoShape, BootRecord, LateOscillator3Lane1 };

// The first pass whose words differ, -1 if none; -2 if bank0Wave does not give the case's record.
int firstDiff(const Case& c, const w2::WaveTableImage& image, Spoil spoil) {
    w2::OscWords words;
    if (!w2::bank0Wave(c.wave, words) || words.routine != w2::Oscillator::Routine::TableEnsemble || words.table != c.record)
        return -2;
    if (spoil == Spoil::BootRecord) words.record = {};
    w2::Oscillator osc;
    words.applyTo(osc);
    osc.setWaveTable(image.tables[std::size_t(words.table + (spoil == Spoil::NextRecord ? 1 : 0))], image.interpolation);
    osc.setSignExtend(false);  // the oracle loads short words zero-extended (w2_osc.h, ticket 90)
    const std::string& start = c.out[0];
    for (int o = 0; o < 4; ++o)
        for (int l = 0; l < 2; ++l)
            osc.setStackPhase(o, l, wordOf(c.stack[0], 2 * o + l) -
                                        (spoil == Spoil::LateOscillator3Lane1 && o == 2 && l == 1 ? 0x100000u : 0u));
    for (int s = 0; s < 3; ++s)
        for (int l = 0; l < 2; ++l)
            osc.setSectionState(s, l, std::bit_cast<float>(wordOf(start, kState + 4 * s + l)),
                                std::bit_cast<float>(wordOf(start, kState + 4 * s + 2 + l)));
    w2::Control control;  // the control block, from the boot's first pass
    control.setBase(c.base);
    for (int p = 0; p < kPasses; ++p) {
        if (c.late != 0 && p == kLate) control.setBase(c.late);
        control.step();
        if (p <= kFirst) continue;
        const std::string& want = c.out[std::size_t(p - kFirst)];
        if (p == kOn) {
            osc.noteOn();
            continue;
        }
        const std::uint32_t shapeWord = std::bit_cast<std::uint32_t>(control.shape());
        bool same = shapeWord == wordOf(want, kShape) && shapeWord == wordOf(want, kShape + 1);
        const float shape = spoil == Spoil::NoShape ? 0.0f : control.shape();
        for (int l = 0; l < 2; ++l) osc.setShapeInputs(l, shape, 0.0f);
        const auto& out = osc.step(std::bit_cast<float>(wordOf(want, 0x35)));  // DM(0xC23A5), the pitch increment
        for (int o = 0; o < 4; ++o)
            for (int l = 0; l < 2; ++l) {
                same = same && std::bit_cast<std::uint32_t>(osc.ensembleIncrement(o, l)) == wordOf(want, kInc + 6 * o + l) &&
                       osc.stackPhase(o, l) == wordOf(c.stack[std::size_t(p - kFirst)], 2 * o + l);
                for (int h = 0; h < 2; ++h)
                    same = same && std::bit_cast<std::uint32_t>(osc.tableSample(o, h, l)) == wordOf(want, kInc + 6 * o + 2 + 2 * h + l);
            }
        for (int k = 0; k < 4; ++k)
            for (int l = 0; l < 2; ++l) same = same && std::bit_cast<std::uint32_t>(out[l][k]) == wordOf(want, kSamples + 2 * k + l);
        for (int s = 0; s < 3; ++s)
            for (int w = 0; w < 2; ++w)
                for (int l = 0; l < 2; ++l)
                    same = same && std::bit_cast<std::uint32_t>(osc.sectionState(s, w, l)) == wordOf(want, kState + 4 * s + 2 * w + l);
        if (!same) return p;
    }
    return -1;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: w2_ensemble_test WAVE2_BANK0_CODE\n");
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
    std::ifstream in(std::string(W2_OSC_DATA) + "ensemble.json", std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string json = ss.str();
    kFirst = std::stoi(json.substr(json.find("\"first\":") + 8));
    kOn = std::stoi(json.substr(json.find("\"on_pass\":") + 10));
    kLate = std::stoi(json.substr(json.find("\"late_pass\":") + 12));
    const std::vector<Case> cases = load(json);
    int bad = 0;
    for (const Case& c : cases) {
        const bool sized = c.out.size() == std::size_t(kPasses - kFirst) && c.stack.size() == c.out.size() &&
                           c.out[0].size() == std::size_t(8 * kWords);
        const int at = sized ? firstDiff(c, image, Spoil::None) : -3;
        std::printf("%-20s (%s): %s", c.name.c_str(), image.tables[std::size_t(c.record)].name.c_str(),
                    at == -1 ? "equal\n" : at == -2 ? "not bank0Wave's words\n" : at == -3 ? "bad golden\n" : "FAIL at pass ");
        if (at >= 0) std::printf("%d\n", at);
        bad += at != -1;
    }
    std::printf("ensemble.json: %zu cases of %d passes, %d failed\n", cases.size(), kPasses - kFirst - 2, bad);
    if (cases.size() != 12) {
        std::printf("ensemble.json: expected 12 cases\n");
        ++bad;
    }
    const auto control = [&](Spoil spoil, const char* what) {
        int failed = 0;
        for (const Case& c : cases) failed += firstDiff(c, image, spoil) >= 0;
        std::printf("negative control (%s): %zu cases, %d differ\n", what, cases.size(), failed);
        bad += failed == 0;
    };
    control(Spoil::NextRecord, "the image's next record");
    control(Spoil::NoShape, "the shape word left at 0");
    control(Spoil::BootRecord, "the boot's record");
    control(Spoil::LateOscillator3Lane1, "oscillator 3 lane 1 started 2^20 behind");
    return bad == 0 ? 0 : 1;
}
