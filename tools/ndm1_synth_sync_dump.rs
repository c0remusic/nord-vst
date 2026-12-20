//! Source of tests/golden/synth_sync_rust.h: nd-matrix-1's ANALOG SYNC stages, their ratio table
//! and the osc envelope's ENV AMT laws, for the C++ ports of source/synth/sync.h and osc_env.h to
//! be held to them word for word.
//!
//! For each of SYNC 1, 2, 3 (waves 3..5), 6, 7, 8: nd-matrix-1's own golden grid (its Python
//! bit-exact model, tests_fw_stage_golden5/6/7.rs), with the sample nd-matrix-1's Rust gives on
//! it, called as nd-matrix-1's own test calls it (the core, before any output high pass); then a
//! running stage at 2F (dt = f / 2F, i_sy = dt, phase + dt per sample) through the dispatcher
//! nd-matrix-1 plays (`FwStageState::sample`). Then the table, `sync_ratio` on a shape grid, and
//! `osc_env_dsp_word` / `osc_env_pitch_semitones` on a step grid, with the ARM words and oracle
//! pitch rows nd-matrix-1 checks them on (docs/research/data/morph-fw-osc-env-dst.csv,
//! synth-osc-env-pitch-oracle.csv).
//!
//! Some of these are private to nd-matrix-1's synth module, so this is a unit-test module of a
//! COPY of nd-matrix-1, never of the checkout itself. To regenerate:
//!   1. copy crates/nord-core, crates/nord-sharc, docs/research and Cargo.lock of nd-matrix-1 to a
//!      scratch directory, with a workspace Cargo.toml listing those two crates;
//!   2. in the copy, add `#[cfg(test)] mod dump_sync_tmp;` to crates/nord-core/src/synth/mod.rs
//!      and copy this file to crates/nord-core/src/synth/dump_sync_tmp.rs;
//!   3. SYNTH_SYNC_RUST_OUT=<nord-vst>/tests/golden/synth_sync_rust.h \
//!      cargo test --release -p nord-core --lib dump_sync_tmp -- --ignored
use super::fw_sync::{sync2_core, sync_ratio};
use super::fw_sync1::sync1_core;
use super::fw_sync3::sync3_core;
use super::fw_sync6::{sync6_core, sync7_core, sync8_core};
use super::fw_sync_table::SYNC_TABLE;
use super::tests_fw_stage_golden5 as g5;
use super::tests_fw_stage_golden6 as g6;
use super::tests_fw_stage_golden7 as g7;
use super::{FwStage, FwStageState, SY_FRAME_RATE_HZ};
use crate::phase_wrap::wrap_pos;
use crate::synth_osc_env_word::{osc_env_dsp_word, osc_env_pitch_semitones};
use std::fmt::Write;

/// (pitch Hz, shape word) of the running rows; the last one above 1, on the table's tail.
const ROWS: [(f32, f32); 6] = [
    (261.6256, 0.0),
    (261.6256, 0.5),
    (1046.502, 1.0),
    (7040.0, 0.3),
    (110.0, 0.05),
    (440.0, 1.3),
];
const SAMPLES: usize = 256;
const LEVELS: [f32; 5] = [0.0, 0.25, 0.5, 0.731, 1.0];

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

struct Stage {
    name: &'static str,
    phase: &'static [u32],
    inc: &'static [u32],
    shape: &'static [u32],
    python: &'static [u32],
    grid: fn(f32, f32, f32) -> f32,
    stage: FwStage,
}

fn words(v: impl IntoIterator<Item = f32>) -> Vec<u32> {
    v.into_iter().map(f32::to_bits).collect()
}

