# 91 The sample filter runs at half its rate

Type: task
Status: done

Found while settling ticket 88's octave (2026-12-15). Ticket 78 took a Wave 2 pass as 4 frames at F
and ticket 75 wired `w2::SampleFilter` on it: `AnalogVoices::processSamples` steps it once per 4
frames at F. A pass is 4 frames at 2F (`docs/research/wave2-firmware.md` 2.2.79), so the plugin runs
the same coefficients at half the rate and the cutoff should sound an octave low. Measured
on 2026-12-16 (below): it does.

## What to build

The sample filter at the Wave 2's rate: the strokes' F-rate reads, x2 through its fixed interpolator
(impulse response in 2.2.73, coefficients from `0x96005`, the routine not ported), two passes per 4
frames at F, then back to F for the Stage 4's filter. How it comes back to F has no firmware source:
the Wave 2 stays at 2F. That step, or running SAMPLES' whole voice at 2F, is the user's choice.

## Acceptance criteria

- [x] The filter's cutoff in Hz in the plugin equals the oracle's at 2F (test that fails today).
- [x] The interpolator is the Wave 2's, held to `stream.json`'s impulse response.

## Measured (2026-12-16, no sound changed)

An impulse stroke through `AnalogSection` in SAMPLES mode, ENABLE on over ENABLE off, against
`w2::SampleFilter` (held to the oracle's goldens) stepped at 2F. Note 60, KBD TRK 0, VEL AMT 0. The program is a
one-off, not in the repository. -3 dB points:

| FREQ | TYPE 0 plugin / Wave 2 | TYPE 1 plugin / Wave 2 |
| --- | --- | --- |
| 48 | 71 / 142 Hz | 48 / 96 Hz |
| 64 | 178 / 357 Hz | 121 / 240 Hz |
| 80 | 448 / 897 Hz | 304 / 608 Hz |
| 96 | 1134 / 2268 Hz | 768 / 1537 Hz |
| 112 | 2910 / 5821 Hz | 1982 / 3965 Hz |
| 127 | 7621 / 15243 Hz | 5429 / 10859 Hz |

FREQ 0 and 16 were run but their corners are too low for this window to place.

Three ways to correct it, by their largest error from 40 Hz to 16 kHz, FREQ 0 to 127, both types:

- **x2 through the Wave 2's interpolator, the filter at 2F, every second frame kept: 0.06 dB**
  against the interpolator and the filter at 2F. Keeping every second frame has no firmware
  source, but it adds no filter of its own. The 32 measured words of the impulse response stood
  in for the interpolator.
- The filter at F with its cutoff index raised 12 (the way the Stage 4's filter is handled at F):
  the cutoff is an octave up, but up to 20 dB off in the treble (inferred: the warp near F / 2,
  and the table ends 1 above FREQ 127).
- SAMPLES' whole voice at 2F: not measured; it changes the Stage 4's filter there too.

The interpolator darkens the treble by itself: -0.16 dB at 5 kHz, -0.85 at 10 kHz, -2.97 at 15 kHz.
On the Wave 2 it runs before the filter whatever ENABLE says (listing). Open, the user's choice: run it only with
ENABLE on (SAMPLES with the filter off does not change), or always.

## Answer (2026-12-16, the user's choice: the first way, with ENABLE on only)

- **The interpolator is the firmware's, not the 32 measured words.** Listing `0x1243DB..0x124446`
  (`sharc-disasm`): a pass reads two stream frames per lane, clips them at 3.0, stores each twice,
  and runs three sections of the biquad at PM `0x96005`, the five words the wave table routine runs
  (ticket 83). `w2::Interpolator`, on `w2::Oscillator::HalfBand` (moved out of the wave table's
  code, unchanged): 256 of 256 words of `stream.json`'s impulse response (ctest `w2_sample_filter`).
- **In the voice:** `SampleFilterLanes` (`source/synth/w2_sample_filter_lanes.h`), eight voices at
  once, word for word `w2::Interpolator` then `w2::SampleFilter` (ctest `samples_section`, both
  types, stereo and mono, OCTAVE SHIFT, UNISON 1..3). The scalar two stay the goldens' reference.
- **The key on clears the interpolator's states** (run): fed the words that fed `smpflt.json`, it gives the
  filter's recorded input word for word in the 18 cases, and does not with its states carried through.
  The plugin starts each note the same.
- **The plugin's own, with no firmware source:**
  - back to F by keeping the second of each pair of 2F frames; the Wave 2's voice stays at 2F;
  - the interpolator runs only while ENABLE is on. The Wave 2 runs it always, so its samples with
    the filter off are darker than the plugin's (the loss above: -0.85 dB at 10 kHz).
- **ASSUMED:** the stream's frames are at F (2.2.79), which no run shows; the filter steps on the
  note's first call, where the Wave 2 runs nothing on the key on's pass.
- **Cutoff** (ctest `w2_sample_filter`, red before: 0.89 to 1.00 octave low and 8 to 37 dB off): the
  -3 dB points are the port's at 2F within 1 % once the interpolator's own loss is taken off, and the
  gain is the Wave 2's path's within 0.06 dB from 40 Hz to 16 kHz, where that passes more than -60 dB
  (FREQ 48 to 127).
- **ENABLE off:** 1 747 008 words of the section, every filter type, UNISON 0..3, voice mode, stereo
  and mono, the same before and after (one-off, not in the repository); in the tests, the section
  against the stages by hand, which know no sample filter there.
- **ENABLE under a held note:** it acts on the next note, as TYPE and FREQ do (ticket 75), so a held
  note goes on word for word: no click (ctest `samples_section`).
- **Delay:** the interpolator and the kept frame add 0.81 frame of F, 19 us, at low frequencies. Not
  declared to the rack.
- **Cost**, 48 stereo voices on one thread, a loaded machine: 30 to 39 % of a core at best with ENABLE
  on, against 77 to 81 % for the old scalar filter at half the rate; 5 to 9 % with ENABLE off, before
  and after (one-off; `samples_section` prints the new cost).
- **Old projects** with ENABLE on sound brighter: their cutoff is an octave higher. Accepted.
