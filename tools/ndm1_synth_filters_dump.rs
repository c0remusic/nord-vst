//! Source of tests/golden/synth_filters_rust.h: nd-matrix-1's synth filter family, its laws and
//! the filter envelope, for the C++ ports of source/synth/filter.h to be held to them word for word.
//!
//! - Tables: fw_filter_tables.rs (C), fw_filter_table_d.rs (D), fw_ladder_tables.rs, fw_stage3_tables.rs.
//! - nd-matrix-1's own goldens and its Rust output on them: tests_fw_filter_golden.rs (LP24, BP,
//!   HP), the LP12 Python words of fw_filter.rs `lp2_matches_the_python_model_words`,
//!   tests_fw_ladder_golden.rs, tests_fw_ladder_strip.rs, tests_fw_stage3_golden.rs, and the
//!   oracle (word, R) pairs of fw_strip_cutoff.rs `matches_oracle_pairs`.
//! - The six stages on the opt-in laws, one prologue per call of 4 samples at 2F:
//!   `FwCoefs::new_strip(kind, fw_stage_r_of_knob(index, ladder), resonance_position(res))`.
//! - The laws: cutoff_word_for_knob, fw_stage_r_of_knob over an index sweep, resonance_position,
//!   filter_factor; the filter chain of StripVoice on SETTLED_TABLES with the oracle law; the Hz
//!   composition of render.rs (kb_track_scale, fw_env_cutoff_hz) for the index sum to be compared to.
//! - Oracle rows nd-matrix-1 holds those laws to: synth-cutoff-env-oracle.csv,
//!   synth-env-level-link.csv, synth-cutoff-terms-oracle.csv (r_law, r_law_key, m0),
//!   synth-velocity-law.csv (flt).
//!
//! Some of these are private to nd-matrix-1's synth module, so this is a unit-test module of a
//! COPY of nd-matrix-1, never of the checkout itself. To regenerate:
//!   1. copy crates/nord-core, crates/nord-sharc, docs/research and Cargo.lock of nd-matrix-1 to a
//!      scratch directory, with a workspace Cargo.toml listing those two crates;
//!   2. in the copy, add `#[cfg(test)] mod dump_filters_tmp;` to crates/nord-core/src/synth/mod.rs
//!      and copy this file to crates/nord-core/src/synth/dump_filters_tmp.rs;
//!   3. SYNTH_FILTERS_RUST_OUT=<nord-vst>/tests/golden/synth_filters_rust.h \
//!      cargo test --release -p nord-core --lib dump_filters_tmp -- --ignored
use super::fw_cutoff_env::{fw_cutoff_hz_of_knob, fw_env_cutoff_hz, fw_r_of_hz, fw_stage_r_of_knob};
use super::fw_filter::{FwCoefs, FwFilter, FwFilterType, TablePos};
use super::fw_filter_law::resonance_position;
use super::fw_filter_table_d::TABLE_D_BITS;
use super::fw_filter_tables::TABLE_C_BITS;
use super::fw_knob_laws::{cutoff_word_for_knob, rate_index_for_knob, EnvKnobs};
use super::fw_ladder::{FwLadder, LadderCoefs};
use super::fw_ladder_tables::{ROW0, ROW1, ROW2, ROW4, SHAPER};
use super::fw_stage3::{FwStage3, Stage3Coefs};
use super::fw_stage3_tables::{T0, T1, T2};
use super::fw_velocity::filter_factor;
use super::strip_path::{StripEnvRecords, StripParams, StripVoice};
use super::tests_fw_filter_golden as fgold;
use super::tests_fw_ladder_golden as lgold;
use super::tests_fw_ladder_strip as lstrip;
use super::tests_fw_stage3_golden as s3gold;
use super::SETTLED_TABLES;
use std::fmt::Write;

