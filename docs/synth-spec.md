# SYNTH section: what the plugin plays

The Stage 4 SYNTH section, ANALOG mode first, ported from nd-matrix-1's
firmware routines (plan: `.scratch/synth-analog/`, tickets: `.scratch/analog-port/`).
Each entry says what is VERIFIED, ASSUMED or EMPIRICAL, so later tickets know
what they replace.

## Rates

- The voice runs at the firmware's stage rate 2F = 86 804.69 Hz, 4 samples a
  call. The amp envelope steps once a call (F / 2).
- The sum comes down to F through RateMatch's down kernel at a ratio of 2: an
  explicit exception, because no firmware 2F-to-F routine is known.
- The 0.979 gain de-zipper runs at F. It is VERIFIED on SAMPLES and ASSUMED on
  ANALOG.
- The section enters the rack's SYNTH layer at F. The rack aligns it with the
  other layers to the sample; at 192 kHz it lands under one frame late.
- Below 44 kHz there is no F, and SYNTH is silent in both modes (ticket 11: SAMPLES too, the user's
  choice); the SYNTH screen says `SYNTH silent / host rate below 44.1 kHz`.
- SAMPLES (ticket 11) runs the same voices at F, 4 frames a call, two passes a call; no
  decimator. See "SAMPLES through the shared voice" below.

## Performance budget

Measured by `analog_section_test` on 2026-11-29, Release build: **46 voices
held at 2F cost 19 % of one core**. This is the worst case of ticket 03: SUB
OSC 0, LP24 and the amp ADR, 46 voices, one shared cutoff. Every later ticket
runs the same bench and stays under this figure, or the overrun goes to the
user.

Ticket 04 brought the per-voice cutoff (each voice builds its coefficients
every call, as the firmware's prologue does), and the bench rose to 31 % (LP M).
The performance pass that followed brought it back under the budget without
moving a word:

- the voices run eight to an AVX2 register (`source/synth/lanes.h`, the build
  sets /arch:AVX2 and /fp:precise): the oscillator and the six filters are
  written once on the sample type, float for the goldens and eight lanes for
  the section, and both envelopes run on the lanes too (`adr_lanes.h`). Each
  lane is the float stage's words, with denormals flushed or not
  (`synth_filters_test` testLanes, `analog_section_test` ten voices on two
  groups);
- the oscillator's floor is inline, the ladder's shaper runs in the register
  (its table reads per lane);
- the prologue words that depend on the resonance only are read once per block
  (`FilterRes`), not once per voice and call;
- a voice keeps its coefficients while its index word and the resonance words
  hold (ENV AMT at 0, an envelope at rest).

Same bench, every filter type with its envelope still moving, 2026-11-30
(four lanes on SSE first, then eight on AVX2 with the envelopes on the lanes):

| Type | 4 lanes | 8 lanes |
|---|---|---|
| LP 12 | 11 % | 8 % |
| LP 24 | 11 % | 8 % |
| LP M (ladder) | 13 % | 9 % |
| LP+HP | 13 % | 9 % |
| BP | 11 % | 8 % |
| HP | 11 % | 8 % |

The kept coefficients save about 4 more points when ENV AMT is 0. The budget
stays 19 %.

Ticket 06 adds the oscillator envelope. With ENV TO PITCH on, each sounding
voice takes a 2^x per call, and the bench, run on that route with the envelope
still moving, reads **10.4 %** (LP M) on 2026-11-30, from 9.1 %.

**Usage, and the pass of 2026-11-30 (the same words throughout).** The bench above is the
worst case: 46 voices held, the costliest wave, the envelopes moving. Played, the cost follows
the voice groups in use (eight voices to a group, a group only when one of its voices sounds).
The user asked for what does not change the sound, so these changes, each held word for word by
`analog_section_test`:

- the decimator (`decimator.h`) is RateMatch::Down at a ratio of 2 on the section's one channel,
  eight F frames to a register: every frame reads the kernel at fraction 0, each lane adds its
  66 products in Down's order, a multiply then an add, so each lane is Down's word (checked
  against Down::push through silence, -0, denormals and uneven slices, with and without FTZ /
  DAZ); silence needs no skip, and a silent instance stays under 0.1 %;
- a voice keeps its filter coefficients per lane in register form (`FilterCoefsLanes`), and the
  registers are reloaded only when a lane rebuilt or the type moved;
- the envelopes pick each lane's record by blends on its phase, in the register;
- each group stores its call lane-major (the register transposed on the worker), and the audio
  thread sums one register a sounded lane, groups outer and calls inner, each call from +0 in
  the same order; a chunk's calls go straight into the decimator, which holds a whole chunk;
- the passage of 0 and 3 workers is held to the hash of its words (baked at 6b2b07f, before these
  passes; rebaked by ticket 11, whose amp velocity gain changes the sound);
- the voice groups render on worker threads (`group_pool.h`, two by default, at time-critical
  priority on Windows, each job in the caller's FTZ / DAZ mode): each group renders its calls
  alone and the section sums them in the same order, so the words are those of one thread
  (checked with 0 and 3 workers over a played passage, with and without FTZ / DAZ); render()
  renders exactly the calls it emits (`Decimator::inputsFor`), so a note change between
  renders reaches the next call as before (a call rendered ahead misses the hash); a render shorter than
  16 calls (one cut by a MIDI event) stays on the audio thread, where a hand-off costs more;
- the figures below are the audio thread's share, the one that decides a dropout; the total over
  the threads is the "no workers" figure.

Measured on LP24 with the envelopes moving (best of four, 6b2b07f and the three changes run in
turn in one session; the machine loaded by other work): 0 voices under 0.1 %; 1 voice 0.8 % (SUB
OSC) / 1.5 % (SUPER 0), from 1.7 / 2.5 %; 8 voices 1.5 / 2.2 %, from 2.4 / 3.2 %; 16 voices
1.9 / 2.8 %, from 2.9 / 4.2 %; 46 voices 3.9 / 5.7 %, from 5.1 / 7.7 %, against 9.0 / 13.5 % with
no workers, from 10.2 / 15.1 %; the worst case 6.1 %, from 7.2 %. Most of it is the decimator
(about 0.85 point at every row); the envelopes' blends take about 0.6 point off the no-workers
rows; the kept coefficients save only where they are kept (ENV AMT at 0, envelopes at rest:
46 voices with no workers 4.95 to 4.62 %), and nothing with every envelope moving. The
lane-major sum takes about 0.3 point off the 46-voice rows with workers (three rounds; no
change with no workers, where the transpose and the sum share a thread); with the machine more
loaded on 2026-12-01 the rows read within noise of these. Writing a rebuilt lane straight into
the registers by blends, in place of the kept lanes, was tried and was 0.2 to 0.5 point slower
with the envelopes moving; the envelopes' per-half body with stores was 0.15 to 0.5 point slower
than the register form. Before them,
one call (four stage samples) cost, by a fit of the rows: about 0.4 us for the section (mostly
the decimator's serial 66-tap sum), about 0.37 us for each group with a voice (its 8-lane
oscillator, filter and envelopes, whatever the number of voices in it), and about 0.05 us per
sounding voice (its filter coefficients).

Ticket 07 moves the bench to SUPER 0, the costliest wave (sixteen saws a voice):
18.0 % as first wired, then **14.5 %** (LP M) on 2026-11-30 once the unison stages form
their increments once a call instead of once a sample (the same words).

## ANALOG, tickets 03 to 06

| Part | Source | Status |
|---|---|---|
| SUB OSC 0 Square Saw | firmware 0x12179A, via nd-matrix-1 | word-identical to nd-matrix-1. i_sy = dt at 2F follows research 08 (ASSUMED) |
| Filter, six types | firmware strip stages LP12, LP24, LP M (ladder), LP+HP (stage 3), BP, HP, via nd-matrix-1 (ticket 04) | word-identical to nd-matrix-1. The cutoff law is VERIFIED to 0.6 % in R; from index 139.5 R holds at 1.99. That raw type 3 is LP+HP is an inference; RES feeds it as for the others |
| Filter envelope | the amp chain's tables | word-identical; one level per call, read before the call's coefficients |
| Cutoff index | firmware index sum, per voice, every call | FREQ's knob law (CUTOFF_TOP above 117) + KBD TRK x (note - 60) + ENV AMT x envelope x velocity factor. VERIFIED against the oracle rows to 0.6 % |
| Amp ADR | settled firmware tables | word-identical. Where in the 4 samples the level lands is UNKNOWN; this slice uses one level per call. DECAY falls to silence under the key (5.5e-6, -105 dB) and at 127 (`Inf`) holds at 0.9999945, for the amp, filter and oscillator envelopes: VERIFIED on ANALOG by a run (2026-12-16, OS v1.66, PNO core 2, `tools/ns4_decay_oracle.py`; `synth_stages_test` holds the words of 146 passes of each of 12 envelopes, over 1.1 s of key and a release, `tests/golden/synth_decay_oracle.h`); on SAMPLES the ARM sends the same words (run), and that its core ends the decay there too is ASSUMED. The ARM writes -0.5 or +0.5 to a word beside the rate (DM 0xE02F2, F3, F6, + 32 a layer), at the recall and at each move of DECAY; the core smooths it and the decay stops at it + 0.5. nd-matrix-1's stop at 0.5, here until then, is that threshold with no word received: its captures begin after the recall's words. Open: the word reaches a note already held (DECAY moved to 127 brings its level back up to 1 in some 0.1 s, moved down from 127 lets it fall), where the plugin's takes it at its next note-on |
| Amp velocity gain (ticket 11) | fw_velocity.rs `amp_gain(setting, key byte)`, at the amp envelope's VELOCITY (`synth.ampenv.vel`, ticket 15; a fresh panel 0, the firmware default; it was a fixed 3 until then), `adr.h ampVelocityGain` | word-identical to nd-matrix-1 on 4 x 128 words, within 1 ulp of its 512 oracle rows (VERIFIED law). Applied as nd-matrix-1's render.rs does: the amp level times the gain, after the filter (that V multiplies the voice amplitude there is ASSUMED in nd-matrix-1). -18 dB at key byte 0 to +6 dB at 127. Changed ANALOG's sound: the passage hash rebaked |
| Gain de-zipper | 0.979 at F | word-identical; ASSUMED on ANALOG |
| Voice pool | nd-matrix-1's engine (exception) | 46 voices for the section. A new note takes a free voice, else the oldest. A released voice stops below 1e-5 (ASSUMED) |
| Oscillator waves | firmware strip stages via nd-matrix-1 (ticket 05): SUB OSC 0; SHAPE 0, 2, 3, 4; SHAPE SINE 0..5 (`shapes.h`); SHAPE 1 from nd-matrix-1's Python model (ticket 15, its row below) | word-identical to nd-matrix-1, within its tolerances of the Python models. SHAPE 0, 1, 2 VERIFIED across the shape word here (`tools/ndm1_synth_shape_word_oracle.py`, 66 Hz to 2.1 kHz), SHAPE 3, 4 and SHAPE SINE 0..5 there (synth-stage-models-7.md); SHAPE SINE 4's high-pass word is the idle value, its writer not located |
| SYNC waves | firmware strip stages via nd-matrix-1 (ticket 06): SYNC 1 TRIANGLE, 2 SAW, 3 SQUARE, 4 PULSE 33, 5 PULSE 10, 6 CHOP SAW 1, 7 CHOP SAW 2, 8 CHOP SQUARE (`sync.h`) | word-identical to nd-matrix-1, except SYNC 1 from phase 0.5 on: the firmware forms its slave phase with a signed fractional product (SSFR), (t - 1) h, where nd-matrix-1's Rust (`fw_sync1.rs`) reads t h. VERIFIED: nd-matrix-1's recorded oracle cases (`synth-stage-oracle-cases-rest.json` 0x1226dd, phases 0.46 .. 0.98, non-integer h) are 48 of 48 words its Python model, 7 of 48 with t h; nd-matrix-1's grid never reaches t = 0.5, so its Rust carries the defect (it changed SYNC 1's sound here, ticket 12; `synth_sync_test` holds the second half to the model, 6.9e-7). The slave ratio follows the shape word (OSC CTRL), unison to four octaves up (ASSUMED). SYNC 0 SINE is not ported. PULSE 33 and PULSE 10 (ticket 15) are SYNC 3's stage on their own pulse words, 0x55555580 and 0x73333300 against 0x40000000 (the ARM's per type, nd-matrix-1's `synth-p-words.csv`, VERIFIED by run there), held to nd-matrix-1's Python model on those words (`synth_sync_test`, 9.2e-6 and 1.4e-5) |
| WAVEFORM SELECT | panel: the three dials under the display, contextual as on the hardware | TYPE is ANALOG, WAVE or FM. CAT and WAVE are positions read in TYPE's context (the user's choice, ticket 08): CAT 1..10, WAVE 1..61 (FM's ten categories and FM-I's 61 waves), a position past a category's last wave holding its last; the display names them (`oscillator.h` selectedWave). ANALOG lists 41 waves in 8 categories (`waves.h`; SUPER 2..4 play only with the OS image, below); 4 are not selectable, by the user's choice: SUB OSC 1 and 2, SYNC 0, SHAPE SINE 6 (nd-matrix-1's engine plays them as PURE 2's saw or PURE 0's sine). WAVE lists its 46 tables, playing only with the OS image (below) |
| Osc envelope | the filter chain's records (`OscAdr`), ENV AMT laws of the ARM setter via nd-matrix-1 (ticket 06, `osc_env.h`) | the laws word-identical. One level per call, before the oscillator. ENV AMT is bipolar, -60..60 steps over the knob's travel, fractions kept. Off ENV TO PITCH it adds word x level to the shape word, clipped to 0..1 (ASSUMED: the firmware's clip bounds and where OSC CTRL enters it are not traced). With ENV TO PITCH, 48 x word x level semitones scale the phase increment by 2^(st / 12) (the semitones VERIFIED; the conversion ours, as noteDt's). The moved increment is not bounded: a high note pushed up past 2F / 2 aliases, and past 2F the phase takes wrap1's slow path (UNKNOWN: how the firmware bounds its pitch word). VELOCITY scales the level by the filter envelope's factor: VERIFIED on pitch, ASSUMED on the shape route. The chain on the amp and filter tables is ASSUMED |
| Osc envelope controls | panel: ENVELOPE takes the three dials for ATTACK, DECAY and RELEASE; ENV AMT a knob; ENV TO PITCH and VELOCITY caps | the hardware reaches ENV TO PITCH and VELOCITY with Shift; here they are caps (the user's choice of contextual dials) |
| Wave change under a held note | engine | each stage keeps its own phase: a changed wave resumes that stage's phase (ASSUMED) |
| OSC CTRL | panel | the knob's byte k as the shape word k / 127, as nd-matrix-1 feeds it. VERIFIED by run (2026-12-16): the ARM writes k / 127 - 0.5 at DM(0xE02EE), and the voice core moves both copies of the stage's word, DM(17, I2) and DM(-5, I2), to that plus 0.5 (`tools/ndm1_synth_shape_word_oracle.py`). SHAPE 2 was held at the idle 0.5 until then, a 25 % pulse at every OSC CTRL; its width is (1 - s5) / 2 of a cycle, 50 % at 0, narrowed no further than 5.5 of its increments. PURE 3..5 keep the engine's law (below) |
| FREQ, RES, ENV AMT, both envelopes' knobs | panel | the 0..1 knob rounded to the firmware's 0..127 byte. FREQ therefore moves in semitone steps, as the firmware's knob word does |
| ENV AMT | panel | 0..+127 only (ASSUMED: unipolar; the law takes -127..127) |
| FILTER type, KBD TRK, VEL | panel lists | their index, in the firmware's order. MORPH moves knobs, not lists |
| Defaults | panel | a fresh instance opens on ANALOG PURE Sine (the firmware's first wave, the user's choice, ticket 10; `panel_params_test` names it), LP 12, ENV AMT at 64 (the panel's list and knob defaults, ASSUMED; the firmware's INIT program is not read). Since 2026-12-17 a fresh instance's layers open on SOUND INIT's settings (`SoundInit.h`, read off the firmware), and A on its first sample's own: ATTACK 64 was a note some 200 ms late. The parameters' defaults are unchanged |
| Saved state | panel | FILTER was LP / BP / HP before ticket 04: a saved BP or HP reloads as LP 24 or LP M. OSC CAT gained SYNC second, in the firmware's order, in ticket 06: a CAT saved as SHAPE reloads as SYNC, SHAPE SINE as SHAPE. In ticket 08 CAT and WAVE became positions: a saved index keeps its wave, but the host now shows `2` where it showed `SYNC`. In ticket 10 PURE took the first ANALOG category, in the firmware's order: every ANALOG CAT saved before reloads one category earlier (SUB OSC as PURE, SYNC as SUB OSC ...) |
| Key byte | key_velocity.rs `key_velocity_g` (`adr.h keyByteOf`, ticket 11 review) | the ARM's curve of the MIDI velocity (VERIFIED table: the ARM run at note 60, max err 0; 64 gives 32, 100 gives 98), equal to nd-matrix-1's 128 values; the section feeds it to every key byte an ANALOG voice reads: VEL (filter and osc envelope) and the amp velocity gain; a SAMPLES voice takes the Wave 2's curve there (the user's choice, 2026-12-13). It does not touch the amp's attack: VERIFIED on ANALOG (run of 2026-12-16, `tools/ns4_attack_oracle.py`, 5 ATTACK x 5 velocities, the tool checks the 4 VELOCITY alike); nd-matrix-1's scaling of it, here until then, is the core before the ARM writes its table (`adr.h`). In SAMPLES it does on the samples that ask for it ("Amp envelope, velocity"). The SAMPLES zone and key-off stroke are chosen by the MIDI velocity, the unit of Nord's velocity windows (nd-matrix-1 chooses by key only). Changed the sound: the passage hash rebaked |
| Sustain pedal | engine | a key released under the pedal keeps its voice until the pedal lifts |

## Unison stages, ticket 07

`unison.h` ports nd-matrix-1's verified-words mode (`FwStageState::sample_words`): the stages read
the P words the ARM writes per wave (`StageWords`, generated with SUPER 2..4's tables into
`unison_tables.h`). MULTI 0..5, SUPER 0 and SUPER 1 play from WAVEFORM SELECT; the voice start
calls `startLane`. SUPER 2, 3 and 4 (Organ, Saw Bright, Square Bright; types 24..26) play the
same stage on the same words, each on the WAVE-registry table the ARM sends with it, 8
(FullOrganPlus), 24 (SawBright), 25 (SqrBright) (`waves.h` waveTable, ticket 15); without
the OS image they are silent, as the WAVE type is. `synth_wave_test` (d) holds them at UNISON
0..3 within 5e-4 of nd-matrix-1's Python model of 0x124985 fed the rebuilt tables (largest
1.8e-4; the boot table fails at 0.47); the oracle checked that model on the boot table only, so
on these tables it is ASSUMED.
`synth_unison_test` holds them word for word to nd-matrix-1 on float and on eight lanes.

