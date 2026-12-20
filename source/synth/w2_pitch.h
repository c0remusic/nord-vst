// Wave 2 voice core: the oscillator pitch of channel 0 (wave2-port ticket 17), ported from the
// SHARC listing of image 1 core 1 and held to the oracle's goldens
// (docs/research/data/wave2/pitch.json, tools/wave2/w2_pitch.py; wave2-firmware.md 2.2.13).
//
// - Smoothing (0x12570C..0x125790, before the pitch block in the same pass): the ARM's fixed-point
//   words DM(0xC1CEA + k) go into DM(0xC1B0C + k) as y = y * 0x7F600000 + x * 0x00A00000, each a
//   signed fractional multiply (SSF: the product's high word, truncated), the sum an integer add.
//   Used here: k = 0, the tune word (CC 36 / 37), and k = 4, the third envelope's pitch depth
//   (CC 44 = 96 writes 0x30000000). Both start at 0.
// - The pitch block (0x1257A6..0x1257FC, PEx; it runs before the envelope steps, so it reads the
//   third envelope's output of the previous pass): sum = tune + key + 2 * SSF(depth,
//   FIX(output, 30)), clipped to +-DM(0xC19EC) = 0x58000000; a semitone is 0x01000000. The key
//   term DM(0xC2A22) is (note - 60) << 24 plus 0x00024DFE, channel 0's boot pitch offset
//   DM(0xC16B4) (ticket 86; each channel has its own), written at the key on. Three more terms are 0 in every capture and are not
//   modelled: 2 * SSF(DM(0xC1B0E) + DM(0xC2A24), DM(0xC2284)) and SSF(DM(0xC226E), DM(0xC17BA)).
// - The increment DM(0xC23A5): the table DM(0xC07B9 + i), i = sum >> 23 (sign extended, half
//   semitones), interpolated by the low 23 bits: t[i] + (t[i + 1] - t[i]) * frac in the 40-bit
//   register, then stored. The table is the image's (354 words, not a formula: 5 of 354 equal
//   f32(t0 * 2^(i / 24))); its last word is 1.
#pragma once

#include "fx/sharc.h"
#include "synth/adr.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace nordvst::synth::w2 {

