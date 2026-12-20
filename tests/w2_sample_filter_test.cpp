// The Wave 2 sample filter port (source/synth/w2_sample_filter.h) against the goldens:
// - smpflt-words.json (tools/wave2/w2_smpflt_words.py, the booted ARM): the four words each edit
//   writes, per MIDI event, word for word (and no word where the ARM writes none);
// - smpflt.json (tools/wave2/w2_smpflt.py, the oracle): per case, the type and cutoff the key on
//   writes and the coefficients and states after one pass (voice block DM(0xE2DA2..+22)), and the
//   eight samples the filter leaves every pass after the key on's, given the input it read, word
//   for word; the two tables and the clip word as the image leaves them.
// - stream.json (tools/wave2/w2_stream.py, the oracle): the interpolator's answer to 1.0 in each of
//   the four stream words, 8 passes, word for word; one that forgets its states must fail. And on
//   smpflt.json's feeds its output is the filter's input, its states cleared at the key on; carried
//   through it they must fail.
// - SampleFilterLanes against w2::Interpolator and w2::SampleFilter, per lane and channel, word for
//   word: types, cutoffs and ENABLE off mixed in one group, reads past the 3.0 clip, silences, and
//   lanes given a new note midway; a lane compared with its neighbour's reference must fail.
// And the filter's rate in the plugin (ticket 91): SAMPLES through AnalogSection, filter on over
// filter off, is the filter at 2F behind the interpolator's impulse response (stream.json):
// its gain from 40 Hz to 16 kHz and its -3 dB points.
// The port stepped at F must fail it.
// The Freq, KbdTrk and VelAmt words of each oracle case are built from its panel values by the
// ARM laws above, so the two goldens hold one path; the type word is read as the case gives it. Negative controls, which must fail: the lanes swapped, the states kept at
// the key on, the note an octave up, the type taken without Enable.

#include "synth/analog_section.h"
#include "synth/w2_sample_filter.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace w2 = nordvst::synth::w2;

