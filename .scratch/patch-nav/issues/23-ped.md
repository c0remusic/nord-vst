# 23: PED, the pedal mode of WAH and PUMP

Status: done
Blocked by: none

Asked by the user on 2026-12-15 ("go pour ceux qui attendent ma décision et les inertes"), from ticket
13's list of the Shift functions with nothing behind them. Manual pages are those of the Nord Stage 4
User Manual v1.6x; lamp numbers are `tools/emit_rack.py`'s.

**On the Stage 4** (p. 49): WAH and PUMP have PED where the other MOD 1 types have VARIATION, on the same key. In PED,
WAH's filter stands where RATE puts it, or follows the pedal once one is connected; PUMP ducks at each press
of a foot switch instead of by its LFO.

**What the plugin has:** one toggle, `mod1.variation`, for both words, and the firmware's two types (`kFx1Type` 9
and 11). What WAH 9 and PUMP 11 do with a pedal here is to be read in `mod1.h` first.

**What to build:** lamp 156 lit for WAH and PUMP with the toggle on, and VARIATION's lamp (122) for the four others
only; a click on PED on another type does nothing. WAH's position from the control pedal (CC 11, as the Morphs'),
PUMP's trigger from a pedal press, both as the firmware has them.

**Done** (2026-12-16; OS v1.66 run on its own image): WAH's type 9 stands where the control pedal (CC 11) or
RATE last put it, by RATE's one law, and a RATE the pedal morphs has the Morph alone. PUMP's type 11 holds
full level and ducks once at each rising edge of CC 87 at 64; its release, CC 64, 66, 67, 4, 11, 80 to 82 and
notes do nothing; RATE sets how fast it recovers. Neither follows the Master Clock.
Assumed: PUMP rests at full level when switched on. Not settled: whether RATE is sent again between two type 9
programs with the same RATE; here the pedal's position stays. Not tried by hand in a host.