inline constexpr std::uint32_t kPitchTableBits[354] = {  // DM(0xC0709..0xC086A), index -176..177
    0x381cc878u, 0x38215ad9u, 0x3826182du, 0x382af5b7u, 0x382ffe34u, 0x38351c2cu, 0x383a6fd2u, 0x383fe3b0u,
    0x38458280u, 0x384b4c44u, 0x385140fau, 0x38576b61u, 0x385db5feu, 0x3864364au, 0x386ae18au, 0x3871c27au,
    0x3878d91au, 0x388012b4u, 0x3883d3b4u, 0x3887af8cu, 0x388bab9au, 0x388fc280u, 0x3893f99cu, 0x389850efu,
    0x389cc878u, 0x38a16037u, 0x38a6182du, 0x38aaf5b7u, 0x38aff8d6u, 0x38b5218au, 0x38ba6fd2u, 0x38bfe3b0u,
    0x38c587dfu, 0x38cb51a2u, 0x38d14659u, 0x38d76602u, 0x38ddb5feu, 0x38e4364au, 0x38eae6e9u, 0x38f1c7d8u,
    0x38f8de78u, 0x390012b4u, 0x3903d3b4u, 0x3907b23bu, 0x390bab9au, 0x390fc280u, 0x3913f99cu, 0x39184e3fu,
    0x391cc5c8u, 0x39215d88u, 0x3926182du, 0x392af5b7u, 0x392ff8d6u, 0x3935218au, 0x393a6fd2u, 0x393fe65fu,
    0x3945852fu, 0x394b4ef3u, 0x395143a9u, 0x39576602u, 0x395db5feu, 0x3964364au, 0x396ae439u, 0x3971c7d8u,
    0x3978dbc9u, 0x3980140cu, 0x3983d50cu, 0x3987b0e3u, 0x398bab9au, 0x398fc280u, 0x3993f99cu, 0x39984f97u,
    0x399cc5c8u, 0x39a15d88u, 0x39a6182du, 0x39aaf70fu, 0x39aff8d6u, 0x39b5218au, 0x39ba6fd2u, 0x39bfe65fu,
    0x39c5852fu, 0x39cb4ef3u, 0x39d14501u, 0x39d76602u, 0x39ddb5feu, 0x39e434f3u, 0x39eae591u, 0x39f1c7d8u,
    0x39f8dd21u, 0x3a00140cu, 0x3a03d460u, 0x3a07b18fu, 0x3a0bab9au, 0x3a0fc32cu, 0x3a13f99cu, 0x3a184f97u,
    0x3a1cc5c8u, 0x3a215e34u, 0x3a2618d8u, 0x3a2af663u, 0x3a2ff8d6u, 0x3a3520deu, 0x3a3a6fd2u, 0x3a3fe65fu,
    0x3a4585dbu, 0x3a4b4f9fu, 0x3a514455u, 0x3a5766aeu, 0x3a5db5feu, 0x3a64359fu, 0x3a6ae4e5u, 0x3a71c72du,
    0x3a78dd21u, 0x3a8013b6u, 0x3a83d4b6u, 0x3a87b18fu, 0x3a8bab44u, 0x3a8fc32cu, 0x3a93f99cu, 0x3a984f97u,
    0x3a9cc61eu, 0x3aa15e34u, 0x3aa61883u, 0x3aaaf663u, 0x3aaff92cu, 0x3ab52134u, 0x3aba6fd2u, 0x3abfe65fu,
    0x3ac585dbu, 0x3acb4f9fu, 0x3ad144abu, 0x3ad76658u, 0x3addb654u, 0x3ae43549u, 0x3aeae53bu, 0x3af1c72du,
    0x3af8dccbu, 0x3b0013e1u, 0x3b03d48bu, 0x3b07b18fu, 0x3b0bab6fu, 0x3b0fc32cu, 0x3b13f99cu, 0x3b184f97u,
    0x3b1cc61eu, 0x3b215e34u, 0x3b2618adu, 0x3b2af68eu, 0x3b2ff901u, 0x3b352109u, 0x3b3a6fd2u, 0x3b3fe65fu,
    0x3b4585dbu, 0x3b4b4f74u, 0x3b5144abu, 0x3b576658u, 0x3b5db629u, 0x3b643549u, 0x3b6ae53bu, 0x3b71c72du,
    0x3b78dcf6u, 0x3b8013e1u, 0x3b83d4a0u, 0x3b87b18fu, 0x3b8bab6fu, 0x3b8fc32cu, 0x3b93f987u, 0x3b984f97u,
    0x3b9cc61eu, 0x3ba15e1eu, 0x3ba61898u, 0x3baaf68eu, 0x3baff901u, 0x3bb52109u, 0x3bba6fbdu, 0x3bbfe649u,
    0x3bc585c6u, 0x3bcb4f74u, 0x3bd14496u, 0x3bd7666eu, 0x3bddb629u, 0x3be4355eu, 0x3beae53bu, 0x3bf1c742u,
    0x3bf8dce0u, 0x3c0013e1u, 0x3c03d4a0u, 0x3c07b184u, 0x3c0bab6fu, 0x3c0fc321u, 0x3c13f991u, 0x3c184f8cu,
    0x3c1cc61eu, 0x3c215e1eu, 0x3c261898u, 0x3c2af68eu, 0x3c2ff901u, 0x3c352109u, 0x3c3a6fc8u, 0x3c3fe649u,
    0x3c4585d0u, 0x3c4b4f7eu, 0x3c514496u, 0x3c576663u, 0x3c5db633u, 0x3c643553u, 0x3c6ae530u, 0x3c71c742u,
    0x3c78dcebu, 0x3c8013dcu, 0x3c83d4a0u, 0x3c87b18au, 0x3c8bab69u, 0x3c8fc321u, 0x3c93f98cu, 0x3c984f92u,
    0x3c9cc619u, 0x3ca15e1eu, 0x3ca61898u, 0x3caaf68eu, 0x3caff901u, 0x3cb52109u, 0x3cba6fc2u, 0x3cbfe649u,
    0x3cc585cbu, 0x3ccb4f7eu, 0x3cd1449bu, 0x3cd76663u, 0x3cddb633u, 0x3ce43553u, 0x3ceae536u, 0x3cf1c73du,
    0x3cf8dcebu, 0x3d0013deu, 0x3d03d4a0u, 0x3d07b187u, 0x3d0bab6cu, 0x3d0fc321u, 0x3d13f98cu, 0x3d184f8fu,
    0x3d1cc619u, 0x3d215e1eu, 0x3d26189bu, 0x3d2af68bu, 0x3d2ff901u, 0x3d35210cu, 0x3d3a6fc2u, 0x3d3fe649u,
    0x3d4585ceu, 0x3d4b4f7eu, 0x3d514498u, 0x3d576666u, 0x3d5db631u, 0x3d643556u, 0x3d6ae536u, 0x3d71c73fu,
    0x3d78dcebu, 0x3d8013ddu, 0x3d83d49fu, 0x3d87b188u, 0x3d8bab6bu, 0x3d8fc322u, 0x3d93f98cu, 0x3d984f90u,
    0x3d9cc61au, 0x3da15e1fu, 0x3da61899u, 0x3daaf68cu, 0x3daff901u, 0x3db5210au, 0x3dba6fc2u, 0x3dbfe64bu,
    0x3dc585ccu, 0x3dcb4f7du, 0x3dd1449au, 0x3dd76666u, 0x3dddb631u, 0x3de43555u, 0x3deae536u, 0x3df1c73fu,
    0x3df8dcebu, 0x3e0013ddu, 0x3e03d49fu, 0x3e07b188u, 0x3e0bab6bu, 0x3e0fc322u, 0x3e13f98cu, 0x3e184f90u,
    0x3e1cc61au, 0x3e215e1fu, 0x3e261899u, 0x3e2af68cu, 0x3e2ff902u, 0x3e35210bu, 0x3e3a6fc2u, 0x3e3fe64au,
    0x3e4585cdu, 0x3e4b4f7eu, 0x3e514499u, 0x3e576665u, 0x3e5db631u, 0x3e643555u, 0x3e6ae536u, 0x3e71c73fu,
    0x3e78dcebu, 0x3e8013ddu, 0x3e83d49fu, 0x3e87b188u, 0x3e8bab6bu, 0x3e8fc322u, 0x3e93f98cu, 0x3e984f90u,
    0x3e9cc61au, 0x3ea15e1fu, 0x3ea61899u, 0x3eaaf68cu, 0x3eaff902u, 0x3eb5210bu, 0x3eba6fc2u, 0x3ebfe64au,
    0x3ec585cdu, 0x3ecb4f7eu, 0x3ed14499u, 0x3ed76665u, 0x3eddb631u, 0x3ee43555u, 0x3eeae535u, 0x3ef1c73fu,
    0x3ef8dceau, 0x3f0013ddu, 0x3f03d49fu, 0x3f07b188u, 0x3f0bab6bu, 0x3f0fc322u, 0x3f13f98cu, 0x3f184f90u,
    0x3f1cc61au, 0x3f215e1fu, 0x3f26189au, 0x3f2af68cu, 0x3f2ff902u, 0x3f35210bu, 0x3f3a6fc2u, 0x3f3fe64au,
    0x3f4585cdu, 0x3f4b4f7eu, 0x3f514499u, 0x3f576665u, 0x3f5db631u, 0x3f643555u, 0x3f6ae536u, 0x3f71c73fu,
    0x3f78dcebu, 0x3f800000u,
};

