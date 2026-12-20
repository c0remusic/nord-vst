// The filter DRIVE of source/synth/drive.h (analog-port ticket 20) against the Stage 4 firmware run
// in nd-matrix-1's SHARC oracle (golden/synth_drive_oracle.h, tools/ndm1_synth_drive_oracle.py):
//
// - the block, word for word: 192 passes of ORG core 2's slot-0 block, DRIVE 0..3 on a normal type
//   and on the ladder at the ARM's records, both lanes, 4 samples a lane, 529 of the 1536 words in
//   Q31 saturation; V and A read from lane x for both lanes, as the firmware's broadcast loads do;
// - the eight-lane form the voices run (drive), a voice's own bus, against the same arithmetic,
//   and its four-lane rounding against the scalar's, ties included (the golden reaches none);
// - the ladder stage's own f16 and f18 (FilterCoefs gainIn, gainOut; the f16 the voices load on eight
//   lanes against it) over 33 positions and 6
//   resonances, both lanes, word for word; every other type's 1.0;
// - the ARM's records (driveRecord) against the words its commit sent in a run;
// - a SAMPLES voice's bus on the voice core, the same block (golden/synth_samples_drive.h,
//   tools/ns4_samples_drive_oracle.py), and the curve the firmware latched for each filter there.
//
// Calibrated: the block with w42 and w44 swapped, the ladder's f16 with row 4 in place of row 3,
// and a record one DRIVE off, each fail.

#include "golden/synth_drive_oracle.h"
#include "golden/synth_samples_drive.h"
#include "synth/drive.h"

#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <utility>

