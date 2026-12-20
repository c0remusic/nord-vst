#pragma once
// The firmware multi-tap reverb of kRvbType 2..11 (module 0xC02BB44C): the
// wrapper 0x120FDB around the packed core 0x120D8A, one call per 4 stereo
// frames.
//
// From nd-matrix-1 crates/nord-core/src/fx/fw_rvbm.rs (PolyForm Noncommercial
// 1.0.0), on its f32 path, on the real instance of the synth unit L6 (core 2
// row 0) with the ARM's type words of kRvbType. VERIFIED there: the 40-bit
// path reproduces the sharc-fx oracle word for word on the nine captured
// types (tests_fw_rvbm_golden.rs, tests_fw_rvbm_long.rs), and the f32 path
// follows it within 2 % of the peak.
//
// The routine filters the 4 frames with three fs/4 biquads, runs the two-ring
// packed multi-tap core (FPACK / FUNPACK 16:16 words, a 20 480 word line and
// a 3 140 word ring), filters the result again and mixes it itself: the core
// glides the send c[-31] and dry c[-30] into c[-29] and c[-28], scales the
// wet by c[-29], the wrapper adds in x c[-28] and scales each channel by
// c[42], c[43].
//
// Type 6 (STAGE without CHORALE) has no port in nd-matrix-1 (DECISIONS.md,
// D91): its captured tap block is the ARM harness's saturated block, with
// which the routine is silent. Its words here are built by this project
// (reverb_words.h, ticket 22): its own captured words and type 7's tap block,
// INFERRED. On them this routine follows the sharc-fx oracle within 2 % of
// the wet peak (fx_reverb_test.cpp, golden/reverb_type6.h).

#include "fx/reverb_words.h"
#include "fx/rvb_machine.h"
#include "fx/rvbm_steps.h"
#include "fx/sharc.h"

#include <cstdint>
#include <iterator>

namespace nordvst::fx {

class ReverbMulti {
public:
    // VERIFIED (fw_rvbm.rs): the 4 frames of a call sit in place at kIn.
    static constexpr std::uint32_t kIn = 0xB1000;
    // The windows of fw_rvbm.rs: stage coefficients and the type list (PM),
    // the DM ring, the SDRAM line.
    static constexpr std::uint32_t kPm = 0x94370, kPmWords = 0x90;
    static constexpr std::uint32_t kRing = 0xE0000, kRingWords = 0xC60;
    static constexpr std::uint32_t kLine = 0x08020000, kLineWords = 0x5000;
    // The stage coefficients of the first and the second bank.
    static constexpr std::uint32_t kBanks[2] = {0x9437A, 0x9437F};

    // The index of kRvbType in the multi-tap types, or -1 (0 and 1).
    static constexpr int index(int rvbType) {
        for (int k = 0; k < int(std::size(reverb_words::kMultiTypes)); ++k)
            if (reverb_words::kMultiTypes[k] == rvbType) return k;
        return -1;
    }

    // Allocates the memory: off the audio thread.
    ReverbMulti() {
        machine_.allocate({{reverb_words::kMultiRow, reverb_words::kMultiRowWords},
                           {kIn, 8},
                           {kPm, kPmWords},
                           {kRing, kRingWords},
                           {kLine, kLineWords}});
    }

    // ReverbMulti::new(type) for the captured type k, colour 0: cleared
    // memory and registers, the instance, type and stage words, amount 127
    // settled. No allocation.
    void load(int k) {
        namespace rw = reverb_words;
        rvb::Machine& m = machine_;
        m.clear();
        m.resetRegisters();
        for (const auto& w : rw::kMultiInstance) m.wr(w.address, w.word);
        for (const auto& w : rw::kMultiType[k]) m.wr(w.address, w.word);
        for (const std::uint32_t base : kBanks)
            for (std::uint32_t j = 0; j < 5; ++j) m.wr(base + j, rw::kButterworth[j]);
        m.i[0] = kIn;
        m.i[1] = rw::kMultiContext;
        m.m[0] = 0;
        m.m[1] = 1;
        m.m[2] = 2;
        m.m[9] = 1;
        m.m[10] = 2;
        k_ = k;
        setAmountWords(1.0f, 0.0f, true);
    }