/// The six stages in `kFltType` order: 0 LP12, 1 LP24, 2 Ladder (LP M), 3 stage 0x1257B2, 4 BP, 5 HP.
const KINDS: [FwFilterType; 6] = [
    FwFilterType::Lp2,
    FwFilterType::Lp4,
    FwFilterType::Ladder,
    FwFilterType::Stage3,
    FwFilterType::Bp4,
    FwFilterType::Hp4,
];
/// (cutoff index in semitones, panel resonance 0..1); a negative index sweeps 10 + call.
const LAW_ROWS: [(f32, f32); 7] = [
    (0.0, 0.0),
    (40.0, 0.25),
    (60.0, 0.5),
    (90.0, 0.8),
    (117.0, 1.0),
    (135.0, 0.6),
    (-1.0, 0.7),
];
const LAW_CALLS: usize = 128;
/// Index sweep of the two R laws: -20 + 0.37 i, i < 430 (up to 138.7, below fc = F at 139.5).
const SWEEP: usize = 430;
/// Ladder indexes far outside the ramp (the word saturates).
const LADDER_FAR: [f32; 5] = [180.0, 250.0, 400.0, -80.0, -200.0];
/// Filter envelope (attack, decay, release knob, pass of the key off).
const FENV_ROWS: [(u8, u8, u8, usize); 4] = [(0, 40, 30, 200), (40, 64, 50, 3000), (20, 127, 10, 1500), (70, 20, 0, 100)];
const FENV_PASSES: usize = 4000;
/// Composition: (cutoff knob, env amount knob, chain level, key byte g, velocity on, KBD TRK 0..3, note).
const MIX_ROWS: [(u8, u8, f32, u8, bool, u8, u8); 10] = [
    (40, 0, 0.0, 127, false, 0, 60),
    (40, 31, 1.0, 64, true, 0, 60),
    (57, 64, 0.5, 127, false, 2, 72),
    (57, 96, 0.9919462, 10, true, 3, 36),
    (80, 127, 0.25, 98, true, 1, 84),
    (100, 20, 0.75, 32, false, 3, 96),
    (20, 127, 1.0, 127, true, 3, 24),
    (64, 50, 0.5, 0, true, 2, 60),
    (90, 0, 1.0, 127, false, 3, 48),
    (110, 10, 1.0, 127, false, 2, 100),
];
const SEED: u32 = 0x2468_ACE1;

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
    writeln!(out, "inline constexpr std::uint32_t {name}[{}] = {{\n    {}}};", v.len(), hex(v)).unwrap();
}

fn bits(v: &[f32]) -> Vec<u32> {
    v.iter().map(|x| x.to_bits()).collect()
}

fn int(out: &mut String, name: &str, v: usize) {
    writeln!(out, "inline constexpr int {name} = {v};").unwrap();
}

/// The seven coefficient words of a call: two-section {cin, g, k, h}, ladder {b, a, c, kf},
/// stage 3 {h, g, v, kc, x1x2, x2, kh}; unused slots 0.
fn coef_words(kind: FwFilterType, co: &FwCoefs) -> [u32; 7] {
    let v = match kind {
        FwFilterType::Ladder => [co.ladder.b, co.ladder.a, co.ladder.c, co.ladder.kf, 0.0, 0.0, 0.0],
        FwFilterType::Stage3 => {
            let s = co.stage3;
            [s.h, s.g, s.v, s.kc, s.x1x2, s.x2, s.kh]
        }
        _ => [co.cin, co.g, co.k, co.h, 0.0, 0.0, 0.0],
    };
    v.map(f32::to_bits)
}

/// Oracle rows of a CSV: the given columns of every line whose first column is in `kinds`.
fn csv_rows(csv: &str, kinds: &[&str], cols: &[usize]) -> Vec<f32> {
    let mut out = Vec::new();
    for l in csv.lines().skip(1) {
        let f: Vec<&str> = l.trim().split(',').collect();
        if kinds.is_empty() || kinds.contains(&f[0]) {
            out.extend(cols.iter().map(|&c| f[c].parse::<f32>().unwrap()));
        }
    }
    out
}

/// A field `key=value` of the inputs column of synth-cutoff-terms-oracle.csv.
fn field(inputs: &str, key: &str) -> f32 {
    inputs
        .split(' ')
        .find_map(|p| p.strip_prefix(key).and_then(|v| v.strip_prefix('=')))
        .unwrap()
        .parse()
        .unwrap()
}

