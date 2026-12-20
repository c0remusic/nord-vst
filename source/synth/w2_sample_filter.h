// Wave 2 voice core: the sample filter of one voice (wave2-port tickets 73, 74), ported from the
// SHARC listing of image 1 core 1 and the ARM host firmware, held to the goldens
// docs/research/data/wave2/smpflt.json (tools/wave2/w2_smpflt.py, the oracle) and
// smpflt-words.json (tools/wave2/w2_smpflt_words.py, the booted ARM); wave2-firmware.md 2.2.69,
// 2.2.70.
//
// - The words (ARM, VERIFIED by smpflt-words.json): DM(0xC1B35) the type, -1 while Enable is
//   off, else Type clamped to 1; DM(0xC1B37) Freq (v - 64) << 24; DM(0xC1B36) KbdTrk -k / 3 in
//   1.31 for k = 0..3, rounded down (4 and 5 write nothing and leave the value; an edit
//   that leaves the value unchanged writes nothing); DM(0xC1C27) VelAmt v << 24. The boot leaves -1, Freq 0x3F000000, 0, 0
//   (boot-core1-words.txt, not held by a test: every oracle case writes all four).
// - Key on (0x1204AB..0x1204D8, VERIFIED): zeroes the six states, then the cutoff
//   clip(Freq + vel x VelAmt - KbdTrk x (0x18000000 + (note - 60) << 24), +-0.5), with vel the key
//   word's bits 8..14 << 24 (127: 0x7FFFFFFF, 0x120315), products SSF rounded down and the
//   additions saturating; the voice block keeps the cutoff and the type for both lanes.
// - Per pass (0x1245E4..0x12471A, VERIFIED): the cutoff's bits 24..31, signed, index two tables
//   around 0xC1092 (c1) and 0xC1113 (c2), interpolated by its low 24 bits; per sample and lane,
//   the input times 1.0 runs two stages in cascade, the channel filter's (filter_detail::stage),
//   clip word DM(0xC2BC8) = 1.0. Type >= 0 writes stage 1's output over the sample, type > 0
//   stage 2's; -1 leaves the sample, the states still run.
// - The voice routine does not run on the key on's pass (run): the caller skips step() there.
// - The interpolator (0x1243DB..0x124446, VERIFIED by stream.json, tools/wave2/w2_stream.py, and by
//   smpflt.json's feeds, the oracle): a pass reads two stream frames per lane, stores each twice and
//   runs the half-band low-pass of the wave table routine on the four: x2 to the voice's 2F. The key
//   on clears its states; it runs whatever Enable says. Its clip at 3.0 is from the listing
//   (0x1243E5, 0x1243E8; no run reaches it). ASSUMED: the stream's frames are at F (2.2.79; the
//   hardware that gives them is not in the oracle).
// The plugin runs both at 2F on eight voices at once: w2_sample_filter_lanes.h, with what it does
// that the Wave 2 does not (ticket 91).
// Not ported: the request word (0x1243A9..0x1243DA); what lies between the interpolator and the filter
// (0x124447..0x1245E3: vibrato, a smoothed gain and a delay line mixed in, 2.2.75; they leave the
// samples as they are in every golden), the gain and lane
// mix after it (0x12471B..0x12474B), what the edit of Freq, KbdTrk or VelAmt does to a held note
// (nothing until the next key on: listing; no run).
#pragma once

#include "synth/w2_filter.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <optional>

