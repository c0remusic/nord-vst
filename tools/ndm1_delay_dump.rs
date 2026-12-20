//! Source of tests/golden/delay_rust.h: nd-matrix-1's DELAY, for the C++ port (source/fx/delay.h)
//! to be held to it word for word. Three parts:
//!   - the free running time law fw_delay_time::delay_word for every 14-bit value;
//!   - the tempo sync word fw_delay_sync::sync_word for every division at four tempi;
//!   - the engine's delay stage (delay.rs process_delay) at F = 43 402.34375 Hz with the firmware
//!     time and mix laws on (firmware_fx.delay_time, delay_laws), one setting per run, with one
//!     change half way (TEMPO, or the effect's variation). Input: a burst of the seeded LCG noise
//!     over the first half, then silence, so the second half is the repeats alone. Short runs
//!     (2 048 frames) keep every word; two long runs (140 000 frames, past the wrap of the
//!     131 072-frame line and of the 4 096-frame effect ring) keep the FNV-1a 64 of all their words
//!     and the last 256 frames.
//!
//! The unit departs from the engine in two places, where the Stage 4's manual does (delay.h), so
//! the engine is patched first in crates/nord-core/src/fx/delay.rs: process_delay returns
//! `[l * dry + fb_l * wet, r * dry + fb_r * wet]` (it read dl, dr), and ENS drops
//! `self.dfx_buf_l[w] = l;`, the restore after its three taps. The runs with no FILTER, ANALOG or
//! ENS are the same words without the patch.
//!
//! Not built here. To regenerate, in a COPY of nd-matrix-1, so patched:
//!   1. copy this file to crates/nord-core/src/fx/golden_tmp.rs
//!   2. add `#[cfg(test)] mod golden_tmp;` to crates/nord-core/src/fx/mod.rs
//!   3. DELAY_RUST_OUT=<nord-vst>/tests/golden/delay_rust.h \
//!      cargo test --release -p nord-core --lib dump_delay_reference -- --ignored
use super::{fw_delay_sync, fw_delay_time, DelayFeedbackFx, DelayFilterMode, LayerFxChain};

const FRAMES: usize = 2048;
/// The frame at which the second setting applies (a multiple of the unit's 4-frame call).
const CHANGE: usize = 1024;
const LONG_FRAMES: usize = 140_000;
const LONG_CHANGE: usize = 70_000;
const TAIL: usize = 256;
const RATE: f32 = 43_402.343_75;
const BPMS: [f64; 4] = [30.0, 97.3, 120.0, 240.0];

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

fn ints(v: &[u32], per: usize) -> String {
    v.iter()
        .map(u32::to_string)
        .collect::<Vec<_>>()
        .chunks(per)
        .map(|c| c.join(", "))
        .collect::<Vec<_>>()
        .join(",\n    ")
}

/// FNV-1a 64 of the words as little endian bytes.
fn fnv(v: &[u32]) -> u64 {
    let mut h: u64 = 0xcbf2_9ce4_8422_2325;
    for w in v {
        for b in w.to_le_bytes() {
            h ^= u64::from(b);
            h = h.wrapping_mul(0x0000_0100_0000_01b3);
        }
    }
    h
}

/// One setting: TEMPO before and after the change, FEEDBACK, MIX (0..127), effect (0 none,
/// 1 CHOR, 2 VIBE, 3 ENS, 4 FLAM, 5 SPACE), variation before and after the change, filter (0 none,
/// 1 HP, 2 LP, 3 BP), ping-pong, analog.
type Setting = ([u16; 2], u8, u8, u8, [bool; 2], u8, bool, bool);

/// The output words of one run of `frames` frames, the second setting from `change` on.
fn run(s: Setting, frames: usize, change: usize) -> Vec<u32> {
    let (tempo, feedback, mix, effect, var, filter, ping_pong, analog) = s;
    let mut fx = LayerFxChain::new(RATE);
    fx.firmware_fx.delay_time = true;
    fx.firmware_fx.delay_laws = true;
    fx.delay_enabled = true;
    fx.delay_rate_raw = Some(tempo[0]);
    fx.delay_feedback = (f32::from(feedback) / 127.0).clamp(0.0, 0.95);
    fx.delay_mix = (f32::from(mix) / 127.0).clamp(0.0, 1.0);
    fx.delay_fx = match effect {
        1 => DelayFeedbackFx::Chorus,
        2 => DelayFeedbackFx::Vibe,
        3 => DelayFeedbackFx::Ensemble,
        4 => DelayFeedbackFx::Flam,
        5 => DelayFeedbackFx::Space,
        _ => DelayFeedbackFx::Off,
    };
    fx.delay_fx_variation = var[0];
    fx.delay_filter = match filter {
        1 => DelayFilterMode::Hp,
        2 => DelayFilterMode::Lp,
        3 => DelayFilterMode::Bp,
        _ => DelayFilterMode::Off,
    };
    fx.delay_ping_pong = ping_pong;
    fx.delay_analog = analog;
    // what the engine does on a program load (program.rs)
    fx.snap_delay_time(120.0);
    let inv_fs = 1.0 / fx.sample_rate;
    let mut state = 0x2545_F491u32;
    let mut out = Vec::with_capacity(2 * frames);
    for n in 0..frames {
        if n == change {
            fx.delay_rate_raw = Some(tempo[1]);
            fx.delay_fx_variation = var[1];
        }
        let x = if n < change { noise(&mut state) } else { [0.0; 2] };
        let y = fx.process_delay(x[0], x[1], 120.0, inv_fs);
        out.extend(y.map(f32::to_bits));
    }
    out
}

