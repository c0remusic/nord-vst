// The PIANO damper and SOFT RELEASE (npno/damper.hpp) against the ARM harness
// captures of NS4 OS v1.66, on the files the firmware ran with
// (tests/npno_damper_cases.inc):
//
//   1. The held voice's rate word F17: holdRate from the sustain zone the
//      note plays and the note's distance to its root, to the bit, on the
//      starts the scaled rate misses too (tests/npno_hold_cases.inc), and
//      no further than 12 semitones under the root.
//   2. The key-up write: c, k, u of keyUpDamper equal F12, F14, F16, and a
//      note the firmware leaves alone gets c = 0, k = 1, u = 1. Family 1 is
//      not modelled: none.
//   3. The key-up voice's level, T0's or, under SOFT RELEASE, T1's.
//   4. Known-bad: the SOFT RELEASE index read from the per-note table in
//      place of the record's +0x7B must miss, T1 read at T0's offset too,
//      and F17 without the pitch, or scaled by it.
//   5. The player: on Velvet, SOFT RELEASE changes a damped note's release
//      and leaves an undamped one (note 90) as it was.
//   7. The damper's index without SOFT RELEASE and with it, on the ARM's own
//      code (tests/npno_damper_index_cases.inc); known-bad, the per-note byte.
//   8. The first undamped note, on a sound whose top roots have key-up strokes.
//   6. The player: a held voice falls at F17 on its sustain loop, and an
//      undamped one goes on at F17 past its key-up.
//
// Usage:
//     npno_damper_test <content/piano>

#include "../source/npno/damper.hpp"
#include "../source/npno/npno.hpp"
#include "../source/nsmp/player.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

using namespace nordvst;

namespace {

struct DamperCase {
    const char* sound;
    int note, velocity, soft;
    std::uint32_t rate;
    int damped;
    std::uint32_t c, k, u, keyUp;
};

struct HoldCase { const char* sound; int record, note; std::uint32_t rate; };

struct DamperIndexCase { const char* sound; int note, position, soft; std::uint32_t u; };

#include "npno_damper_cases.inc"
#include "npno_damper_index_cases.inc"
#include "npno_hold_cases.inc"

int failures = 0;

void check(bool ok, const std::string& what) {
    if (!ok) {
        ++failures;
        std::printf("  FAIL  %s\n", what.c_str());
    }
}

std::uint32_t bits(float f) { return fx::sharc::w(f); }

// Known-bad: the root's rate `q` (Q23) scaled by the pitch, which the file's table is but for a step.
float scaled(std::uint32_t q, int semitones) {
    return npno::q23(std::uint32_t(0x800000 - std::lround((0x800000 - double(q)) * std::exp2(semitones / 12.0))));
}

struct Sound {
    std::vector<std::uint8_t> bytes;
    npno::Header header;
    nsmp::Instrument inst;
};

const Sound& load(const std::string& dir, const char* name) {
    static std::map<std::string, Sound> cache;
    auto [it, fresh] = cache.try_emplace(name);
    Sound& s = it->second;
    if (fresh) {
        std::ifstream in(dir + "/" + name, std::ios::binary);
        s.bytes.assign(std::istreambuf_iterator<char>(in), {});
        s.header = npno::parseHeader(s.bytes);
        s.inst = npno::layout(s.header);
    }
    return s;
}

// The key-up voice's level word of a note-on/off in the harness, which has no
// SMP: every voice reads a = 5 (npno/keyup.hpp).
std::uint32_t keyUpLevel(const Sound& s, const DamperCase& c, bool soft) {
    const int position = npno::velocityPosition(npno::Touch::medium, c.velocity);
    const auto* zone = s.inst.zoneFor(c.note, position);
    if (!zone) return 0;
    const auto held = npno::heldVoice(zone->rootKey, zone->bound, position, 0);
    const auto* rec = s.inst.keyUpFor(c.note, held, 5);
    const int trim = (soft ? s.inst.keyUpTrimSoft : s.inst.keyUpTrim)[std::size_t(c.note)];
    return rec ? bits(float(npno::keyUpQ23(rec->level, 5, held.dynShare, trim)) / 8388608.0f) : 0;
}

std::string name(const DamperCase& c) {
    return std::string(c.sound) + " n" + std::to_string(c.note) + " v" + std::to_string(c.velocity)
           + (c.soft ? " soft" : "");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: npno_damper_test <content/piano>\n");
        return 2;
    }
    const std::string dir = argv[1];

