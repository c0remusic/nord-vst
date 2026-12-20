//! Source of tests/golden/synth_shapes_rust.h: nd-matrix-1's ANALOG SHAPE and SHAPE SINE stages,
//! for the C++ ports of source/synth/shapes.h to be held to them word for word.
//!
//! For each of SHAPE 0, 2, 3, 4 and SHAPE SINE 0..5: nd-matrix-1's own golden grid (its Python
//! bit-exact model, tests_fw_shape_golden.rs and tests_fw_stage_golden2/3/4/5/9.rs), with the
//! sample nd-matrix-1's Rust gives on it, called as nd-matrix-1's own test calls it; then a
//! running stage at 2F (dt = f / 2F, i_sy = dt, phase + dt per sample), through the dispatcher
//! nd-matrix-1 plays (`FwStageState::sample`, `fw_shape_wave` for SHAPE 0). Both take the pitch in
//! Hz and divide it by SY_FRAME_RATE_HZ; `freq_for` picks the Hz word whose quotient is i_sy.
//!
//! Some of these are private to nd-matrix-1's synth module, so this is a unit-test module of a
//! COPY of nd-matrix-1, never of the checkout itself. To regenerate:
//!   1. copy crates/nord-core, crates/nord-sharc, docs/research and Cargo.lock of nd-matrix-1 to a
//!      scratch directory, with a workspace Cargo.toml listing those two crates;
//!   2. in the copy, add `#[cfg(test)] mod dump_shapes_tmp;` to crates/nord-core/src/synth/mod.rs
//!      and copy this file to crates/nord-core/src/synth/dump_shapes_tmp.rs;
//!   3. SYNTH_SHAPES_RUST_OUT=<nord-vst>/tests/golden/synth_shapes_rust.h \
//!      cargo test --release -p nord-core --lib dump_shapes_tmp -- --ignored
use super::fw_shape34::{shape3_core, shape4_core};
use super::fw_sine3::shape_sine3_core;
use super::fw_sine_hp::shape_sine_hp_core;
use super::fw_sine_warps::{shape_sine_fold, shape_sine_gain, shape_sine_res, shape_sine_wave};
use super::tests_fw_shape_golden as g0;
use super::tests_fw_stage_golden2 as g2;
use super::tests_fw_stage_golden3 as g3;
use super::tests_fw_stage_golden4 as g4;
use super::tests_fw_stage_golden5 as g5;
use super::tests_fw_stage_golden9 as g9;
use super::{fw_shape_wave, FwStage, FwStageState, SY_FRAME_RATE_HZ};
use crate::phase_wrap::wrap_pos;
use std::fmt::Write;

/// (pitch Hz, shape word) of the running rows.
const ROWS: [(f32, f32); 5] = [
    (261.6256, 0.0),
    (261.6256, 0.5),
    (1046.502, 1.0),
    (7040.0, 0.3),
    (110.0, 0.05),
];
const SAMPLES: usize = 256;

fn hex(v: &[u32]) -> String {
    v.iter()
        .map(|w| format!("{w:#010x}"))
        .collect::<Vec<_>>()
        .chunks(8)
        .map(|c| c.join(", "))
        .collect::<Vec<_>>()
        .join(",\n    ")
}

fn arr(out: &mut String, name: &str, v: &[u32]) {
    writeln!(
        out,
        "inline constexpr std::uint32_t {name}[{}] = {{\n    {}}};",
        v.len(),
        hex(v)
    )
    .unwrap();
}

/// The Hz word f with f / SY_FRAME_RATE_HZ == i_sy exactly, so the dispatcher sees i_sy.
fn freq_for(i_sy: f32) -> f32 {
    let mut f = i_sy * SY_FRAME_RATE_HZ;
    for _ in 0..64 {
        let q = f / SY_FRAME_RATE_HZ;
        if q == i_sy {
            return f;
        }
        f = f32::from_bits(if q < i_sy { f.to_bits() + 1 } else { f.to_bits() - 1 });
    }
    panic!("no Hz word for i_sy {i_sy}");
}

