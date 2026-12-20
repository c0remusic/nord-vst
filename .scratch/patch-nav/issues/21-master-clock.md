# 21: MST CLK: the arpeggiator, the LFO, MOD 1 and DELAY on the host tempo

Status: done
Blocked by: 20

Asked by the user on 2026-12-15 ("go pour ceux qui attendent ma décision et les inertes"), from ticket
13's list of the Shift functions with nothing behind them. Manual pages are those of the Nord Stage 4
User Manual v1.6x; lamp numbers are `tools/emit_rack.py`'s.

**On the Stage 4** (pp. 34, 36, 39, 40, 49, 51): Shift + a RATE or TEMPO knob turned clockwise puts it on the
Master Clock; the knob then picks a subdivision. An incoming MIDI clock takes the Master Clock over by itself.

**What the plugin has:** no tempo at all. DELAY's law on a tempo is ported and checked word for word, not wired
(`delay_law::syncWord`). The program holds `masterClockRate` (30..240), `masterClockKbdSync` and the four
enables (`arpClkEnable`, `lfoClkEnable`, `fx1ClkEnable`, `dlyClkEnable`), none imported. 86 factory layers
run their arpeggiator on it.

**What to build:** lamps 39, 63, 121 and 135, each a toggle of its layer. The tempo is the host's, as an external
clock is the Stage's; with no host tempo (the Standalone) it is the program's. One step a commit:
1. the tempo, and DELAY;
2. the arpeggiator: its nine divisions at `0xC02BC3A8`, its grid and the position that drives it (nd-matrix-1 OQ39);
3. the LFO: the divider table and the clock's phase (`0x121211`);
4. MOD 1: PUMP's clock word (nd-matrix-1 D149, 15 multipliers), then A-PAN, TREM and WAH.
What the firmware does not give is named and asked, not invented. The display names the subdivision.

**Step 1, done.** The tempo is read once a block: the host's when its position carries one above 0, else
`clock.tempo`, the program's `masterClockRate`, imported with it. DELAY's MST CLK is `<layer>.delay.mstclk`,
imported from `dlyClkEnable`; the MENU display names the subdivision while TEMPO turns, by the firmware's
names (pointers `0xC02C093C`). ASSUMED: for a tempo outside 30..240 bpm DELAY takes the bound, the rest the tempo; a tempo that moves
inside a block is heard from the next one (a play head gives one a block); the name stays 1.5 s after the
last move. The firmware caps the time at 1.416 s, so 1/2 below 85 bpm is shorter than a half note.

**Step 2, done.** `synth.<layer>.arp.mstclk`, imported from `arpClkEnable`. `fx/master_clock.h` holds the
position: the host's while it plays, else its own run at the tempo. ASSUMED, what the Stage has no equal of:
stopped, the arpeggio goes on; a start, or a move of an eighth of a quarter note or more, is a jump, and a
step at the landing (or an eighth before it at most) plays; a smaller difference is made up over a block,
never backwards. The position's scale (2^19 a quarter note) is nd-matrix-1's OQ39, still ASSUMED. KB SYNC
(ticket 20) has its place named in `Arpeggiator::setClock`.

**Step 3, done.** `synth.<layer>.lfo.mstclk`, imported from `lfoClkEnable`. The ARM turns the phase's pointer
to the clock's word `DM(0xB016C)` and writes a multiplier, one for each of 17 subdivisions, 4/1 to 1/64
(`tools/ndm1_clock_sync_oracle.py`). The names give the word's wrap: 32 quarter notes, which nd-matrix-1
held as an assumption. ASSUMED: the word is 0 on the beat, so a cycle starts on it.

**Step 4, done.** `<layer>.mod1.mstclk`, imported from `fx1ClkEnable`, moves A-PAN, TREM, WAH and PUMP: the
ARM turns the pointer of all four to the clock's word `DM(0xC0C70)` and writes one multiplier, 15 subdivisions
from 4/1 to 1/32. RM, A-WAH, WAH's pedal mode and PUMP's VARIATION, a one-shot, stay free, and the display names no division
there.
PUMP's gain is lowest just after the beat. The units of a layer read the clock where their frames are in the
rate match, a few of them apart.

**The MASTER CLOCK page, done** (mock-up approved by the user on 2026-12-16, matched dot by dot). TAP/SET opens
it on the MENU display, and each press is a tap, the first included; its lamp is lit while the page shows. The
manual gives that lamp no behaviour of its own (neither text says it blinks), so a blink on the beat is not built.
The tempo moves by the arrows, a drag on the number, the PROGRAM dial (p. 40) or TAP; a host's tempo is shown
"(external)" and cannot be set. KBS steps Off, Soft, On: `clock.kbs`, imported from `masterClockKbdSync`. DELAY's
TEMPO off the clock shows its time in ms. ASSUMED: the tempo is the mean of a run of taps, a pause of 2.5 s
starting another. Keyboard Sync was first ASSUMED (the order Off, On, Soft, any key, a restart under a playing host) and is
now the firmware's, run on its ARM: stored 0 Off, 1 Soft, 2 On; Soft from a quarter note on; no restart while a
MIDI clock, here the host, runs; and only the keys of a layer with ARP, LFO or MOD 1 on MST CLK
(`docs/references.md`, "The Master Clock"). Programs imported before had On and Soft exchanged.
It is a page of `MenuPages.h`, over the program or an open list, beside KEYBOARD SPLIT. A knob that turns shows
its name and value in the place of the four layers, over a list or a page too. SPLIT alone opens its page by a
hold; TAP/SET opens by the press, as the user approved, so `holdsSplit()` stays SPLIT's.
The parameter `clock.tap`, which TAP/SET flipped and nothing read, stays for saved states, moved by nothing.
Not built: PEDAL TAP (Shift + MST CLK, p. 40), and DELAY's own TAP/SET key (p. 50).
