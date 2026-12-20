// Wave 2 voice core: the filter of channel 0 (wave2-port ticket 19), ported from the SHARC
// listing of image 1 core 1 and held to the oracle's goldens (docs/research/data/wave2/filter.json,
// tools/wave2/w2_filter.py; wave2-firmware.md 2.2.15).
//
// The routine 0x124D66..0x124EB1 (I3 = 0xC2C46, I4 = 0xC23C2) runs after the oscillator on the
// same pass and rewrites its eight samples in place, two lanes at once (PEx, PEy).
// - Words, written earlier in the pass: DM(0xC2C28 + lane) the cutoff coefficient c (the pitch
//   block's PEy half), DM(0xC2C2A + lane) a table position (the control block; CC 60's word
//   DM(0xC1CF1) moves it). A position's bits 24..31 index a table, its low 24 bits interpolate.
// - Gain g: lane 0's position in the table DM(0xC0CCB), stored; damping k: lane 1's position in
//   DM(0xC0FD1), kept in the register. Both lanes use the same g and k.
// - Per lane: y = 1 / sqrt(1 + c k + c^2) by RSQRTS and two Newton steps; c1 = 2 c y and
//   c2 = k y, stored.
// - Per sample, two stages in cascade, each with states s1, s2, s3 (stored words): the input u
//   (stage 1: the sample times g; stage 2: stage 1's output), v = (u + s2) / 2, t = s3 + c1 s1,
//   s1 = clip(c1 (v - t - c2 s1) + s1, +-1), s2 = u, s3 = t; the stage's output is (t + old s3) / 2.
//   Stage 2's output is the sample. Every float operation is rounded in the 40-bit register.
// - The routine does not run on the key on's pass (as the oscillator; run): the caller skips
//   step() there and calls noteOn(), which zeroes the states.
// The four words' producers: w2::Cutoff (w2_pitch.h) and w2::Control (w2_control.h), ticket 20.
// Not ported: the routine's other entry 0x124EB2, what reads the samples next (0x126ED6).
#pragma once

#include "synth/adr.h"
#include "synth/w2_osc.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>

