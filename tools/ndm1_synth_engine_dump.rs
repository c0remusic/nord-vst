//! Source of tests/golden/synth_engine_rust.h: nd-matrix-1's last ANALOG waves (PURE 6 white
//! noise, MISC 0..2, and the engine waveforms that stand in for the stages it has not modelled)
//! and its EMPIRICAL per-wave level and cutoff table, for the C++ ports of source/synth/misc.h,
//! engine_waves.h and wave_level.h to be held to them word for word. (Ticket 16 retired
//! engine_waves.h: the engine waveforms' rows are no longer read.)
//!
//! - PURE 6 and MISC 0..2: nd-matrix-1's own goldens (its Python bit-exact models,
//!   tests_fw_stage_golden.rs and tests_fw_stage_golden8.rs), with what its Rust gives on them
//!   called as its own tests call it; long Rust sequences from the voice-start state (the pink
//!   rows' slowest refresh is at 1024 samples); then running stages at 2F through the dispatcher
//!   nd-matrix-1 plays (`FwStageState::sample`, dt = f / 2F, i_sy = dt, phase + dt a sample).
//! - The engine waves (PURE 0..5, SUB OSC 1 and 2, SYNC 0, SHAPE 1, SHAPE SINE 6): the decoded
//!   legacy waveform each plays (cbin/synth_osc.rs map_osc_mode_and_wave), rendered by
//!   `SynthLayer::render_va` as render.rs calls it with no stage (no unison, no LFO), the pulse
//!   width set by synth_params.rs set_osc_ctrl from the knob as apply_oscillator clamps it, and
//!   the saw on SawModel::Firmware: the strip chain's FirmwareSy read at an increment equal to the
//!   stage increment (i_sy = dt, as every other port here). Plus the saw helper's golden grid
//!   (tests_hw_saw_golden.rs, its Python closed form).
//! - The table: PTable::FITTED (the default `--synth-p table`), each row's gain, shape scale and
//!   cutoff factor, row_type_cutoff_scale on every filter type, and PWave::for_osc_mode on every
//!   (category, wave); and the gains of the `--synth-p verified` table (PTableSpec::verified),
//!   the level wave_level.h plays, with each single-oscillator row's source words (type, P[16],
//!   oscillator 1 weight, the unrounded GAIN_PER_P16 product).
//!
//! Some of these are private to nd-matrix-1's synth module, so this is a unit-test module of a
//! COPY of nd-matrix-1, never of the checkout itself. To regenerate:
//!   1. copy crates/nord-core, crates/nord-sharc, docs/research and Cargo.lock of nd-matrix-1 to a
//!      scratch directory, with a workspace Cargo.toml listing those two crates;
//!   2. in the copy, add `#[cfg(test)] mod dump_engine_tmp;` to crates/nord-core/src/synth/mod.rs
//!      and copy this file to crates/nord-core/src/synth/dump_engine_tmp.rs;
//!   3. SYNTH_ENGINE_RUST_OUT=<nord-vst>/tests/golden/synth_engine_rust.h \
//!      cargo test --release -p nord-core --lib dump_engine_tmp -- --ignored
use super::fw_misc::{fm_core, lowpass_sample, pink_sample, PINK_ROWS};
use super::fw_sine_hp::OutputHighPass;
use super::tests_fw_stage_golden as g1;
use super::tests_fw_stage_golden8 as g8;
use super::tests_hw_saw_golden as gs;
use super::{
    firmware_saw, noise_sample, noise_step, row_type_cutoff_scale, FwStage, FwStageState,
    type_of, words_for, LfoDestination, PTable, PTableSpec, PWave, SawModel, SynthLayer, SynthOscMode,
    VaWaveform, GAIN_PER_P16,
    SUPERSAW_VOICES, SY_FRAME_RATE_HZ,
};
use crate::phase_wrap::wrap_pos;
use crate::synth_types::FilterModel;
use std::fmt::Write;

/// (pitch Hz, shape word) of the running rows: middle C at three knobs, the top key (MIDI 127),
/// a low A, and a knob above 1 (the pulse clamps it as apply_oscillator does).
const ROWS: [(f32, f32); 7] = [
    (261.6256, 0.0),
    (261.6256, 0.5),
    (1046.502, 1.0),
    (12543.854, 0.3),
    (55.0, 0.05),
    (440.0, 0.75),
    (440.0, 1.3),
];
const SAMPLES: usize = 256;
const LONG: usize = 4096;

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