    // The word the ARM sends for the loop, the file's own whatever the pitch: F+6 of the SMP record.
    // Captured like kDamper (2026-12-16, note-ons at DM 0x9252B). Notes 28, 61, 75 and 103 of the
    // Velvet play a semitone above their root, 75 of the Pearl too.
    struct LoopCase {
        const char* sound;
        int note, velocity;
        std::uint32_t rate;
    };
    const LoopCase loops[] = {
        {"Pearl Upright XL 6.0.npno", 28, 60, 0x3f7fff00},
        {"Pearl Upright XL 6.0.npno", 45, 100, 0x3f7ffeca},
        {"Pearl Upright XL 6.0.npno", 61, 30, 0x3f7ffe72},
        {"Pearl Upright XL 6.0.npno", 75, 100, 0x3f7ffdfa},
        {"Pearl Upright XL 6.0.npno", 94, 120, 0x3f7ffc6c},
        {"Pearl Upright XL 6.0.npno", 103, 90, 0x3f7ffbc8},
        {"Velvet Grand Med 6.1.npno", 28, 60, 0x3f7fff14},
        {"Velvet Grand Med 6.1.npno", 45, 100, 0x3f7ffede},
        {"Velvet Grand Med 6.1.npno", 61, 30, 0x3f7ffe8e},
        {"Velvet Grand Med 6.1.npno", 75, 100, 0x3f7ffe1a},
        {"Velvet Grand Med 6.1.npno", 94, 120, 0x3f7ffcf8},
        {"Velvet Grand Med 6.1.npno", 103, 90, 0x3f7ffc40},
        {"EP9 Stockholm XL 6.0.npno", 28, 60, 0x3f7fff12},
        {"EP9 Stockholm XL 6.0.npno", 45, 100, 0x3f7ffede},
        {"EP9 Stockholm XL 6.0.npno", 61, 30, 0x3f7ffe88},
        {"EP9 Stockholm XL 6.0.npno", 75, 100, 0x3f7ffe0e},
        {"EP9 Stockholm XL 6.0.npno", 94, 120, 0x3f7ffcf8},
        {"EP9 Stockholm XL 6.0.npno", 103, 90, 0x3f7ffb58},
    };
    int loopScaled = 0;
    for (const auto& c : loops) {
        const auto* zone = load(dir, c.sound).inst.zoneFor(c.note, npno::velocityPosition(npno::Touch::medium, c.velocity));
        const std::string what = std::string(c.sound) + " note " + std::to_string(c.note) + ": ";
        check(zone && bits(npno::holdDamper(*zone, c.note).loopRate) == c.rate, what + "the loop's rate is the firmware's");
        // Known-bad: scaled by the pitch, as F17 is ahead of the loop.
        if (zone)
            loopScaled += bits(scaled(zone->loopRate, c.note - zone->rootKey)) != c.rate;
    }
    check(loopScaled >= 5, "the pitch moves the loop's rate on no row: the rows tell nothing");

    // The key-up voice's normal level per note-on, as keyup.hpp gives it: the
    // SOFT RELEASE level is checked where that one holds below full scale. At
    // full scale it says nothing of the record picked, and the harness picks
    // from the extra voice where keyup.hpp takes the main one.
    const std::uint32_t fullScale = bits(float(0x7FFFFF) / 8388608.0f);
    std::map<std::string, bool> normalLevel;
    int normalBad = 0;
    for (const auto& c : kDamper) {
        if (c.soft || !c.keyUp) continue;
        const auto& s = load(dir, c.sound);
        const bool same = keyUpLevel(s, c, false) == c.keyUp;
        normalBad += !same;
        normalLevel[name(c)] = same && c.keyUp != fullScale;
    }

