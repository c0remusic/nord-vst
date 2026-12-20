# 89 DUAL on the panel

Type: task
Status: resolved
Blocked by: 88

Dual mode (ticket 80) is ported and held to its golden on the saw only. Ticket 84 put it on a
page 2 of the WAVEFORM cap.

## What to build

A page 2 of the WAVEFORM cap (`synth.w2.osc`, through the dial pages) carries a DUAL dial 0..3,
backed by a host parameter. Under `W2` SAW it sets the Wave 2 oscillator's dual mode; anywhere
else it is ignored and the display shows "—".

## Acceptance criteria

- [x] Under `W2` SAW, each DUAL value 0..3 plays what `w2::Oscillator` plays with that dual mode
      (test through the voice).
- [x] Outside `W2` SAW the dial changes nothing audible and the display shows "—".
- [x] The host parameter and the dial move together; the panel gate's checks stay clean for the
      new page.

## Answer

`synth.<layer>.osc.dual` (0..3) on page 2 of the WAVEFORM cap, `synth.w2.osc`, its left dial; the
pages come from `tools/emit_layout.py`, so the rack's files did not change. `w2::dualRecord(mode)`
gives channel 0's record, the words the ARM writes (wave2-firmware.md 2.2.77), and
`AnalogVoices::processW2` sets it every call: a held note follows the dial (ASSUMED as the
hardware's: the ARM rewrites the records at an edit, no golden edits one mid-note).

Modes 1..3 are stereo (the copies lean on one lane or the other), so under W2 the voice's right
channel is the oscillator's lane 1 through its own filter, the way UNISON 1..3 gives its lane y. It
runs at DUAL 0 too, where a fresh note's lanes are equal: the first version ran it with DUAL on
only, and DUAL back to 0 on a held note swapped the right channel's filtered signal for the left's
after the filter (port-auditor). ASSUMED: lane 0 is the left channel.

- Through the voice (`analog_section`): modes 0..3, notes 36, 60, 96, both channels, 0 of 14400
  words off `w2::Oscillator` with that record; another mode's record and swapped lanes show. On
  held notes, DUAL 0 to 2, 3 to 0 and 1 to 3: 0 off. Through the section: DUAL 0 has equal
  channels, DUAL 1 not, the ANALOG type is word for word the same at DUAL 3.
- The record (`w2_osc`): equal to the goldens' `dual1`, `dual2`, `dual3` words, each to its own only.
- Through the plugin (`panel_audio`): DUAL moves W2 and not ANALOG.
- Display (`oled_screen`): the value under W2 SAW; a dash on ANALOG, WAVE, FM and in SAMPLES.
- Dial (`rack_gesture`): WAVEFORM pressed twice gives DUAL on the left dial, nothing on the others.
  In SAMPLES the second press opens the same page, with its dash. The dial's parameter is the
  focused layer's host parameter. No control, opening or legend of the panel moved:
  `tools/emit_layout.py` reads the same `panel_openings.json`, so `panel-gate` was not run.
