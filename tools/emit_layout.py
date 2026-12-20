"""Write the plugin's panel table from the composed panel.

    python tools/emit_layout.py [panel_openings.json] [PanelLayout.h]

**The third consumer of one table.** `compose_panel.py` already feeds the punch
list Blender cuts and the mockup the design is judged on; this is the same rows
again, as a C++ header, so the plugin cannot disagree with the drawing about
where a control is. The alternative — the editor carrying its own coordinates —
is what the header being replaced here did, and it drifted: it holds four knobs
from the Electro 6 manual's artwork, a panel this project stopped composing on
2026-08-18, and nothing has read it since.

**Millimetres, not fractions of an image.** Fractions were right when the panel
was a bitmap of unknown provenance and the only fixed thing was its outline.
The panel has a size now — every part on it is measured in millimetres against
hardware — so the header carries millimetres and the editor scales them. A
fraction would throw that away and reintroduce the rounding that made two caps
of one size land a pixel apart.

**Positions follow the punch list's own convention** rather than being
normalised here: an opening's x and y are its **centre**, because that is what
a hole is drilled about, and a plate's, a legend's and a band's are their
**top-left**, because that is what a rectangle is drawn from. Converting one to
the other in this file would put the convention in two places.

The palette travels with them. The mockup and the plugin painting the same
panel in different greys is the same failure as disagreeing about a position,
and `compose_panel.py` is where the measured colours live.
"""

import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_IN = ROOT / 'tools' / 'blender' / 'panel_openings.json'
DEFAULT_OUT = ROOT / 'source' / 'plugin' / 'PanelLayout.h'

KINDS = ('knob', 'button', 'lamp', 'display', 'fader', 'ladder', 'rocker')


def cstr(text):
    out = text.replace('\\', '\\\\').replace('"', '\\"')
    return f'"{out}"'


def size_of(item):
    """Every opening as a width and a height, round ones included."""
    if 'd' in item:
        return item['d'], item['d']
    return item['w'], item['h']


# The stepper pairs, by the names the panel already uses for them.
STEPPERS = (('up', 'down'), ('prev', 'next'))

# **What each pair moves, and where the number came from.** OCTAVE spans two
# octaves either way: that is the usual reach of a Nord octave shift and
# **nothing in this repository has measured it** — the photographs show
# `◄ OCTAVE SHIFT ►` with two caps and no lamps, so the range is not on them.
# Declared as chosen rather than smuggled in as a default.
#
# `program.prev` / `program.next` move the loaded program, which is **content
# and not automation**: a host interpolating between two sample libraries is
# doing something nobody asked for. So the pair is consumed and nothing is
# emitted — the program travels in the session's state as a name.
STEPPED = {
    'piano.octave': {'label': 'OCTAVE',
                     'options': ['-2', '-1', '0', '+1', '+2']},
    'synth.octave': {'label': 'OCTAVE',
                     'options': ['-2', '-1', '0', '+1', '+2']},
}


# **The lists whose lamps can all be dark**, read off the photographs rather
# than assumed: a column with no lamp lit, in a frame where other lamps plainly
# are, has an off position. UNISON and DYN COMP both read dark on
# `stage4_piano.webp` — and read *two lamps for three names*, which is Nord
# encoding four states in two LEDs — and VOICE reads dark on
# `stage4_synth.webp`, which is what *poly* looks like when MONO and LEGATO are
# the only two names on it.
#
# The lists not here are the ones a photograph shows lit: PIANO SELECT,
# KB TOUCH and the four effect types always carry a position. TIMBRE read lit
# too, but the firmware has an off (CAN_BE_OFF below). AUX KB already
# names its own OFF.
# **Blocks that edit the layer FX FOCUS chooses** (LAYER EFFECTS, ticket 21). Their
# parts are drawn once and drive one set of parameters per layer: part `mod2.rate`
# moves PIANO's or SYNTH's, whichever `fx.focus` lights, in the layer the section's FX layer
# focus names: `piano.a.mod2.rate`, `synth.b.mod2.rate`. The sections are fx.focus's options,
# read off its lamps in the panel's order.
FOCUS = 'fx.focus'
FOCUSED = ('mod1', 'mod2', 'amp', 'delay', 'comp', 'reverb')
# **SYNTH's three FX parts** (analog-port ticket 21, the user's decision 2 of 2026-12-03): each SYNTH
# layer has its own chain, `synth.b.mod2.rate`, and FX FOCUS on SYNTH edits the layer the FX layer
# focus names. That focus is a host parameter with no place on the panel, as SYNTH FOCUS is; a press
# of a layer's button moves it (RackGesture.h), as the Stage 4's FX FOCUS follows the last layer
# pressed. GROUP (`synth.effectsSectionModeSyn`) and the GLOBAL flags are host parameters too
# (decisions 3, 4): the Stage 4's of DELAY, COMP and REVERB, and since ticket 23 one for every unit,
# in the chain's order (fx::Rack::Unit), each putting its unit on the layers' sum.
SYNTH_FX_FOCUS = 'synth.fx.focus'
SYNTH_FX_GROUP = 'synth.fx.group'   # off in a fresh instance, and PIANO's: the user's choice of 2026-12-16, the firmware's being on
# FILTER's, the LFO's and the arpeggiator's GROUP, the panel's SECTION (manual pp. 32, 34, 35; patch-nav
# ticket 18): off in a fresh instance, the firmware's default (Edt_SynCom_kMultiLayerFlt, LFO, Arp 0)
SYNTH_GROUPS = ('synth.filter.group', 'synth.lfo.group', 'synth.arp.group')
FX_GLOBAL = tuple(f'fx.global.{u}' for u in ('mod1', 'mod2', 'amp', 'comp', 'delay', 'reverb'))

# **SYNTH's layers A, B and C** (analog-port ticket 19, the user's decision 2 of 2026-12-03): the
# section's controls are drawn once and edit the layer SYNTH FOCUS chooses, as the Stage 4's do;
# each layer has its own parameters, `synth.a.filter.freq` for part `synth.filter.freq` while the
# focus is A. The focus is a host parameter for now: the rack has no selector for it, and where
# one goes is a layout decision (the ticket's report). The display's context caps and the
# effects stay the section's.
SYNTH_FOCUS = 'synth.focus'
SYNTH_LAYERS = ('a', 'b', 'c')
KB_HOLD = 'synth.kb.hold'   # the section's
PIANO_SECTION, SYNTH_SECTION = 'piano.section.on', 'synth.section.on'   # PIANO ON, SYNTH ON (manual pp. 23, 27)
SYNTH_LAYERED = (
    'synth.attack', 'synth.decay', 'synth.release', 'synth.mode', 'synth.ampenv.vel', 'synth.ampenv.sustain', 'synth.ampenv.transient', 'synth.skipatk',
    'synth.smpflt.on', 'synth.smpflt.type', 'synth.smpflt.freq', 'synth.smpflt.kbd', 'synth.smpflt.vel',
    'synth.fenv.sustain', 'synth.fenv.inv', 'synth.osc.env.mode', 'synth.osc.dual',
    'synth.osc.ctrl.wheel', 'synth.filter.freq.wheel', 'synth.lfo.amount.wheel',
    'synth.arp.dir', 'synth.arp.mode', 'synth.arp.mstclk', 'synth.arp.pattern', 'synth.arp.range', 'synth.arp.rate', 'synth.arp.run',
    'synth.arp.zigzag', 'synth.arp.kbsync', 'synth.fenv.attack', 'synth.fenv.decay', 'synth.fenv.release', 'synth.filter.drive',
    'synth.filter.env', 'synth.filter.freq', 'synth.filter.kbd', 'synth.filter.on', 'synth.filter.res',
    'synth.filter.type', 'synth.filter.vel', 'synth.glide', 'synth.kb.exclude', 'synth.lfo.amount', 'synth.lfo.dest', 'synth.lfo.mstclk', 'synth.lfo.rate',
    'synth.lfo.wave', 'synth.octave', 'synth.osc.cat', 'synth.osc.ctrl', 'synth.osc.env.amt',
    'synth.osc.env.attack', 'synth.osc.env.decay', 'synth.osc.env.pitch', 'synth.osc.env.release',
    'synth.osc.env.vel', 'synth.osc.tune.coarse', 'synth.osc.tune.fine', 'synth.osc.type', 'synth.osc.wave',
    'synth.pan', 'synth.pedal.pstick', 'synth.pedal.range', 'synth.pedal.sustped', 'synth.unison', 'synth.vibrato', 'synth.vibrato.amount', 'synth.vibrato.delay',
    'synth.vibrato.rate', 'synth.voice', 'synth.voice.prio', 'synth.zone')