| Stage | Firmware | Status |
|---|---|---|
| SUPER 0 (category 6, wave 0) | 0x121D6D: 8 saws a lane, both lanes, own and cross weights | VERIFIED (Python model 320 of 320 oracle words, fed the ARM words; nd-matrix-1's golden within 3.6e-4 of 5e-4). Word-identical to nd-matrix-1 |
| SUPER 1 (6, 1) | 0x121E9D: the same loop, 7 voices (LCNTR = 7), band-limited squares | VERIFIED, as SUPER 0 |
| SUPER 2, 3, 4 (6, 2..4) | 0x124985: 4 voices a lane on a band-limited table, 8-tap polyphase FIR, held two samples, three biquads | VERIFIED by part (band index, FIR, table fingerprints exact). ASSUMED: the int16 samples sign-extended (the oracle loads them zero-extended); lane y on lane x's table and band. The three waves carry identical words (P[16] 0.125) and read WAVE tables 8, 24, 25 (the ids VERIFIED by the code-only run; the DSP slot holding the table ASSUMED, as for WAVE) |
| MULTI 0..5 (category 5) | 0x121C54: 3 octave saws, a fade each, octave record DM(0xC1596..98) per wave | VERIFIED (waves 0, 2, 4 against the Python models; all six word-identical to nd-matrix-1) |
| Spread word | s5 = OSC CTRL clamped to 0..1; u = 0.35 (t + 2 t^4), SUPER 2..4 0.75, t = s5 + 0.06 | the laws VERIFIED; the knob to s5 chain VERIFIED (the written word to the stage's: `tools/ndm1_synth_shape_word_oracle.py`) |
| Start phases | a voice start sets every unison phase to words.rs START_PHASES (`startLane`) | ASSUMED: the firmware phases run free; the values are a pseudo-random set chosen for a neutral sum |
| Level | P[16] x the mix, before the voice chain | VERIFIED words; nd-matrix-1's engine scales it by 1.6 (EMPIRICAL). The other ported stages play at level 1 |

Bench, each stage alone, 46 voices at 2F on eight lanes (3700X, `synth_unison_test`): SUPER 0
9.3 %, SUPER 1 7.8 %, SUPER 2..4 8.2 %, MULTI 3.2 to 3.4 %, against 1.2 % for SUB OSC 0, the
wave of the section bench until ticket 07. Wired, the section bench on SUPER 0 reads 14.5 %
(see the budget above).

## WAVE bank, ticket 08

OSC TYPE WAVE plays it: the processor loads `content/firmware/ns4_bank0_CODE.bin` once, at
construction, and every voice reads the selected wave's table. Without the image WAVE is silent
and the display says why (`unavailable: ...`); no placeholder table plays.

`wave_bank.h` ports nd-matrix-1's WAVE bank: the stage `0x1247B6` (`fw_wave.rs`
`wave_bank_sample`, `WaveBankT`) and the run-time table loader (`fw_wave_tables.rs` `build`,
`loadWaveBank`). The stage is SUPER 2..4's machinery (`unison.h`: band row, FIR, hold, biquads,
now reading a `BandTable` view) with two oscillators on one of 46 tables; its `shape` input is
unused. Table k is wave id k (Second = 0 .. Tubular Bells = 45; `wave_bank::kWaves` maps the
five WAVE categories to ids).

The tables are never committed. `tools/ns4_os_extract.py` (`py -3.13 -I`) takes the official
update file (`.zip` or `.exe`; the `.dmg` is not ported), finds the firmware container as
nd-matrix-1's `os_update` does, verifies every segment checksum (`ns4_os_unpack.py`) and the 46
registry records (layout and names), and writes the raw bank0_CODE image to
`content/firmware/ns4_bank0_CODE.bin`; `--check` verifies an image already written. OS v1.66 is
supported; v1.64's registry is elsewhere and is refused ("unsupported Nord OS version"), as
nd-matrix-1 refuses it. The plugin builds the 46 tables from that image before audio starts
(1.0 MB); without it the bank is unavailable with a message for the panel, and nothing
plays a placeholder. The tables are immutable after the load; a stage is pointed at a table by
assigning its view on the audio thread.

