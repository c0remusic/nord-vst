//! Source of tests/golden/synth_unison_variants_rust.h: nd-matrix-1's verified-words unison
//! stages (SUPER 0, SUPER 1, MULTI 0..5) on the P words the ARM writes for the UNISON variants,
//! for the C++ port of source/synth/unison.h to be held to them word for word (analog-port ticket 12).
//!
//! The words: docs/research/data/synth-p-words.csv holds each type's a = b = 0 words and, per
//! variant, the words that change from them, for `a` (the lane weights) and `b` (the detune ladder)
//! one at a time (VERIFIED by run, docs/research/synth-p-writer.md s4). A panel UNISON level n is
//! taken as (a, b) = (n, n), ASSUMED: the voice counts and the cents of the ladder agree with the
//! hardware's (synth-unison-level.md s1), the assignment is not captured. The two deltas touch
//! different words except P[16] (a only), so (n, n) is the a = b = 0 words with both applied
//! (ASSUMED, no (n, n) row was captured). The stage is nd-matrix-1's `FwStageState::sample_words`,
//! the same code the a = b = 0 golden (ndm1_synth_unison_dump.rs) holds; its StageWords are built
//! here as `StageWords::from_words` builds them.
//!
//! A unit-test module of a COPY of nd-matrix-1, never of the checkout itself. To regenerate:
//!   1. the copy of ndm1_synth_unison_dump.rs's step 1;
//!   2. in the copy, add `#[cfg(test)] mod dump_unison_variants_tmp;` to
//!      crates/nord-core/src/synth/mod.rs and copy this file to
//!      crates/nord-core/src/synth/dump_unison_variants_tmp.rs;
//!   3. SYNTH_UNISON_VARIANTS_OUT=<nord-vst>/tests/golden/synth_unison_variants_rust.h \
//!      SYNTH_UNISON_VARIANT_TABLES_OUT=<nord-vst>/source/synth/unison_variant_tables.h \
//!      cargo test --release -p nord-core --lib dump_unison_variants_tmp -- --ignored
use super::fw_stages::spread_u;
use super::p_stage_words::{StageWords, WORD_VOICES};
use super::{FwStage, FwStageState, SY_FRAME_RATE_HZ};
use crate::phase_wrap::wrap_pos;
use std::collections::BTreeMap;
use std::fmt::Write;

const WORDS_CSV: &str = include_str!("../../../../docs/research/data/synth-p-words.csv");
const TYPES_CSV: &str = include_str!("../../../../docs/research/data/synth-wave-types.csv");

/// (pitch Hz, Osc Ctrl) of the running rows: C4 at both ends of the spread, C6, low A.
const ROWS: [(f32, f32); 4] = [(261.6256, 0.0), (261.6256, 0.7), (1046.502, 1.0), (55.0, 0.3)];
const SAMPLES: usize = 256;
/// The unison stages in unison_tables.h's kStageWaves order: SUPER 0..4, MULTI 0..5 (SUPER 2..4
/// are not selectable, their words dumped for one table).
const WAVES: [(u8, u8); 11] =
    [(6, 0), (6, 1), (6, 2), (6, 3), (6, 4), (5, 0), (5, 1), (5, 2), (5, 3), (5, 4), (5, 5)];
/// The panel's UNISON levels 1..3 (0 is the a = b = 0 golden of ndm1_synth_unison_dump.rs).
const LEVELS: [u8; 3] = [1, 2, 3];

/// golden11's cases (words.rs CASES), in its order.
const G11_CASES: [(u8, u8); 5] = [(6, 0), (6, 1), (5, 0), (5, 4), (5, 2)];

/// words.rs tests start_phase.
fn start_phase(n: usize, lane: usize, j: usize) -> f64 {
    let k = (n * 16 + lane * 8 + j) as u32;
    f64::from(k.wrapping_mul(0x02F1_B3C5).wrapping_add(12_345) & 0xFFFF_FF00) / 4_294_967_296.0
}

fn type_of(cat: u8, wave: u8) -> u32 {
    for line in TYPES_CSV.lines().skip(1) {
        let f: Vec<&str> = line.split(',').collect();
        if f.len() >= 5 && f[1] == "0" && f[2] == cat.to_string() && f[3] == wave.to_string() {
            return f[4].parse().unwrap();
        }
    }
    panic!("no type for ({cat}, {wave})");
}

