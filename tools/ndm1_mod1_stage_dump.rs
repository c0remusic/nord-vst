//! Source of tests/golden/mod1_stage.h: nd-matrix-1's Mod 1 stages for every kFx1Type,
//! FwMod1Stage (A-PAN 0, 1 and TREM 2, 3) and FwMod1Rest (RM, A-WAH, WAH, PUMP, 4 to 11),
//! dumped for four settings at three host rates.
//!
//! Not built here. To regenerate, in a checkout of nd-matrix-1:
//!   1. copy this file to crates/nord-core/src/fx/golden_tmp.rs
//!   2. add `#[cfg(test)] mod golden_tmp;` to crates/nord-core/src/fx/mod.rs
//!   3. MOD1_STAGE_OUT=<nord-vst>/tests/golden/mod1_stage.h \
//!      cargo test --release -p nord-core --lib dump_mod1_stage_reference -- --ignored
//!   4. undo steps 1 and 2.
use super::fw_mod1::{FwMod1Stage, Mod1Shape};
use super::fw_mod1_rest::FwMod1Rest;

/// One case as C++: the stage built at (rate, amount, fs), its context (75 words from c[-32];
/// A-PAN's and TREM's own words only, without the pass pointer the live install adds), its
/// latency in frames and `frames` output frames.
fn case(ty: u8, rate: u32, amount: u32, fs: f32, frames: usize) -> String {
    let mut ctx = vec![0u32; 75];
    let (latency, mut step): (usize, Box<dyn FnMut([f32; 2]) -> [f32; 2]>) = if ty < 4 {
        let shape = if ty < 2 { Mod1Shape::AutoPan } else { Mod1Shape::Tremolo };
        let mut st = FwMod1Stage::new(shape, ty % 2 == 1, rate, amount, fs);
        let (_, mut words) = st.live_words();
        words.pop(); // the pass pointer
        for (o, w) in words {
            ctx[(o + 0x20) as usize] = w;
        }
        (4, Box::new(move |f| st.process_frame(f)))
    } else {
        let mut st = FwMod1Rest::new(ty, rate, amount, fs).unwrap();
        ctx.copy_from_slice(&st.state().1.ctx[..75]);
        (2, Box::new(move |f| st.process_frame(f)))
    };
    let mut out = Vec::with_capacity(2 * frames);
    for i in 0..frames {
        let f = step([((i as f32) * 0.05).sin(), ((i as f32) * 0.031).cos()]);
        out.push(f[0].to_bits());
        out.push(f[1].to_bits());
    }
    let hex = |v: &[u32]| v.iter().map(|w| format!("{w:#010x}")).collect::<Vec<_>>().chunks(8).map(|c| c.join(", ")).collect::<Vec<_>>().join(",\n        ");
    format!("    {{{ty}, {rate}, {amount}, {fs:.1}f, {latency}, {{\n        {}\n    }}, {{\n        {}\n    }}}},\n", hex(&ctx), hex(&out))
}

#[test]
#[ignore]
fn dump_mod1_stage_reference() {
    let settings: [(u32, u32, f32); 4] = [(0, 0, 48_000.0), (64, 64, 48_000.0), (127, 127, 44_100.0), (30, 100, 96_000.0)];
    let frames = 2048usize;
    let mut s = String::new();
    s.push_str("// GENERATED from nd-matrix-1 FwMod1Stage (fw_mod1.rs) and FwMod1Rest (fw_mod1_rest.rs) by a one-off dump; do not edit.\n");
    s.push_str("// PolyForm Noncommercial 1.0.0. Input frame i: [sin(0.05 i), cos(0.031 i)].\n");
    s.push_str("#pragma once\n#include <cstdint>\n\nnamespace golden::mod1_stage {\n\n");
    s.push_str(&format!("inline constexpr int kFrames = {frames};\n"));
    s.push_str("struct Case { int type; int rate; int amount; float rate_hz; int latency; std::uint32_t context[75]; std::uint32_t out[2 * kFrames]; };\n");
    s.push_str("\ninline constexpr Case kCases[] = {\n");
    for t in 0u8..12 {
        for &(r, a, f) in &settings {
            s.push_str(&case(t, r, a, f, frames));
        }
    }
    s.push_str("};\n\n}\n");
    std::fs::write(std::env::var("MOD1_STAGE_OUT").unwrap(), s).unwrap();
}