namespace {

namespace s = nordvst::synth;
namespace g = nordvst::golden::synth_drive;

int failures = 0;

void check(bool ok, const char* what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}

std::uint32_t word(float x) { return std::bit_cast<std::uint32_t>(x); }
double reg(std::uint32_t w) { return double(nordvst::fx::sharc::value(w)); }

constexpr s::DriveCurve kCurveOf[3] = {s::DriveCurve::line, s::DriveCurve::curve, s::DriveCurve::ladder};

// One golden case's two lanes (x, y in lanes 0, 1 of the register, again in 2, 3) through
// driveShape, the bus added and stored: the words off the oracle's. `swap` exchanges w42 and w44.
int caseOff(const std::uint32_t* c, bool swap) {
    const auto lanes = [](std::uint32_t x, std::uint32_t y) { return _mm256_setr_pd(reg(x), reg(y), reg(x), reg(y)); };
    const std::uint32_t *w42 = c + 1, *w44 = c + 3, *v = c + 5, *a = c + 7, *f16 = c + 9, *f18 = c + 11;
    if (swap) std::swap(w42, w44);
    // V and A broadcast: lane y takes lane x's
    const s::DriveGains gains = s::driveGains(lanes(f16[0], f16[1]), lanes(v[0], v[0]), lanes(a[0], a[0]),
                                              lanes(w42[0], w42[1]), lanes(f18[0], f18[1]), lanes(w44[0], w44[1]));
    const std::uint32_t* lane[2] = {c + 13, c + 25};   // per lane x[4], bus[4], out[4]
    int off = 0;
    for (int j = 0; j < 4; ++j) {
        const auto f = [](std::uint32_t w) { return std::bit_cast<float>(w); };
        const __m128 x = _mm_setr_ps(f(lane[0][j]), f(lane[1][j]), f(lane[0][j]), f(lane[1][j]));
        const __m256d z = s::driveShape(x, gains, _mm_set1_epi32(s::driveCurveBase(kCurveOf[c[0]])));
        alignas(16) float out[4];
        _mm_store_ps(out, nordvst::synth::sharc40::store(s::sharc40::add(lanes(lane[0][4 + j], lane[1][4 + j]), z)));
        for (int l = 0; l < 2; ++l) off += word(out[l]) != lane[l][8 + j] || word(out[l + 2]) != lane[l][8 + j];
    }
    return off;
}

// The eight-lane drive() on the golden inputs, a zero bus, against driveSample (the same block on
// one lane): the words off. Lane k is case k's lane x. `gainsOff` counts the gain words of the
// eight-lane driveGains (the voices', f18 a scalar) that differ from the four-lane ones, of
// `gainsN`, each lane with its own f18 as the call's.
int lanesOff(int& gainsOff, int& gainsN) {
    int off = 0, n = 0;
    gainsOff = gainsN = 0;
    for (int at = 0; at + 8 <= g::kBlockCases; at += 8)
        for (int j = 0; j < 4; ++j) {
            alignas(32) float x[8], f16[8], v[8], f18[8], want[8];
            alignas(16) std::int32_t base[8];
            for (int k = 0; k < 8; ++k) {
                const std::uint32_t* c = g::kBlock + std::size_t(at + k) * g::kBlockWords;
                x[k] = std::bit_cast<float>(c[13 + j]);
                f16[k] = std::bit_cast<float>(c[9]), v[k] = std::bit_cast<float>(c[5]), f18[k] = std::bit_cast<float>(c[11]);
                base[k] = s::driveCurveBase(kCurveOf[c[0]]);
                const s::DriveRecord rec{c[0] != 0, std::bit_cast<float>(c[1]), std::bit_cast<float>(c[3])};
                want[k] = s::driveSample(x[k], f16[k], v[k], 1.0f, rec, f18[k], kCurveOf[c[0]]);
            }
            // the eight cases of a block share one configuration (24 a configuration)
            const std::uint32_t* c0 = g::kBlock + std::size_t(at) * g::kBlockWords;
            s::DriveGains gains[2];
            for (int h = 0; h < 2; ++h) {
                const auto lanes4 = [h](const float* w) { return _mm256_cvtps_pd(_mm_load_ps(w + 4 * h)); };
                gains[h] = s::driveGains(lanes4(f16), lanes4(v), _mm256_set1_pd(1.0), _mm256_set1_pd(std::bit_cast<float>(c0[1])),
                                         lanes4(f18), _mm256_set1_pd(std::bit_cast<float>(c0[3])));
            }
            for (int k = 0; k < 8; ++k) {   // f18 is the call's there: lane k's, lane k compared
                s::DriveGains eight[2];
                s::driveGains(eight, s::FV::load(f16), s::FV::load(v), 1.0f, std::bit_cast<float>(c0[1]), f18[k],
                              std::bit_cast<float>(c0[3]));
                alignas(32) double a[2][4], b[2][4];
                _mm256_store_pd(a[0], eight[k / 4].in31), _mm256_store_pd(a[1], eight[k / 4].out);
                _mm256_store_pd(b[0], gains[k / 4].in31), _mm256_store_pd(b[1], gains[k / 4].out);
                for (int i = 0; i < 2; ++i, ++gainsN)
                    gainsOff += std::bit_cast<std::uint64_t>(a[i][k % 4]) != std::bit_cast<std::uint64_t>(b[i][k % 4]);
            }
            const __m128i b[2] = {_mm_load_si128(reinterpret_cast<const __m128i*>(base)),
                                  _mm_load_si128(reinterpret_cast<const __m128i*>(base + 4))};
            alignas(32) float got[8];
            s::FV y = s::FV::load(x);
            s::FV* const one[1] = {&y};
            s::drive<1>(one, gains, b);
            y.store(got);
            for (int k = 0; k < 8; ++k, ++n) off += word(got[k]) != word(want[k]);
        }
    return n == 4 * g::kBlockCases ? off : -1;
}

// The ladder's f16 / f18 of FilterCoefs at the golden rows: words off, lane x and lane y (lane x's
// p, its own resonance for f16, lane x's for f18). `wrongRow`: row 4 in place of row 3.
int ladderOff(bool wrongRow) {
    int off = 0;
    for (int i = 0; i < g::kLadderRows; ++i) {
        const std::uint32_t* r = g::kLadder + 7 * i;
        const float p = std::bit_cast<float>(r[0]);
        const auto coefs = [&](int res) {
            return s::FilterCoefs::make(p, s::FilterRes::make(s::FilterType::Ladder, s::TablePos{res, 0.0f}));
        };
        const s::FilterCoefs x = coefs(int(r[1])), y = coefs(int(r[2]));
        float f16x = x.gainIn(), f16y = y.gainIn();
        if (wrongRow) {
            const auto row4 = [&](int res) {
                using namespace s::sharc40;
                const double fr = x.at.fr;
                const double lo = nordvst::fx::sharc::f(s::filter_tables::kRow4[x.at.idx]);
                const double hi = nordvst::fx::sharc::f(s::filter_tables::kRow4[x.at.idx + 1]);
                return store(add(1.0, mul(add(mul(1.0 - fr, lo), mul(fr, hi)), double(res) / 128.0)));
            };
            f16x = row4(int(r[1])), f16y = row4(int(r[2]));
        }
        off += (word(f16x) != r[3]) + (word(f16y) != r[4]) + (word(x.gainOut) != r[5]) + (word(x.gainOut) != r[6]);
    }
    return off;
}

// The eight-lane f16 the voices load (FilterCoefsLanes::load) against the scalar's, each golden
// row's two coefficients in a lane, eight rows a register: the words off, of `n`.
int ladderLanesOff(int& n) {
    int off = 0;
    n = 0;
    s::FilterCoefsLanes lanes;
    s::FilterCoefs co[8];
    for (int i = 0; i < 2 * g::kLadderRows; ++i) {
        const std::uint32_t* r = g::kLadder + 7 * (i / 2);
        co[i % 8] = s::FilterCoefs::make(std::bit_cast<float>(r[0]),
                                         s::FilterRes::make(s::FilterType::Ladder, s::TablePos{int(r[1 + i % 2]), 0.0f}));
        lanes.set(i % 8, co[i % 8]);
        if (i % 8 != 7) continue;
        s::FilterCoefsV p;
        lanes.load(p, s::FilterType::Ladder);
        for (int k = 0; k < 8; ++k, ++n) off += word(p.gainIn.lane(k)) != word(co[k].gainIn());
    }
    return off;
}

// The four-lane sharc40::round32 against the scalar's (the LFO's, synth_lfo_test) on exact sums and
// products of random 32-bit values, every binade the block reaches, and on built ties, hi half way
// with lo leaning up, down or not at all, both signs: the words off, of `n`. The golden reaches no
// tie, so this is what holds the vector form's tie step.
int round32Off(int& n) {
    std::uint64_t seed = 0x9E3779B97F4A7C15ull;
    const auto next = [&] {
        seed ^= seed << 13, seed ^= seed >> 7, seed ^= seed << 17;
        return seed;
    };
    // a random register value: a 32-bit significand, exponent -40..+8, either sign
    const auto value = [&] {
        const std::uint64_t r = next();
        const double m = double((r >> 32) | 0x80000000u) * 0x1p-31;
        return std::ldexp((r & 1) ? -m : m, int(r % 49) - 40);
    };
    alignas(32) double hi[4], lo[4], got[4];
    int off = 0;
    n = 0;
    const auto run = [&] {
        _mm256_store_pd(got, s::sharc40::round32(_mm256_load_pd(hi), _mm256_load_pd(lo)));
        for (int k = 0; k < 4; ++k, ++n) off += std::bit_cast<std::uint64_t>(got[k]) != std::bit_cast<std::uint64_t>(s::sharc40::round32(hi[k], lo[k]));
    };
    for (int i = 0; i < 100000; ++i) {
        for (int k = 0; k < 4; ++k) {
            const double a = value(), b = value();
            if (k % 2) {
                hi[k] = a * b, lo[k] = std::fma(a, b, -hi[k]);
            } else {
                const double s = a + b, v = s - a;
                hi[k] = s, lo[k] = (a - (s - v)) + (b - v);
            }
        }
        run();
    }
    // ties: M + 1/2 steps of the grid g, M a 32-bit significand, so hi is half way; lo leans up,
    // down (lanes 0, 1) or is 0 (every third pass); lanes 2, 3 negative. `leans` counts the lanes
    // whose scalar rounding lo turns, so the tie step is reached.
    int leans = 0;
    for (int i = 0; i < 3000; ++i) {
        const double g = std::ldexp(1.0, int(next() % 49) - 71);
        for (int k = 0; k < 4; ++k) {
            const double sign = (k & 2) ? -1.0 : 1.0;
            hi[k] = sign * (double((next() >> 32) | 0x80000000u) + 0.5) * g;
            lo[k] = i % 3 == 0 ? 0.0 : ((k & 1) ? g : -g) * 0x1p-40;
            leans += s::sharc40::round32(hi[k], g * 0x1p-40) != s::sharc40::round32(hi[k], -g * 0x1p-40);
        }
        run();
    }
    return leans == 4 * 3000 ? off : -1;
}

// The four-lane sharc40::mul and add against the scalar's, on random register values and on
// products built to round half way (an odd 32-bit significand times 1.5) or to a power of two (two
// all-ones significands): the words off, of `n`. The four-lane mul rounds by an fma of its own, so
// this holds it apart from round32.
int mulAddOff(int& n) {
    std::uint64_t seed = 0xD1B54A32D192ED03ull;
    const auto next = [&] {
        seed ^= seed << 13, seed ^= seed >> 7, seed ^= seed << 17;
        return seed;
    };
    const auto value = [&] {
        const std::uint64_t r = next();
        const double m = double((r >> 32) | 0x80000000u) * 0x1p-31;
        return std::ldexp((r & 1) ? -m : m, int(r % 49) - 40);
    };
    alignas(32) double a[4], b[4], gm[4], ga[4];
    int off = 0;
    n = 0;
    const auto run = [&] {
        _mm256_store_pd(gm, s::sharc40::mul(_mm256_load_pd(a), _mm256_load_pd(b)));
        _mm256_store_pd(ga, s::sharc40::add(_mm256_load_pd(a), _mm256_load_pd(b)));
        for (int k = 0; k < 4; ++k, n += 2) {
            off += std::bit_cast<std::uint64_t>(gm[k]) != std::bit_cast<std::uint64_t>(s::sharc40::mul(a[k], b[k]));
            off += std::bit_cast<std::uint64_t>(ga[k]) != std::bit_cast<std::uint64_t>(s::sharc40::add(a[k], b[k]));
        }
    };
    for (int i = 0; i < 100000; ++i) {
        for (int k = 0; k < 4; ++k) a[k] = value(), b[k] = value();
        run();
    }
    for (int i = 0; i < 3000; ++i) {
        for (int k = 0; k < 4; ++k) {
            const double sign = (k & 1) ? -1.0 : 1.0;
            const int e = int(next() % 40) - 30;
            if (k < 2) {
                a[k] = sign * std::ldexp(double((next() >> 32) | 0x80000001u) * 0x1p-31, e), b[k] = 1.5;
            } else {
                a[k] = sign * std::ldexp(double(0xFFFFFFFFu - (next() & 7)) * 0x1p-31, e);
                b[k] = double(0xFFFFFFFFu - (next() & 7)) * 0x1p-31;
            }
        }
        run();
    }
    return off;
}

}  // namespace

