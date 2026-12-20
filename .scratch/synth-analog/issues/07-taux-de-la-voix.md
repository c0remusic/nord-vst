# 07 The rate the ANALOG voice runs at, and its polyphony

Type: grilling
Status: resolved
Blocked by: 05

## Question

Ticket 04 found the firmware runs the ANALOG oscillator and filter at 2F
(86 804.69 Hz, a pass of 2 frames), the envelopes at F / 2 and the voice gain at
F, while nd-matrix-1 runs its voices at the host rate with its constants
rescaled. nord-vst's rack already resamples each layer to F. Which does the port
do: the firmware's own rates (2F voices, F gain) inside the section, with one
RateMatch for the section; nd-matrix-1's host-rate voices with rescaled
constants; or another arrangement? And how many voices a layer, given that the
manual names no ANALOG polyphony (nd-matrix-1 allocates 16, untagged)?

## Answer

Decided by the user on 2026-11-29 ("oui à tout").

- **Rate: the firmware's own.** The oscillator and filter run at 2F, the
  envelopes at F / 2 and the voice gain at F, with the firmware's constants and
  not rescaled ones. The section is brought down from 2F to F and enters the
  layer's rack already at F, so this layer skips the rack's host-to-F
  conversion and keeps only its F-to-host conversion. Estimated cost: about
  twice a 48 kHz voice, roughly 14 % of a core for 16 voices of one layer at
  worst. This is extrapolated, not measured at 2F.
- **The 2F to F step** has no source yet, since nd-matrix-1 never runs at 2F.
  [08 The firmware's path from 2F to F](08-chemin-2f-vers-f.md) looks for one;
  if there is none, the decimator is an exception put to the user.
- ~~SAMPLES runs at the same rate.~~ **Reversed by ticket 06** under the
  map's hardware-accuracy preference: SAMPLES runs at F, as SY1SY2 does on the
  hardware. One voice code takes its rate as a parameter, 2F for ANALOG and F
  for SAMPLES. A SAMPLES voice skips the decimator, and the shared filter and
  envelopes work at both rates.
- **Polyphony: one pool of 46 voices** shared by the three layers, refined by
  the user the same day: a lone layer can take all 46, and two layers can split
  them 30 and 16. 46 is nd-matrix-1's PRD target, and pooling departs from its
  allocation of 16 voices per layer. Both are taken under ticket 05's
  voice-allocation exception. UNISON, MULTI and SUPER take no extra voice, as
  the manual says. Estimated worst case at 2F: about 40 % of a core,
  extrapolated, not measured.
- **Checks: reference vectors from nd-matrix-1 run at 2F**, with its opt-in
  firmware ports on (ticket 05), word-identical stage by stage. Ticket 08
  confirms that nd-matrix-1's rescaled constants land on the firmware's at
  that rate.
  - **Corrected by ticket 08:** they do not land. `i_sy`, the de-zipper, the
    control tick and the cutoff word differ at fs = 2F. The checks are instead
    nd-matrix-1's per-stage goldens and Python bit-exact models, which are
    already in 2F stage samples. A whole-voice render of nd-matrix-1 is only a
    listening comparison, not a reference.
