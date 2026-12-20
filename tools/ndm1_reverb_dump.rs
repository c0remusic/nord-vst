//! Source of tests/golden/reverb_rust.h: nd-matrix-1's own REVERB stages, for the C++ unit
//! (source/fx/reverb.h) and routines (spring.h, rvbm.h) to be held to them word for word.
//!
//! Three parts, all on the f32 path the engine runs unless said otherwise:
//!   - units: for each setting, the stage reverb.rs builds (FwReverbF32 or FwReverbMultiF32, the
//!     amount settled, the colour set) on two seeded noise bursts, at 0 and at CHANGE, with the amount, the
//!     colour or the type moved half way as reverb.rs moves them (set_amount(ui, false),
//!     set_color, set_type then set_amount(ui, true); a Spring type change builds anew). The
//!     stage runs process_block4, so the 4-frame buffering of process_frame is not there.
//!   - golden hashes: the FNV-1a hash (-0 as +0) of the f32 output of every golden scenario of
//!     tests_fw_rvb_golden.rs and tests_fw_rvbm_golden.rs, whose 40-bit output nd-matrix-1
//!     checks against the oracle and whose f32 output it measures against the 40-bit one.
//!   - the 40-bit output of the noise scenarios tests_fw_rvbm_golden.rs measures the f32 path
//!     against (types 2, 5, 8, 11), for that measure to be made on the C++ port. Its 600 calls
//!     end before the first tap of every type (848 calls and more), so they hold the dry path
//!     only; the dump takes the last 600 of the 3600 golden calls, where the wet path is.
//!
//! Not built here. To regenerate, in a checkout of nd-matrix-1:
//!   1. copy this file to crates/nord-core/src/fx/reverb_tmp.rs
//!   2. add `#[cfg(test)] mod reverb_tmp;` to crates/nord-core/src/fx/mod.rs
//!   3. REVERB_RUST_OUT=<nord-vst>/tests/golden/reverb_rust.h \
//!      cargo test --release -p nord-core --lib dump_reverb_reference -- --ignored
//!   4. undo steps 1 and 2.
use super::fw_ext40::{Fp, E40};
use super::fw_reverb::Reverb;
use super::fw_rvbm::ReverbMulti;
use super::tests_fw_rvb_golden_data::GOLDEN as SPRING;
use super::tests_fw_rvbm_golden::{fnv, run as run_multi};
use super::tests_fw_rvbm_golden_data::GOLDEN as MULTI;

type Frame = [f32; 2];

/// Long enough for the last first tap, Cathedral's at 3025 calls, to sound.
const FRAMES: usize = 14336;
/// Frames of each noise burst, from 0 and from CHANGE; silence between.
const BURST: usize = 1024;
/// The frame from which the second setting applies (a multiple of the 4-frame call).
const CHANGE: usize = 7168;
const SEED: u32 = 0x2545_F491;
/// tests_fw_rvbm_golden.rs f32_path_follows_the_e40_path_closely: 600 calls, here the last 600
/// of the golden window.
const E40_CALLS: usize = 600;
const E40_FROM: usize = 3000;

/// xorshift32 noise in [-0.25, 0.25), the golden tests' generator.
fn noise(s: &mut u32) -> f32 {
    *s ^= *s << 13;
    *s ^= *s >> 17;
    *s ^= *s << 5;
    ((*s >> 8) as f32 - 8_388_608.0) / 33_554_432.0
}

fn signal() -> Vec<f32> {
    let mut s = SEED;
    (0..2 * FRAMES)
        .map(|k| if k % (2 * CHANGE) < 2 * BURST { noise(&mut s) } else { 0.0 })
        .collect()
}

fn hex(v: &[u32]) -> String {
    v.iter()
        .map(|w| format!("{w:#010x}"))
        .collect::<Vec<_>>()
        .chunks(8)
        .map(|c| c.join(", "))
        .collect::<Vec<_>>()
        .join(",\n        ")
}

enum Stage {
    Spring(Box<Reverb<f32>>),
    Multi(Box<ReverbMulti<f32>>),
}

/// reverb.rs: the stage of `t` at amount `ui`, colour `color`.
fn build(t: usize, ui: f32, color: usize) -> Stage {
    if t < 2 {
        let mut r = Box::new(Reverb::<f32>::new(t));
        r.set_amount(ui, true);
        Stage::Spring(r)
    } else {
        let mut r = Box::new(ReverbMulti::<f32>::new(t).expect("a captured type"));
        r.set_amount(ui, true);
        r.set_color(color);
        Stage::Multi(r)
    }
}

/// `[kRvbType, kRvbColor, kRvbAmt]` before and after CHANGE.
fn unit(a: [usize; 3], b: [usize; 3]) -> String {
    let x = signal();
    let mut stage = build(a[0], a[2] as f32, a[1]);
    let mut out = Vec::with_capacity(2 * FRAMES);
    for n in (0..FRAMES).step_by(4) {
        let [t, color, amount] = if n < CHANGE { a } else { b };
        let ui = amount as f32;
        if n == CHANGE && b[0] != a[0] {
            match &mut stage {
                Stage::Multi(r) if b[0] >= 2 => {
                    assert!(r.set_type(t));
                    r.set_amount(ui, true);
                }
                _ => stage = build(t, ui, color),
            }
        }
        let mut f: [Frame; 4] = std::array::from_fn(|i| [x[2 * (n + i)], x[2 * (n + i) + 1]]);
        match &mut stage {
            Stage::Spring(r) => {
                r.set_amount(ui, false);
                r.process_block4(&mut f);
            }
            Stage::Multi(r) => {
                if r.color() != color {
                    r.set_color(color);
                }
                r.set_amount(ui, false);
                r.process_block4(&mut f);
            }
        }
        out.extend(f.iter().flatten().map(|v| v.to_bits()));
    }
    format!(
        "    {{{{{}, {}, {}}}, {{{}, {}, {}}}, {{\n        {}\n    }}}},\n",
        a[0],
        a[1],
        a[2],
        b[0],
        b[1],
        b[2],
        hex(&out)
    )
}