| Part | Source | Status |
|---|---|---|
| Stage | 0x1247B6, two oscillators at `ph + 2 D`, mixed, held two samples, three biquads, `g` fade | VERIFIED (nd-matrix-1's Python model 320 of 320 oracle words on the boot table, 96 of 96 on the rebuilt tables 40, 16, 45, 7). Word-identical to nd-matrix-1 on the boot table and on all 46 tables of the v1.66 image (`synth_wave_test`) |
| Pitch clip | `f = min(2 iSy, 0.5)` before the band index | VERIFIED (listing `0x248F6C..0x248F7A`) |
| Ratios, weights | type 54's P words (ticket 15): at UNISON OFF both oscillators at the pitch (1, 1), lane x weights a 1, b 0, so the two oscillators are one sound | VERIFIED words (nd-matrix-1 `synth-p-words.csv`, by run); not nd-matrix-1's placeholder 0.5, 0.5, the same sound at UNISON OFF |
| Level | the mix times the fade; P[16] 0.25 in the level table, `LevelRow::Wave` (nd-matrix-1's Sampled row, the row it takes, is 1.0; SAMPLES reads none) | words VERIFIED |
| UNISON 1..3 | the two-lane form on type 54's variant words (oscillator a of lane y joins; from level 2 oscillator b, P[16] 0.1768), mixed as `mix_lanes` | within 1e-6 per oscillator of nd-matrix-1's Python model (`synth_wave_test` (c)); level n read as (a, b) = (n, n), ASSUMED as ticket 12's; that the words do not depend on the selected table, ASSUMED |
| Registry | 28-byte records at `0xC02FD4B0`, record k = wave id k | VERIFIED (nd-matrix-1 run; names checked here by the extractor) |
| Layout | unique bands re-laid in ascending order, stride count + 12, 12 cyclic guard samples | VERIFIED on record 0 (the ARM's boot copy, 1970 of 1970 samples); here table 0 equals the compiled-in boot table |
| Tail trim | the last band's guard two samples short | VERIFIED on record 0, ASSUMED for records 1..45 |
| Hand-over | the ARM copies the selected record into the slot as it copies record 0 at boot | ASSUMED (the copy of a selected wave is not captured) |
| Samples | int16 sign-extended | ASSUMED, as SUPER 2..4 |
| Loader check | a band whose reads would leave its table is refused | not in nd-matrix-1 (it reads 0 past the end); the guard makes it never bind on the image |

Bench, the stage alone, 46 voices at 2F on eight lanes (`synth_wave_test`): 3.2 % of one core,
boot table or the largest table alike, against 5.1 % for SUPER 0 in the same session
(`synth_unison_test`). A WAVE voice costs less than the SUPER 0 worst case, so it leaves the
section budget as it is.

## FM oscillator, ticket 09

OSC TYPE FM plays it: CAT lists FM-H's five categories (Harmonic A..E, types 49..53, 25 waves: the
partials 0.5, 1 .. 24), then FM-I's (Inharmonic A..E, 61 waves: -12 .. +48 semitones); the voice
start sets the FM stage's position word from the note; OSC CTRL is its depth word x; the band
table is built when the wave changes, on the audio thread, without allocating (4.7 us).

**Known gap (the user's choice, 2026-11-30: FM whole, noted).** In nd-matrix-1's model the wave
(partial or semitones) changes only the band table; the operator ratios are the type's P words,
the link from the wave to them is not traced (OQ22). Measured: in Harmonic / Inharmonic B, C and
E, different waves give the same words below about MIDI 96 (FM-I C wave 0 and 40 at note 64, for
one). On the hardware they surely sound apart; to correct once the link is traced.

The position word W follows the played note only: ENV TO PITCH moves FM's pitch through its phase
increment (p0 = 2 dt) while the band curves stay at the note's slot (ASSUMED; in the firmware W
also carries bend and vibrato).

`fm.h` ports nd-matrix-1's firmware FM (`fw_fm/`): the Core 2 stages `0x124269` (stage 1, strip
types 49 and 53: A -> B and C -> D) and `0x12453F` (stage 2, types 50..52: A -> B -> C), the ARM
generator of their 361-word band tables (`fm::tableFor`), and the voice inputs (`inputs_for`,
`position_word`, `pitch_term`). The per-type P and ARM words are generated into `fm_tables.h`.
`FmStageT<T>` has the oscillator interface: `process(out, dt, shape)`, `startLane`,
`forEachState` (no float state), plus `select(bank, category, wave)` and `setNote(lane, midi)`.
Not wired yet: no panel position, voice or processor reaches it. `synth_fm_test` holds it word
for word to nd-matrix-1 on float and on eight lanes.

| Part | Source | Status |
|---|---|---|
| Stages 1 and 2 | 0x124269 / 0x12453F: per pass (two, at the increment scales `a1`, `a2`), four sines a chain, `FIX(s m, 26) << 5` phase modulation, the band-curve lerps, the cross-lane mix, `P[16]` | VERIFIED (nd-matrix-1's Python models equal to the listing interpreter, itself equal to sharc-org: 1240 of 1240 words for stage 1, 1040 of 1040 for stage 2). Word-identical to nd-matrix-1's Rust on its 20 goldens (outputs and accumulators); within 6e-7 of the Python models, nd-matrix-1's bound 1e-3 |
| Band tables | the ARM generator of `DM(0xE0900 .. 0xE0A68)` for (type, a4, a8) | VERIFIED (30 of 30 variants bit exact in Python; nd-matrix-1's Rust within 1 ulp). Word-identical to nd-matrix-1's Rust on that grid, on all 430 selectable waves (fingerprints), and 0 ulp from the five committed tables. Allocation-free; 4.7 us a table, so built by `select`, not every block |
| Wave select | `kOscWave` handler: bank 1 FM-H waves 0..24 (`a4 = 0`, `a8` = the partial 2^16, 0x8000 for 0.5), bank 2 FM-I waves 0..60 (`a4 = 1`, `a8 = wave 2^16`), category 0..4 = type 49 + category | VERIFIED (run, 5 x 86). The partial or the semitones only move the band curves; the operators' ratios are the type's P words. Display: `Harmonic A..E` with partials 0.5, 1 .. 24, `Inharmonic A..E` with `wave - 12` semitones (`fm::kCategoryNames`, `fm::waveValue`) |
| P and ARM words | ratios `P[-32..-29]`, ARM words `P[-257..-246]`, weights `P[-16..-9]`, gain `P[16..17]` per type | VERIFIED (run) |
| Rate and pitch | the stage-A pitch word `DM(0xC1F79) = f / F` converted by `FIX(p0 r, 31)`: an operator advances `e r p0 / 2` cycles a stage sample, so at 2F the carrier (e = r = 1) sounds at f. `process` takes p0 = 2 dt | VERIFIED: the word, the FIX scale 31 and 2F for the other stages (nd-matrix-1 synth-super-lp24-clips s7); the FM stage reads the same word (fm-banks-1-2 s6). Measured here: a carrier alone plays 440.0 Hz at 2F for A4. nd-matrix-1's voice.rs says one call is four samples at F, which would play an octave low; its goldens carry no rate and are held as they are |
| Position word W | `(midi - 60) 2^24` clipped to +-0x58000000, curve index `W >> 25` (two semitones a slot), per lane through `setNote` | VERIFIED (listing, run); the clip ASSUMED (saturating sum). The firmware adds bend and vibrato to W: the caller passes a fractional note |
| Depth source x | `DM(I2-5)`; `process` takes it as `shape` | nd-matrix-1 holds 0.2, the image's resting value (ASSUMED there). `DM(I2-5)` of the stage-A frame `I2 = 0xC1F96` is `DM(0xC1F91)`, the shape word s5 every other stage reads, rewritten each pass as `clip(F5, 0.5) + 0.5` (nd-matrix-1 synth-stage-models-6 s1, run): so x is OSC CTRL's word, k / 127 as the other stages'. The address identity is read from cited frames, not run on an FM stage. 0.2 gives nd-matrix-1's sound |
| Output | lane 0 (the x output), as nd-matrix-1's FmVoice | `process` computes lane 0 alone: with every type's weights (w0 = 1, w3 = w4 = w7 = 0) lane y and the second pass add only signed zeros to lane 0, so lane 0 is `(o0 + 0) P[16]` word for word (checked against the full mix, zeros included, and seen failing without the `+ 0`). `render` keeps the full two-lane form for the goldens |
| Level | `P[16]` x the mix (0.25) | VERIFIED words; no hardware FM clip validates level or timbre (nd-matrix-1 fm-banks-1-2 s8) |
| Curve words outside the table | read 0 | ASSUMED (unknown memory). W's clip holds the index to -44..44 (slots -6..82), so only a note below MIDI -16 reads them; the goldens' free W words reach slots -26..101 |
| Voice start | the lane's accumulators to 0 (`startLane`) | as nd-matrix-1's FmState::default; the firmware's key-on reset is not traced |

Bench, each type alone, 46 voices at 2F on eight lanes (`synth_fm_test`, 3700X), 2026-11-30:
stage 1 (types 49, 53) 5.7 %, stage 2 (types 50..52) 4.9 % as ported; 1.7 % and 1.5 % once the
FIX / FLOAT scales are compile-time constants (MSVC did not fold pow2 there: thirty dependent
multiplies per conversion; the same words). Lane 0 alone (the full two-lane form cost 15.4 %).
Wired, the section bench on FM Harmonic A reads 10.5 % (LP M), under SUPER 0's 14.7 %.

## The last ANALOG waves and the level table, ticket 10

Wired: PURE 0..6 and MISC 0..2 play from WAVEFORM SELECT (PURE first, MISC last, in the
firmware's order). The level column of the table below multiplies every wave's stage output
before the filter, as nd-matrix-1's `raw_osc * table_gain` (its P[16], below); the
cutoff column is **not** applied (the user's choice: the filter keeps the firmware's index law,
and nd-matrix-1 itself drops it under its firmware filter law). The shape column is not applied
either. The section's AnalogVoices groups live on the heap since this ticket: a group holds every
stage's state, and the processor sat on the stack in the tests.

`misc.h` ports PURE 6 and MISC 0..2, firmware stages; `engine_waves.h` held the waves nd-matrix-1
plays without a stage, from its engine (an explicit exception, issue 05), until ticket 16 replaced
PURE 0..5 by their firmware stages (`pure.h`) and retired it; `wave_level.h` the per-wave level
(P[16]) and cutoff (EMPIRICAL) table.
Stages and table only: no panel position, voice or processor reaches them yet.
`synth_engine_test` holds them word for word to nd-matrix-1 (`FwStageState::sample` for the
firmware stages, `render_va` for the engine waves until ticket 16, `PTable::FITTED` for the table's
shape and cutoff; its levels to `verified`'s over 1.6),
on float and on eight lanes.

Every ANALOG wave (nd-matrix-1 synth-wave-categories.csv), with what plays it here:

| Category | Waves | Source | Status |
|---|---|---|---|
| PURE | 0 Sine | firmware 0x120CD0 since ticket 16: an odd polynomial (`sinePoly`) of the phase a quarter cycle on, its fade from the pitch word f (`Pure0T`, `pure.h`) | held to nd-matrix-1's firmware-exact Python model, itself VERIFIED against the Stage 4 oracle (ticket 16) |
| PURE | 1 Triangle | firmware 0x121183 since ticket 16: a parabolic helper run twice half a cycle apart, window and fade from the pitch word f (`Pure1T`) | as PURE 0 |
| PURE | 2 Saw | firmware 0x1215FB since ticket 16: the windowed saw at the oscillator's own increment (`Pure2T`) | as PURE 0 |
| PURE | 3 Square, 4 Pulse 33, 5 Pulse 10 | firmware 0x121B99 since ticket 16: two windowed saws W apart (`PurePulseT`). The firmware's W is fixed per type (0x40000000, 0x2AAAAAC0, 0x0CCCCCD0); here W comes from the engine's OSC CTRL law `b - 0.9 b k` (at least 0.02, held to 0.05 .. 0.95), b = 0.5, 0.33, 0.10 (`pulseWidth`) | the stage as PURE 0; the width law is the engine's, not the firmware's (the user's decision 5, ticket 16) |
| PURE | 6 White Noise | firmware 0x121FD8: the LCG `s 0x0BB38435 + 0x3619636B`, the stored word `s 2^-31` (24 bits) (`Pure6T`) | VERIFIED; bit exact |
| SUB OSC | 0 Square Saw | firmware (ticket 03) | VERIFIED |
| SUB OSC | 1 Pulse Saw, 2 Sine Saw | engine: PURE 2's saw (no sub octave) | engine |
| SYNC | 0 Sine | engine: PURE 2's saw (no slave) | engine |
| SYNC | 1, 2, 3, 6, 7, 8 | firmware (ticket 06) | VERIFIED |
| SYNC | 4 Pulse 33, 5 Pulse 10 | firmware: SYNC 3's stage on the pulse words of types 31, 32 (ticket 15) | the words VERIFIED; the stage held to the Python model |
| SHAPE | 0, 2, 3, 4 | firmware (ticket 05) | VERIFIED |
| SHAPE | 1 Saw | firmware 0x12169D: the saw helper twice at 0.5, the second s5 / 2 cycles back (`Shape1T`, ticket 15) | held to nd-matrix-1's Python model, 2.4e-7, and to the firmware at 24 shape words, 3.0e-6 |
| SHAPE SINE | 0..5 | firmware (ticket 05) | VERIFIED |
| SHAPE SINE | 6 ESquare | engine: PURE 0's sine | engine |
| MULTI | 0..5 | firmware (ticket 07) | VERIFIED |
| SUPER | 0, 1 | firmware (ticket 07) | VERIFIED |
| MISC | 0 Pink Noise | firmware 0x122030: ten Voss-McCartney rows on the LCG plus a second draw, x 0.2, the output high pass (`Misc0T`) | VERIFIED |
| MISC | 1 Red Noise | firmware 0x122151: `z += 0.0005 (v - z)`, out `64 z` (`Misc1T`) | VERIFIED |
| MISC | 2 Bell | firmware 0x122417: a sine whose level is a cubed sine at `h / 2` the pitch, h = the SYNC table at OSC CTRL, the output high pass (`Misc2T`) | VERIFIED |

So four waves play one saw and SHAPE SINE 6 plays PURE 0's sine: nd-matrix-1's decoder maps the
waves without a stage onto its legacy waveforms ("ASSUMED approximations", cbin/synth_osc.rs). Only
the table tells them apart, by level. None of the four is in `waves.h`'s list, so nothing here plays
them (VERIFIED: SUB OSC lists 1 wave, SYNC 1..8, SHAPE SINE 0..5).

| Part | Status |
|---|---|
| Stage inputs | `(dt, shape)` only. PURE 6, MISC 0, MISC 1 read neither; the pulses (through the engine's width law since ticket 16) and MISC 2 read OSC CTRL; the saw reads `iSy = dt` for its fade, as every stage here (nd-matrix-1's strip chain reads `f / F`, ASSUMED there and here, research 08) |
| Generator start | retired by ticket 16: one stream per synth core, shared by the layers (see "UNISON on PURE and noise, ticket 16") |
| Phases, high pass, rows | 0 at a voice start (nd-matrix-1's note-on state) |
| Increment bound | nd-matrix-1's render holds `dt` to 1e-5 .. 0.49 before the engine waves; the stages here take `dt` as given (every MIDI note at 2F is inside) |
| Sine | the CRT `sinf`, lane by lane on FV, the function nd-matrix-1's `f32::sin` calls: word-identical on every row. Retired by ticket 16 with the engine waves |
| Not ported | the saw helper's `inc <= 0` guard (an increment is never 0 at 2F) |

**The level and cutoff table** (`wave_level.h`). The levels are the firmware's P[16], with no
factor (the user's decision, 2026-12-16): a single-oscillator row is P[16] x oscillator 1's weight
of its representative wave's ARM words (VERIFIED words); the unison rows are 1 (the stages apply
their own P[16]); the Other and FM waves take the saw's 0.25, as nd-matrix-1's oracle puts them
within 0.1 dB of it (VERIFIED there). That P[16] is the level on the bus is VERIFIED by a run of
PNO core 2 on the PURE saw and SHAPE 0, INFERRED for the other waves. nd-matrix-1 multiplies it by
GAIN_PER_P16 = 1.6 (EMPIRICAL, one hardware saw clip whose gain chain is not known), which this
port played until then, 4.1 dB louder; the levels between waves are still its
`PTableSpec::verified` (`--synth-p verified`), with the Other and FM rows as
`PTableSpec::oracle`'s (the user's choice, 2026-11-30). Its default render (`PTable::FITTED`, MULTI
3.8, SUPER 0 2.4, SHAPE 0 0.6, fitted by ear on hardware clips) is not this table. The cutoff and
shape columns are FITTED's and are not applied (the user's choice). From the voice to the output:
effects-spec.md, "SYNTH's level".

| Row (waves) | Level | Source | Cutoff factor (not applied) |
|---|---|---|---|
| PURE 2 | 0.25 | type 2, P[16] 0.25 | 0.85 |
| PURE 3..5 | 0.175, 0.2, 0.25 | since ticket 16 each type's own words, P[16] x weight 1 (`pulseLevel`; the words VERIFIED by run, that the level follows P[16] INFERRED; the user's decision 2). nd-matrix-1 plays all three at type 3's | 0.85 |
| SHAPE 0 | 0.25 | type 7, P[16] 0.25 | 1.75 |
| SHAPE 1 | 0.25 | type 8, P[16] 0.25 | 0.85 |
| SHAPE 2 | 0.25 | type 9, P[16] 0.25 | 1.0 |
| SHAPE SINE 0, 1, 2, 5 | 0.25 | type 38 (SHAPE SINE 0), P[16] 0.25 | 3.0 |
| MULTI 0..5 | 1 | the stage's own P[16] | 2.0 |
| SUPER 0 | 1 | the stage's own P[16] | 0.45 |
| SUPER 1..4 | 1 | the stage's own P[16] | 2.2 |
| PURE 6 | 0.25 | the saw's, ASSUMED | 1.0 |
| SYNC 0..8 | 0.175 (Square), 0.2 (Pulse 33), else 0.25 | types 27..35, each its own P[16] x weight 1 (`syncLevel`, words generated from synth-p-words.csv into `sync_level_tables.h`; outside the rows, nd-matrix-1 plays SYNC on the Other row; the user's rule, ticket 15) | - |
| every other ANALOG wave | 0.25 | the saw's, as oracle | 1.0 |
| FM | 0.25 | the saw's, as oracle | 1.0 |
| WAVE | 0.25 | type 54, P[16] 0.25 (ticket 15) | 1.0 |

The cutoff factor is multiplied by the filter type's: LP12, LP+HP (raw type 3, LP12 in
nd-matrix-1) and BP 1.4; LP24 and HP 1.0; LP M 0.8; SUPER 0 on LP24 takes 4.4 instead (EMPIRICAL,
one clip, contested by nd-matrix-1's own later clips).

Where nd-matrix-1 applies it (render.rs), for the wiring:

- level: the oscillator's output times the row's level, on every ANALOG path, before the filter;
  the amp envelope, velocity and its 0.25 voice scale come after the filter.
- cutoff: the factor multiplies the cutoff in Hz after key tracking, the envelope and the hold to
  14 Hz .. 0.48 fs, before the strip law turns Hz into the cutoff word. This port's filter sums a
  semitone index (13.75 Hz at 0) and maps it by `tan(pi 13.75 2^(i / 12) / 2F)` on every type but
  LP M: there a factor k is `12 log2 k` semitones added to the index sum, the same corner, not the
  same words. LP M reads the strip ramp of the index, where a factor in Hz is no constant offset.
  nd-matrix-1's render never runs that index law (`fw_stage_r_of_knob`, its oracle law, is used by
  no render path), so there is no nd-matrix-1 chain to hold the wired factor to word for word. And
  with nd-matrix-1's opt-in firmware filter law (`--synth-filter-law`, `fw_filter_law`) the table's
  cutoff factor is not applied: one factor, 1.015, for every wave and type replaces it.

Bench, each stage alone, 46 voices at 2F on eight lanes (`synth_engine_test`, 3700X), 2026-11-30:
the fastest of five runs, against SUPER 0 at 5.9 % and SUB OSC 0 at 1.3 % in the same runs:
PURE 0 (and SHAPE SINE 6) 4.7 %, eight CRT `sinf` a sample; MISC 0 3.6 %; MISC 2 2.4 %; PURE 3..5
1.4 %; the saws 0.6 %; PURE 1 0.5 %; PURE 6 and MISC 1 0.2 %. No new stage costs more than SUPER 0,
so the worst case of the section bench stays SUPER 0's (14.7 %), under the 19 % budget. The
machine was loaded: single runs read up to twice these figures, in the same ratios.

## SAMPLES through the shared voice, ticket 11

`AnalogSection` plays a sample instrument in SAMPLES mode (`setSamples`, `setInstrument`): the
same 46 voices, the same `AnalogVoices` groups of eight lanes, the same filter, filter envelope,
amp envelope and cutoff index, at F (43 402.34 Hz) as the hardware's SY1SY2 plays its sample
voices. `samples_section_test` holds it word for word to the stages written out by hand.

Wired: the plugin's SYNTH layer plays both modes through the section; `nsmp::Player` plays
PIANO only. The user's choices of 2026-12-01: the amp velocity gain for both modes (setting 3 then; the amp envelope's VELOCITY since ticket 15),
SAMPLES on the firmware ADR, and SAMPLES
silent below 44.1 kHz like ANALOG.

| Part | Source | Status |
|---|---|---|
| One voice, SAMPLES an oscillator branch | nd-matrix-1 render.rs `match osc_mode` (research 03) | the same code; SAMPLES' lanes run `processSamples` in place of the oscillator |
| Stroke source | `nsmp::Playback`, out of `nsmp::Player` (zone by key and velocity, pitch from the zone's root and the stroke's rate, 4-point Hermite, the stroke's loop) | kept from nord-vst, not nd-matrix-1 (which picks the zone by key only, reads a 12-tap sinc). Read per lane, scalar, divided by kFullScale (8192, exact) |
| Key-off strokes | `nsmp::Player`'s: at the key's release, at the pedal's lift under the pedal, the note-on's velocity, played to their end | kept. `.nsmp` files carry none (only `.npno`) |
| Stroke end | a stroke without a loop ends its voice after the call it ends in, silent past its end | as nsmp::Player |
| Stroke ownership | the group's `AnalogVoices::play[lane]` (an `nsmp::Playback`) owns the stroke being read: its position, increment, loop and end. The section's `Slot::part` is the allocation's record of the note's zone and stroke, read only by LEGATO to compute the new key's increment from the same zone (`Playback::incrementFor` needs both; `Playback` holds the stroke pointer too, but not the zone) | answered for ticket 14 (its prefactor): no change. An arp step goes through `trigger`, the same allocation as a key, so the two copies stay set together in `startStroke` and nothing else writes them |
| Rate | F: 4 frames a call, so a call holds two passes (a pass is 2 frames of F) | the envelopes step twice a call, each level and each coefficient build on its 2 frames: the F / 2 cadence of the tables, as at 2F (VERIFIED cadence, research 08; that the hardware runs SAMPLES' envelopes there ASSUMED: where they run is not found) |
| Filter at F | the cutoff index raised 12 semitones (`kAtFSemitones`), the 2F law kept | ASSUMED: no firmware runs the strip filter at F. The 2F tangent law at index i + 12 is, at F, the corner it gives index i at 2F (nd-matrix-1 builds R = tan(pi fc / fs) at its running rate: the same corner). The ladder's ramp runs 1.015 rows a semitone, so its corner lands within 1.5 % of an octave there. FREQ's top saturates R at 1.99 sooner: 15.3 kHz at F |
| Sample filter (SMP FILTER, wave2-port tickets 75, 91) | the Wave 2's, before the Stage 4's filter, its words taken at the note's start: `w2::Interpolator` x2, then `w2::SampleFilter` at 2F, eight voices at once (`SampleFilterLanes`) | both VERIFIED against the Wave 2's oracle; that the sample stream is at F ASSUMED. The plugin's own, the user's choice (2026-12-16), no firmware source: every second 2F frame is kept to go back to F (the Wave 2 stays at 2F; within 0.06 dB to 16 kHz where it passes more than -60 dB, FREQ 48 to 127), and with ENABLE off nothing runs, where the Wave 2 still interpolates (-0.85 dB at 10 kHz, -2.97 at 15 kHz). It adds 0.81 frame of F (19 us), not declared |
| Filter on SAMPLES at all | the voice core runs the filter stage on a SAMPLES voice's record, as on ANALOG's | VERIFIED by run (PNO core 2, `tools/ns4_samples_drive_oracle.py`: LP24 and the ladder); there at 2F, here at F |
| Stereo | a stereo stroke's right channel through its own filter state on the same coefficients, as nd-matrix-1's `filter_right` | a mono instrument runs one channel and copies it |
| Amp envelope, velocity | the ANALOG voice's: the firmware ADR, and the amp velocity gain of the key byte (the amp envelope's VELOCITY, ticket 15); 35 samples of the library also slow the attack of soft notes, by the key: ported 2026-12-17, VERIFIED from the file to the core (`tools/ns4_sample_attack_oracle.py`, `docs/references.md`) | the user's choice: nsmp's (v / 127)^2 goes |
| Filter envelope, ENV AMT, KBD TRK, VEL | ANALOG's laws, KBD TRK on the played key | as ANALOG |
| Level | the sample over 8192 at its stored level, clipped at 3, x 0.54942, ahead of the Stage 4's filter (`sampleIn`) | VERIFIED stage by stage, the link between the two chips INFERRED (effects-spec.md, "SYNTH's level") |
| Gain | the 0.979 de-zipper at F after the sum, then `kSynthIn` | VERIFIED on SAMPLES (the SY1SY2 loop runs over the sample voices) |
| Not read in SAMPLES | WAVEFORM SELECT, OSC CTRL, the osc envelope, the per-wave level table | as nd-matrix-1 (OSC CTRL checked to leave the words) |
| Octave, LFO, glide, vibrato, mono, arp | OCTAVE, MONO, LEGATO, GLIDE and VIBRATO in ticket 12, the LFO in ticket 13 (below; its PITCH and FILTER routes, not OSC CTRL), the arpeggiator in ticket 14 (below) | tickets 12 to 14 |
| Pool | the section's 46: a free voice, else the oldest; a MODE switch or a new instrument stops every voice at once, with no release | nsmp::Player's 64 voices and its releasing-first steal go. The hard stop on MODE is ASSUMED: the hardware's behaviour is not traced, and nd-matrix-1 keeps its voices sounding into the other mode's oscillator arm (it only changes `osc_mode`) |
| Defaults | the panel's (FREQ at 64, LP 12, ENV AMT 64, ATTACK at 64) | a fresh SAMPLES instance sounds dull and slow, and a held note fades (DECAY at 64): a note still rising after 0.3 s (the zone cases of `panel_audio_test`, at the default ATTACK and at 0). Gone since 2026-12-17: see ANALOG's defaults |
| Headroom | `kSynthIn` ahead of the effects and `kSynthOut` after them; MASTER acts after the effects (fx/master.h) | seven voices at velocity 127 (amp_gain +6 dB) and full master, `panel_audio_test`: SAMPLES 0.108 (filter open, attack short 0.091), ANALOG 0.149 (filter open, SUPER 0, the loudest wave, 0.332): under full scale |
| Latency | no decimator: `latencyF()` 0, the processor declares it to the rack at every MODE switch (`feedAtF(1, true, latencyF())`), and the rack delays the layer the whole host descent | measured by an impulse stroke: it leaves the section on its own frame plus LP24's own peak (3 frames at FREQ's top), a note-on inside a call one call later (at most 3 frames); through the rack at 48 kHz it leaves 1 host frame from a PIANO impulse on the same instant (host frame 390 against 389, latencyFrames 40), and 17 frames early when ANALOG's 16.5 F frames are declared for it (the calibration). ANALOG's 16.5 F frames are the decimator's, measured by impulse in `fx_rate_match` and held by the rack's own live-source test |

Cost, one second of audio with 8 / 16 / 46 voices held on the stereo Mellotron violins file,
LP24 with its envelope moving, best of three (`samples_section_test`, 2026-12-01, the audio
thread's share with two workers, then all on one thread), against `nsmp::Player` at 48 kHz (no
filter): 2.3 / 2.6 / 5.2 % (2.2 / 4.5 / 11.3 %), against 1.2 / 2.2 / 4.4 %; the same session
with the velocity gain, the machine less loaded: 1.5 / 1.8 / 3.5 % (1.5 / 3.1 / 8.9 %), against
0.6 / 1.3 / 3.8 %. Under the 19 % budget; ANALOG's worst-case bench reads 5.9 %.

## Voice modes, ticket 12

The voices are nd-matrix-1's engine's (`voice_alloc.rs`), taken as an explicit exception
(synth-analog ticket 05); which key MONO and LEGATO play is the ARM's, run. Both modes go through one path
(`AnalogSection::play`, `claim`). `analog_section_test` holds the ARM's cases;
`samples_section_test` the SAMPLES ones; `panel_audio_test` the panel's.

| Part | Source | Status |
|---|---|---|
| VOICE | `synth.voice` OFF (poly), MONO, LEGATO | the ARM's `kVoiceMode` words 36, 57, 58 read (0, -0, -0), (0, 0, 0), (1, 0, 0) for 0, 1, 2 (VERIFIED run); that 0, 1, 2 is poly, MONO, LEGATO ASSUMED, and LEGATO is monophonic (nd-matrix-1) |
| MONO, LEGATO | engine (EMPIRICAL, manual p.35) | one voice: the gated voice of a key, else one still sounding; every other voice of a key is released (not stopped). LEGATO on a gated voice moves its note, its pitch and its key tracking only: envelopes, phases, the filter and, in SAMPLES, the stroke and its zone go on (ASSUMED in SAMPLES: nd-matrix-1 moves the target pitch, not its sample step). MONO starts the note again on that voice with its filter state kept, as nd-matrix-1's slot keeps it (ASSUMED), and the envelopes from their records' start. The amp envelope's attack starts from the voice's current level, not from 0 (the user's decision, 2026-12-02, ASSUMED: not traced in the firmware; nd-matrix-1 resets it, and a reset to 0 dropped the level 40 dB within 1 ms at each key, a click in renders/ticket12/mono_glide.wav). The filter and osc envelopes start from 0 as before. `analog_section_test` holds it: over a decayed note MONO rises again (1.96 of before), LEGATO goes on, and the deepest level drop at a MONO key is no deeper than LEGATO's (-4.7 dB against -3.6; -41.1 before) |
| LO / HI | `synth.voice.prio` LAST, LO, HI: the rack's LO and HI lamps (Shift + VOICE on the hardware; a click picks one, a click on the lit one goes back to LAST) | LO (HI): a key above (below) another that is down, or that the pedal holds, is not played (manual p. 34). A released sounding key with no pedal goes back to a key still down: under LAST the one played before it, if still down, else the highest (so the second going back in a row is to the highest), at the velocity of the key that came up, the lowest under LO and the highest under HI, at its own. VERIFIED (ARM run, `tools/ndm1_held_keys_oracle.py`, 37 scenarios under each mode and priority; `analog_section_test`): the key in both modes, the velocity in MONO. LEGATO keeps the velocity its voice started with; the ARM sends the new key's, and what the DSP does with it is not traced |
| Pedal | engine | under the pedal a released key keeps MONO's voice, and the next key replaces it on that voice; no fallback while the pedal is down. When it lifts, under LO and HI the voice goes back to a key still down, or released; under LAST it is released, a key still down or not (VERIFIED, the same run). Not kept: under LO and HI the ARM lets the keys the pedal held go from the lowest up, each handing the voice to the next within one pass |
| Key-off strokes | SAMPLES | not MONO's: each takes a voice of its own (a free one, else the oldest), as in poly, and a key released in MONO plays its own |
| GLIDE knob | `synth.glide`, the 0..127 byte; the ARM writes rate index knob - 64 to strip word 55, as for the ADR knobs | VERIFIED (run, nd-matrix-1 synth-knob-laws s3) |
| GLIDE law | ORG core 2 pc 0x1209DE..0x120A23, once a pass a voice: a new pitch takes span = w52 d + sign(d) (0.5 - w52) / 128 off the distance d to it, then the pitch steps by T[index] span until it is there. T = DM 0xB1259 (`source/synth/glide_words.h`); w52 is strip word 52, 0.03 in the DSP's image. `AnalogVoices::glideSpanOf`, `glided` | VERIFIED (SHARC run, `tools/ns4_glide_oracle.py`: 17 glides, `analog_section_test`; a step within 2e-4 of itself). It replaces the user's choice of 2026-12-01, the attack table read as octaves a pass, made while no reader of word 55 was known: up to 40 times too slow. At 21 701 passes a second an octave takes 15 ms at knob 1, 40 ms at 30, 0.13 s at 64, 1.1 s at 127 (45 s before). The rate holds all along a glide, as the manual says, and a longer glide is faster: two octaves take 1.4 times one's time. At knob 0 an octave takes 15 passes, 0.7 ms. A fresh instance opens there (ASSUMED, the INIT program not read). What stays open: `docs/references.md`, the synth's held keys |
| GLIDE slew | each lane's offset from its note in octaves, stepped toward 0 each pass (one a call at 2F, two at F) before the call; the call's increment dt x 2^offset (ANALOG, before ENV TO PITCH) or the stroke's increment x 2^offset (SAMPLES) | per pass, a whole call at one pitch (nd-matrix-1 steps every host sample). With no lane off its note the increments are dt itself: no word moves |
| VIBRATO's modes | `synth.vibrato` OFF, ON, WHEEL, DLY, PEDAL, A.T. (the user's choice); the ARM's `kVibMode` decode 1 On, 2 Delay, 3 Wheel, 4 AT, 5 Pedal (nd-matrix-1 synth_params.rs) | the rack's VIBRATO cap steps them; its three lamps are the Stage 4's WHL, DLY, ON: A.T., printed between the first two, lights both, PED the last two (read off the Stage 4's photo and the rack's print) |
| VIBRATO's source | nd-matrix-1's engine (render.rs), the user's choice | one sine for the section, free-running, its phase stepped each call before it is read (computed for a chunk's calls before the groups run); the firmware writes the rate to PNO core 1 (`DM(0xB00E6)`), where the generator is not traced: the waveform, the free run and one phase for every voice ASSUMED |
| RATE | host parameter `synth.vibrato.rate`, the 0..127 byte | the ARM's word for every byte (128 words, VERIFIED run, nd-matrix-1 synth-knob-laws.csv; not the linear 2 + 6 raw / 127 nd-matrix-1 plays) over 0x30500 as Hz (ASSUMED unit: 2.005 .. 7.90 Hz, the manual's range, clips within 1.5 %) (`AnalogSection::vibratoHz`) |
| AMOUNT | host parameter `synth.vibrato.amount`, 0..50 (the display's 0..10) | 92 cents at 10, linear (nd-matrix-1's VIBRATO_MAX_CENTS, EMPIRICAL: one clip; the hardware read 97.5) |
| DLY TIME, ramp | host parameter `synth.vibrato.delay`, 0.1 .. 3.0 s in 30 steps, opening on 0.7 s | the list VERIFIED (firmware strings, nd-matrix-1 assumed-constants-audit item 5; the manual prints four values); in DLY a lane's depth is 0 until the delay after its note's start, then rises linearly to full over 0.45 s (nd-matrix-1's VIBRATO_DELAY_RAMP_SEC, EMPIRICAL, one clip). A LEGATO note keeps its voice's age; MONO's new note starts it again |
| WHEEL, A.T., PEDAL | CC 1, channel pressure, CC 11 (the Morph sources' wires) | the depth times the controller, linear (nd-matrix-1's vibrato_ctrl, EMPIRICAL for A.T.) |
| Where it applies | the lane's offset in octaves, glide + vibrato x ramp, moves the call's increment (ANALOG, before ENV TO PITCH) or the stroke's (SAMPLES) | SAMPLES too, the user's choice (nd-matrix-1 leaves its sample voices without vibrato); FM's position word W keeps the played note (the firmware adds vibrato there, nd-matrix-1 fm-banks: not ported) |
| OCTAVE SHIFT | `synth.octave` -2 .. +2 (the rack's two caps, whose press shows it on the MENU display for 1.5 s: the firmware's `Octave Shift`, `+1` and slider, run 2026-12-16), opening on 0. The Stage 4's range follows KB ZONE and the split: -2 .. +2 over the whole keyboard (PIANO's -1 .. +1), past it on a zone. Not here | nd-matrix-1's octave_offset (engine): the pitch moves by its octaves, ANALOG's increment and FM's position word, a SAMPLES stroke's increment times 2^octave (exact); the key tracking and the SAMPLES zone stay the played key's. Read at a note's start (ASSUMED: a held note keeps its octave). A state saved before ticket 12 (no `stateVersion`) opens on 0: its stored OCTAVE was never read and sat on -2. The same state opens on GLIDE 0, VOICE OFF, LO / HI LAST and VIBRATO OFF, the controls ticket 12 started to read (`setStateInformation`) |
| Who glides | VERIFIED (the same run, on the key words the ARM sends); poly: nd-matrix-1's glide_allowed | MONO, from the last note or from where the glide to it has got to: it goes on with the key up and the voice ended; at knob 0 it jumps. LEGATO only over a held key, at knob 0 too. The first key after poly jumps, and so does one after a MODE switch or in a fresh section. An OCTAVE change between two notes glides too; poly never. In SAMPLES the same law is ASSUMED (only ANALOG's DSP was run), and the offset is in equal-tempered octaves over the new key's own increment (ASSUMED: Nord's per-note ratios are not exact semitones) |

