//! Source of tests/golden/amp_rust.h: nd-matrix-1's own AMP SIM/EQ stages, for the C++ port to
//! be held to them. Two parts:
//!   - the cabinet alone (FwCabinet, fw_cabinet.rs) for each of the three impulse responses, on a
//!     seeded noise signal: the C++ cabinet must give the same words, bit for bit;
//!   - the unit's chain as amp_eq.rs composes it: FwAmpStage (drive + cabinet) or FwLp24, then
//!     FwEqStage, for every model, with one knob change half way. The knob changes are made when
//!     each stage's input reaches the change, so the stages' own buffering (4 frames, 2 for the
//!     EQ) is taken off exactly; the output is written without that latency.
//!
//! Not built here. To regenerate, in a checkout of nd-matrix-1:
//!   1. copy this file to crates/nord-core/src/fx/golden_tmp.rs
//!   2. add `#[cfg(test)] mod golden_tmp;` to crates/nord-core/src/fx/mod.rs
//!   3. AMP_RUST_OUT=<nord-vst>/tests/golden/amp_rust.h \
//!      cargo test --release -p nord-core --lib dump_amp_reference -- --ignored
//!   4. undo steps 1 and 2.
use super::fw_amp_stage::FwAmpStage;
use super::fw_cabinet::FwCabinet;
use super::fw_eq::FwEqStage;
use super::fw_lp24::{FwLp24, Lp24Mode};

const FRAMES: usize = 1024;
/// The frame at which the second setting applies (a multiple of the unit's 4-frame call).
const CHANGE: usize = 512;

/// The seeded LCG both sides compute the same way: a frame of noise in -0.5 .. 0.5.
fn noise(state: &mut u32) -> [f32; 2] {
    let mut next = || {
        *state = state.wrapping_mul(1_664_525).wrapping_add(1_013_904_223);
        (*state >> 8) as f32 / 16_777_216.0 - 0.5
    };
    let l = next();
    [l, next()]
}

fn hex(v: &[u32]) -> String {
    v.iter()
        .map(|w| format!("{w:#010x}"))
        .collect::<Vec<_>>()
        .chunks(8)
        .map(|c| c.join(", "))
        .collect::<Vec<_>>()
        .join(",\n        ")
}

fn cabinet(kind: u8) -> String {
    let mut c = FwCabinet::new(kind).unwrap();
    let mut state = 0x1234_5678u32;
    let mut out = Vec::new();
    for _ in 0..FRAMES {
        let y = c.process_frame(noise(&mut state));
        out.extend(y.map(f32::to_bits));
    }
    format!("    {{{kind}, {{\n        {}\n    }}}},\n", hex(&out))
}

/// One unit setting: model (0 none, 1 Small, 2 JC, 3 Twin, 4 LP, 5 HP), variation, then
/// drive, bass, mid, treble, mid freq index before and after CHANGE.
type Setting = (u8, bool, [i32; 2], [i32; 2], [i32; 2], [i32; 2], [i32; 2]);

fn unit(s: Setting) -> String {
    let (model, var, drive, bass, mid, treble, freq) = s;
    let f = |v: i32| v as f32;
    let kind = match model {
        1 => Some(5 + u8::from(var)),
        2 => Some(3 + u8::from(var)),
        3 => Some(1 + u8::from(var)),
        _ => None,
    };
    let filter = match model {
        4 => Some(Lp24Mode::Low),
        5 => Some(Lp24Mode::High),
        _ => None,
    };
    let eq_mid = |k: usize| if filter.is_some() { 0.0 } else { f(mid[k]) };
    let mut amp = kind.map(|k| FwAmpStage::new(k, f(drive[0])).unwrap());
    let mut lp = filter.map(|m| FwLp24::new(m, f(freq[0]), f(mid[0])));
    let mut eq = FwEqStage::new(f(bass[0]), eq_mid(0), f(treble[0]), f(freq[0]));
    let first = if kind.is_some() || filter.is_some() { 4 } else { 0 };
    let latency = first + 2;
    let mut state = 0x9E37_79B9u32;
    let mut out = Vec::new();
    for n in 0..FRAMES + latency {
        if n == CHANGE {
            if let Some(a) = &mut amp {
                a.set_drive(f(drive[1]));
            }
            if let Some(l) = &mut lp {
                l.set(f(freq[1]), f(mid[1]), false);
            }
        }
        if n == CHANGE + first {
            eq.set(f(bass[1]), eq_mid(1), f(treble[1]), f(freq[1]), false);
        }
        let mut x = if n < FRAMES { noise(&mut state) } else { [0.0; 2] };
        if let Some(a) = &mut amp {
            x = a.process_frame(x);
        }
        if let Some(l) = &mut lp {
            x = l.process_frame(x);
        }
        let y = eq.process_frame(x);
        if n >= latency {
            out.extend(y.map(f32::to_bits));
        }
    }
    let p = |a: [i32; 2]| format!("{{{}, {}}}", a[0], a[1]);
    format!(
        "    {{{model}, {var}, {}, {}, {}, {}, {}, {{\n        {}\n    }}}},\n",
        p(drive),
        p(bass),
        p(mid),
        p(treble),
        p(freq),
        hex(&out)
    )
}

