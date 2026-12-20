//! Source of tests/golden/synth_wave_rust.h: nd-matrix-1's WAVE bank (fw_wave.rs wave_bank_sample)
//! and its run-time tables (fw_wave_tables.rs tables_from_file), for the C++ port of
//! source/synth/wave_bank.h to be held to them word for word.
//!
//! synth_wave_rust.h holds no table data, only fingerprints and output words:
//! - kBoot*: the stage on the boot table (fw_super2.rs tables(), wave id 0 `Second`) at 2F
//!   (dt = i_sy = f / 2F) from WaveBankState::default, over pitches up to the top key and above;
//! - kTable*: the 46 tables nd-matrix-1 builds from the user's OS update file, through its own
//!   extraction (os_update + FirmwareContainer + tables_from_code): FNV-1a 64 of each table's rows
//!   and wave words, the wave word counts, and the stage on each table over a few pitches.
//!
//! fw_wave.rs and fw_wave_tables.rs are private to nd-matrix-1's synth module, so this is a
//! unit-test module of a COPY of nd-matrix-1, never of the checkout itself. To regenerate:
//!   1. copy crates/nord-core, crates/nord-sharc, docs/research and Cargo.lock of nd-matrix-1 to a
//!      scratch directory, with a workspace Cargo.toml listing those two crates;
//!   2. in the copy, add `#[cfg(test)] mod dump_wave_tmp;` to crates/nord-core/src/synth/mod.rs
//!      and copy this file to crates/nord-core/src/synth/dump_wave_tmp.rs;
//!   3. SYNTH_WAVE_IMAGE="<the update file, e.g. Update Nord Stage 4 OS v1.66.zip>" \
//!      SYNTH_WAVE_RUST_OUT=<nord-vst>/tests/golden/synth_wave_rust.h \
//!      cargo test --release -p nord-core --lib dump_wave_tmp -- --ignored
use super::fw_super2::{tables, Super24Tables};
use super::fw_wave::{wave_bank_sample, WaveBankState};
use super::fw_wave_tables::{tables_from_file, WAVE_TABLES};
use super::SY_FRAME_RATE_HZ;
use std::fmt::Write;

/// Pitches (Hz) of the boot rows: low A, C4, C6, the top key C8, two octaves above it (the
/// pitch with transpose and the osc envelope), 110, 440 and 8 kHz.
const BOOT_HZ: [f32; 8] = [55.0, 261.6256, 1046.502, 4186.009, 16744.04, 110.0, 440.0, 8000.0];
const BOOT_SAMPLES: usize = 256;
/// Pitches of the per-table rows: C2, C4, the top key, two octaves above it.
const TABLE_HZ: [f32; 4] = [65.40639, 261.6256, 4186.009, 16744.04];
const TABLE_SAMPLES: usize = 64;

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

fn arr64(out: &mut String, name: &str, v: &[u64]) {
    let s: Vec<String> = v.iter().map(|w| format!("{w:#018x}")).collect();
    let rows: Vec<String> = s.chunks(4).map(|c| c.join(", ")).collect();
    writeln!(
        out,
        "inline constexpr std::uint64_t {name}[{}] = {{\n    {}}};",
        v.len(),
        rows.join(",\n    ")
    )
    .unwrap();
}

/// fw_super2.rs tests fnv: FNV-1a 64 over the little-endian bytes of the words.
fn fnv(words: &[u32]) -> u64 {
    words.iter().fold(0xCBF2_9CE4_8422_2325u64, |h, w| {
        w.to_le_bytes()
            .iter()
            .fold(h, |h, b| (h ^ *b as u64).wrapping_mul(0x0000_0100_0000_01B3))
    })
}

fn run(t: &Super24Tables, hz: &[f32], n: usize, out: &mut Vec<u32>) {
    for &f in hz {
        let dt = f / (2.0 * SY_FRAME_RATE_HZ);
        let mut st = WaveBankState::default();
        for _ in 0..n {
            out.push(wave_bank_sample(&mut st, t, dt, dt).to_bits());
        }
    }
}

#[test]
#[ignore]
fn dump() {
    let image = std::env::var("SYNTH_WAVE_IMAGE").expect("SYNTH_WAVE_IMAGE");
    let mut o = String::new();
    o.push_str(
        "// GENERATED from nd-matrix-1 fw_wave.rs (wave_bank_sample) and fw_wave_tables.rs\n\
         // (tables_from_file) by tools/ndm1_synth_wave_dump.rs; do not edit. PolyForm\n\
         // Noncommercial 1.0.0. No table data: fingerprints and output words only. kBoot*: the\n\
         // boot table (wave id 0), kTable*: the 46 tables of the user's OS image.\n\
         #pragma once\n#include <cstdint>\n\nnamespace nordvst::golden::synth_wave {\n\n",
    );
    let hz: Vec<u32> = BOOT_HZ.iter().map(|f| f.to_bits()).collect();
    writeln!(o, "inline constexpr int kBootRows = {};", BOOT_HZ.len()).unwrap();
    writeln!(o, "inline constexpr int kBootSamples = {BOOT_SAMPLES};").unwrap();
    let dts: Vec<u32> = BOOT_HZ
        .iter()
        .map(|f| (f / (2.0 * SY_FRAME_RATE_HZ)).to_bits())
        .collect();
    arr(&mut o, "kBootHz", &hz);
    arr(&mut o, "kBootDt", &dts);
    let mut boot = Vec::new();
    run(tables(), &BOOT_HZ, BOOT_SAMPLES, &mut boot);
    arr(&mut o, "kBootOut", &boot);

    let all = tables_from_file(std::path::Path::new(&image), tables()).expect("tables");
    assert_eq!(all.len(), WAVE_TABLES);
    writeln!(o, "inline constexpr int kTables = {WAVE_TABLES};").unwrap();
    writeln!(o, "inline constexpr int kTableRows = {};", TABLE_HZ.len()).unwrap();
    writeln!(o, "inline constexpr int kTableSamples = {TABLE_SAMPLES};").unwrap();
    let tdts: Vec<u32> = TABLE_HZ
        .iter()
        .map(|f| (f / (2.0 * SY_FRAME_RATE_HZ)).to_bits())
        .collect();
    arr(&mut o, "kTableDt", &tdts);
    let rows: Vec<u64> = all.iter().map(|t| fnv(&t.rows)).collect();
    let wave: Vec<u64> = all.iter().map(|t| fnv(&t.wave)).collect();
    let words: Vec<u32> = all.iter().map(|t| t.wave.len() as u32).collect();
    arr64(&mut o, "kTableFnvRows", &rows);
    arr64(&mut o, "kTableFnvWave", &wave);
    arr(&mut o, "kTableWords", &words);
    let mut outs = Vec::new();
    for t in &all {
        run(t, &TABLE_HZ, TABLE_SAMPLES, &mut outs);
    }
    arr(&mut o, "kTableOut", &outs);

    o.push_str("\n}  // namespace nordvst::golden::synth_wave\n");
    let path = std::env::var("SYNTH_WAVE_RUST_OUT").expect("SYNTH_WAVE_RUST_OUT");
    std::fs::write(path, o).unwrap();
}