# **PIANO's layers A and B** (two-pianos ticket 02, the user's decision of 2026-12-16), as SYNTH's:
# each plays its own piano through its own settings and effects, PIANO FOCUS chooses the one the
# section's controls edit, its FX layer focus the one whose effects FX FOCUS on PIANO edits, and
# GROUP shares the two's. The firmware's layerFocusPno, fxLayerFocusPno and effectsSectionModePno.
PIANO_FOCUS = 'piano.focus'
PIANO_FX_FOCUS = 'piano.fx.focus'
PIANO_FX_GROUP = 'piano.fx.group'
PIANO_LAYERS = ('a', 'b')
PIANO_LAYERED = (
    'piano.acoustics.ped_noise', 'piano.acoustics.soft_rel', 'piano.acoustics.string_res', 'piano.dyncomp',
    'piano.model', 'piano.octave', 'piano.pedal.pstick', 'piano.pedal.sustped', 'piano.select', 'piano.timbre',
    'piano.touch', 'piano.unison', 'piano.zone')
LAYERS = {'piano': PIANO_LAYERS, 'synth': SYNTH_LAYERS}
LAYERED = PIANO_LAYERED + SYNTH_LAYERED


def layered_id(id, layer):
    """`synth.filter.freq` of layer `layer` ('a', 'b', 'c'): `synth.a.filter.freq`."""
    section, _, part = id.partition('.')
    return f'{section}.{layer}.{part}'


def layers_of(id):
    """The layers part `id` has its own parameter in."""
    return LAYERS[id.split('.')[0]]

# **Dials that a cap takes over** (analog-port ticket 05). On the Stage 4 the three
# dials under the SYNTH display are contextual: with WAVEFORM SELECT lit they pick
# TYPE, CAT and WAVE; with the oscillator's ENVELOPE lit (ticket 06) its ATTACK,
# DECAY and RELEASE; else they set the amp envelope. These are parameters with no
# opening of their own: a list has options, a knob none. TYPE / CAT / WAVE are
# the waves that play today (only the ANALOG type, and in it the categories with
# a ported wave; WAVE a position in the category, source/synth/waves.h names them
# and holds the count of each).
DIALED = {
    'synth.waveform': [
        # CAT and WAVE are positions read in TYPE's context (the user's choice, 2026-11-30):
        # the display names them (oscillator.h selectedWave). CAT has the most categories of a
        # type (W2's 12: ANALOG, WAVE TABLE, ten FM; wave2-port ticket 96), WAVE the largest
        # category (FM-I's 61): kCatPositions, kWavePositions. W2 (wave2-port ticket 88) is the
        # fourth, so a saved index 0..2 keeps its type.
        ('synth.attack', 'synth.osc.type', 'OSC TYPE', ['ANALOG', 'WAVE', 'FM', 'W2']),
        ('synth.decay', 'synth.osc.cat', 'OSC CAT', [str(i) for i in range(1, 13)]),
        ('synth.release', 'synth.osc.wave', 'OSC WAVE', [str(i) for i in range(1, 62)]),
    ],
    'synth.osc.env': [
        ('synth.attack', 'synth.osc.env.attack', 'OSC ENV ATTACK', []),
        ('synth.decay', 'synth.osc.env.decay', 'OSC ENV DECAY', []),
        ('synth.release', 'synth.osc.env.release', 'OSC ENV RELEASE', []),
    ],
    # the rack's FILTER TYPE and FILTER ENVELOPE caps (the Blender panel): their
    # parameters exist already but DRIVE's (ticket 20), the third dial, DRIVE 0..3
    'synth.filter.edit': [
        ('synth.attack', 'synth.filter.type', None, None),
        ('synth.decay', 'synth.filter.kbd', None, None),
        ('synth.release', 'synth.filter.drive', 'FILTER DRIVE', ['0', '1', '2', '3']),
    ],
    'synth.fenv': [
        ('synth.attack', 'synth.fenv.attack', None, None),
        ('synth.decay', 'synth.fenv.decay', None, None),
        ('synth.release', 'synth.fenv.release', None, None),
    ],
    # the rack's PITCH / SMP cap: PITCH and FINE on the first two dials, as the Stage 4's page
    # (nd-matrix-1 synth_dials.rs pitch_smp.analog); its third, SAMPLE OPT, is not built, so the
    # dial moves nothing (None) rather than falling back to the amp's RELEASE
    'synth.pitch': [
        ('synth.attack', 'synth.osc.tune.coarse', None, None),
        ('synth.decay', 'synth.osc.tune.fine', None, None),
        ('synth.release', None, None, None),
    ],
    # **The Wave 2's functions on the dials** (the user's choice, 2026-12-13: the display's dials,
    # no new rack part). The Stage 4 has no such pages (nd-matrix-1 synth_dials.rs); these are the
    # plugin's own: a second press of a cap turns to its next page (DIALED_PAGES), the way the
    # Stage 4's ARPEGGIATOR MENU steps its pages. Which function sits on which page is the plugin's
    # choice, by the section the Wave 2's panel puts it in (analog-port ticket 24).
    'synth.w2.amp': [
        ('synth.attack', 'synth.ampenv.sustain', None, None),
        ('synth.decay', 'synth.ampenv.transient', None, None),
        ('synth.release', 'synth.skipatk', None, None),
    ],
    'synth.w2.fenv': [
        ('synth.attack', 'synth.fenv.sustain', None, None),
        ('synth.decay', 'synth.fenv.inv', None, None),
        ('synth.release', 'synth.filter.freq.wheel', None, None),
    ],
    'synth.w2.osc': [
        ('synth.attack', 'synth.osc.dual', None, None),
        ('synth.decay', None, None, None),
        ('synth.release', None, None, None),
    ],
    'synth.w2.oscenv': [
        ('synth.attack', 'synth.osc.env.mode', None, None),
        ('synth.decay', 'synth.osc.ctrl.wheel', None, None),
        ('synth.release', 'synth.lfo.amount.wheel', None, None),
    ],
    'synth.w2.smpflt': [
        ('synth.attack', 'synth.smpflt.on', None, None),
        ('synth.decay', 'synth.smpflt.type', None, None),
        ('synth.release', 'synth.smpflt.freq', None, None),
    ],
    'synth.w2.smpflt2': [
        ('synth.attack', 'synth.smpflt.kbd', None, None),
        ('synth.decay', 'synth.smpflt.vel', None, None),
        ('synth.release', None, None, None),
    ],
    # **The menus the Stage 4 opens on the display** (patch-nav, the screens' redesign of
    # 2026-12-15): VIBRATO's MENU (manual p. 37), the arpeggiator's (p. 35, its first page, and the
    # preset of its second: the left dial turns no page here, MENU pressed again does), and the
    # LFO's WAVEFORM, which the manual draws no display for.
    # named apart from synth.vibrato, a layer's: its dotted names are each layer's own
    'synth.vib.menu': [
        ('synth.attack', 'synth.vibrato.rate', None, None),
        ('synth.decay', 'synth.vibrato.amount', None, None),
        ('synth.release', 'synth.vibrato.delay', None, None),
    ],
    'synth.arp.menu': [
        ('synth.attack', None, None, None),
        ('synth.decay', 'synth.arp.dir', None, None),
        ('synth.release', 'synth.arp.zigzag', None, None),
    ],
    'synth.arp.menu2': [
        ('synth.attack', None, None, None),
        ('synth.decay', None, None, None),
        ('synth.release', 'synth.arp.pattern', None, None),
    ],
    'synth.lfo.menu': [
        ('synth.attack', 'synth.lfo.wave', None, None),
        ('synth.decay', None, None, None),
        ('synth.release', None, None, None),
    ],
    # PAN, under layer C's button: the focused layer's, on the left dial (the manual does not say
    # which; patch-nav ticket 13). Named apart from synth.pan as synth.vib.menu is.
    'synth.panning.menu': [
        ('synth.attack', 'synth.pan', None, None),
        ('synth.decay', None, None, None),
        ('synth.release', None, None, None),
    ],
}
# A cap DIALED names that the panel does not draw is a toggle of its own.
DIALED_CAP_LABELS = {'synth.filter.edit': 'FILTER TYPE', 'synth.fenv': 'FILTER ENVELOPE', 'synth.pitch': 'PITCH / SMP',
                     'synth.w2.amp': 'AMP ENVELOPE 2', 'synth.w2.fenv': 'FILTER ENVELOPE 2',
                     'synth.w2.osc': 'WAVEFORM 2', 'synth.w2.oscenv': 'OSC ENVELOPE 2', 'synth.w2.smpflt': 'SMP FILTER',
                     'synth.w2.smpflt2': 'SMP FILTER 2', 'synth.vib.menu': 'VIBRATO MENU',
                     'synth.arp.menu': 'ARPEGGIATOR MENU', 'synth.arp.menu2': 'ARPEGGIATOR MENU 2',
                     'synth.lfo.menu': 'LFO WAVEFORM MENU', 'synth.panning.menu': 'PAN MENU'}