namespace nordvst::synth::w2 {

// DM(0xC0CCB..+0x101), the gain table, and DM(0xC0FD1..+0x101), the damping table, as the image
// leaves them (filter.json holds them as read).
inline constexpr std::uint32_t kGainBits[257] = {
    0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u,
    0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u,
    0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u,
    0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u,
    0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u,
    0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u,
    0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u,
    0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u,
    0x3F7D70A4u, 0x3F797ADFu, 0x3F758520u, 0x3F718F5Bu, 0x3F6D9997u, 0x3F69A3D8u, 0x3F65AE13u, 0x3F61B853u,
    0x3F5DC290u, 0x3F59CCCBu, 0x3F55D70Bu, 0x3F51E148u, 0x3F4DEB83u, 0x3F49F5C4u, 0x3F460000u, 0x3F420A3Bu,
    0x3F3E147Cu, 0x3F3A1EB7u, 0x3F3628F7u, 0x3F323334u, 0x3F2E3D6Fu, 0x3F2A47AFu, 0x3F2651ECu, 0x3F225C27u,
    0x3F1E6668u, 0x3F1A70A4u, 0x3F167AE3u, 0x3F128520u, 0x3F0E8F5Bu, 0x3F0A999Bu, 0x3F06A3D8u, 0x3F02AE13u,
    0x3EFD70A7u, 0x3EF58520u, 0x3EED9997u, 0x3EE5AE17u, 0x3EDDC290u, 0x3ED5D70Fu, 0x3ECDEB88u, 0x3EC60000u,
    0x3EBE147Fu, 0x3EB628F8u, 0x3EAE3D6Fu, 0x3EA651EFu, 0x3E9E6668u, 0x3E967AE7u, 0x3E8E8F5Fu, 0x3E86A3D8u,
    0x3E7D70AFu, 0x3E6D99A0u, 0x3E5DC290u, 0x3E4DEB8Fu, 0x3E3E1480u, 0x3E2E3D6Fu, 0x3E1E666Fu, 0x3E0E8F60u,
    0x3DFD70C0u, 0x3DDDC29Fu, 0x3DBE1480u, 0x3D9E667Fu, 0x3D7D70BEu, 0x3D3E1480u, 0x3CFD70FFu, 0x3C7D7104u,
    0x3C7D71B0u, 0x3FFD70A1u, 0x3FFB75C1u, 0x3FF97AE0u, 0x3FF78000u, 0x3FF5851Du, 0x3FF38A3Cu, 0x3FF18F5Bu,
    0x3FEF947Au, 0x3FED9998u, 0x3FEB9EB7u, 0x3FE9A3D6u, 0x3FE7A8F4u, 0x3FE5AE13u, 0x3FE3B332u, 0x3FE1B852u,
    0x3FDFBD6Fu, 0x3FDDC28Eu, 0x3FDBC7ADu, 0x3FD9CCCBu, 0x3FD7D1EAu, 0x3FD5D709u, 0x3FD3DC28u, 0x3FD1E148u,
    0x3FCFE665u, 0x3FCDEB84u, 0x3FCBF0A4u, 0x3FC9F5C1u, 0x3FC7FAE0u, 0x3FC60000u, 0x3FC4051Du, 0x3FC20A3Cu,
    0x3FC00F5Bu, 0x3FBE147Au, 0x3FBC199Au, 0x3FBA1EB7u, 0x3FB823D6u, 0x3FB628F6u, 0x3FB42E13u, 0x3FB23332u,
    0x3FB03852u, 0x3FAE3D6Fu, 0x3FAC428Eu, 0x3FAA47ADu, 0x3FA84CCBu, 0x3FA651ECu, 0x3FA45709u, 0x3FA25C28u,
    0x3FA06148u, 0x3F9E6665u, 0x3F9C6B84u, 0x3F9A70A4u, 0x3F9875C1u, 0x3F967AE2u, 0x3F948000u, 0x3F92851Du,
    0x3F908A3Eu, 0x3F8E8F5Bu, 0x3F8C947Au, 0x3F8A999Au, 0x3F889EB7u, 0x3F86A3D6u, 0x3F84A8F6u, 0x3F82AE13u,
    0x3F80B334u, 0x3F7D70A4u, 0x3F797ADFu, 0x3F758520u, 0x3F718F5Bu, 0x3F6D9997u, 0x3F69A3D8u, 0x3F65AE13u,
    0x3F61B853u, 0x3F5DC290u, 0x3F59CCCBu, 0x3F55D70Bu, 0x3F51E148u, 0x3F4DEB83u, 0x3F49F5C4u, 0x3F460000u,
    0x3F420A3Bu, 0x3F3E147Cu, 0x3F3A1EB7u, 0x3F3628F7u, 0x3F323334u, 0x3F2E3D6Fu, 0x3F2A47AFu, 0x3F2651ECu,
    0x3F225C27u, 0x3F1E6668u, 0x3F1A70A4u, 0x3F167AE3u, 0x3F128520u, 0x3F0E8F5Bu, 0x3F0A999Bu, 0x3F06A3D8u,
    0x3F02AE13u, 0x3EFD70A7u, 0x3EF58520u, 0x3EED9997u, 0x3EE5AE17u, 0x3EDDC290u, 0x3ED5D70Fu, 0x3ECDEB88u,
    0x3EC60000u, 0x3EBE147Fu, 0x3EB628F8u, 0x3EAE3D6Fu, 0x3EA651EFu, 0x3E9E6668u, 0x3E967AE7u, 0x3E8E8F5Fu,
    0x3E86A3D8u, 0x3E7D70AFu, 0x3E6D99A0u, 0x3E5DC290u, 0x3E4DEB8Fu, 0x3E3E1480u, 0x3E2E3D6Fu, 0x3E1E666Fu,
    0x3E0E8F60u, 0x3DFD70C0u, 0x3DDDC29Fu, 0x3DBE1480u, 0x3D9E667Fu, 0x3D7D70BEu, 0x3D3E1480u, 0x3CFD70FFu,
    0x3C7D7104u,
};
inline constexpr std::uint32_t kDampBits[257] = {
    0x40000000u, 0x3FFC03FFu, 0x3FF80FFFu, 0x3FF423FFu, 0x3FF04000u, 0x3FEC6400u, 0x3FE88FFFu, 0x3FE4C400u,
    0x3FE10000u, 0x3FDD4400u, 0x3FD98FFFu, 0x3FD5E400u, 0x3FD24000u, 0x3FCEA3FFu, 0x3FCB0FFFu, 0x3FC783FFu,
    0x3FC40000u, 0x3FC083FFu, 0x3FBD0FFFu, 0x3FB9A3FFu, 0x3FB64000u, 0x3FB2E400u, 0x3FAF8FFFu, 0x3FAC4400u,
    0x3FA90000u, 0x3FA5C400u, 0x3FA28FFFu, 0x3F9F6400u, 0x3F9C4000u, 0x3F9923FFu, 0x3F960FFFu, 0x3F9303FFu,
    0x3F900000u, 0x3F8D03FFu, 0x3F8A0FFFu, 0x3F8723FFu, 0x3F844000u, 0x3F816400u, 0x3F7E8EEFu, 0x3F7BBAE0u,
    0x3F78E6C7u, 0x3F7612B8u, 0x3F733E9Fu, 0x3F706A8Fu, 0x3F6D9680u, 0x3F6AC267u, 0x3F67EE58u, 0x3F651A3Fu,
    0x3F624630u, 0x3F5F7217u, 0x3F5C9E08u, 0x3F59C9EFu, 0x3F56F5DFu, 0x3F5421C7u, 0x3F514DB7u, 0x3F4E799Fu,
    0x3F4BA58Fu, 0x3F48D178u, 0x3F45FD67u, 0x3F432950u, 0x3F40553Fu, 0x3F3D8128u, 0x3F3AAD17u, 0x3F37D907u,
    0x3F3504EFu, 0x3F3230DFu, 0x3F2F5CC8u, 0x3F2C88B7u, 0x3F29B4A0u, 0x3F26E08Fu, 0x3F240C78u, 0x3F213867u,
    0x3F1E6450u, 0x3F1B903Fu, 0x3F18BC28u, 0x3F15E818u, 0x3F131400u, 0x3F103FF0u, 0x3F0D6BD8u, 0x3F0A97C8u,
    0x3F07C3B7u, 0x3F04EFA0u, 0x3F021B8Fu, 0x3EFE8EF0u, 0x3EF8E6D0u, 0x3EF33EA0u, 0x3EED9680u, 0x3EE7EE50u,
    0x3EE24630u, 0x3EDC9DFFu, 0x3ED6F5E0u, 0x3ED14DAFu, 0x3ECBA590u, 0x3EC5FD5Fu, 0x3EC05540u, 0x3EBAAD0Fu,
    0x3EB504F0u, 0x3EAF5CBFu, 0x3EA9B49Fu, 0x3EA40C80u, 0x3E9E644Fu, 0x3E98BC30u, 0x3E9313FFu, 0x3E8D6BE0u,
    0x3E87C3AFu, 0x3E821B90u, 0x3E78E6BFu, 0x3E6D967Fu, 0x3E62461Fu, 0x3E56F5DFu, 0x3E4BA580u, 0x3E40553Fu,
    0x3E3504E0u, 0x3E29B49Fu, 0x3E1E6440u, 0x3E1313FFu, 0x3E07C3BFu, 0x3DF8E6BFu, 0x3DE2463Fu, 0x3DCBA580u,
    0x3DB504FFu, 0x3D9E6440u, 0x3D87C3BFu, 0x3D624600u, 0x3D3504FFu, 0x3D07C380u, 0x3CB504FFu, 0x3C350403u,
    0x3C3502ABu, 0x3A8262F1u, 0x3A8A22AEu, 0x3A925887u, 0x3A9B0ADDu, 0x3AA44168u, 0x3AAE0434u, 0x3AB85B50u,
    0x3AC34F75u, 0x3ACEEA5Eu, 0x3ADB3570u, 0x3AE83B68u, 0x3AF60758u, 0x3B025255u, 0x3B0A1039u, 0x3B12438Eu,
    0x3B1AF360u, 0x3B242711u, 0x3B2DE6ADu, 0x3B383A18u, 0x3B432A61u, 0x3B4EC097u, 0x3B5B06A1u, 0x3B6806E4u,
    0x3B75CC4Au, 0x3B823148u, 0x3B89EAFAu, 0x3B9219C8u, 0x3B9AC491u, 0x3BA3F2A3u, 0x3BADABCAu, 0x3BB7F813u,
    0x3BC2E039u, 0x3BCE6D60u, 0x3BDAA943u, 0x3BE79E1Eu, 0x3BF556C4u, 0x3C01EF58u, 0x3C09A0FEu, 0x3C11C6C7u,
    0x3C1A6774u, 0x3C238A33u, 0x3C2D368Fu, 0x3C377496u, 0x3C424CC1u, 0x3C4DC7FFu, 0x3C59EFCAu, 0x3C66CE15u,
    0x3C746D6Fu, 0x3C816C81u, 0x3C890E46u, 0x3C91223Cu, 0x3C99AEF2u, 0x3CA2BB50u, 0x3CAC4EA2u, 0x3CB67094u,
    0x3CC1294Au, 0x3CCC814Du, 0x3CD8819Bu, 0x3CE533B6u, 0x3CF2A192u, 0x3D006ADEu, 0x3D07EDA2u, 0x3D0FDEE2u,
    0x3D1844C2u, 0x3D2125ACu, 0x3D2A8861u, 0x3D3473FAu, 0x3D3EEFE5u, 0x3D4A03F2u, 0x3D55B84Bu, 0x3D621586u,
    0x3D6F2498u, 0x3D7CEEE0u, 0x3D85BF18u, 0x3D8D6E62u, 0x3D958AA9u, 0x3D9E197Bu, 0x3DA720ABu, 0x3DB0A641u,
    0x3DBAB08Au, 0x3DC5460Bu, 0x3DD06D8Cu, 0x3DDC2E13u, 0x3DE88EE5u, 0x3DF59786u, 0x3E01A7DEu, 0x3E08DFC4u,
    0x3E107795u, 0x3E18738Eu, 0x3E20D80Bu, 0x3E29A983u, 0x3E32EC8Au, 0x3E3CA5CAu, 0x3E46DA0Au, 0x3E518E27u,
    0x3E5CC714u, 0x3E6889D7u, 0x3E74DB8Du, 0x3E80E0AFu, 0x3E87A045u, 0x3E8EAF2Fu, 0x3E96101Bu, 0x3E9DC5BEu,
    0x3EA5D2D7u, 0x3EAE3A2Eu, 0x3EB6FE96u, 0x3EC022EDu, 0x3EC9AA25u, 0x3ED39741u, 0x3EDDED5Fu, 0x3EE8AFC0u,
    0x3EF3E1CBu, 0x3EFF871Fu, 0x3F05D1CEu, 0x3F0C1DBAu, 0x3F12A9A4u, 0x3F197817u, 0x3F208BF3u, 0x3F27E877u,
    0x3F2F915Eu, 0x3F378AF4u, 0x3F3FDA40u, 0x3F488526u, 0x3F5192A4u, 0x3F5B0B0Du, 0x3F64F862u, 0x3F6F66B8u,
    0x3F7A64C8u,
};

// RSQRTS's seed: 8 bits of fraction by the input exponent's low bit (odd biased exponent: the
// first 64) and the fraction's 6 most significant bits; read from the oracle's build and equal to
// what it gave on 312 traced inputs.
inline constexpr std::uint8_t kRsqrtsSeed[128] = {
    0xFF, 0xFC, 0xF8, 0xF4, 0xF0, 0xEC, 0xE8, 0xE6, 0xE2, 0xDE, 0xDC, 0xD8, 0xD4, 0xD2, 0xCE, 0xCC,
    0xC8, 0xC6, 0xC4, 0xC0, 0xBE, 0xBC, 0xB8, 0xB6, 0xB4, 0xB2, 0xAE, 0xAC, 0xAA, 0xA8, 0xA6, 0xA4,
    0xA2, 0x9E, 0x9C, 0x9A, 0x98, 0x96, 0x94, 0x92, 0x90, 0x8E, 0x8C, 0x8A, 0x8A, 0x88, 0x86, 0x84,
    0x82, 0x80, 0x7E, 0x7C, 0x7C, 0x7A, 0x78, 0x76, 0x74, 0x74, 0x72, 0x70, 0x6E, 0x6E, 0x6C, 0x6A,
    0x6A, 0x66, 0x64, 0x60, 0x5E, 0x5C, 0x5A, 0x56, 0x54, 0x52, 0x50, 0x4E, 0x4C, 0x4A, 0x46, 0x44,
    0x42, 0x40, 0x3E, 0x3C, 0x3C, 0x3A, 0x38, 0x36, 0x34, 0x32, 0x30, 0x2E, 0x2C, 0x2C, 0x2A, 0x28,
    0x26, 0x26, 0x24, 0x22, 0x20, 0x20, 0x1E, 0x1C, 0x1C, 0x1A, 0x18, 0x16, 0x16, 0x14, 0x14, 0x12,
    0x10, 0x10, 0x0E, 0x0E, 0x0C, 0x0A, 0x0A, 0x08, 0x08, 0x06, 0x06, 0x04, 0x04, 0x02, 0x02, 0x00,
};

// What the channel filter and the sample filter (w2_sample_filter.h) share.
namespace filter_detail {

inline double round32(double x) { return adr_detail::round32(x); }

// A store: a 0 keeps its sign, also one flushed from below the smallest normal (a flush to +0
// fails note 108's case).
inline float store(double x) {
    const float r = adr_detail::storeF32(x);
    return r == 0.0f ? std::copysign(0.0f, float(x)) : r;
}

// A table position: bits 24..31 the index (entry points at it), the low 24 bits the fraction
// (FDEP by 7, FLOAT by -31).
inline double interp(const std::uint32_t* entry, std::uint32_t word) {
    const double fr = double((word & 0xFFFFFFu) << 7) * 0x1p-31;
    const double a = std::bit_cast<float>(entry[0]), b = std::bit_cast<float>(entry[1]);
    return round32(a + round32(round32(b - a) * fr));
}

// One stage on its states s = {s1, s2, s3} with input u; returns the stage's output.
inline double stage(float* s, double u, double c1, double c2) {
    const double s1 = s[0], s2 = s[1], s3 = s[2];
    const double v = round32(u + s2) / 2;
    const double t = round32(s3 + round32(s1 * c1));
    const double e = round32(round32(round32(v - t) - round32(s1 * c2)) * c1);
    s[0] = store(std::clamp(round32(e + s1), -1.0, 1.0));
    s[1] = store(u);
    s[2] = store(t);
    return round32(t + s3) / 2;
}

}  // namespace filter_detail

class Filter {
public:
    using Samples = Oscillator::Samples;  // [lane][k]