#[test]
#[ignore]
fn dump() {
    let mut o = String::new();
    o.push_str(
        "// GENERATED from nd-matrix-1 fw_filter.rs, fw_ladder.rs, fw_stage3.rs, their tables and\n\
         // goldens, fw_cutoff_env.rs, fw_filter_law.rs, fw_knob_laws.rs, fw_velocity.rs, strip_path.rs\n\
         // and its oracle CSVs by tools/ndm1_synth_filters_dump.rs; do not edit.\n\
         // PolyForm Noncommercial 1.0.0.\n\
         #pragma once\n#include <cstdint>\n\nnamespace nordvst::golden::synth_filters {\n\n",
    );

    // Tables.
    arr(&mut o, "kTabC", &TABLE_C_BITS);
    arr(&mut o, "kTabD", &TABLE_D_BITS);
    arr(&mut o, "kTabRow0", &ROW0);
    arr(&mut o, "kTabRow1", &ROW1);
    arr(&mut o, "kTabRow2", &ROW2);
    arr(&mut o, "kTabRow4", &ROW4);
    arr(&mut o, "kTabShaper", &SHAPER);
    arr(&mut o, "kTabT0", &T0);
    arr(&mut o, "kTabT1", &T1);
    arr(&mut o, "kTabT2", &T2);

    // Two-section goldens: rows x (lp, bp, hp), the Python model words and the Rust output.
    arr(&mut o, "kSecGoldInput", &fgold::INPUT);
    int(&mut o, "kSecGoldRows", fgold::ROWS.len());
    let (mut w28s, mut rws, mut py, mut rust, mut pyco, mut rco) =
        (Vec::new(), Vec::new(), Vec::new(), Vec::new(), Vec::new(), Vec::new());
    for (row, &(w28, r_word)) in fgold::ROWS.iter().enumerate() {
        w28s.push(w28);
        rws.push(r_word);
        for (t, kind) in [FwFilterType::Lp4, FwFilterType::Bp4, FwFilterType::Hp4].iter().enumerate() {
            py.extend_from_slice(&fgold::OUTPUT[3 * row + t]);
            pyco.extend_from_slice(&fgold::COEFS[3 * row + t]);
            let co = FwCoefs::new(*kind, f32::from_bits(r_word), TablePos::from_word(w28));
            rco.extend([co.cin.to_bits(), co.g.to_bits(), co.k.to_bits()]);
            let mut f = FwFilter::default();
            rust.extend(fgold::INPUT.iter().map(|&x| f.process(f32::from_bits(x), &co, *kind).to_bits()));
        }
    }
    arr(&mut o, "kSecGoldW28", &w28s);
    arr(&mut o, "kSecGoldR", &rws);
    arr(&mut o, "kSecGoldPython", &py);
    arr(&mut o, "kSecGoldCoefPython", &pyco);
    arr(&mut o, "kSecGoldCoefRust", &rco);
    arr(&mut o, "kSecGoldRust", &rust);

    // LP12: the Python words of fw_filter.rs lp2_matches_the_python_model_words (copied from the test).
    let lp12_in: [[f32; 8]; 2] = [
        [1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0],
        [0.5, -0.25, 0.75, 0.0, 0.125, -0.5, 0.25, 1.0],
    ];
    let lp12_rows: [(f32, u32); 2] = [(0.3, 0x4000_0000), (0.1, 0x2080_0000)];
    let lp12_py: [u32; 16] = [
        0x0, 0x3d9328a0, 0x3e7f2779, 0x3ec426a6, 0x3ebf2ff5, 0x3e83eb28, 0x3dc2c2a8, 0xbd644e6e, 0x0,
        0x3b921c95, 0x3c6e9513, 0x3cec2802, 0x3d4e5af5, 0x3d96da13, 0x3db31cae, 0x3db7f4cc,
    ];
    let mut lp12_rust = Vec::new();
    for (r, &(rr, w28)) in lp12_rows.iter().enumerate() {
        let co = FwCoefs::new(FwFilterType::Lp2, rr, TablePos::from_word(w28));
        let mut f = FwFilter::default();
        lp12_rust.extend(lp12_in[r].iter().map(|&x| f.process(x, &co, FwFilterType::Lp2).to_bits()));
    }
    arr(&mut o, "kLp12Input", &bits(&lp12_in.concat()));
    arr(&mut o, "kLp12R", &bits(&lp12_rows.map(|r| r.0)));
    arr(&mut o, "kLp12W28", &lp12_rows.map(|r| r.1));
    arr(&mut o, "kLp12Python", &lp12_py);
    arr(&mut o, "kLp12Rust", &lp12_rust);

    // Ladder goldens: coefficient words of the rows, output on the golden coefficients.
    int(&mut o, "kLadGoldRows", lgold::ROWS.len());
    arr(&mut o, "kLadGoldWords", &lgold::ROWS.iter().flat_map(|&(a, b)| [a, b]).collect::<Vec<_>>());
    arr(&mut o, "kLadGoldInput", &lgold::INPUT);
    arr(&mut o, "kLadGoldCoefPython", &lgold::COEFS);
    arr(&mut o, "kLadGoldPython", &lgold::OUTPUT);
    let (mut lco, mut lout) = (Vec::new(), Vec::new());
    for (r, &(w30, w28)) in lgold::ROWS.iter().enumerate() {
        let co = LadderCoefs::from_words(w30, w28);
        lco.extend([co.b, co.a, co.c, co.kf].map(f32::to_bits));
        let c = &lgold::COEFS[4 * r..4 * r + 4];
        let gco = LadderCoefs {
            b: f32::from_bits(c[0]),
            a: f32::from_bits(c[1]),
            c: f32::from_bits(c[2]),
            kf: f32::from_bits(c[3]),
        };
        let mut f = FwLadder::default();
        lout.extend(lgold::INPUT.iter().map(|&x| f.process(f32::from_bits(x), &gco).to_bits()));
    }
    arr(&mut o, "kLadGoldCoefRust", &lco);
    arr(&mut o, "kLadGoldRust", &lout);
    // The ramp: fw_strip_cutoff.rs matches_oracle_pairs (copied from the test), (word, R oracle),
    // and nd-matrix-1's R of each word.
    let pairs: [(u32, u32); 19] = [
        (0x9A7F8000, 0x00000000),
        (0xB0640000, 0x00000000),
        (0xC944C000, 0x00000000),
        (0xD03C0000, 0x00000000),
        (0xE36950C7, 0x3E0955BE),
        (0xF135D950, 0x3E79636E),
        (0xFA078000, 0x3EA08043),
        (0x00000000, 0x3EB8BE4D),
        (0x007F6000, 0x3EBAC378),
        (0x0121D950, 0x3EBD5726),
        (0x02FC4000, 0x3EC4DD52),
        (0x121D950B, 0x3F0125F0),
        (0x2FC40000, 0x3F3D574D),
        (0x3FB00000, 0x3F5DAA05),
        (0x4F9C0000, 0x3F7DFCBD),
        (0x598F8000, 0x3F816BB1),
        (0x65808000, 0x3F816BB1),
        (0x7F5FFFFF, 0x3F816BB1),
        (0x7EC0C7FF, 0x3F816BB1),
    ];
    int(&mut o, "kRampPairs", pairs.len());
    let mut rp = Vec::new();
    for (wd, r) in pairs {
        rp.extend([wd, r, super::fw_strip_cutoff::fw_strip_cutoff_r(wd as i32).to_bits()]);
    }
    arr(&mut o, "kRampPair", &rp); // word, oracle R, nd-matrix-1's R
    int(&mut o, "kLadStripCases", lstrip::CASES.len());
    let mut cases = Vec::new();
    for (word, r, q, c) in lstrip::CASES {
        cases.extend([word, r, q]);
        cases.extend(c);
    }
    arr(&mut o, "kLadStrip", &cases);

    // Stage 3 goldens.
    int(&mut o, "kS3GoldRows", s3gold::ROWS.len());
    arr(&mut o, "kS3GoldWords", &s3gold::ROWS.iter().flat_map(|&(a, b)| [a, b]).collect::<Vec<_>>());
    arr(&mut o, "kS3GoldInput", &s3gold::INPUT);
    arr(&mut o, "kS3GoldCoefPython", &s3gold::COEFS);
    arr(&mut o, "kS3GoldPython", &s3gold::OUTPUT);
    let (mut sco, mut sout) = (Vec::new(), Vec::new());
    for &(w_r, w_pos) in s3gold::ROWS.iter() {
        let co = Stage3Coefs::new(f32::from_bits(w_r), TablePos::from_word(w_pos));
        sco.extend([co.h, co.g, co.v, co.kc, co.x1x2, co.x2, co.kh].map(f32::to_bits));
        let mut f = FwStage3::default();
        sout.extend(s3gold::INPUT.iter().map(|&x| f.process(f32::from_bits(x), &co).to_bits()));
    }
    arr(&mut o, "kS3GoldCoefRust", &sco);
    arr(&mut o, "kS3GoldRust", &sout);

    // The six stages on the opt-in laws, one prologue per call; row r's input is noise x (1 + r).
    writeln!(o, "inline constexpr std::uint32_t kSeed = {SEED:#010x}u;").unwrap();
    int(&mut o, "kLawRows", LAW_ROWS.len());
    int(&mut o, "kLawCalls", LAW_CALLS);
    arr(&mut o, "kLawIndex", &bits(&LAW_ROWS.map(|r| r.0)));
    arr(&mut o, "kLawRes", &bits(&LAW_ROWS.map(|r| r.1)));
    let mut state = SEED;
    let xs: Vec<f32> = (0..4 * LAW_CALLS).map(|_| noise(&mut state)).collect();
    let (mut rs, mut coefs, mut outs) = (Vec::new(), Vec::new(), Vec::new());
    for kind in KINDS {
        for (row, &(knob, res)) in LAW_ROWS.iter().enumerate() {
            let pos = TablePos::from_value(resonance_position(res));
            let mut f = FwFilter::default();
            let amp = 1.0 + row as f32;
            for c in 0..LAW_CALLS {
                let index = if knob < 0.0 { 10.0 + c as f32 } else { knob };
                let r = fw_stage_r_of_knob(index, kind == FwFilterType::Ladder);
                let co = FwCoefs::new_strip(kind, r, pos);
                rs.push(r.to_bits());
                coefs.extend(coef_words(kind, &co));
                for i in 0..4 {
                    outs.push(f.process(xs[4 * c + i] * amp, &co, kind).to_bits());
                }
            }
        }
    }
    arr(&mut o, "kLawR", &rs);
    arr(&mut o, "kLawCoefs", &coefs);
    arr(&mut o, "kLawOut", &outs);

    // Knob laws.
    arr(&mut o, "kCutoffWord", &(0..=127u8).map(|k| cutoff_word_for_knob(k) as u32).collect::<Vec<_>>());
    int(&mut o, "kSweep", SWEEP);
    let sweep: Vec<f32> = (0..SWEEP).map(|i| -20.0 + 0.37 * i as f32).collect();
    arr(&mut o, "kSweepIndex", &bits(&sweep));
    arr(&mut o, "kSweepRExp", &bits(&sweep.iter().map(|&i| fw_stage_r_of_knob(i, false)).collect::<Vec<_>>()));
    arr(&mut o, "kSweepRLadder", &bits(&sweep.iter().map(|&i| fw_stage_r_of_knob(i, true)).collect::<Vec<_>>()));
    arr(&mut o, "kLadderFarIndex", &bits(&LADDER_FAR));
    arr(&mut o, "kLadderFarR", &bits(&LADDER_FAR.map(|i| fw_stage_r_of_knob(i, true))));
    arr(
        &mut o,
        "kResPosition",
        &(0..=127u8).map(|k| resonance_position(f32::from(k) / 127.0).to_bits()).collect::<Vec<_>>(),
    );
    arr(&mut o, "kFilterFactor", &(0..=127u8).map(|g| filter_factor(g).to_bits()).collect::<Vec<_>>());

    // Filter envelope: StripVoice's filter chain, records from the knobs with the oracle law.
    int(&mut o, "kFenvRows", FENV_ROWS.len());
    int(&mut o, "kFenvPasses", FENV_PASSES);
    let (mut knobs, mut levels) = (Vec::new(), Vec::new());
    for (a, d, r, off) in FENV_ROWS {
        knobs.extend([u32::from(a), u32::from(d), u32::from(r), off as u32]);
        let k = EnvKnobs { attack: a, decay: d, release: r };
        let recs = StripEnvRecords::from_knobs_with(k, 0.0, SETTLED_TABLES).with_oracle_law(rate_index_for_knob(a));
        let p = StripParams { amp: recs, filter: recs, period_frames: 4.0 };
        let mut v = StripVoice::default();
        for pass in 0..FENV_PASSES {
            let mut y = 0.0;
            for _ in 0..4 {
                y = v.advance(&p, pass < off).1;
            }
            levels.push(y.to_bits());
        }
    }
    arr(&mut o, "kFenvKnobs", &knobs);
    arr(&mut o, "kFenvLevel", &levels);

    // Composition, as render.rs does it in Hz: kb_track_scale, then fw_env_cutoff_hz with
    // level = chain * F (fenv_peak with kFltEnvVel on), then R = tan(pi fc / 2F).
    int(&mut o, "kMixRows", MIX_ROWS.len());
    let (mut mix, mut mix_r) = (Vec::new(), Vec::new());
    for (knob, amt, chain, g, vel, trk, note) in MIX_ROWS {
        mix.extend([u32::from(knob), u32::from(amt), chain.to_bits(), u32::from(g), u32::from(vel), u32::from(trk), u32::from(note)]);
        let kb = if trk > 0 {
            let frac = f32::from(trk.min(3)) / 3.0;
            2.0f32.powf(((f32::from(note) - 60.0) / 12.0) * frac)
        } else {
            1.0
        };
        let level = chain * if vel { filter_factor(g) } else { 1.0 };
        let hz = fw_env_cutoff_hz(fw_cutoff_hz_of_knob(f32::from(knob)) * kb, f32::from(amt) / 127.0, level);
        mix_r.push(fw_r_of_hz(hz).to_bits());
    }
    arr(&mut o, "kMix", &mix);
    arr(&mut o, "kMixRHz", &mix_r);

    // Oracle rows.
    let env = include_str!("../../../../docs/research/data/synth-cutoff-env-oracle.csv");
    let base = csv_rows(env, &["base"], &[1, 4]);
    int(&mut o, "kOracleBaseRows", base.len() / 2);
    arr(&mut o, "kOracleBase", &bits(&base)); // knob, R
    let envr = csv_rows(env, &["env"], &[1, 2, 3, 4]);
    int(&mut o, "kOracleEnvRows", envr.len() / 4);
    arr(&mut o, "kOracleEnv", &bits(&envr)); // knob, amount knob, level, R
    let link = include_str!("../../../../docs/research/data/synth-env-level-link.csv");
    let mut lk = Vec::new();
    for l in link.lines().skip(1) {
        let f: Vec<&str> = l.split(',').collect();
        lk.extend([f[1].parse::<f32>().unwrap(), f[2].parse().unwrap(), f[3].parse().unwrap(), f[4].parse().unwrap(), f[9].parse().unwrap()]);
    }
    int(&mut o, "kOracleLinkRows", lk.len() / 5);
    arr(&mut o, "kOracleLink", &bits(&lk)); // amount knob, vel on, g, chain peak, semitones
    let terms = include_str!("../../../../docs/research/data/synth-cutoff-terms-oracle.csv");
    let (mut rlaw, mut m0) = (Vec::new(), Vec::new());
    for l in terms.lines().skip(1) {
        let f: Vec<&str> = l.split(',').collect();
        let oracle: f32 = f[4].parse().unwrap();
        match f[0] {
            "r_law" => rlaw.extend([f32::from(f[2] == "ladder"), field(f[3], "knob"), 0.0, oracle]),
            "r_law_key" => rlaw.extend([1.0, field(f[3], "knob"), field(f[3], "note_offset"), oracle]),
            "m0" => m0.extend([field(f[3], "m0"), oracle]),
            _ => {}
        }
    }
    int(&mut o, "kOracleRLawRows", rlaw.len() / 4);
    arr(&mut o, "kOracleRLaw", &bits(&rlaw)); // ladder, knob, note offset, R
    int(&mut o, "kOracleM0Rows", m0.len() / 2);
    arr(&mut o, "kOracleM0", &bits(&m0)); // m0 semitones in, semitones out
    let vel = include_str!("../../../../docs/research/data/synth-velocity-law.csv");
    let mut fl = Vec::new();
    for l in vel.lines().skip(1) {
        let c: Vec<&str> = l.trim().split(',').collect();
        if c[0] == "flt" {
            fl.extend([c[1].parse::<u32>().unwrap(), c[2].parse().unwrap(), u32::from_str_radix(c[3].trim_start_matches("0x"), 16).unwrap()]);
        }
    }
    int(&mut o, "kOracleVelRows", fl.len() / 3);
    arr(&mut o, "kOracleVel", &fl); // setting, g, F word

    o.push_str("\n}  // namespace nordvst::golden::synth_filters\n");
    let path = std::env::var("SYNTH_FILTERS_RUST_OUT").expect("SYNTH_FILTERS_RUST_OUT");
    std::fs::write(path, o).unwrap();
}
