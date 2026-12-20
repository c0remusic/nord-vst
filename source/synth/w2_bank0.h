// Wave 2 bank 0 (Analog) waves as the voice core sees them (wave2-port ticket 93): the oscillator words
// a bank 0 wave N panel edit writes on channel 0, and the w2::Oscillator they set.
//
// - The words (VERIFIED, ARM run): for waves 0..10 and 13..40 the goldens' `waveN,default` overrides
//   (docs/research/data/wave2/osc.json, tools/wave2/w2_osc.py), the core-1 words the edit writes that
//   differ from the boot's; for waves 11, 12 and 32 the routine word of the edit run of
//   wave2-firmware.md 2.2.40, which lists no other word. ctest w2_osc holds this table to the goldens.
//   Kept: channel 0's oscillator words, the ones its routines read: the routine word DM(0xC1B0A), the
//   multiples DM(0xC1D32..0xC1D34), the width DM(0xC1D46), the record DM(0xC1D8A..0xC1DBB) and the
//   key-on phase reset flags DM(0xC20AA..0xC20AB). Left out: channels 1 and 2's records (the voice is
//   channel 0, ticket 86) and the key-on start flags DM(0xC20BA..0xC20BB) of the Wave 2's envelopes
//   (wave 0), which no oscillator routine reads.
// - ASSUMED: a wave's words land on the boot's, as in the goldens' replay. On the Wave 2 an edit lands
//   on the previous wave's words, and whether it rewrites the ones equal to the boot's is not read
//   (2.2.31: wave 5 writes the output gain back to 0.25).
// - Waves 41..44 (ticket 94, VERIFIED, ARM run: tools/wave2/w2_ensemble.py's selection, after a note
//   on, against the boot's words): 41, 42 and 44 write the routine 0x1241F5 (the table ensemble),
//   wave 18's eight ratio pairs, every mix weight 0.70711, the output gain 0.125, and upload a wave
//   table record (bank0Table: 8 FullOrganPlus, 24 SawBright, 25 SqrBright, every word as the image's);
//   43 writes the routine 0x121C68 (the smoothed noise) only. ctest w2_osc holds wave 43 to its golden,
//   w2_ensemble waves 41, 42 and 44 to theirs.
// - Waves 45..60 (types 50..65: routines 0x1249AE..0x124A92) have no port; their words were not captured.
#pragma once

#include "fx/sharc.h"
#include "synth/w2_osc.h"

#include <array>
#include <cstdint>
#include <iterator>

namespace nordvst::synth::w2 {

// The oscillator words of channel 0 a wave edit writes, over the boot's.
struct OscWords {
    Oscillator::Routine routine = Oscillator::Routine::Saw;   // DM(0xC1B0A): the boot's 0x12142D
    OscRecord record;                                         // DM(0xC1D8A..0xC1DBB)
    std::uint32_t width = 0xFFFFFFFFu;                        // DM(0xC1D46)
    float multiple[3] = {1.0f, 2.0f, 0.5f};                   // DM(0xC1D32..0xC1D34)
    bool keyReset[4][2] = {};                                 // DM(0xC20AA + 4 slot + lane)
    std::uint32_t keyOffset[4] = {};                          // DM(0xC212A + slot)
    float fm[12] = {};                                        // DM(0xC1D35..0xC1D40)
    std::array<float, 387> fmRows{};                          // DM(0xE2336..0xE24B8)
    bool pitchKeyOffset = true;   // DM(0xC1B42/43): the boot's -0; +0 drops it (w2::Pitch::setKeyOffset)
    int table = -1;   // the wave table record the edit uploads (0x1241F5's), w2::WaveTableImage's index

