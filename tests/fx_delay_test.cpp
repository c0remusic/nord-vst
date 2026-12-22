// DELAY: the firmware time laws against nd-matrix-1's, the unit against
// nd-matrix-1's engine delay stage, and the unit's properties.
//
// The reference (golden/delay_rust.h, tools/ndm1_delay_dump.rs) is
// nd-matrix-1's own code: fw_delay_time::delay_word for every TEMPO value,
// fw_delay_sync::sync_word, and the engine's process_delay at F with the
// firmware laws on, patched where the unit follows the manual instead
// (delay.h). Every check is held word for word.
//
// Every check is calibrated: run once as it is, which must pass, and once
// with a known fault, which must fail. A check whose failing path has not
// been seen proves nothing.

#include "fx/delay.h"
#include "fx/sharc.h"
#include "golden/compare.h"
#include "golden/delay_rust.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <tuple>
#include <vector>

namespace {

namespace fx = nordvst::fx;
namespace law = nordvst::fx::delay_law;
namespace r = golden::delay_rust;

std::uint32_t bits(float x) { return std::bit_cast<std::uint32_t>(x); }

int failures = 0;

void report(const char* what, bool ok, const char* detail) {
    std::printf("%-34s %s: %s\n", what, detail, ok ? "ok" : "FAILS");
    failures += !ok;
}

// ---- the time laws

// Words of delay_word that differ from nd-matrix-1's, of all 16 384. The
// faulty run scales by F / 1000 exactly instead of the ARM's 43.402339,
// which puts words one count off (nd-matrix-1 saw two in its 264 captures).
int timeWords(bool fault) {
    int off = 0;
    for (int v = 0; v <= law::kMaxRate; ++v) {
        const float w = fault ? float(std::min(std::floor(fx::sharc::kFirmwareRateHz / 1000.0 * law::index(v)),
                                               law::kMaxSamples))
                              : law::word(v);
        off += w != float(r::kTimeWords[v]);
    }
    return off;
}

// Words of sync_word that differ, 128 division steps at four tempi. The
// faulty run reads each step's neighbour, one division off where they change.
int syncWords(bool fault) {
    int off = 0;
    for (int b = 0; b < 4; ++b)
        for (int i = 0; i < 128; ++i) {
            const float w = law::syncWord(std::min(i + int(fault), 127) * 128, r::kBpms[b]);
            off += w != float(r::kSyncWords[b][i]);
        }
    return off;
}

void checkLaws() {
    char line[160];
    const int good = timeWords(false), bad = timeWords(true);
    std::snprintf(line, sizeof line, "%d of 16384 words differ; with K = F / 1000: %d differ", good, bad);
    report("time law, every TEMPO value", good == 0 && bad > 0, line);
    const int sGood = syncWords(false), sBad = syncWords(true);
    std::snprintf(line, sizeof line, "%d of 512 words differ; one step off: %d differ", sGood, sBad);
    report("sync law", sGood == 0 && sBad > 0, line);
    // TAP/SET's value of a time, back through the time law, and the firmware's own (run, OS v1.66, 2026-12-22)
    int off = 0;
    for (int ms = 20; ms <= 1500; ++ms) off += law::index(law::tapped(ms).value_or(-1)) != double(ms);
    const bool run = law::tapped(5) == law::kMaxRate && law::tapped(23) == 16072 && law::tapped(29) == 15674 && law::tapped(250) == 11008;
    std::snprintf(line, sizeof line, "%d of 1481 times come back another", off);
    report("a tapped time", off == 0 && run && !law::tapped(1501), line);
}

// The frame an impulse comes back at, TEMPO `v` under a clock of `bpm` (0: free), after a run on `before`.
int echoFrame(int v, double bpm, double before) {
    fx::Delay d;
    d.prepare(fx::sharc::kFirmwareRateHz);
    float x[2 * fx::Delay::kBlockFrames] = {};
    const auto run = [&](double clock) {
        d.set(true, v, 0, 127, fx::Delay::kNone, false, fx::Delay::kFilterNone, false, false, clock);
        d.processBlock(x);
    };
    run(before);
    std::fill(std::begin(x), std::end(x), 0.0f);
    x[0] = x[1] = 1.0f;
    for (int f = 0; f < 70000; f += fx::Delay::kBlockFrames) {
        run(bpm);
        for (int i = 0; i < fx::Delay::kBlockFrames; ++i)
            if (std::abs(x[2 * i]) > 0.5f) return f + i;
        std::fill(std::begin(x), std::end(x), 0.0f);
    }
    return -1;
}

// MST CLK: the echo falls at the sync word of the clock's tempo, also when the tempo moves while the
// unit is on. The faulty run leaves the clock out.
void checkClock() {
    char line[160];
    int good = 0, bad = 0, n = 0;
    for (const double bpm : {97.0, 120.0, 240.0, 300.0})
        for (const int v : {20 * 128, 64 * 128, 127 * 128})
            for (const double before : {0.0, 60.0, bpm}) {
                const int at = int(law::syncWord(v, bpm) + law::kEchoLatency);
                good += echoFrame(v, bpm, before) == at;
                bad += echoFrame(v, 0.0, before) == at;
                ++n;
            }
    std::snprintf(line, sizeof line, "%d of %d echoes at the clock's time; without the clock: %d", good, n, bad);
    report("MST CLK", good == n && bad < n && law::syncWord(0, 300.0) == law::syncWord(0, 240.0), line);
}

// ---- the unit against nd-matrix-1's engine stage

void noise(std::uint32_t& state, float* frame) {
    for (int ch = 0; ch < 2; ++ch) {
        state = state * 1664525u + 1013904223u;
        frame[ch] = float(state >> 8) / 16777216.0f - 0.5f;
    }
}

// The unit's output words for one setting, the second from `change` on, as
// the dump runs it. The faulty run moves one input sample by 16 ulps: ANALOG absorbs one.
std::vector<std::uint32_t> unitRun(const r::Setting& u, int frames, int change, bool fault) {
    fx::Delay d;
    d.prepare(fx::sharc::kFirmwareRateHz);
    std::vector<float> x(2 * std::size_t(frames), 0.0f);
    std::uint32_t state = r::kSeed;
    for (int i = 0; i < change; ++i) noise(state, x.data() + 2 * i);
    if (fault) x[200] = std::bit_cast<float>(bits(x[200]) + 16u);
    for (int i = 0; i < frames; i += fx::Delay::kBlockFrames) {
        const int s = i < change ? 0 : 1;
        d.set(true, u.tempo[s], u.feedback, u.mix, u.effect, u.variation[s], u.filter, u.pingPong, u.analog);
        d.processBlock(x.data() + 2 * i);
    }
    std::vector<std::uint32_t> out(x.size());
    std::transform(x.begin(), x.end(), out.begin(), bits);
    return out;
}

std::uint64_t fnv(const std::vector<std::uint32_t>& words) {
    std::uint64_t h = 0xCBF29CE484222325u;
    for (const std::uint32_t w : words)
        for (int b = 0; b < 4; ++b) h = (h ^ ((w >> (8 * b)) & 0xFFu)) * 0x100000001B3u;
    return h;
}

void name(char* what, std::size_t n, const char* kind, const r::Setting& u) {
    static const char* effects[] = {"-", "CHOR", "VIBE", "ENS", "FLAM", "SPACE"};
    static const char* filters[] = {"-", "HP", "LP", "BP"};
    std::snprintf(what, n, "%s %s%s %s%s%s", kind, effects[u.effect], u.variation[1] ? " II" : "",
                  filters[u.filter], u.pingPong ? " PING" : "", u.analog ? " ANALOG" : "");
}

void checkUnits() {
    char what[64], line[160];
    const int all = 2 * r::kFrames;
    for (const auto& u : r::kUnits) {
        const auto same = [&](bool fault) {
            const auto out = unitRun(u.s, r::kFrames, r::kChange, fault);
            int n = 0;
            for (int i = 0; i < all; ++i) n += out[std::size_t(i)] == u.out[i];
            return n;
        };
        const int good = same(false), bad = same(true);
        name(what, sizeof what, "unit", u.s);
        std::snprintf(line, sizeof line, "%d of %d words identical; an input 16 ulps off: %d", good, all, bad);
        report(what, good == all && bad < all, line);
    }
    // past the wrap of the line and of the effect ring: every word through
    // the fingerprint, and the last kTail frames word for word
    for (const auto& u : r::kLong) {
        const auto match = [&](bool fault, int& tail) {
            const auto out = unitRun(u.s, r::kLongFrames, r::kLongChange, fault);
            tail = 0;
            for (int i = 0; i < 2 * r::kTail; ++i) tail += out[out.size() - 2 * r::kTail + std::size_t(i)] == u.tail[i];
            return fnv(out) == u.fnv;
        };
        int tail = 0, tailBad = 0;
        const bool good = match(false, tail), bad = match(true, tailBad);
        name(what, sizeof what, "long", u.s);
        std::snprintf(line, sizeof line, "%d frames, fingerprint %s, tail %d of %d; an input 16 ulps off: %s",
                      r::kLongFrames, good ? "equal" : "DIFFERS", tail, 2 * r::kTail, bad ? "equal" : "differs");
        report(what, good && tail == 2 * r::kTail && !bad, line);
    }
}

// ---- the unit's properties

std::vector<float> run(fx::Delay& d, std::vector<float> x) {
    for (std::size_t i = 0; i + 2 * fx::Delay::kBlockFrames <= x.size(); i += 2 * fx::Delay::kBlockFrames)
        d.processBlock(x.data() + i);
    return x;
}

// The frame of the first echo of an impulse at frame `start` (MIX 64: send
// and dry at unity; FEEDBACK 0), and its value.
int firstEcho(int v, int start, float& value) {
    const int n = int(law::word(v)) + 64;
    std::vector<float> x(2 * std::size_t(n), 0.0f);
    x[2 * std::size_t(start)] = x[2 * std::size_t(start) + 1] = 1.0f;
    fx::Delay d;
    d.prepare(fx::sharc::kFirmwareRateHz);
    d.set(true, v, 0, 64, fx::Delay::kNone, false, fx::Delay::kFilterNone, false, false);
    const auto y = run(d, x);
    for (int i = start + 1; i < n; ++i)
        if (y[2 * std::size_t(i)] != 0.0f || y[2 * std::size_t(i) + 1] != 0.0f) {
            value = y[2 * std::size_t(i)];
            return i;
        }
    value = 0.0f;
    return -1;
}

// The RMS of the first repeat alone (FEEDBACK 0, MIX 127: no dry) of a 2 000-frame sine of `hz`, on the
// channels `left` and `right`.
double firstRepeat(double hz, int filter, bool analog, int effect = fx::Delay::kNone, float left = 1.0f,
                   float right = 1.0f, float peak = 0.1f, double* highest = nullptr) {
    constexpr int kOn = 2000;
    const int at = int(law::word(8192)) + 2, n = (at + kOn + 2000) / 4 * 4;
    std::vector<float> x(2 * std::size_t(n), 0.0f);
    for (int i = 0; i < kOn; ++i) {
        const float s = peak * float(std::sin(2.0 * 3.14159265358979323846 * hz * i / fx::sharc::kFirmwareRateHz));
        x[2 * std::size_t(i)] = left * s, x[2 * std::size_t(i) + 1] = right * s;
    }
    fx::Delay d;
    d.prepare(fx::sharc::kFirmwareRateHz);
    d.set(true, 8192, 0, 127, effect, false, filter, false, analog);
    const auto y = run(d, x);
    double sum = 0.0, top = 0.0;
    for (std::size_t i = 2 * std::size_t(at); i < y.size(); ++i) sum += double(y[i]) * y[i], top = std::max(top, double(std::fabs(y[i])));
    if (highest != nullptr) *highest = top;
    return std::sqrt(sum / double(y.size() - 2 * std::size_t(at)));
}

// The manual (v1.6x, pp. 50, 51) on the taps: "With the LP setting, all delay taps are passed through a Low
// Pass filter", FEEDBACK "at the lowest setting only the initial tap is heard", ANALOG distorts "with each
// tap", ENS is stereo, fed the audio. Each was seen failing on the engine's own order, whose first repeat
// went out before the FILTER and ANALOG, and whose ENS heard the left channel.
void checkManual() {
    char line[160];
    const auto db = [](double a, double b) { return 20.0 * std::log10(std::max(a, 1e-9) / std::max(b, 1e-9)); };
    for (const auto& [name, filter, lowDown, highDown] :
         {std::tuple{"LP", fx::Delay::kLp, false, true}, {"HP", fx::Delay::kHp, true, false}, {"BP", fx::Delay::kBp, true, true}}) {
        const double low = db(firstRepeat(60.0, filter, false), firstRepeat(60.0, 0, false));
        const double high = db(firstRepeat(9000.0, filter, false), firstRepeat(9000.0, 0, false));
        std::snprintf(line, sizeof line, "FEEDBACK 0: 60 Hz %+.1f dB, 9 kHz %+.1f dB", low, high);
        report((std::string(name) + " on the first repeat").c_str(), (low < -6.0) == lowDown && (high < -6.0) == highDown, line);
    }
    double clean = 0.0, analog = 0.0;
    firstRepeat(440.0, 0, false, 0, 1.0f, 1.0f, 2.0f, &clean), firstRepeat(440.0, 0, true, 0, 1.0f, 1.0f, 2.0f, &analog);
    std::snprintf(line, sizeof line, "FEEDBACK 0, a sine of 2: peak %.2f, without %.2f", analog, clean);
    report("ANALOG on the first repeat", analog < 1.0 && clean > 1.9, line);
    const double l = firstRepeat(440.0, 0, false, fx::Delay::kEnsemble, 1.0f, 0.0f);
    const double r = firstRepeat(440.0, 0, false, fx::Delay::kEnsemble, 0.0f, 1.0f);
    std::snprintf(line, sizeof line, "right alone %+.1f dB from left alone", db(r, l));
    report("ENS hears both channels", std::fabs(db(r, l)) < 0.1, line);
}

void checkProperties() {
    char line[160];
    // an impulse at frame 0 echoes at the law's count, trunc(c[0x15]) + 2,
    // at unity; the faulty run puts the impulse one frame late
    for (const int v : {0, 1024, 8192, 13952, 16383}) {
        const int want = int(law::word(v)) + 2;
        float value = 0.0f, badValue = 0.0f;
        const int at = firstEcho(v, 0, value), badAt = firstEcho(v, 1, badValue);
        const bool good = at == want && value == 1.0f, bad = badAt == want && badValue == 1.0f;
        std::snprintf(line, sizeof line, "v = %5d: echo at %d, value %.3f, law %d; impulse 1 late: %d", v, at,
                      double(value), want, badAt);
        report("impulse, first echo", good && !bad, line);
    }

    std::vector<float> dry(2 * 4096);
    std::uint32_t state = 7;
    for (std::size_t i = 0; i < dry.size(); i += 2) noise(state, dry.data() + i);

    fx::Delay off;
    off.set(false, 16000, 100, 100, fx::Delay::kSpace, true, fx::Delay::kBp, true, true);
    fx::Delay on;
    on.set(true, 16000, 100, 100, fx::Delay::kSpace, true, fx::Delay::kBp, true, true);
    const bool through = run(off, dry) == dry, onChanges = run(on, dry) != dry;
    report("off", through && onChanges,
           through ? "passes the signal through bit for bit (on changes it)" : "CHANGES the signal");

    // switching on clears the line: after noise past the line's whole length,
    // off then on, silence in gives silence out at the longest time, which
    // reads where the old noise still lies; without the off / on it comes out
    const std::vector<float> silence(2 * 4096, 0.0f);
    const auto tail = [&](bool cycle) {
        fx::Delay d;
        const auto set = [&](bool on) {
            d.set(on, 0, 100, 64, fx::Delay::kNone, false, fx::Delay::kFilterNone, false, false);
        };
        set(true);
        for (std::size_t fed = 0; fed < 140000; fed += dry.size() / 2) run(d, dry);
        if (cycle) {
            set(false);
            set(true);
        }
        const auto y = run(d, silence);
        double peak = 0.0;
        for (const float s : y) peak = std::max(peak, double(std::fabs(s)));
        return peak;
    };
    const double cleared = tail(true), kept = tail(false);
    std::snprintf(line, sizeof line, "peak after off / on %.2e; without %.2e", cleared, kept);
    report("switching on clears the line", cleared == 0.0 && kept > 0.01, line);

    // ANALOG glides to a new time only once the line holds something: a host's tempo that comes with its first
    // block finds the repeats in place, one that comes later bends them
    const auto moved = [&](double from, double to, bool played, int taps = 0) {
        fx::Delay d;
        const auto at = [&](double bpm, int tapped) { d.set(true, 8192, 0, 127, fx::Delay::kNone, false, fx::Delay::kFilterNone, false, true, bpm, tapped); };
        at(from, 0);
        if (played) run(d, dry);
        at(to, taps);
        std::vector<float> y;
        for (int i = 0; i < 9; ++i) {
            const auto more = run(d, dry);
            y.insert(y.end(), more.begin(), more.end());
        }
        return y;
    };
    const auto there = moved(120.0, 120.0, true);
    const bool inPlace = moved(120.0, 118.0, false) == moved(118.0, 118.0, false), bends = moved(118.0, 120.0, true) != there;
    report("ANALOG, a tempo before the first frame", inPlace && bends,
           !inPlace ? "GLIDES over an empty line" : bends ? "in place; a later one glides" : "a later one does NOT glide");
    // a tapped one is there at once (manual p. 50): the repeats of a unit that had it all along
    const bool jumps = moved(118.0, 120.0, true, 1) == there;
    report("ANALOG, a tapped time", jumps, jumps ? "bends no repeat" : "BENDS the repeats");
}

} // namespace

int main() {
    golden::flushDenormals();
    checkLaws();
    checkClock();
    checkUnits();
    checkProperties();
    checkManual();
    std::printf("%s\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
