#pragma once
// The register machine of rvb_machine.h with four units side by side, one per
// lane, for the generated steps of a routine whose addresses and counts are the
// same in every unit that runs together (SPRING: spring.h, SpringLanes).
//
// A data register holds every unit's PEx, then every unit's PEy: eight words,
// one AVX register. A float operation runs all eight at once, each lane the
// IEEE single result the scalar machine gives, flushed the same way: the same
// words, lane by lane. The DAG registers (I, M, L, B) are one set, shared by
// the units; a word the steps load into one (`rd`) is read from the lead lane,
// and every unit running in the group holds the same word there (SpringLanes
// groups the lanes by it). Memory is one window from address 0, each address
// holding a word per lane, each lane with its own epoch (rvb_machine.h). A store
// reaches only the lanes running (the mask); the others keep their words.

#include "fx/rvb_machine.h"

#include <array>
#include <cstdint>
#include <immintrin.h>
#include <vector>

namespace nordvst::fx::rvb {

inline constexpr int kLanes = 4;

// A data register of the lane machine: [PEx of each lane], [PEy of each lane].
struct Lanes {
    alignas(32) std::array<std::uint32_t, kLanes> x{};
    std::array<std::uint32_t, kLanes> y{};
    Lanes() = default;
    // A pair the same in every lane (`bc`).
    Lanes(P p) {
        x.fill(p[0]);
        y.fill(p[1]);
    }
    // Element 0 (PEx) or 1 (PEy) of every lane, as the steps' element moves address it.
    std::array<std::uint32_t, kLanes>& operator[](int e) { return e == 0 ? x : y; }
    const std::array<std::uint32_t, kLanes>& operator[](int e) const { return e == 0 ? x : y; }
};
static_assert(sizeof(Lanes) == 32);

class LaneMachine {
public:
    Lanes rg[16];
    std::uint32_t i[16] = {}, m[16] = {}, l[16] = {}, b[16] = {};

    // `words` words from address 0, each lane zeroed. Allocates: off the audio thread.
    void allocate(std::uint32_t words) {
        words_ = words;
        mem_.assign(std::size_t(words) * kLanes, 0u);
        epochOf_.assign(std::size_t(words) * kLanes, 0u);
        epoch_.fill(1u);
    }

    // Every word of lane `lane` reads zero again: a new epoch for it, no store.
    void clear(int lane) {
        if (++epoch_[std::size_t(lane)] == 0) {   // once in 2^32 clears
            for (std::size_t s = std::size_t(lane); s < epochOf_.size(); s += kLanes) epochOf_[s] = 0;
            epoch_[std::size_t(lane)] = 1;
        }
    }

    // The lanes a step's stores reach (bit n for lane n), and the lane `rd` reads.
    void run(unsigned mask, int lead) {
        laneMask_ = _mm_set_epi32(mask & 8u ? -1 : 0, mask & 4u ? -1 : 0, mask & 2u ? -1 : 0, mask & 1u ? -1 : 0);
        lead_ = lead;
    }

    void resetRegisters() {
        for (auto& r : rg) r = Lanes{};
        for (int k = 0; k < 16; ++k) i[k] = m[k] = l[k] = b[k] = 0;
    }

    // One lane's word at `a`, and a store to it alone (the unit's own words: load, amount).
    std::uint32_t word(std::uint32_t a, int lane) const {
        if (a >= words_) return 0u;
        const std::size_t s = std::size_t(a) * kLanes + std::size_t(lane);
        return epochOf_[s] == epoch_[std::size_t(lane)] ? mem_[s] : 0u;
    }
    void store(std::uint32_t a, int lane, std::uint32_t w) {
        if (a >= words_) return;
        const std::size_t s = std::size_t(a) * kLanes + std::size_t(lane);
        mem_[s] = w;
        epochOf_[s] = epoch_[std::size_t(lane)];
    }