namespace {

std::string read(const char* name) {
    std::ifstream f(std::string(W2_SMPFLT_DATA) + name, std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}

std::string quoted(const std::string& s, std::size_t& at) {
    const std::size_t a = s.find('"', at), b = s.find('"', a + 1);
    at = b + 1;
    return s.substr(a + 1, b - a - 1);
}

std::string field(const std::string& s, const std::string& key, std::size_t from) {
    std::size_t p = s.find("\"" + key + "\"", from) + key.size() + 2;
    return quoted(s, p);
}

int number(const std::string& s, const std::string& key, std::size_t from) {
    return std::stoi(s.substr(s.find("\"" + key + "\": ", from) + key.size() + 4));
}

std::uint32_t word(const std::string& hex, std::size_t i) { return std::stoul(hex.substr(8 * i, 8), nullptr, 16); }

// The case objects of "cases": name and the offset of its body.
std::vector<std::pair<std::string, std::size_t>> cases(const std::string& s) {
    std::vector<std::pair<std::string, std::size_t>> out;
    std::size_t at = s.find("\"cases\"");
    const std::size_t end = s.find("\n }", at);
    while (true) {
        std::size_t p = s.find("\n  \"", at);
        if (p == std::string::npos || p > end) break;
        const std::string name = quoted(s, p);
        out.emplace_back(name, p);
        at = s.find("\n  }", p);
    }
    return out;
}

// --- The ARM's words -----------------------------------------------------------------------

std::string hex8(std::optional<std::uint32_t> w) {
    if (!w) return "--------";
    char b[9];
    std::snprintf(b, sizeof b, "%08x", *w);
    return b;
}

int wordFailures() {
    const std::string s = read("smpflt-words.json");
    int bad = 0, events = 0;
    for (const auto& [name, at] : cases(s)) {
        std::size_t p = s.find("\"midi\"", at) + 6;
        const std::size_t words = s.find("\"words\"", at), end = s.find("]", words);
        std::vector<std::string> midi, got;
        while (s.find('"', p) < words) midi.push_back(quoted(s, p));
        p = words + 7;
        while (s.find('"', p) < end) got.push_back(quoted(s, p));
        const bool typeCase = name.rfind("type", 0) == 0;
        const int id = typeCase ? 0 : std::stoi(name.substr(5), nullptr, 16);
        bool enable = false;
        int type = 0, kbd = -1;  // kbd: the value before the case's first edit is not known
        for (std::size_t e = 0; e < midi.size(); ++e) {
            std::optional<std::uint32_t> want[4];  // type, kbd, freq, velamt
            const std::string& m = midi[e];
            const int v = std::stoi(m.substr(4), nullptr, 16);
            const bool on12 = m.rfind("b00c", 0) == 0 && typeCase, on14 = m.rfind("b00e", 0) == 0;
            if (on12) enable = v != 0;
            if (on14 && typeCase) type = v;
            if (on12 || (on14 && (typeCase || id == 0xC3)))
                want[0] = std::uint32_t(w2::sampleFilterTypeWord(typeCase ? enable : v != 0, type));
            else if (on14 && id == 0xC6 && v != kbd) want[1] = w2::sampleFilterKbdWord(v);
            if (on14 && id == 0xC6 && v <= 3) kbd = v;  // 4, 5 and an edit to the same value write nothing
            else if (on14 && id == 0xC5) want[2] = w2::sampleFilterFreqWord(v);
            else if (on14 && id == 0xC7) want[3] = w2::sampleFilterVelAmtWord(v);
            const std::string w = hex8(want[0]) + " " + hex8(want[1]) + " " + hex8(want[2]) + " " + hex8(want[3]);
            ++events;
            if (e >= got.size() || w != got[e]) {  // fewer events than messages: the rest differ
                std::printf("words %s event %zu (%s): got %s want %s\n", name.c_str(), e, m.c_str(),
                            e < got.size() ? got[e].c_str() : "?", w.c_str());
                ++bad;
            }
        }
        bad += int(got.size() > midi.size());  // more events than messages
    }
    std::printf("ARM words: %d events, %d differ\n", events, bad);
    return bad + (events == 0);
}

// --- The voice core ------------------------------------------------------------------------

enum class Spoil { None, LanesSwapped, StatesKept, NoteUp, TypeWithoutEnable };

constexpr int kFirst = 296, kOn = 300, kPasses = 500;

struct Result {
    int block = 0, samples = 0, words = 0;  // differing block words, sample words; sample words compared
};

Result runCase(const std::string& s, std::size_t at, Spoil spoil) {
    const int typeWord = number(s, "type", at), freq = number(s, "freq", at), kbd = number(s, "kbd", at),
              velamt = number(s, "velamt", at), vel = number(s, "vel", at);
    const int note = number(s, "note", at) + (spoil == Spoil::NoteUp ? 12 : 0);
    const std::string in = field(s, "in", at), out = field(s, "out", at);
    const std::string blockOn = field(s, "block_on", at), blockNext = field(s, "block_next", at);
    w2::SampleFilterWords w;
    // The oracle cases carry the type word; Enable off is -1, which the spoil reads as type 0.
    w.type = spoil == Spoil::TypeWithoutEnable && typeWord < 0 ? 0 : typeWord;
    w.freq = w2::sampleFilterFreqWord(freq);
    w.kbd = *w2::sampleFilterKbdWord(kbd);
    w.velAmt = w2::sampleFilterVelAmtWord(velamt);

    // Word 2 k + l of a pass is sample k of lane l (PEx, PEy interleaved).
    const auto laneOf = [&](int l) { return spoil == Spoil::LanesSwapped ? 1 - l : l; };
    const auto samples = [&](const std::string& hex, int pass) {
        w2::SampleFilter::Samples x{};
        for (int k = 0; k < 4; ++k)
            for (int l = 0; l < 2; ++l) x[laneOf(l)][k] = std::bit_cast<float>(word(hex, 8 * (pass - kFirst) + 2 * k + l));
        return x;
    };

    w2::SampleFilter f;
    Result r;
    // The block's words 10..21: the six states, both lanes interleaved.
    const auto stateDiffs = [&](const std::string& block) {
        int n = 0;
        for (int i = 0; i < 12; ++i) n += word(block, 10 + i) != std::bit_cast<std::uint32_t>(f.states(i & 1)[i >> 1]);
        return n;
    };
    f.noteOn(w, note, vel);
    if (spoil == Spoil::StatesKept)  // states from the passes before the key on, kept through it
        for (int p = kFirst; p < kOn; ++p) f.step(samples(in, p));
    // Block at the key on's pass: type, type, cutoff, cutoff; then the six states of both lanes.
    const std::uint32_t cut = std::uint32_t(f.cutoff());
    const std::uint32_t wantOn[4] = {std::uint32_t(w.type), std::uint32_t(w.type), cut, cut};
    for (int i = 0; i < 4; ++i) r.block += word(blockOn, i) != wantOn[i];
    r.block += stateDiffs(blockOn);
    if (out.substr(64 * (kOn - kFirst), 64) != std::string(64, '-')) ++r.samples;  // the key on's pass runs nothing
    for (int p = kOn + 1; p < kPasses; ++p) {
        const auto y = f.step(samples(in, p));
        if (p == kOn + 1) {  // block after one pass: 1.0, c1, c2, then the states
            const std::uint32_t c1 = std::bit_cast<std::uint32_t>(f.c1()), c2 = std::bit_cast<std::uint32_t>(f.c2());
            const std::uint32_t want[10] = {wantOn[0], wantOn[1], wantOn[2], wantOn[3], 0x3F800000u, 0x3F800000u,
                                            c1, c1, c2, c2};
            for (int i = 0; i < 10; ++i) r.block += word(blockNext, i) != want[i];
            r.block += stateDiffs(blockNext);
        }
        for (int k = 0; k < 4; ++k)
            for (int l = 0; l < 2; ++l) {
                ++r.words;
                r.samples += word(out, 8 * (p - kFirst) + 2 * k + l) != std::bit_cast<std::uint32_t>(y[laneOf(l)][k]);
            }
    }
    return r;
}

int tableFailures(const std::string& s) {
    int bad = 0;
    const std::string a = field(s, "table_a", s.rfind("\"table_a\"")), b = field(s, "table_b", s.rfind("\"table_b\""));
    for (std::size_t i = 0; i < 130; ++i) {  // entry 129 is both tables'
        bad += word(a, i) != w2::kSampleCutoffBits[i];
        bad += word(b, i) != w2::kSampleCutoffBits[129 + i];
    }
    const std::string clip = field(s, "clip", s.rfind("\"clip\""));
    bad += clip != "3f8000003f800000";  // filter_detail::stage clips at +-1.0
    std::printf("tables: %d words differ\n", bad);
    return bad;
}

// --- The interpolator ------------------------------------------------------------------------

int interpolatorDiffs(bool forgets) {
    const std::string s = read("stream.json");
    std::size_t p = s.find("\"impulse\": {");
    int bad = 0;
    for (std::size_t b = 0; b < 4; ++b) {   // the buffer's words: lane x's two frames, then lane y's
        p = s.find("\"" + std::to_string(b) + "\": [", p) + 3;
        w2::Interpolator twice;
        for (int pass = 0; pass < 8; ++pass) {
            const std::string hex = quoted(s, p);
            std::array<std::array<float, 2>, 2> in{};
            if (pass == 0) in[b / 2][b % 2] = 1.0f;
            if (forgets) twice = {};
            const auto& y = twice.step(in);
            for (std::size_t i = 0; i < 8; ++i) bad += word(hex, i) != std::bit_cast<std::uint32_t>(y[i % 2][i / 2]);
        }
    }
    return bad;
}

// smpflt.json's cases again, from the stream words that fed them (the generator of
// tools/wave2/w2_smpflt.py feed()): the interpolator's output is the filter's recorded input, the
// key on at pass 300 clearing its states and running nothing. `carried`: the states kept through it.
int fedDiffs(const std::string& s, bool carried) {
    int bad = 0;
    for (const auto& [name, at] : cases(s)) {
        const std::string in = field(s, "in", at), kind = field(s, "feed", at);
        w2::Interpolator twice;
        std::uint32_t seed = 12345;
        for (int pass = 250; pass < kPasses; ++pass) {
            std::array<std::array<float, 2>, 2> x;
            for (std::size_t i = 0; i < 4; ++i) {
                seed = (seed * 1103515245u + 12345u) & 0x7FFFFFFFu;
                const double n = double(seed) / 0x40000000 - 1.0;
                x[i / 2][i % 2] = float(kind == "noise" ? 0.9 * n : kind == "loud" ? 3.0 * n : pass >= 308 ? 0.5 : 0.0);
            }
            if (pass == kOn) {
                if (!carried) twice = {};
                continue;
            }
            const auto& y = twice.step(x);
            if (pass < kFirst) continue;
            for (std::size_t i = 0; i < 8; ++i)
                bad += word(in, 8 * std::size_t(pass - kFirst) + i) != std::bit_cast<std::uint32_t>(y[i % 2][i / 2]);
        }
    }
    return bad;
}

int interpolatorFailures() {
    const std::string fed = read("smpflt.json");
    const int cleared = fedDiffs(fed, false), carried = fedDiffs(fed, true);
    std::printf("interpolator, the filter cases' feed: %d words differ; its states carried through the key on %d\n", cleared,
                carried);
    const int bad = interpolatorDiffs(false), control = interpolatorDiffs(true);
    std::printf("interpolator: %d of 256 words differ; with its states forgotten %d\n", bad, control);
    return bad + (control == 0) + cleared + (carried == 0);
}

// --- Eight voices at once --------------------------------------------------------------------

int lanesDiffs(bool neighbour) {
    constexpr int kWidth = nordvst::synth::SampleFilterLanes::kWidth;
    struct Scalar {
        w2::Interpolator twice;
        w2::SampleFilter filter;
    };
    nordvst::synth::SampleFilterLanes lanes;
    std::array<Scalar, std::size_t(kWidth)> scalar;
    const auto start = [&](int k, int type, int freq) {
        const w2::SampleFilterWords w{.type = type, .kbd = 0, .freq = w2::sampleFilterFreqWord(freq), .velAmt = 0};
        lanes.start(k, w, 60, 100);
        scalar[std::size_t(k)] = {};
        scalar[std::size_t(k)].filter.noteOn(w, 60, 100);
    };
    for (int k = 0; k < kWidth; ++k) start(k, k % 3 - 1, 18 * k);   // types -1, 0, 1 in turn
    std::uint32_t seed = 1;
    int bad = 0;
    for (int call = 0; call < 3000; ++call) {
        if (call == 1000) start(1, -1, 90), start(3, 1, 127), start(6, 0, 10);
        // noise past the clip, then a silence that ends on a negative read, its tail going tiny
        const float level = call % 500 < 60 ? 5.0f : 0.0f;
        alignas(32) float x[2][4][kWidth];
        for (auto& channel : x)
            for (auto& frame : channel)
                for (float& v : frame) {
                    seed = seed * 1664525u + 1013904223u;
                    v = level * float(std::int32_t(seed)) * 0x1p-31f;
                }
        std::array<w2::SampleFilter::Samples, std::size_t(kWidth)> want;
        for (std::size_t k = 0; k < want.size(); ++k)
            for (int i = 0; i < 4; i += 2) {
                const auto& in = x;
                auto& to = want[k];
                for (std::size_t c = 0; c < 2; ++c) to[c][std::size_t(i)] = in[c][i][k], to[c][std::size_t(i + 1)] = in[c][i + 1][k];
                if (!scalar[k].filter.enabled()) continue;
                const auto& y = scalar[k].filter.step(
                    scalar[k].twice.step({{{in[0][i][k], in[0][i + 1][k]}, {in[1][i][k], in[1][i + 1][k]}}}));
                for (std::size_t c = 0; c < 2; ++c) to[c][std::size_t(i)] = y[c][1], to[c][std::size_t(i + 1)] = y[c][3];
            }
        for (int c = 0; c < 2; ++c) lanes.run(c, x[c], 0xFFu);
        for (int k = 0; k < kWidth; ++k)
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < 4; ++i)
                    bad += std::bit_cast<std::uint32_t>(x[c][i][k])
                           != std::bit_cast<std::uint32_t>(want[std::size_t(neighbour ? k ^ 1 : k)][std::size_t(c)][std::size_t(i)]);
    }
    return bad;
}

int lanesFailures() {
    const int bad = lanesDiffs(false), control = lanesDiffs(true);
    std::printf("eight voices at once: %d of 192000 words differ; against the neighbour's %d\n", bad, control);
    return bad + (control == 0);
}

// --- The rate in the plugin ------------------------------------------------------------------

constexpr double kF = nordvst::synth::AnalogSection::kSamplesRate;
using Signal = std::vector<float>;

double gain(const Signal& x, double hz, double rate) {
    std::complex<double> a{};
    for (std::size_t i = 0; i < x.size(); ++i)
        if (x[i] != 0.0f) a += double(x[i]) * std::polar(1.0, -2.0 * 3.14159265358979 * hz / rate * double(i));
    return std::abs(a);
}

double dB(double ratio) { return 20.0 * std::log10(std::max(ratio, 1e-9)); }

// A stroke that is one impulse, on key 60 through the section, from just before it sounds.
Signal sectionImpulse(bool on, int type, int freq) {
    namespace s = nordvst::synth;
    namespace nsmp = nordvst::nsmp;
    constexpr int kAt = 4000, kFrames = 12000;
    nsmp::Instrument inst;
    nsmp::Stroke st;
    st.channels = 1;
    st.sampleRate = 43402;
    st.audio.channels.assign(1, std::vector<nsmp::Sample>(kFrames, nsmp::Sample(0)));
    st.audio.channels[0][kAt] = nsmp::Sample(8000);
    st.ok = true;
    inst.strokes.push_back(st);
    nsmp::Zone z;
    z.keyLow = 0, z.keyHigh = 127, z.rootKey = 60, z.velocityLow = 0, z.velocityHigh = 127, z.stroke = 0;
    inst.map.zones = {z};
    inst.ok = true;
    s::AnalogSection sec;
    sec.setWorkers(0);
    sec.prepare();
    sec.setSamples(true);
    sec.setInstrument(&inst);
    s::AnalogSection::Settings set;
    set.adr = {.attack = 0, .decay = 127};
    set.filterOn = false;
    set.sampleFilter = {.on = on, .type = type, .freq = freq};
    sec.set(set);
    sec.noteOn(60, 100);
    Signal l(kFrames), r(kFrames);
    for (int d = 0; d < kFrames; d += 60) sec.render(l.data() + d, r.data() + d, 60);
    return Signal(l.begin() + kAt - 16, l.end());
}

// The port, which the cases above hold to the oracle, on a stream of frames.
Signal stepped(Signal in, int type, int freq) {
    w2::SampleFilter f;
    f.noteOn({.type = type, .kbd = 0, .freq = w2::sampleFilterFreqWord(freq), .velAmt = 0}, 60, 100);
    for (std::size_t i = 0; i + 4 <= in.size(); i += 4) {
        w2::SampleFilter::Samples x;
        for (std::size_t k = 0; k < 4; ++k) x[0][k] = x[1][k] = in[i + k];
        const auto& y = f.step(x);
        for (std::size_t k = 0; k < 4; ++k) in[i + k] = y[0][k];
    }
    return in;
}

// The frequency where `h` falls 3 dB below its value at 10 Hz.
template <class H>
double corner(H h) {
    const double ref = h(10.0);
    double hz = 10.0;
    while (hz < 20000.0 && dB(h(hz) / ref) > -3.0) hz *= 1.005;
    return hz;
}

int rateFailures() {
    // lane x of buffer word 0's impulse response: 32 frames at 2F
    const std::string s = read("stream.json");
    std::size_t p = s.find("\"0\"", s.find("\"impulse\": {")) + 3;
    Signal interpolator(16000, 0.0f), impulse(16000, 0.0f);
    for (std::size_t i = 0; i < 32; i += 4) {
        const std::string hex = quoted(s, p);
        for (std::size_t k = 0; k < 4; ++k) interpolator[i + k] = std::bit_cast<float>(word(hex, 2 * k));
    }
    impulse[0] = 1.0f;

    const Signal off = sectionImpulse(false, 0, 127);
    int bad = 0;
    std::printf("the plugin's sample filter, -3 dB without the interpolator's own loss; worst error 40 Hz .. 16 kHz\n");
    for (const int type : {0, 1})
        for (const int freq : {48, 64, 80, 96, 112, 127}) {
            const Signal on = sectionImpulse(true, type, freq), filter = stepped(impulse, type, freq),
                         path = stepped(interpolator, type, freq);
            // each frame of F enters as two of 2F: the response's two phases sum to 1 each
            const auto wave2 = [&](double hz) { return gain(path, hz, 2 * kF) / 2.0; };
            const double want = corner([&](double hz) { return gain(filter, hz, 2 * kF); });
            struct Compared {
                double hz, worst;
                bool ok;
            };
            const auto compare = [&](auto h) {
                const double got = corner([&](double hz) { return h(hz) * 2.0 / gain(interpolator, hz, 2 * kF); });
                double worst = 0.0;
                for (double hz = 40.0; hz < 16000.0; hz *= 1.06)
                    if (dB(wave2(hz)) > -60.0) worst = std::max(worst, std::fabs(dB(h(hz) / wave2(hz))));
                return Compared{got, worst, std::fabs(got / want - 1.0) < 0.01 && worst < 0.06};
            };
            const Compared plugin = compare([&](double hz) { return gain(on, hz, kF) / gain(off, hz, kF); });
            // what the plugin did before: the filter alone, its frames at F
            const Compared atF = compare([&](double hz) { return gain(filter, hz, kF); });
            std::printf("  type %d freq %3d: %8.1f Hz, the Wave 2 %8.1f, %.3f dB; stepped at F %8.1f, %.1f dB%s%s\n", type,
                        freq, plugin.hz, want, plugin.worst, atF.hz, atF.worst, plugin.ok ? "" : "  FAIL",
                        atF.ok ? "  NOT CAUGHT" : "");
            bad += !plugin.ok + atF.ok;
        }
    return bad;
}

}  // namespace

