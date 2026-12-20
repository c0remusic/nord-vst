//! Source of tests/golden/comp_rust.h: nd-matrix-1's own COMP stage, for the C++ unit
//! (source/fx/comp.h) to be held to it word for word.
//!
//! For each setting: the context of `compressor_for_amount_row` (the firmware's gain-law words,
//! the "all" FirmwareFx preset), then FwCompressorStage (fw_stage.rs) on a seeded noise signal
//! whose level steps between loud and quiet, with one `kCmpAmt` move half way made as amp_eq.rs
//! makes it (`set_compressor_amount`, settle = false). The move is made when the stage's input
//! reaches the change, so the stage's 4-frame buffering is taken off exactly; the output is
//! written without that latency.
//!
//! Not built here. To regenerate, in a checkout of nd-matrix-1:
//!   1. copy this file to crates/nord-core/src/fx/comp_tmp.rs
//!   2. add `#[cfg(test)] mod comp_tmp;` to crates/nord-core/src/fx/mod.rs
//!   3. COMP_RUST_OUT=<nord-vst>/tests/golden/comp_rust.h \
//!      cargo test --release -p nord-core --lib dump_comp_reference -- --ignored
//!   4. undo steps 1 and 2.
use super::fw_params::{compressor_for_amount_row, set_compressor_amount};
use super::fw_stage::FwCompressorStage;

const FRAMES: usize = 2048;
/// The frame at which the second amount applies (a multiple of the routine's 4-frame call).
const CHANGE: usize = 1024;
/// Frames per level step of the signal: loud, then quiet, and so on.
const STEP: usize = 192;
const SEED: u32 = 0x2545_F491;

/// The seeded LCG both sides compute the same way: a frame of noise in -0.5 .. 0.5, times 1.8
/// on loud steps and 0.1 on quiet ones.
fn noise(state: &mut u32, n: usize) -> [f32; 2] {
    let gain = if (n / STEP) % 2 == 0 { 1.8f32 } else { 0.1f32 };
    let mut next = || {
        *state = state.wrapping_mul(1_664_525).wrapping_add(1_013_904_223);
        ((*state >> 8) as f32 / 16_777_216.0 - 0.5) * gain
    };
    let l = next();
    [l, next()]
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

fn unit(amount: [i32; 2]) -> String {
    let comp = compressor_for_amount_row(amount[0] as f32);
    let context = *comp.words();
    let mut stage = FwCompressorStage::new(comp);
    let mut state = SEED;
    let mut out = Vec::new();
    for n in 0..FRAMES + 4 {
        if n == CHANGE && amount[1] != amount[0] {
            set_compressor_amount(stage.compressor_mut(), amount[1] as f32, false);
        }
        let x = if n < FRAMES { noise(&mut state, n) } else { [0.0; 2] };
        let y = stage.process_frame(x);
        if n >= 4 {
            out.extend(y.map(f32::to_bits));
        }
    }
    format!(
        "    {{{{{}, {}}}, {{\n        {}\n    }}, {{\n        {}\n    }}}},\n",
        amount[0],
        amount[1],
        hex(&context),
        hex(&out)
    )
}

#[test]
#[ignore]
fn dump_comp_reference() {
    let settings: [[i32; 2]; 7] = [
        [0, 0],
        [32, 32],
        [64, 64],
        [100, 100],
        [127, 127],
        [20, 110],
        [127, 0],
    ];
    let mut s = String::new();
    s.push_str("// GENERATED from nd-matrix-1 FwCompressorStage (fw_stage.rs) with the context of\n");
    s.push_str("// compressor_for_amount_row (fw_params.rs) by tools/ndm1_comp_dump.rs; do not edit.\n");
    s.push_str("// PolyForm Noncommercial 1.0.0. Input: the seeded, level-stepped LCG of the dump.\n");
    s.push_str("#pragma once\n#include <cstdint>\n\nnamespace golden::comp_rust {\n\n");
    s.push_str(&format!("inline constexpr int kFrames = {FRAMES};\n"));
    s.push_str(&format!("inline constexpr int kChange = {CHANGE};\n"));
    s.push_str(&format!("inline constexpr int kStep = {STEP};\n"));
    s.push_str(&format!("inline constexpr std::uint32_t kSeed = {SEED:#010x}u;\n\n"));
    s.push_str("// kCmpAmt before and after kChange; the settled context from c[-0x20] (26 words).\n");
    s.push_str("struct Unit { int amount[2]; std::uint32_t context[26]; std::uint32_t out[2 * kFrames]; };\n");
    s.push_str("inline constexpr Unit kUnits[] = {\n");
    for a in settings {
        s.push_str(&unit(a));
    }
    s.push_str("};\n\n}\n");
    let path = std::env::var("COMP_RUST_OUT").expect("COMP_RUST_OUT");
    std::fs::write(path, s).unwrap();
}
