//! Source of tests/golden/synth_unison_rust.h and source/synth/unison_tables.h: nd-matrix-1's
//! ANALOG unison stages in the verified-words mode (`--synth-p verified`), SUPER 0, SUPER 1,
//! SUPER 2..4 and MULTI, for the C++ port of source/synth/unison.h to be held to them word for
//! word.
//!
//! unison_tables.h: the StageWords of SUPER 0..4 (category 6) and MULTI 0..5 (category 5), as
//! `StageWords::for_wave` builds them from the ARM words, and the SUPER 2..4 tables as
//! `fw_super2::tables()` parses them (docs/research/data/synth-super24-tables.txt).
//!
//! synth_unison_rust.h:
//! - nd-matrix-1's golden of SUPER 2..4's parts (tests_fw_stage_golden10.rs, its Python model):
//!   band index, FIR lanes zero- and sign-extended, the table fingerprints;
//! - nd-matrix-1's golden of the verified-words stages (tests_fw_stage_golden11.rs, the Python
//!   models fed the ARM words), with the start phases its own test sets and the samples its Rust
//!   gives there (i_sy = dt exactly);
//! - running stages at 2F (dt = f / 2F, i_sy = dt) from the staggered start, through the
//!   dispatcher nd-matrix-1 plays (`FwStageState::sample_words`), for each (category, wave).
//!
//! Some of these are private to nd-matrix-1's synth module, so this is a unit-test module of a
//! COPY of nd-matrix-1, never of the checkout itself. To regenerate:
//!   1. copy crates/nord-core, crates/nord-sharc, docs/research and Cargo.lock of nd-matrix-1 to a
//!      scratch directory, with a workspace Cargo.toml listing those two crates;
//!   2. in the copy, add `#[cfg(test)] mod dump_unison_tmp;` to crates/nord-core/src/synth/mod.rs
//!      and copy this file to crates/nord-core/src/synth/dump_unison_tmp.rs;
//!   3. SYNTH_UNISON_RUST_OUT=<nord-vst>/tests/golden/synth_unison_rust.h \
//!      SYNTH_UNISON_TABLES_OUT=<nord-vst>/source/synth/unison_tables.h \
//!      cargo test --release -p nord-core --lib dump_unison_tmp -- --ignored
use super::fw_stages::spread_u;
use super::fw_super2::tables;
use super::p_stage_words::StageWords;
use super::tests_fw_stage_golden10 as g10;
use super::tests_fw_stage_golden11 as g11;
use super::{FwStage, FwStageState, SY_FRAME_RATE_HZ};
use crate::phase_wrap::wrap_pos;
use std::fmt::Write;

/// (pitch Hz, Osc Ctrl) of the running rows: C4 at both ends of the spread, C6, the top key C8,
/// two octaves above it (the pitch with transpose and the osc envelope), low A, and a knob above
/// 1 (the spread word clamps it).
const ROWS: [(f32, f32); 8] = [
    (261.6256, 0.0),
    (261.6256, 0.5),
    (1046.502, 1.0),
    (4186.009, 0.3),
    (16744.04, 0.7),
    (55.0, 0.05),
    (110.0, 0.9),
    (440.0, 1.3),
];
const SAMPLES: usize = 256;

/// The (category, wave) pairs of the unison stages: SUPER 0..4, then MULTI 0..5.
const WAVES: [(u8, u8); 11] = [
    (6, 0),
    (6, 1),
    (6, 2),
    (6, 3),
    (6, 4),
    (5, 0),
    (5, 1),
    (5, 2),
    (5, 3),
    (5, 4),
    (5, 5),
];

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

fn stage_of(cat: u8, wave: u8) -> FwStage {
    FwStage::from_category_wave(cat, wave).unwrap()
}

/// The 36 words of one StageWords: gain, ratios x 8, ratios y 8, own 8, cross 8, octaves 3.
fn stage_words_bits(w: &StageWords) -> Vec<u32> {
    let mut v = vec![w.gain.to_bits()];
    for lane in &w.ratios {
        v.extend(lane.iter().map(|x| x.to_bits()));
    }
    v.extend(w.own.iter().map(|x| x.to_bits()));
    v.extend(w.cross.iter().map(|x| x.to_bits()));
    v.extend(w.octaves.iter().map(|x| x.to_bits()));
    v
}

/// `(case id, category, wave, stage)` of `tools/synth_stage_golden11.py` (words.rs CASES).
const G11_CASES: [(u8, u8); 5] = [(6, 0), (6, 1), (5, 0), (5, 4), (5, 2)];

