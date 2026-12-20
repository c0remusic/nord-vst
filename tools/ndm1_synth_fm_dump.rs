//! Source of tests/golden/synth_fm_rust.h and source/synth/fm_tables.h: nd-matrix-1's firmware FM
//! oscillator (strip types 49..53, Core 2 stages 0x124269 / 0x12453F, fw_fm/), for the C++ port of
//! source/synth/fm.h to be held to it word for word.
//!
//! fm_tables.h: the static stage inputs of each type as `voice.rs inputs_for` builds them from the
//! P words (`p_words.rs words_of_type`): ratios P[-32..-29], ARM words P[-257..-246], weights
//! P[-16..-9], gain P[16..17].
//!
//! synth_fm_rust.h:
//! - kCase: nd-matrix-1's 20 stage goldens (tests_fw_fm_golden.rs, the Python models equal to the
//!   listing interpreter), with the words its Rust gives on them (fm_stage1 / fm_stage2 on the
//!   committed table fm_table(ty)) and the accumulators after the call;
//! - kCsvTable: the five committed tables (docs/research/data/synth-fm-tables.csv, fm_table);
//! - kGrid*: the generator fm_table_for on nd-matrix-1's variant grid (5 types x a4 {0, 1} x
//!   a8 {0x20000, 0x80000, 0x180000}), every word; kSelectFnv: FNV-1a 64 of the table of every
//!   selectable wave (5 categories x FM-H 0..24 then FM-I 0..60, partial_words);
//! - kPartial: partial_words of banks 1 and 2, waves 0..61 (0xFFFFFFFF: None);
//! - kPos* / kPitch*: position_word and pitch_term on a grid;
//! - kRun*: FmVoice::select + set_note + render4 from a fresh voice, lane 0, per category, wave
//!   and note; kLongFnv: FNV of both lanes over a long run.
//!
//! fw_fm is private to nd-matrix-1's synth module, so this is a unit-test module of a COPY of
//! nd-matrix-1, never of the checkout itself. To regenerate:
//!   1. copy crates/nord-core, crates/nord-sharc, docs/research and Cargo.lock of nd-matrix-1 to a
//!      scratch directory, with a workspace Cargo.toml listing those two crates;
//!   2. in the copy, add `#[cfg(test)] mod dump_fm_tmp;` to crates/nord-core/src/synth/mod.rs
//!      and copy this file to crates/nord-core/src/synth/dump_fm_tmp.rs;
//!   3. SYNTH_FM_RUST_OUT=<nord-vst>/tests/golden/synth_fm_rust.h \
//!      SYNTH_FM_TABLES_OUT=<nord-vst>/source/synth/fm_tables.h \
//!      cargo test --release -p nord-core --lib dump_fm_tmp -- --ignored --nocapture
use super::fw_fm::voice::{inputs_for, pitch_term, position_word};
use super::fw_fm::{fm_stage1, fm_stage2, fm_table, fm_table_for, partial_words, FmInputs, FmState, FmVoice};
use super::tests_fw_fm_golden::CASES;
use std::fmt::Write;

/// (bank, wave) of the voice runs: FM-H 0 (partial 0.5), 1, 24; FM-I 0 (-12), 12 (0), 60 (+48).
const RUN_WAVES: [(u8, u8); 6] = [(1, 0), (1, 1), (1, 24), (2, 0), (2, 12), (2, 60)];
/// MIDI notes of the voice runs: the bottom key A0, C4, a fractional note, the top key C8.
const RUN_NOTES: [f32; 4] = [21.0, 60.0, 60.5, 108.0];
const RUN_CALLS: usize = 16;
const LONG_CALLS: usize = 2048;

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

fn arr64(out: &mut String, name: &str, v: &[u64]) {
    let s: Vec<String> = v.iter().map(|w| format!("{w:#018x}")).collect();
    let rows: Vec<String> = s.chunks(4).map(|c| c.join(", ")).collect();
    writeln!(out, "inline constexpr std::uint64_t {name}[{}] = {{\n    {}}};", v.len(), rows.join(",\n    "))
        .unwrap();
}

fn fnv(words: &[u32]) -> u64 {
    words.iter().fold(0xCBF2_9CE4_8422_2325u64, |h, w| {
        w.to_le_bytes()
            .iter()
            .fold(h, |h, b| (h ^ *b as u64).wrapping_mul(0x0000_0100_0000_01B3))
    })
}

fn bits2(v: [f32; 2]) -> [u32; 2] {
    [v[0].to_bits(), v[1].to_bits()]
}