#[test]
#[ignore]
fn dump_amp_reference() {
    let settings: [Setting; 10] = [
        (0, false, [0, 0], [0, 30], [45, -20], [-15, 60], [64, 100]),
        (1, false, [20, 110], [10, -40], [-30, 30], [20, -10], [40, 64]),
        (1, true, [64, 64], [0, 0], [0, 0], [0, 0], [64, 64]),
        (2, false, [100, 0], [-60, 60], [60, -60], [60, -60], [0, 127]),
        // not 127: settled there, FwAmpStage indexes past its tables and is silent (amp_drive.h)
        (2, true, [126, 50], [25, 5], [-5, 15], [-25, 35], [90, 30]),
        (3, false, [14, 90], [0, 20], [10, 0], [-30, 0], [64, 20]),
        (3, true, [45, 127], [-10, -10], [40, 40], [5, 5], [110, 110]),
        // no amp model: DRIVE 0, this chain has no tube overdrive (source/fx/tube_drive.h)
        (4, false, [0, 0], [15, -15], [-60, 40], [10, -20], [70, 30]),
        (5, false, [0, 0], [-20, 20], [30, -60], [-10, 20], [40, 90]),
        (4, true, [0, 0], [0, 0], [0, 60], [0, 0], [127, 0]),
    ];
    let mut s = String::new();
    s.push_str("// GENERATED from nd-matrix-1 FwCabinet (fw_cabinet.rs), FwAmpStage (fw_amp_stage.rs),\n");
    s.push_str("// FwLp24 (fw_lp24.rs) and FwEqStage (fw_eq.rs) by tools/ndm1_amp_dump.rs; do not edit.\n");
    s.push_str("// PolyForm Noncommercial 1.0.0. Input: the seeded LCG of the dump.\n");
    s.push_str("#pragma once\n#include <cstdint>\n\nnamespace golden::amp_rust {\n\n");
    s.push_str(&format!("inline constexpr int kFrames = {FRAMES};\n"));
    s.push_str(&format!("inline constexpr int kChange = {CHANGE};\n"));
    s.push_str("inline constexpr std::uint32_t kCabinetSeed = 0x12345678u, kUnitSeed = 0x9E3779B9u;\n\n");
    s.push_str("struct Cabinet { int kind; std::uint32_t out[2 * kFrames]; };\n");
    s.push_str("inline constexpr Cabinet kCabinets[] = {\n");
    for kind in [1u8, 3, 5] {
        s.push_str(&cabinet(kind));
    }
    s.push_str("};\n\n");
    s.push_str("// Settings before and after kChange: drive, bass, mid, treble, mid freq index.\n");
    s.push_str("struct Unit { int model; bool variation; int drive[2], bass[2], mid[2], treble[2], freq[2]; std::uint32_t out[2 * kFrames]; };\n");
    s.push_str("inline constexpr Unit kUnits[] = {\n");
    for st in settings {
        s.push_str(&unit(st));
    }
    s.push_str("};\n\n}\n");
    let path = std::env::var("AMP_RUST_OUT").expect("AMP_RUST_OUT");
    std::fs::write(path, s).unwrap();
}
