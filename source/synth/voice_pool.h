#pragma once
// The synth voice pool the Stage 4's layers share (analog-port ticket 19), ported from the ARM:
// 48 slots, one index space for every synth layer, any slot any layer (VERIFIED, the ARM harness:
// tools/ndm1_voice_pool_oracle.py, tests/golden/synth_voice_pool_oracle.h).
//
// - A voice takes an idle slot first, in order 0..47; a slot never returns to idle after its first
//   use (VERIFIED on the harness; INFERRED for the hardware, whose DSP may answer otherwise).
// - With none idle, the allocator 0xC01DD69C scores every slot used (the score method 0xC01DF1CC),
//   sorts its candidate list ascending (0xC01DD3B4: libstdc++'s introsort, ported as such, its
//   order on equal scores included), and the first is stolen: its voice gets a kill (flags 0x0C),
//   then the slot plays the new voice. The DSP runs the old voice's level to 0 first (adr.h
//   kStealRecord, VERIFIED run), at its own pitch, and the new one starts on the pass after:
//   waitPasses. The list keeps its sorted order between steals, the stolen
//   slot moved to its end; a slot first used is appended. The scoring reruns for each layer of a
//   key.
// - The score, in float as the ARM computes it (soft-float, the same operations in the same order):
//     A = float(max(60000 - (now - t_on), 0)) x 0.0016666667     // the counter's units
//     s = (100 - A) x L + A x 256                                // L: the DSP's level byte
//     a voice not released: s x 4 if its key is down, s + s if the pedal holds it
//     the lowest or the highest note of its layer among the slots with L > 1: s x 8
//     n slots on its (layer, note), not the loudest of them: s x {1, 1, 0.25, 0.125, 1/64}[min(n, 4)]
//   A layer's voice started for the same key a moment before is scored as any other (VERIFIED:
//   fresh, held and its layer's highest, 819 200). The lowest, the highest and the loudest are the first in slot order on equal terms, as the
//   ARM's scan of its group table. The DSP's levels are read once and kept 240 units (0xF0).
// - The counter is 0x80001DC0, the arpeggiator's time base (arp.h: 24 000 units a second, INFERRED
//   strongly there from the tempo law), so A falls from 100 to 0 over 2.5 s. The ticket's first
//   reading (1 ms a unit, 60 s) took the harness's tick for the counter's unit.
//
// Not ported, seen in the listing only: FLT_MAX (never stolen) for a group in state 1 or, with
// the caller's flag, one whose +0x41 is 0; [keystate + 8] (x 0.5 and no edge protection) and
// group +0x40 (x 8). What sets them is open (arp, KB HOLD, MONO?): none was triggered.
//
// Which voice a slot holds is its layer's business (Owner): the level byte, the hold and the kill
// are asked of it. Every layer that takes slots is attached first.

#include "fx/sharc.h"
#include "synth/arp.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace nordvst::synth {

class VoicePool {
public:
    static constexpr int kSlots = 48;
    static constexpr int kLayers = 3;
    static constexpr std::uint64_t kLevelHold = 240;     // the level cache's life, 0xF0 units

    // What holds a voice: its key down (the score x 4), the pedal (x 2), or nothing (released).
    enum class Hold { released, pedal, key };

    // A layer's voices, as the pool asks of them. level: the DSP's byte, 0..127 (negative reads
    // as 127); kill: the voice's slot is stolen, it fades out; returns the passes it takes (one is
    // 2 frames at F), 0 for a voice that does not sound.
    class Owner {
    public:
        virtual int level(int voice) const = 0;
        virtual Hold hold(int voice) const = 0;
        virtual int kill(int voice) = 0;

    protected:
        ~Owner() = default;
    };

    struct Slot {
        int layer = -1;            // -1: idle, never used
        int note = 0;
        std::uint32_t tOn = 0;     // the counter's low word at its start (group +0x20)
        int voice = -1;            // the layer's voice, -1 for none (bind)
        std::uint64_t freeAt = 0;  // the frame its stolen voice has faded out by
    };

    void attach(int layer, Owner* owner) { owners_[std::size_t(layer)] = owner; }

    // Every slot idle again and the counter at 0 (a prepare: the firmware's never return).
    void clear() {
        slots_ = {};
        used_ = 0;
        frames_ = 0;
        now_ = 0;
        levelsUntil_ = 0;
    }

    // The counter: `frames` more at F (the layers render there), or set (the oracle's tests).
    void advance(int frames) {
        frames_ += std::uint64_t(frames);
        now_ = std::uint64_t(double(frames_) * double(arp_fw::kUnitsPerSecond) / fx::sharc::kFirmwareRateHz);
    }
    void setNow(std::uint64_t now) { now_ = now; }
    std::uint64_t now() const { return now_; }