int main() {
    int fail = wordFailures();
    fail += interpolatorFailures();
    fail += lanesFailures();
    fail += rateFailures();
    const std::string s = read("smpflt.json");
    const auto all = cases(s);
    if (all.empty()) {
        std::printf("no cases read\n");
        return 1;
    }
    fail += tableFailures(s);
    int words = 0;
    for (const auto& [name, at] : all) {
        const Result r = runCase(s, at, Spoil::None);
        words += r.words;
        std::printf("%-42s block %d, samples %d of %d differ\n", name.c_str(), r.block, r.samples, r.words);
        fail += r.block != 0 || r.samples != 0;
    }
    std::printf("%d cases, %d sample words compared\n", int(all.size()), words);
    const char* names[] = {"", "lanes swapped", "states kept at the key on", "note an octave up",
                           "type without Enable"};
    for (Spoil spoil : {Spoil::LanesSwapped, Spoil::StatesKept, Spoil::NoteUp, Spoil::TypeWithoutEnable}) {
        int caught = 0;
        for (const auto& [name, at] : all) {
            const Result r = runCase(s, at, spoil);
            caught += r.block != 0 || r.samples != 0;
        }
        std::printf("negative control (%s): %d of %d cases fail%s\n", names[int(spoil)], caught, int(all.size()),
                    caught ? "" : " -- NOT CAUGHT");
        fail += caught == 0;
    }
    std::printf(fail ? "FAIL\n" : "PASS\n");
    return fail ? 1 : 0;
}