class Pitch {
public:
    static constexpr std::int32_t kKeyOffset = 0x00024DFE;  // channel 0's, DM(0xC16B4): DM(0xC2A22) at note 60
    static constexpr std::int32_t kClip = 0x58000000;        // DM(0xC19EC)

    // The ARM's words: the tune DM(0xC1CEA) and the third envelope's pitch depth DM(0xC1CEE).
    void set(std::uint32_t tuneWord, std::uint32_t depthWord) {
        tuneTarget_ = std::int32_t(tuneWord), depthTarget_ = std::int32_t(depthWord);
    }
    // After the step of its pass, as the envelopes' key on.
    void noteOn(int note) { note_ = note, key_ = keyTerm(note, offset_); }
    // DM(0xC1B42) (and DM(0xC1B43), written alike): the boot's -0 keeps channel 0's offset in the
    // key term, the +0 every bank 1 (FM) edit writes drops it, from the pass it lands, key held or
    // not. VERIFIED (run, ticket 96: DM(0xC23A3) 0x00024DFE against 0 at note 60, before and after
    // the key on). How the word enters (as a product with the offset?) is not read: only these two
    // words are modelled.
    void setKeyOffset(bool on) { offset_ = on, key_ = keyTerm(note_, on); }
    // The key term DM(0xC2A22) of `note`.
    static std::int32_t keyTerm(int note, bool offset = true) {
        return std::int32_t(std::uint32_t(note - 60) << 24) + (offset ? kKeyOffset : 0);
    }