fn fields(s: Setting) -> String {
    let (tempo, feedback, mix, effect, var, filter, ping_pong, analog) = s;
    format!(
        "{{{}, {}}}, {feedback}, {mix}, {effect}, {{{}, {}}}, {filter}, {ping_pong}, {analog}",
        tempo[0], tempo[1], var[0], var[1]
    )
}

#[test]
#[ignore]
fn dump_delay_reference() {
    let settings: [Setting; 11] = [
        ([16000, 16000], 90, 64, 0, [false, false], 0, false, false),
        ([16200, 16200], 80, 100, 1, [false, true], 0, false, false),
        ([16100, 16100], 70, 64, 2, [false, true], 0, false, false),
        ([16300, 16300], 100, 40, 3, [false, true], 0, false, false),
        ([16050, 16050], 85, 127, 4, [false, true], 0, false, false),
        ([16383, 16383], 110, 64, 5, [false, true], 0, false, false),
        ([16150, 16150], 120, 90, 0, [false, false], 1, false, false),
        ([16250, 16250], 127, 64, 0, [false, false], 2, false, false),
        ([16000, 16000], 110, 80, 0, [false, false], 3, false, false),
        ([16100, 16100], 100, 64, 1, [true, true], 2, true, false),
        ([16000, 15500], 115, 70, 0, [false, false], 2, false, true),
    ];
    let long: [Setting; 2] = [
        ([0, 0], 120, 64, 3, [false, true], 2, false, false),
        ([0, 8192], 110, 90, 4, [false, true], 0, true, true),
    ];
    let mut s = String::new();
    s.push_str("// GENERATED from nd-matrix-1 fw_delay_time.rs, fw_delay_sync.rs and the engine's delay\n");
    s.push_str("// stage (delay.rs process_delay, firmware time and mix laws on, patched as the tool says) by tools/ndm1_delay_dump.rs;\n");
    s.push_str("// do not edit. PolyForm Noncommercial 1.0.0. Input: the seeded LCG of the dump.\n");
    s.push_str("#pragma once\n#include <cstdint>\n\nnamespace golden::delay_rust {\n\n");
    let words: Vec<u32> = (0..=fw_delay_time::MAX_RATE)
        .map(|v| fw_delay_time::delay_word(v) as u32)
        .collect();
    s.push_str("// delay_word(v), v = 0 .. 16383: the free running tap word c[0x15].\n");
    s.push_str(&format!(
        "inline constexpr std::uint16_t kTimeWords[{}] = {{\n    {}\n}};\n\n",
        words.len(),
        ints(&words, 16)
    ));
    s.push_str("// sync_word(v, bpm) for v = 128 i, i = 0 .. 127, at each of kBpms.\n");
    s.push_str(&format!(
        "inline constexpr double kBpms[{}] = {{{}}};\n",
        BPMS.len(),
        BPMS.map(|b| format!("{b:?}")).join(", ")
    ));
    s.push_str(&format!("inline constexpr std::uint16_t kSyncWords[{}][128] = {{\n", BPMS.len()));
    for bpm in BPMS {
        let w: Vec<u32> = (0..128u16)
            .map(|i| fw_delay_sync::sync_word(i * 128, bpm) as u32)
            .collect();
        s.push_str(&format!("  {{\n    {}\n  }},\n", ints(&w, 16)));
    }
    s.push_str("};\n\n");
    s.push_str(&format!("inline constexpr int kFrames = {FRAMES};\n"));
    s.push_str(&format!("inline constexpr int kChange = {CHANGE};\n"));
    s.push_str(&format!("inline constexpr int kLongFrames = {LONG_FRAMES};\n"));
    s.push_str(&format!("inline constexpr int kLongChange = {LONG_CHANGE};\n"));
    s.push_str(&format!("inline constexpr int kTail = {TAIL};\n"));
    s.push_str("inline constexpr std::uint32_t kSeed = 0x2545F491u;\n\n");
    s.push_str("// Settings (before and after the change where paired): tempo, feedback, mix, effect,\n");
    s.push_str("// variation, filter, ping-pong, analog.\n");
    s.push_str("struct Setting { int tempo[2]; int feedback, mix, effect; bool variation[2]; int filter; bool pingPong, analog; };\n");
    s.push_str("struct Unit { Setting s; std::uint32_t out[2 * kFrames]; };\n");
    s.push_str("inline constexpr Unit kUnits[] = {\n");
    for st in settings {
        let out = run(st, FRAMES, CHANGE);
        s.push_str(&format!("    {{{{{}}}, {{\n        {}\n    }}}},\n", fields(st), hex(&out)));
    }
    s.push_str("};\n\n");
    s.push_str("// kLongFrames frames: FNV-1a 64 of all the output words, and the last kTail frames.\n");
    s.push_str("struct Long { Setting s; std::uint64_t fnv; std::uint32_t tail[2 * kTail]; };\n");
    s.push_str("inline constexpr Long kLong[] = {\n");
    for st in long {
        let out = run(st, LONG_FRAMES, LONG_CHANGE);
        s.push_str(&format!(
            "    {{{{{}}}, {:#018x}u, {{\n        {}\n    }}}},\n",
            fields(st),
            fnv(&out),
            hex(&out[out.len() - 2 * TAIL..])
        ));
    }
    s.push_str("};\n\n}\n");
    let path = std::env::var("DELAY_RUST_OUT").expect("DELAY_RUST_OUT");
    std::fs::write(path, s).unwrap();
}