# The pages a cap turns through, its own first: a press of the lit cap (or of one of its pages)
# lights the next, and the last turns back to the first. 'none' is the AMP's ENVELOPE (no cap).
DIALED_PAGES = {
    'none': ['none', 'synth.w2.amp'],
    'synth.fenv': ['synth.fenv', 'synth.w2.fenv'],
    'synth.waveform': ['synth.waveform', 'synth.w2.osc'],
    'synth.osc.env': ['synth.osc.env', 'synth.w2.oscenv'],
    'synth.filter.edit': ['synth.filter.edit', 'synth.w2.smpflt', 'synth.w2.smpflt2'],
    'synth.arp.menu': ['synth.arp.menu', 'synth.arp.menu2'],
}

# **Parameters no control of the composed panel draws**: the rack's Shift functions and the
# values the hardware keeps behind a menu (analog-port ticket 12). The host lists them; the rack
# reaches those it has a part for (tools/emit_rack.py).
HOST_ONLY = [
    # LO / HI, Shift + VOICE on the hardware: the rack's two lamps
    {'id': 'synth.voice.prio', 'kind': 'choice', 'options': ['LAST', 'LO', 'HI'], 'label': 'VOICE PRIORITY'},
    # VIBRATO's menu values: RATE (the 0..127 byte), AMOUNT (0..50, the display's 0..10), DLY TIME
    # (the firmware's 30 values, 0.1 .. 3.0 s)
    {'id': 'synth.vibrato.rate', 'kind': 'level', 'options': [], 'label': 'VIBRATO RATE'},
    {'id': 'synth.vibrato.amount', 'kind': 'level', 'options': [], 'label': 'VIBRATO AMOUNT'},
    {'id': 'synth.vibrato.delay', 'kind': 'choice', 'options': [f'{t / 10:.1f} s' for t in range(1, 31)],
     'label': 'VIBRATO DLY TIME'},
    # LFO (ticket 13): WAVEFORM and the destination step on the rack's caps, MOD AMT and RATE/TIME
    # are its knobs; the lists are lfo.h's orders (LfoShaper's waves, LfoDest)
    {'id': 'synth.lfo.wave', 'kind': 'choice', 'options': ['TRI', 'SAW', 'INV SAW', 'SQUARE', 'S/H'],
     'label': 'LFO WAVEFORM'},
    {'id': 'synth.lfo.dest', 'kind': 'choice', 'options': ['OFF', 'OSC CTRL', 'PITCH', 'FILTER'],
     'label': 'LFO DESTINATION'},
    {'id': 'synth.lfo.rate', 'kind': 'level', 'options': [], 'label': 'LFO RATE'},
    {'id': 'synth.lfo.amount', 'kind': 'level', 'options': [], 'label': 'LFO AMOUNT'},
    # ARPEGGIATOR (ticket 14): ARP RUN, the mode cap and KB HOLD are the rack's caps, RATE/TIME and
    # RANGE its knobs; the MENU's direction and the PATTERN preset (Shift + mode: OFF, the plain
    # arpeggio, or one of the firmware's 28) are the host's, and so is the MENU's ZIG ZAG. The mode
    # list is ARP, POLY (GATE is not ported), in arp.h's order; the direction is Edt_Syn_kArpDir's
    # UP, DOWN, UP/DOWN, RANDOM (arp_walk.h's arpDirectionFromPanel)
    {'id': 'synth.arp.run', 'kind': 'toggle', 'options': [], 'label': 'ARP RUN'},
    {'id': 'synth.arp.mode', 'kind': 'choice', 'options': ['ARP', 'POLY'], 'label': 'ARP MODE'},
    {'id': 'synth.arp.dir', 'kind': 'choice', 'options': ['UP', 'DOWN', 'UP/DOWN', 'RANDOM'],
     'label': 'ARP DIRECTION'},
    {'id': 'synth.arp.zigzag', 'kind': 'toggle', 'options': [], 'label': 'ARP ZIG ZAG'},
    {'id': 'synth.arp.rate', 'kind': 'level', 'options': [], 'label': 'ARP RATE'},
    {'id': 'synth.arp.range', 'kind': 'level', 'options': [], 'label': 'ARP RANGE'},
    {'id': 'synth.arp.pattern', 'kind': 'choice',
     'options': ['OFF', 'Alien Font1', 'Alien Font2', 'Deep Resonating', 'Delayed1', 'Delayed2', 'Delayed3',
                 'Delay Like', 'Drill Sequence', 'Lofi LEad', 'Muschatchi Pad', 'Pad Hack 1', 'Pad Hack 2',
                 'Pad Hack 3', 'Pad Hack 4', 'Progressive 1', 'Progressive 2', 'Progressive 3', 'Progressive 4',
                 'Progressive 5', 'Pulsating', 'Ringaracka 1', 'Ringaracka 2', 'Ringaracka 3', 'Ringaracka 4',
                 'RWGate 1', 'RWGate 2', 'RWGate 3', 'RWGate 4'],
     'label': 'ARP PATTERN'},
    # KB SYNC, Shift + ARP RUN, and KB HOLD, the section's, with each layer's EXCLUDE, Shift + KB HOLD
    # (manual pp. 36-37; patch-nav ticket 20)
    {'id': 'synth.arp.kbsync', 'kind': 'toggle', 'options': [], 'label': 'ARP KB SYNC'},
    {'id': KB_HOLD, 'kind': 'toggle', 'options': [], 'label': 'SYNTH KB HOLD'},
    {'id': 'synth.kb.exclude', 'kind': 'toggle', 'options': [], 'label': 'KB HOLD EXCLUDE'},
    # A Stage program's fields the rack has no part for (analog-port ticket 15): the oscillator's
    # COARSE and FINE tune (kOscTuneCoarse -24..24 semitones, kOscTuneFine -50..50 cents), the amp
    # envelope's VELOCITY (kAmpEnvVel OFF, 1, 2, 3) and FILTER ON (kFltEnable)
    {'id': 'synth.osc.tune.coarse', 'kind': 'choice', 'options': [f'{v:+d}' if v else '0' for v in range(-24, 25)],
     'label': 'OSC COARSE TUNE'},
    {'id': 'synth.osc.tune.fine', 'kind': 'choice', 'options': [f'{v:+d}' if v else '0' for v in range(-50, 51)],
     'label': 'OSC FINE TUNE'},
    {'id': 'synth.ampenv.vel', 'kind': 'choice', 'options': ['OFF', '1', '2', '3'], 'label': 'AMP ENV VELOCITY'},
    # the amp envelope's SUSTAIN (ticket 24): OFF keeps the Stage 4's ADR, whose decay stops at
    # 0.5; 0..127 runs the Wave 2's ADSR on the layer's notes (analog_voice.h). No rack part yet
    {'id': 'synth.ampenv.sustain', 'kind': 'choice', 'options': ['OFF'] + [str(v) for v in range(128)],
     'label': 'AMP ENV SUSTAIN'},
    # the amp envelope's TRANSIENT (wave2-port ticket 68): the Wave 2's fast attack and its gain
    # boost (w2_env.h), on the Wave 2's envelope only, so it acts once SUSTAIN is set
    {'id': 'synth.ampenv.transient', 'kind': 'toggle', 'options': [], 'label': 'AMP ENV TRANSIENT'},
    # SKIP ATK (wave2-port ticket 72): in SAMPLES, a note with attack 0 starts its amp at 0.9 and its
    # filter envelope at 1 when their SUSTAIN is set (the Wave 2's key-on start for its sample
    # banks); ON starts them from 0, as the Wave 2's SmpFastAtk in bank 4
    {'id': 'synth.skipatk', 'kind': 'toggle', 'options': [], 'label': 'SKIP ATK'},
    # SAMPLES' sample filter (wave2-port ticket 75, the user's choice of 2026-12-12: host parameters
    # only): the Wave 2's SmpFltEnable, Type, Freq, KbdTrk, VelAmt, taken at a note's start
    # (w2_sample_filter.h). TYPE lists what the voice core does: type 0 one low-pass stage, the
    # rest two in cascade (the Wave 2's types 1..5 all give the second, 2.2.69)
    {'id': 'synth.smpflt.on', 'kind': 'toggle', 'options': [], 'label': 'SMP FILTER ON'},
    {'id': 'synth.smpflt.type', 'kind': 'choice', 'options': ['LP12', 'LP24'], 'label': 'SMP FILTER TYPE'},
    {'id': 'synth.smpflt.freq', 'kind': 'level', 'options': [], 'label': 'SMP FILTER FREQ'},
    {'id': 'synth.smpflt.kbd', 'kind': 'choice', 'options': ['0', '1/3', '2/3', '1'], 'label': 'SMP FILTER KBD TRK'},
    {'id': 'synth.smpflt.vel', 'kind': 'level', 'options': [], 'label': 'SMP FILTER VEL AMT'},
    # the filter envelope's SUSTAIN, the same with the Wave 2's second envelope, and its INV ENV
    {'id': 'synth.fenv.sustain', 'kind': 'choice', 'options': ['OFF'] + [str(v) for v in range(128)],
     'label': 'FILTER ENV SUSTAIN'},
    {'id': 'synth.fenv.inv', 'kind': 'toggle', 'options': [], 'label': 'FILTER ENV INV'},
    # the osc envelope's mode: OFF keeps the Stage 4's ADR; AD and AR run the Wave 2's mod envelope
    {'id': 'synth.osc.env.mode', 'kind': 'choice', 'options': ['OFF', 'AD', 'AR'], 'label': 'OSC ENV MODE'},
    # the Wave 2's dual oscillator (wave2-port ticket 89): under OSC TYPE W2's SAW only
    {'id': 'synth.osc.dual', 'kind': 'choice', 'options': ['0', '1', '2', '3'], 'label': 'OSC DUAL'},
    # PSTICK/RNG's range in semitones (manual p. 28), the firmware's list (Edt_Syn_kPitchStickRange 0..9,
    # strings bank0_CODE.bin@0x2D3478): "\xa1N semi", \xa1 the plus-minus of its fonts, then "+2\xa3-12 semi"
    # and "+2\xa3-24 semi", \xa3 their slash: up 2, down 12 or 24. PSTICK/RNG's page sets it.
    {'id': 'synth.pedal.range', 'kind': 'choice', 'options': ['1', '2', '3', '4', '5', '7', '10', '12', '+2/-12', '+2/-24'],
     'label': 'PSTICK RANGE'},
    # the Wave 2's mod wheel directions (wave2-port ticket 66): ON, the wheel moves the knob toward
    # its top by the Wave 2's law (w2_wheel.h), combined by its mode table; OFF, as the Stage 4
    {'id': 'synth.osc.ctrl.wheel', 'kind': 'toggle', 'options': [], 'label': 'OSC CTRL WHEEL'},
    {'id': 'synth.filter.freq.wheel', 'kind': 'toggle', 'options': [], 'label': 'FILTER FREQ WHEEL'},
    {'id': 'synth.lfo.amount.wheel', 'kind': 'toggle', 'options': [], 'label': 'LFO AMOUNT WHEEL'},
    {'id': 'synth.filter.on', 'kind': 'toggle', 'options': [], 'label': 'FILTER ON'},
    # ticket 19: the layer each SYNTH control edits (SYNTH_LAYERED), and the layer's PAN (layerPanSynX
    # -60..60 over the level's travel, its middle 0)
    {'id': SYNTH_FOCUS, 'kind': 'choice', 'options': ['A', 'B', 'C'], 'label': 'SYNTH FOCUS'},
    {'id': 'synth.pan', 'kind': 'level', 'options': [], 'label': 'PAN'},
    # ticket 21: the FX layer focus, GROUP and the GLOBAL flags (ticket 23: one a unit)
    {'id': SYNTH_FX_FOCUS, 'kind': 'choice', 'options': ['A', 'B', 'C'], 'label': 'SYNTH FX FOCUS'},
    {'id': SYNTH_FX_GROUP, 'kind': 'toggle', 'options': [], 'label': 'SYNTH FX GROUP'},
    *[{'id': g, 'kind': 'toggle', 'options': [], 'label': 'SYNTH ' + g.split('.')[1].upper() + ' GROUP'} for g in SYNTH_GROUPS],
    *[{'id': g, 'kind': 'toggle', 'options': [], 'label': g.split('.')[-1].upper() + ' GLOBAL'} for g in FX_GLOBAL],
    # the Master Clock (patch-nav ticket 21): the program's tempo (masterClockRate, 30..240 bpm), which
    # plays when the host gives none, and each MST CLK (kDlyClkEnable, kArpClkEnable, kLFOClkEnable,
    # kFx1ClkEnable), the knob then a subdivision
    {'id': 'clock.tempo', 'kind': 'choice', 'options': [str(v) for v in range(30, 241)], 'label': 'MASTER CLOCK TEMPO'},
    {'id': 'clock.kbs', 'kind': 'choice', 'options': ['Off', 'Soft', 'On'], 'label': 'MASTER CLOCK KEYBOARD SYNC'},
    # TRANSPOSE's semitones, the program's (transposeValue), heard while TRANSP is on
    {'id': 'transp.value', 'kind': 'choice', 'options': [f'{v:+d}' if v else '0' for v in range(-6, 7)], 'label': 'TRANSPOSE'},
    {'id': 'delay.mstclk', 'kind': 'toggle', 'options': [], 'label': 'MST CLK'},
    {'id': 'mod1.mstclk', 'kind': 'toggle', 'options': [], 'label': 'MST CLK'},
    {'id': 'synth.arp.mstclk', 'kind': 'toggle', 'options': [], 'label': 'ARP MST CLK'},
    {'id': 'synth.lfo.mstclk', 'kind': 'toggle', 'options': [], 'label': 'LFO MST CLK'},
    {'id': PIANO_SECTION, 'kind': 'toggle', 'options': [], 'label': 'PIANO ON'},
    {'id': SYNTH_SECTION, 'kind': 'toggle', 'options': [], 'label': 'SYNTH ON'},
    {'id': 'fx.on', 'kind': 'toggle', 'options': [], 'label': 'LAYER EFFECTS ON'},   # every effect at once (manual p. 48)
    {'id': PIANO_FOCUS, 'kind': 'choice', 'options': ['A', 'B'], 'label': 'PIANO FOCUS'},
    {'id': PIANO_FX_FOCUS, 'kind': 'choice', 'options': ['A', 'B'], 'label': 'PIANO FX FOCUS'},
    {'id': PIANO_FX_GROUP, 'kind': 'toggle', 'options': [], 'label': 'PIANO FX GROUP'},
]