    // One pass: env3Out is the third envelope's output of the previous pass (EnvAmount::out()).
    float step(float env3Out) {
        tune_ = smooth(tune_, tuneTarget_);
        depth_ = smooth(depth_, depthTarget_);
        const std::int32_t env = std::int32_t(2u * std::uint32_t(ssf(depth_, fix30(env3Out))));
        sum_ = std::clamp(std::int32_t(std::uint32_t(tune_) + std::uint32_t(key_) + std::uint32_t(env)), -kClip, kClip);
        increment_ = incrementOf(sum_);
        return increment_;
    }

    // The increment of a sum within +-kClip (outside, the read leaves the table): the header's
    // table read.
    static float incrementOf(std::int32_t sum) {
        const int i = sum >> 23;
        const double frac = double((std::uint32_t(sum) & 0x7FFFFFu) << 8) * 0x1p-31;
        const double t0 = fx::sharc::f(kPitchTableBits[i + 176]), t1 = fx::sharc::f(kPitchTableBits[i + 177]);
        using adr_detail::round32;
        return adr_detail::storeF32(round32(t0 + round32(round32(t1 - t0) * frac)));
    }

    // The Stage 4 ANALOG voice's pitch as this increment (wave2-port ticket 87; ticket 84 gives the
    // W2 oscillator stage the voice's one pitch). The voice holds a key and offsets off it
    // (AnalogVoices: start's `shift` in semitones for OCTAVE SHIFT and the tune; GLIDE, VIBRATO and
    // the LFO in octaves; ENV TO PITCH in semitones); `semitones` is their sum. The block's sum is
    // keyTerm(note) + semitones x 0x01000000, clipped to +-kClip, and the increment is its table
    // read. VERIFIED (test w2_voice_pitch, against Pitch): with no offset it is step()'s increment
    // for the note, to the bit, on all 128 notes; with Pitch's settled tune and envelope sums, and
    // at the clip, Pitch's increment.
    // - ASSUMED: the offset rounds to the nearest word, ties to even. The firmware has no such
    //   step: its offsets are already words. No test pins it. EMPIRICAL (one-off probe, not kept):
    //   a word moves the increment about 1 step in 24.
    // - This sum saturates where the block's integer add wraps: they differ once
    //   |note - 60 + semitones| reaches 128. ASSUMED: the voice stays inside (not bounded here).
    // - The increment is the Wave 2's, a step per pass of 4 frames at 2F (VERIFIED,
    //   wave2-firmware.md 2.2.79), as the W2 stage runs it (AnalogVoices::processW2).
    // - Known gap, not closed: the Wave 2 adds a boot pitch offset per channel, DM(0xC16B4 + 2N)
    //   (docs/research/data/wave2/boot-core1-words.txt), -0.96 to +0.90 cent (ticket 86). Every
    //   voice gets channel 0's (kKeyOffset), as in Pitch.
    static float voiceIncrement(int note, double semitones) { return incrementOf(voiceSum(note, semitones)); }
    // That sum, DM(0xC23A3): the FM routines' key (w2::Oscillator::setPitchSum). `offset`: as
    // setKeyOffset, false under a bank 1 wave.
    static std::int32_t voiceSum(int note, double semitones, bool offset = true) {
        return std::int32_t(std::clamp(double(keyTerm(note, offset)) + std::nearbyint(semitones * 0x1p24), -double(kClip),
                                       double(kClip)));
    }

    std::int32_t sum() const { return sum_; }  // DM(0xC23A3)
    float increment() const { return increment_; }  // DM(0xC23A5)