    // The slot of a new voice of `layer` playing `note`: an idle one, else the lowest score's,
    // whose voice is killed first. The caller binds it to its voice, which starts waitPasses on.
    int take(int layer, int note) {
        int slot = 0;
        std::uint64_t freeAt = 0;
        if (used_ < kSlots) {
            slot = used_;
            order_[std::size_t(used_++)] = slot;
        } else {
            scoreAll();
            sortByScore();
            slot = order_[0];
            std::rotate(order_.begin(), order_.begin() + 1, order_.end());
            const Slot& old = slots_[std::size_t(slot)];
            freeAt = old.freeAt;   // stolen again before its voice started: what is left of the fade (ASSUMED)
            if (old.voice >= 0)
                freeAt = std::max(freeAt, frames_ + std::uint64_t(2 * owners_[std::size_t(old.layer)]->kill(old.voice)));
        }
        slots_[std::size_t(slot)] = {layer, std::clamp(note, 0, 127), std::uint32_t(now_), -1, freeAt};
        return slot;
    }

    // The passes before `slot`'s new voice starts: what is left of the stolen one's fade.
    int waitPasses(int slot) const {
        const std::uint64_t at = slots_[std::size_t(slot)].freeAt;
        return at > frames_ ? int((at - frames_ + 1) / 2) : 0;
    }

    // `slot` holds `voice` of its layer; a slot that still named that voice (it fell idle and was
    // taken again) holds none.
    void bind(int slot, int voice) {
        Slot& s = slots_[std::size_t(slot)];
        for (Slot& o : slots_)
            if (&o != &s && o.layer == s.layer && o.voice == voice) o.voice = -1;
        s.voice = voice;
    }

    // A voice moved to another key (LEGATO): its slot's note.
    void retarget(int slot, int note) { slots_[std::size_t(slot)].note = std::clamp(note, 0, 127); }

    const Slot& slot(int i) const { return slots_[std::size_t(i)]; }
    // The last steal's: each slot's score, and the candidate list.
    float score(int slot) const { return scores_[std::size_t(slot)]; }
    const std::array<int, kSlots>& order() const { return order_; }

private:
    void scoreAll() {
        // the DSP's bytes, read for every slot at once and kept kLevelHold units
        if (now_ >= levelsUntil_) {
            for (int s = 0; s < kSlots; ++s) {
                const Slot& v = slots_[std::size_t(s)];
                levels_[std::size_t(s)] = v.voice >= 0 ? owners_[std::size_t(v.layer)]->level(v.voice) : 0;
            }
            levelsUntil_ = now_ + kLevelHold;
        }
        // the first scan, in slot order: each layer's lowest and highest note among the slots
        // with a level over 1 (the louder on the same note, the first on equal terms), each
        // (layer, note)'s count and its loudest
        struct Edge {
            int note, level, slot;
        };
        std::array<Edge, kLayers> lowest, highest;
        lowest.fill({0xFFFF, 0, kSlots});
        highest.fill({0, 0, kSlots});
        std::array<std::array<int, 128>, kLayers> count{}, loudLevel{};
        std::array<std::array<int, 128>, kLayers> loudSlot;
        for (auto& l : loudSlot) l.fill(kSlots);
        for (int s = 0; s < kSlots; ++s) {
            const Slot& v = slots_[std::size_t(s)];
            const auto L = std::size_t(v.layer);
            const auto n = std::size_t(v.note);
            const int level = levels_[std::size_t(s)];
            ++count[L][n];
            if (level > 1) {
                Edge& lo = lowest[L];
                if (lo.note > v.note || (lo.note == v.note && lo.level < level)) lo = {v.note, level, s};
                Edge& hi = highest[L];
                if (hi.note < v.note || (hi.note == v.note && hi.level < level)) hi = {v.note, level, s};
            }
            if (loudLevel[L][n] < level) {
                loudLevel[L][n] = level;
                loudSlot[L][n] = s;
            }
        }
        static constexpr float kDup[5] = {1.0f, 1.0f, 0.25f, 0.125f, 0.015625f};
        const float perUnit = std::bit_cast<float>(0x3ADA740Eu);   // the literal at 0xC01DF7EC, 1 / 600 in float
        for (int s = 0; s < kSlots; ++s) {
            const Slot& v = slots_[std::size_t(s)];
            const auto L = std::size_t(v.layer);
            const auto n = std::size_t(v.note);
            const int byte = levels_[std::size_t(s)];
            const float level = byte < 0 ? 127.0f : float(byte);
            const std::uint32_t age = std::uint32_t(now_) - v.tOn;
            const float a = float(age < 60000u ? 60000u - age : 0u) * perUnit;
            float score = (100.0f - a) * level + a * 256.0f;
            const Hold hold = v.voice >= 0 ? owners_[L]->hold(v.voice) : Hold::released;
            if (hold == Hold::key) score = score * 4.0f;
            else if (hold == Hold::pedal) score = score + score;
            if (lowest[L].slot == s || highest[L].slot == s) score = score * 8.0f;
            if (loudSlot[L][n] != s) score = score * kDup[std::min(count[L][n], 4)];
            scores_[std::size_t(s)] = score;
        }
    }

