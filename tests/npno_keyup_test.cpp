// The PIANO key-up voice (npno/keyup.hpp) against the ARM harness captures of
// NS4 OS v1.66, on the files the firmware ran with (tests/npno_keyup_cases.inc):
//
//   1. The lookup 0xC00A22B0: from a held voice's position, fine word and a,
//      the key-up record it picks, named by its level h.
//   2. The held main voice at note-on: its position is one of the two the ARM
//      stored, and its fine word is the ARM's.
//   3. The level word 0xC00A1E00 from h, a and the note's trim T0.
//   4. The decay word: the picked record's rate, as the float the SMP gets.
//   5. Known-bad: the lookup without its +5 walk must fail, or the walk is not
//      what the check looks at.
//   6. The player: a key-up on Astoria's root key, at the attack and after a
//      4 s hold, sounds the stroke and level of a voice fallen that far,
//      falling by its rate, sample for sample; known-bad, the same output
//      without the fall must depart. Under the pedal, the same key struck
//      again softer: the lift takes the louder voice.
//   7. Key-ups under DYN COMP OFF and 3: the fine word and the record.
//   8. The SMP's level byte, on its own image (tests/npno_meter_cases.inc);
//      known-bad, without the page's attenuation.
//  10. A 5.x sound (tests/npno_five_cases.inc): the loader's level fields and trims, and the stroke and
//      level of its note-ons and key-ups; known-bad, the 6.x lookup.
//  11. The player: DYN COMP leaves a 5.x piano and a harpsichord alone.
//   9. The lookup and level of fallen voices, a = 5 .. 480, on the ARM's own
//      routines (tests/npno_keyup_live_cases.inc); known-bad, every key-up at
//      a = 5, and without DYN COMP's share.
//
// Usage:
//     npno_keyup_test <content/piano>

#include "../source/npno/damper.hpp"
#include "../source/npno/keyup.hpp"
#include "../source/npno/npno.hpp"
#include "../source/nsmp/player.hpp"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

using namespace nordvst;

namespace {

struct LookupCase { const char* sound; int note, position, fine, a, level; };
struct VoiceCase { const char* sound; int note, velocity, low, high, fine; };
struct LevelCase { int level, a, trim; std::uint32_t q23; };
struct RateCase { const char* sound; int note, level; std::uint32_t word; };
struct KeyUpCase { int setting, velocity, held, fine, level; };

struct LiveCase { const char* sound; int note, position, dynComp, held, a, stroke; std::uint32_t q23; };
struct FiveRecord { const char* sound; int record, bound, step, level, threshold; std::uint32_t rate; };
struct FiveOn { const char* sound; int note, position, stroke; std::uint32_t q23; };
struct FiveTrim { const char* sound; int note, t0, t1; };
struct MeterCase { std::uint32_t level, ramp; int attenuation, meter; };

#include "npno_five_cases.inc"
#include "npno_keyup_cases.inc"
#include "npno_keyup_live_cases.inc"
#include "npno_meter_cases.inc"

int failures = 0;

void check(bool ok, const std::string& what) {
    if (!ok) {
        ++failures;
        std::printf("  FAIL  %s\n", what.c_str());
    }
}

// A file's bytes, header and position tables, read once.
struct Sound {
    std::vector<std::uint8_t> bytes;
    npno::Header header;
    npno::PositionTables sustain, keyUp;
    nsmp::Instrument inst;