namespace nordvst::synth::w2 {

// DM(0xC1052..+0x103) as the image leaves it (smpflt.json holds it as two tables, as read): c1
// at index -64..65 around 0xC1092 (entries 0..129), c2 around 0xC1113 (entries 129..258); the
// two share entry 129. Its first 128 words are the end of the channel filter's damping table
// (kDampBits[129..256]).
inline constexpr int kSampleC1 = 64, kSampleC2 = 129 + 64;  // index 0 of each
inline constexpr std::uint32_t kSampleCutoffBits[259] = {
    0x3A8262F1u, 0x3A8A22AEu, 0x3A925887u, 0x3A9B0ADDu, 0x3AA44168u, 0x3AAE0434u, 0x3AB85B50u, 0x3AC34F75u,
    0x3ACEEA5Eu, 0x3ADB3570u, 0x3AE83B68u, 0x3AF60758u, 0x3B025255u, 0x3B0A1039u, 0x3B12438Eu, 0x3B1AF360u,
    0x3B242711u, 0x3B2DE6ADu, 0x3B383A18u, 0x3B432A61u, 0x3B4EC097u, 0x3B5B06A1u, 0x3B6806E4u, 0x3B75CC4Au,
    0x3B823148u, 0x3B89EAFAu, 0x3B9219C8u, 0x3B9AC491u, 0x3BA3F2A3u, 0x3BADABCAu, 0x3BB7F813u, 0x3BC2E039u,
    0x3BCE6D60u, 0x3BDAA943u, 0x3BE79E1Eu, 0x3BF556C4u, 0x3C01EF58u, 0x3C09A0FEu, 0x3C11C6C7u, 0x3C1A6774u,
    0x3C238A33u, 0x3C2D368Fu, 0x3C377496u, 0x3C424CC1u, 0x3C4DC7FFu, 0x3C59EFCAu, 0x3C66CE15u, 0x3C746D6Fu,
    0x3C816C81u, 0x3C890E46u, 0x3C91223Cu, 0x3C99AEF2u, 0x3CA2BB50u, 0x3CAC4EA2u, 0x3CB67094u, 0x3CC1294Au,
    0x3CCC814Du, 0x3CD8819Bu, 0x3CE533B6u, 0x3CF2A192u, 0x3D006ADEu, 0x3D07EDA2u, 0x3D0FDEE2u, 0x3D1844C2u,
    0x3D2125ACu, 0x3D2A8861u, 0x3D3473FAu, 0x3D3EEFE5u, 0x3D4A03F2u, 0x3D55B84Bu, 0x3D621586u, 0x3D6F2498u,
    0x3D7CEEE0u, 0x3D85BF18u, 0x3D8D6E62u, 0x3D958AA9u, 0x3D9E197Bu, 0x3DA720ABu, 0x3DB0A641u, 0x3DBAB08Au,
    0x3DC5460Bu, 0x3DD06D8Cu, 0x3DDC2E13u, 0x3DE88EE5u, 0x3DF59786u, 0x3E01A7DEu, 0x3E08DFC4u, 0x3E107795u,
    0x3E18738Eu, 0x3E20D80Bu, 0x3E29A983u, 0x3E32EC8Au, 0x3E3CA5CAu, 0x3E46DA0Au, 0x3E518E27u, 0x3E5CC714u,
    0x3E6889D7u, 0x3E74DB8Du, 0x3E80E0AFu, 0x3E87A045u, 0x3E8EAF2Fu, 0x3E96101Bu, 0x3E9DC5BEu, 0x3EA5D2D7u,
    0x3EAE3A2Eu, 0x3EB6FE96u, 0x3EC022EDu, 0x3EC9AA25u, 0x3ED39741u, 0x3EDDED5Fu, 0x3EE8AFC0u, 0x3EF3E1CBu,
    0x3EFF871Fu, 0x3F05D1CEu, 0x3F0C1DBAu, 0x3F12A9A4u, 0x3F197817u, 0x3F208BF3u, 0x3F27E877u, 0x3F2F915Eu,
    0x3F378AF4u, 0x3F3FDA40u, 0x3F488526u, 0x3F5192A4u, 0x3F5B0B0Du, 0x3F64F862u, 0x3F6F66B8u, 0x3F7A64C8u,
    0x3F83024Fu,
    0x3FFFDF67u, 0x3FFFDD77u, 0x3FFFDB69u, 0x3FFFD93Du, 0x3FFFD6EFu, 0x3FFFD47Eu, 0x3FFFD1E9u, 0x3FFFCF2Cu,
    0x3FFFCC45u, 0x3FFFC932u, 0x3FFFC5F1u, 0x3FFFC27Eu, 0x3FFFBED6u, 0x3FFFBAF7u, 0x3FFFB6DEu, 0x3FFFB286u,
    0x3FFFADECu, 0x3FFFA90Cu, 0x3FFFA3E2u, 0x3FFF9E6Au, 0x3FFF989Fu, 0x3FFF927Cu, 0x3FFF8BFCu, 0x3FFF8519u,
    0x3FFF7DCEu, 0x3FFF7615u, 0x3FFF6DE6u, 0x3FFF653Bu, 0x3FFF5C0Du, 0x3FFF5254u, 0x3FFF4807u, 0x3FFF3D1Fu,
    0x3FFF3192u, 0x3FFF2556u, 0x3FFF1861u, 0x3FFF0AA9u, 0x3FFEFC21u, 0x3FFEECBEu, 0x3FFEDC72u, 0x3FFECB31u,
    0x3FFEB8EBu, 0x3FFEA592u, 0x3FFE9116u, 0x3FFE7B66u, 0x3FFE6470u, 0x3FFE4C20u, 0x3FFE3263u, 0x3FFE1725u,
    0x3FFDFA4Du, 0x3FFDDBC6u, 0x3FFDBB77u, 0x3FFD9944u, 0x3FFD7512u, 0x3FFD4EC5u, 0x3FFD263Du, 0x3FFCFB5Au,
    0x3FFCCDFAu, 0x3FFC9DF9u, 0x3FFC6B31u, 0x3FFC3579u, 0x3FFBFCA9u, 0x3FFBC092u, 0x3FFB8108u, 0x3FFB3DD9u,
    0x3FFAF6D2u, 0x3FFAABBCu, 0x3FFA5C60u, 0x3FFA0880u, 0x3FF9AFE0u, 0x3FF9523Du, 0x3FF8EF53u, 0x3FF886DBu,
    0x3FF81888u, 0x3FF7A40Eu, 0x3FF72919u, 0x3FF6A755u, 0x3FF61E68u, 0x3FF58DF5u, 0x3FF4F59Bu, 0x3FF454F7u,
    0x3FF3AB9Fu, 0x3FF2F927u, 0x3FF23D1Eu, 0x3FF17711u, 0x3FF0A687u, 0x3FEFCB04u, 0x3FEEE407u, 0x3FEDF10Du,
    0x3FECF18Eu, 0x3FEBE4FEu, 0x3FEACACFu, 0x3FE9A26Eu, 0x3FE86B46u, 0x3FE724BEu, 0x3FE5CE3Bu, 0x3FE4671Du,
    0x3FE2EEC5u, 0x3FE1648Eu, 0x3FDFC7D4u, 0x3FDE17EEu, 0x3FDC5434u, 0x3FDA7BF9u, 0x3FD88E90u, 0x3FD68B4Au,
    0x3FD47174u, 0x3FD2405Au, 0x3FCFF744u, 0x3FCD9576u, 0x3FCB1A2Fu, 0x3FC884A8u, 0x3FC5D40Fu, 0x3FC3078Du,
    0x3FC01E38u, 0x3FBD1718u, 0x3FB9F122u, 0x3FB6AB2Du, 0x3FB343F4u, 0x3FAFBA06u, 0x3FAC0BC4u, 0x3FA83750u,
    0x3FA43A85u, 0x3FA012DFu, 0x3F9BBD6Cu, 0x3F9736ADu, 0x3F927A79u, 0x3F8D83CEu, 0x3F884CA3u, 0x3F82CD9Bu,
    0x3F79FB61u, 0x7EB851EBu,
};

// The four words the ARM writes (the boot's, until an edit).
struct SampleFilterWords {
    std::int32_t type = -1;
    std::uint32_t kbd = 0, freq = 0x3F000000u, velAmt = 0;
};

inline std::int32_t sampleFilterTypeWord(bool enable, int type) { return enable ? std::min(type, 1) : -1; }
inline std::uint32_t sampleFilterFreqWord(int v) { return std::uint32_t(v - 64) << 24; }
inline std::uint32_t sampleFilterVelAmtWord(int v) { return std::uint32_t(v) << 24; }
// 4 and 5: no word (the edit is ignored, even from 2: smpflt-words.json).
inline std::optional<std::uint32_t> sampleFilterKbdWord(int k) {
    if (k < 0 || k > 3) return std::nullopt;
    const std::int64_t q = -(std::int64_t(k) << 31);
    return std::uint32_t(std::int32_t(q / 3 - (q % 3 != 0)));  // rounded down
}

// The cutoff the key on writes (DM(-30, I7) of the voice block); vel: the key word's 7 bits.
inline std::int32_t sampleFilterCutoff(const SampleFilterWords& w, int note, int vel) {
    const auto ssf = [](std::int32_t a, std::int32_t b) { return std::int32_t((std::int64_t(a) * b) >> 31); };
    const auto sat = [](std::int64_t x) {
        return std::int32_t(std::clamp<std::int64_t>(x, std::numeric_limits<std::int32_t>::min(),
                                                     std::numeric_limits<std::int32_t>::max()));
    };
    std::int32_t v = (vel & 0x7F) << 24;
    if (v == 0x7F000000) v = 0x7FFFFFFF;
    const std::int32_t r0 = sat(std::int64_t(ssf(v, std::int32_t(w.velAmt))) + std::int32_t(w.freq));
    const std::int32_t r2 = 0x18000000 + std::int8_t(note - 60) * 0x1000000;  // the key word's byte 2
    const std::int32_t r = sat(std::int64_t(r0) - ssf(std::int32_t(w.kbd), r2));
    return std::clamp(r, -0x40000000, 0x40000000);
}

// The key word's bits 8..14 for a MIDI note-on velocity 1..127 (wave2-port ticket 79): the ARM's
// curve, not the velocity itself, and not the Stage 4 key byte (adr.h keyByteOf: 100 gives 98
// there, 112 here). VERIFIED (run): the booted ARM's key word at note 60, velocity 1..127
// (tools/wave2/w2_keyword.py, docs/research/data/wave2/keyword.json), transcribed; where the ARM
// computes it is not traced (no table of these 127 bytes is in the images). The ARM flips bit 8 of
// a key word equal to the slot's previous one (0xC0121C40); not modelled, the plugin has no slots.
inline int keyWordVelocity(int velocity) {
    static constexpr unsigned char kCurve[127] = {
        0,   0,   0,   0,   1,   1,   1,   1,   2,   2,   3,   3,   3,   4,   4,   5,   6,   6,   7,   8,
        8,   9,   10,  11,  12,  12,  13,  14,  15,  16,  17,  18,  19,  20,  21,  22,  24,  25,  26,  27,
        27,  30,  30,  31,  32,  34,  35,  37,  38,  39,  41,  42,  44,  45,  46,  46,  48,  51,  52,  54,
        54,  57,  57,  58,  60,  61,  63,  64,  67,  67,  69,  70,  72,  73,  75,  78,  78,  79,  81,  82,
        83,  85,  86,  88,  89,  90,  92,  93,  95,  96,  98,  100, 101, 103, 105, 106, 108, 109, 110, 112,
        113, 114, 116, 117, 118, 119, 120, 121, 121, 123, 123, 124, 125, 125, 126, 126, 127, 127, 127, 127,
        127, 127, 127, 127, 127, 127, 127};
    return kCurve[std::clamp(velocity, 1, 127) - 1];
}

// 0x1243DB..0x124446: two frames of the stream per lane to four at twice the rate.
class Interpolator {
public:
    using Samples = Oscillator::Samples;  // [lane][k]