    // The block's fixed-point operations, shared with its PEy half (Cutoff).
    static std::int32_t ssf(std::int32_t a, std::int32_t b) { return std::int32_t((std::int64_t(a) * b) >> 31); }
    static std::int32_t smooth(std::int32_t y, std::int32_t x) {
        return std::int32_t(std::uint32_t(ssf(y, 0x7F600000)) + std::uint32_t(ssf(x, 0x00A00000)));
    }
    // FIX F BY 30: the float times 2^30, rounded to nearest (even), saturated.
    static std::int32_t fix30(float x) {
        const double v = std::nearbyint(double(x) * 0x1p30);
        return std::int32_t(std::clamp(v, -2147483648.0, 2147483647.0));
    }

private:
    std::int32_t tuneTarget_ = 0, depthTarget_ = 0, tune_ = 0, depth_ = 0;
    std::int32_t key_ = kKeyOffset, sum_ = 0;
    int note_ = 60;  // the boot's key term is note 60's
    bool offset_ = true;
    float increment_ = 0;
};

// DM(0xC0B81..0xC0C26), the cutoff table the block's PEy half reads (I7 = 0xC0BD3 from pass 1),
// index -82..83, as the image leaves it (filter.json holds it as read); its last word is 0.
inline constexpr std::uint32_t kCutoffTableBits[166] = {
    0x38B87C88u, 0x38C3745Eu, 0x38CF12A2u, 0x38DB6210u, 0x38E872C5u, 0x38F644C0u, 0x3902740Eu, 0x390A367Au,
    0x39126C53u, 0x391B2306u, 0x39245A92u, 0x392E2313u, 0x39387C88u, 0x3943745Eu, 0x394F1551u, 0x395B64C0u,
    0x39687016u, 0x39764211u, 0x3982740Eu, 0x398A3522u, 0x39926DABu, 0x399B21AEu, 0x39A45BEAu, 0x39AE21BBu,
    0x39B87C88u, 0x39C3745Eu, 0x39CF13F9u, 0x39DB64C0u, 0x39E87016u, 0x39F64211u, 0x3A027362u, 0x3A0A3522u,
    0x3A126CFFu, 0x3A1B225Au, 0x3A245BEAu, 0x3A2E21BBu, 0x3A387C88u, 0x3A43750Au, 0x3A4F13F9u, 0x3A5B64C0u,
    0x3A687016u, 0x3A7642BCu, 0x3A8273B8u, 0x3A8A3578u, 0x3A926D55u, 0x3A9B225Au, 0x3AA45BEAu, 0x3AAE21BBu,
    0x3AB87C88u, 0x3AC3750Au, 0x3ACF144Fu, 0x3ADB646Au, 0x3AE8706Cu, 0x3AF642BCu, 0x3B0273B8u, 0x3B0A3578u,
    0x3B126D55u, 0x3B1B225Au, 0x3B245BEAu, 0x3B2E21E6u, 0x3B387CB3u, 0x3B43750Au, 0x3B4F144Fu, 0x3B5B64C0u,
    0x3B68706Cu, 0x3B7642BCu, 0x3B8273CDu, 0x3B8A35A3u, 0x3B926D95u, 0x3B9B229Bu, 0x3BA45C2Au, 0x3BAE223Cu,
    0x3BB87D09u, 0x3BC37575u, 0x3BCF14E6u, 0x3BDB6556u, 0x3BE8712Du, 0x3BF643A9u, 0x3C02744Eu, 0x3C0A3644u,
    0x3C126E4Cu, 0x3C1B237Cu, 0x3C245D37u, 0x3C2E2374u, 0x3C387E81u, 0x3C437738u, 0x3C4F1709u, 0x3C5B67DAu,
    0x3C687432u, 0x3C764744u, 0x3C82766Cu, 0x3C8A38C3u, 0x3C92714Cu, 0x3C9B2708u, 0x3CA46179u, 0x3CAE287Cu,
    0x3CB88480u, 0x3CC37E5Fu, 0x3CCF1F82u, 0x3CDB71EBu, 0x3CE8802Cu, 0x3CF65581u, 0x3D027EE5u, 0x3D0A42D7u,
    0x3D127D45u, 0x3D1B354Au, 0x3D24726Bu, 0x3D2E3CA6u, 0x3D389C79u, 0x3D439AE2u, 0x3D4F416Bu, 0x3D5B9A42u,
    0x3D68B027u, 0x3D768E92u, 0x3D82A0D6u, 0x3D8A6B37u, 0x3D92AD4Du, 0x3D9B6E6Cu, 0x3DA4B662u, 0x3DAE8D84u,
    0x3DB8FCACu, 0x3DC40D57u, 0x3DCFC99Du, 0x3DDC3C52u, 0x3DE97103u, 0x3DF7741Au, 0x3E032972u, 0x3E0B0DD4u,
    0x3E136EE5u, 0x3E1C54F0u, 0x3E25C8E8u, 0x3E2FD47Fu, 0x3E3A823Au, 0x3E45DD86u, 0x3E51F2E1u, 0x3E5ECFF1u,
    0x3E6C83B0u, 0x3E7B1EA2u, 0x3E855985u, 0x3E8DAA98u, 0x3E968DDAu, 0x3EA00FFCu, 0x3EAA3F49u, 0x3EB52BF7u,
    0x3EC0E882u, 0x3ECD8A21u, 0x3EDB295Au, 0x3EE9E2BCu, 0x3EF9D7CBu, 0x3F05981Au, 0x3F0F0DB2u, 0x3F19694Du,
    0x3F24CDD7u, 0x3F316673u, 0x3F3F6920u, 0x3F4F1A6Fu, 0x3F60D2ECu, 0x3F750714u, 0x3F8629BBu, 0x3F93C7E1u,
    0x3FA3F6EDu, 0x3FB79772u, 0x3FD00160u, 0x3FEF5FE9u, 0x3FFEB851u, 0x00000000u,
};

