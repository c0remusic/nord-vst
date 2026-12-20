#pragma once
// The arpeggiator note walk of the firmware: which entry of the note pool plays at arp step s, for
// the five directions (UP, DOWN, UP/DOWN, DOWN/UP, RANDOM), ZIG ZAG and the Poly / Gate modes.
//
// Ported in direct C++ from the ARM routine of the Stage 4 (OS v1.66, 0xC01DC280) and of the Wave 2
// (OS v1.24, 0xC012936C): the two routines are the same and give the same output on every input
// tried (tools/wave2/w2_walk.py: 1360 sequences of 48 steps, 0 differences). Same operations in the
// same order, held to the Wave 2 run word for word (tests/arp_walk_test.cpp,
// tests/golden/arp_walk_golden.h) and, through arp.h's note-on, to the Stage 4 run
// (tests/synth_arp_test.cpp, tools/ndm1_arp_oracle.py). The one walk of the plugin.
// Research: docs/research/wave2-firmware.md section 1.5.
//
// The pool: n held notes, o whole octaves above them and min(n, p) notes of a partial octave,
// N = n (o + 1) + min(n, p) entries in pool order. The panel direction (Edt_Syn_kArpDir: 0 UP,
// 1 DOWN, 2 UP/DOWN, 3 RANDOM) reaches the walk as {0, 1, 2, 4} (Stage 4: the Glue's case
// 0xC011C0A8, run; Wave 2: the table 0xC01D3408): code 3, DOWN/UP, is not reachable from the
// panel and is kept because the routine has it. ZIG ZAG (Edt_Syn_kArpZigZag) is the Glue's case
// 0xC011C530, its value != 0 (run).
//
// RANDOM ignores the step counter and ZIG ZAG: it advances two generators held in globals (both
// 0x12345678 at boot in both images), a 32-bit LCG (x 0x0BB38435 + 0x3619636B, 0 replaced by the
// increment) and a Galois LFSR (shift left, XOR 0x1D872B41 when the top bit was set, 0 replaced by
// 0x24CE without a shift), and picks ((lcg + lfsr) & 0xFF) N >> 8.
//
// Provenance: every branch below is read in the listing; the outputs are VERIFIED (run) against the
// Wave 2 routine for n 1..6, o 0..3, p in {0, 1, n}, 48 steps and 1000 RANDOM steps. The two
// "0 replaced" branches of the generators are never reached from the boot seeds and are ported as
// read, unrun. Pool sizes above 0x7F notes (the firmware caps the Poly output at 0x80) are ported
// as read, unrun.

#include <array>
#include <cstdint>

namespace nordvst::synth {

enum class ArpDirection : uint32_t { Up = 0, Down = 1, UpDown = 2, DownUp = 3, Random = 4 };

// The panel's direction value (0 UP, 1 DOWN, 2 UP/DOWN, 3 RANDOM) to the walk's code.
inline constexpr int kArpPanelDirections = 4;
inline ArpDirection arpDirectionFromPanel(int panel) {
    static constexpr ArpDirection kMap[kArpPanelDirections] = {ArpDirection::Up, ArpDirection::Down,
                                                               ArpDirection::UpDown, ArpDirection::Random};
    return kMap[panel & 3];
}

// The two generators of RANDOM, global in the firmware: one per walk owner here.
struct ArpRandom {
    uint32_t lcg = 0x12345678u;
    uint32_t lfsr = 0x12345678u;

