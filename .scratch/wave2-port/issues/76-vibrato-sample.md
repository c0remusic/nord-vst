# 76 Sample vibrato and loop fluctuation (0xC8..0xE7): gate, words, where the values come from

Type: research
Status: resolved
Blocked by: none

## Question

The last "needs the oracle" row of inventory 24 that sits on the sample voice, beside the sample
filter of tickets 73 to 75: the 32 ids `SmpVib*` (25) and `SmpLoopFluct*` (7), `0xC8..0xE7`, all
0..127 with default 0, none on the panel. What makes the ARM post them, which voice-core words
do they reach, and where do their values come from, given that no control sets them?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.71 (2026-12-12, listing + run).

- **The gate (listing `0xC00B86D0..0xC00B86E8`, `0xC00B90B8..0xC00B9514`).** The ARM's block
  for these ids runs only in banks 3 and 4 (the sample banks: `kOscBank - 3 <= 1`) and only while
  `SmpVibState` (`0xC9`) is non-zero. Otherwise it posts message `0x32` with 0 and stops.
  When it runs, it posts `0x32` with `0x10000` and `0x44` with `0x7F0000`, then one message per
  id, each value shifted left 16:

  | id | message |
  |---|---|
  | `0xCA..0xCD` | `0x3C..0x3F` (pitch: enable, C2, C4, C7) |
  | `0xCE` | `0x36` (pitch invert) |
  | `0xCF..0xD2` | `0x38..0x3B` (amp: enable, C2, C4, C7) |
  | `0xD3..0xD6` | `0x40..0x43` (filter: enable, ratio C2, C4, C7) |
  | `0xD8` | `0x37` (polyphony) |
  | `0xD9` | `0x45` (filter LFO shape) |
  | `0xDA..0xDF` | `0x46..0x4B` (resonator) |
  | `0xE1..0xE5` | `0x4C..0x50` (loop fluctuation: enable, rate, pitch, amp, res amounts) |

  Not posted by the block: `0xC8` (`RateUsage_EOL`), `0xD7` (rate), `0xE0` (`FluctAmt`), `0xE6`,
  `0xE7`.
- **The rate (listing `0xC00B8738..0xC00B87AC`, `0xC00B9588..0xC00B95B8`).** Message `0x33`, the
  vibrato rate, normally carries the panel's `kVibratoRate` (`0x88`, 0..60). In bank 3 or 4 with
  `SmpVibState` and `SmpVibRate` (`0xD7`) both non-zero it carries `20 + 40 (rate - 1) / 126`
  instead: the sample's rate overrides the panel's.
- **The words (run, `tools/wave2/w2_smpvib_words.py`, bank 4, values 0, 1, 64, 127, 0).**
  - Without `SmpVibState`, every id from `0xC9` to `0xDF` writes the same four words
    (`DM(0xC1B32)` = `0x02000000`, `DM(0xC1B33)`, `DM(0xC20BC)`, `DM(0xC20C0)` = 0): the off path.
    `0xC8` and `0xE0..0xE7` write nothing. `SmpVibState` = 1 also writes `0x0002000A` to the
    129 words `DM(0xE2F02..0xE2F82)`.
  - With `SmpVibState` = 1 first: the pitch, amp and filter ids (`0xCA..0xD6`) rewrite a
    129-word table `DM(0xC3864..0xC38E4)`, one word per MIDI note. It is zero except with
    `FltModEnable` = 1 (`0xFFDF0000` at note 0, falling to `0xBD830000` at note 112, the last word
    `0x7B820000`). `0xD8` writes `DM(0xC20C0)` = `v << 23`, and `0xD9` writes the four words
    `DM(0xC20C1..C4)` as one-hot 1.0 floats (1 sets the second, 0 the third, 64 and 127 none).
    The resonator and loop fluctuation ids write nothing in this run.
- **Where the values come from (corpus, `tools/wave2/nsmp_sty.py`).** *Refuted by ticket 77 for
  `.nsmp3`: `sty` 7 holds per-sample defaults, no triplet; the source of the ids stays open.* No panel control or CC
  sets these ids. Every `.nsmp3` and `.nsmp4` of `content/samples` (816 files) carries a `sty`
  section, and the Wave 2 ARM lists `sty` versions 5..11 among the sections it accepts
  (`0xC0009B90..0xC0009BC0`, beside `hdr`, `map`, `stk`, `cat`, `meta`). The 233 `.nsmp3` hold
  `sty` version 7, 24 bytes, in 86 distinct contents. The 583 `.nsmp4` hold version 17, 92 or 108
  bytes, and lay out several byte triplets with matching distributions: bytes 14..16, 18..20,
  22..24, 79..81, 82..84, 85..87. Three key points per amount is what `C2 / C4 / C7` names. So the
  inference: **a sample carries its own vibrato settings in `sty`, and the ARM loads them into
  these ids with the sample.** INFERRED. The `sty` parser is not found, and no byte is mapped
  to an id.
- **The display.** One four-value display list reads "Normal", "Skip Attack", "Raw",
  "Raw + Skip Atk" (`0xC00FF024..0xC00FF050`). So the panel's SKIP ATK / RAW SAMP pair has a
  "Raw" state, presumably the one that ignores the sample's own settings. Which parameter it
  sets is not read.

## Not done

- **The `sty` parser and its map to the ids** (ticket 77: parsed into the sample record, not the ids). The emulated sample flash is blank (ticket 73), so
  loading a sample in the oracle needs a flash model or a direct call to the parser.
- **The DSP side.** Which routine reads `DM(0xC3864..)`, `DM(0xC20BC..C4)` and the messages
  `0x32..0x50`, and what the vibrato, resonator and loop fluctuation do to a voice. That is a port
  of its own, with the oracle fed as in ticket 74.
- Why the resonator and loop fluctuation ids write nothing even with `SmpVibState` on (their own
  enables, the key on, or bank 3).
- Whether the Stage 4 plays the same `sty` settings. The `.nsmp4` files have them, and the
  plugin's SAMPLES layer reads `.nsmp3` and `.nsmp4`.

## Plugin

Nothing. The plugin plays the samples without their `sty` settings, which matches the Wave 2's
"Raw" state if the inference holds.
