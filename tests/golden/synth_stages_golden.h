// Oracle words of the firmware ADR record step, copied by hand from nd-matrix-1 88cceab,
// crates/nord-core/src/synth/fw_adr_chain.rs (tests A_Y, B_Y, D_Y and their records; the words
// come from tools/synth_adr_oracle.py, the SHARC oracle of pc 0x1274EB..0x127AFF).
// PolyForm Noncommercial 1.0.0.
#pragma once
#include <cstdint>

namespace nordvst::golden::synth_adr_oracle {

// Records {a, b, thr} of the four scenarios.
inline constexpr float kAttack[3] = {1.0f, 0.1f, 0.0f};
inline constexpr float kDecay[3] = {0.8f, 0.0f, 0.5f};
inline constexpr float kRelease[3] = {0.9f, 0.0f, 0.0f};
inline constexpr float kFast[3] = {0.5f, -0.03f, -0.02f};

// Passes 1..15 from 0 on the attack record, Link moving to the decay record.
inline constexpr std::uint32_t kAttackDecay[15] = {
    0x3DCCCCCD, 0x3E4CCCCD, 0x3E999999, 0x3ECCCCCC, 0x3EFFFFFF, 0x3F199999, 0x3F333332,
    0x3F4CCCCB, 0x3F666664, 0x3F7FFFFD, 0x3F800000, 0x3F4CCCCD, 0x3F23D70A, 0x3F03126E,
    0x3F000000,
};
// Passes 8..15: seven attack passes, then the release record.
inline constexpr std::uint32_t kReleaseFrom7[8] = {
    0x3F2147AC, 0x3F1126E7, 0x3F02A302, 0x3EEB2569, 0x3ED3A1AA, 0x3EBE77E5, 0x3EAB6BE7,
    0x3E9A4782,
};
// From 0x3EFFFFFF on the fast record until its negative threshold restarts.
inline constexpr std::uint32_t kFastStart = 0x3EFFFFFF;
inline constexpr std::uint32_t kFastFade[4] = {0x3E6147AD, 0x3DA3D709, 0x3C23D706, 0x00000000};

}  // namespace nordvst::golden::synth_adr_oracle
