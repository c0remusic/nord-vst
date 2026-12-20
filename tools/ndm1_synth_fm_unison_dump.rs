//! Source of source/synth/fm_unison_tables.h and tests/golden/synth_fm_unison_rust.h: nd-matrix-1's
//! firmware FM stages (fw_fm/ stage1.rs, stage2.rs) on the P words the ARM writes for the UNISON
//! levels, for the C++ port of source/synth/fm.h to be held to them word for word (analog-port
//! ticket 12).
//!
//! The words: as tools/ndm1_synth_unison_variants_dump.rs takes them, level n is (a, b) = (n, n)
//! (ASSUMED mapping), the a = b = 0 words of docs/research/data/synth-p-words.csv with the a = n and
//! b = n deltas applied. The stage inputs are voice.rs inputs_for's, read from that word map:
//! ratios P[-32 .. -29], ARM words P[-257 .. -246], weights P[-16 .. -9], gain P[16], P[17].
//!
//! fm_unison_tables.h: kLevelWordBits[t][level - 1][26] for strip type 49 + t, levels 1..3, in
//! fm_tables.h's order (ratio x4, arm x12, weights x8, gain x2).
//! synth_fm_unison_rust.h: kRun, fm_stage1 / fm_stage2 from fresh accumulators on the level's
//! inputs, the selected wave's table (fm_table_for on partial_words), p0 = pitch_term(note),
//! pos = position_word(note - 60) and x at its default on both lanes; both lanes ([k][lane]) of
//! RUN_CALLS calls, per category, level, wave and note.
//!
//! A unit-test module of a COPY of nd-matrix-1, never of the checkout itself. To regenerate:
//!   1. the copy of ndm1_synth_fm_dump.rs's step 1;
//!   2. in the copy, add `#[cfg(test)] mod dump_fm_unison_tmp;` to crates/nord-core/src/synth/mod.rs
//!      and copy this file to crates/nord-core/src/synth/dump_fm_unison_tmp.rs;
//!   3. SYNTH_FM_UNISON_OUT=<nord-vst>/tests/golden/synth_fm_unison_rust.h \
//!      SYNTH_FM_UNISON_TABLES_OUT=<nord-vst>/source/synth/fm_unison_tables.h \
//!      cargo test --release -p nord-core --lib dump_fm_unison_tmp -- --ignored
use super::fw_fm::voice::{inputs_for, pitch_term, position_word};
use super::fw_fm::{fm_stage1, fm_stage2, fm_table_for, partial_words, FmInputs, FmState};
use std::collections::BTreeMap;
use std::fmt::Write;

const WORDS_CSV: &str = include_str!("../../../../docs/research/data/synth-p-words.csv");

/// (bank, wave) of the runs: FM-H 1, FM-I 12 (0 st), FM-I 60 (+48).
const RUN_WAVES: [(u8, u8); 3] = [(1, 1), (2, 12), (2, 60)];
/// MIDI notes of the runs: C4 and the bottom key A0.
const RUN_NOTES: [f32; 2] = [60.0, 21.0];
const RUN_CALLS: usize = 16;
const LEVELS: [u8; 3] = [1, 2, 3];

/// p_index -> bits of strip type `ty` at variant (a, b) as written.
fn rows(ty: u8, a: u8, b: u8) -> BTreeMap<i32, u32> {
    let mut m = BTreeMap::new();
    for line in WORDS_CSV.lines().skip(1) {
        let f: Vec<&str> = line.split(',').collect();
        if f.len() < 7 || f[0] != ty.to_string() || f[1] != a.to_string() || f[2] != b.to_string() {
            continue;
        }
        m.insert(f[4].parse().unwrap(), u32::from_str_radix(f[5].trim_start_matches("0x"), 16).unwrap());
    }
    m
}

/// The words of UNISON level n: the a = b = 0 words with the a = n and b = n deltas applied.
fn level_words(ty: u8, n: u8) -> BTreeMap<i32, u32> {
    let mut m = rows(ty, 0, 0);
    assert!(!m.is_empty());
    for (k, v) in rows(ty, n, 0).into_iter().chain(rows(ty, 0, n)) {
        m.insert(k, v);
    }
    m
}

/// inputs_for(ty) with its static words read from `m` as inputs_for reads them from the type's.
fn inputs_at(ty: u8, m: &BTreeMap<i32, u32>) -> FmInputs {
    let g = |i: i32| m.get(&i).map_or(0.0, |b| f32::from_bits(*b));
    let mut inp = inputs_for(ty).expect("FM type");
    // the a = b = 0 map gives inputs_for's own words back (checked in dump)
    inp.ratio = [[g(-32), g(-31)], [g(-30), g(-29)]];
    inp.arm = std::array::from_fn(|k| g(-257 + k as i32));
    inp.weights = std::array::from_fn(|k| g(-16 + k as i32));
    inp.gain = [g(16), g(17)];
    inp
}