    int rateExact = 0, rateRootBad = 0, damperBad = 0, keyUpBad = 0, keyUps = 0, softIndexBad = 0, trimBad = 0,
        family1 = 0;
    for (const auto& c : kDamper) {
        const auto& s = load(dir, c.sound);
        check(s.header.ok && !s.header.five, name(c) + ": parses as 6.x");
        const int position = npno::velocityPosition(npno::Touch::medium, c.velocity);
        const auto* zone = s.inst.zoneFor(c.note, position);
        if (!zone) {
            check(false, name(c) + ": no sustain zone");
            continue;
        }

        // 1. F17.
        const std::uint32_t rate = bits(npno::holdDamper(*zone, c.note).rate);
        rateExact += rate == c.rate;
        if (rate != c.rate)
            check(false, name(c) + ": F17 " + std::to_string(rate) + ", firmware " + std::to_string(c.rate));
        // Known-bad: the pitch left out.
        rateRootBad += bits(npno::holdDamper(*zone, zone->rootKey).rate) != c.rate;

        // 2. c, k, u.
        const auto d = npno::keyUpDamper(s.inst, *zone, c.note, c.soft != 0);
        if (s.inst.damperFamily == 1) {
            ++family1;
            check(!d, name(c) + ": family 1 is not modelled");
        } else {
            const std::uint32_t want[3] = {c.damped ? c.c : 0u, c.damped ? c.k : bits(1.0f),
                                           c.damped ? c.u : bits(1.0f)};
            if (!d || bits(d->c) != want[0] || bits(d->k) != want[1] || bits(d->u) != want[2]) {
                ++damperBad;
                check(false, name(c) + ": damper differs from the firmware's");
            }
            // 4. Known-bad: the soft index from the per-note table.
            if (c.soft && c.damped && s.inst.softRelease && s.inst.damperFamily == npno::kTableFamily) {
                nsmp::Zone plain = *zone;
                plain.softDamper = s.inst.damperIndex[std::size_t(c.note)];
                softIndexBad += bits(npno::keyUpDamper(s.inst, plain, c.note, true)->u) != c.u;
            }
        }

        // 3. The key-up voice's level.
        if (c.keyUp && normalLevel[name({c.sound, c.note, c.velocity, 0})]) {
            ++keyUps;
            const bool soft = c.soft && s.inst.softRelease;
            const std::uint32_t got = keyUpLevel(s, c, soft);
            if (got != c.keyUp) {
                ++keyUpBad;
                check(false, name(c) + ": key-up level " + std::to_string(got) + ", firmware " + std::to_string(c.keyUp));
            }
            // Known-bad: T1 read at T0's offset, i.e. the normal level under SOFT RELEASE.
            trimBad += soft && keyUpLevel(s, c, false) != c.keyUp;
        }
    }
    const auto n = std::size(kDamper);
    std::printf("  F17: %d of %zu equal the firmware\n", rateExact, n);
    std::printf("  damper: %zu of %zu equal the firmware (%d family 1, none)\n",
                n - std::size_t(damperBad), n, family1);
    std::printf("  key-up level: %d of %d equal the firmware; %d note-ons whose normal level keyup.hpp misses (pre-existing), "
                "left out\n", keyUps - keyUpBad, keyUps, normalBad);
    check(rateRootBad > 0, "known-bad: F17 without the pitch misses");
    check(softIndexBad > 0, "known-bad: the SOFT RELEASE index from the per-note table misses");
    check(trimBad > 0, "known-bad: the key-up level under SOFT RELEASE with T0 misses");

    // 1. F17 where the scaled rate misses it.
    {
        int off = 0, byScale = 0;
        for (const auto& c : kHold) {
            const auto& zones = load(dir, c.sound).inst.map.zones;
            const auto zone = std::ranges::find(zones, c.record, &nsmp::Zone::stroke);
            if (zone == zones.end()) {
                check(false, std::string(c.sound) + ": no zone plays record " + std::to_string(c.record));
                continue;
            }
            const std::uint32_t want = bits(npno::q23(c.rate));
            off += bits(npno::holdDamper(*zone, c.note).rate) != want;
            byScale += bits(scaled(zone->holdRates[1], c.note - zone->rootKey)) != want;
        }
        std::printf("  F17, the table's own steps: %d of %zu off the firmware's; by the scaled rate %d\n", off,
                    std::size(kHold), byScale);
        check(off == 0, "F17 is the file's word for the note");
        check(byScale == int(std::size(kHold)), "known-bad: F17 scaled from the root's rate misses every one");

        // The Marimba's lowest notes are more than 12 semitones under their root.
        const auto* low = load(dir, "Marimba  6.1.npno").inst.zoneFor(21, 128);
        check(low && low->rootKey - 21 > 12, "calibration: the Marimba's note 21 is past the table");
        if (low) {
            const auto rate = [&](int note) { return bits(npno::holdDamper(*low, note).rate); };
            check(rate(21) == rate(low->rootKey - 12) && rate(21) != rate(low->rootKey - 11),
                  "F17 stops 12 semitones under the root");
        }
    }