    // ---- what the generated steps call (rvb_machine.h's Machine, lane by lane)
    std::uint32_t uniform(const std::array<std::uint32_t, kLanes>& e) const { return e[std::size_t(lead_)]; }
    std::uint32_t rd(std::uint32_t a) const { return word(a, lead_); }
    Lanes r(int n) const { return rg[n]; }
    // A pair is two neighbouring rows, every lane's PEx then PEy: one load.
    Lanes ld(std::uint32_t a) const {
        Lanes v;
        if (a + 1 < words_) {
            const std::size_t s = std::size_t(a) * kLanes;
            const __m256i word = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(mem_.data() + s));
            const __m256i of = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(epochOf_.data() + s));
            _mm256_store_si256(reinterpret_cast<__m256i*>(v.x.data()),
                               _mm256_and_si256(word, _mm256_cmpeq_epi32(of, epochs())));
        } else {
            v.x = row(a);
            v.y = row(a + 1);
        }
        return v;
    }
    // BDCST: each lane's PEx word in both its elements.
    Lanes ldb(std::uint32_t a) const {
        Lanes v;
        v.x = v.y = row(a);
        return v;
    }
    void wr2(std::uint32_t a, const Lanes& p) {
        if (a + 1 < words_) {
            const std::size_t s = std::size_t(a) * kLanes;
            auto* word = reinterpret_cast<__m256i*>(mem_.data() + s);
            auto* of = reinterpret_cast<__m256i*>(epochOf_.data() + s);
            const __m256i mask = _mm256_broadcastsi128_si256(laneMask_);
            const __m256i value = _mm256_load_si256(reinterpret_cast<const __m256i*>(p.x.data()));
            _mm256_storeu_si256(word, _mm256_blendv_epi8(_mm256_loadu_si256(word), value, mask));
            _mm256_storeu_si256(of, _mm256_blendv_epi8(_mm256_loadu_si256(of), epochs(), mask));
        } else {
            put(a, p.x);
            put(a + 1, p.y);
        }
    }

    std::uint32_t a(int k, int off) const { return i[k] + std::uint32_t(off); }
    std::uint32_t modi(int k, int mm) const { return dagNext(i[k], m[mm], l[k], b[k]); }
    std::uint32_t plain(int k, int j) const { return i[k] + m[j]; }

    static Lanes fadd(const Lanes& x, const Lanes& y) { return out(_mm256_add_ps(in(x), in(y))); }
    static Lanes fsub(const Lanes& x, const Lanes& y) { return out(_mm256_sub_ps(in(x), in(y))); }
    static Lanes fmul(const Lanes& x, const Lanes& y) { return out(_mm256_mul_ps(in(x), in(y))); }
    static Lanes favg(const Lanes& x, const Lanes& y) {
        return out(_mm256_mul_ps(_mm256_add_ps(in(x), in(y)), _mm256_set1_ps(0.5f)));
    }
    static Lanes fpass(const Lanes& x) { return out(in(x)); }
    static Lanes swap(const Lanes& p) {
        Lanes v;
        v.x = p.y;
        v.y = p.x;
        return v;
    }

private:
    // a word with a zero exponent field as zero, eight at once (sharc::flushed)
    static __m256 flush(__m256 v) {
        const __m256i bits = _mm256_castps_si256(v);
        const __m256i zeroExp =
            _mm256_cmpeq_epi32(_mm256_and_si256(bits, _mm256_set1_epi32(0x7F800000)), _mm256_setzero_si256());
        return _mm256_castsi256_ps(_mm256_andnot_si256(zeroExp, bits));
    }
    static __m256 in(const Lanes& x) { return flush(_mm256_load_ps(reinterpret_cast<const float*>(x.x.data()))); }
    static Lanes out(__m256 v) {
        Lanes y;
        _mm256_store_ps(reinterpret_cast<float*>(y.x.data()), flush(v));
        return y;
    }

    // every lane's epoch, twice: a pair's two rows
    __m256i epochs() const {
        return _mm256_broadcastsi128_si256(_mm_loadu_si128(reinterpret_cast<const __m128i*>(epoch_.data())));
    }
    // every lane's word at `a`: a word of an older epoch than its lane's reads zero
    std::array<std::uint32_t, kLanes> row(std::uint32_t a) const {
        std::array<std::uint32_t, kLanes> w{};
        if (a >= words_) return w;
        const std::size_t s = std::size_t(a) * kLanes;
        const __m128i now = _mm_loadu_si128(reinterpret_cast<const __m128i*>(epoch_.data()));
        const __m128i of = _mm_loadu_si128(reinterpret_cast<const __m128i*>(epochOf_.data() + s));
        const __m128i word = _mm_loadu_si128(reinterpret_cast<const __m128i*>(mem_.data() + s));
        _mm_storeu_si128(reinterpret_cast<__m128i*>(w.data()), _mm_and_si128(word, _mm_cmpeq_epi32(of, now)));
        return w;
    }
    // `w` into the running lanes at `a`, with their epochs
    void put(std::uint32_t a, const std::array<std::uint32_t, kLanes>& w) {
        if (a >= words_) return;
        const std::size_t s = std::size_t(a) * kLanes;
        auto* word = reinterpret_cast<__m128i*>(mem_.data() + s);
        auto* of = reinterpret_cast<__m128i*>(epochOf_.data() + s);
        const __m128i value = _mm_loadu_si128(reinterpret_cast<const __m128i*>(w.data()));
        const __m128i now = _mm_loadu_si128(reinterpret_cast<const __m128i*>(epoch_.data()));
        _mm_storeu_si128(word, _mm_blendv_epi8(_mm_loadu_si128(word), value, laneMask_));
        _mm_storeu_si128(of, _mm_blendv_epi8(_mm_loadu_si128(of), now, laneMask_));
    }

    std::uint32_t words_ = 0;
    std::vector<std::uint32_t> mem_, epochOf_;   // [address][lane]
    std::array<std::uint32_t, kLanes> epoch_{};
    __m128i laneMask_ = _mm_setzero_si128();   // all ones in a running lane
    int lead_ = 0;
};

} // namespace nordvst::fx::rvb
