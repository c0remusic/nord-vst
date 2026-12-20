//! Source of tests/golden/synth_stages_rust.h: nd-matrix-1's ANALOG strip stages, for the C++
//! ports of source/synth/ to be held to them word for word.
//!
//! - SUB OSC 0 (`fw_sub.rs` sub_core): nd-matrix-1's own golden grid (tests_fw_stage_golden8.rs),
//!   then a running oscillator at 2F (dt = f / 2F, i_sy = dt, phase + dt / 2 per sample).
//! - LP24 (`fw_filter.rs` FwFilter, kind Lp4): nd-matrix-1's golden rows (tests_fw_filter_golden.rs),
//!   then rows on the opt-in laws (`fw_cutoff_env.rs` fw_stage_r_of_knob, `fw_filter_law.rs`
//!   resonance_position), one prologue per call of 4 samples.
//! - Amp ADR (`strip_path.rs` StripVoice, `fw_adr_chain.rs`, `fw_adr_law.rs`, `fw_env_settled.rs`):
//!   records from stored knobs on SETTLED_TABLES with the oracle law, a pass every 4 stage samples.
//! - Gain de-zipper (`gain_dezip.rs`): the 0.979 pole once per F frame, and the oracle slew CSV.
//!
//! Some of these are private to nd-matrix-1's synth module, so this is a unit-test module of a
//! COPY of nd-matrix-1, never of the checkout itself. To regenerate:
//!   1. copy crates/nord-core, crates/nord-sharc, docs/research and Cargo.lock of nd-matrix-1 to a
//!      scratch directory, with a workspace Cargo.toml listing those two crates;
//!   2. in the copy, add `#[cfg(test)] mod dump_tmp;` to crates/nord-core/src/synth/mod.rs and copy
//!      this file to crates/nord-core/src/synth/dump_tmp.rs;
//!   3. SYNTH_STAGES_RUST_OUT=<nord-vst>/tests/golden/synth_stages_rust.h \
//!      cargo test --release -p nord-core --lib dump_tmp -- --ignored
use super::fw_cutoff_env::fw_stage_r_of_knob;
use super::fw_filter_law::resonance_position;
use super::fw_knob_laws::{rate_index_for_knob, EnvKnobs};
use super::fw_sub::sub_core;
use super::strip_path::{StripEnvRecords, StripParams, StripVoice};
use super::tests_fw_filter_golden as fgold;
use super::tests_fw_stage_golden8 as sgold;
use super::{
    FwCoefs, FwFilter, FwFilterType, SynthVoice, TablePos, SETTLED_TABLES, SY_FRAME_RATE_HZ,
    SY_GAIN_POLE,
};
use crate::phase_wrap::wrap_pos;
use std::fmt::Write;

const SUB_ROWS: [(f32, f32); 4] = [(261.6256, 0.0), (261.6256, 0.5), (1046.502, 1.0), (7040.0, 0.3)];
const SUB_SAMPLES: usize = 256;
/// (cutoff index in semitones, panel resonance 0..1); a negative index sweeps 30 + call / 2.
const LP_ROWS: [(f32, f32); 7] = [
    (0.0, 0.0),
    (40.0, 0.25),
    (60.0, 0.5),
    (90.0, 0.8),
    (117.0, 1.0),
    (135.0, 0.6),
    (-1.0, 0.7),
];
const LP_CALLS: usize = 128;
/// (attack, decay, release knob, key byte g, pass of the key off).
const ADR_ROWS: [(u8, u8, u8, u8, usize); 4] = [
    (0, 40, 30, 127, 200),
    (40, 64, 50, 64, 3000),
    (20, 127, 10, 10, 1500),
    (70, 20, 0, 100, 100),
];
const ADR_PASSES: usize = 4000;
const GAIN_TARGETS: [f32; 4] = [1.0, 0.25, 0.0, 0.7];
const GAIN_FRAMES: usize = 200;
const SEED: u32 = 0x1234_5678;

/// The seeded LCG both sides compute the same way: one sample in -0.5 .. 0.5.
fn noise(state: &mut u32) -> f32 {
    *state = state.wrapping_mul(1_664_525).wrapping_add(1_013_904_223);
    (*state >> 8) as f32 / 16_777_216.0 - 0.5
}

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

fn bits(v: &[f32]) -> Vec<u32> {
    v.iter().map(|x| x.to_bits()).collect()
}