    // 7. The factor's index, on sounds whose record's byte and per-note byte differ.
    {
        int off = 0, perNote = 0;
        for (const auto& c : kDamperIndex) {
            const auto& s = load(dir, c.sound);
            const auto* zone = s.inst.zoneFor(c.note, c.position);
            const std::uint32_t want = bits(float(c.u) / 8388608.0f);
            off += !zone || bits(npno::keyUpDamper(s.inst, *zone, c.note, c.soft != 0)->u) != want;
            perNote += bits(float(npno::kDamperFactor[std::size_t(std::min(s.header.damperByte[std::size_t(c.note)], 100))])
                            / 8388608.0f) != want;
        }
        std::printf("  damper index: %d of %zu off the firmware's; by the per-note byte %d\n", off,
                    std::size(kDamperIndex), perNote);
        check(off == 0, "a piano's damper is its sustain record's");
        check(perNote > 0, "known-bad: the per-note byte misses");
    }

    // 8. Where the dampers end, body +0x40D: a note of Steinway's above it has key-up strokes and plays none.
    {
        const auto& s = load(dir, "Steinway No1 XL 5.2.npno");
        const auto played = [&](int note) {
            const auto* zone = s.inst.zoneFor(note, 70);
            return zone && s.inst.keyUpFor(note, npno::heldVoice(zone->rootKey, zone->bound, 70, 0), 5) != nullptr;
        };
        check(played(89) && s.inst.damperIndex[89] >= 0, "Steinway's note 89 is damped");
        check(!played(90) && s.inst.damperIndex[90] < 0, "Steinway's note 90 rings on, with no key-up stroke");
    }

    // 5. The player: Velvet's note 60 releases differently under SOFT RELEASE.
    // Bright Grand's damped note 60, body +0x410 clear, does not, nor does
    // Velvet's undamped note 90 (no damper and no key-up voice: a guard on
    // nothing happening, not evidence of the wiring).
    {
        auto inst = npno::loadInstrument(load(dir, "Velvet Grand XL 6.1.npno").bytes);
        auto bright = npno::loadInstrument(load(dir, "Bright Grand Med 6.1.npno").bytes);
        const auto render = [&](int note, bool soft, const nsmp::Instrument* on = nullptr) {
            nsmp::Player player;
            player.prepare(48000.0, 512);
            player.setInstrument(on ? on : &inst);
            player.setSoftRelease(soft);
            std::vector<float> l(48000), r(48000);
            player.noteOn(note, 100);
            player.render(l.data(), r.data(), 4800);
            player.noteOff(note);
            player.render(l.data() + 4800, r.data() + 4800, l.size() - 4800);
            return l;
        };
        check(render(60, true) != render(60, false), "player: SOFT RELEASE changes note 60's release");
        check(render(60, true, &bright) == render(60, false, &bright),
              "player: SOFT RELEASE leaves Bright Grand, which ignores it, alone");
        check(render(90, true) == render(90, false), "player: SOFT RELEASE leaves undamped note 90 alone");
        // An undamped note goes on: its tail is far above a damped one's.
        const auto tail = [](const std::vector<float>& x) {
            double e = 0;
            for (std::size_t i = x.size() - 4800; i < x.size(); ++i) e += double(x[i]) * x[i];
            return e;
        };
        const auto damped = render(88, false), free = render(89, false);
        check(tail(free) > 100.0 * tail(damped), "player: undamped note 89 outlasts damped note 88");
    }