# **A parameter's default** (a fresh instance's SYNTH layers open on SOUND INIT's settings instead,
# PluginProcessor's constructor): a level at the middle, a toggle off, a list
# at its first name, but for the controls that are read and whose middle or first name would mean
# something (PluginProcessor.cpp panelLayout): MASTER LEVEL at full (the hardware's unity), FX
# FOCUS on SYNTH (the layer that sounds), GLIDE off, VIBRATO's DLY TIME on the firmware's 0.7 s,
# SYNTH's OCTAVE SHIFT on 0 (analog-port ticket 12), the LFO's AMOUNT on 0 (ticket 13: its RATE
# stays at the middle, byte 64, the section's own), the arpeggiator's RATE on byte 54 (the
# firmware's registry default, 120 BPM) and its RANGE on 0 (ticket 14). A list's default is named,
# not indexed.
DEFAULTS = {'master.level': 1.0, 'synth.glide': 0.0, 'fx.focus': 'SYNTH', 'fx.on': 1.0,
            # both sections on, as an instance sounded before it had the switches (the firmware's SYNTH is off)
            PIANO_SECTION: 1.0, SYNTH_SECTION: 1.0,
            'synth.vibrato.delay': '0.7 s', 'synth.octave': '0', 'synth.lfo.amount': 0.0,
            'synth.arp.rate': 54 / 127, 'synth.arp.range': 0.0,
            # ticket 15: SYNTH layer A's level at full (127, the firmware's default), the tunes at 0,
            # FILTER ON on
            'synth.a.level': 1.0, 'synth.osc.tune.coarse': '0', 'synth.osc.tune.fine': '0',
            'synth.filter.on': 1.0,
            # ticket 19: layer A on and B, C off, as a fresh instance played before; B and C at the
            # firmware's level 127 as A (ASSUMED: the default program's other layers not read)
            'synth.a.on': 1.0, 'synth.b.level': 1.0, 'synth.c.level': 1.0,
            # ticket 16: OSC CTRL on 0, the firmware registry's default (synthASound.oscCtrl), where
            # the engine's width law gives PURE 3..5 the firmware's pulse widths
            'synth.osc.ctrl': 0.0,
            # ticket 75: the sample filter's FREQ at 127 and VEL AMT at 0, the firmware's defaults
            # (Edt_Syn_kSmpFltFreq, kSmpFltVelAmt)
            'synth.smpflt.freq': 1.0, 'synth.smpflt.vel': 0.0,
            # the firmware registry's defaults (kMstClkRate, kTransposeValue)
            'clock.tempo': '120', 'transp.value': '+1',
            # PIANO: layer A on, both levels at 127 and OCTAVE at 0, the firmware's defaults
            # (piano.layerEnablePno_I 1, layerLevelPnoA/B 127, pianoA.octaveShift 0): a fresh
            # instance plays its piano at unity, as before the layer controls were wired
            'piano.a.on': 1.0, 'piano.a.level': 1.0, 'piano.b.level': 1.0, 'piano.octave': '0', 'piano.touch': 'MED',
            'piano.zone': '1-4', 'synth.zone': '1-4',
            # SUSTPED on, the firmware's default for both (Edt_Pno_kSustainEnable, Edt_Syn_kSustainEnable)
            'piano.pedal.sustped': 1.0, 'synth.pedal.sustped': 1.0,
            # PSTICK on for SYNTH and off for PIANO, its range 2 semitones: the firmware's too
            # (Edt_Syn_kPStickEnable 1, Edt_Pno_kPStickEnable 0, Edt_Syn_kPitchStickRange 1)
            'synth.pedal.pstick': 1.0, 'synth.pedal.range': '2'}