    const Samples& step(const std::array<std::array<float, 2>, 2>& in) {
        for (int l = 0; l < 2; ++l)
            for (int i = 0; i < 2; ++i) out_[l][2 * i] = out_[l][2 * i + 1] = std::clamp(in[l][i], -3.0f, 3.0f);
        halfBand_.run(out_);
        return out_;
    }

private:
    Oscillator::HalfBand halfBand_;
    Samples out_{};
};

class SampleFilter {
public:
    using Samples = Oscillator::Samples;  // [lane][k]

    void noteOn(const SampleFilterWords& w, int note, int vel) {
        using namespace filter_detail;
        type_ = w.type;
        cutoff_ = sampleFilterCutoff(w, note, vel);
        const std::uint32_t word = std::uint32_t(cutoff_);
        const int i = std::int8_t(word >> 24);
        c1_ = store(interp(kSampleCutoffBits + kSampleC1 + i, word));  // DM(-26, I4), DM(-24, I4)
        c2_ = store(interp(kSampleCutoffBits + kSampleC2 + i, word));
        std::fill(&state_[0][0], &state_[0][0] + 12, 0.0f);
    }

    const Samples& step(const Samples& in) {
        using namespace filter_detail;
        for (int l = 0; l < 2; ++l)
            for (int i = 0; i < 4; ++i) {
                const double y1 = stage(state_[l], round32(in[l][i]), c1_, c2_);  // F0 x DM(-28, I4) = 1.0
                const double y2 = stage(state_[l] + 3, y1, c1_, c2_);
                out_[l][i] = type_ > 0 ? store(y2) : type_ == 0 ? store(y1) : in[l][i];
            }
        return out_;
    }

    std::int32_t cutoff() const { return cutoff_; }
    float c1() const { return c1_; }
    float c2() const { return c2_; }
    const float* states(int lane) const { return state_[lane]; }
    // false while the type word is -1 (ENABLE off): step() passes its input through
    bool enabled() const { return type_ >= 0; }

private:
    std::int32_t type_ = -1, cutoff_ = 0;
    float c1_ = 0, c2_ = 0;
    float state_[2][6] = {};  // [lane]: stage 1 s1, s2, s3, then stage 2's
    Samples out_{};
};

}  // namespace nordvst::synth::w2
