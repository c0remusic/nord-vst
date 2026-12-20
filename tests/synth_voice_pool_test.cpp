// The synth voice pool (source/synth/voice_pool.h, analog-port ticket 19) against the Stage 4's ARM:
// every scenario of tests/golden/synth_voice_pool_oracle.h (tools/ndm1_voice_pool_oracle.py) played
// on a VoicePool, word for word: the slot, layer and note of every key-on and kill word, and at each
// steal the candidate list before the sort, after it, and every candidate's score word.
//
// The keys are modelled as the ARM holds them: a note-on of a key already down does nothing, a
// note-off releases its key's voices (or leaves them to the pedal), the pedal's lift releases those
// it held. Each layer's voice is its slot here (an owner that answers the scenario's level byte).
// Calibrated: slots 40 and 41's level bytes swapped in `lvl1` must miss the golden.
#include "golden/synth_voice_pool_oracle.h"
#include "synth/voice_pool.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdio>
#include <string_view>
#include <vector>

namespace s = nordvst::synth;
namespace g = golden::voice_pool;

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}

// One layer's voices: voice = slot, the level byte by slot, the hold the keys give.
struct Layer final : s::VoicePool::Owner {
    const int* levels = nullptr;
    std::array<s::VoicePool::Hold, s::VoicePool::kSlots>* holds = nullptr;
    std::vector<g::Word>* kills = nullptr;
    const s::VoicePool* pool = nullptr;
    int layer = 0, event = 0;
    int level(int voice) const override { return levels[voice]; }
    s::VoicePool::Hold hold(int voice) const override { return (*holds)[std::size_t(voice)]; }
    int kill(int voice) override {
        kills->push_back({event, voice, 0x0C | layer << 5, pool->slot(voice).note});
        return 0;
    }
};

// Words and steal fields off the golden: returns how many differ. `levels` the DSP bytes answered.
int played(const g::Scenario& sc, const int* levels, bool print) {
    s::VoicePool pool;
    std::array<s::VoicePool::Hold, s::VoicePool::kSlots> holds{};
    std::vector<g::Word> words;
    std::array<Layer, s::VoicePool::kLayers> layers;
    for (int l = 0; l < s::VoicePool::kLayers; ++l) {
        Layer& owner = layers[std::size_t(l)];
        owner.levels = levels;
        owner.holds = &holds;
        owner.kills = &words;
        owner.pool = &pool;
        owner.layer = l;
        pool.attach(l, &owner);
    }
    std::array<bool, 128> down{};
    bool pedal = false;
    int takes = 0, steal = 0, off = 0;
    for (int e = 0; e < sc.eventCount; ++e) {
        const g::Event& ev = sc.events[e];
        pool.setNow(ev.now);
        for (auto& l : layers) l.event = e;
        if (ev.kind == 'n') {
            if (down[std::size_t(ev.value)]) continue;   // a second note-on of a held key
            down[std::size_t(ev.value)] = true;
            for (int l = 0; l < s::VoicePool::kLayers; ++l) {
                if ((sc.layers >> l & 1) == 0) continue;
                const bool stealing = takes++ >= s::VoicePool::kSlots;
                const auto before = pool.order();
                const int slot = pool.take(l, ev.value);
                if (stealing) {   // the list before, then after the sort, and the scores
                    const g::Steal* st = steal < sc.stealCount ? &sc.steals[steal] : nullptr;
                    int bad = st == nullptr || st->event != e || st->count != s::VoicePool::kSlots;
                    for (int i = 0; st != nullptr && i < s::VoicePool::kSlots; ++i) {
                        bad += before[std::size_t(i)] != st->before[i];
                        // the pool moves the stolen slot to the list's end: the sort's order, rotated
                        bad += pool.order()[std::size_t(i)] != st->after[(i + 1) % s::VoicePool::kSlots];
                        bad += std::bit_cast<std::uint32_t>(pool.score(i)) != st->score[i];
                    }
                    if (bad && print)
                        std::printf("    %s steal %d (event %d): %d fields off, slot %d\n", sc.name, steal, e, bad, slot);
                    off += bad != 0;
                    ++steal;
                }
                words.push_back({e, slot, 0x0B | l << 5, ev.value});
                pool.bind(slot, slot);
                holds[std::size_t(slot)] = s::VoicePool::Hold::key;
            }
        } else if (ev.kind == 'f') {
            down[std::size_t(ev.value)] = false;
            for (int slot = 0; slot < s::VoicePool::kSlots; ++slot)
                if (pool.slot(slot).note == ev.value && holds[std::size_t(slot)] == s::VoicePool::Hold::key)
                    holds[std::size_t(slot)] = pedal ? s::VoicePool::Hold::pedal : s::VoicePool::Hold::released;
        } else if (ev.kind == 'p') {
            pedal = ev.value >= 64;
            if (!pedal)
                for (auto& h : holds)
                    if (h == s::VoicePool::Hold::pedal) h = s::VoicePool::Hold::released;
        }
    }
    off += steal != sc.stealCount;
    // the golden's key-on and kill words (its plain key-offs are the keys' own business)
    std::vector<g::Word> want;
    for (int i = 0; i < sc.wordCount; ++i)
        if (sc.words[i].flags & 0x07) want.push_back(sc.words[i]);
    const auto same = [](const g::Word& a, const g::Word& b) {
        const bool kill = (a.flags & 0x04) != 0;
        return a.event == b.event && a.slot == b.slot && kill == ((b.flags & 0x04) != 0)
               && (a.flags >> 5 & 3) == (b.flags >> 5 & 3) && a.note == b.note;
    };
    for (std::size_t i = 0; i < std::max(want.size(), words.size()); ++i) {
        const bool ok = i < want.size() && i < words.size() && same(want[i], words[i]);
        if (!ok && print && i < want.size() && i < words.size())
            std::printf("    %s word %zu: slot %d flags %02X note %d, want slot %d flags %02X note %d\n", sc.name, i,
                        words[i].slot, words[i].flags, words[i].note, want[i].slot, want[i].flags, want[i].note);
        off += !ok;
    }
    return off;
}

}  // namespace

