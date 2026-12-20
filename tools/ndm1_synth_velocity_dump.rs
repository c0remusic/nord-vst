//! Source of tests/golden/synth_velocity_rust.h: nd-matrix-1's key byte, key_velocity.rs
//! `key_velocity_g` (the ARM curve of the MIDI velocity), and its amp velocity law, fw_velocity.rs
//! `amp_gain(setting, g)` for every setting 0..=3 and key byte 0..=127, and the oracle rows
//! nd-matrix-1 holds it to (synth-velocity-law.csv, `amp`), for source/synth/adr.h keyByteOf and
//! ampVelocityGain to be held to them word for word.
//!
//! A unit-test module of a COPY of nd-matrix-1, never of the checkout itself. To regenerate:
//!   1. copy crates/nord-core, crates/nord-sharc, docs/research and Cargo.lock of nd-matrix-1 to a
//!      scratch directory, with a workspace Cargo.toml listing those two crates;
//!   2. in the copy, add `#[cfg(test)] mod dump_velocity_tmp;` to crates/nord-core/src/synth/mod.rs
//!      and copy this file to crates/nord-core/src/synth/dump_velocity_tmp.rs;
//!   3. SYNTH_VELOCITY_RUST_OUT=<nord-vst>/tests/golden/synth_velocity_rust.h \
//!      cargo test --release -p nord-core --lib dump_velocity_tmp -- --ignored
use super::fw_velocity::amp_gain;
use super::key_velocity::key_velocity_g;
use std::fmt::Write;

fn arr(out: &mut String, name: &str, v: &[u32]) {
    let body = v
        .iter()
        .map(|w| format!("{w:#010x}"))
        .collect::<Vec<_>>()
        .chunks(8)
        .map(|c| c.join(", "))
        .collect::<Vec<_>>()
        .join(",\n    ");
    writeln!(out, "inline constexpr std::uint32_t {name}[{}] = {{\n    {body}}};", v.len()).unwrap();
}

#[test]
#[ignore]
fn dump() {
    let mut o = String::new();
    o.push_str(
        "// GENERATED from nd-matrix-1 key_velocity.rs, fw_velocity.rs (amp_gain) and its oracle CSV\n\
         // synth-velocity-law.csv by tools/ndm1_synth_velocity_dump.rs; do not edit.\n\
         // PolyForm Noncommercial 1.0.0.\n\
         #pragma once\n#include <cstdint>\n\nnamespace nordvst::golden::synth_velocity {\n\n",
    );
    // amp_gain(setting, g), setting-major: [4 x 128]
    let mut gains = Vec::new();
    for s in 0..=3u8 {
        for g in 0..=127u8 {
            gains.push(amp_gain(s, g).to_bits());
        }
    }
    arr(&mut o, "kAmpGain", &gains);
    // key_velocity_g(v), the key byte of MIDI velocity v, v = 0..=127 (0 clamped to 1)
    let keys: Vec<u32> = (0..=127u8).map(|v| u32::from(key_velocity_g(v))).collect();
    arr(&mut o, "kKeyVelocityG", &keys);
    let csv = include_str!("../../../../docs/research/data/synth-velocity-law.csv");
    let mut rows = Vec::new();
    for l in csv.lines().skip(1) {
        let c: Vec<&str> = l.trim().split(',').collect();
        if c[0] == "amp" {
            rows.extend([
                c[1].parse::<u32>().unwrap(),
                c[2].parse().unwrap(),
                u32::from_str_radix(c[3].trim_start_matches("0x"), 16).unwrap(),
            ]);
        }
    }
    writeln!(o, "inline constexpr int kOracleAmpRows = {};", rows.len() / 3).unwrap();
    arr(&mut o, "kOracleAmp", &rows); // setting, g, V word
    o.push_str("\n}  // namespace nordvst::golden::synth_velocity\n");
    let path = std::env::var("SYNTH_VELOCITY_RUST_OUT").expect("SYNTH_VELOCITY_RUST_OUT");
    std::fs::write(path, o).unwrap();
}