    // libstdc++'s std::sort (introsort, threshold 16, median of three moved to the front, then the
    // final insertion sort), on order_ by score, ascending: 0xC01DD3B4 and 0xC01DD69C's tail.
    bool less(int a, int b) const { return scores_[std::size_t(a)] < scores_[std::size_t(b)]; }
    void sortByScore() {
        int* first = order_.data();
        int* last = first + kSlots;
        int depth = 0;
        for (int n = kSlots; n > 1; n >>= 1) ++depth;
        introsort(first, last, 2 * depth);
        if (last - first > 16) {
            insertion(first, first + 16);
            for (int* i = first + 16; i != last; ++i) linearInsert(i);
        } else {
            insertion(first, last);
        }
    }
    void introsort(int* first, int* last, int depth) {
        while (last - first > 16) {
            if (depth == 0) {
                heapSort(first, last);
                return;
            }
            --depth;
            int* mid = first + (last - first) / 2;
            medianToFirst(first, first + 1, mid, last - 1);
            int* cut = partition(first + 1, last, first);
            introsort(cut, last, depth);
            last = cut;
        }
    }
    void medianToFirst(int* result, int* a, int* b, int* c) {
        int* m;
        if (less(*a, *b)) m = less(*b, *c) ? b : less(*a, *c) ? c : a;
        else m = less(*a, *c) ? a : less(*b, *c) ? c : b;
        std::swap(*result, *m);
    }
    int* partition(int* first, int* last, int* pivot) {
        for (;;) {
            while (less(*first, *pivot)) ++first;
            --last;
            while (less(*pivot, *last)) --last;
            if (!(first < last)) return first;
            std::swap(*first, *last);
            ++first;
        }
    }
    void linearInsert(int* last) {
        const int v = *last;
        int* next = last - 1;
        while (less(v, *next)) {
            *last = *next;
            last = next--;
        }
        *last = v;
    }
    void insertion(int* first, int* last) {
        if (first == last) return;
        for (int* i = first + 1; i != last; ++i) {
            if (less(*i, *first)) {
                const int v = *i;
                for (int* j = i; j != first; --j) *j = *(j - 1);
                *first = v;
            } else {
                linearInsert(i);
            }
        }
    }
    // std::make_heap then std::sort_heap (__partial_sort over the whole range)
    void adjustHeap(int* first, std::ptrdiff_t hole, std::ptrdiff_t len, int value) {
        const std::ptrdiff_t top = hole;
        std::ptrdiff_t child = hole;
        while (child < (len - 1) / 2) {
            child = 2 * (child + 1);
            if (less(first[child], first[child - 1])) --child;
            first[hole] = first[child];
            hole = child;
        }
        if ((len & 1) == 0 && child == (len - 2) / 2) {
            child = 2 * (child + 1);
            first[hole] = first[child - 1];
            hole = child - 1;
        }
        for (std::ptrdiff_t parent = (hole - 1) / 2; hole > top && less(first[parent], value); parent = (hole - 1) / 2) {
            first[hole] = first[parent];
            hole = parent;
        }
        first[hole] = value;
    }
    void heapSort(int* first, int* last) {
        const std::ptrdiff_t len = last - first;
        if (len < 2) return;
        for (std::ptrdiff_t parent = (len - 2) / 2;; --parent) {
            adjustHeap(first, parent, len, first[parent]);
            if (parent == 0) break;
        }
        while (last - first > 1) {
            --last;
            const int v = *last;
            *last = *first;
            adjustHeap(first, 0, last - first, v);
        }
    }

    std::array<Owner*, kLayers> owners_{};
    std::array<Slot, kSlots> slots_{};
    std::array<int, kSlots> order_{};     // the candidate list: slots in first use, then sorted
    std::array<int, kSlots> levels_{};    // the DSP's bytes, as last read
    std::array<float, kSlots> scores_{};
    int used_ = 0;                        // slots 0 .. used_ - 1 have played
    std::uint64_t frames_ = 0;            // advance's frames, the counter's source
    std::uint64_t now_ = 0;
    std::uint64_t levelsUntil_ = 0;
};

}  // namespace nordvst::synth