    // Takes one word; false when `address` is none of these, or the routine word names no ported routine.
    bool set(std::uint32_t address, std::uint32_t word) {
        using R = Oscillator::Routine;
        struct Entry {
            std::uint32_t address;
            R routine;
        };
        static constexpr Entry kRoutines[] = {
            {0x12142Du, R::Saw},              {0x120B1Du, R::Sine},
            {0x120FB5u, R::Triangle},         {0x1216B0u, R::Pulse},
            {0x1249A2u, R::Silent},           {0x121105u, R::Parabolic},
            {0x1214CFu, R::SawPair},          {0x1215CCu, R::ShapedPulse},
            {0x122B5Eu, R::SqueezedSine},     {0x121E16u, R::WindowedSine},
            {0x121F96u, R::WindowedTriangle}, {0x1222EBu, R::SyncSaw},
            {0x122515u, R::SyncPulse},        {0x123277u, R::SyncPulseSaw},
            {0x123535u, R::SyncPulsePairSaw}, {0x1238A2u, R::SyncPulseFade},
            {0x1227D8u, R::PoleSine},         {0x122998u, R::PoleSineDouble},
            {0x122CE0u, R::WarpedSine},       {0x122E82u, R::HalfWarpedSine},
            {0x123036u, R::BumpedWarpedSine}, {0x120BF8u, R::FoldedSine},
            {0x120D87u, R::ClippedSine},      {0x121290u, R::ParabolaSum},
            {0x121CD0u, R::GatedSine},        {0x121AEFu, R::WhiteNoise},
            {0x121B47u, R::PinkNoise},        {0x12176Bu, R::SawTrio},
            {0x121884u, R::SawEnsemble},      {0x1219B4u, R::SquareEnsemble},
            {0x12406Fu, R::WaveTable},        {0x1241F5u, R::TableEnsemble},
            {0x121C68u, R::SmoothNoise},      {0x123B22u, R::Fm},
            {0x123DF8u, R::FmChain},
        };
        const float f = fx::sharc::f(word);
        if (address == 0xC1B0Au) {   // the routine under a count byte (w2_routine.h)
            for (const Entry& e : kRoutines)
                if (e.address == (word & 0xFFFFFFu)) return routine = e.routine, true;
            return false;
        }
        if (address == 0xC1D46u) return width = word, true;
        if (address >= 0xC1D32u && address <= 0xC1D34u) return multiple[address - 0xC1D32u] = f, true;
        if (address >= 0xC1D8Au && address <= 0xC1D99u)
            return record.ratio[(address - 0xC1D8Au) / 2][(address - 0xC1D8Au) % 2] = f, true;
        if (address >= 0xC1D9Au && address <= 0xC1DB9u) {
            const std::uint32_t k = address - 0xC1D9Au;   // 4 words an oscillator: direct, then cross, by lane
            (k % 4 < 2 ? record.direct : record.cross)[k / 4][k % 2] = f;
            return true;
        }
        if (address == 0xC1DBAu || address == 0xC1DBBu) return record.out[address - 0xC1DBAu] = f, true;
        if (address >= 0xC20AAu && address <= 0xC20B7u && (address - 0xC20AAu) % 4 < 2)
            return keyReset[(address - 0xC20AAu) / 4][(address - 0xC20AAu) % 4] = word != 0, true;
        if (address >= 0xC212Au && address <= 0xC212Du) return keyOffset[address - 0xC212Au] = word, true;
        if (address >= 0xC1D35u && address <= 0xC1D40u) return fm[address - 0xC1D35u] = f, true;
        if (address >= 0xE2336u && address <= 0xE24B8u) return fmRows[address - 0xE2336u] = f, true;
        // only the two words seen: the boot's -0, the FM edits' +0 (ticket 96)
        if ((address == 0xC1B42u || address == 0xC1B43u) && (word == 0u || word == 0x80000000u))
            return pitchKeyOffset = word != 0u, true;
        return false;
    }