    // One draw: the byte (lcg + lfsr) & 0xFF after advancing both.
    uint32_t nextByte() {
        uint32_t l = lcg * 0x0BB38435u + 0x3619636Bu;
        if (l == 0) l = 0x3619636Bu;
        lcg = l;
        uint32_t f = lfsr;
        if (f == 0) {
            f = 0x24CEu;
        } else {
            const bool top = (f & 0x80000000u) != 0;
            f <<= 1;
            if (top) f ^= 0x1D872B41u;
        }
        lfsr = f;
        return (l + f) & 0xFFu;
    }
};

struct ArpWalkInput {
    ArpDirection direction = ArpDirection::Up;
    bool poly = false;     // mode != 0 (Poly, Gate): every note of the step, shifted by octave blocks
    bool zigzag = false;
    uint32_t step = 0;     // the arp step counter
    int32_t notes = 0;     // n, held notes
    int32_t octaves = 0;   // o, whole octaves above
    int32_t partial = 0;   // p, notes of the partial octave
};

// Output: `count` entries of `index` (Arp mode: 0 or 1 pool index; Poly: the chord as pool indices).
struct ArpWalkOutput {
    int32_t count = 0;
    std::array<int32_t, 0x80> index{};
};

namespace arp_walk_detail {

inline int32_t poolSize(int32_t n, int32_t o, int32_t p) { return n * (o + 1) + (n < p ? n : p); }

// The ZIG ZAG step map of UP and DOWN: s / 2 + 2 (s mod 2), i.e. 0 2 1 3 2 4 ...
inline uint32_t zigzagStep(uint32_t s) { return (s >> 1) + ((s & 1u) << 1); }

// UP/DOWN position in [0, size): `size` = N (Arp mode) or the shift count (Poly). The two firmware
// copies differ in how they write the period (2N - min(N, 2) and 2 sb - 2, sb >= 2): same value
// for every size they see.
inline uint32_t upDownPosition(uint32_t s, uint32_t size, bool zigzag, uint32_t period) {
    if (!zigzag) {
        uint32_t r = s % period;
        if (r >= size) r = period - r;
        return r;
    }
    if (size == 2) return s & 1u;
    if (size == 3) return (s & 1u) << 1;
    const int32_t p4 = static_cast<int32_t>(size - 3) * 4;
    const int32_t half = p4 >> 1;
    int32_t r = static_cast<int32_t>(s % static_cast<uint32_t>(p4));
    if (r < half) return zigzagStep(static_cast<uint32_t>(r)) % size;
    r -= half;
    return size - 1 - zigzagStep(static_cast<uint32_t>(r)) % size;
}

}  // namespace arp_walk_detail

inline ArpWalkOutput arpWalk(const ArpWalkInput& in, ArpRandom& rng) {
    using namespace arp_walk_detail;
    ArpWalkOutput out;
    const int32_t n = in.notes;
    const auto dir = static_cast<uint32_t>(in.direction);
    if (!in.poly) {
        const int32_t size = poolSize(n, in.octaves, in.partial);
        if (dir > 4) {
            out.count = 0;
            out.index[0] = -1;
            return out;
        }
        if (size <= 0) return out;
        const auto N = static_cast<uint32_t>(size);
        uint32_t idx = 0;
        switch (in.direction) {
            case ArpDirection::Up:
                idx = (in.zigzag ? zigzagStep(in.step) : in.step) % N;
                break;
            case ArpDirection::Down:
                idx = N - 1 - (in.zigzag ? zigzagStep(in.step) : in.step) % N;
                break;
            case ArpDirection::UpDown:
            case ArpDirection::DownUp: {
                const uint32_t m = N < 2 ? N : 2;
                idx = upDownPosition(in.step, N, in.zigzag, 2 * N - m);
                if (in.direction == ArpDirection::DownUp) idx = N - 1 - idx;
                break;
            }
            case ArpDirection::Random:
                idx = (rng.nextByte() * N) >> 8;
                break;
        }
        out.count = 1;
        out.index[0] = static_cast<int32_t>(idx);
        return out;
    }

    // Poly / Gate: the chord of n notes; the walk moves a shift q over sb = n o + min(n, p) + 1
    // positions and lifts the first (q - 1) mod n + 1 notes one octave block above the rest.
    const int32_t shifts = n * in.octaves + (n < in.partial ? n : in.partial);
    const auto sb = static_cast<uint32_t>(shifts + 1);
    const bool capped = n > 0x7F;
    const int32_t notes = capped ? 0x80 : n;
    out.count = notes;
    auto fillAll = [&] {
        for (int32_t i = 0; i < notes; ++i) out.index[static_cast<size_t>(i)] = i;
    };
    if (sb <= 1 || dir == 3 || dir > 4) {
        fillAll();
        return out;
    }
    uint32_t q = 0;
    switch (in.direction) {
        case ArpDirection::Up:
            q = (in.zigzag ? zigzagStep(in.step) : in.step) % sb;
            break;
        case ArpDirection::Down:
            q = static_cast<uint32_t>(shifts) - (in.zigzag ? zigzagStep(in.step) : in.step) % sb;
            break;
        case ArpDirection::UpDown:
            q = upDownPosition(in.step, sb, in.zigzag, 2 * sb - 2);
            break;
        case ArpDirection::Random:
            q = (rng.nextByte() * sb) >> 8;
            break;
        case ArpDirection::DownUp:
            break;  // handled by fillAll above
    }
    if (q == 0) {
        fillAll();
        return out;
    }
    const auto un = static_cast<uint32_t>(n);
    const uint32_t lifted = (q - 1) % un;                  // last index of the lifted notes
    const int32_t high = static_cast<int32_t>(un * ((q - 1) / un + 1));
    const int32_t low = high - n;
    if (notes == 0) return out;
    const int32_t last = static_cast<int32_t>(lifted) < notes - 1 ? static_cast<int32_t>(lifted)
                                                                  : notes - 1;
    for (int32_t i = 0; i <= last; ++i) out.index[static_cast<size_t>(i)] = i + high;
    for (int32_t i = last + 1; i < notes; ++i) out.index[static_cast<size_t>(i)] = i + low;
    return out;
}

}  // namespace nordvst::synth
