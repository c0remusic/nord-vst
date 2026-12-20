#pragma once
// The firmware reverb of kRvbType 0 and 1 (Spring, Spring2): the half-rate
// wrapper 0x12417E around the core 0x123F61, one call per 4 stereo frames.
//
// From nd-matrix-1 crates/nord-core/src/fx/fw_reverb.rs, fw_rvb_wrap.rs and
// fw_rvb_core.rs (PolyForm Noncommercial 1.0.0), on its f32 path. VERIFIED
// there: the 40-bit path reproduces the sharc-fx oracle word for word
// (tests_fw_rvb_golden.rs), and the f32 path tracks it at more than 60 dB.
//
// The wrapper: three Butterworth stages at fs/4 low-pass the 4 frames, frames
// 0 and 2 go to the core, its two returned frames are held (w0 w0 w2 w2),
// low-passed by a second cascade and added to the dry frames scaled by
// c[0x15], the dry word as the core has just smoothed it. The routine mixes
// dry and wet itself from the kRvbAmt words.
//
// Memory: the context, state array, PM list, all-pass buffer and two delay
// lines in one window laid out by nd-matrix-1 (ASSUMED layout, VERIFIED
// irrelevant there: ring wrap-around depends on B and L only). The firmware's
// absolute addresses never reach the audio.

#include "fx/reverb_words.h"
#include "fx/rvb_lanes.h"
#include "fx/rvb_machine.h"
#include "fx/sharc.h"
#include "fx/spring_colors.h"
#include "fx/spring_steps.h"

#include <array>
#include <bit>
#include <cstdint>

namespace nordvst::fx {

class Spring {
public:
    // fw_rvb_core.rs: the virtual address space; c[n] is the word CTX + n.
    static constexpr std::uint32_t kCtx = 0x100;
    static constexpr std::uint32_t kState = kCtx + 0x61;
    static constexpr std::uint32_t kPm = 0x600;
    static constexpr std::uint32_t kAp = 0x700;
    static constexpr std::uint32_t kLineA = 0x1400;
    static constexpr std::uint32_t kLineLen = 5008;
    static constexpr std::uint32_t kLineB = kLineA + kLineLen;
    static constexpr std::uint32_t kMemWords = kLineB + kLineLen;

    // Allocates the memory: off the audio thread.
    Spring() { machine_.allocate({{0u, kMemWords}}); }

    // Core::new(type): the instance and type words, cleared buffers and
    // filter states, amount words (1, 0) settled. No allocation.
    void load(int rvbType) {
        namespace rw = reverb_words;
        machine_.clear();
        loadWords(rvbType, [this](int offset, std::uint32_t w) { setCtx(offset, w); });
        clearBanks(banks_);
        setAmountWords(1.0f, 0.0f, true);
    }

    // The send word c[0x12] and the dry word c[0x13]; settle also sets their
    // smoothed copies c[0x14], c[0x15], which the core otherwise glides.
    void setAmountWords(float send, float dry, bool settle) {
        amountWords(send, dry, settle, [this](int offset, std::uint32_t w) { setCtx(offset, w); });
    }

    // kRvbColor 0 Normal, 1 Dark, 2 Bright on the type loaded: the words the ARM moves, the lines kept.
    void setColor(int rvbType, int rvbColor) {
        colorWords(rvbType, rvbColor, [this](int offset, std::uint32_t w) { setCtx(offset, w); });
    }

    std::uint32_t ctx(int offset) const { return machine_.rd(kCtx + std::uint32_t(offset)); }

    // One call of 0x12417E on 4 interleaved stereo frames, in place.
    void process(float* frames) {
        process4(frames, [this](const float* f0, const float* f2, float* w0, float* w2) {
            call(f0, f2, w0, w2);
            return sharc::f(ctx(0x15));
        });
    }

    // The wrapper on its own (Wrap::process4_late): core(f0, f2, w0, w2)
    // returns the gain the mix applies.
    template <class Core>
    void process4(float* frames, Core&& core) {
        float y[4][2];
        wrapIn(banks_, frames, y);
        float w0[2], w2[2];
        const float gain = core(y[0], y[2], w0, w2);
        wrapOut(banks_, frames, w0, w2, gain);
    }