    const std::vector<npno::PositionStroke>& keyUpOf(int note) const {
        return keyUp[header.keyMap[std::size_t(note)] & 127];
    }
    const std::vector<npno::PositionStroke>& sustainOf(int note) const {
        return sustain[header.keyMap[std::size_t(note)] & 127];
    }
    npno::HeldVoice heldOf(int note, int position, int dynComp) const {
        const auto& table = sustainOf(note);
        return npno::heldVoice(header.keyMap[std::size_t(note)], table[npno::find(table, position)].velocityLow,
                               position, dynComp);
    }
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
        s.sustain = npno::positionTables(s.header, npno::kSustain);
        s.keyUp = npno::positionTables(s.header, npno::kRelease);
    }
    return s;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: npno_keyup_test <content/piano>\n");
        return 2;
    }
    const std::string dir = argv[1];
    for (const char* name : {"Astoria Grand XL 6.1.npno", "Felt Upright XL 6.2.npno"})
        check(load(dir, name).header.ok && !load(dir, name).header.five,
              std::string(name) + " parses as 6.x");
    if (failures) return 1;

    // 1, 5. The lookup, and the lookup without its walk.
    int bad = 0, walkBad = 0;
    for (const auto& c : kLookup) {
        const auto& s = load(dir, c.sound);
        const auto& table = s.keyUpOf(c.note);
        const int offset = npno::keyUpOffset(s.header.keySum[std::size_t(c.note)]);
        const auto* got = npno::keyUpStroke(table, c.position, c.fine, c.a, offset, false);
        if (!got || got->level != c.level) {
            ++bad;
            check(false, std::string(c.sound) + " n" + std::to_string(c.note) + " pos " + std::to_string(c.position)
                             + ": h " + (got ? std::to_string(got->level) : "none") + ", firmware "
                             + std::to_string(c.level));
        }
        const auto& first = table[npno::find(table, npno::keyUpStart(table, c.position, c.fine, c.a, offset))];
        walkBad += first.level != c.level;
    }
    std::printf("  lookup: %zu of %zu equal the firmware\n", std::size(kLookup) - std::size_t(bad), std::size(kLookup));
    check(walkBad > 0, "known-bad: the lookup without its +5 walk fails");

    // 10. 5.x.
    {
        int records = 0, trims = 0, ons = 0, lookups = 0, plain = 0;
        for (const auto& c : kFiveRecords) {
            const auto& r = load(dir, c.sound).header.records[std::size_t(c.record)];
            records += r.bound != c.bound || r.step != c.step || r.level != c.level || r.threshold != c.threshold
                       || (r.kind == npno::kRelease && r.rate != c.rate);
        }
        for (const auto& c : kFiveTrims) {
            const auto& h = load(dir, c.sound).header;
            trims += h.keyUpTrim[std::size_t(c.note)] != c.t0 || h.keyUpTrimSoft[std::size_t(c.note)] != c.t1;
        }
        for (const auto& c : kFiveOns) {
            const auto& s = load(dir, c.sound);
            const auto& table = s.sustainOf(c.note);
            const auto& rec = table[npno::find(table, c.position)];
            ons += rec.stroke != c.stroke || npno::noteQ23(rec.level, c.position, s.header.keySum[std::size_t(c.note)], 0,
                                                           s.header.harpsichord()) != c.q23;
        }
        for (const auto& c : kFiveLive) {
            const auto& s = load(dir, c.sound);
            const auto held = s.heldOf(c.note, c.position, c.dynComp);
            const auto& h = s.header;
            const int offset = npno::keyUpOffset(h.keySum[std::size_t(c.note)]);
            const auto* got = s.inst.keyUpFor(c.note, held, c.a);
            lookups += held.position != c.held || !got || got->stroke != c.stroke
                       || s.inst.keyUpLevel(c.note, held, c.a, *got, false) != c.q23;
            got = npno::keyUpStroke(s.keyUpOf(c.note), held.position, held.fine, c.a, offset, false);
            plain += !h.harpsichord() && (!got || got->stroke != c.stroke);
        }
        std::printf("  5.x: %d of %zu records off the loader's, %d of %zu trims, %d of %zu note-ons, %d of %zu key-ups; "
                    "by the 6.x lookup %d\n", records, std::size(kFiveRecords), trims, std::size(kFiveTrims), ons,
                    std::size(kFiveOns), lookups, std::size(kFiveLive), plain);
        check(records == 0 && trims == 0, "a 5.x file's level fields are the ones the loader makes");
        check(ons == 0, "a 5.x note-on is the firmware's stroke and level");
        check(lookups == 0, "a 5.x key-up is the firmware's stroke and level");
        check(plain > 0, "known-bad: the 6.x lookup misses a piano's");
    }

    // 11. The player: DYN COMP moves a 6.x piano, not a 5.x one nor a harpsichord.
    for (const auto& [name, moves] : {std::pair{"Astoria Grand XL 6.1.npno", true}, {"Steinway No1 XL 5.2.npno", false},
                                      {"French Harpsi 1D  6.1.npno", false}}) {
        const auto& s = load(dir, name);
        auto inst = s.inst;
        const auto* zone = inst.zoneFor(60, npno::velocityPosition(npno::Touch::medium, 40));
        npno::loadStroke(inst.strokes[std::size_t(zone->stroke)], s.bytes, s.header);
        const auto render = [&](int dynComp) {
            nsmp::Player player;
            player.prepare(npno::kSampleRate, 512);
            player.setInstrument(&inst);
            player.setDynComp(dynComp);
            player.noteOn(60, 40);
            std::vector<float> l(4096), r(4096);
            player.render(l.data(), r.data(), l.size());
            return l;
        };
        const auto off = render(0);
        check(*std::max_element(off.begin(), off.end()) > 0.0f, std::string(name) + " sounds");
        check((off != render(3)) == moves, std::string(name) + (moves ? ": DYN COMP moves it" : ": DYN COMP leaves it"));
    }

    // 2. The held main voice.
    bad = 0;
    for (const auto& c : kVoices) {
        const auto& s = load(dir, c.sound);
        const int position = npno::velocityPosition(npno::Touch::medium, c.velocity);
        const auto [root, held, fine, share] = s.heldOf(c.note, position, 0);
        if ((held != c.low && held != c.high) || fine != c.fine) {
            ++bad;
            check(false, std::string(c.sound) + " n" + std::to_string(c.note) + " v" + std::to_string(c.velocity)
                             + ": held " + std::to_string(held) + " fine " + std::to_string(fine) + ", firmware "
                             + std::to_string(c.low) + "/" + std::to_string(c.high) + " fine "
                             + std::to_string(c.fine));
        }
    }
    std::printf("  held voice: %zu of %zu equal the firmware\n", std::size(kVoices) - std::size_t(bad), std::size(kVoices));

    // 7. Every key-up lookup of a note-on/off on Astoria note 60, DYN COMP OFF
    // and 3: the fine word follows the setting's X, and the lookup at the
    // captured position gives the firmware's record. Known-bad: fine read with
    // the OFF pair misses.
    {
        const auto& s = load(dir, "Astoria Grand XL 6.1.npno");
        const auto& table = s.keyUpOf(60);
        const int offset = npno::keyUpOffset(s.header.keySum[60]);
        bad = 0;
        int offFine = 0;
        for (const auto& c : kAstoriaKeyUp) {
            const int position = npno::velocityPosition(npno::Touch::medium, c.velocity);
            const int fine = s.heldOf(60, position, c.setting).fine;
            offFine += s.heldOf(60, position, 0).fine != c.fine;
            const int level = npno::keyUpStroke(table, c.held, c.fine, 5, offset, false)->level;  // a = 5: no SMP
            if (fine != c.fine || level != c.level) {
                ++bad;
                check(false, "DYN COMP " + std::to_string(c.setting) + " v" + std::to_string(c.velocity) + ": fine "
                                 + std::to_string(fine) + " h " + std::to_string(level) + ", firmware "
                                 + std::to_string(c.fine) + " " + std::to_string(c.level));
            }
        }
        std::printf("  key-up lookups, OFF and DYN COMP 3: %zu of %zu equal the firmware\n",
                    std::size(kAstoriaKeyUp) - std::size_t(bad), std::size(kAstoriaKeyUp));
        check(offFine > 0, "known-bad: the fine word read with the OFF pair misses");
    }

    // 3, 4. The level and decay words.
    for (const auto& c : kLevel)
        check(npno::keyUpQ23(c.level, c.a, 0, c.trim) == c.q23,
              "level h " + std::to_string(c.level) + " a " + std::to_string(c.a));
    check(load(dir, "Astoria Grand XL 6.1.npno").header.keyUpTrim[60] == -14, "Astoria T0[60] is -14");
    for (const auto& c : kRate) {
        const npno::PositionStroke* rec = nullptr;
        for (const auto& p : load(dir, c.sound).keyUpOf(c.note))
            if (p.level == c.level) rec = &p;
        check(rec && fx::sharc::w(float(rec->rate) / 8388608.0f) == c.word,
              std::string(c.sound) + " n" + std::to_string(c.note) + " rate");
    }

    // 8. The level meter, and 9. the lookup and level of a voice that has
    //    fallen, on the firmware's own routines.
    bad = 0;
    int pageBad = 0;
    for (const auto& c : kMeter) {
        // F-2 is 0.25 at full gain
        const double gain = double(fx::sharc::f(c.level)) * fx::sharc::f(c.ramp) / 0.25;
        const int got = npno::meterLevel(gain, c.attenuation);
        bad += got != c.meter;
        pageBad += npno::meterLevel(gain, 0) != c.meter;
        check(got == c.meter, "meter of gain " + std::to_string(gain) + " on a page at -"
                                  + std::to_string(c.attenuation) + " dB: " + std::to_string(got) + ", firmware "
                                  + std::to_string(c.meter));
    }
    std::printf("  meter: %zu of %zu equal the firmware\n", std::size(kMeter) - std::size_t(bad), std::size(kMeter));
    check(pageBad > 0, "known-bad: the meter without the page's attenuation misses");

    bad = 0;
    int freshBad = 0, shareBad = 0;
    for (const auto& c : kLive) {
        const auto& s = load(dir, c.sound);
        const auto held = s.heldOf(c.note, c.position, c.dynComp);
        const int offset = npno::keyUpOffset(s.header.keySum[std::size_t(c.note)]);
        const int trim = s.header.keyUpTrim[std::size_t(c.note)];
        const auto equal = [&](int a, int share) {
            const auto* rec = npno::keyUpStroke(s.keyUpOf(c.note), held.position, held.fine, a, offset, false);
            return rec && rec->stroke == c.stroke && npno::keyUpQ23(rec->level, a, share, trim) == c.q23;
        };
        const bool same = held.position == c.held && equal(c.a, held.dynShare);
        bad += !same;
        freshBad += !equal(5, held.dynShare);
        shareBad += !equal(c.a, 0);
        check(same, std::string(c.sound) + " n" + std::to_string(c.note) + " T " + std::to_string(c.position)
                        + " DYN COMP " + std::to_string(c.dynComp) + " a " + std::to_string(c.a)
                        + ": stroke or level differs from the firmware's");
    }
    std::printf("  fallen voices' key-ups: %zu of %zu equal the firmware\n", std::size(kLive) - std::size_t(bad),
                std::size(kLive));
    check(freshBad > 0, "known-bad: every key-up at a = 5 misses");
    check(shareBad > 0, "known-bad: the level without DYN COMP's share misses");

    // 6. The player, through its key-up voice, after a short hold and after a
    //    long one: the stroke and level of a voice fallen that far. The last
    //    two: the long one under DYN COMP 3, and the key struck again, softer,
    //    under the pedal, whose lift takes the louder voice, not the newer.
    {
        const auto& s = load(dir, "Astoria Grand XL 6.1.npno");
        auto inst = s.inst;
        inst.damperFamily = -1;  // the held voice ends on the release envelope, not the damper (npno_damper)
        int key = 60;
        while (key < 127 && s.header.keyMap[std::size_t(key)] != key) ++key;
        const int position = npno::velocityPosition(npno::Touch::medium, 100);
        const auto* zone = inst.zoneFor(key, position);
        check(zone != nullptr, "Astoria has a sustain zone at its root key");
        for (auto& stroke : inst.strokes)
            if (stroke.rootKey == key) npno::loadStroke(stroke, s.bytes, s.header);
        // The sustain stroke's first pages, start and attenuation, read off the file by hand.
        const auto& pages = inst.strokes[std::size_t(zone->stroke)].pages;
        const std::pair<std::uint32_t, int> read[] = {{0, 2}, {907, 2}, {1864, 1}, {2821, 3}, {3778, 4}, {4880, 5}};
        for (std::size_t i = 0; i < std::size(read); ++i)
            check(i < pages.size() && pages[i].start == read[i].first && pages[i].attenuation == read[i].second,
                  "page " + std::to_string(i) + " of the sustain stroke");
        double loud[4] = {};
        int run = 0;
        struct Run { int seconds, dynComp; bool pedal; };
        for (const auto& [seconds, dynComp, pedal] : {Run{0, 0, false}, {4, 0, false}, {4, 3, false}, {0, 0, true}}) {
            constexpr std::size_t kBlock = 512, kFrom = 4096, kTo = 8192;
            const std::size_t blocks = 1 + std::size_t(seconds) * std::size_t(npno::kSampleRate) / kBlock;
            nsmp::Player p;
            p.prepare(npno::kSampleRate, kBlock);
            p.setInstrument(&inst);
            p.setRelease(0.003f);
            p.setDynComp(dynComp);
            p.setSustain(pedal);
            p.noteOn(key, 100);
            if (pedal) {
                p.noteOff(key);
                p.noteOn(key, 20);
            }
            std::vector<float> l(kBlock), r(kBlock), out;
            for (std::size_t b = 0; b < blocks; ++b) p.render(l.data(), r.data(), kBlock);
            p.noteOff(key);
            p.setSustain(false);
            while (out.size() < kTo) {
                std::fill(l.begin(), l.end(), 0.0f);
                std::fill(r.begin(), r.end(), 0.0f);
                p.render(l.data(), r.data(), kBlock);
                out.insert(out.end(), l.begin(), l.end());
            }
            // The oracle: the held voice's gain from its record and F17, ahead of
            // the loop and on it, the page it is on, then the two firmware-held
            // steps above. At increment 1 a frame is a sample.
            const auto frame = blocks * kBlock;
            const auto ahead = std::min(frame, std::size_t(inst.strokes[std::size_t(zone->stroke)].loopStart));
            constexpr double kUpdates = fx::sharc::kFirmwareRateHz / 2.0 / npno::kSampleRate;  // per frame
            const double gain =
                npno::noteQ23(zone->level, position, s.header.keySum[std::size_t(key)], dynComp, false) / 8388608.0
                * std::pow(double(npno::holdRate(zone->holdRates, 0)), double(ahead) * kUpdates)
                * std::pow(double(zone->loopRate) / 8388608.0, double(frame - ahead) * kUpdates);
            int attenuation = 0;
            for (const auto& page : pages)
                if (page.start <= frame) attenuation = page.attenuation;
            const int a = npno::heldA(npno::meterLevel(gain, attenuation), false);
            const auto held = s.heldOf(key, position, dynComp);
            const auto* rec = npno::keyUpStroke(s.keyUpOf(key), held.position, held.fine, a,
                                                npno::keyUpOffset(s.header.keySum[std::size_t(key)]), false);
            const double level =
                npno::keyUpQ23(rec->level, a, held.dynShare, s.header.keyUpTrim[std::size_t(key)]) / 8388608.0;
            const double fall = npno::keyUpFall(rec->rate, npno::kSampleRate);
            const auto& ch = inst.strokes[std::size_t(rec->stroke)].audio.channels[0];
            double worst = 0.0, unfallen = 0.0, peak = 0.0;
            for (std::size_t i = kFrom; i < kTo && i < ch.size(); ++i) {
                const double want = double(ch[i]) * level * p.gain() / nsmp::kFullScale;
                peak = std::max(peak, std::abs(want));
                worst = std::max(worst, std::abs(out[i] - want * std::pow(fall, double(i))));
                unfallen = std::max(unfallen, std::abs(out[i] - want));
                loud[run] = std::max(loud[run], double(std::abs(out[i])));
            }
            ++run;
            std::printf("  player key-up after %d s, DYN COMP %d%s: a %d, worst error %.3g of peak %.3g\n", seconds, dynComp,
                        pedal ? " under the pedal" : "", a, worst, peak);
            check(peak > 0.0 && worst < 1e-3 * peak, "the key-up voice is the stroke at its level, falling by its rate");
            check(unfallen > 1e-2 * peak, "known-bad: the key-up without its fall departs");
        }
        check(loud[1] < 0.25 * loud[0], "a key-up after 4 s is far below one at the attack");
    }

    std::printf(failures ? "npno_keyup: %d failure(s)\n" : "npno_keyup: ok\n", failures);
    return failures ? 1 : 0;
}
