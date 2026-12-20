# 81 The wavetable: where the tables live, how OscPos reaches the voice

Type: research
Status: resolved
Blocked by: 78

The oracle itself exists: `tools/wave2/w2_oracle.py` boots the voice core in nd-matrix-1's
`sharc-org`, and the ARM's words replayed as message lines play a note (tickets 03 to 05, 74).
What inventory 24's step 3 still lacks is per function: an input the oracle does not yet model,
or a word nobody has read. This is one of the five tickets cut from that step on the user's
choice "Oracle SHARC Wave 2" (2026-12-12): 78 stream door, 79 key word, 80 dual oscillator,
81 wavetable, 82 sample vibrato.

## Question

W TABLE (`OscMainCat 0xA6`, `OscPos 0xA9`) has no immediate read on the ARM (wave2-firmware.md
section 2). Where do the wavetables live: the DSP image, the sample flash, or the ARM? Is the
position a voice-core word, a message, or a choice of stream? If the tables stream like samples,
ticket 78's door is the oracle's input.

## Done when

- The tables' location and format, with addresses.
- OscPos's path from the ARM to the voice (run).
- What the oracle needs to play one wavetable note, or the wall if the data is not on this
  machine.

## Answer (2026-12-13, listing + run; detail in wave2-firmware.md 2.2.76)

- **Location: the ARM image (listing, run).** WAVE TABLES is oscillator bank 2. 55 records of 7
  words at `0xC01E12E4` (name, header, directory of 128 keys x 4 words, 16-bit data), data
  `0xC01EA6F4..0xC032455E`. Selecting wave W uploads record W: directory to
  `DM(0x97310..0x9750F)` (start + `0x160000`), samples to `DM(0xB0000..)`, two per word (run on
  waves 1, 5, 6, and wave 0 at boot). Not the DSP image, not the sample flash, not ticket 78's
  stream: the routine `0x12406F` reads DM directly.
- **OscPos (run).** There is no wavetable position. `OscPos` (14 bits) is the packed selection,
  category `<< 12` | wave; a deferred job (`0xC00AD818`) maps the category through
  `0xC01CC234` ({bank 0, 2, 1, 4}) and sets `kOscBank` and `kOscWave`, which rebuild the
  oscillator (2.2.26). OscPos 3 sets bank 0 wave 3 whatever the bank was. `OscMainCat` writes
  nothing. The ticket's premise (a W TABLE position knob) came from the parameter names; it is
  refuted.
- **What the oracle needs (run).** The selection's ARM words, with the record's words where the
  capture lost them (`w2_ports.pairs` drops data words whose top byte is `0x28`), at pass 100;
  the key on at pass 300. `tools/wave2/w2_wavetable.py` does it and writes
  `docs/research/data/wave2/wavetable.json`: wave 5 (Church), note 60, voice 0's samples at
  `0x1241F4`, passes 296..999. Spoil: wave 6's record changes it from pass 301.
- **Port: possible, ticket 83.** The tables are on this machine, in the OS image the user has.
  The port reads them at run time from that file (vendor data is never committed), and ports
  `0x12406F` with its coefficient tables.
