# 31: The manual read against the code

Status: done in code (2026-12-17), not yet tried by hand in the Standalone

Defects the parent session found by reading the manual against c5fadcf, for v1, and the one function the user let in
after the freeze (the E).

**1. An import keeps nothing of the sound before it.** Fifteen parameters of a SYNTH layer have no field in a Stage 4
file: both SUSTAINs, TRANSIENT, SKIP ATK, INV ENV, OSC ENV MODE, DUAL, the five of SMP FILTER, the three WHEEL
switches. A program or a SYNTH preset puts them at their defaults on the layers it writes (`kNotStage`). Choosing a
sample has no such hole: its own settings cover what it changes, and the rest is the layer's, as on the Stage 4.

**2. What is the instance's is not a program's.** Out of a stored program, and not moved by one stored with it before:
MASTER LEVEL (manual p. 38), BYPASS, PANIC, the plugin's MIDI and size lamps, the MORPH ASSIGN lamps, the page the
SYNTH display has open, and the keys that hold nothing (TAP, the lists, the program and preset keys, the old host
slots). In: tempo, KBS, TRANSPOSE, SPLIT, the focuses, GROUP, GLOBAL, LAYER EFFECTS ON. A project keeps everything.
The clock's source is not stored at all: the host's tempo is read as it plays.

**3. A preset of several layers says what it leaves out.** Decision 9 of the spec stands (one layer is loaded): the NOTE
key then shows "layer A alone: 2 more left out". 127 of the 384 SYNTH presets, 23 of the 96 PIANO presets.

**4. A program says what is not played.** "STRING RES not played" (110 of RevK's 384 programs), and "LAYER SCENE II not
played: PIANO B, SYNTH A C" when scene II lights other layers (44 of them). A scene II that is dark or PIANO A alone is
how a program comes, so it is not named; one set to PIANO A alone on purpose is not told apart from it.

**5. PAGE and BANK go both ways.** The left key goes back and the right one forward, by a page, and with Shift by a bank.
The arrows printed over the keys (PAGE) and under them (BANK) do the same on a click, without Shift. A page wraps inside
its bank, as before: not run in the firmware.

**The E.** The Stage 4 puts a small E after the program's number from the first edit (manual p. 13). Run on OS v1.66
(2026-12-16): a parameter, SPLIT, KB ZONE and TRANSP light it, a focus does not; the value put back leaves it on;
another program opened or a STORE puts it out. Here a listener sets one flag, and nothing is compared. A host's
automation of a stored parameter lights it as a knob does, and a project keeps it.