// The pitch block's PEy half (ticket 20): the filter's cutoff coefficient DM(0xC2C28) (and
// DM(0xC2C29), the same word), read by the filter 0x124D66 in the same pass.
// - Smoothing (the same loop as Pitch's, k = 1 and 5): the cutoff base DM(0xC1CEB) into
//   DM(0xC1B0D), from 0; the second envelope's depth DM(0xC1CEF) into DM(0xC1B11), which the image
//   leaves at 0x7F000000 for both (so it stays there).
// - sum = base + 0x00024DFE + 2 * SSF(depth, FIX(out2, 30)) by saturating adds, out2 the second
//   envelope's output of the previous pass (EnvAmount::out()); the key term DM(0xC2A23) does not
//   follow the note (it is 0 at pass 0 only, before the filter runs). Clipped to
//   +-DM(0xC19ED) = 0x52000000.
// - The word: the table at sum >> 24 (sign extended), interpolated by the low 24 bits in the
//   40-bit register, stored.
// Not modelled: the two terms that are 0 in every capture (PEy halves of Pitch's).
class Cutoff {
public:
    static constexpr std::int32_t kKeyTerm = 0x00024DFE;  // DM(0xC2A23)
    static constexpr std::int32_t kClip = 0x52000000;      // DM(0xC19ED)

    void set(std::uint32_t baseWord, std::uint32_t depthWord = 0x7F000000u) {
        baseTarget_ = std::int32_t(baseWord), depthTarget_ = std::int32_t(depthWord);
    }

    float step(float env2Out) {
        base_ = Pitch::smooth(base_, baseTarget_);
        depth_ = Pitch::smooth(depth_, depthTarget_);
        const std::int32_t term = Pitch::ssf(depth_, Pitch::fix30(env2Out));
        const std::int32_t sum = std::clamp(add(add(base_, kKeyTerm), add(term, term)), -kClip, kClip);
        const int i = sum >> 24;
        const double frac = double((std::uint32_t(sum) & 0xFFFFFFu) << 7) * 0x1p-31;
        const double t0 = fx::sharc::f(kCutoffTableBits[i + 82]), t1 = fx::sharc::f(kCutoffTableBits[i + 83]);
        using adr_detail::round32;
        word_ = adr_detail::storeF32(round32(t0 + round32(round32(t1 - t0) * frac)));
        return word_;
    }

    float word() const { return word_; }

private:
    // The block's integer adds saturate (a wrap fails the second envelope at full amount from a
    // low base, where base + 2 * term passes 2^31).
    static std::int32_t add(std::int32_t a, std::int32_t b) {
        return std::int32_t(std::clamp(std::int64_t(a) + b, std::int64_t(INT32_MIN), std::int64_t(INT32_MAX)));
    }

    std::int32_t baseTarget_ = 0x52000000, depthTarget_ = 0x7F000000, base_ = 0, depth_ = 0x7F000000;
    float word_ = 0;
};

}  // namespace nordvst::synth::w2