def default_of(item):
    """A layered parameter (LAYERED) takes its part's default (`base`)."""
    d = DEFAULTS.get(item.get('base', item['id']))
    if item['kind'] == 'choice':
        shown = [o.replace('_', ' ').upper() for o in item['options']]   # as emitted
        return float(shown.index(d.upper())) if d is not None else 0.0
    if item['kind'] == 'level':
        return float(d) if d is not None else 0.5
    return float(d) if d is not None else 0.0


def focus_layers(data):
    return [o['id'][len(FOCUS) + 1:] for o in data['openings']
            if o['kind'] == 'lamp' and o['id'].startswith(FOCUS + '.')]

# **KB ZONE is the firmware's zone code** (kKbZone, 0..11), not a lamp each: the
# code and the program's split points give the layer its keys
# (source/plugin/ZoneTable.h, the case table 0xC02CB230). The four zone lamps
# show the zones the code covers, so the options are named after those zones
# with all three points active; codes 3 and 7 both cover zones 2-3, 10 and 11
# zone 4, and the second of each carries its code. 5, the whole keyboard, is
# the firmware's default.
KB_ZONE = ('piano.zone', 'synth.zone')
KB_ZONE_CODES = ['1', '2', '1-2', '2-3', '1-3', '1-4', '2-4', '2-3 (7)', '3-4', '3', '4', '4 (11)']

CAN_BE_OFF = ('piano.unison', 'synth.unison', 'piano.dyncomp', 'synth.voice', 'synth.vibrato',
              # AMP SIM/EQ with no model is a plain EQ: the art's own state with
              # none of SMALL, JC, TWIN, LP or HP lit (docs/effects-spec.md).
              'amp.type',
              # DELAY's effects and filter both read dark on the art's own off state
              'delay.effects', 'delay.filter',
              # REVERB's colour: neither BRIGHT nor DARK is the plain reverb
              'reverb.color',
              # TIMBRE's off is the firmware's kEq 0, the value most factory
              # pianos store (npno/timbre.hpp); the photograph caught one lit.
              'piano.timbre')

# **Names with no lamp of their own**, Nord's encoding: a name printed between two
# lamps is chosen when both light. DELAY's art prints CHOR, FLAM, VIBE, SPACE, ENS
# beside three lamps and HP, BP, LP beside two. The list is every name in reading
# order; the editor lights a lamp for its own name and for a lampless name next to it.
# A lampless name has nothing to press: the list's cap steps to it, as on the hardware.
def _between():
    import compose_panel as cp
    return cp.BETWEEN