    // 6. The held voice falls at F17 while its key is down (smp-slew.md s6,
    // "Hold decay": v' = v F13 F17, F13 = 1), so a note held on its sustain
    // loop does not sit on it at one level. Velvet's damped note 84 and
    // undamped note 90, held 8 s then released: the level over whole loop
    // periods is fitted to a line whose slope must be F17's. 8 s, because
    // their loops run 1.3 to 1.5 s from about 1.5 s and the fit wants three
    // periods; the 50 ms levels after the key-up are printed.
    // Known-bad: a held voice that does not fall (the loop's plateau, the
    // ticket 23 symptom) gives a slope near 0 dB/s.
    {
        auto inst = npno::loadInstrument(load(dir, "Velvet Grand XL 6.1.npno").bytes);
        constexpr double rate = 48000.0;
        constexpr std::size_t held = 8 * 48000, window = 2400, total = 14 * 48000;
        // The left channel of `note` held `down` samples, `length` in all.
        const auto play = [&](int note, std::size_t down, std::size_t length) {
            nsmp::Player player;
            player.prepare(rate, 512);
            player.setInstrument(&inst);
            std::vector<float> l(length), r(length);
            player.noteOn(note, 100);
            player.render(l.data(), r.data(), down);
            player.noteOff(note);
            player.render(l.data() + down, r.data() + down, length - down);
            return l;
        };
        // The level in dB of `n` samples of `x` from `at`.
        const auto level = [](const std::vector<float>& x, std::size_t at, std::size_t n) {
            double e = 0;
            for (std::size_t i = at; i < at + n; ++i) e += double(x[i]) * x[i];
            return 10.0 * std::log10(e / double(n) + 1e-30);
        };
        for (const int note : {84, 90}) {
            const auto l = play(note, held, total);

            const auto* zone = inst.zoneFor(note, npno::velocityPosition(npno::Touch::medium, 100));
            const auto* stroke = zone ? inst.strokeFor(*zone) : nullptr;
            if (!stroke) {
                check(false, "hold: no stroke for note " + std::to_string(note));
                continue;
            }
            const double increment = nsmp::Playback::incrementFor(note, *zone, *stroke, rate);
            const double loopAt = double(stroke->loopStart) / increment;  // output samples
            const double f17 = npno::holdDamper(*zone, note).loopRate;
            const double want = 20.0 * std::log10(f17) * fx::sharc::kFirmwareRateHz / 2.0;  // dB/s

            // The slope in dB/s of the level over whole loop periods in [a, b):
            // a period's content repeats, so only the gain moves it.
            const double period = double(stroke->loopEnd - stroke->loopStart) / increment;
            const auto slope = [&](double a, double b) {
                double sx = 0, sy = 0, sxx = 0, sxy = 0, n = 0;
                for (double t = a; t + period <= b; t += period, ++n) {
                    const double x = t / rate, y = level(l, std::size_t(t), std::size_t(period));
                    sx += x, sy += y, sxx += x * x, sxy += x * y;
                }
                return n < 3 ? 0.0 : (n * sxy - sx * sy) / (n * sxx - sx * sx);
            };
            std::printf("  hold: note %d, loop %.3f s from %.2f s, F17 %.8f (want %.2f dB/s)\n", note,
                        period / rate, loopAt / rate, f17, want);
            std::printf("    dB per 50 ms from note-off:");
            for (std::size_t at = held; at < held + 20 * window; at += window) std::printf(" %.1f", level(l, at, window));
            std::printf("\n");
            const double got = slope(std::ceil(loopAt), double(held));
            std::printf("    held on the loop: %.2f dB/s\n", got);
            check(want < -1.0, "hold: F17 of note " + std::to_string(note) + " is measurably below 1");
            check(std::abs(got - want) < 0.1 * std::abs(want),
                  "hold: note " + std::to_string(note) + " held on its loop falls at the loop's rate");
            if (note == 90) {  // undamped: F17 goes on past the key-up
                const double after = slope(double(held), double(total));
                std::printf("    after key-up: %.2f dB/s\n", after);
                check(std::abs(after - want) < 0.1 * std::abs(want), "hold: undamped note 90 goes on at the loop's rate");
            }
        }
        // An undamped note ends once let go, as it falls 100 dB on its loop. Known-bad: at its hold
        // rate of 1 it never did, and kept its voice.
        {
            const auto& s = load(dir, "Pearl Upright XL 6.0.npno");
            auto pearl = s.inst;
            const auto* zone = pearl.zoneFor(92, npno::velocityPosition(npno::Touch::medium, 100));
            if (zone) npno::loadStroke(pearl.strokes[std::size_t(zone->stroke)], s.bytes, s.header);
            nsmp::Player player;
            player.prepare(rate, 512);
            player.setInstrument(&pearl);
            std::vector<float> l(48000), r(48000);
            player.noteOn(92, 100);
            player.render(l.data(), r.data(), l.size());
            check(player.activeVoices() == 1, "Pearl Upright's note 92 sounds while held");
            player.noteOff(92);
            int seconds = 1;
            for (; seconds < 60 && player.activeVoices() > 0; ++seconds) player.render(l.data(), r.data(), l.size());
            std::printf("  Pearl Upright's note 92, let go after 1 s: its voice ends in %d s\n", seconds);
            check(player.activeVoices() == 0, "an undamped note let go ends");
        }
        // A key held past the hold's 100 dB still owns its voice: its key-up
        // stroke plays when it comes up (note 84 falls 7 dB/s, so 30 s).
        const auto late = play(84, 30 * 48000, 30 * 48000 + 4800);
        check(level(late, 30 * 48000, 4800) > -200.0, "hold: a key held 30 s still plays its key-up stroke");
    }

    std::printf(failures ? "npno_damper: %d failure(s)\n" : "npno_damper: ok\n", failures);
    return failures ? 1 : 0;
}