int main() {
    std::printf("DRIVE\n");
    int off = 0, swapped = 0;
    for (int i = 0; i < g::kBlockCases; ++i) {
        const std::uint32_t* c = g::kBlock + std::size_t(i) * g::kBlockWords;
        off += caseOff(c, false);
        swapped += caseOff(c, true);
    }
    const int words = 8 * g::kBlockCases;
    std::printf("  the block: %d of %d words off the oracle; with w42 and w44 swapped %d\n", off, words, swapped);
    check(off == 0 && words == 1536, "the DRIVE block is the firmware's, word for word");
    check(swapped > 0, "calibration: w42 and w44 swapped miss");

    // a SAMPLES voice's: LP24 and the ladder at DRIVE 0..3, then FILTER ON off, eight cases each
    namespace gs = nordvst::golden::synth_samples_drive;
    int samplesOff = 0, ampAlone = 0, onCurve = 0;
    bool latched = gs::kCases == 72;
    for (int i = 0; i < gs::kCases; ++i) {
        const std::uint32_t* c = gs::kBlock + std::size_t(i) * g::kBlockWords;
        samplesOff += caseOff(c, false);
        for (int j = 0; j < 4 && c[0] != 0; ++j, ++onCurve) {
            const float out = std::bit_cast<float>(c[21 + j]);
            ampAlone += std::fabs(std::bit_cast<float>(c[13 + j]) * std::bit_cast<float>(c[5]) - out) > 1e-3f * std::fabs(out);
        }
        const int at = i / 8;
        const auto type = at / 4 == 1 ? s::FilterType::Ladder : s::FilterType::Lp24;
        const bool on = at < 8;
        latched = latched && s::driveCurve(type, on ? at % 4 : 3, on) == kCurveOf[c[0]];
    }
    std::printf("  a SAMPLES voice: %d of %d words off the oracle; past a curve, the amp alone is off on %d of %d\n", samplesOff,
                8 * gs::kCases, ampAlone, onCurve);
    check(samplesOff == 0, "a SAMPLES voice's bus is the block's, word for word");
    check(ampAlone > onCurve / 2, "calibration: the amp with no block misses");
    check(latched, "the curve the firmware latched is driveCurve's, the line with FILTER ON off");

    int gainsOff = 0, gainsN = 0;
    const int lanes = lanesOff(gainsOff, gainsN);
    std::printf("  eight lanes against one: %d of %d words off\n", lanes, 4 * g::kBlockCases);
    check(lanes == 0, "drive() on eight lanes gives each lane the one-lane block's words");
    std::printf("  the voices' eight-lane gains against the four-lane ones: %d of %d off\n", gainsOff, gainsN);
    check(gainsOff == 0 && gainsN > 0, "the eight-lane driveGains (f18 a scalar) forms the four-lane gains' words");

    int rounded = 0;
    const int roundOff = round32Off(rounded);
    std::printf("  four-lane round32 against the scalar: %d of %d words off\n", roundOff, rounded);
    check(roundOff == 0, "the four-lane round32 is the scalar's, ties included");
    // what lets the block's steps skip the flush (drive.h): every point 0 (a +0) or at least 2^-60,
    // every step as held 2^-82, and the out gain at least 0.16 (f18 at least 1, w44 0.16, A 1)
    {
        bool far = true;
        for (const auto& td : s::drive_detail::kCurves.td)
            for (int i = 0; i < 2; ++i)   // the point, and the step as held (times 2^-22)
                far = far && (td[i] == 0.0 ? !std::signbit(td[i]) : std::fabs(td[i]) >= (i == 0 ? 0x1p-60 : 0x1p-82));
        double f18 = 2.0, w44 = 2.0;
        for (const std::uint32_t w : s::drive_tables::kLadderGainOut) f18 = std::min(f18, double(std::bit_cast<float>(w)));
        for (int d = 0; d < 4; ++d)
            for (const auto type : {s::FilterType::Lp24, s::FilterType::Ladder})
                w44 = std::min(w44, double(s::driveRecord(type, d, true).out));
        std::printf("  the curves' points 0 or past 2^-60, steps as held past 2^-82: %s; least f18 %.4f, least w44 %.4f\n",
                    far ? "yes" : "no", f18, w44);
        check(far && f18 >= 1.0 && w44 * f18 * double(s::kDriveA) >= 0.16 - 1e-6,
              "the block's values stay far above the float normals, as its unflushed steps need");
        // and the eight-lane ladder f16's (filter.h): row 3's points 0 (a +0) or at least 2^-12
        bool row3 = true;
        double least = 1.0;
        for (const std::uint32_t w : s::drive_tables::kLadderRow3) {
            const double p = nordvst::fx::sharc::f(w);
            row3 = row3 && (p == 0.0 ? !std::signbit(p) : std::fabs(p) >= 0x1p-12);
            if (p != 0.0) least = std::min(least, std::fabs(p));
        }
        std::printf("  row 3's points 0 or past 2^-12: %s (least nonzero %.3g)\n", row3 ? "yes" : "no", least);
        check(row3, "the ladder f16's row 3 stays far above the float normals, as its unflushed steps need");
    }
    int products = 0;
    const int productOff = mulAddOff(products);
    std::printf("  four-lane mul and add against the scalar's: %d of %d words off\n", productOff, products);
    check(productOff == 0, "the four-lane mul and add are the scalar's, ties and powers of two included");

    const int ladder = ladderOff(false), row4 = ladderOff(true);
    std::printf("  the ladder's f16 / f18: %d of %d words off the oracle; f16 on row 4: %d\n", ladder,
                4 * g::kLadderRows, row4);
    check(ladder == 0, "the ladder stage's f16 and f18 are the firmware's, word for word");
    check(row4 > 0, "calibration: f16 on row 4 misses");
    int ladderLanes = 0;
    const int lanesF16 = ladderLanesOff(ladderLanes);
    std::printf("  eight-lane f16 against the scalar's: %d of %d words off\n", lanesF16, ladderLanes);
    check(lanesF16 == 0 && ladderLanes > 0, "the eight-lane f16 the voices load is the scalar's");
    bool unity = true;
    for (const auto type : {s::FilterType::Lp12, s::FilterType::Lp24, s::FilterType::LpHp, s::FilterType::Bp,
                            s::FilterType::Hp}) {
        const auto co = s::FilterCoefs::make(type, 0.3f, s::TablePos{100, 0.5f});
        unity = unity && co.gainIn() == 1.0f && co.gainOut == 1.0f;
    }
    check(unity, "every other type's f16 and f18 are 1.0");

    // the words the commit 0xC01BD680 sent in a run (ticket 20's run 4): gain_in, gain_out, flag
    struct Sent {
        std::uint32_t in, out, flag;
    };
    constexpr Sent kNormal[4] = {{0x3f000000, 0x40000000, 0}, {0x3f59999a, 0x3f800000, 1},
                                 {0x3fe66666, 0x3f19999a, 1}, {0x40400000, 0x3ecccccd, 1}};
    constexpr Sent kLadder[4] = {{0x3f666666, 0x3eeb851f, 1}, {0x3fc00000, 0x3e8f5c29, 1},
                                 {0x40200000, 0x3e4ccccd, 1}, {0x40800000, 0x3e23d70a, 1}};
    const auto same = [](const s::DriveRecord& r, const Sent& w) {
        return word(r.in) == w.in && word(r.out) == w.out && r.curve == (w.flag != 0);
    };
    bool records = true, oneOff = true;
    for (int d = 0; d < 4; ++d) {
        for (const auto type : {s::FilterType::Lp12, s::FilterType::Lp24, s::FilterType::LpHp, s::FilterType::Bp,
                                s::FilterType::Hp})
            records = records && same(s::driveRecord(type, d, true), kNormal[d]);
        records = records && same(s::driveRecord(s::FilterType::Ladder, d, true), kLadder[d]);
        // FILTER ON off: DRIVE 0's record at any DRIVE, the ladder's included
        records = records && same(s::driveRecord(s::FilterType::Ladder, d, false), kNormal[0]);
        oneOff = oneOff && same(s::driveRecord(s::FilterType::Lp24, (d + 1) % 4, true), kNormal[d]);
    }
    check(records, "the records are the words the ARM's commit sends, filter off DRIVE 0's");
    check(!oneOff, "calibration: a record one DRIVE off misses");
    check(s::driveCurve(s::FilterType::Lp24, 0, true) == s::DriveCurve::line
              && s::driveCurve(s::FilterType::Lp24, 1, true) == s::DriveCurve::curve
              && s::driveCurve(s::FilterType::Ladder, 0, true) == s::DriveCurve::ladder
              && s::driveCurve(s::FilterType::Ladder, 3, false) == s::DriveCurve::line,
          "the curve: the identity for flag 0, the ladder's for the ladder, else the curve");

    // the block's cost: eight lanes, one sample, the gains of a call
    {
        s::DriveGains gains[2];
        s::driveGains(gains, s::FV(1.1f), s::FV(0.7f), 1.0f, 1.8f, 1.2f, 0.6f);
        const __m128i b[2] = {_mm_set1_epi32(s::driveCurveBase(s::DriveCurve::curve)),
                              _mm_set1_epi32(s::driveCurveBase(s::DriveCurve::ladder))};
        // a voice group's pass: 8 samples (4 a channel), each its own input
        s::FV x[8], acc;
        for (int i = 0; i < 8; ++i) x[i] = s::FV::from([&](int k) { return 0.1f * float(k + i) - 0.35f; });
        constexpr int kPasses = 500000;
        const auto t0 = std::chrono::steady_clock::now();
        for (int n = 0; n < kPasses; ++n) {
            s::FV y[8];
            for (int i = 0; i < 8; ++i) y[i] = x[i] = x[i] + 1e-7f;
            s::FV* const both[2] = {y, y + 4};
            s::drive<4, 2>(both, gains, b);   // both channels in one call, as the voices run them
            for (const s::FV& v : y) acc = acc + v;
        }
        const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / kPasses;
        std::printf("  bench: %.1f ns per pass of a voice group (8 eight-lane samples) (%.3g)\n", ns, double(acc.lane(0)));
        // the ladder's coefficients as a voice group rebuilds them: eight lanes' make, then the
        // load that forms their f16
        const auto res = s::FilterRes::make(s::FilterType::Ladder, s::TablePos{90, 0.25f});
        s::FilterCoefsLanes coefLanes;
        s::FilterCoefsV p;
        s::FV sum;
        constexpr int kBuilds = 250000;
        const auto t1 = std::chrono::steady_clock::now();
        for (int i = 0; i < kBuilds; ++i) {
            for (int k = 0; k < 8; ++k) coefLanes.set(k, s::FilterCoefs::make(0.3f + 1e-7f * float(8 * i + k), res));
            coefLanes.load(p, s::FilterType::Ladder);
            sum = sum + p.gainIn;
        }
        const double build = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t1).count() / kBuilds;
        const auto t2 = std::chrono::steady_clock::now();
        for (int i = 0; i < kBuilds; ++i) {
            coefLanes.load(p, s::FilterType::Ladder);
            sum = sum + p.gainIn;
        }
        const double load = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t2).count() / kBuilds;
        std::printf("  bench: %.1f ns per eight-lane ladder rebuild, %.1f of it the load (%.3g)\n", build, load,
                    double(sum.lane(0)));
    }

    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