/// The 26 static words of a type: ratio x4, arm x12, weights x8, gain x2.
fn static_words(inp: &FmInputs) -> Vec<u32> {
    let mut v = Vec::new();
    v.extend(bits2(inp.ratio[0]));
    v.extend(bits2(inp.ratio[1]));
    v.extend(inp.arm.iter().map(|x| x.to_bits()));
    v.extend(inp.weights.iter().map(|x| x.to_bits()));
    v.extend(bits2(inp.gain));
    v
}

fn tables_header() -> String {
    let mut o = String::new();
    o.push_str(
        "#pragma once\n\
         // GENERATED from nd-matrix-1 fw_fm/voice.rs (inputs_for) and p_words.rs (words_of_type) by\n\
         // tools/ndm1_synth_fm_dump.rs; do not edit. PolyForm Noncommercial 1.0.0.\n\
         //\n\
         // kTypeWordBits[t]: the static inputs of the FM stage for strip type 49 + t as float32 words:\n\
         // ratio[0] = P[-32], P[-31]; ratio[1] = P[-30], P[-29]; arm[12] = P[-257 .. -246] (ARM words\n\
         // DM(0xC1599 ..), the stage's DM(I1-29 .. I1-18)); weights[8] = P[-16 .. -9]; gain = P[16],\n\
         // P[17]. VERIFIED there (run): the ARM strip apply writes them (docs/research/fm-banks-1-2.md s6).\n\
         #include <cstdint>\n\nnamespace nordvst::synth::fm_words {\n\n",
    );
    o.push_str("inline constexpr std::uint32_t kTypeWordBits[5][26] = {\n");
    for ty in 49..=53u8 {
        let inp = inputs_for(ty).expect("FM type");
        writeln!(o, "    {{{}}},", hex(&static_words(&inp)).replace("\n    ", "\n     ")).unwrap();
    }
    o.push_str("};\n\n}  // namespace nordvst::synth::fm_words\n");
    o
}