def _pairs(openings, kinds):
    """Stems whose two named caps are both on the panel."""
    found = {}
    for first, second in kinds:
        for id in openings:
            stem, _, leaf = id.rpartition('.')
            if leaf != first or f'{stem}.{second}' not in openings:
                continue
            found[stem] = [first, second]
    return found


def parameters(data):
    """The parameter behind each control, derived from the ids themselves.

    **The panel already encodes its own model in its names**, and reading it
    there beats writing the same thing twice: `piano.select` is a rocker and
    `piano.select.grand` is one of its lamps, so the rocker is a *choice* over
    six named positions. `piano.acoustics.select` is the blank cap that steps
    `piano.acoustics.soft_rel` and its two neighbours — the same shape with the
    stepper spelled `.select`, which is what `stepped()` builds. And a lone
    lamp called `X.lamp` is not a position at all; it is the indicator over the
    cap `X`, so `X` is a toggle and the lamp follows it.

    Three kinds come out of that, and nothing else is a parameter: a **level**
    for a knob or a fader, a **toggle** for a cap that stands alone, a
    **choice** for a stepper and the lamps it walks. Ladders and displays are
    outputs — a ladder shows a level it does not set — and the 32 lamps left
    over are indicators of a choice, not choices.
    """
    openings = {item['id']: item for item in data['openings']}

    columns = {}
    for item in data['openings']:
        if item['kind'] != 'lamp':
            continue
        stem, _, leaf = item['id'].rpartition('.')
        columns.setdefault(stem, []).append(leaf)

    params, consumed = [], set()
    for stem, names in columns.items():
        if names == ['lamp']:
            continue                    # an indicator over a cap, not a list
        stepper = stem if stem in openings else f'{stem}.select'
        # a list may be chosen by one cap per name instead of stepped: FX FOCUS's
        # PIANO and SYNTH caps, `fx.focus.piano.pick`, each pick their own lamp
        picks = [f'{stem}.{n}.pick' for n in names if f'{stem}.{n}.pick' in openings]
        if picks:
            consumed.update(picks)
            stepper = picks[0]
        if stepper not in openings:
            continue
        named = _between().get(stem, names)
        # the lamps must be the order's own names, in its order
        assert [n for n in named if n in names] == names, (stem, names, named)
        options = (['off'] + named) if stem in CAN_BE_OFF else named
        if stem in KB_ZONE:
            options = KB_ZONE_CODES
        label = stem.upper().replace('.', ' ') if picks else openings[stepper].get('label') or stem
        params.append({'id': stem, 'kind': 'choice', 'options': options, 'label': label})
        consumed.add(stepper)
        consumed.update(f'{stem}.{n}' for n in names)

    # **A cap that moves a value is not a parameter.** OCTAVE's two caps shift
    # a note offset up and down; automating "the up cap" is automating a
    # gesture, and a host that recorded it would replay a press rather than a
    # position. So the pair is consumed and what it moves is emitted instead —
    # the same shape as a rocker over its lamp column, two rows above.
    #
    # The pairs are recognised by their own names, which is how the panel
    # already says it: `.up` with `.down`, `.prev` with `.next`. A cap whose
    # partner is missing is not a stepper and stays a toggle.
    for stem, names in _pairs(openings, STEPPERS).items():
        consumed.update(f'{stem}.{n}' for n in names)
        if stem in STEPPED:
            params.append({'id': stem, 'kind': 'choice',
                           'options': STEPPED[stem]['options'],
                           'label': STEPPED[stem]['label']})

    for item in data['openings']:
        if item['id'] in consumed:
            continue
        if item['kind'] in ('knob', 'fader'):
            params.append({'id': item['id'], 'kind': 'level', 'options': [],
                           'label': item.get('label') or item['id']})
        elif item['kind'] == 'button':
            params.append({'id': item['id'], 'kind': 'toggle', 'options': [],
                           'label': item.get('label') or item['id']})

    params += [dict(p) for p in HOST_ONLY]
    have = {p['id'] for p in params}
    for cap, dials in DIALED.items():
        if cap not in have:
            params.append({'id': cap, 'kind': 'toggle', 'options': [], 'label': DIALED_CAP_LABELS[cap]})
            have.add(cap)
        for _, pid, label, options in dials:
            if pid is None or pid in have:
                continue
            params.append({'id': pid, 'kind': 'choice' if options else 'level', 'options': options,
                           'label': label})
            have.add(pid)

    focused = []
    for p in params:
        if p['id'].split('.')[0] in FOCUSED:
            # named for the host, which lists the layers side by side; a section's layers share
            # their part's lists (`base`)
            block = p['id'].split('.')[0].upper().replace('MOD', 'MOD ')
            for section in focus_layers(data):
                base = f'{section}.{p["id"]}'
                focused += [dict(p, id=layered_id(base, l), base=base,
                                 label=f'{section.upper()} {l.upper()} {block} {p["label"]}') for l in LAYERS[section]]
        elif p['id'] in LAYERED:
            # a part with no label of its own is named from its id: `synth.voice` VOICE
            section, _, part = p['id'].partition('.')
            label = p['label'] if p['label'] != p['id'] else part.upper().replace('.', ' ').replace('_', ' ')
            focused += [dict(p, id=layered_id(p['id'], l), base=p['id'], label=f'{section.upper()} {l.upper()} {label}')
                        for l in LAYERS[section]]
        else:
            focused.append(p)
    assert set(LAYERED) <= {p['id'] for p in params}, set(LAYERED) - {p['id'] for p in params}
    params = focused
    params.sort(key=lambda p: p['id'])
    return params


