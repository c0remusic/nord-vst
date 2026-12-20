# 04 At what rate the voice runs, and what it costs

Type: research
Status: resolved

## Question

At what rate and block size do nd-matrix-1's synth voices run (firmware frame
rate F = 43 402.34 Hz per voice, host rate, oversampled?), how does it bring them
to the host rate (`sinc/`, RateMatch, other), and what does one voice cost
(`bench*.rs`, `perf.rs`, `tests_perf.rs`): CPU per voice per second at its
measured polyphony? What polyphony does the Stage 4 ANALOG engine have (manual)?
Answer with the numbers and their source, so a later decision can choose between
running each voice at F and running the section through one RateMatch.

## Answer

The firmware runs the ANALOG oscillator and filter at 2F = 86 804.69 Hz (4
samples per call, a pass of 2 frames), envelopes at F / 2, the voice gain at F.
nd-matrix-1 runs its voices at the host rate with no resampling (constants
rescaled); its `RateMatch` serves the FX only, and `sinc/` is the SAMPLES
interpolator. Measured at 48 kHz: one nd-matrix-1 voice about 0.5 % of a core
(range 0.1 to 1.4 %), one nord-vst `RateMatch` round trip 0.40 %. A round trip
per voice roughly doubles a voice's cost; one per section costs less than a
voice. The manual gives no ANALOG polyphony; nd-matrix-1 allocates 16 a layer
(untagged), its PRD targets 46. Findings:
[research/04-taux-et-cout.md](../research/04-taux-et-cout.md).