    // words: DM(0xC2C28), DM(0xC2C29), DM(0xC2C2A), DM(0xC2C2B) of the pass.
    const Samples& step(const Samples& in, const std::array<std::uint32_t, 4>& words) {
        using namespace filter_detail;
        const double g = store(interp(kGainBits + (words[2] >> 24), words[2]));
        const double k = interp(kDampBits + (words[3] >> 24), words[3]);
        for (int l = 0; l < 2; ++l) {
            const double c = std::bit_cast<float>(words[l]);
            const double d = round32(round32(1.0 + round32(c * k)) + round32(c * c));
            double y = rsqrts(d);
            for (int n = 0; n < 2; ++n) {
                const double z = round32(round32(y * y) * d);
                y = round32(round32(0.5 * y) * round32(3.0 - z));
            }
            const double c1 = store(round32(2.0 * round32(c * y))), c2 = store(round32(k * y));
            for (int i = 0; i < 4; ++i) {
                double u = round32(double(in[l][i]) * g);
                for (float* s : {state_[l], state_[l] + 3}) u = stage(s, u, c1, c2);
                out_[l][i] = store(u);
            }
        }
        return out_;
    }

    // The key on's pass zeroes the states (run: the next pass's first two samples are 0).
    void noteOn() { std::fill(&state_[0][0], &state_[0][0] + 12, 0.0f); }

    const Samples& samples() const { return out_; }

private:
    // RSQRTS: the seed, exponent -floor(e / 2) - 1 for an input exponent e.
    static double rsqrts(double x) {
        const std::uint32_t bits = std::bit_cast<std::uint32_t>(adr_detail::storeF32(x));
        const int e = int((bits >> 23) & 0xFF) - 127;
        const int index = ((e & 1) << 6) | int((bits >> 17) & 0x3F);
        return std::ldexp(1.0 + kRsqrtsSeed[index] / 256.0, -(e >> 1) - 1);
    }

    float state_[2][6] = {};  // [lane]: stage 1 s1, s2, s3, then stage 2's
    Samples out_{};
};

}  // namespace nordvst::synth::w2