#[test]
#[ignore]
fn dump() {
    let stages: [Stage; 6] = [
        Stage { name: "Sync1", phase: &g7::SY1_PHASE, inc: &g7::SY1_DT, shape: &g7::SY1_SHAPE, python: &g7::SY1_OUT, grid: sync1_core, stage: FwStage::Sync1 },
        Stage { name: "Sync2", phase: &g5::SY2_PHASE, inc: &g5::SY2_DT, shape: &g5::SY2_SHAPE, python: &g5::SY2_OUT, grid: sync2_core, stage: FwStage::Sync2 },
        Stage { name: "Sync3", phase: &g6::SY3_PHASE, inc: &g6::SY3_DT, shape: &g6::SY3_SHAPE, python: &g6::SY3_OUT, grid: sync3_core, stage: FwStage::Sync3 },
        Stage { name: "Sync6", phase: &g7::SY6_PHASE, inc: &g7::SY6_DT, shape: &g7::SY6_SHAPE, python: &g7::SY6_OUT, grid: sync6_core, stage: FwStage::Sync6 },
        Stage { name: "Sync7", phase: &g7::SY7_PHASE, inc: &g7::SY7_DT, shape: &g7::SY7_SHAPE, python: &g7::SY7_OUT, grid: sync7_core, stage: FwStage::Sync7 },
        Stage { name: "Sync8", phase: &g7::SY8_PHASE, inc: &g7::SY8_DT, shape: &g7::SY8_SHAPE, python: &g7::SY8_OUT, grid: sync8_core, stage: FwStage::Sync8 },
    ];
    // the dispatcher plays waves 3..5 on one stage
    assert_eq!(FwStage::from_category_wave(2, 4), Some(FwStage::Sync3));
    assert_eq!(FwStage::from_category_wave(2, 5), Some(FwStage::Sync3));

    let mut o = String::new();
    o.push_str(
        "// GENERATED from nd-matrix-1 fw_sync.rs, fw_sync1.rs, fw_sync3.rs, fw_sync6.rs,\n\
         // fw_sync_table.rs, fw_stages (FwStageState::sample) and synth_osc_env_word.rs by\n\
         // tools/ndm1_synth_sync_dump.rs; do not edit. PolyForm Noncommercial 1.0.0. The\n\
         // k*Grid{Phase,Inc,Shape,Python} words are nd-matrix-1's own goldens\n\
         // (tests_fw_stage_golden5/6/7.rs); kArm* and kPitchOracle* its research data rows.\n\
         // kRun*: stages in the order Sync1, Sync2, Sync3, Sync6, Sync7, Sync8.\n\
         #pragma once\n#include <cstdint>\n\nnamespace nordvst::golden::synth_sync {\n\n",
    );

    for st in &stages {
        let n = st.python.len();
        assert!(st.phase.len() == n && st.inc.len() == n && st.shape.len() == n);
        arr(&mut o, &format!("k{}GridPhase", st.name), st.phase);
        arr(&mut o, &format!("k{}GridInc", st.name), st.inc);
        arr(&mut o, &format!("k{}GridShape", st.name), st.shape);
        arr(&mut o, &format!("k{}GridPython", st.name), st.python);
        let rust = words((0..n).map(|i| {
            (st.grid)(
                f32::from_bits(st.phase[i]),
                f32::from_bits(st.inc[i]),
                f32::from_bits(st.shape[i]),
            )
        }));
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
                outs.push(state.sample(st.stage, t, dt, freq, s).to_bits());
                t = wrap_pos(t + dt, 1.0);
            }
        }
    }
    arr(&mut o, "kRunDt", &dts);
    arr(&mut o, "kRunShape", &shapes);
    arr(&mut o, "kRunOut", &outs);

    // the table and the ratio law, shapes -0.5 .. 2.5 by 1/512 (the nodes, the midpoints, both ends)
    arr(&mut o, "kTable", &SYNC_TABLE);
    let ratio_shapes: Vec<f32> = (-256..=1280).map(|k| k as f32 / 512.0).collect();
    arr(&mut o, "kRatioShape", &words(ratio_shapes.iter().copied()));
    arr(&mut o, "kRatio", &words(ratio_shapes.iter().map(|&s| sync_ratio(s))));

    // the ENV AMT laws, steps -62 .. 62 by 1/8
    let steps: Vec<f32> = (-496..=496).map(|k| k as f32 / 8.0).collect();
    arr(&mut o, "kAmtSteps", &words(steps.iter().copied()));
    arr(&mut o, "kAmtWordCtrl", &words(steps.iter().map(|&x| osc_env_dsp_word(x, false))));
    arr(&mut o, "kAmtWordPitch", &words(steps.iter().map(|&x| osc_env_dsp_word(x, true))));
    arr(&mut o, "kLevels", &words(LEVELS));
    let mut pitch = Vec::new();
    for &x in &steps {
        for l in LEVELS {
            pitch.push(osc_env_pitch_semitones(x, l).to_bits());
        }
    }
    arr(&mut o, "kAmtPitch", &pitch);

    // nd-matrix-1's research rows: the ARM words (dst, x, word, steps) and the oracle pitch
    let csv = include_str!("../../../../docs/research/data/morph-fw-osc-env-dst.csv");
    let (mut dst, mut x, mut word, mut st) = (Vec::new(), Vec::new(), Vec::new(), Vec::new());
    for l in csv.lines().skip(1) {
        let c: Vec<&str> = l.split(',').collect();
        dst.push(c[1].parse::<u32>().unwrap());
        x.push(c[2].parse::<f32>().unwrap().to_bits());
        word.push(u32::from_str_radix(c[3].trim_start_matches("0x"), 16).unwrap());
        st.push(c[4].parse::<f32>().unwrap().to_bits());
    }
    arr(&mut o, "kArmDst", &dst);
    arr(&mut o, "kArmSteps", &x);
    arr(&mut o, "kArmWord", &word);
    arr(&mut o, "kArmDspSteps", &st);
    let csv = include_str!("../../../../docs/research/data/synth-osc-env-pitch-oracle.csv");
    let (mut w, mut l, mut p) = (Vec::new(), Vec::new(), Vec::new());
    for line in csv.lines().skip(1) {
        let c: Vec<f32> = line.split(',').map(|v| v.parse().unwrap()).collect();
        w.push(c[0].to_bits());
        l.push(c[1].to_bits());
        p.push(c[2].to_bits());
    }
    arr(&mut o, "kPitchOracleWord", &w);
    arr(&mut o, "kPitchOracleLevel", &l);
    arr(&mut o, "kPitchOracleSt", &p);

    o.push_str("\n}  // namespace nordvst::golden::synth_sync\n");
    let path = std::env::var("SYNTH_SYNC_RUST_OUT").expect("SYNTH_SYNC_RUST_OUT");
    std::fs::write(path, o).unwrap();
}