    // The filter states as the context words I1 + 0x49 .. (s1L s1R s2L s2R
    // per stage, bank 1 then 2).
    void stateWords(float out[24]) const {
        for (int b = 0; b < 2; ++b)
            for (int k = 0; k < 3; ++k) {
                const auto& s = banks_[b][k];
                const float v[4] = {s[0][0], s[1][0], s[0][1], s[1][1]};
                for (int j = 0; j < 4; ++j) out[12 * b + 4 * k + j] = v[j];
            }
    }

private:
    friend class SpringLanes;

    // [stage][channel] = {s1, s2}
    using Cascade = float[3][2][2];

    // Core::new's context words, each through set(offset, word).
    template <class Set>
    static void loadWords(int rvbType, Set&& set) {
        namespace rw = reverb_words;
        for (const auto& w : rw::kSpringInstance) set(w.offset, w.word);
        for (const auto& p : rw::kSpringPointers) set(p.offset, regionBase(p.region));
        for (const auto& w : rw::kSpringType[rvbType == 1 ? 1 : 0]) set(w.offset, w.word);
    }
    template <class Set>
    static void amountWords(float send, float dry, bool settle, Set&& set) {
        set(0x12, sharc::w(send));
        set(0x13, sharc::w(dry));
        if (settle) {
            set(0x14, sharc::w(send));
            set(0x15, sharc::w(dry));
        }
    }
    template <class Set>
    static void colorWords(int rvbType, int rvbColor, Set&& set) {
        namespace rw = reverb_words;
        for (int i = 0; i < rw::kSpringColorWords; ++i) set(rw::kSpringColorOffset[i], rw::kSpringColor[rvbType == 1 ? 1 : 0][rvbColor][i]);
    }
    static void clearBanks(Cascade banks[2]) {
        for (int b = 0; b < 2; ++b)
            for (auto& stage : banks[b])
                for (auto& z : stage) z[0] = z[1] = 0.0f;
    }
    // Core::call's registers before the steps, on either machine.
    template <class M>
    static void callRegisters(M& m) {
        m.resetRegisters();
        m.i[1] = kCtx;
        // VERIFIED (oracle, fx_rvbreal.model_machine): the modify registers at the call
        m.m[1] = 1;
        m.m[2] = 2;
        m.m[7] = 0xFFFFFFFFu;
        m.m[9] = 1;
        m.m[10] = 2;
        m.m[15] = 0xFFFFFFFFu;
    }

    // The wrapper's halves around the core: the 4 frames low-passed into y,
    // and the core's two frames held, low-passed and added to the dry frames
    // scaled by `gain`.
    static void wrapIn(Cascade banks[2], const float* frames, float y[4][2]) {
        for (int k = 0; k < 8; ++k) y[k / 2][k % 2] = flushed(frames[k]);
        cascade(banks[0], y);
    }
    static void wrapOut(Cascade banks[2], float* frames, const float w0[2], const float w2[2], float gain) {
        float z[4][2];
        for (int ch = 0; ch < 2; ++ch) {
            z[0][ch] = z[1][ch] = flushed(w0[ch]);
            z[2][ch] = z[3][ch] = flushed(w2[ch]);
        }
        cascade(banks[1], z);
        const float g = flushed(gain);
        for (int k = 0; k < 8; ++k) frames[k] = mul_add(flushed(frames[k]), g, z[k / 2][k % 2]);
    }

    static float flushed(float x) { return sharc::value(sharc::w(x)); }
    static float mul(float a, float b) { return flushed(a * b); }
    static float add(float a, float b) { return flushed(a + b); }
    static float sub(float a, float b) { return flushed(a - b); }
    // x g + w: a rounded product, then the sum.
    static float mul_add(float x, float g, float w) { return add(mul(x, g), w); }