def emit(data, palette):
    import compose_panel as cp
    w_mm, h_mm = data['panel_mm']
    out = [
        '// Generated by tools/emit_layout.py from the composed panel — do not',
        '// edit. Regenerate after any change to tools/compose_panel.py:',
        '//',
        '//     python tools/compose_panel.py && python tools/emit_layout.py',
        '//',
        '// The same rows the punch list and the mockup are built from, so the',
        '// plugin cannot disagree with the drawing about where a control is.',
        '// Millimetres throughout. An opening\'s x and y are its **centre** —',
        '// a hole is drilled about a point — and a plate\'s, a legend\'s and a',
        '// band\'s are their **top-left**, which is what a rectangle is drawn',
        '// from. That is the punch list\'s own convention, not a second one.',
        '',
        '#pragma once',
        '',
        '#include <cstddef>',
        '',
        'namespace nordvst::panel {',
        '',
        'enum class Kind {',
    ]
    out += [f'    {k},' for k in KINDS]
    out += [
        '};',
        '',
        'struct Rgb {',
        '    unsigned char r, g, b;',
        '};',
        '',
        'struct Opening {',
        '    const char* id;',
        '    Kind kind;',
        '    float x, y;          // centre, mm from the sheet\'s top left',
        '    float width, height; // mm; a diameter twice over when round',
        '    const char* label;',
        '    const char* tint;    // a cap\'s colour, or "" where it has none',
        '    int segments;        // a ladder\'s cells, 0 for everything else',
        '    const char* shape;   // "round", or "tri-l"/"tri-r" on a rocker',
        '};',
        '',
        'struct Plate {',
        '    const char* id;',
        '    float x, y, width, height;   // top left',
        '};',
        '',
        'struct Legend {',
        '    const char* text;',
        '    float x, y, width, height;   // the ink rectangle, top left',
        '    float cap;                   // cap height in mm, not an em',
        '    bool bold;',
        '    float track;',
        '    bool pale;                   // set on a tab: dark ink, not light',
        '};',
        '',
        'struct Tab {',
        '    const char* id;',
        '    float x, y, width, height;   // top left',
        '};',
        '',
        'struct Band {',
        '    const char* id;',
        '    float x, y, width, height;   // top left',
        '};',
        '',
        '// A section reproduced from a flat-art asset: the painter blits the image',
        '// into the rect instead of drawing composed parts. LAYER EFFECTS uses this.',
        'struct ArtPanel {',
        '    const char* id;',
        '    float x, y, width, height;   // top left, mm',
        '    const char* asset;           // file under content/skin/rendered/',
        '};',
        '',
        f'inline constexpr float kPanelWidthMm = {w_mm:.4f}f;',
        f'inline constexpr float kPanelHeightMm = {h_mm:.4f}f;',
        '',
        '// What the mockup renders at 1x, and the only reason a pixel appears',
        '// in this file at all: a window that opens at some other scale is',
        '// still correct, it is simply not the size the legends were judged at.',
        'inline constexpr float kPixelsPerMm = 2.0f;',
        '',
        f'inline constexpr float kLegendCapMm = {data["legend_cap_mm"]:.4f}f;',
        '',
        "// Where a block's title sits inside its own rectangle. The rule round",
        '// a compound group is broken at that height, so both painters need it.',
        f'inline constexpr float kBoxTitleTopMm = {cp.BOX_TITLE_TOP:.4f}f;',
        '',
        "// **The program window's furniture, stated by the composer.** Both",
        "// painters draw it and `painter_check` compares them pixel for pixel,",
        "// so it is published rather than repeated: a table written twice is a",
        "// disagreement waiting for someone to edit one copy.",
        f'inline constexpr int kBrowserRows = {cp.BROWSER_ROWS};',
        f'inline constexpr int kBrowserSelected = {cp.BROWSER_SELECTED};',
        f'inline constexpr int kBrowserColumnCount = {len(cp.BROWSER_COLUMNS)};',
        'inline constexpr float kBrowserColumns[] = {'
        + ', '.join(f'{v:.4f}f' for v in cp.BROWSER_COLUMNS) + '};',
        'inline constexpr const char* kBrowserHeader[] = {'
        + ', '.join(cstr(v) for v in cp.BROWSER_HEADER) + '};',
        '',
        "// The envelope window's resting pose: attack, decay and release as",
        '// shares of its width, and where decay lands as a share of its height.',
        'inline constexpr float kEnvelopePose[] = {'
        + ', '.join(f'{v:.4f}f' for v in cp.ENVELOPE_POSE) + '};',
        f'inline constexpr float kEnvelopeSustain = {cp.ENVELOPE_SUSTAIN:.4f}f;',
        '',
    ]

    for name, rgb in palette:
        out.append(f'inline constexpr Rgb k{name}{{{rgb[0]}, {rgb[1]}, '
                   f'{rgb[2]}}};')
    out.append('')

    openings = data['openings']
    out.append('inline constexpr Opening kOpenings[] = {')
    for item in openings:
        w, h = size_of(item)
        out.append(
            f'    {{{cstr(item["id"])}, Kind::{item["kind"]}, '
            f'{item["x"]:.4f}f, {item["y"]:.4f}f, {w:.4f}f, {h:.4f}f, '
            f'{cstr(item.get("label") or "")}, '
            f'{cstr(item.get("tint") or item.get("hue") or "")}, '
            f'{int(item.get("segments") or 0)}, '
            f'{cstr(item.get("shape") or "round")}}},')
    out += ['};', '']

    out.append('inline constexpr Plate kPlates[] = {')
    for item in data['boxes']:
        out.append(f'    {{{cstr(item["id"])}, {item["x"]:.4f}f, '
                   f'{item["y"]:.4f}f, {item["w"]:.4f}f, {item["h"]:.4f}f}},')
    out += ['};', '']

    out.append('inline constexpr Tab kTabs[] = {')
    for item in data.get('tabs', []):
        out.append(f'    {{{cstr(item["id"])}, {item["x"]:.4f}f, '
                   f'{item["y"]:.4f}f, {item["w"]:.4f}f, {item["h"]:.4f}f}},')
    out += ['};', '']

    out.append('inline constexpr Tab kRules[] = {')
    for item in data.get('rules', []):
        out.append(f'    {{{cstr(item["id"])}, {item["x"]:.4f}f, '
                   f'{item["y"]:.4f}f, {item["w"]:.4f}f, {item["h"]:.4f}f}},')
    out += ['};', '']

    out.append('inline constexpr Band kBands[] = {')
    for item in data['panels']:
        out.append(f'    {{{cstr(item["id"])}, {item["x"]:.4f}f, '
                   f'{item["y"]:.4f}f, {item["w"]:.4f}f, {item["h"]:.4f}f}},')
    out += ['};', '']

    out.append('inline constexpr ArtPanel kArtPanels[] = {')
    for item in data.get('artpanels', []):
        out.append(f'    {{{cstr(item["id"])}, {item["x"]:.4f}f, '
                   f'{item["y"]:.4f}f, {item["w"]:.4f}f, {item["h"]:.4f}f, '
                   f'{cstr(item["asset"])}}},')
    out += ['};', '']

    out.append('inline constexpr Legend kLegends[] = {')
    for item in data['silkscreen']:
        out.append(
            f'    {{{cstr(item["text"])}, {item["x"]:.4f}f, {item["y"]:.4f}f, '
            f'{item["w"]:.4f}f, {item["h"]:.4f}f, {item["cap"]:.4f}f, '
            f'{"true" if item["bold"] else "false"}, {item["track"]:.4f}f, '
            f'{"true" if str(item.get("owner") or "").endswith(".tab") else "false"}}},')
    out += ['};', '']

    params = parameters(data)
    out += [
        'enum class ParamKind {',
        '    level,      // a knob or a fader, 0 .. 1',
        '    toggle,     // a cap that stands alone, with or without a lamp',
        '    choice,     // a stepper and the lamps it walks',
        '};',
        '',
        'struct Parameter {',
        '    const char* id;             // the id the opening carries',
        '    const char* label;          // what is printed beside it',
        '    ParamKind kind;',
        '    const char* const* options; // choice only, nullptr otherwise',
        '    int optionCount;',
        '    float defaultValue;         // a level 0..1, a toggle 0 / 1, a choice its option index',
        '};',
        '',
    ]
    # a layer's list shares its part's names: `ksynth_voice_options` for the three
    def slug_of(item):
        return item.get('base', item['id']).replace('.', '_')

    listed = set()
    for item in params:
        if item['kind'] != 'choice' or slug_of(item) in listed:
            continue
        listed.add(slug_of(item))
        opts = ', '.join(cstr(o.replace('_', ' ').upper())
                         for o in item['options'])
        out.append(f'inline constexpr const char* k{slug_of(item)}_options[] = '
                   f'{{{opts}}};')
    out.append('')

    out.append('inline constexpr Parameter kParameters[] = {')
    for item in params:
        opts = f'k{slug_of(item)}_options' if item['kind'] == 'choice' else 'nullptr'
        out.append(f'    {{{cstr(item["id"])}, {cstr(item["label"])}, '
                   f'ParamKind::{item["kind"]}, {opts}, '
                   f'{len(item["options"])}, {default_of(item)!r}f}},')
    out += ['};', '']
    out += [
        '// Blocks whose parts edit the layer FX FOCUS lights: part `mod2.rate` moves',
        '// `<section>.<layer>.mod2.rate`, the section being the focus option\'s name in lower case.',
        f'inline constexpr const char* kFocusParameter = {cstr(FOCUS)};',
        'inline constexpr const char* kFocusLayers[] = {'
        + ', '.join(cstr(l) for l in focus_layers(data)) + '};',
        'inline constexpr const char* kFocusedBlocks[] = {'
        + ', '.join(cstr(b) for b in FOCUSED) + '};',
        '',
        '// SYNTH\'s FX parts (ticket 21): FX FOCUS on SYNTH edits the layer the FX layer focus names,',
        '// `synth.<layer>.mod2.rate`; GROUP and the GLOBAL flags of DELAY, COMP and REVERB.',
        f'inline constexpr const char* kSynthFxFocusParameter = {cstr(SYNTH_FX_FOCUS)};',
        f'inline constexpr const char* kSynthFxGroupParameter = {cstr(SYNTH_FX_GROUP)};',
        '// FILTER\'s, the LFO\'s and the arpeggiator\'s GROUP, in this order (patch-nav ticket 18).',
        'inline constexpr const char* kSynthGroupParameters[] = {' + ', '.join(cstr(g) for g in SYNTH_GROUPS) + '};',
        f'inline constexpr const char* kKbHoldParameter = {cstr(KB_HOLD)};',
        f'inline constexpr const char* kPianoSectionParameter = {cstr(PIANO_SECTION)};   // PIANO ON',
        f'inline constexpr const char* kSynthSectionParameter = {cstr(SYNTH_SECTION)};   // SYNTH ON',
        'inline constexpr const char* kFxGlobalParameters[] = {' + ', '.join(cstr(g) for g in FX_GLOBAL) + '};',
        '',
        '// SYNTH\'s parts that edit the layer SYNTH FOCUS chooses: part `synth.filter.freq` moves',
        '// `synth.<layer>.filter.freq`, the layer the focus option\'s name in lower case (ticket 19).',
        f'inline constexpr const char* kSynthFocusParameter = {cstr(SYNTH_FOCUS)};',
        'inline constexpr const char* kSynthLayers[] = {' + ', '.join(cstr(l) for l in SYNTH_LAYERS) + '};',
        'inline constexpr const char* kSynthLayered[] = {',
        *[f'    {cstr(i)},' for i in SYNTH_LAYERED],
        '};',
        '',
        '// PIANO\'s, as SYNTH\'s: its layers, the focus its parts follow, its FX layer focus and GROUP',
        '// (two-pianos ticket 02).',
        f'inline constexpr const char* kPianoFocusParameter = {cstr(PIANO_FOCUS)};',
        f'inline constexpr const char* kPianoFxFocusParameter = {cstr(PIANO_FX_FOCUS)};',
        f'inline constexpr const char* kPianoFxGroupParameter = {cstr(PIANO_FX_GROUP)};',
        'inline constexpr const char* kPianoLayers[] = {' + ', '.join(cstr(l) for l in PIANO_LAYERS) + '};',
        'inline constexpr const char* kPianoLayered[] = {',
        *[f'    {cstr(i)},' for i in PIANO_LAYERED],
        '};',
        '',
        '// Dials a cap takes over: while toggle `cap` is on, part `dial` moves `param`.',
        'struct DialContext {',
        '    const char* cap;',
        '    const char* dial;',
        '    const char* param;',
        '};',
        'inline constexpr DialContext kDialContexts[] = {',
    ] + [f'    {{{cstr(cap)}, {cstr(dial)}, {cstr(pid) if pid else "nullptr"}}},'
         for cap, dials in DIALED.items() for dial, pid, _, _ in dials] + [
        '};',
        '',
        '// The pages a cap turns through on its next press, its own first; "none" is the AMP\'s envelope.',
        'struct DialPage {',
        '    const char* head;',
        '    const char* page;',
        '};',
        'inline constexpr DialPage kDialPages[] = {',
    ] + [f'    {{{cstr(head)}, {cstr(page)}}},' for head, pages in DIALED_PAGES.items() for page in pages] + [
        '};',
        '',
    ]

    # Counts as constants rather than as `std::size` at every use: the test
    # that guards this header against the JSON drifting compares numbers, and a
    # number it can name is a better failure message than a template deduction.
    out += [
        f'inline constexpr std::size_t kOpeningCount = {len(openings)};',
        f'inline constexpr std::size_t kPlateCount = {len(data["boxes"])};',
        f'inline constexpr std::size_t kBandCount = {len(data["panels"])};',
        f'inline constexpr std::size_t kArtPanelCount = '
        f'{len(data.get("artpanels", []))};',
        f'inline constexpr std::size_t kLegendCount = '
        f'{len(data["silkscreen"])};',
        f'inline constexpr std::size_t kParameterCount = {len(params)};',
        '',
        '// The parameters no control of the panel draws (HOST_ONLY): the host lists them.',
        'inline constexpr const char* kHostOnly[] = {'
        + ', '.join(cstr(i) for p in HOST_ONLY
                    for i in ([layered_id(p['id'], l) for l in layers_of(p['id'])] if p['id'] in LAYERED else [p['id']]))
        + '};',
        '',
        '}  // namespace nordvst::panel',
        '',
    ]
    return '\n'.join(out)