/// One stage: its name, nd-matrix-1's golden grid (phase, increment, shape, Python model), the
/// Rust sample on a grid point and the dispatcher stage of the running rows.
struct Stage {
    name: &'static str,
    phase: &'static [u32],
    inc: &'static [u32],
    shape: &'static [u32],
    python: &'static [u32],
    grid: fn(f32, f32, f32) -> f32,
    /// the dispatcher's stage of the running rows; None: fw_shape_wave (SHAPE 0)
    stage: Option<FwStage>,
}

fn square_grid(p: f32, dt: f32, s: f32) -> f32 {
    // laws.rs square_wave(p, dt, dt, s), private to fw_stages: reached through the dispatcher
    FwStageState::default().sample(FwStage::ShapeSquare, p, dt, freq_for(dt), s)
}

#[test]
#[ignore]
fn dump() {
    let stages: [Stage; 10] = [
        Stage {
            name: "Shape0",
            phase: &g0::SHAPE_PHASE,
            inc: &g0::SHAPE_INC,
            shape: &g0::SHAPE_SHAPE,
            python: &g0::SHAPE_OUT,
            // as nd-matrix-1's own test calls it: freq = inc * SY
            grid: |p, inc, s| fw_shape_wave(p, inc, inc * SY_FRAME_RATE_HZ, s),
            stage: None,
        },
        Stage {
            name: "Shape2",
            phase: &g2::SQUARE_PHASE,
            inc: &g2::SQUARE_DT,
            shape: &g2::SQUARE_SHAPE,
            python: &g2::SQUARE_OUT,
            grid: square_grid,
            stage: Some(FwStage::ShapeSquare),
        },
        Stage {
            name: "Shape3",
            phase: &g9::SH3_PHASE,
            inc: &g9::SH3_DT,
            shape: &g9::SH3_SHAPE,
            python: &g9::SH3_OUT,
            grid: |p, dt, s| shape3_core(p, dt, s),
            stage: Some(FwStage::Shape3),
        },
        Stage {
            name: "Shape4",
            phase: &g9::SH4_PHASE,
            inc: &g9::SH4_DT,
            shape: &g9::SH4_SHAPE,
            python: &g9::SH4_OUT,
            grid: |p, dt, s| shape4_core(p, dt, dt, s),
            stage: Some(FwStage::Shape4),
        },
        Stage {
            name: "Sine0",
            phase: &g2::SSINE_PHASE,
            inc: &g2::SSINE_DT,
            shape: &g2::SSINE_SHAPE,
            python: &g2::SSINE_OUT,
            grid: shape_sine_wave,
            stage: Some(FwStage::ShapeSine),
        },
        Stage {
            name: "Sine1",
            phase: &g3::SSF_PHASE,
            inc: &g3::SSF_DT,
            shape: &g3::SSF_SHAPE,
            python: &g3::SSF_OUT,
            grid: shape_sine_fold,
            stage: Some(FwStage::ShapeSineFold),
        },
        Stage {
            name: "Sine2",
            phase: &g3::SSG_PHASE,
            inc: &g3::SSG_DT,
            shape: &g3::SSG_SHAPE,
            python: &g3::SSG_OUT,
            grid: shape_sine_gain,
            stage: Some(FwStage::ShapeSineGain),
        },
        Stage {
            name: "Sine3",
            phase: &g5::SS3_PHASE,
            inc: &g5::SS3_DT,
            shape: &g5::SS3_SHAPE,
            python: &g5::SS3_OUT,
            grid: shape_sine3_core,
            stage: Some(FwStage::ShapeSine3),
        },
        Stage {
            name: "Sine4",
            phase: &g4::SSH_PHASE,
            inc: &g4::SSH_DT,
            shape: &g4::SSH_SHAPE,
            python: &g4::SSH_OUT,
            // the grid is the stage before its output high pass, as nd-matrix-1's test
            grid: shape_sine_hp_core,
            stage: Some(FwStage::ShapeSineHp),
        },
        Stage {
            name: "Sine5",
            phase: &g3::SSR_PHASE,
            inc: &g3::SSR_DT,
            shape: &g3::SSR_SHAPE,
            python: &g3::SSR_OUT,
            grid: shape_sine_res,
            stage: Some(FwStage::ShapeSineRes),
        },
    ];

    let mut o = String::new();
    o.push_str(
        "// GENERATED from nd-matrix-1 fw_shape.rs, fw_stages (laws.rs square_wave), fw_shape34.rs,\n\
         // fw_sine_warps.rs, fw_sine3.rs and fw_sine_hp.rs by tools/ndm1_synth_shapes_dump.rs;\n\
         // do not edit. PolyForm Noncommercial 1.0.0. The k*Grid{Phase,Inc,Shape,Python} words are\n\
         // nd-matrix-1's own goldens (tests_fw_shape_golden.rs, tests_fw_stage_golden2/3/4/5/9.rs).\n\
         // kRun*: stages in the order Shape0, Shape2, Shape3, Shape4, Sine0 .. Sine5.\n\
         #pragma once\n#include <cstdint>\n\nnamespace nordvst::golden::synth_shapes {\n\n",
    );

    for st in &stages {
        let n = st.python.len();
        assert!(st.phase.len() == n && st.inc.len() == n && st.shape.len() == n);
        arr(&mut o, &format!("k{}GridPhase", st.name), st.phase);
        arr(&mut o, &format!("k{}GridInc", st.name), st.inc);
        arr(&mut o, &format!("k{}GridShape", st.name), st.shape);
        arr(&mut o, &format!("k{}GridPython", st.name), st.python);
        let rust: Vec<u32> = (0..n)
            .map(|i| {
                (st.grid)(
                    f32::from_bits(st.phase[i]),
                    f32::from_bits(st.inc[i]),
                    f32::from_bits(st.shape[i]),
                )
                .to_bits()
            })
            .collect();
        arr(&mut o, &format!("k{}GridRust", st.name), &rust);
    }

    writeln!(o, "inline constexpr int kStages = {};", stages.len()).unwrap();
    writeln!(o, "inline constexpr int kRunRows = {};", ROWS.len()).unwrap();
    writeln!(o, "inline constexpr int kRunSamples = {SAMPLES};").unwrap();
    let (mut dts, mut shapes, mut outs) = (Vec::new(), Vec::new(), Vec::new());
    for (hz, s) in ROWS {
        dts.push((hz / (2.0 * SY_FRAME_RATE_HZ)).to_bits());
        shapes.push(s.to_bits());
    }
    for st in &stages {
        for r in 0..ROWS.len() {
            let dt = f32::from_bits(dts[r]);
            let s = f32::from_bits(shapes[r]);
            let freq = freq_for(dt);
            let mut state = FwStageState::default();
            let mut t = 0.0f32;
            for _ in 0..SAMPLES {
                let y = match st.stage {
                    Some(k) => state.sample(k, t, dt, freq, s),
                    None => fw_shape_wave(t, dt, freq, s),
                };
                outs.push(y.to_bits());
                t = wrap_pos(t + dt, 1.0);
            }
        }
    }
    arr(&mut o, "kRunDt", &dts);
    arr(&mut o, "kRunShape", &shapes);
    arr(&mut o, "kRunOut", &outs);

    o.push_str("\n}  // namespace nordvst::golden::synth_shapes\n");
    let path = std::env::var("SYNTH_SHAPES_RUST_OUT").expect("SYNTH_SHAPES_RUST_OUT");
    std::fs::write(path, o).unwrap();
}