    // One cascade over 4 frames: each stage reads and writes the whole block,
    // then the next; y = b0 x + s1, s1 = (b1 x + s2) - a1 y, s2 = b2 x - a2 y.
    static void cascade(Cascade& st, float x[4][2]) {
        namespace rw = reverb_words;
        const float b0 = sharc::value(rw::kButterworth[0]), b1 = sharc::value(rw::kButterworth[1]),
                    b2 = sharc::value(rw::kButterworth[2]), a1 = sharc::value(rw::kButterworth[3]),
                    a2 = sharc::value(rw::kButterworth[4]);
        for (auto& stage : st)
            for (int ch = 0; ch < 2; ++ch) {
                float* z = stage[ch];
                for (int f = 0; f < 4; ++f) {
                    const float v = x[f][ch];
                    const float y = add(mul(b0, v), z[0]);
                    const float t = add(mul(b1, v), z[1]);
                    z[0] = sub(t, mul(a1, y));
                    z[1] = sub(mul(b2, v), mul(a2, y));
                    x[f][ch] = y;
                }
            }
    }

    // Core::call: frames 0 and 2 of the low-passed block in R0, R4; the two
    // frames of R12, R14 out. The registers start from zero on every call.
    void call(const float* f0, const float* f2, float* w0, float* w2) {
        rvb::Machine& m = machine_;
        callRegisters(m);
        m.rg[0] = {sharc::w(f0[0]), sharc::w(f0[1])};
        m.rg[4] = {sharc::w(f2[0]), sharc::w(f2[1])};
        rvb::springCore(m);
        for (int ch = 0; ch < 2; ++ch) {
            w0[ch] = sharc::f(m.rg[12][std::size_t(ch)]);
            w2[ch] = sharc::f(m.rg[14][std::size_t(ch)]);
        }
    }

    void setCtx(int offset, std::uint32_t w) { machine_.wr(kCtx + std::uint32_t(offset), w); }

    static std::uint32_t regionBase(int region) {
        namespace rw = reverb_words;
        switch (region) {
        case rw::kRegionLineA: return kLineA;
        case rw::kRegionLineB: return kLineB;
        case rw::kRegionAp: return kAp;
        case rw::kRegionState: return kState;
        case rw::kRegionPm: return kPm;
        default: return 0;
        }
    }

    rvb::Machine machine_;
    Cascade banks_[2] = {};
};

// Up to rvb::kLanes SPRINGs side by side (ticket 21): each lane a Spring's
// memory, words and wrapper filters, the core's steps run once for every lane
// at the same ring position, on the lane machine (rvb_lanes.h). Each lane's
// words are the ones its Spring alone would give (fx_reverb_lanes_test).
//
// The core takes some words of its context as one for every lane: addresses
// (the instance's region bases, the rings' positions, which it moves itself:
// c[41], c[46], c[52], each stored as a pair), tap offsets and the pass count.
// Lanes run together while all those words are equal (kShared). A lane
// loaded while others run starts its empty rings at their positions instead of
// the bases: the phase of an empty ring changes no output word (VERIFIED by
// test, fx_reverb_lanes_test), and the lane then runs with the others.
class SpringLanes {
public:
    static constexpr int kLanes = rvb::kLanes;

    // Allocates the memory: off the audio thread.
    SpringLanes() { machine_.allocate(Spring::kMemWords); }
    SpringLanes(const SpringLanes&) = delete;
    SpringLanes& operator=(const SpringLanes&) = delete;

    // Spring::load in lane `lane`, its rings where a loaded lane's are. No allocation.
    void load(int lane, int rvbType) {
        machine_.clear(lane);
        Spring::loadWords(rvbType, [this, lane](int offset, std::uint32_t w) { setCtx(lane, offset, w); });
        for (int other = 0; other < kLanes; ++other)
            if (other != lane && loaded_[std::size_t(other)]) {
                for (const int offset : kPositions) setCtx(lane, offset, ctx(other, offset));
                break;
            }
        Spring::clearBanks(banks_[lane]);
        setAmountWords(lane, 1.0f, 0.0f, true);
        loaded_[std::size_t(lane)] = true;
    }
    // Lane `lane` no longer holds a SPRING.
    void unload(int lane) { loaded_[std::size_t(lane)] = false; }