fn lp_run(r: impl Fn(usize) -> f32, pos: TablePos, xs: &[f32]) -> Vec<u32> {
    let mut f = FwFilter::default();
    let mut out = Vec::with_capacity(xs.len());
    for (c, block) in xs.chunks(4).enumerate() {
        let co = FwCoefs::new(FwFilterType::Lp4, r(c), pos);
        for &x in block {
            out.push(f.process(x, &co, FwFilterType::Lp4).to_bits());
        }
    }
    out
}

#[test]
#[ignore]
fn dump() {
    let mut o = String::new();
    o.push_str(
        "// GENERATED from nd-matrix-1 fw_sub.rs, fw_filter.rs, fw_cutoff_env.rs, fw_filter_law.rs,\n\
         // strip_path.rs / fw_adr_chain.rs / fw_adr_law.rs / fw_env_settled.rs and gain_dezip.rs\n\
         // by tools/ndm1_synth_stages_dump.rs; do not edit. PolyForm Noncommercial 1.0.0.\n\
         // The kSubGrid*, kLpGold* and kGainSlew* inputs are nd-matrix-1's own goldens\n\
         // (tests_fw_stage_golden8.rs, tests_fw_filter_golden.rs, synth-sy-gain-slew.csv).\n\
         #pragma once\n#include <cstdint>\n\nnamespace nordvst::golden::synth_stages {\n\n",
    );

    // SUB OSC 0: the golden grid, then a running oscillator at 2F.
    arr(&mut o, "kSubGridPhase", &sgold::SUB_PHASE);
    arr(&mut o, "kSubGridDt", &sgold::SUB_DT);
    arr(&mut o, "kSubGridShape", &sgold::SUB_SHAPE);
    arr(&mut o, "kSubGridPython", &sgold::SUB_OUT);
    let grid: Vec<f32> = (0..sgold::SUB_OUT.len())
        .map(|i| {
            let dt = f32::from_bits(sgold::SUB_DT[i]);
            sub_core(
                f32::from_bits(sgold::SUB_PHASE[i]),
                dt,
                dt,
                f32::from_bits(sgold::SUB_SHAPE[i]),
            )
        })
        .collect();
    arr(&mut o, "kSubGridRust", &bits(&grid));
    writeln!(o, "inline constexpr int kSubRows = {};", SUB_ROWS.len()).unwrap();
    writeln!(o, "inline constexpr int kSubSamples = {SUB_SAMPLES};").unwrap();
    let (mut dts, mut shapes, mut subs) = (Vec::new(), Vec::new(), Vec::new());
    for (hz, s5) in SUB_ROWS {
        let dt = hz / (2.0 * SY_FRAME_RATE_HZ);
        dts.push(dt.to_bits());
        shapes.push(s5.to_bits());
        let mut u = 0.0f32;
        for _ in 0..SUB_SAMPLES {
            subs.push(sub_core(u, dt, dt, s5).to_bits());
            u = wrap_pos(u + 0.5 * dt, 1.0);
        }
    }
    arr(&mut o, "kSubDt", &dts);
    arr(&mut o, "kSubShape", &shapes);
    arr(&mut o, "kSubOut", &subs);

    // LP24: nd-matrix-1's golden rows (Python model of the stage), then the opt-in laws.
    arr(&mut o, "kLpGoldInput", &fgold::INPUT);
    let (mut w28s, mut rws, mut py, mut rust) = (Vec::new(), Vec::new(), Vec::new(), Vec::new());
    let input: Vec<f32> = fgold::INPUT.iter().map(|&w| f32::from_bits(w)).collect();
    for (row, &(w28, r_word)) in fgold::ROWS.iter().enumerate() {
        w28s.push(w28);
        rws.push(r_word);
        py.extend_from_slice(&fgold::OUTPUT[3 * row]); // lp, bp, hp per row
        rust.extend(lp_run(|_| f32::from_bits(r_word), TablePos::from_word(w28), &input));
    }
    writeln!(o, "inline constexpr int kLpGoldRows = {};", fgold::ROWS.len()).unwrap();
    arr(&mut o, "kLpGoldW28", &w28s);
    arr(&mut o, "kLpGoldR", &rws);
    arr(&mut o, "kLpGoldPython", &py);
    arr(&mut o, "kLpGoldRust", &rust);

    let mut state = SEED;
    let xs: Vec<f32> = (0..4 * LP_CALLS).map(|_| noise(&mut state)).collect();
    writeln!(o, "inline constexpr std::uint32_t kSeed = {SEED:#010x}u;").unwrap();
    writeln!(o, "inline constexpr int kLpRows = {};", LP_ROWS.len()).unwrap();
    writeln!(o, "inline constexpr int kLpCalls = {LP_CALLS};").unwrap();
    let (mut idx, mut res, mut rs, mut coefs, mut outs) =
        (Vec::new(), Vec::new(), Vec::new(), Vec::new(), Vec::new());
    for (knob, r) in LP_ROWS {
        idx.push(knob.to_bits());
        res.push(r.to_bits());
        let pos = TablePos::from_value(resonance_position(r));
        let index = |c: usize| if knob < 0.0 { 30.0 + 0.5 * c as f32 } else { knob };
        for c in 0..LP_CALLS {
            let rr = fw_stage_r_of_knob(index(c), false);
            let co = FwCoefs::new(FwFilterType::Lp4, rr, pos);
            rs.push(rr.to_bits());
            coefs.extend([co.cin.to_bits(), co.g.to_bits(), co.k.to_bits()]);
        }
        outs.extend(lp_run(|c| fw_stage_r_of_knob(index(c), false), pos, &xs));
    }
    arr(&mut o, "kLpIndex", &idx);
    arr(&mut o, "kLpRes", &res);
    arr(&mut o, "kLpR", &rs);
    arr(&mut o, "kLpCoefs", &coefs);
    arr(&mut o, "kLpOut", &outs);

    // Amp ADR: one pass every 4 stage samples (period 2F / (F / 2) = 4), level after each pass.
    writeln!(o, "inline constexpr int kAdrRows = {};", ADR_ROWS.len()).unwrap();
    writeln!(o, "inline constexpr int kAdrPasses = {ADR_PASSES};").unwrap();
    let mut knobs = Vec::new();
    let mut levels = Vec::new();
    for (a, d, r, g, off) in ADR_ROWS {
        knobs.extend([u32::from(a), u32::from(d), u32::from(r), u32::from(g), off as u32]);
        let k = EnvKnobs {
            attack: a,
            decay: d,
            release: r,
        };
        let recs = StripEnvRecords::from_knobs_with(k, 0.0, SETTLED_TABLES)
            .with_oracle_law(rate_index_for_knob(a));
        let p = StripParams {
            amp: recs,
            filter: recs,
            period_frames: 4.0,
        };
        let mut v = StripVoice::with_scaled_amp_attack(rate_index_for_knob(a), g);
        for pass in 0..ADR_PASSES {
            let mut y = 0.0;
            for _ in 0..4 {
                y = v.advance(&p, pass < off).0;
            }
            levels.push(y.to_bits());
        }
    }
    arr(&mut o, "kAdrKnobs", &knobs);
    arr(&mut o, "kAdrLevel", &levels);

    // Gain de-zipper at F: the oracle slew (state 1, target 0.5), then a target sequence from 0.
    let csv = include_str!("../../../../docs/research/data/synth-sy-gain-slew.csv");
    let slew: Vec<f32> = csv
        .lines()
        .skip(1)
        .map(|l| l.split(',').nth(1).unwrap().parse().unwrap())
        .collect();
    arr(&mut o, "kGainSlewOracle", &bits(&slew));
    let mut v = SynthVoice {
        gain_state: 1.0,
        gain_target: 0.5,
        ..SynthVoice::default()
    };
    let slew_rust: Vec<f32> = slew.iter().map(|_| v.smoothed_gain(SY_GAIN_POLE)).collect();
    arr(&mut o, "kGainSlewRust", &bits(&slew_rust));
    writeln!(o, "inline constexpr int kGainFrames = {GAIN_FRAMES};").unwrap();
    arr(&mut o, "kGainTargets", &bits(&GAIN_TARGETS));
    let mut v = SynthVoice {
        gain_state: 0.0,
        ..SynthVoice::default()
    };
    let mut gains = Vec::new();
    for t in GAIN_TARGETS {
        v.gain_target = t;
        for _ in 0..GAIN_FRAMES {
            gains.push(v.smoothed_gain(SY_GAIN_POLE).to_bits());
        }
    }
    arr(&mut o, "kGainOut", &gains);

    o.push_str("\n}  // namespace nordvst::golden::synth_stages\n");
    let path = std::env::var("SYNTH_STAGES_RUST_OUT").expect("SYNTH_STAGES_RUST_OUT");
    std::fs::write(path, o).unwrap();
}