### UNISON, ticket 12

The firmware's UNISON is no extra voice: it is a set of P-word variants of the oscillator stage
itself, `a` (the weights of the two lanes' oscillators at the lane x output) and `b` (the detune
ladder of oscillator 1 and, from b = 2, oscillator 2, across lanes x and y), the words the ARM
writes per wave type (VERIFIED by run, nd-matrix-1 synth-p-writer s4,
`docs/research/data/synth-p-words.csv`). The user's choice (2026-12-01): the full firmware form,
stage family by stage family, no engine copies.

| Part | Source | Status |
|---|---|---|
| Panel | `synth.unison` OFF, 1, 2, 3 (the rack's UNISON cap and its two lamps, 3 both lit) | read as the level 0..3 (`OscSettings::unison`); a state from before ticket 12 opens on OFF |
| Level to (a, b) | (level, level) | ASSUMED: the voice counts and cents of the ladder agree with the hardware's (nd-matrix-1 synth-unison-level s1); the assignment of the panel id to the two pending words is not captured. No (n, n) row was captured either: the level's words are the a = b = 0 words with the a = n and b = n deltas applied (they touch different words but P[16], a's only) |
| SUPER 0..4, MULTI 0..5 | the stages of ticket 07 on the level's words (`unison_variant_tables.h`, `unisonWords`); for the SUPER types only `a` changes words (the weight groups), for MULTI both | word-identical to nd-matrix-1's Rust (`FwStageState::sample_words`) on those words at every level, 4 rows x 256 samples a wave (`synth_unison_test`, dumped by `tools/ndm1_synth_unison_variants_dump.rs`); nd-matrix-1's Rust is within **6e-4** of its firmware-exact Python models fed the same words (`tools/ndm1_synth_unison_variants_py.py`), the bound accepted for the variants (the worst row is SUPER 1 at level 3, 5.06e-4; at a = b = 0 nd-matrix-1's bound is 5e-4) |
| The single-oscillator stages | the firmware's two oscillators on two lanes, mixed at lane x as nd-matrix-1's Python models do (`synth_wave_model.mix_lanes`): m1 = o1y P[-13] + o1x P[-16], m2 = (o2x P[-12] + m1) + o2y P[-9], times the stage's scale and P[16] over level 0's (the level table keeps level 0's); each oscillator at its own ratio, phase and fade (`osc_unison.h`, words from `tools/ndm1_synth_osc_unison_py.py`). Level 0 keeps the one-lane form (the same words) | nd-matrix-1's Rust has these stages in one lane only, so the two-lane form is held to its firmware-exact Python models fed the level words (VERIFIED by its oracle with random ratios, weights and gains), within the stage's own bound, each call from the models' phases (`synth_osc_unison_test`; the user's standard, 2026-12-01). The extra oscillators start at phase 0 at a voice start (ASSUMED, as oscillator 1) |
| The check | `synth_osc_unison_test`: each stage at levels 1..3 and on a set of stress words (ratios a fifth and more apart, every weight on, so that an increment taken from the wrong oscillator shows), each call from the models' own phases, compared at unit gain (the models' words over level 0's P[16]) | one oscillator's allowance E is the stage's own bound (its one-lane grid's) or, where larger, its one-lane port's distance on the same calls at level 0 (they reach past the grids: dt 0.15, in the fades, every phase) over level 0's reach; each block (level, or the stress words) is held to its reach times E, the reach being the mix's sum \|w1x\| + \|w1y\| + \|w2x\| + \|w2y\| times \|gain\|: four oscillators, each within E of its model, summed by the mix (approved 2026-12-01). The phases are the models' Q32 words over 2^32 as float; one that rounds to 1.0 is 0, as the firmware's word wraps (the port's wrap1 never returns 1.0). Calibrated: the one-lane form fails every block, by 1.1 to 2.4; SHAPE 2 with oscillator 2's fade taken from the lane's increment misses by 0.0485 |
| SUB OSC 0 | `synth_stage_sub.py`: each oscillator its own increment, phase (the sub phase, half the pitch) and fades; the scale (1 - 0.3 s5) | 6.3e-6 against the models (bound 3e-5; the one-lane port 1.5e-5). Bench at UNISON 3: 5.3 % worst |
| SHAPE 0, 2, 3, 4 | `synth_wave_model.py` stage, `synth_stage_shapes.py`, `synth_stage_shape3.py`, `synth_stage_shape4.py`, split per stage into one oscillator's output and the lane's scale (`shapes.h` shapeNRaw / shapeNScale): SHAPE 0 and 4 take every law from the lane's oscillator 1 (inc1), SHAPE 2 its width from inc1 and its fade and band limit from the oscillator's own increment, SHAPE 3 its slope from inc1 and its fade, bumps and their level from the pitch word; lane x's scale multiplies the mix | 3.6e-6, 3.8e-6, 3.2e-6, 3.0e-6 (bounds 1e-5, 1e-6 or the one-lane port's 7.3e-6, 2e-5, 2e-5). Bench at UNISON 3 on SHAPE 0: 6.9 % worst |
| SHAPE SINE 0..5 | `synth_stage_shape_sine.py` (0, 1, 2, 5), `synth_stage_shape_sine3.py` (3), `synth_stage_shape_sine2.py` (4), split as SHAPE: 0, 1, 2, 5 take their width, gain or resonance from inc1 and scale by lane x's sine fade (times -1 for 2, times 1 - 0.85 k for 5); 3 takes its whole setup from the pitch word; 4 its fold from the pitch word and its fade from inc1, then the output high pass on lane x's mix, its state carried from call to call | 1.8e-6, 1.7e-6, 3.5e-6, 2.0e-6, 1.9e-6, 1.8e-6; 0.60, 0.58, 0.95, 0.08, 0.07, 0.07 of the bound (E 2.3e-6, 2.3e-6, 2e-6, 2e-5, 2e-5, 2e-5; SHAPE SINE 2's lane y alone at 4e-6 since ticket 17, read 3.8e-6: its gain rho, up to 8.35, multiplies the float phase's rounding). The one-lane form fails by 1.3 to 1.9. Bench at UNISON 3 on SHAPE SINE 0: 6.2 % worst |
| SYNC 1, 6, 7, 8 | `synth_stage_sync1.py`, `synth_stage_sync6.py` (6, 8), `synth_stage_sync7.py`, split as SHAPE (`sync.h` syncNRaw / syncNScale): SYNC 1 takes every law from the pitch word, then the output high pass on lane x's mix; SYNC 6, 7, 8 take theirs from inc1, SYNC 8's master edge two of the oscillator's own increments back | 2.3e-6, 1.9e-5, 2.1e-5, 2.9e-5; 0.04, 0.51, 0.56, 0.43 of the bound (E 3e-5, 2e-5, 2e-5, the one-lane port's 4.2e-5). The one-lane form fails by 0.86 to 1.9; SYNC 8's edge offset taken from the lane's increment misses by 0.227. Bench at UNISON 3 on SYNC 1: 8.6 % worst |
| SHAPE 1 | `synth_wave_model.py` stage_shape_saw, every law from the oscillator's own increment, unit scale (`shapes.h` shape1Raw) | 6.8e-6 against the models, 0.39 of the bound (E 1e-5) |
| SYNC 2, 3, 4, 5 | `synth_stage_sync.py` (2), `synth_stage_sync3.py` on each pulse word (3, 4, 5), on the firmware's own words: the Q32 phase, the slave's phase as the upper word of its product with FIX(h, 25), h formed in 40 bits and truncated as the stage stores it, SYNC 2's shift FIX(-1 / h, 31) by the RECIPS seed and two Newton steps (`sync.h` SyncWordStageT, Sync2Setup, Sync3Setup). SYNC 2 takes its laws from the pitch word, 3..5 from inc1, then the output high pass on each lane's mix | h and the shift are the models' words on 256 of 256 random shapes; h rounded to nearest is off on 113. One oscillator from Q32 phases on and about the slave's edges, 14 shapes, dt 0.0005 .. 0.03: within 5e-6 of the models; from its float phase's word 7e-5, the one-lane float form up to 1.9e-4 (`synth_sync_test`, testPhaseWords). On the two-lane golden, within 1e-5 an oscillator on both lanes. The decision of 2026-12-01 was no two-lane form on a guess, one that holds the models at every phase: what held the port off was the float phase, and h rounded where the firmware truncates it. UNISON OFF keeps the one-lane float form, word-identical to nd-matrix-1's Rust. UNISON raised during a note takes oscillator 1's word from that float phase; the other three resume where they stopped (ASSUMED harmless) |
| MISC 2 | `synth_stage_misc.py` stage_misc2: one oscillator a lane, each at its own ratio (P[-32] / P[-31]) with its own laws, modulator and output high pass, mixed by the noise stages' common_mix, lane x's output (lane y's P[-13] + its own P[-16]) P[16]; `misc.h` Misc2T processLanes | 1.4e-6 against the models, 0.04 of the bound (E 3e-5, the core's grid bound; the reach counts oscillator 1 of both lanes only). The one-lane form fails by 1.42; lane y's modulator advanced at the pitch's increment misses by 0.234. Bench at UNISON 3 on MISC 2: 7.2 % worst |
| FM-H, FM-I (types 49..53) | the stages of ticket 09 on the level's words (`fm_unison_tables.h`, from synth-p-words.csv as the variants above: ratios P[-32 .. -29], ARM words, weights P[-16 .. -9], gain P[16], P[17]), both lanes and both passes (`render<false>`); level 0 keeps lane 0 alone (`xOnlyExact`) | word-identical to nd-matrix-1's Rust (`fm_stage1` / `fm_stage2`) on those words, both lanes: 5 categories x 3 levels x 3 waves x 2 notes x 16 calls (`synth_fm_test` (f), dumped by `tools/ndm1_synth_fm_unison_dump.rs`); level 0's words differ in every word. Lane y and pass 1 stand still while level 0 plays lane 0 alone, so a level raised during a note resumes them where they stood (ASSUMED harmless; the firmware runs them always). Bench at UNISON 3 on FM A: 4.1 % worst |
| PURE, noise, WAVE | not in ticket 12 (the user's decision, 2026-12-01) | PURE 0..6 and MISC 0, 1 play UNISON since ticket 16 (see "UNISON on PURE and noise, ticket 16" below); WAVE waits for ticket 15, which opens the P block the bank stage reads (OQ22, `.scratch/analog-port/issues/15-stage-program-import-for-analog-and-the-p-block.md`) |
| Mono sum | lane x, as every stage here plays | Retired by ticket 17: lane x is the left channel, lane y the right (see "Stereo, ticket 17" below) |
| Voices | the voice's own stage | no extra voice: 46 notes keep 46 voices (`analog_section_test`) |

Bench with UNISON 3 on SUPER 0 (the section bench's wave): 4.77 % worst, as at level 0 (SUPER 0's
lane y voices already ran at level 0, its cross weights being non-zero).

## LFO, ticket 13

The Stage 4's own LFO, ported from the firmware (`source/synth/lfo.h`). It is not nd-matrix-1's
engine LFO: phase 1 found the routines in the Stage 4 image, and nd-matrix-1's SHARC runners
run them as the oracle (`tools/ndm1_synth_lfo_oracle.py`, `tests/golden/synth_lfo_oracle.h`).
`synth_lfo_test` holds the routines, the ARM's words and the D207 rows. `analog_section_test`
holds the section's routing, and `panel_audio_test` holds the panel's.

| Part | Source | Status |
|---|---|---|
| Phase, S/H | PNO core 1, 0x121211: each pass, the phase word steps by the RATE word; when the phase wraps, the S/H word steps the noise's LCG x 0x0BB38435 + 0x3619636B (`LfoPhase`) | VERIFIED: 0 of 3600 slot passes off the oracle (600 passes, six slots, rates up to 2^31, phases across the wrap) |
| Waves, bias, smoother | ORG core 2, record block 0x127305: TRIANGLE 0x12538C, SAW 0x12539E (falling), INV SAW 0x1253A7, SQUARE 0x1253AE, S/H 0x1253BA; plus the bias record[3], then the one-pole y = x + c (y' - x), c = 0x3F7DA3C2; out: y as a float word and FIX(y BY 29) (`LfoShaper`) | VERIFIED: 0 of 294 cases off (phase grid with its edges, bias, smoother), and 0 of 12 chained runs of 3 passes. The core computes in 40-bit registers (32-bit significands, round to nearest even) and stores y truncated; `sharc40` models that. In float32, 147 of the 294 cases miss |
| RATE | `synth.lfo.rate`, the rack's RATE/TIME knob: the ARM's phase step for the 0..127 byte, ns4_bank0_CODE.bin @0x27AA90 (u32 << 8; the same words in the Wave 2 v1.24 ARM @0x1AA0C4) | VERIFIED: 0 of 128 words off the image. 0.028 .. 523 Hz at 21 701 passes a second |
| WAVEFORM | `synth.lfo.wave` TRI, SAW, INV SAW, SQUARE, S/H: the rack's WAVEFORM cap steps it | a change restarts the phase as the ARM writes it (pc 0xC01D4A2C: 0x40000000 for TRIANGLE, 0 otherwise; the phase word alone), VERIFIED run. A fresh section starts as if the wave were just chosen (ASSUMED: the boot's phase is not traced) |
| Destination | `synth.lfo.dest` OFF, OSC CTRL, PITCH, FILTER (the ARM's kLFODst 0..3): the rack's destination cap steps it; its two lamps are OSC PITCH and OSC CTRL, and FILTER, the name between them, lights both | the bias DM(0xC13A9) is 1.0, but 0 for PITCH, VERIFIED (synth-lfo-arm-words.csv) |
| AMOUNT | `synth.lfo.amount`, the rack's MOD AMT knob, the 0..127 byte; MORPH moves it, as it does RATE | each destination's depth word is the ARM's, VERIFIED at amt 0, 32, 64, 127 |
| FILTER | ((depth x FIX(y BY 29)) >> 31) << 2 on the cutoff index, in units of 2^24 a semitone, with depth = amt / 127 x 2^30 (DM(0xE02EB)) (`lfoCutoffSemitones`) | VERIFIED: within 0.0071 semitones of the oracle's 12 D207 rows (nd-matrix-1 fw_cutoff_env.rs). With the bias, y is 0 .. 2: the LFO opens the cutoff by up to 128 x amt / 127 semitones, never below the knob |
| OSC CTRL | amt / 254 (DM(0xE02F0)) x y on the shape word, before the one clip of the sum (block 0x126926) | the depth VERIFIED; y is 0 .. 2, so the shape moves up by as much as amt / 127. SAMPLES does not read OSC CTRL, and this route does nothing there |
| PITCH | kPitchTaper[amt] x y semitones, y bipolar (bias 0); the depth word DM(0xE02EA) is kPitchTaper[amt] / 128 (within 1e-5 at 32, 64, 127) | ASSUMED: nd-matrix-1's engine law 2^(T[amt] y / 12), taken with the user's agreement. **Open:** the firmware's reader of the LFO's pitch output is not located |
| Passes | one pass a call at 2F (ANALOG), two at F (SAMPLES); the call reads the last pass's output | the firmware's rate. Each call moves by one value, held for the call |
| Cores | the shaper reads the phase stepped in the same pass | ASSUMED: the bus between the two cores may lag it one pass (46 us); not traced |
| Running | one LFO for the layer, free-running whatever its destination, computed for a chunk's calls before the groups run | whether a note-on resets the phase is not known (no capture): open. The smoother's state starts at 0 and the S/H word at the image's 0x1267 (ASSUMED: the boot's passes move them) |
| MST CLK | `synth.lfo.mstclk` (patch-nav ticket 21): the phase read is the Master Clock's word times the subdivision's multiplier, 2, 3, 4, 6 .. 512 for 4/1 to 1/64 (`LfoPhase::step`, `fx/master_clock.h`) | the multiplier of every RATE VERIFIED on the ARM, the product and S/H's wraps on the SHARC oracle; the word 0 on the beat ASSUMED (nd-matrix-1 OQ36) |
| Not ported | the LFO's SECTION (multi-layer) | one layer |
| Not a destination | the amp | the ARM's kLFODst has no amp destination; the prefactor's amp seam was dropped |

Bench (`tests/bench.h`): the section bench routes the LFO to FILTER at full depth, fast. The
cost is within the noise of the run (worst 16.59 % with the LFO, 17.23 % without, in the same
loaded session).

## Arpeggiator, ticket 14

The Stage 4's arpeggiator runs on the ARM. Its routines are ported from the OS v1.66 image
(`source/synth/arp.h`, `source/synth/arp_patterns.h`) and run on nd-matrix-1's unicorn harness as
the oracle (`tools/ndm1_arp_oracle.py`, `tests/golden/synth_arp_oracle.h`). `synth_arp_test` holds
them word for word, each check seen failing on a known-bad input. `analog_section_test` holds the
section's trigger path; `panel_audio_test` and `panel_params_test` hold the panel's.

| Part | Source | Status |
|---|---|---|
| RATE | `synth.arp.rate`, the rack's RATE/TIME knob, the 0..127 byte; the table R at 0xC02BC3F0 (twice the BPM shown, 16 .. 1200), opening on 54 (120 BPM) | VERIFIED: 0 of 128 words off the image |
| Clock | the Glue's rate update 0xC011A51C (rate = R / 60 x 2^19 / 24000 phase units a counter unit; the start re-based so the phase goes on) and the tick 0xC01E6368 (double phase = rate x (now - start), kept below 2^36, its integer part handed on when it moves), a tick every 16 units of the 24 kHz counter: 1,500 a second (`ArpClock`) | VERIFIED: 8 scenarios (rate changes, the 2^36 wrap, both grids), 300 phases each, 0 words off |
| Player | the pattern player 0xC023B3EC: one record per grid point crossed (8 points a cycle of 4 beats), the boot grid 0xC02BC1A0 (flag [obj+0xC] = 1, nd-matrix-1 D168: an E step lasts 2/3 of a step), a retrigger's pseudo note-off first (`ArpPlayer`) | VERIFIED: 233 events, 0 words off |
| Patterns | `synth.arp.pattern`: OFF (the Glue's all-zero words, every step E) or one of the 28 presets, each as the compiler 0xC02424DC compiles the preset routine's words (`arp_patterns.h`, generated) | VERIFIED run. Record pan: the step's lane switch (ticket 17, below); accent with the pattern editor (no preset has one) |
| RANGE | `synth.arp.range`, the rack's RANGE knob: whole octaves v >> 5, partial notes (v >> 3) & 3 up to 95, 0 above (the Glue, 0xC011BC50) | VERIFIED: all 128 values. The firmware law decision 2 asked for; nd-matrix-1's fitted SPAN_KNOTS are not used |
| Walk, note-on | the note-on 0xC01E81DC and the walk 0xC01DC280 it calls (`arp_walk.h`, the one port of the walk, from the Wave 2 research merge): ARP plays one pool entry, POLY every key with the first (q - 1) mod n + 1 lifted an octave block; UP, DOWN, UP/DOWN, RANDOM, ZIG ZAG on and off; each entry its key + 12 per block, folded below 121; the arp note index (from the free clock) is the step. RANDOM draws once a step from an LCG and a Galois LFSR seeded 0x12345678 (globals 0xC052B8B8 / 0xC053B608) and ignores the step and ZIG ZAG. POLY plays one voice under MONO or LEGATO (the listener's cap, 0xC0123BB8; the engine bytes [0x24] / [0x25] written by the voice-mode cases at 0xC011C544, read in the listing) | VERIFIED: 10,290 steps on the Stage 4 (two modes, UP, DOWN, UP/DOWN and RANDOM with ZIG ZAG off, the first three with it on, five chords, seven (o, p) pairs, caps 0x80 and 1), 0 off; and 67,280 steps of the Wave 2's same routine (`arp_walk_test`), 0 off |
| Mode, direction, ZIG ZAG | `synth.arp.mode` ARP, POLY (the rack's mode cap, lamps ARP and POLY); `synth.arp.dir` UP, DOWN, UP/DOWN, RANDOM and `synth.arp.zigzag` (the MENU's; host parameters). The Glue's Edt_Syn_kArpDir case (id 0x110, 0xC011C0A8) writes the walk codes 0, 1, 2, 4 (`arpDirectionFromPanel`), its Edt_Syn_kArpZigZag case (id 0x111, 0xC011C530) the value != 0 | VERIFIED: the Glue run on the six values, 0 off. GATE is not ported (decision 9). RANDOM's generators are the arpeggiator's own, seeded once when it is built (ASSUMED: the firmware's are globals seeded at boot, shared by the layers). Host automation recorded on ARP DIRECTION's three-entry list lands on other entries of the four-entry one (normalized positions); saved states keep their index |
| Instants | each tick on the host sample nearest 16 k / 24000 s (under 0.7 ms off the firmware's instant), its notes through the section's `trigger` and `untrigger` at that sample, between the block's MIDI events (a MIDI event first on the same sample) | VERIFIED against the golden events at 48 and 44.1 kHz |
| Keys | the walked keys in pitch order (decision 3); each note keeps its key's velocity (decision 8, as the note-on lists it) | the order ASSUMED from the captures |
| Key path | the arp engine's key-on 0xC01DCD04 and key-off 0xC01DCBA0 (vtable 0xC02FC520) update the pool before they test RUN: the pool tracks every key, RUN on or off. With RUN off a key passes on to the voices; with RUN on a key-up, the last one included, releases nothing, and the sounding step ends at its own off record (`Arpeggiator::keyDown`, `keyUp`) | VERIFIED: unicorn run of the filter and engine (`synth_arp_test`'s key paths, 4 scenarios, 0 actions off; the event codes the zone sender's, INFERRED) |
| RUN | 0xC01E8518: RUN switched releases the sounding step, from its last voice down, then sends the voices all-notes-off (its word 0; the engine's own word 0, 0xC01E8104, is its all-notes-off, INFERRED); the pool stays, so a key held while RUN goes on is arpeggiated, and one held while it goes off passes its key-up on (`Arpeggiator::set`) | VERIFIED, same run. A key held across RUN off does not sound until pressed again |
| KB HOLD | `synth.kb.hold`, the rack's cap, the section's, and `synth.kb.exclude`, EXCLUDE, which takes a layer out of it (manual p. 36; patch-nav ticket 20): a filter upstream of both the arpeggiator and the voices (vtable 0xC02BBC04, built at 0xC0123340, wired at 0xC01233BC..0xC01234A4): with hold on, a key-up is swallowed, RUN on or off, so it holds plain notes with RUN off (`KbHold`, `key_state.h`) | VERIFIED: the swallow (same run), and on the booted instrument what a hold frees: the held keys go up at the next first key-down, and at hold off those no longer down. A held key pressed again with another down takes a voice more; with two keys TRANSPOSE brings to one note, the first to come up counts it as up, the other still down (`tools/ndm1_transpose_oracle.py`, `kKeySteps`) |
| Releases | a step's note-offs from the last voice down (the listener) | the order VERIFIED in the listing |
| Free run | the counter starts at 0 at prepare(); nothing but KB SYNC resets the clock at a key-on, and RUN at its switch; a rate change is placed at the previous tick's counter; a block the load lock drops pauses it | ASSUMED, engine |
| Steps | through `trigger`: MONO and LEGATO apply, LO / HI does not (decision 6); in SAMPLES a step's note-off plays its key-off stroke (decision 7) | engine |
| MST CLK | `synth.arp.mstclk` (patch-nav ticket 21): the player reads the Master Clock's position (`fx/master_clock.h`), RATE picks one of nine grids, 1/2 to 1/32 (pointers 0xC02BC3A8 / 0xC02BC3CC, 0xC011A5F0) | the grids, the pick and the names VERIFIED against the image; 2^19 units a quarter note ASSUMED (OQ39 of nd-matrix-1), as what the clock does under a host's transport (the header) |
| RUN's restart | the Glue's case 0xC011DD78 keeps RUN and the mode as one word [glue+0xB8]: RUN switched on, or ARP and POLY switched under it, goes through 0xC01E8518 (RUN, above), then restarts the layer's clock as KB SYNC's first key does, KB SYNC on or off (0xC011E6B8..0xC011E878; `Arpeggiator::set`). `prepare()` counts as RUN off, so a bounce starts at step 0 | VERIFIED: unicorn run of that part, 1 scenario (`synth_arp_test`) |
| KB SYNC | `synth.arp.kbsync` (Edt_Syn_kArpKbdSync, id 0x10E): the gate filter (vtable 0xC02BBB54, built at 0xC01232B0), behind KB HOLD and in front of the arp engine, counts the keys down; at the first one, once the engine has it, the Glue's listener 0xC01215C0 has the layer's clock restart (0xC023CA20: state 1, so the next tick is phase 0, and the sounding step is released). A key KB HOLD keeps counts as down until it is freed, so under KB HOLD each new chord restarts the pattern as its first key frees the last one (`Arpeggiator::keyDown`). On MST CLK it does nothing, as RUN's restart: the pattern is on the Master Clock's list then, not on the layer's clock's (0xC02421FC), and Keyboard Sync alone restarts it | VERIFIED: unicorn run of both filters, the clock and the player, 5 scenarios with RUN's, 0 off (`synth_arp_test`); on MST CLK, 8 first keys (`clock_sync_test`) |
| Not ported | the MENU's other pages, the arp's SECTION | |

Latency is unchanged: the steps land on host samples, the render chain is the same
(through the rack at 48 kHz, PIANO peaks at host frame 389, SAMPLES at 390). Bench: the section
bench is unchanged by the arpeggiator (worst 12.58 %, LP M SUB OSC 0, under the 19 % budget);
the arpeggiator itself, printed by `synth_arp_test`, costs 0.0021 % of one core (10 s of POLY
steps, ten keys, RATE and RANGE at their tops, 3,990 notes).

**Open:** the 127-key cap branch of the walk; a key-on to an empty
pool can play a step at once in the firmware (0xC01DCE20..0xC01DCE3C), not ported. The grid flag
[obj+0xC] is answered in ticket 14's notes: the gate length with PATTERN off, 2/3 on the boot
grid, the only one the firmware reaches.

## Stage programs, ticket 15

A Nord Stage 4 program (`.ns4p`) opens through the program browser: `availablePrograms()` lists
`.ns4p` files beside `.nordprog` ones under `content/programs` (subfolders too), and
`loadProgram` opens one by its extension (`importStageProgram`). Nothing is written: STORE makes it
a `.nordprog`, which holds the panel as any program does.

| Part | Source | Status |
|---|---|---|
| Reading | `source/ns4/program.h` on `source/ns4/layout.h`, generated by `tools/emit_ns4_layout.py` from `tools/ns4_layout.json` (OpenNord's firmware layout, the Stage 4 OS 1.66 registry); the CBIN header, the CRC-32 of 0x2C..EOF and the block chain must hold | VERIFIED: the 768 factory programs (Rev H and RevK, `content/ns4p`) read to `tools/ns4_decode.py`'s digests (`ns4_program_test`), five known-bad inputs refused each for its own reason |
| Section presets | `.ns4y` and `.ns4n` onto one layer (patch-nav ticket 06): `docs/references.md`, "Section presets" | `stage_preset_test` |
| Versions | 3.04 .. 3.13, converted to 3.13: the legacy Amp Sim/EQ field (ns4p-import research 01 s4); Rev H's `vibDly` raw 0 read as 7 (decision 6, 3.09 only) | the amp rule from 3 264 RevK blocks (2 exceptions); the vibDly rule the user's |
| Layer | every SYNTH layer scene I enables, since ticket 19 (below); ticket 15 took the first and named the others as dropped. No layer: SYNTH silent, named | decision |
| Oscillator | `oscBank` 0 ANALOG, 3 WAVE, 1 FM-H, 2 FM-I to OSC TYPE; (cat, wave) to CAT / WAVE by the firmware's indices (`waves.h` firmwareCat / firmwareWave, `wave_bank.h`, `fm.h`), never by panel position. A wave the panel lacks (SUB OSC 1 and 2, SYNC 0, SHAPE SINE 6) loads the layer silent (LEVEL 0) and named (decision 2) | VERIFIED by name against nd-matrix-1's walk of the firmware's wave tree (`tests/golden/ns4p_import.tsv`, `stage_import_test`) |
| SAMPLES | the layer's sound by its name hash (MurmurHash2, big-endian chunks, seed 0, of the file's stem; `ns4::soundHash`) among `content/samples`; absent or unreadable: silent and named | the hash VERIFIED (ns4p-import ticket 02). None of the 99 RevK SAMPLES layers' sounds is in `content/samples` today, so this path is not run by the corpus |
| Lists | VIBRATO by [0, 1, 3, 2, 5, 4] (the firmware's Off, On, Delay, Wheel, After Touch, Pedal to the panel's OFF, ON, WHEEL, DLY, PEDAL, A.T.); every other list is in the firmware's order already (FILTER type, KBD TRK, VEL, the LFO's wave and destination, VOICE, LO / HI, UNISON, the arpeggiator's mode and direction) | VIBRATO VERIFIED by name (`stage_import_test`) |
| Knobs | each 0..127 byte as itself; OSC ENV AMT -60..60, VIBRATO AMOUNT 0..50, DLY TIME 1..30 to the panel's; the tunes, the amp envelope's VELOCITY, FILTER ON, the layer's LEVEL as their own parameters (below) | |
| Morphs | the wheel, aftertouch and pedal deltas of OSC CTRL, OSC ENV AMT, the LFO's RATE and AMOUNT, FREQ, RES, ENV AMT, the arpeggiator's RATE and RANGE and the layer's LEVEL, as depths of the control's travel | saved with the project and by STORE since patch-nav ticket 25 (`program_store_test`); a state from before opens with none |
| MORPH ASSIGN | WHEEL, A.T. or CTRLPED clicked, then a control turned: its end, `start\|end` on the display, the control's own place kept; the key again, EXIT, Escape or another page ends it. Back on the start, or a double-click: no Morph (manual pp. 38-39) | The Stage 4 holds the key or taps it twice: one click here. One source at a time, the screen's two texts: VERIFIED by run (OS v1.66, 2026-12-22); `start\|end` read from its code. MASTER LEVEL is not among the manual's destinations. During a STORE the keys do nothing: ASSUMED |
| A Morph's lamp | from 15 % of its light, the control on its set place, to all of it, as far from it as its sources together take it: how far the control stands now over that reach. Several sources: their sum, so two that cancel leave 15 %. Its hover text says the value set, each source's end and the value now | this project's, the user's choice of 2026-12-22. Its layer's sources, as the sound hears them; the LFO and the envelopes are not shown |
| Not ported, named | the arpeggiator's GATE mode (the arpeggiator off) and stored pattern (PATTERN off; a program stores pattern words, not one of the 28 presets), an OCTAVE SHIFT past +-2 (clamped) | the display's MENU screen lists them |
| Not read | the KB ZONE and split, the pitch stick and sustain enables, scene II, the PIANO and ORGAN sections. The layer's pan is read since ticket 19, its effects since ticket 21 | |

The fields the panel lacked, ticket 15 (no new DSP):

| Field | Parameter | Law | Status |
|---|---|---|---|
| `oscTuneCoarse`, `oscTuneFine` | `synth.osc.tune.coarse` -24..+24, `synth.osc.tune.fine` -50..+50 (host-only) | (coarse + fine / 100) semitones, at a note's start with OCTAVE SHIFT, both modes | the word VERIFIED run (nd-matrix-1 synth-knob-laws); where the DSP adds it ASSUMED |
| `ampEnvVel` | `synth.ampenv.vel` OFF, 1, 2, 3 (host-only) | `ampVelocityGain` (ticket 11) | VERIFIED words; a fresh panel takes the firmware default 0 (decision 5: a note at velocity 127 about 6 dB quieter than at the old fixed 3); a state saved before keeps 3 |
| `fltEnable` | `synth.filter.on` (host-only), on by default | off bypasses the filter, its envelope stepping | ASSUMED (nd-matrix-1's engine; the firmware's path not traced) |
| `layerLevelSyn*` | `synth.a.level`, opening at full (127) | (v / 127)^2 on the section's gain | the handler's word VERIFIED (nd-matrix-1 D87, against a linear fit); that the DSP multiplies by it ASSUMED |

## Stereo, ticket 17

The SYNTH section plays both of the firmware's lanes: lane x on the left, lane y on the right, at
unity. The user's decisions are in `.scratch/analog-port/issues/17-a-stereo-synth-section.md`.

| Part | What the code does | Status |
|---|---|---|
| Left and right | lane x is the left channel, lane y the right, both at unity | INFERRED (decision 1): the path from the voice record to the DAC (layer pan, mix, FX hand-over) is not traced |
| Lane y's words | P[-15], P[-14], P[-11], P[-10] and P[17] for the single-oscillator and WAVE stages (`osc_unison_tables.h`, `wave_unison_tables.h`, rows of 14 words); P[-15 + 4j], P[-14 + 4j] and P[17] for SUPER and MULTI (`unison_lane_y_tables.h`, levels 1..3). P[17] equals P[16] in every row, held by a `static_assert` | VERIFIED words: generated from synth-p-words.csv by `tools/ndm1_synth_osc_unison_py.py`, `ndm1_synth_wave_unison_py.py` and `ndm1_synth_unison_variants_py.py`. Each table check was seen failing on a mutated word |
| The mix | lane y is `mixLanes(w.y, o1y, o1x, o2y, o2x)` (`osc_unison.h`): lane x's mix with the lanes' roles swapped, times lane y's own scale. MISC 2 the same. WAVE and SUPER 2..4 run their own biquad states for lane y (`bqY`) on lane x's band row. SUPER 0, 1 and MULTI weight lane y's own voices by ownY and lane x's by crossY; MULTI takes lane y's own fade for both. FM takes lane 1 of the full `render<false>` | Held to nd-matrix-1's Python models (its Rust holds lane x only), each check calibrated by putting lane x's output in lane y's place. Single-oscillator stages: 0.05 .. 0.97 of their bound (`synth_osc_unison_test`). WAVE: at most 0.55 of its bound, SUPER 2..4: 2.4e-4 against 5e-4 (`synth_wave_test`). SUPER 0, 1 and MULTI: 2.9e-4 against 6e-4 (`synth_unison_test`). FM: word for word on both lanes (`synth_fm_test`). SHAPE SINE 2's lane y has its own bound, 4e-6 against lane x's 2e-6, see the UNISON table. The stage order of `unison_lane_y_tables.h` is held to `kStageWaves` by a `static_assert` |
| Sum order | SUPER 0, 1 and MULTI add lane y per voice in lane x's order (own, then cross). The firmware adds own and other first, so lane y rounds differently, inside the bound | Bit-equality with the left would matter only at level 0, where the right is a copy |
| UNISON 0 | no lane y, no second filter, no second decimator: the right channel copies the left | Decision 2. The copy drops MULTI's small level-0 lane difference in its fade region. `kPassageWordsHash` unchanged. `analog_section_test`: right equals left word for word, calibrated by a left-only step |
| UNISON 1..3 | on a stage that writes its own lane y (the oscillator's `process` returns true), lane y runs through `filterRight` on the shared coefficients; a silent one (no image, a wave the panel lacks) gives the voice's left as its right after the chain; the voice's amp on both lanes, a right sum and a second decimator (`downRight_`) | `analog_section_test`: the right channel equals each voice's lane y through the chain by hand, word for word. `panel_audio_test`: UNISON 3 on SUPER sets the channels apart, and fails with lane y skipped. The amp's one gain on both lanes is ASSUMED |
| Level changes | UNISON raised during a note: `filterRight` takes `filter`'s state, and the right decimator takes the left's history. The stages' own lane y states (`bqY` of WAVE and SUPER 2..4, the high pass's `x1y`, `y1y`) are not resynced: they resume from where they stopped. UNISON lowered: the right decimator's tail is dropped. At UNISON 0 with a panned step, the moment the right goes back to a copy follows the host's block cuts | ASSUMED harmless (a few F frames); the firmware runs both lanes always |
| Lane switch | the key's two low bits: 0x02 left only, 0x01 right only, 0x03 both, at unity. The arpeggiator's step pan sets it, lanes = 3 - min(pan, 2) (`arpLanes`, `AnalogSection::trigger`, `AnalogVoices::setLanes`) | VERIFIED (nd-matrix-1 arp-pan-lanes.md, D175). A panned step at UNISON 0 turns the right channel on: the left is copied, then switched. A key-off stroke plays on both lanes (ASSUMED). SAMPLES takes the same switch |
| Latency | the second decimator is a copy of the first, and `latencyF()` reads the first | unchanged |
| Cost | the bench worst case moved from SUB OSC 0 to SUPER 0, LP M, UNISON 3 | see the ticket's Built section for the medians |
| Not done | the layer's pan and the layer's place in the rack's stereo image | the law against the voice record is not measured |

## Several sections, ticket 19

SYNTH plays three layers, A, B and C, as the Stage 4 does: each its own `AnalogSection` with its own
settings, envelopes, LFO, vibrato, voice mode, glide, octave, KB HOLD and arpeggiator, all sharing one
pool of 48 voices (`source/synth/synth_layers.h`, `voice_pool.h`). The user's decisions are in
`.scratch/analog-port/issues/19-several-synth-sections.md`.

| Part | What the code does | Status |
|---|---|---|
| One pool | 48 slots for the three layers; each layer of a key takes its own slot; idle slots first, in order 0..47, never idle again after first use; then every slot scored and the lowest stolen (a kill, the new key's word after it) | VERIFIED by the ARM harness: `tools/ndm1_voice_pool_oracle.py` writes `tests/golden/synth_voice_pool_oracle.h`, 14 scenarios, 87 steals; `synth_voice_pool_test` holds `VoicePool` to it word for word (before and after lists, scores, on and kill words), seen failing on two swapped levels (7 off) |
| The score | `A = max(60000 - age, 0) * 1/600` in the firmware's float, `s = (100 - A) L + 256 A`, x4 key down, x2 pedal, x8 a layer's lowest or highest note among voices with L > 1, the n-voices-per-note factor; the sort is libstdc++'s introsort (0xC01DD3B4), ties included | VERIFIED words (the harness). The clock is the arpeggiator's 24 kHz counter (0x80001DC0), so the age ramp is 2.5 s and not the 60 s the ticket's research note read from 1 ms ticks |
| Level byte L | round(127 x the voice's amp envelope level), clamped 0..127 | ASSUMED (the user's approval of 2026-12-03). Seen since in scratch runs of PNO core 2 (DM 0xC1DDC, 2026-12-16; `tools/ns4_decay_oracle.py` prints its value at the end of the key): the amp level at about that scale, rewritten every few passes, its sign bit set while the attack runs. The ARM reads a negative byte as 127 (the pool oracle's `lvlneg`). Not ported |
| A silent voice under a held key | keeps its slot: no slot goes idle again. Its L is 0 (read in the run above), so it goes first when a key needs a slot, key down or not | VERIFIED by the pool oracle's `lvl1` (a held voice at L 0 is the first stolen). By the score above it is 0 once 2.5 s old |
| Not ported | the `FLT_MAX` rule for a voice starting (group +0x3C): the harness scored a voice started for the same key normally (819200), so the rule is left out; the x0.5 and x8 flags (+0x40, +0x41, keystate+8); the 240-unit level cache is ported | the flags' setters are not traced (arp, KB HOLD, MONO, LEGATO?) |
| A stolen voice | its amp level runs to 0 by `y' = 0.961 y - 0.0005` a pass (5.07 ms from 1), at its own pitch; the new voice starts on the pass after, or never if its key is up by then | VERIFIED by a run of the ORG core 2 image (2026-12-16): `tools/ns4_steal_oracle.py` writes `tests/golden/synth_steal_oracle.h`, `analog_section_test` holds the words. Until then it stopped at once. ASSUMED: the same in SAMPLES, whose DSP is not traced; a lane on the Wave 2's amp envelope leaves it. Open: a new key up during the fade makes the DSP release the old voice from there, where the plugin ends its fade; the same record runs for any on-word on a sounding slot, so a MONO retrigger may fade first too (what the ARM sends for one is not traced; the plugin restarts from the level, the user's choice) |
| Local voices | a section keeps 96 voices of its own, 48 of them for the stolen ones still fading, and takes its first idle one, so a layer's voices pack into its first groups of eight; the pool's slot names which | engine-only bookkeeping, no sound of its own |
| A second note-on | of a key held in poly does nothing | VERIFIED (the harness). It moved `kPassageWordsHash` (below) |
| SAMPLES | its voices take slots of the same pool of 48 | ASSUMED: the research saw a list of 56 (`0xC01DD798`), never called on the ANALOG path |
| LEVEL | (v / 127)^2 per layer, as ticket 15 had for A | the handler's word VERIFIED (nd-matrix-1 D87); that the DSP multiplies the layer by it ASSUMED |
| PAN | L = (1 - x)(3 + x) / 3, R = (1 + x)(3 - x) / 3, x = v / 60, v the layer's -60..60 (`synth.<l>.pan`, the fader's middle 0); on the layer's sum after its voices | the law VERIFIED words (fit on 120 values, max error 5.9e-8); where it applies INFERRED. Pan 0 is exactly 1 on both sides: one layer at the defaults renders as before, word for word |
| Mixed modes | the section's latency is the most of its layers' (`SynthLayers::latencyF`): a SAMPLES layer beside an ANALOG one sounds 16.5 F frames (0.4 ms) early | ASSUMED harmless. Gone with ticket 21: each layer enters its own rack layer and declares its own latency |
| Panel | the SYNTH controls edit the layer SYNTH FOCUS chooses (`synth.focus`, A B C): part `synth.filter.freq` moves `synth.<l>.filter.freq` (`panel::focusedId`, `layeredId`). A, B and C ON and LEVEL are the panel's faders and buttons. KB ZONE and the effects stay the section's (the effects are per layer since ticket 21, below) | the user's decision 2. A press of a layer's button (under its fader) sets SYNTH FOCUS; holding it 0.5 s flips that layer's ON (`RackGesture`'s `layerFocus`, `hold`): the Stage 4 selects with a press and turns off with a hold (manual p. 27, quoted second-hand, not read here); the hold that turns a layer on is the user's choice for a mouse (2026-12-12). With SYNTH off the press turns SYNTH on with that layer alone (SYNTH ON, below). The SYNTH display names the focused layer |
| SECTION | `synth.filter.group`, `synth.lfo.group`, `synth.arp.group`, the Stage 4's GROUP (manual pp. 32, 34, 35; patch-nav ticket 18), off by default: put on, the focused layer's values and Morphs go to the two others, and an edit of any layer reaches the three; put off, only the flag changes | VERIFIED (OS v1.66 run, 2026-12-15), the list of what each shares with it. Grouped LFOs of one WAVEFORM, RATE and MST CLK hold one phase (manual p. 34), layer A's: ASSUMED. Layers a program stores apart under a GROUP play as stored |
| SYNTH ON | `synth.section.on` (PIANO ON: `piano.section.on`), on by default: off, no key starts; keys held sound on to their key-up, and KB HOLD's notes on; the layers keep their ON, their lamps dark. A layer's button pressed while it is off turns it on with that layer alone | VERIFIED (OS v1.66 run, 2026-12-16; docs/references.md, "PIANO ON and SYNTH ON"). On by default is this project's: the firmware's SYNTH is off |
| Keys | a note-on reaches each layer whose ON is lit, through its KB HOLD and arpeggiator; a note-off reaches every layer; the pedal every layer. ON put out stops the layer's new keys alone: what a key down, the pedal, KB HOLD or the arpeggiator holds goes on until it lets go. The arpeggiators step together, a tick at a time, layer A first on a shared sample | the routing by ON is the firmware's mask, and what ON put out does its zone byte's, which sends the DSPs nothing (VERIFIED, ARM run, `tools/ndm1_held_keys_oracle.py`, the layer and the section put out; `performance_test`; manual p. 36) |
| Effects | B and C go through the SYNTH chain with A | the user's decision 3; their own chains are ticket 21 (below) |
| Saved states | `synth.<l>.*` replaced `synth.*`; a state from before (version under 3) opens SYNTH on its defaults; each layer's sample is saved by name (`sample.a`, `sample.b`, `sample.c`) | the user's decision 2: no migration |
| Import | SYNTH ON, and every layer scene I enables, each with its settings, LEVEL, PAN and Morphs, its sample loaded and its ON lit, in a section off too; a layer off keeps its sample. With no layer lit, layer A is | decision 4 (nd-matrix-1 engine-routing.md). KB ZONE not read |

`kPassageWordsHash` moved with this ticket: the passage reaches 48 voices and steals, and a second
note-on of a held key is now ignored. It is rebaked, with the reason in `analog_section_test`. Pan 0
itself moves no word.

Checks: `analog_section_test` holds two and three layers, rendered together, to each layer rendered
alone (0 of 7200 words off; with layer B's pan left out, 7200 off). It also holds the pan words and
17 keys on three layers holding 48 voices. `stage_import_test` holds 27 two-layer and 43
three-layer RevK programs, played together through the plugin, to the sum of each layer played alone:
the worst is 6.9e-7 of the peak, and it fails at 303 times the peak when a layer's note-on releases
layer A. `panel_audio_test` shows B's and C's ON adding their sound, and their FREQ moving it through
SYNTH FOCUS. It fails with every layer read from A's parameters, or with B's and C's ON skipped.

Cost, `analog_section_test`, workers 0, the median of five alternating runs:

| Case | Before (master 9965d67) | After |
|---|---|---|
| One section, worst (LP M, SUPER 0) | 15.77 % (46 voices) | 15.94 % (48 voices) |
| Three sections x 16 voices, worst | 16.65 % (three independent sections) | 16.61 % (three layers, one pool) |

Both are inside the 19 % budget. The pool holds at most 48 voices across the layers, so three full
layers is the 48-voice case.

## DRIVE, ticket 20

The filter's DRIVE 0..3 is not inside the filter. On ORG core 2 it is a per-voice block after the
filter stage: a gain, a 1025-point lookup-table waveshaper and a second gain (pc `0x127CE7`, 16
copies). `source/synth/drive.h` ports it in the core's 40-bit arithmetic (`source/synth/sharc40.h`).
Research, runs and the user's decisions are in `.scratch/analog-port/issues/20-filter-drive.md`.

| Part | What the code does | Status |
|---|---|---|
| The block | `y = st(bus + fmul(lerp(T, FIX31_sat(fmul(x, fmul(w42, fmul(f16, V))))), fmul(fmul(f18, A), w44)))`: 40-bit products and sums rounded to nearest even, FIX to nearest even and saturating, index bits 22..31, fraction the low 22 bits, the store truncated | VERIFIED: `tools/ndm1_synth_drive_oracle.py` runs the firmware in nd-matrix-1's `sharc-org` and writes `tests/golden/synth_drive_oracle.h`. `synth_drive_test` holds the block to it, 1536 of 1536 words, 529 of them in Q31 saturation. With w42 and w44 swapped it fails 1405 words; with a rounded store in place of the truncation, 742 |
| Eight lanes | `drive<N>` runs the block on the voices' AVX2 lanes, each lane the one-lane words; its rounding is the scalar's, ties included | `synth_drive_test`: 0 of 768 words off one lane; 0 of 412000 roundings off the scalar's, 12000 of them ties; 0 of 824000 four-lane products and sums off, ties and powers of two included; the voices' gains 0 of 1536 off |
| The records | the ARM's {curve flag, gain_in w42, gain_out w44} for the type and DRIVE, read from the CODE image (`source/synth/drive_tables.h`, generated): normal types `0xC02F7290`, ladder `0xC02F72C0` | VERIFIED: listing, image, and a run of the commit `0xC01BD680` whose sent words `synth_drive_test` compares |
| FILTER ON off | the firmware's type 6 (the null stage): DRIVE 0's record at any DRIVE, f16 = f18 = 1 | VERIFIED: the record (run 4); that kFltEnable 0 gives type 6 (nd-matrix-1 synth-filter-type-map.md); both again in each kMode value by a run of the ARM on 2026-12-17, whose script was not kept |
| The curves | flag 0: the identity {-1, 0, 1}, here the line i / 512 read as the others are (the same words); flag 1: `0xB02E8`, or the ladder's `0xC06DF` | VERIFIED (listing, dump, oracle) |
| Latching | each voice's curve is latched at its note's first pass, from the flag then; the gains are read live every pass | VERIFIED (run, item 6): the firmware latches at slot init; here the first pass after the note-on, with the same settings (a render does not change them). `analog_section_test`: DRIVE moved mid-note, 0 words off; with the curve read live, the check fails |
| V | the amp envelope's level times the velocity gain, now before the shaper: the amp moved from after the filter into the block | VERIFIED that V is the amp and the velocity (run 3). V's own word is ASSUMED: the voices form it as the float product, where the firmware's writer (pc `0x127599`) takes two 40-bit products of its own words |
| A | 1.0 | VERIFIED 0 before the key and 1.0 after; a key-zone crossfade gain by the listing, INFERRED, never run at another value |
| Broadcast | V and A are broadcast loads: lane y uses lane x's | VERIFIED, 768 of 768 y words |
| Both lanes | at UNISON 1..3 lane y goes through the block with lane x's gains; at UNISON 0 the right channel stays the copy of the left, after the block | `analog_section_test`: UNISON 1..3 right channel and UNISON 0 copy, word for word |
| Ladder f16 | 1 + row3(p) q, row3 at `0xC08E3 + 0x183` interpolated (1 - fr) lo + fr hi on the coefficients' position word, q = resonance position / 128, in 40-bit, stored; on every ladder voice, DRIVE 0 included | the words VERIFIED: 0 of 792 off the oracle (row 4 in place of row 3: 330 off). The interpolation order INFERRED (three orders give the oracle's words). The 0.992 clamp of p ASSUMED (nd-matrix-1's; the oracle's p ran to 0.99) |
| Ladder f18 | `DM(0xB0E11 + resonance index)` | VERIFIED at whole indices; at a fractional resonance position the index is its floor, ASSUMED |
| This call or the next | the ladder's f16 / f18 apply to the call that formed them | ASSUMED, as the ladder's coefficients already are (one call of lag not modelled) |
| Other types | f16 = f18 = 1.0 | VERIFIED (listing) |
| DC | the asymmetric curve's DC is kept: nothing removes it | VERIFIED in ORG core 2 (run 5); ASSUMED after the core's output |
| w42 != w43 | not handled: one gain_in per record | the ARM always sends equal pairs (VERIFIED); the unequal case never runs |
| SAMPLES | the same block on a SAMPLES voice's filtered sample, V its amp times its velocity gain; the ladder's f16 at the cutoff index before the octave that the filter at F takes (with FREQ high and RES up the two are up to 3.7 dB apart) | VERIFIED by run of PNO core 2 on a SAMPLES voice (`tools/ns4_samples_drive_oracle.py`): LP24 and the ladder at DRIVE 0..3 and FILTER ON off, 6408 of 6408 bus words are the block's, V up to 1.0, DRIVE 1..3 read into the curves' ends; f16 is the index's. `synth_drive_test` holds 576 of the words. The ARM sends the same records in both kMode values (the run above) |
| SAMPLES, the rate | the block runs at F, as the section does in SAMPLES; the firmware's at 2F | a departure, open: what a curve makes past F / 2 folds at F. All the folded products under the fundamental, computed for a sine at V x 1, at F and at 2F: DRIVE 1 -43 and -126 dB at 3 kHz, -28 and -91 at 5; DRIVE 3 -19 and -42 at 3 kHz, -13 and -29 at 5; at V x 0.4, DRIVE 3 -33 and -60 at 3 kHz. At 1 kHz DRIVE 3 folds at -42 dB, the ladder's at -35, DRIVE 1 under -100. DRIVE 2 and the ladder's 0 to 2 not computed |
| Panel | `synth.<l>.filter.drive`, 0..3 per layer, the third dial under the display while FILTER TYPE is lit (the slot `emit_layout.py` already held), shown on the display | the user's layout, no new opening |
| Import | the program's `fltDrive` into the layer's DRIVE | the field VERIFIED (ticket 15's decoder) |

`kPassageWordsHash` moved with this ticket. The passage plays LP24 at DRIVE 0: the identity curve,
but now with the amp level before it as V, the Q31 clip and the truncating store. The reason is in
`analog_section_test`.

Checks: `synth_drive_test` (above). `analog_section_test` holds every filter type at DRIVE 1..3
through the section to the stages by hand, word for word, and fails one DRIVE lower. Its ten-voice,
UNISON, stereo and glide checks now run through the block. `panel_audio_test`: each DRIVE step moves
the sound past a tenth of the note's peak, and the check fails with `driveBlock` skipped.
`rack_gesture_test`: FILTER TYPE's third dial moves DRIVE.

Cost. The block as first ported ran over the budget (LP M 24 % on a loaded machine). The
follow-up brought it back under without moving a word: every check above still reads 0 off, and
`kPassageWordsHash` is unchanged. What changed:

- `sharc40.h`: the four-lane rounding is round-to-odd plus one add (bit-identical: 53 >= 32 + 2),
  the product one FMA against the grid of the rounded product, and Kept forms that skip the
  flush where the values are provably 0 or far above the normals (`synth_drive_test` holds the
  tables to those bounds);
- `drive.h`: the in gain carries the 2^31 of the FIX, the FIX drops its lower clamp (the
  conversion's own out-of-range word is the saturated one), the steps are held x 2^-22 so the
  fraction is read as its word, an identity-curve path skips the table when every lane is on the
  line (t0 + fr d is q 2^-31 exactly there), and both channels run in one call;
- `filter.h`, `analog_voice.h`: the ladder's coefficients rebuild on eight lanes at once
  (`setLadderLanes`, held word for word to `FilterCoefs::make` and `set` by `synth_filters_test`,
  NaN, infinities and both clips included); its f16 reads row 3's points from the lanes.

Measured on a scratch profile of the bench's worst configuration (SUPER 0, UNISON 3, the bench's
envelopes and LFO), workers 0, pinned, median of five, base 70e411c, ticket 20 as first committed
(183b3e7) and after, run back to back:

| Type | Base: one section / three layers | 183b3e7 | After |
|---|---|---|---|
| LP12 | 13.86 / 15.07 % | 18.72 / 19.44 % | 15.90 / 16.63 % |
| LP24 | 14.17 / 15.21 % | 19.10 / 19.81 % | 16.15 / 16.97 % |
| LP M | 16.09 / 16.72 % | 22.98 / 23.39 % | 16.56 / 16.97 % |
| LP+HP | 15.09 / 16.03 % | 19.90 / 20.64 % | 16.88 / 17.64 % |
| BP | 14.04 / 15.10 % | 19.05 / 19.83 % | 16.17 / 16.93 % |
| HP | 13.91 / 14.95 % | 19.05 / 19.67 % | 16.11 / 16.85 % |

Under the 19 % budget: the worst case is LP+HP, 16.88 % one section and 17.64 % three layers.
The block still costs 0.5 to 2 points a case. `analog_section_test`'s own bench agrees, but the
machine was loaded during these runs and its worst-of-36 median swung by 3 points from run to
run (base 16.5 to 18.1 %), so the profile is the figure to trust.

## UNISON on PURE and noise, ticket 16

PURE 0..5 play their firmware stages at every UNISON level, OFF included, in the two-lane form of
ticket 12; PURE 6, MISC 0 and MISC 1 play theirs on one generator stream per synth core, shared by
every layer's voices on it. The research,
the oracle runs and the user's decisions are in
`.scratch/analog-port/issues/16-unison-on-pure-and-noise-via-the-oracle.md`.

| Part | What the code does | Status |
|---|---|---|
| Sine 0x120CD0 | `sinePoly(2 signedPhase(t + 1/4))`, times its fade from the pitch word f (`pure.h` pureSineRaw / pureSineScale) | VERIFIED: `tools/ndm1_synth_pure_oracle.py` runs the Stage 4 firmware (nd-matrix-1's `sharc-org`, ORG core 2, OS 1.66) on levels 0..3, 12 trials each, checks nd-matrix-1's 40-bit models give every word (2304 of 2304, 1152 of 1152 phases; the lanes' words swapped 826 of 2304, exit 1) and writes `tests/golden/synth_pure_oracle.h`. `synth_pure_oracle_test` holds the port to it: 7.9e-7 worst, 0.39 of 2e-6 an oscillator |
| Triangle 0x121183 | a parabolic helper run twice half a cycle apart (k1 = 4/3 x 2 f), window and fade from the pitch word f, not f x ratio (`pureTriangleRaw`) | as the sine: 8.3e-7, 0.24 of 2e-6. `synth_osc_unison_test`: the window and fade taken from f r1 miss by 122970 times the bound |
| Saw 0x1215FB | the windowed saw at the oscillator's own increment (`pureSawRaw`) | as the sine: 6.0e-7, 0.02 of 2e-5 |
| Pulse 0x121B99 | `fade(2 own) (saw(t) - saw(t - w))`, w = W 2^-31 cycles (`purePulseRaw`) | as the sine: PURE 3, 4, 5 at 1.0e-5, 2.4e-6, 1.4e-5; 0.28, 0.06, 0.38 of 2e-5 |
| The pulse width W | the engine's OSC CTRL law `b - 0.9 b k` (`pulseWidth`, b = 0.5, 0.33, 0.10), not the firmware's fixed word per type | the user's decision 5: a deliberate departure. At OSC CTRL 0 the law gives the firmware's width on PURE 3 and 5 exactly and 0.33 against 0.3333 on PURE 4; at the plugin's default 0.5 it gives 0.275, 0.1815, 0.055 (`synth_pure_oracle_test` prints it). VERIFIED (computed) |
| Bounds | 2e-6 an oscillator for the sine and triangle, 2e-5 for the saw and pulses | the saw and pulse windows' slope is 1 / dt: at dt 0.01 near the wrap, the float phase's ulp (6e-8) times it reaches 1.1e-5. VERIFIED (scratch probe); the firmware's Q32 phase has no such rounding |
| Level 0 | the one-lane form of the same cores (`oneLane`), lane y mirrored | level 0's words move for every PURE wave on purpose (the user's decision 1): the engine waves (`engine_waves.h`) are retired, with their `synth_engine_test` checks. The Rust golden `synth_engine_rust.h` keeps its kEngine* rows, unread (regenerating it needs cargo) |
| Levels | PURE 3, 4, 5 at 0.175, 0.2, 0.25 (`pulseLevel`, the level table above) | the user's decision 2 |
| The noise streams | three generators for the instrument (`NoiseStreams`, `misc.h`), one a synth core, shared by every synth section (`SynthLayers` holds them; a section alone its own), never reset at note-on | one stream per core shared by the layers VERIFIED (the layer trace: A, B, C holding C4 E4 G4, 350 links, 0 breaks; a stream per layer or per voice breaks 351 of 351). The never-reset chain VERIFIED (ticket 16's runs). The instrument's prepare standing for the hardware's boot ASSUMED: the hardware's stream position depends on everything played since boot, and the core's other users (two non-ANALOG routines, a bank stage, INFERRED) are not modelled |
| Cores and seeds | a voice's core is its slot / 16: slots 0..15 PNO core 2 from lane x 5, lane y 6; 16..31 ORG core 1 from 1, 2; 32..47 ORG core 2 from 3, 4 (`misc_words::kNoiseBoot`) | the slot table VERIFIED (ticket 19, listing). The pool's slots are the ARM's (VERIFIED, ticket 19's harness: idle slots first in order 0..47, one index space for the layers). Seeds: PNO core 2's and ORG core 2's VERIFIED (first call read); ORG core 1's are the image's words, that boot keeps them ASSUMED (the core does not run in sharc-org) |
| Slot order | each render, the live voices of every layer, on each core in slot order, take consecutive blocks of `steps` words a call (4 for PURE 6 and MISC 1, 8 for MISC 0, by their own layer's wave), each jumping past its core's other voices' after its call (`NoiseStreams::begin` and `of`, LCG jump-ahead `noiseJump`); the streams move past the render's calls at the next render | the steps VERIFIED (runs and listing); the interleaving by slot across layers VERIFIED (the trace's records 0..8 hold A, B, C, A, ..). That a core's record is slot % 16 INFERRED. A voice live at a render's start steps for the whole render, ASSUMED (a voice falling silent leaves the stream at its next call on the hardware) |
| A render's calls | the streams move past the most calls any section rendered in the render | ASSUMED: the layers render the same calls in the usual case (same decimator state); a layer whose decimator was cleared (MODE switched) renders a few more calls in one render, and the streams follow the most |
| Threads | every voice's words are set before the groups run | `analog_section_test`: the noise waves on 3 worker threads against none, 0 frames off, a lone section and three layers; a note or a velocity nudged fails it, and so do the words handed out inside the worker jobs, in the order the threads take the groups (lone section 3778 frames off, three layers 296) |
| The stages' generator words | the oracle's words after each call | `synth_pure_oracle_test`: 0 of 96 off for each of PURE 6, MISC 0, MISC 1; outputs within 0.05, 0.01, 0.58 of their bounds; the lanes' generator words swapped fail it |

Checks besides those above: `synth_osc_unison_test` holds the nine stages' two-lane forms to the
Python models on the level and stress words (the tool's STAGES extended); `analog_section_test`
holds the noise voices to the stream by hand (restarted at the boot words, they fail) and every
listed stage to its level words; since the layer trace it also holds twenty voices of a lone
section to the cores' streams (one stream at 3 / 4, or slots 16..19 left on PNO core 2's, fail it),
`NoiseStreams` to the trace's own words, 72 of 72 on PNO core 2 and ORG core 2 (MISC 0 stepped as
PURE 6 fails it, and so do the old seeds 3 / 4 on PNO core 2, 36 off), and three layers of twelve
keys each, slots 0..35, to each layer by hand on the shared words (a stream per layer fails it:
the section with `share` not taking the streams gives 3000 of 3000 frames off); `panel_audio_test`: UNISON 3 moves PURE 0..6 and MISC 0, 1 (at
least 0.0044 and 0.0070), and fails with the PURE and noise wiring skipped (0 and 0).

`kPassageWordsHash` is unchanged: the passage plays SUPER only. The streams by core move level 0's
noise words again (the first voices draw PNO core 2's 5 / 6, not 3 / 4); nd-matrix-1's goldens
(`synth_engine_test`, `synth_pure_oracle_test`) keep ORG core 2's 3 / 4, the core they ran on.

Bench, on the scratch profile of ticket 20 (one section of 48 voices and three layers x 16, workers
0, pinned, median of seven, base 674627e and after run back to back):

| Wave, UNISON 3 | Base: one section / three layers | After |
|---|---|---|
| SUPER 0, LP M | 16.88 / 17.36 % | 17.07 / 17.51 % |
| SUPER 0, LP+HP | 17.27 / 17.97 % | 16.90 / 17.62 % |
| PURE 0 | 11.71 / 11.66 % | 12.29 / 12.69 % |
| PURE 1 | 8.55 / 8.96 % | 13.49 / 13.90 % |
| PURE 2 | 8.68 / 9.12 % | 12.54 / 12.96 % |
| PURE 3 | 9.10 / 9.58 % | 13.95 / 14.37 % |
| PURE 6 | 8.45 / 8.90 % | 11.25 / 11.69 % |
| MISC 0 | 9.23 / 9.69 % | 12.85 / 13.22 % |
| MISC 1 | 8.62 / 9.04 % | 11.29 / 11.69 % |

PURE and noise rows on LP M; the base plays them on one lane at UNISON 3. The worst case stays
SUPER 0, under the 19 % budget.

The streams by core (2026-12-04, same profile, base a80a6bf / after, one section / three layers):
SUPER 0 LP+HP 17.53 / 17.33 and 18.18 / 18.27 %, the worst; PURE 6 11.67 / 11.58 and 12.12 /
12.10 %; MISC 0 14.92 / 13.70 and 15.15 / 14.41 %; MISC 1 11.67 / 11.72 and 12.23 / 12.08 %. Within
the machine's run-to-run spread, under 19 %.

## The pedal and the pitch stick, ticket 23

| Part | What the code does | Status |
|---|---|---|
| SUSTPED | `synth.<l>.pedal.sustped`, `piano.<l>.pedal.sustped`, on by default: CC 64 holds the layer's notes only while it is on | a switch a layer, its default and its place in a program (`synthA.sustainEnable`, `pianoA.sustainEnable`) VERIFIED (nd-matrix-1 synth-sustped.md, the edit table); that switching it off under the pedal lets the notes go, ASSUMED (the ARM's reader is not traced) |
| PSTICK | `synth.<l>.pedal.pstick` (on), `piano.<l>.pedal.pstick` (off): the MIDI pitch wheel bends the layer, PIANO by 2 semitones, SYNTH by `synth.<l>.pedal.range` | the switches, their defaults and the range's list (1, 2, 3, 4, 5, 7, 10, 12, +2/-12, +2/-24 semitones, 2 by default) VERIFIED (manual pp. 23 and 28, the edit table, nd-matrix-1 pstick.rs); linear in semitones, unsmoothed, on every sounding voice at once ASSUMED (the firmware's path from the stick is not traced) |
| TRANSPOSE | `transp.on`, `transp.value` -6 .. +6, every layer's; KB ZONE tests the key played, then the note moves, ahead of KB HOLD, the arpeggiator, OCTAVE and the piano's string resonance. A held note stays as it began and its key-up ends it; a second key come to the same note starts nothing, and the first of the two up ends it. A state of version under 10 opens with it off: it held the switch while nothing read it | VERIFIED: ARM run (`tools/ndm1_transpose_oracle.py`, `tests/golden/transpose_arm.h`); a note out of 0..127 not played, ASSUMED |
| Saved states | one of version under 9 opens with every SUSTPED on and PSTICK on its defaults: it held them while nothing read them | its pedal acts as it did; its pitch bend, unread until now, bends SYNTH |

## Effects per layer, ticket 21

Each SYNTH layer has its own effects chain, as the Stage 4 has (one FX part per layer, VERIFIED:
nd-matrix-1 fx-contexts.md and the programs' three `synth?Fx` blocks). The rack has five layers,
PIANO A and B, SYNTH A, B and C (`fx::Rack::kLayers`); `SynthLayers::render` writes each layer into its own.
The topology, GROUP, GLOBAL and FX FOCUS are in `docs/effects-spec.md`, "What the plugin builds".

| Part | What the code does | Status |
|---|---|---|
| Routing | layer A, B, C into rack layers 1, 2, 3, each at F with its own declared latency (`feedAtF(1 + l, true, latencyF())`) | layer A alone renders word for word as the summed chain of master a80a6bf, SAMPLES and ANALOG, every unit on (`panel_audio_test`); seen failing with A routed into B's chain |
| Parameters | `synth.a.mod1.on` .. `synth.c.reverb.color`: each FX block's parameters once per layer. The panel's FX knobs edit `synth.<SYNTH FX FOCUS>.*` while FX FOCUS is SYNTH (`panel::focusedId`) | the user's decision 2 |
| SYNTH FX FOCUS | `synth.fx.focus` A, B, C, host parameter only; a SYNTH layer button press sets it, SYNTH FOCUS, and FX FOCUS to SYNTH (`RackGesture`'s `layerFocus`) | VERIFIED behaviour (the manual) |
| GROUP | `synth.fx.group`, off in a new instance (the user's choice of 2026-12-16; the Stage 4's is on): under it an edit of one SYNTH layer's effect writes the other two; GROUP put on copies the focused layer's | VERIFIED behaviour; written as parameter edits on the editing thread (ASSUMED for host automation) |
| An OFF layer | its chain runs until its input and output have stayed under 1e-6 for 122 876 F frames, then is skipped | ASSUMED threshold; the tail plays out word for word (`fx_rate_match_test`) |
| Import | every field of `synthAFx`, `synthBFx`, `synthCFx` with its Morphs, GROUP, the GLOBAL flags and `synth.fxLayerFocusSyn` | the type numbering VERIFIED by name against the OS image's lists, 1115 of 1115 played layers (`tests/golden/ns4p_import_fx.tsv`); seen failing with MOD 1's value taken as the panel index |
| Saved states | the SYNTH FX ids moved under `synth.<l>.`; a state of version under 4 opens SYNTH's effects, GLOBAL and SYNTH FX FOCUS on their defaults, and GROUP on, as it sounded | the user's decision: no migration |
