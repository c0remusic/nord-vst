//! Source of tests/golden/mod2_stage.h: nd-matrix-1's FwLawStage for the wired Mod 2
//! types, dumped for four settings at three host rates each, plus one long VIBE case
//! (8192 frames at rate 127: its parabola reaches the clip after about 3600).
//!
//! Not built here. To regenerate, in a checkout of nd-matrix-1:
//!   1. copy this file to crates/nord-core/src/fx/golden_tmp.rs
//!   2. add `#[cfg(test)] mod golden_tmp;` to crates/nord-core/src/fx/mod.rs
//!   3. MOD2_STAGE_OUT=<nord-vst>/tests/golden/mod2_stage.h \
//!      cargo test --release -p nord-core --lib dump_mod2_stage_reference -- --ignored
//!   4. undo steps 1 and 2.
use super::fw_mod2_law_stage::FwLawStage;
use super::fw_mod2::FwMod2Stage;
use super::fw_vibe_stage::FwVibeStage;

/// One case as C++: the stage built at (rate, amount, fs), its context, and `frames` output frames.
fn case(ty: u8, rate: u32, amount: u32, fs: f32, frames: usize) -> String {
    // CHOR (4, 5) and VIBE (6, 7) have stages of their own; the others are FwLawStage's.
    let (ctx, mut step): (Vec<u32>, Box<dyn FnMut([f32; 2]) -> [f32; 2]>) = if matches!(ty, 4 | 5) {
        let mut st = FwMod2Stage::new(ty == 5, rate, amount, fs);
        (st.core().words().to_vec(), Box::new(move |f| st.process_frame(f)))
    } else if matches!(ty, 6 | 7) {
        let mut st = FwVibeStage::new(rate, amount, fs);
        (st.state().ctx.to_vec(), Box::new(move |f| st.process_frame(f)))
    } else {
        let mut st = FwLawStage::new(ty, rate, amount, fs).unwrap();
        (st.state().1.ctx.to_vec(), Box::new(move |f| st.process_frame(f)))
    };
    let mut out = Vec::with_capacity(2 * frames);
    for i in 0..frames {
        let f = step([((i as f32) * 0.05).sin(), ((i as f32) * 0.031).cos()]);
        out.push(f[0].to_bits());
        out.push(f[1].to_bits());
    }
    let hex = |v: &[u32]| v.iter().map(|w| format!("{w:#010x}")).collect::<Vec<_>>().chunks(8).map(|c| c.join(", ")).collect::<Vec<_>>().join(",\n        ");
    format!("    {{{ty}, {rate}, {amount}, {fs:.1}f, {{\n        {}\n    }}, {{\n        {}\n    }}}},\n", hex(&ctx), hex(&out))
}

#[test]
#[ignore]
fn dump_mod2_stage_reference() {
    let settings: [(u32, u32, f32); 4] = [(0, 0, 48_000.0), (64, 64, 48_000.0), (127, 127, 44_100.0), (30, 100, 96_000.0)];
    let frames = 2048usize;
    let long = 8192usize;
    let mut s = String::new();
    s.push_str("// GENERATED from nd-matrix-1 FwLawStage (fw_mod2_law_stage.rs), FwMod2Stage and FwVibeStage by a one-off dump; do not edit.\n");
    s.push_str("// PolyForm Noncommercial 1.0.0. Input frame i: [sin(0.05 i), cos(0.031 i)].\n");
    s.push_str("#pragma once\n#include <cstdint>\n\nnamespace golden::mod2_stage {\n\n");
    s.push_str(&format!("inline constexpr int kFrames = {frames};\ninline constexpr int kLongFrames = {long};\n"));
    s.push_str("template <int N> struct CaseOf { int type; int rate; int amount; float rate_hz; std::uint32_t context[75]; std::uint32_t out[2 * N]; };\n");
    s.push_str("using Case = CaseOf<kFrames>;\n\ninline constexpr Case kCases[] = {\n");
    for t in 0u8..12 {
        for &(r, a, f) in &settings {
            s.push_str(&case(t, r, a, f, frames));
        }
    }
    s.push_str("};\n\n// VIBE long enough for its parabola to reach the clip.\ninline constexpr CaseOf<kLongFrames> kLong[] = {\n");
    s.push_str(&case(6, 127, 127, 48_000.0, long));
    s.push_str("};\n\n}\n");
    std::fs::write(std::env::var("MOD2_STAGE_OUT").unwrap(), s).unwrap();
}