/// p_index -> bits of `ty` at variant (a, b) as written (the changed words only, or all at 0, 0).
fn rows(ty: u32, a: u8, b: u8) -> BTreeMap<i32, u32> {
    let mut m = BTreeMap::new();
    for line in WORDS_CSV.lines().skip(1) {
        let f: Vec<&str> = line.split(',').collect();
        if f.len() < 7 || f[0] != ty.to_string() || f[1] != a.to_string() || f[2] != b.to_string() {
            continue;
        }
        let bits = u32::from_str_radix(f[5].trim_start_matches("0x"), 16).unwrap();
        m.insert(f[4].parse().unwrap(), bits);
    }
    m
}

/// The words of UNISON level n: the a = b = 0 words with the a = n and b = n deltas applied.
fn level_words(ty: u32, n: u8) -> BTreeMap<i32, u32> {
    let mut m = rows(ty, 0, 0);
    assert!(!m.is_empty());
    for (k, v) in rows(ty, n, 0).into_iter().chain(rows(ty, 0, n)) {
        m.insert(k, v);
    }
    m
}

/// StageWords::from_words on a word map.
fn stage_words(m: &BTreeMap<i32, u32>) -> StageWords {
    let get = |i: i32| m.get(&i).map(|b| f32::from_bits(*b));
    let at = |i: i32| get(i).unwrap_or(0.0);
    let mut s = StageWords {
        gain: at(16),
        ratios: [[1.0; WORD_VOICES]; 2],
        own: [0.0; WORD_VOICES],
        cross: [0.0; WORD_VOICES],
        octaves: [at(-260), at(-259), at(-258)],
    };
    for (lane, row) in s.ratios.iter_mut().enumerate() {
        for (j, r) in row.iter_mut().enumerate() {
            *r = get(-32 + 2 * j as i32 + lane as i32).unwrap_or(1.0);
        }
    }
    for (j, (own, cross)) in s.own.iter_mut().zip(s.cross.iter_mut()).enumerate() {
        *own = at(-16 + 4 * j as i32);
        *cross = at(-13 + 4 * j as i32);
    }
    s
}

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