/// words.rs tests start_phase.
fn start_phase(n: usize, lane: usize, j: usize) -> f64 {
    let k = (n * 16 + lane * 8 + j) as u32;
    f64::from(k.wrapping_mul(0x02F1_B3C5).wrapping_add(12_345) & 0xFFFF_FF00) / 4_294_967_296.0
}

fn tables_header() -> String {
    let t = tables();
    let mut o = String::new();
    o.push_str(
        "#pragma once\n\
         // GENERATED from nd-matrix-1 p_stage_words.rs (StageWords::for_wave) and fw_super2.rs\n\
         // (tables(), docs/research/data/synth-super24-tables.txt) by\n\
         // tools/ndm1_synth_unison_dump.rs; do not edit. PolyForm Noncommercial 1.0.0.\n\
         //\n\
         // kStageWordBits[i]: the StageWords of (category, wave) kStageWaves[i] as float32 words,\n\
         // gain P[16], ratios lane x P[-32 + 2j], ratios lane y P[-31 + 2j], own P[-16 + 4j],\n\
         // cross P[-13 + 4j], MULTI octaves DM(0xC1596..98). VERIFIED there: the ARM writes them\n\
         // (docs/research/synth-p-writer.md).\n\
         // kSuper24Rows / Wave / Fir / Lattice: SUPER 2..4's band rows (PM 0x9631F), int16 pairs\n\
         // (DM 0x08030000), polyphase FIR (PM 0x9531F) and biquad words (PM 0x95000).\n\
         #include <cstdint>\n\nnamespace nordvst::synth::unison_words {\n\n",
    );
    writeln!(o, "inline constexpr int kStageWaveCount = {};", WAVES.len()).unwrap();
    let cats: Vec<String> = WAVES.iter().map(|(c, w)| format!("{{{c}, {w}}}")).collect();
    writeln!(
        o,
        "inline constexpr int kStageWaves[{}][2] = {{{}}};",
        WAVES.len(),
        cats.join(", ")
    )
    .unwrap();
    writeln!(o, "inline constexpr std::uint32_t kStageWordBits[{}][36] = {{", WAVES.len()).unwrap();
    for (c, w) in WAVES {
        let sw = StageWords::for_wave(c, w).expect("unison words");
        writeln!(o, "    {{{}}},", hex(&stage_words_bits(&sw)).replace("\n    ", "\n     ")).unwrap();
    }
    o.push_str("};\n");
    assert_eq!((t.rows.len(), t.wave.len(), t.fir.len()), (3072, 985, 4096));
    arr(&mut o, "kSuper24Rows", &t.rows);
    arr(&mut o, "kSuper24Wave", &t.wave);
    arr(&mut o, "kSuper24Fir", &t.fir);
    let lat: Vec<u32> = t.lattice.iter().map(|f| f.to_bits()).collect();
    arr(&mut o, "kSuper24Lattice", &lat);
    o.push_str("\n}  // namespace nordvst::synth::unison_words\n");
    o
}