#[test]
#[ignore]
fn dump() {
    let path = std::env::var("SYNTH_FM_TABLES_OUT").expect("SYNTH_FM_TABLES_OUT");
    std::fs::write(path, tables_header()).unwrap();

    let mut o = String::new();
    o.push_str(
        "// GENERATED from nd-matrix-1 fw_fm/ (stage1.rs, stage2.rs, generator.rs, table.rs, voice.rs)\n\
         // and tests_fw_fm_golden.rs by tools/ndm1_synth_fm_dump.rs; do not edit. PolyForm\n\
         // Noncommercial 1.0.0. kCase rows: stage, type, p0 x2, ratio x4, inc_scale, pos x2, x x2,\n\
         // arm x12, weights x8, gain x2, acc x16 ([pass][slot][lane]), Python out x8 ([k][lane]),\n\
         // Rust out x8, Rust acc after x16.\n\
         #pragma once\n#include <cstdint>\n\nnamespace nordvst::golden::synth_fm {\n\n",
    );

    // the stage goldens, with nd-matrix-1's Rust on them
    writeln!(o, "inline constexpr int kCases = {};", CASES.len()).unwrap();
    writeln!(o, "inline constexpr int kCaseWords = 83;").unwrap();
    let mut rows = Vec::new();
    let mut worst = 0.0f32;
    for c in &CASES {
        let f = f32::from_bits;
        let inp = FmInputs {
            p0: c.p0.map(f),
            ratio: [c.ratio[0].map(f), c.ratio[1].map(f)],
            inc_scale: c.inc_scale,
            pos: c.pos,
            x: c.x.map(f),
            arm: c.arm.map(f),
            weights: c.weights.map(f),
            gain: c.gain.map(f),
        };
        let mut st = FmState { acc: c.acc };
        let table = fm_table(c.ty).unwrap();
        let out = match c.stage {
            1 => fm_stage1(&mut st, &inp, table),
            _ => fm_stage2(&mut st, &inp, table),
        };
        let mut r = vec![u32::from(c.stage), u32::from(c.ty)];
        r.extend(c.p0);
        r.extend(c.ratio.iter().flatten());
        r.push(c.inc_scale);
        r.extend(c.pos);
        r.extend(c.x);
        r.extend(c.arm);
        r.extend(c.weights);
        r.extend(c.gain);
        r.extend(c.acc.iter().flatten().flatten());
        r.extend(c.out.iter().flatten());
        for (k, s) in out.iter().enumerate() {
            for l in 0..2 {
                worst = worst.max((s[l] - f(c.out[k][l])).abs());
                r.push(s[l].to_bits());
            }
        }
        r.extend(st.acc.iter().flatten().flatten());
        assert_eq!(r.len(), 83);
        rows.extend(r);
    }
    println!("Rust against the Python goldens: max |error| {worst:e}");
    arr(&mut o, "kCase", &rows);

    // the committed tables
    let mut csv = Vec::new();
    for ty in 49..=53u8 {
        csv.extend(fm_table(ty).unwrap().iter());
    }
    arr(&mut o, "kCsvTable", &csv);

    // the generator on the variant grid and on every selectable wave
    let (mut grid_key, mut grid) = (Vec::new(), Vec::new());
    for ty in 49..=53u8 {
        for a4 in [0u32, 1] {
            for a8 in [0x20000u32, 0x80000, 0x180000] {
                grid_key.extend([u32::from(ty), a4, a8]);
                grid.extend(fm_table_for(ty, a4, a8).unwrap().iter());
            }
        }
    }
    arr(&mut o, "kGridKey", &grid_key);
    arr(&mut o, "kGrid", &grid);
    let mut sel = Vec::new();
    for cat in 0..5u8 {
        for (bank, n) in [(1u8, 25u8), (2, 61)] {
            for wave in 0..n {
                let (a4, a8) = partial_words(bank, wave).unwrap();
                sel.push(fnv(&fm_table_for(49 + cat, a4, a8).unwrap()));
            }
        }
    }
    arr64(&mut o, "kSelectFnv", &sel);
    let mut part = Vec::new();
    for bank in [1u8, 2] {
        for wave in 0..62u8 {
            match partial_words(bank, wave) {
                Some((a4, a8)) => part.extend([a4, a8]),
                None => part.extend([u32::MAX, u32::MAX]),
            }
        }
    }
    arr(&mut o, "kPartial", &part);

    // pitch words
    let semis: Vec<f32> = vec![-60.0, -39.0, -1.0, -0.5, -0.25, 0.0, 0.3, 0.5, 1.0, 1.5, 2.5, 11.97, 48.0, 67.0, 88.0, 89.0, 1000.0];
    arr(&mut o, "kPosSemi", &semis.iter().map(|s| s.to_bits()).collect::<Vec<_>>());
    arr(&mut o, "kPosWord", &semis.iter().map(|s| position_word(*s)).collect::<Vec<_>>());
    let midis: Vec<f32> = vec![0.0, 21.0, 36.0, 48.0, 59.5, 60.0, 60.5, 61.0, 69.0, 72.0, 96.0, 108.0, 115.3, 127.0];
    arr(&mut o, "kPitchMidi", &midis.iter().map(|s| s.to_bits()).collect::<Vec<_>>());
    arr(&mut o, "kPitchTerm", &midis.iter().map(|m| pitch_term(*m).to_bits()).collect::<Vec<_>>());

    // the voice
    let wave_bits: Vec<u32> = RUN_WAVES.iter().map(|(b, w)| u32::from(*b) * 256 + u32::from(*w)).collect();
    arr(&mut o, "kRunWave", &wave_bits);
    arr(&mut o, "kRunNote", &RUN_NOTES.iter().map(|m| m.to_bits()).collect::<Vec<_>>());
    writeln!(o, "inline constexpr int kRunCalls = {RUN_CALLS};").unwrap();
    let mut runs = Vec::new();
    for cat in 0..5u8 {
        for (bank, wave) in RUN_WAVES {
            for note in RUN_NOTES {
                let mut v = FmVoice::select(bank, cat, wave).unwrap();
                v.set_note(note);
                for _ in 0..RUN_CALLS {
                    runs.extend(v.render4().iter().map(|s| s[0].to_bits()));
                }
            }
        }
    }
    arr(&mut o, "kRun", &runs);
    writeln!(o, "inline constexpr int kLongCalls = {LONG_CALLS};").unwrap();
    let mut long = Vec::new();
    for cat in 0..5u8 {
        for (bank, wave) in [(1u8, 1u8), (2, 12)] {
            let mut v = FmVoice::select(bank, cat, wave).unwrap();
            v.set_note(60.0);
            let mut w = Vec::new();
            for _ in 0..LONG_CALLS {
                for s in v.render4() {
                    w.extend([s[0].to_bits(), s[1].to_bits()]);
                }
            }
            long.push(fnv(&w));
        }
    }
    arr64(&mut o, "kLongFnv", &long);

    o.push_str("\n}  // namespace nordvst::golden::synth_fm\n");
    let path = std::env::var("SYNTH_FM_RUST_OUT").expect("SYNTH_FM_RUST_OUT");
    std::fs::write(path, o).unwrap();
}