#[test]
#[ignore]
fn dump() {
    let mut o = String::new();
    o.push_str(
        "// GENERATED from nd-matrix-1 fw_stages/words.rs (FwStageState::sample_words, staggered) and\n\
         // docs/research/data/synth-p-words.csv by tools/ndm1_synth_unison_variants_dump.rs; do not\n\
         // edit. PolyForm Noncommercial 1.0.0. The UNISON levels 1..3 as (a, b) = (n, n) (ASSUMED):\n\
         // kWords[wave][level - 1] the 36 StageWords words (unison_tables.h's order), kRunOut the\n\
         // running stage at 2F from the staggered start, waves outer, levels, rows, samples inner.\n\
         #pragma once\n#include <cstdint>\n\nnamespace nordvst::golden::synth_unison_variants {\n\n",
    );
    let waves: Vec<String> = WAVES.iter().map(|(c, w)| format!("{{{c}, {w}}}")).collect();
    writeln!(o, "inline constexpr int kWaveCount = {};", WAVES.len()).unwrap();
    writeln!(o, "inline constexpr int kWaves[{}][2] = {{{}}};", WAVES.len(), waves.join(", ")).unwrap();
    writeln!(o, "inline constexpr int kLevels = {};", LEVELS.len()).unwrap();
    writeln!(o, "inline constexpr int kRunRows = {};", ROWS.len()).unwrap();
    writeln!(o, "inline constexpr int kRunSamples = {SAMPLES};").unwrap();
    let (mut words, mut dts, mut ctrls, mut outs) = (Vec::new(), Vec::new(), Vec::new(), Vec::new());
    for (hz, c) in ROWS {
        dts.push((hz / (2.0 * SY_FRAME_RATE_HZ)).to_bits());
        ctrls.push(c.to_bits());
    }
    for (cat, wave) in WAVES {
        let stage = FwStage::from_category_wave(cat, wave).unwrap();
        let ty = type_of(cat, wave);
        // the level-0 words are for_wave's: the map reproduces them
        assert_eq!(stage_words_bits(&stage_words(&rows(ty, 0, 0))), stage_words_bits(&StageWords::for_wave(cat, wave).unwrap()));
        for n in LEVELS {
            let w = stage_words(&level_words(ty, n));
            words.extend(stage_words_bits(&w));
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
    }
    arr(&mut o, "kWords", &words);

    // golden11's cases (tools/synth_stage_golden11.py: super, super1, multi 0, 4, 2; dt 0.003,
    // 0.015; s5 0.2, 0.7) on the level words, from the start phases its test sets: the Rust's four
    // samples, for the Python models' rows of the same words (unison_variants_py.py) to hold
    let (mut g11, mut px, mut py) = (Vec::new(), Vec::new(), Vec::new());
    for n in LEVELS {
        for (case, (cat, wave)) in G11_CASES.iter().copied().enumerate() {
            let stage = FwStage::from_category_wave(cat, wave).unwrap();
            let w = stage_words(&level_words(type_of(cat, wave), n));
            for pitch in [0.003f32, 0.015] {
                for s5 in [0.2f32, 0.7] {
                    let mut st = FwStageState::default();
                    let inc = |lane: usize, j: usize| {
                        let rho = w.ratios[lane][j];
                        let u = if stage == FwStage::Multi { 0.0 } else { spread_u(s5) };
                        match stage {
                            FwStage::Multi if j == 0 => pitch * w.octaves[0] * w.ratios[lane][0],
                            FwStage::Multi => {
                                let dd = rho * s5 + 1.0 - s5;
                                pitch * dd * w.octaves.get(j).copied().unwrap_or(1.0) * w.ratios[lane][0]
                            }
                            _ => pitch * (rho * u + 1.0 - u),
                        }
                    };
                    let phases = st.phases.iter_mut().zip(st.phases_y.iter_mut());
                    for (j, (a, b)) in phases.enumerate() {
                        let (x, y) = (start_phase(case, 0, j), start_phase(case, 1, j));
                        *a = wrap_pos((x + f64::from(inc(0, j))) as f32, 1.0);
                        *b = wrap_pos((y + f64::from(inc(1, j))) as f32, 1.0);
                    }
                    px.extend(st.phases.iter().map(|x| x.to_bits()));
                    py.extend(st.phases_y.iter().map(|x| x.to_bits()));
                    let freq = freq_for(pitch);
                    for _ in 0..4 {
                        g11.push(st.sample_words(stage, 0.0, pitch, freq, s5, &w).to_bits());
                    }
                }
            }
        }
    }
    arr(&mut o, "kG11Rust", &g11);
    arr(&mut o, "kG11PhaseX", &px);
    arr(&mut o, "kG11PhaseY", &py);
    arr(&mut o, "kRunDt", &dts);
    arr(&mut o, "kRunCtrl", &ctrls);
    arr(&mut o, "kRunOut", &outs);
    o.push_str("\n}  // namespace nordvst::golden::synth_unison_variants\n");
    let path = std::env::var("SYNTH_UNISON_VARIANTS_OUT").expect("SYNTH_UNISON_VARIANTS_OUT");
    std::fs::write(path, o).unwrap();

    // source/synth/unison_variant_tables.h: the level words for the port
    let mut t = String::new();
    t.push_str(
        "#pragma once\n\
         // GENERATED from nd-matrix-1 docs/research/data/synth-p-words.csv by\n\
         // tools/ndm1_synth_unison_variants_dump.rs; do not edit. PolyForm Noncommercial 1.0.0.\n\
         //\n\
         // kVariantWordBits[level - 1][i]: the StageWords of kStageWaves[i] (unison_tables.h) at the\n\
         // panel's UNISON level 1..3, as (a, b) = (level, level) (ASSUMED): the a = b = 0 words with\n\
         // the a and the b deltas the ARM writes (VERIFIED, run). Same 36-word order as kStageWordBits.\n\
         #include <cstdint>\n\nnamespace nordvst::synth::unison_words {\n\n",
    );
    writeln!(t, "inline constexpr std::uint32_t kVariantWordBits[{}][{}][36] = {{", LEVELS.len(), WAVES.len()).unwrap();
    for n in LEVELS {
        t.push_str("    {\n");
        for (cat, wave) in WAVES {
            let w = stage_words(&level_words(type_of(cat, wave), n));
            writeln!(t, "        {{{}}},", hex(&stage_words_bits(&w)).replace("\n    ", "\n         ")).unwrap();
        }
        t.push_str("    },\n");
    }
    t.push_str("};\n\n}  // namespace nordvst::synth::unison_words\n");
    let path = std::env::var("SYNTH_UNISON_VARIANT_TABLES_OUT").expect("SYNTH_UNISON_VARIANT_TABLES_OUT");
    std::fs::write(path, t).unwrap();
}