fn static_words(inp: &FmInputs) -> Vec<u32> {
    let mut v = Vec::new();
    v.extend(inp.ratio[0].iter().map(|x| x.to_bits()));
    v.extend(inp.ratio[1].iter().map(|x| x.to_bits()));
    v.extend(inp.arm.iter().map(|x| x.to_bits()));
    v.extend(inp.weights.iter().map(|x| x.to_bits()));
    v.extend(inp.gain.iter().map(|x| x.to_bits()));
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

#[test]
#[ignore]
fn dump() {
    let mut t = String::from(
        "#pragma once\n\
         // GENERATED from nd-matrix-1 fw_fm/voice.rs (inputs_for) and docs/research/data/synth-p-words.csv\n\
         // by tools/ndm1_synth_fm_unison_dump.rs; do not edit. PolyForm Noncommercial 1.0.0.\n\
         //\n\
         // kLevelWordBits[t][level - 1]: the static inputs of the FM stage for strip type 49 + t at\n\
         // UNISON level 1..3 ((a, b) = (n, n), ASSUMED), in fm_tables.h's kTypeWordBits order.\n\
         #include <cstdint>\n\nnamespace nordvst::synth::fm_words {\n\n\
         inline constexpr std::uint32_t kLevelWordBits[5][3][26] = {\n",
    );
    for ty in 49..=53u8 {
        assert_eq!(static_words(&inputs_at(ty, &level_words(ty, 0))), static_words(&inputs_for(ty).unwrap()));
        t.push_str("    {\n");
        for n in LEVELS {
            writeln!(t, "        {{{}}},", hex(&static_words(&inputs_at(ty, &level_words(ty, n)))).replace("\n    ", "\n         "))
                .unwrap();
        }
        t.push_str("    },\n");
    }
    t.push_str("};\n\n}  // namespace nordvst::synth::fm_words\n");
    std::fs::write(std::env::var("SYNTH_FM_UNISON_TABLES_OUT").expect("SYNTH_FM_UNISON_TABLES_OUT"), t).unwrap();

    let mut o = String::from(
        "// GENERATED from nd-matrix-1 fw_fm/ (stage1.rs, stage2.rs, generator.rs, voice.rs) by\n\
         // tools/ndm1_synth_fm_unison_dump.rs; do not edit. PolyForm Noncommercial 1.0.0.\n\
         // kRun: [category 0..4][level 1..3][wave][note], kRunCalls calls of 4 samples x 2 lanes ([k][lane]).\n\
         #pragma once\n#include <cstdint>\n\nnamespace nordvst::golden::synth_fm_unison {\n\n",
    );
    writeln!(o, "inline constexpr int kRunCalls = {RUN_CALLS};").unwrap();
    let waves: Vec<u32> = RUN_WAVES.iter().map(|(b, w)| u32::from(*b) * 256 + u32::from(*w)).collect();
    writeln!(o, "inline constexpr std::uint32_t kRunWave[{}] = {{{}}};", waves.len(), hex(&waves)).unwrap();
    let notes: Vec<u32> = RUN_NOTES.iter().map(|n| n.to_bits()).collect();
    writeln!(o, "inline constexpr std::uint32_t kRunNote[{}] = {{{}}};", notes.len(), hex(&notes)).unwrap();
    let mut run = Vec::new();
    for cat in 0..5u8 {
        let ty = 49 + cat;
        for n in LEVELS {
            let base = inputs_at(ty, &level_words(ty, n));
            for (bank, wave) in RUN_WAVES {
                let (a4, a8) = partial_words(bank, wave).unwrap();
                let table = fm_table_for(ty, a4, a8).unwrap();
                for note in RUN_NOTES {
                    let mut inp = base;
                    inp.p0 = [pitch_term(note); 2];
                    inp.pos = [position_word(note - 60.0); 2];
                    let mut st = FmState::default();
                    for _ in 0..RUN_CALLS {
                        let out = match ty {
                            49 | 53 => fm_stage1(&mut st, &inp, &table),
                            _ => fm_stage2(&mut st, &inp, &table),
                        };
                        for s in out {
                            run.push(s[0].to_bits());
                            run.push(s[1].to_bits());
                        }
                    }
                }
            }
        }
    }
    writeln!(o, "inline constexpr std::uint32_t kRun[{}] = {{\n    {}}};", run.len(), hex(&run)).unwrap();
    o.push_str("\n}  // namespace nordvst::golden::synth_fm_unison\n");
    std::fs::write(std::env::var("SYNTH_FM_UNISON_OUT").expect("SYNTH_FM_UNISON_OUT"), o).unwrap();
}