    // Spring::setAmountWords for lane `lane`.
    void setAmountWords(int lane, float send, float dry, bool settle) {
        Spring::amountWords(send, dry, settle, [this, lane](int offset, std::uint32_t w) { setCtx(lane, offset, w); });
    }

    // Spring::setColor for lane `lane`: none of its words is of kShared, so it runs on with the others.
    void setColor(int lane, int rvbType, int rvbColor) {
        Spring::colorWords(rvbType, rvbColor, [this, lane](int offset, std::uint32_t w) { setCtx(lane, offset, w); });
    }

    std::uint32_t ctx(int lane, int offset) const { return machine_.word(Spring::kCtx + std::uint32_t(offset), lane); }

    // Spring::process on frames[n] for every lane n given one (4 interleaved
    // stereo frames each, in place); the lanes at one ring position together.
    void process(const std::array<float*, kLanes>& frames) {
        unsigned left = 0;
        for (int k = 0; k < kLanes; ++k)
            if (frames[std::size_t(k)] != nullptr) left |= 1u << k;
        while (left != 0) {
            const int lead = std::countr_zero(left);
            unsigned group = 1u << lead;
            for (int k = lead + 1; k < kLanes; ++k)
                if ((left >> k & 1u) != 0 && sameShared(k, lead)) group |= 1u << k;
            run(group, lead, frames);
            left &= ~group;
        }
    }

private:
    // the rings' positions the core moves, each a pair
    static constexpr int kPositions[] = {41, 42, 46, 47, 52, 53};
    // every context word the core reads as one for all lanes (rd, uniform in
    // spring_steps.h): the pass count, region bases, tap offsets, positions
    static constexpr int kShared[] = {-18, -13, -12, 24, 25, 26, 27, 28, 29, 30, 31, 32,
                                      39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 50, 52, 53};

    bool sameShared(int a, int b) const {
        for (const int offset : kShared)
            if (ctx(a, offset) != ctx(b, offset)) return false;
        return true;
    }

    // Spring::call for the lanes of `group`, each wrapped as Spring::process4 wraps it.
    void run(unsigned group, int lead, const std::array<float*, kLanes>& frames) {
        float y[kLanes][4][2] = {};   // a lane outside the group carries zeros
        for (int k = 0; k < kLanes; ++k)
            if ((group >> k & 1u) != 0) Spring::wrapIn(banks_[k], frames[std::size_t(k)], y[k]);
        rvb::LaneMachine& m = machine_;
        Spring::callRegisters(m);
        m.run(group, lead);
        for (int k = 0; k < kLanes; ++k) {
            m.rg[0].x[std::size_t(k)] = sharc::w(y[k][0][0]);
            m.rg[0].y[std::size_t(k)] = sharc::w(y[k][0][1]);
            m.rg[4].x[std::size_t(k)] = sharc::w(y[k][2][0]);
            m.rg[4].y[std::size_t(k)] = sharc::w(y[k][2][1]);
        }
        rvb::springCore(m);
        for (int k = 0; k < kLanes; ++k) {
            if ((group >> k & 1u) == 0) continue;
            const float w0[2] = {sharc::f(m.rg[12].x[std::size_t(k)]), sharc::f(m.rg[12].y[std::size_t(k)])};
            const float w2[2] = {sharc::f(m.rg[14].x[std::size_t(k)]), sharc::f(m.rg[14].y[std::size_t(k)])};
            Spring::wrapOut(banks_[k], frames[std::size_t(k)], w0, w2, sharc::f(ctx(k, 0x15)));
        }
    }

    void setCtx(int lane, int offset, std::uint32_t w) { machine_.store(Spring::kCtx + std::uint32_t(offset), lane, w); }

    rvb::LaneMachine machine_;
    Spring::Cascade banks_[kLanes][2] = {};
    std::array<bool, kLanes> loaded_{};
};

} // namespace nordvst::fx