    void applyTo(Oscillator& osc) const {
        osc.setRoutine(routine);
        osc.set(record);
        osc.setWidth(width);
        for (int o = 0; o < 3; ++o) osc.setMultiple(o, multiple[o]);
        for (int j = 0; j < 4; ++j) {
            for (int l = 0; l < 2; ++l) osc.setKeyReset(j, l, keyReset[j][l]);
            osc.setKeyOffset(j, keyOffset[j]);
        }
        if (routine == Oscillator::Routine::Fm || routine == Oscillator::Routine::FmChain) {
            osc.setFmWords(fm);
            osc.setFmRows(fmRows);   // 387 words: only where a routine reads them
        }
    }
};

struct OscWord {
    std::uint32_t address, word;
};
// Wave w's words: kBank0Words[kBank0First[w] .. kBank0First[w + 1]).
// clang-format off
inline constexpr OscWord kBank0Words[390] = {
    /*  0 */ {0xC1B0Au, 0x85120B1Du}, {0xC20AAu, 0x00000001u}, {0xC20ABu, 0x00000001u},
    /*  1 */ {0xC1B0Au, 0x85120FB5u},
    /*  2 */ {0xC1B0Au, 0x8512142Du},
    /*  3 */ {0xC1B0Au, 0x861216B0u}, {0xC1D46u, 0x40000000u}, {0xC1DBAu, 0x3E333333u}, {0xC1DBBu, 0x3E333333u},
    /*  4 */ {0xC1B0Au, 0x851216B0u}, {0xC1D46u, 0x2AAAAAC0u}, {0xC1DBAu, 0x3E4CCCCDu}, {0xC1DBBu, 0x3E4CCCCDu},
    /*  5 */ {0xC1B0Au, 0x861216B0u}, {0xC1D46u, 0x0CCCCCD0u},
    /*  6 */ {0xC1B0Au, 0x851249A2u},
    /*  7 */ {0xC1B0Au, 0x87121105u},
    /*  8 */ {0xC1B0Au, 0x851214CFu},
    /*  9 */ {0xC1B0Au, 0x851215CCu},
    /* 10 */ {0xC1B0Au, 0x85122B5Eu},
    /* 11 */ {0xC1B0Au, 0x851249A2u},
    /* 12 */ {0xC1B0Au, 0x861249A2u},
    /* 13 */ {0xC1B0Au, 0x8712176Bu}, {0xC1D32u, 0x3F800000u}, {0xC1D33u, 0x40000000u}, {0xC1D34u, 0x3DCCCCCDu},
             {0xC1D8Cu, 0x3F811D26u}, {0xC1D8Du, 0x3F7DCAA0u}, {0xC1D8Eu, 0x3F811D26u}, {0xC1D8Fu, 0x3F7DCAA0u},
             {0xC1D9Eu, 0x3F59999Au}, {0xC1DA0u, 0x3F59999Au}, {0xC1DA2u, 0x00000000u}, {0xC1DA3u, 0x00000000u},
             {0xC1DA4u, 0x00000000u}, {0xC1DA5u, 0x00000000u}, {0xC1DBAu, 0x3E3504F3u}, {0xC1DBBu, 0x3E3504F3u},
    /* 14 */ {0xC1B0Au, 0x8812176Bu}, {0xC1D32u, 0x3F800000u}, {0xC1D33u, 0x40000000u}, {0xC1D34u, 0x3F000000u},
             {0xC1D8Cu, 0x3F811D26u}, {0xC1D8Du, 0x3F7DCAA0u}, {0xC1D8Eu, 0x3F811D26u}, {0xC1D8Fu, 0x3F7DCAA0u},
             {0xC1D9Au, 0x3F666666u}, {0xC1D9Cu, 0x3F666666u}, {0xC1D9Eu, 0x3F59999Au}, {0xC1DA0u, 0x3F59999Au},
             {0xC1DA2u, 0x00000000u}, {0xC1DA3u, 0x3F800000u}, {0xC1DA4u, 0x00000000u}, {0xC1DA5u, 0x3F800000u},
             {0xC1DBAu, 0x3E13CD3Au}, {0xC1DBBu, 0x3E13CD3Au},
    /* 15 */ {0xC1B0Au, 0x8912176Bu}, {0xC1D32u, 0x3F800000u}, {0xC1D33u, 0x3FC00000u}, {0xC1D34u, 0x3DCCCCCDu},
             {0xC1D8Cu, 0x3F811D26u}, {0xC1D8Du, 0x3F7DCAA0u}, {0xC1D8Eu, 0x3F811D26u}, {0xC1D8Fu, 0x3F7DCAA0u},
             {0xC1D9Eu, 0x3F59999Au}, {0xC1DA0u, 0x3F59999Au}, {0xC1DA2u, 0x00000000u}, {0xC1DA3u, 0x00000000u},
             {0xC1DA4u, 0x00000000u}, {0xC1DA5u, 0x00000000u}, {0xC1DBAu, 0x3E3504F3u}, {0xC1DBBu, 0x3E3504F3u},
    /* 16 */ {0xC1B0Au, 0x8A12176Bu}, {0xC1D32u, 0x3F800000u}, {0xC1D33u, 0x40400000u}, {0xC1D34u, 0x3DCCCCCDu},
             {0xC1D8Cu, 0x3F811D26u}, {0xC1D8Du, 0x3F7DCAA0u}, {0xC1D8Eu, 0x3F811D26u}, {0xC1D8Fu, 0x3F7DCAA0u},
             {0xC1D9Eu, 0x3F59999Au}, {0xC1DA0u, 0x3F59999Au}, {0xC1DA2u, 0x00000000u}, {0xC1DA3u, 0x00000000u},
             {0xC1DA4u, 0x00000000u}, {0xC1DA5u, 0x00000000u}, {0xC1DBAu, 0x3E3504F3u}, {0xC1DBBu, 0x3E3504F3u},
    /* 17 */ {0xC1B0Au, 0x8B12176Bu}, {0xC1D32u, 0x3F800000u}, {0xC1D33u, 0x40400000u}, {0xC1D34u, 0x3F000000u},
             {0xC1D8Cu, 0x3F811D26u}, {0xC1D8Du, 0x3F7DCAA0u}, {0xC1D8Eu, 0x3F811D26u}, {0xC1D8Fu, 0x3F7DCAA0u},
             {0xC1D9Au, 0x3F666666u}, {0xC1D9Cu, 0x3F666666u}, {0xC1D9Eu, 0x3F59999Au}, {0xC1DA0u, 0x3F59999Au},
             {0xC1DA2u, 0x00000000u}, {0xC1DA3u, 0x3F800000u}, {0xC1DA4u, 0x00000000u}, {0xC1DA5u, 0x3F800000u},
             {0xC1DBAu, 0x3E13CD3Au}, {0xC1DBBu, 0x3E13CD3Au},
    /* 18 */ {0xC1B0Au, 0x8C121884u}, {0xC1D8Au, 0x3F7F42FFu}, {0xC1D8Bu, 0x3F805EC6u}, {0xC1D8Cu, 0x3F811D26u},
             {0xC1D8Du, 0x3F7DCAA0u}, {0xC1D8Eu, 0x3F7C546Cu}, {0xC1D8Fu, 0x3F81DC8Eu}, {0xC1D90u, 0x3F829D35u},
             {0xC1D91u, 0x3F7AE060u}, {0xC1D92u, 0x3F796E78u}, {0xC1D93u, 0x3F835EE8u}, {0xC1D94u, 0x3F8421BAu},
             {0xC1D95u, 0x3F77FEB2u}, {0xC1D96u, 0x3F76910Au}, {0xC1D97u, 0x3F84E5ADu}, {0xC1D98u, 0x3F85AAC3u},
             {0xC1D99u, 0x3F75257Du}, {0xC1D9Au, 0x3F3504F3u}, {0xC1D9Bu, 0x3F3504F3u}, {0xC1D9Cu, 0x3F3504F3u},
             {0xC1D9Du, 0x3F3504F3u}, {0xC1D9Eu, 0x3F3504F3u}, {0xC1D9Fu, 0x3F3504F3u}, {0xC1DA0u, 0x3F3504F3u},
             {0xC1DA1u, 0x3F3504F3u}, {0xC1DA2u, 0x3F3504F3u}, {0xC1DA3u, 0x3F3504F3u}, {0xC1DA4u, 0x3F3504F3u},
             {0xC1DA5u, 0x3F3504F3u}, {0xC1DA6u, 0x3F3504F3u}, {0xC1DA7u, 0x3F3504F3u}, {0xC1DA8u, 0x3F3504F3u},
             {0xC1DA9u, 0x3F3504F3u}, {0xC1DAAu, 0x3F3504F3u}, {0xC1DABu, 0x3F3504F3u}, {0xC1DACu, 0x3F3504F3u},
             {0xC1DADu, 0x3F3504F3u}, {0xC1DAEu, 0x3F3504F3u}, {0xC1DAFu, 0x3F3504F3u}, {0xC1DB0u, 0x3F3504F3u},
             {0xC1DB1u, 0x3F3504F3u}, {0xC1DB2u, 0x3F3504F3u}, {0xC1DB3u, 0x3F3504F3u}, {0xC1DB4u, 0x3F3504F3u},
             {0xC1DB5u, 0x3F3504F3u}, {0xC1DB6u, 0x3F3504F3u}, {0xC1DB7u, 0x3F3504F3u}, {0xC1DB8u, 0x3F3504F3u},
             {0xC1DB9u, 0x3F3504F3u}, {0xC1DBAu, 0x3DB504F3u}, {0xC1DBBu, 0x3DB504F3u},
    /* 19 */ {0xC1B0Au, 0x8D121E16u},
    /* 20 */ {0xC1B0Au, 0x8E121F96u},
    /* 21 */ {0xC1B0Au, 0x8F1222EBu},
    /* 22 */ {0xC1B0Au, 0x90122515u}, {0xC1D46u, 0x40000000u}, {0xC1DBAu, 0x3E333333u}, {0xC1DBBu, 0x3E333333u},
    /* 23 */ {0xC1B0Au, 0x91122515u}, {0xC1D46u, 0x55555580u}, {0xC1DBAu, 0x3E4CCCCDu}, {0xC1DBBu, 0x3E4CCCCDu},
    /* 24 */ {0xC1B0Au, 0x92122515u}, {0xC1D46u, 0x73333300u},
    /* 25 */ {0xC1B0Au, 0x93123277u},
    /* 26 */ {0xC1B0Au, 0x94123535u},
    /* 27 */ {0xC1B0Au, 0x951238A2u},
    /* 28 */ {0xC1B0Au, 0x961227D8u},
    /* 29 */ {0xC1B0Au, 0x97122998u},
    /* 30 */ {0xC1B0Au, 0x98122CE0u},
    /* 31 */ {0xC1B0Au, 0x99122E82u},
    /* 32 */ {0xC1B0Au, 0x9A1249A2u},
    /* 33 */ {0xC1B0Au, 0x9B123036u},
    /* 34 */ {0xC1B0Au, 0x9C120BF8u},
    /* 35 */ {0xC1B0Au, 0x9D120D87u},
    /* 36 */ {0xC1B0Au, 0x9E121290u},
    /* 37 */ {0xC1B0Au, 0x9F121CD0u},
    /* 38 */ {0xC1B0Au, 0xA0121AEFu},
    /* 39 */ {0xC1B0Au, 0xA1121B47u},
    /* 40 */ {0xC1B0Au, 0xA21219B4u}, {0xC1D8Au, 0x3F7F42FFu}, {0xC1D8Bu, 0x3F805EC6u}, {0xC1D8Cu, 0x3F811D26u},
             {0xC1D8Du, 0x3F7DCAA0u}, {0xC1D8Eu, 0x3F7C546Cu}, {0xC1D8Fu, 0x3F81DC8Eu}, {0xC1D90u, 0x3F829D35u},
             {0xC1D91u, 0x3F7AE060u}, {0xC1D92u, 0x3F796E78u}, {0xC1D93u, 0x3F835EE8u}, {0xC1D94u, 0x3F8421BAu},
             {0xC1D95u, 0x3F77FEB2u}, {0xC1D96u, 0x3F76910Au}, {0xC1D97u, 0x3F84E5ADu}, {0xC1D98u, 0x3F85AAC3u},
             {0xC1D99u, 0x3F75257Du}, {0xC1D9Au, 0x3F3504F3u}, {0xC1D9Bu, 0x3F3504F3u}, {0xC1D9Cu, 0x3F3504F3u},
             {0xC1D9Du, 0x3F3504F3u}, {0xC1D9Eu, 0x3F3504F3u}, {0xC1D9Fu, 0x3F3504F3u}, {0xC1DA0u, 0x3F3504F3u},
             {0xC1DA1u, 0x3F3504F3u}, {0xC1DA2u, 0x3F3504F3u}, {0xC1DA3u, 0x3F3504F3u}, {0xC1DA4u, 0x3F3504F3u},
             {0xC1DA5u, 0x3F3504F3u}, {0xC1DA6u, 0x3F3504F3u}, {0xC1DA7u, 0x3F3504F3u}, {0xC1DA8u, 0x3F3504F3u},
             {0xC1DA9u, 0x3F3504F3u}, {0xC1DAAu, 0x3F3504F3u}, {0xC1DABu, 0x3F3504F3u}, {0xC1DACu, 0x3F3504F3u},
             {0xC1DADu, 0x3F3504F3u}, {0xC1DAEu, 0x3F3504F3u}, {0xC1DAFu, 0x3F3504F3u}, {0xC1DB0u, 0x3F3504F3u},
             {0xC1DB1u, 0x3F3504F3u}, {0xC1DB2u, 0x3F3504F3u}, {0xC1DB3u, 0x3F3504F3u}, {0xC1DB4u, 0x3F3504F3u},
             {0xC1DB5u, 0x3F3504F3u}, {0xC1DB6u, 0x3F3504F3u}, {0xC1DB7u, 0x3F3504F3u}, {0xC1DB8u, 0x3F3504F3u},
             {0xC1DB9u, 0x3F3504F3u}, {0xC1DBAu, 0x3D877664u}, {0xC1DBBu, 0x3D877664u},
    /* 41 */ {0xC1B0Au, 0x861241F5u}, {0xC1D8Au, 0x3F7F42FFu}, {0xC1D8Bu, 0x3F805EC6u}, {0xC1D8Cu, 0x3F811D26u},
             {0xC1D8Du, 0x3F7DCAA0u}, {0xC1D8Eu, 0x3F7C546Cu}, {0xC1D8Fu, 0x3F81DC8Eu}, {0xC1D90u, 0x3F829D35u},
             {0xC1D91u, 0x3F7AE060u}, {0xC1D92u, 0x3F796E78u}, {0xC1D93u, 0x3F835EE8u}, {0xC1D94u, 0x3F8421BAu},
             {0xC1D95u, 0x3F77FEB2u}, {0xC1D96u, 0x3F76910Au}, {0xC1D97u, 0x3F84E5ADu}, {0xC1D98u, 0x3F85AAC3u},
             {0xC1D99u, 0x3F75257Du}, {0xC1D9Au, 0x3F3504F3u}, {0xC1D9Bu, 0x3F3504F3u}, {0xC1D9Cu, 0x3F3504F3u},
             {0xC1D9Du, 0x3F3504F3u}, {0xC1D9Eu, 0x3F3504F3u}, {0xC1D9Fu, 0x3F3504F3u}, {0xC1DA0u, 0x3F3504F3u},
             {0xC1DA1u, 0x3F3504F3u}, {0xC1DA2u, 0x3F3504F3u}, {0xC1DA3u, 0x3F3504F3u}, {0xC1DA4u, 0x3F3504F3u},
             {0xC1DA5u, 0x3F3504F3u}, {0xC1DA6u, 0x3F3504F3u}, {0xC1DA7u, 0x3F3504F3u}, {0xC1DA8u, 0x3F3504F3u},
             {0xC1DA9u, 0x3F3504F3u}, {0xC1DAAu, 0x3F3504F3u}, {0xC1DABu, 0x3F3504F3u}, {0xC1DACu, 0x3F3504F3u},
             {0xC1DADu, 0x3F3504F3u}, {0xC1DAEu, 0x3F3504F3u}, {0xC1DAFu, 0x3F3504F3u}, {0xC1DB0u, 0x3F3504F3u},
             {0xC1DB1u, 0x3F3504F3u}, {0xC1DB2u, 0x3F3504F3u}, {0xC1DB3u, 0x3F3504F3u}, {0xC1DB4u, 0x3F3504F3u},
             {0xC1DB5u, 0x3F3504F3u}, {0xC1DB6u, 0x3F3504F3u}, {0xC1DB7u, 0x3F3504F3u}, {0xC1DB8u, 0x3F3504F3u},
             {0xC1DB9u, 0x3F3504F3u}, {0xC1DBAu, 0x3E000000u}, {0xC1DBBu, 0x3E000000u},
    /* 42 */ {0xC1B0Au, 0x861241F5u}, {0xC1D8Au, 0x3F7F42FFu}, {0xC1D8Bu, 0x3F805EC6u}, {0xC1D8Cu, 0x3F811D26u},
             {0xC1D8Du, 0x3F7DCAA0u}, {0xC1D8Eu, 0x3F7C546Cu}, {0xC1D8Fu, 0x3F81DC8Eu}, {0xC1D90u, 0x3F829D35u},
             {0xC1D91u, 0x3F7AE060u}, {0xC1D92u, 0x3F796E78u}, {0xC1D93u, 0x3F835EE8u}, {0xC1D94u, 0x3F8421BAu},
             {0xC1D95u, 0x3F77FEB2u}, {0xC1D96u, 0x3F76910Au}, {0xC1D97u, 0x3F84E5ADu}, {0xC1D98u, 0x3F85AAC3u},
             {0xC1D99u, 0x3F75257Du}, {0xC1D9Au, 0x3F3504F3u}, {0xC1D9Bu, 0x3F3504F3u}, {0xC1D9Cu, 0x3F3504F3u},
             {0xC1D9Du, 0x3F3504F3u}, {0xC1D9Eu, 0x3F3504F3u}, {0xC1D9Fu, 0x3F3504F3u}, {0xC1DA0u, 0x3F3504F3u},
             {0xC1DA1u, 0x3F3504F3u}, {0xC1DA2u, 0x3F3504F3u}, {0xC1DA3u, 0x3F3504F3u}, {0xC1DA4u, 0x3F3504F3u},
             {0xC1DA5u, 0x3F3504F3u}, {0xC1DA6u, 0x3F3504F3u}, {0xC1DA7u, 0x3F3504F3u}, {0xC1DA8u, 0x3F3504F3u},
             {0xC1DA9u, 0x3F3504F3u}, {0xC1DAAu, 0x3F3504F3u}, {0xC1DABu, 0x3F3504F3u}, {0xC1DACu, 0x3F3504F3u},
             {0xC1DADu, 0x3F3504F3u}, {0xC1DAEu, 0x3F3504F3u}, {0xC1DAFu, 0x3F3504F3u}, {0xC1DB0u, 0x3F3504F3u},
             {0xC1DB1u, 0x3F3504F3u}, {0xC1DB2u, 0x3F3504F3u}, {0xC1DB3u, 0x3F3504F3u}, {0xC1DB4u, 0x3F3504F3u},
             {0xC1DB5u, 0x3F3504F3u}, {0xC1DB6u, 0x3F3504F3u}, {0xC1DB7u, 0x3F3504F3u}, {0xC1DB8u, 0x3F3504F3u},
             {0xC1DB9u, 0x3F3504F3u}, {0xC1DBAu, 0x3E000000u}, {0xC1DBBu, 0x3E000000u},
    /* 43 */ {0xC1B0Au, 0x86121C68u},
    /* 44 */ {0xC1B0Au, 0x861241F5u}, {0xC1D8Au, 0x3F7F42FFu}, {0xC1D8Bu, 0x3F805EC6u}, {0xC1D8Cu, 0x3F811D26u},
             {0xC1D8Du, 0x3F7DCAA0u}, {0xC1D8Eu, 0x3F7C546Cu}, {0xC1D8Fu, 0x3F81DC8Eu}, {0xC1D90u, 0x3F829D35u},
             {0xC1D91u, 0x3F7AE060u}, {0xC1D92u, 0x3F796E78u}, {0xC1D93u, 0x3F835EE8u}, {0xC1D94u, 0x3F8421BAu},
             {0xC1D95u, 0x3F77FEB2u}, {0xC1D96u, 0x3F76910Au}, {0xC1D97u, 0x3F84E5ADu}, {0xC1D98u, 0x3F85AAC3u},
             {0xC1D99u, 0x3F75257Du}, {0xC1D9Au, 0x3F3504F3u}, {0xC1D9Bu, 0x3F3504F3u}, {0xC1D9Cu, 0x3F3504F3u},
             {0xC1D9Du, 0x3F3504F3u}, {0xC1D9Eu, 0x3F3504F3u}, {0xC1D9Fu, 0x3F3504F3u}, {0xC1DA0u, 0x3F3504F3u},
             {0xC1DA1u, 0x3F3504F3u}, {0xC1DA2u, 0x3F3504F3u}, {0xC1DA3u, 0x3F3504F3u}, {0xC1DA4u, 0x3F3504F3u},
             {0xC1DA5u, 0x3F3504F3u}, {0xC1DA6u, 0x3F3504F3u}, {0xC1DA7u, 0x3F3504F3u}, {0xC1DA8u, 0x3F3504F3u},
             {0xC1DA9u, 0x3F3504F3u}, {0xC1DAAu, 0x3F3504F3u}, {0xC1DABu, 0x3F3504F3u}, {0xC1DACu, 0x3F3504F3u},
             {0xC1DADu, 0x3F3504F3u}, {0xC1DAEu, 0x3F3504F3u}, {0xC1DAFu, 0x3F3504F3u}, {0xC1DB0u, 0x3F3504F3u},
             {0xC1DB1u, 0x3F3504F3u}, {0xC1DB2u, 0x3F3504F3u}, {0xC1DB3u, 0x3F3504F3u}, {0xC1DB4u, 0x3F3504F3u},
             {0xC1DB5u, 0x3F3504F3u}, {0xC1DB6u, 0x3F3504F3u}, {0xC1DB7u, 0x3F3504F3u}, {0xC1DB8u, 0x3F3504F3u},
             {0xC1DB9u, 0x3F3504F3u}, {0xC1DBAu, 0x3E000000u}, {0xC1DBBu, 0x3E000000u},
};
inline constexpr int kBank0First[46] = {0, 3, 4, 5, 9, 13, 15, 16, 17, 18, 19, 20, 21, 22, 38, 56, 72, 88, 106, 157, 158, 159, 160, 164, 168, 170, 171, 172, 173, 174, 175, 176, 177, 178, 179, 180, 181, 182, 183, 184, 185, 236, 287, 338, 339, 390};
// clang-format on
inline constexpr int kBank0Waves = int(std::size(kBank0First)) - 1;   // the waves with their words, 0..44

// The wave table record a bank 0 wave's edit uploads, -1 for none (ARM run, ticket 94).
inline int bank0Table(int wave) { return wave == 41 ? 8 : wave == 42 ? 24 : wave == 44 ? 25 : -1; }

// Bank 0 wave `wave`'s words over the boot's into `out`; false past the waves with their words.
inline bool bank0Wave(int wave, OscWords& out) {
    if (wave < 0 || wave >= kBank0Waves) return false;
    out = {};
    for (int i = kBank0First[wave]; i < kBank0First[wave + 1]; ++i)
        if (!out.set(kBank0Words[i].address, kBank0Words[i].word)) return false;
    out.table = bank0Table(wave);
    return true;
}

}  // namespace nordvst::synth::w2