fn words(v: impl IntoIterator<Item = f32>) -> Vec<u32> {
    v.into_iter().map(f32::to_bits).collect()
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

/// The engine waves: (category, wave, the decoded waveform, PURE pulse base width).
/// cbin/synth_osc.rs map_osc_mode_and_wave and synth_params.rs pulse_base_width.
const ENGINE: [(u8, u8, VaWaveform, f32); 11] = [
    (0, 0, VaWaveform::Sine, 0.5),
    (0, 1, VaWaveform::Triangle, 0.5),
    (0, 2, VaWaveform::Saw, 0.5),
    (0, 3, VaWaveform::Pulse, 0.5),
    (0, 4, VaWaveform::Pulse, 0.33),
    (0, 5, VaWaveform::Pulse, 0.10),
    (1, 1, VaWaveform::Saw, 0.5),
    (1, 2, VaWaveform::Saw, 0.5),
    (2, 0, VaWaveform::Saw, 0.5),
    (3, 1, VaWaveform::Saw, 0.5),
    (4, 6, VaWaveform::Sine, 0.5),
];

/// The firmware stages of this ticket, in kRun* order.
const FIRMWARE: [(u8, u8, FwStage); 4] = [
    (0, 6, FwStage::Noise),
    (7, 0, FwStage::MiscPink),
    (7, 1, FwStage::MiscLowpass),
    (7, 2, FwStage::MiscFm),
];

/// cbin/synth_raw.rs: kFltType 0..5 as the engine's filter model (0 and 3 read as LP12).
const MODELS: [FilterModel; 6] = [
    FilterModel::Lp12,
    FilterModel::Lp24,
    FilterModel::Ladder24,
    FilterModel::Lp12,
    FilterModel::BandPass,
    FilterModel::HighPass,
];

#[test]
#[ignore]
fn dump() {
    let mut o = String::new();
    o.push_str(
        "// GENERATED from nd-matrix-1 fw_stages (laws.rs, FwStageState::sample), fw_misc.rs,\n\
         // fw_sine_hp.rs, hw_saw.rs, render_va.rs, dsp.rs (poly_blep), synth_params.rs\n\
         // (set_osc_ctrl), p_table.rs, p_type.rs and p_wave_mode.rs by\n\
         // tools/ndm1_synth_engine_dump.rs; do not edit. PolyForm Noncommercial 1.0.0. The\n\
         // k*Python words are nd-matrix-1's own goldens (tests_fw_stage_golden.rs,\n\
         // tests_fw_stage_golden8.rs, tests_hw_saw_golden.rs).\n\
         // kFwRun*: PURE 6, MISC 0, MISC 1, MISC 2. kEngineRun*: the kEngineWaves order.\n\
         #pragma once\n#include <cstdint>\n\nnamespace nordvst::golden::synth_engine {\n\n",
    );

    // PURE 6: the LCG and its sample, the Python golden and a long Rust run from the seed.
    arr(&mut o, "kNoiseStatePython", &g1::NOISE_STATE);
    arr(&mut o, "kNoiseOutPython", &g1::NOISE_OUT);
    let (mut st, mut out) = (Vec::new(), Vec::new());
    let mut s = super::fw_stages::NOISE_SEED;
    for _ in 0..LONG {
        s = noise_step(s);
        st.push(s);
        out.push(noise_sample(s).to_bits());
    }
    arr(&mut o, "kNoiseState", &st);
    arr(&mut o, "kNoiseOut", &out);

    // MISC 0 and 1 from the voice-start state, as nd-matrix-1's own tests run them.
    arr(&mut o, "kPinkPython", &g8::PK_OUT);
    arr(&mut o, "kLowpassPython", &g8::LP_OUT);
    let (mut rows, mut counter, mut noise) = ([0.0f32; PINK_ROWS], 0u32, super::fw_stages::NOISE_SEED);
    let mut hp = OutputHighPass::default();
    arr(
        &mut o,
        "kPink",
        &words((0..LONG).map(|_| hp.process(pink_sample(&mut rows, &mut counter, &mut noise)))),
    );
    let (mut z, mut noise) = (0.0f32, super::fw_stages::NOISE_SEED);
    arr(&mut o, "kLowpass", &words((0..LONG).map(|_| lowpass_sample(&mut z, &mut noise))));

    // MISC 2's core on its golden grid.
    arr(&mut o, "kFmGridPhase", &g8::FM_PHASE);
    arr(&mut o, "kFmGridPhase2", &g8::FM_PHASE2);
    arr(&mut o, "kFmGridInc", &g8::FM_DT);
    arr(&mut o, "kFmGridShape", &g8::FM_SHAPE);
    arr(&mut o, "kFmGridPython", &g8::FM_OUT);
    let f = f32::from_bits;
    arr(
        &mut o,
        "kFmGridRust",
        &words((0..g8::FM_OUT.len()).map(|i| {
            fm_core(f(g8::FM_PHASE[i]), f(g8::FM_PHASE2[i]), f(g8::FM_DT[i]), f(g8::FM_SHAPE[i]))
        })),
    );

    // The saw helper's grid (the engine saw is this helper).
    arr(&mut o, "kSawGridPhase", &gs::HW_SAW_PHASE);
    arr(&mut o, "kSawGridInc", &gs::HW_SAW_INC);
    arr(&mut o, "kSawGridPython", &gs::HW_SAW_OUT);
    arr(
        &mut o,
        "kSawGridRust",
        &words((0..gs::HW_SAW_OUT.len()).map(|i| firmware_saw(f(gs::HW_SAW_PHASE[i]), f(gs::HW_SAW_INC[i])))),
    );

    // The running rows.
    writeln!(o, "inline constexpr int kRunRows = {};", ROWS.len()).unwrap();
    writeln!(o, "inline constexpr int kRunSamples = {SAMPLES};").unwrap();
    let dts: Vec<u32> = ROWS.iter().map(|&(hz, _)| (hz / (2.0 * SY_FRAME_RATE_HZ)).to_bits()).collect();
    arr(&mut o, "kRunDt", &dts);
    arr(&mut o, "kRunShape", &words(ROWS.iter().map(|&(_, s)| s)));

    writeln!(o, "inline constexpr int kFwStages = {};", FIRMWARE.len()).unwrap();
    let mut fw = Vec::new();
    for &(c, w, stage) in &FIRMWARE {
        assert_eq!(FwStage::from_category_wave(c, w), Some(stage));
        for (r, &(_, shape)) in ROWS.iter().enumerate() {
            let dt = f(dts[r]);
            let freq = freq_for(dt);
            let mut state = FwStageState::default();
            let mut t = 0.0f32;
            for _ in 0..SAMPLES {
                fw.push(state.sample(stage, t, dt, freq, shape).to_bits());
                t = wrap_pos(t + dt, 1.0);
            }
        }
    }
    arr(&mut o, "kFwRunOut", &fw);

    writeln!(o, "inline constexpr int kEngineWaves = {};", ENGINE.len()).unwrap();
    arr(&mut o, "kEngineCategory", &ENGINE.map(|e| u32::from(e.0)));
    arr(&mut o, "kEngineWave", &ENGINE.map(|e| u32::from(e.1)));
    let mut eng = Vec::new();
    let mut layer = SynthLayer::new(48_000.0);
    for &(c, w, waveform, base) in &ENGINE {
        // no stage of nd-matrix-1's plays these, so render.rs falls to render_va
        assert_eq!(FwStage::from_category_wave(c, w), None);
        let block = PTable::FITTED.block(PWave::from_category_wave(c, w));
        for (r, &(_, shape)) in ROWS.iter().enumerate() {
            let dt = f(dts[r]);
            crate::synth_params::set_osc_ctrl(&mut layer, shape.clamp(0.0, 1.0), base);
            let mut phases = [0.0f32; SUPERSAW_VOICES];
            let mut t = 0.0f32;
            for _ in 0..SAMPLES {
                let y = SynthLayer::render_va(
                    waveform,
                    SawModel::Firmware,
                    None,
                    Some(block),
                    layer.supersaw_detune,
                    false,
                    layer.pulse_width,
                    LfoDestination::FilterCutoff,
                    0.0,
                    0.0,
                    t,
                    dt,
                    freq_for(dt),
                    1.0 / (2.0 * SY_FRAME_RATE_HZ),
                    &mut phases,
                );
                eng.push(y.to_bits());
                t = wrap_pos(t + dt, 1.0);
            }
        }
    }
    arr(&mut o, "kEngineRunOut", &eng);

    // The table: rows in PWave order, the total cutoff factor on kFltType 0..5, the row of every
    // ANALOG (category, wave) and of the FM and sampled modes.
    writeln!(o, "inline constexpr int kRows = {};", PWave::ALL.len()).unwrap();
    let block = |w: PWave| PTable::FITTED.block(w);
    arr(&mut o, "kRowGain", &words(PWave::ALL.iter().map(|&w| block(w).gain)));
    arr(&mut o, "kRowShape", &words(PWave::ALL.iter().map(|&w| block(w).shape)));
    arr(&mut o, "kRowCutoff", &words(PWave::ALL.iter().map(|&w| block(w).cutoff_scale)));
    for w in PWave::ALL {
        let b = block(w);
        assert_eq!((b.weight2, b.ratio2), (0.0, 1.0), "{w:?}: a row with a second oscillator");
    }
    // The `--synth-p verified` table (p_words.rs PTableSpec::verified): the single-oscillator rows
    // at GAIN_PER_P16 P[16] osc1 weight of their representative wave's ARM words, rounded to
    // thousandths (from_milli); the unison rows at GAIN_PER_P16; every other row FITTED's.
    // Its row sources, as verified() reads them (its ROWS list, mirrored and checked here):
    let verified = PTableSpec::verified().table();
    arr(&mut o, "kRowGainVerified", &words(PWave::ALL.iter().map(|&w| verified.block(w).gain)));
    const SINGLE: [(PWave, u8, u8); 6] = [
        (PWave::PureSaw, 0, 2),
        (PWave::PurePulse, 0, 3),
        (PWave::ShapeTriangle, 3, 0),
        (PWave::ShapeSaw, 3, 1),
        (PWave::ShapeSquare, 3, 2),
        (PWave::ShapeSine, 4, 0),
    ];
    let (mut src_type, mut src_p16, mut src_w1, mut src_raw) = (Vec::new(), Vec::new(), Vec::new(), Vec::new());
    for w in PWave::ALL {
        let single = SINGLE.iter().find(|r| r.0 == w);
        let words = single.and_then(|&(_, c, v)| words_for(c, v));
        match (single, words) {
            (Some(&(_, c, v)), Some(p)) => {
                src_type.push(type_of(c, v).unwrap() as u32);
                src_p16.push(p.gain().to_bits());
                src_w1.push(p.osc1_weight().to_bits());
                src_raw.push(p.engine_gain().to_bits());
                let milli = (p.engine_gain() * 1000.0).round() as i32;
                assert_eq!(verified.block(w).gain, milli as f32 / 1000.0, "{w:?}");
            }
            _ => {
                src_type.push(u32::MAX);
                src_p16.push(0);
                src_w1.push(0);
                src_raw.push(0);
                let want = if matches!(w, PWave::Multi | PWave::Super | PWave::Super1) {
                    (GAIN_PER_P16 * 1000.0).round() as f32 / 1000.0
                } else {
                    block(w).gain
                };
                assert_eq!(verified.block(w).gain, want, "{w:?}");
            }
        }
        // verified() changes the gains only
        let (a, b) = (verified.block(w), block(w));
        assert_eq!((a.shape, a.cutoff_scale, a.weight2, a.ratio2), (b.shape, b.cutoff_scale, b.weight2, b.ratio2));
    }
    arr(&mut o, "kVerifiedType", &src_type);
    arr(&mut o, "kVerifiedP16", &src_p16);
    arr(&mut o, "kVerifiedOsc1", &src_w1);
    arr(&mut o, "kVerifiedRaw", &src_raw);
    let mut total = Vec::new();
    for w in PWave::ALL {
        for m in MODELS {
            total.push(row_type_cutoff_scale(w, block(w).cutoff_scale, m).to_bits());
        }
    }
    arr(&mut o, "kRowTypeCutoff", &total);
    let mut of = Vec::new();
    for c in 0..8u8 {
        for w in 0..9u8 {
            of.push(PWave::for_osc_mode(SynthOscMode::Analog, c, w) as u32);
        }
    }
    arr(&mut o, "kRowOfAnalog", &of);
    writeln!(
        o,
        "inline constexpr int kRowFm = {};\ninline constexpr int kRowSampled = {};",
        PWave::for_osc_mode(SynthOscMode::Fm, 0, 0) as u32,
        PWave::for_osc_mode(SynthOscMode::Wavetable, 0, 0) as u32
    )
    .unwrap();

    o.push_str("\n}  // namespace nordvst::golden::synth_engine\n");
    let path = std::env::var("SYNTH_ENGINE_RUST_OUT").expect("SYNTH_ENGINE_RUST_OUT");
    std::fs::write(path, o).unwrap();
}
