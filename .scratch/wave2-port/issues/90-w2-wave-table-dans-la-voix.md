# 90 W2 WAVE TABLE plays in the SYNTH section

Type: task
Status: resolved
Blocked by: 88

The 55 Wave 2 wave tables (ticket 83) are read at run time from the user's Wave 2 OS image and
played by the ported routine, in tests only. Ticket 85 found the Wave 2 has no table position:
the tables are picked as waves.

## What to build

Under `W2`, category 2 is WAVE TABLE, 55 positions picked by the WAVE dial, named from the image's
records. The voice plays the selected table through `w2::Oscillator`. Without the image in
`content/wave2` the stage is silent, as the WAVE type is without the Stage OS image.

## Acceptance criteria

- [x] Each of the 55 positions plays its table: output before the filter equals the stage driven
      directly, on at least the waves the goldens cover (5, 24, 46).
- [x] The display shows each table's name from its record.
- [x] OSC CTRL and its modulations do nothing under `W2` WAVE TABLE (ticket 85).
- [x] Without the image the plugin loads, the stage is silent, and nothing crashes (test).

## Answer

OSC TYPE `W2` has two categories: SAW, and WAVE TABLE with the 55 records of the user's image in
their order (`selectedWave`; a CAT past 2 reads WAVE TABLE, a WAVE past 55 the last). The image is
read once for the process (`w2::loadWaveTables`, `content/wave2/bank0_CODE.bin`) and shared by every
instance, as the Stage's WAVE bank. `AnalogVoices::processW2` plays the record through
`w2::Oscillator`'s `0x12406F`; its output gain is the record's own, as SAW's. DUAL does nothing there.

**Ticket 83's port read the samples with the wrong sign.** The oracle loads 16-bit words
zero-extended and the goldens hold that, so the first version played every table with a jump of its
full scale at each zero crossing: peaks 0.66 to 1.31 at note 60 where SAW has 0.26, and no pitch on
the meter. The voice core's boot sets `MODE1` bit 14, SSE (`0x125377`, listing; nothing clears it):
the hardware sign-extends. `w2::Oscillator` now does, the golden test asks for the oracle's reading
(`setSignExtend(false)`), and the same tables peak between 0.08 and 0.39 (wave2-firmware.md 2.2.80).

- Through the voice (`analog_section`): each of the 55, four notes, one with a tune, one retaken, OSC
  CTRL, its envelope and its LFO offset moving, DUAL at 3, the next table taken halfway on held
  notes, both channels: 0 words off the oscillator driven directly. Another table, a voice without
  its key on, a missed change and a missing tune show.
- Through the section: each table sounds; table 25 plays note 60 at 261.76 Hz and 72 at 523.53, SAW's.
- Display (`oled_screen`): the record's name; "no Wave 2 v1.24 OS" without the tables; DUAL's dash.
- Without the image: silent through the section (`analog_section`); a missing file, or another file,
  leaves the loader with no table and the reason.

ASSUMED, beside SAW's: a held note takes another table at once, its phases going on. INFERRED: the
signed load (the mode bit is in the listing, no run or golden covers its effect). Nothing was
compared with a Wave 2 by ear. A project saved on `W2` with CAT past 1, SAW until now, reads WAVE
TABLE.