/// tests_fw_rvb_golden.rs run: the Spring golden scenario on the format `F`.
fn run_spring<F: Fp>(k: usize) -> Vec<u32> {
    let g = &SPRING[k];
    let mut r = Reverb::<F>::new(g.rvb_type);
    r.set_amount_words(f32::from_bits(g.send), f32::from_bits(g.dry), true);
    let mut s = SEED;
    let mut out = Vec::new();
    for call in 0..super::tests_fw_rvb_golden_data::CALLS {
        let mut f = [[0.0f32; 2]; 4];
        for (i, v) in f.iter_mut().flatten().enumerate() {
            *v = if g.noise {
                noise(&mut s)
            } else {
                f32::from(call == 0 && i < 2)
            };
        }
        r.process_block4(&mut f);
        out.extend(f.iter().flatten().map(|v| v.to_bits()));
    }
    out
}

#[test]
#[ignore]
fn dump_reverb_reference() {
    let units: [([usize; 3], [usize; 3]); 8] = [
        ([0, 0, 127], [0, 0, 127]),
        ([1, 0, 64], [1, 0, 100]),
        ([2, 0, 127], [2, 0, 127]),
        ([5, 1, 90], [5, 1, 30]),
        ([7, 2, 64], [7, 1, 64]),
        ([11, 1, 100], [11, 1, 0]),
        ([4, 0, 80], [7, 0, 80]),
        ([10, 2, 100], [2, 1, 127]),
    ];
    let mut s = String::new();
    s.push_str("// GENERATED from nd-matrix-1 FwReverbF32 / FwReverbMultiF32 (fw_reverb.rs, fw_rvbm.rs)\n");
    s.push_str("// as reverb.rs drives them, by tools/ndm1_reverb_dump.rs; do not edit.\n");
    s.push_str("// PolyForm Noncommercial 1.0.0. Input: the seeded xorshift32 bursts of the dump.\n");
    s.push_str("#pragma once\n#include <cstdint>\n\nnamespace golden::reverb_rust {\n\n");
    s.push_str(&format!("inline constexpr int kFrames = {FRAMES};\n"));
    s.push_str(&format!("inline constexpr int kBurst = {BURST};\n"));
    s.push_str(&format!("inline constexpr int kChange = {CHANGE};\n"));
    s.push_str(&format!("inline constexpr std::uint32_t kSeed = {SEED:#010x}u;\n\n"));
    s.push_str("// {kRvbType, kRvbColor, kRvbAmt} before and after kChange; the output words.\n");
    s.push_str("struct Unit { int before[3]; int after[3]; std::uint32_t out[2 * kFrames]; };\n");
    s.push_str("inline constexpr Unit kUnits[] = {\n");
    for (a, b) in units {
        s.push_str(&unit(a, b));
    }
    s.push_str("};\n\n");

    s.push_str("// FNV-1a (-0 as +0) of the f32 output of each golden scenario, in the order of\n");
    s.push_str("// golden::reverb::kSpring and kMulti.\n");
    let spring: Vec<String> = (0..SPRING.len())
        .map(|k| format!("{:#018x}ull", fnv(run_spring::<f32>(k))))
        .collect();
    s.push_str(&format!(
        "inline constexpr std::uint64_t kSpringHash[{}] = {{\n    {},\n}};\n",
        spring.len(),
        spring.join(",\n    ")
    ));
    let multi: Vec<String> = MULTI
        .iter()
        .map(|g| format!("{:#018x}ull", fnv(run_multi::<f32>(g, g.calls).into_iter().flatten())))
        .collect();
    s.push_str(&format!(
        "inline constexpr std::uint64_t kMultiHash[{}] = {{\n    {},\n}};\n\n",
        multi.len(),
        multi.join(",\n    ")
    ));

    s.push_str("// The 40-bit output of the noise scenarios of types 2, 5, 8 and 11, calls kE40From on.\n");
    s.push_str(&format!("inline constexpr int kE40From = {E40_FROM};\n"));
    s.push_str(&format!("inline constexpr int kE40Calls = {E40_CALLS};\n"));
    s.push_str("struct E40 { int type; std::uint32_t out[8 * kE40Calls]; };\n");
    s.push_str("inline constexpr E40 kE40[] = {\n");
    for g in MULTI.iter().filter(|g| g.noise && g.rvb_type % 3 == 2) {
        let all = run_multi::<E40>(g, E40_FROM + E40_CALLS);
        let w: Vec<u32> = all[E40_FROM..].iter().flatten().copied().collect();
        s.push_str(&format!("    {{{}, {{\n        {}\n    }}}},\n", g.rvb_type, hex(&w)));
    }
    s.push_str("};\n\n}\n");
    let path = std::env::var("REVERB_RUST_OUT").expect("REVERB_RUST_OUT");
    std::fs::write(path, s).unwrap();
}