def main():
    args = sys.argv[1:]
    paths = [a for a in args if not a.startswith('--')]
    source = Path(paths[0]) if paths else DEFAULT_IN
    target = Path(paths[1]) if len(paths) > 1 else DEFAULT_OUT

    data = json.loads(source.read_text(encoding='utf-8'))

    # Imported rather than copied: the colours are measured in one file and
    # this is not it.
    sys.path.insert(0, str(ROOT / 'tools'))
    import compose_panel as cp
    palette = [('Body', cp.RED), ('Plate', cp.SLATE), ('Pale', cp.PALE),
               ('Rule', cp.RULE), ('Seam', cp.SEAM), ('Catch', cp.CATCH),
               ('Bar', cp.BAR), ('InkLight', cp.INK_LIGHT),
               ('InkDark', cp.INK_DARK),
               ('CapBlack', cp.CAP_BLACK), ('CapRed', cp.CAP_RED),
               ('CapLight', cp.CAP_LIGHT), ('CapCut', cp.CAP_CUT),
               ('CapChamfer', cp.CAP_CHAMFER), ('KnobBody', cp.KNOB_BODY),
               ('LampOff', cp.LAMP_OFF), ('Arrow', cp.ARROW),
               ('MarkOff', cp.MARK_OFF), ('MarkOn', cp.MARK_ON),
               ('FaderSlot', cp.FADER_SLOT), ('FaderCap', cp.FADER_CAP),
               ('LadderOn', cp.LADDER_ON), ('LadderOff', cp.LADDER_OFF),
               ('DisplayInk', cp.DISPLAY_INK), ('DisplayRule', cp.DISPLAY_RULE),
               ('DisplayRow', cp.DISPLAY_ROW), ('DisplayHead', cp.DISPLAY_HEAD)]

    text = emit(data, palette)

    # `--check` is what stops the header rotting: it is generated, so the only
    # way it can be wrong is being older than the table, and the only way
    # anyone would find out is a control appearing in the wrong place.
    if '--check' in args:
        current = target.read_text(encoding='utf-8') if target.exists() else ''
        if current != text:
            print(f'  {target.name} is stale — regenerate it:')
            print('      python tools/compose_panel.py && '
                  'python tools/emit_layout.py')
            return 1
        print(f'  {target.name} matches the composed panel')
        return 0

    target.write_text(text, encoding='utf-8')
    params = parameters(data)
    kinds = {}
    for item in params:
        kinds[item['kind']] = kinds.get(item['kind'], 0) + 1
    print(f'  {len(data["openings"])} openings, {len(data["boxes"])} plates, '
          f'{len(data["panels"])} bands, {len(data["silkscreen"])} legends')
    print(f'  {len(params)} parameters — '
          + ', '.join(f'{n} {k}' for k, n in sorted(kinds.items())))
    print(f'  panel {data["panel_mm"][0]:.0f} x {data["panel_mm"][1]:.0f} mm')
    print(f'  -> {target}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
