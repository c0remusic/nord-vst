#pragma once
// Settled rate tables of the ORG core 2 envelope installer (0x12720F..0x127281), indexed by the
// signed rate index -64..64 at position index + 64.
//
// - kAttackB: the attack b per pass of the amp and filter chains for indexes -64..63, from
//   nd-matrix-1 crates/nord-core/src/synth/fw_adr_law.rs ATTACK_B (rev 88cceab, PolyForm
//   Noncommercial 1.0.0), the slope of the oracle ramp at every index, 6 significant digits.
//   VERIFIED there against docs/research/data/synth-env-attack-table.csv (D210).
// - kDecayBits: the decay / release a (one table for both), from fw_env_settled.rs DECAY_BITS,
//   read after the installer's 16-pass refresh. VERIFIED there word for word (D212).
//
// Not the stale 3-pass sweep of fw_env_rates.rs, which nd-matrix-1 still uses by default.
// Literals copied as written in the Rust source, so each parses to the same float.

#include <cstdint>

namespace nordvst::synth::adr_tables {

inline constexpr float kAttackB[128] = {
    9.21616e-2f, 7.57028e-2f, 6.24776e-2f, 5.17954e-2f, 4.31244e-2f, 3.60526e-2f, 3.02589e-2f, 2.54918e-2f,
    2.15531e-2f, 1.82859e-2f, 1.55655e-2f, 1.32919e-2f, 1.13852e-2f, 9.78071e-3f, 8.42615e-3f, 7.27902e-3f,
    6.30461e-3f, 5.4745e-3f, 4.76535e-3f, 4.15788e-3f, 3.63615e-3f, 3.18692e-3f, 2.79917e-3f, 2.46369e-3f,
    2.17278e-3f, 1.91994e-3f, 1.69972e-3f, 1.50751e-3f, 1.33942e-3f, 1.19211e-3f, 1.06279e-3f, 9.4903e-4f,
    8.4879e-4f, 7.603e-4f, 6.8206e-4f, 6.1276e-4f, 5.5128e-4f, 4.9666e-4f, 4.4805e-4f, 4.0472e-4f,
    3.6605e-4f, 3.3149e-4f, 3.0056e-4f, 2.7284e-4f, 2.4796e-4f, 2.256e-4f, 2.0549e-4f, 1.8737e-4f,
    1.7103e-4f, 1.5627e-4f, 1.4293e-4f, 1.3086e-4f, 1.1992e-4f, 1.1001e-4f, 1.01e-4f, 9.282e-5f,
    8.537e-5f, 7.859e-5f, 7.241e-5f, 6.677e-5f, 6.162e-5f, 5.691e-5f, 5.26e-5f, 4.866e-5f,
    4.505e-5f, 4.173e-5f, 3.869e-5f, 3.589e-5f, 3.332e-5f, 3.096e-5f, 2.878e-5f, 2.677e-5f,
    2.492e-5f, 2.321e-5f, 2.164e-5f, 2.018e-5f, 1.883e-5f, 1.758e-5f, 1.643e-5f, 1.536e-5f,
    1.436e-5f, 1.344e-5f, 1.259e-5f, 1.179e-5f, 1.105e-5f, 1.037e-5f, 9.73e-6f, 9.13e-6f,
    8.58e-6f, 8.06e-6f, 7.58e-6f, 7.13e-6f, 6.71e-6f, 6.31e-6f, 5.95e-6f, 5.6e-6f,
    5.28e-6f, 4.98e-6f, 4.7e-6f, 4.44e-6f, 4.19e-6f, 3.96e-6f, 3.74e-6f, 3.54e-6f,
    3.35e-6f, 3.17e-6f, 3e-6f, 2.84e-6f, 2.69e-6f, 2.55e-6f, 2.41e-6f, 2.29e-6f,
    2.17e-6f, 2.06e-6f, 1.96e-6f, 1.86e-6f, 1.77e-6f, 1.68e-6f, 1.59e-6f, 1.52e-6f,
    1.44e-6f, 1.37e-6f, 1.31e-6f, 1.24e-6f, 1.18e-6f, 1.13e-6f, 1.07e-6f, 1.02e-6f,
};
inline constexpr std::uint32_t kDecayBits[129] = {
    0x3f6e845c, 0x3f70cf0a, 0x3f72c66e, 0x3f747705, 0x3f75eb64, 0x3f772c7d, 0x3f7841dd, 0x3f7931eb,
    0x3f7a020e, 0x3f7ab6db, 0x3f7b5434, 0x3f7bdd64, 0x3f7c5539, 0x3f7cbe16, 0x3f7d1a03, 0x3f7d6abc,
    0x3f7db1bf, 0x3f7df052, 0x3f7e278d, 0x3f7e5861, 0x3f7e839d, 0x3f7ea9f6, 0x3f7ecc04, 0x3f7eea50,
    0x3f7f054e, 0x3f7f1d62, 0x3f7f32e4, 0x3f7f4622, 0x3f7f575f, 0x3f7f66d5, 0x3f7f74b8, 0x3f7f8135,
    0x3f7f8c73, 0x3f7f9695, 0x3f7f9fba, 0x3f7fa7fe, 0x3f7faf77, 0x3f7fb63c, 0x3f7fbc5e, 0x3f7fc1ef,
    0x3f7fc6fe, 0x3f7fcb97, 0x3f7fcfc6, 0x3f7fd397, 0x3f7fd711, 0x3f7fda3d, 0x3f7fdd24, 0x3f7fdfcb,
    0x3f7fe238, 0x3f7fe471, 0x3f7fe67b, 0x3f7fe85a, 0x3f7fea11, 0x3f7feba6, 0x3f7fed19, 0x3f7fee6f,
    0x3f7fefaa, 0x3f7ff0cd, 0x3f7ff1d9, 0x3f7ff2d0, 0x3f7ff3b5, 0x3f7ff488, 0x3f7ff54c, 0x3f7ff600,
    0x3f7ff6a8, 0x3f7ff743, 0x3f7ff7d4, 0x3f7ff859, 0x3f7ff8d6, 0x3f7ff949, 0x3f7ff9b4, 0x3f7ffa18,
    0x3f7ffa75, 0x3f7ffacc, 0x3f7ffb1c, 0x3f7ffb67, 0x3f7ffbae, 0x3f7ffbef, 0x3f7ffc2c, 0x3f7ffc65,
    0x3f7ffc9b, 0x3f7ffccd, 0x3f7ffcfb, 0x3f7ffd27, 0x3f7ffd50, 0x3f7ffd77, 0x3f7ffd9b, 0x3f7ffdbc,
    0x3f7ffddc, 0x3f7ffdfa, 0x3f7ffe16, 0x3f7ffe30, 0x3f7ffe49, 0x3f7ffe60, 0x3f7ffe76, 0x3f7ffe8a,
    0x3f7ffe9e, 0x3f7ffeb0, 0x3f7ffec1, 0x3f7ffed1, 0x3f7ffee1, 0x3f7ffeef, 0x3f7ffefd, 0x3f7fff0a,
    0x3f7fff16, 0x3f7fff21, 0x3f7fff2c, 0x3f7fff36, 0x3f7fff40, 0x3f7fff49, 0x3f7fff52, 0x3f7fff5a,
    0x3f7fff62, 0x3f7fff69, 0x3f7fff70, 0x3f7fff77, 0x3f7fff7d, 0x3f7fff83, 0x3f7fff89, 0x3f7fff8e,
    0x3f7fff93, 0x3f7fff98, 0x3f7fff9d, 0x3f7fffa1, 0x3f7fffa5, 0x3f7fffa9, 0x3f7fffad, 0x3f7fffb0,
    0x3f7fffac,
};

}  // namespace nordvst::synth::adr_tables