    // kRvbColor 0 Normal, 1 Dark, 2 Bright, as the ARM handler sends it: the
    // type's own word back at every address a colour of the type touches and
    // that the type block holds, then the colour's delta (none for 0). The
    // line and the filter states are kept. VERIFIED words (ARM capture,
    // fx-reverb-colors.md).
    // The delta's words in the tap block 0x94384 .. 0x943AD (six, on types 7,
    // 9 and 11) are not the colour's, and are not written. VERIFIED (ARM
    // listing and run, ticket 23): the tap builder 0xC020FECC reads its offset
    // from obj+0x24, which the caller 0xC0211F68 stores at 0xC0212164, after
    // the builder's call at 0xC0212038, from the parameter entry of (room,
    // colour, CHORALE); that field is 0.8 ms, 3.2 ms on CHORALE entries
    // whatever the colour. The six words the capture shows thus follow the
    // CHORALE flag of the build before; a colour after a CHORALE type moves
    // them, a colour after type 8 does not, and type 7 after type 9 moves
    // them with colour Normal.
    static constexpr bool tapWord(std::uint32_t a) { return a >= 0x94384u && a < 0x943AEu; }

    void setColor(int color) {
        namespace rw = reverb_words;
        for (const auto& delta : rw::kMultiColor[k_])
            for (int j = 0; j < delta.count; ++j)
                for (const auto& own : rw::kMultiType[k_])
                    if (own.address == delta.words[j].address) {
                        machine_.wr(own.address, own.word);
                        break;
                    }
        if (color > 0) {
            const auto& delta = rw::kMultiColor[k_][color - 1];
            for (int j = 0; j < delta.count; ++j)
                if (!tapWord(delta.words[j].address)) machine_.wr(delta.words[j].address, delta.words[j].word);
        }
    }

    // The send word c[-31] and the dry word c[-30]; settle also jumps the
    // smoothed copy c[-29] to the send word, which the core otherwise glides.
    // As in nd-matrix-1 (fw_rvbm.rs set_amount_words), settle leaves the
    // smoothed dry c[-28] beside it, zero after a load: the dry fades in,
    // half way in 80 calls (7 ms at F), 95 % in 345 (32 ms). The hardware's
    // c[-28] at a switch is not traced.
    void setAmountWords(float send, float dry, bool settle) {
        const std::uint32_t c = reverb_words::kMultiContext;
        machine_.wr(c - 31, sharc::w(send));
        machine_.wr(c - 30, sharc::w(dry));
        if (settle) machine_.wr(c - 29, sharc::w(send));
    }

    // The sharc-fx oracle's 32-bit tap addressing (rvb_machine.h dagNext), for
    // the tests that hold the routine to its goldens.
    void oracleAddressing() { machine_.wide = false; }

    // One word of the routine's memory, after load: the tests' changed-word
    // failing path.
    void poke(std::uint32_t address, std::uint32_t word) { machine_.wr(address, word); }

    // One call of 0x120FDB on 4 interleaved stereo frames, in place.
    void process(float* frames) {
        rvb::Machine& m = machine_;
        for (std::uint32_t k = 0; k < 8; ++k) m.wr(kIn + k, sharc::w(frames[k]));
        m.i[0] = kIn;
        m.i[1] = reverb_words::kMultiContext;
        rvb::rvbmWrapper(m);
        for (std::uint32_t k = 0; k < 8; ++k) frames[k] = sharc::f(m.rd(kIn + k));
    }

private:
    rvb::Machine machine_;
    int k_ = 0;
};

} // namespace nordvst::fx