int main() {
    std::printf("synth voice pool against the Stage 4 ARM (%zu scenarios)\n", std::size(g::kScenarios));
    int steals = 0, kills = 0;
    for (const g::Scenario& sc : g::kScenarios) {
        const int off = played(sc, sc.level, true);
        steals += sc.stealCount;
        for (int i = 0; i < sc.wordCount; ++i) kills += (sc.words[i].flags & 0x04) != 0;
        std::printf("  %-8s %3d events, %2d steals: %d off\n", sc.name, sc.eventCount, sc.stealCount, off);
        check(off == 0, sc.name);
    }
    std::printf("  %d steals, %d kill words in all\n", steals, kills);
    check(steals > 40 && kills == steals, "the scenarios steal, each steal one kill word");

    // calibration: lvl1 with slots 40 and 41's bytes (0 and 10) swapped steals in another order
    for (const g::Scenario& sc : g::kScenarios)
        if (std::string_view(sc.name) == "lvl1") {
            int swapped[s::VoicePool::kSlots];
            std::copy(std::begin(sc.level), std::end(sc.level), swapped);
            std::swap(swapped[40], swapped[41]);
            const int off = played(sc, swapped, false);
            std::printf("  calibration: lvl1 with slots 40 and 41's levels swapped, %d off\n", off);
            check(off > 0, "calibration: a wrong level byte misses the golden");
        }

    // the wait for a stolen voice's fade: counted down by the frames at F, two a pass, and kept by a
    // slot stolen again before its voice started
    {
        struct Fading final : s::VoicePool::Owner {
            int level(int) const override { return 0; }
            s::VoicePool::Hold hold(int) const override { return s::VoicePool::Hold::released; }
            int kill(int) override { return 100; }
        } owner;
        s::VoicePool pool;
        pool.attach(0, &owner);
        for (int i = 0; i < s::VoicePool::kSlots; ++i) pool.bind(pool.take(0, 30 + i), i);
        const int idle = pool.waitPasses(0), slot = pool.take(0, 100), stolen = pool.waitPasses(slot);
        pool.advance(50);
        const int later = pool.waitPasses(slot);
        int again = -1;   // the slot holds no voice now: no second fade
        for (int i = 0; i < 4 * s::VoicePool::kSlots && again != slot; ++i) again = pool.take(0, 100);
        const int twice = pool.waitPasses(slot);
        pool.advance(150);
        std::printf("  the wait: %d on an idle slot, %d stolen, %d 50 frames on, %d stolen again, %d at the end\n", idle,
                    stolen, later, twice, pool.waitPasses(slot));
        check(idle == 0 && stolen == 100 && later == 75 && again == slot && twice == 75 && pool.waitPasses(slot) == 0,
              "a stolen slot's new voice waits out the fade");
    }

    std::printf(failures == 0 ? "all passed\n" : "%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
}