#[test]
#[ignore]
fn dump() {
    let path = std::env::var("SYNTH_UNISON_TABLES_OUT").expect("SYNTH_UNISON_TABLES_OUT");
    std::fs::write(path, tables_header()).unwrap();

    let mut o = String::new();
    o.push_str(
        "// GENERATED from nd-matrix-1 fw_stages/words.rs (FwStageState::sample_words, staggered),\n\
         // fw_super2.rs and p_stage_words.rs by tools/ndm1_synth_unison_dump.rs; do not edit.\n\
         // PolyForm Noncommercial 1.0.0. kBand*, kFir*, kFnv*: nd-matrix-1's own golden of its\n\
         // Python model (tests_fw_stage_golden10.rs); kG11{Case,Dt,S5,Python}: its golden of the\n\
         // verified-words stages (tests_fw_stage_golden11.rs), kG11Phase* the start phases its test\n\
         // sets, kG11Rust its Rust there. kRun*: waves in kStageWaves order (unison_tables.h).\n\
         #pragma once\n#include <cstdint>\n\nnamespace nordvst::golden::synth_unison {\n\n",
    );

    // tests_fw_stage_golden10: the parts of SUPER 2..4
    arr(&mut o, "kBandPitch", &g10::PITCH);
    arr(&mut o, "kBand", &g10::BAND);
    arr(&mut o, "kFirWords", &g10::FIR_WORDS);
    arr(&mut o, "kFirRel", &g10::FIR_REL);
    arr(&mut o, "kFirPhase", &g10::FIR_PHASE);
    arr(&mut o, "kFirZero", &g10::FIR_ZERO);
    arr(&mut o, "kFirSigned", &g10::FIR_SIGNED);
    for (name, v) in [
        ("kFnvRows", g10::FNV_ROWS),
        ("kFnvWave", g10::FNV_WAVE),
        ("kFnvFir", g10::FNV_FIR),
        ("kFnvLattice", g10::FNV_LATTICE),
    ] {
        writeln!(o, "inline constexpr std::uint64_t {name} = {v:#018x};").unwrap();
    }

    // tests_fw_stage_golden11: four samples per row from the phases its own test sets
    let (mut px, mut py, mut rust) = (Vec::new(), Vec::new(), Vec::new());
    for (row, &case) in g11::CASE.iter().enumerate() {
        let (cat, wave) = G11_CASES[case as usize];
        let stage = stage_of(cat, wave);
        let w = StageWords::for_wave(cat, wave).unwrap();
        let dt = f32::from_bits(g11::DT[row]);
        let s5 = f32::from_bits(g11::S5[row]);
        let mut st = FwStageState::default();
        let inc = |lane: usize, j: usize| {
            let (rho, d) = (w.ratios[lane][j], dt);
            let u = if stage == FwStage::Multi { 0.0 } else { spread_u(s5) };
            match stage {
                FwStage::Multi if j == 0 => d * w.octaves[0] * w.ratios[lane][0],
                FwStage::Multi => {
                    let dd = rho * s5 + 1.0 - s5;
                    d * dd * w.octaves.get(j).copied().unwrap_or(1.0) * w.ratios[lane][0]
                }
                _ => d * (rho * u + 1.0 - u),
            }
        };
        let phases = st.phases.iter_mut().zip(st.phases_y.iter_mut());
        for (j, (a, b)) in phases.enumerate() {
            let (x, y) = (start_phase(case as usize, 0, j), start_phase(case as usize, 1, j));
            *a = wrap_pos((x + f64::from(inc(0, j))) as f32, 1.0);
            *b = wrap_pos((y + f64::from(inc(1, j))) as f32, 1.0);
        }
        px.extend(st.phases.iter().map(|x| x.to_bits()));
        py.extend(st.phases_y.iter().map(|x| x.to_bits()));
        let freq = freq_for(dt);
        for _ in 0..4 {
            rust.push(st.sample_words(stage, 0.0, dt, freq, s5, &w).to_bits());
        }
    }
    let cases: Vec<u32> = g11::CASE.iter().map(|&c| G11_CASES[c as usize].0 as u32 * 16 + G11_CASES[c as usize].1 as u32).collect();
    arr(&mut o, "kG11Wave", &cases); // category * 16 + wave
    arr(&mut o, "kG11Dt", &g11::DT);
    arr(&mut o, "kG11S5", &g11::S5);
    arr(&mut o, "kG11Python", &g11::OUT);
    arr(&mut o, "kG11PhaseX", &px);
    arr(&mut o, "kG11PhaseY", &py);
    arr(&mut o, "kG11Rust", &rust);

    // running stages at 2F from the staggered start
    writeln!(o, "inline constexpr int kRunRows = {};", ROWS.len()).unwrap();
    writeln!(o, "inline constexpr int kRunSamples = {SAMPLES};").unwrap();
    let (mut dts, mut ctrls, mut outs) = (Vec::new(), Vec::new(), Vec::new());
    for (hz, c) in ROWS {
        dts.push((hz / (2.0 * SY_FRAME_RATE_HZ)).to_bits());
        ctrls.push(c.to_bits());
    }
    for (cat, wave) in WAVES {
        let stage = stage_of(cat, wave);
        let w = StageWords::for_wave(cat, wave).unwrap();
        for r in 0..ROWS.len() {
            let dt = f32::from_bits(dts[r]);
            let c = f32::from_bits(ctrls[r]);
            let freq = freq_for(dt);
            let mut st = FwStageState::staggered();
            for _ in 0..SAMPLES {
                outs.push(st.sample_words(stage, 0.0, dt, freq, c, &w).to_bits());
            }
        }
    }
    arr(&mut o, "kRunDt", &dts);
    arr(&mut o, "kRunCtrl", &ctrls);
    arr(&mut o, "kRunOut", &outs);

    o.push_str("\n}  // namespace nordvst::golden::synth_unison\n");
    let path = std::env::var("SYNTH_UNISON_RUST_OUT").expect("SYNTH_UNISON_RUST_OUT");
    std::fs::write(path, o).unwrap();
}
