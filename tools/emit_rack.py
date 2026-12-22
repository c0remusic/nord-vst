"""Emit source/plugin/RackLayout.h: the Blender rack's parts and what each one moves.

The rack (`.scratch/stage4-3d/mod1/parts/`, the design session's handoff of
2026-11-29) is the plugin's panel: a rendered background, sprites drawn over it,
and `manifest.json` placing every part in the background's pixels. The manifest's
own names were guessed from the nearest legend; what each part *does* is decided
here, by its position in the manifest's lists, read off a numbered picture of the
rack (`tools/emit_rack.py --annotate` writes one).

A part bound to nothing is drawn and stays inert: the functions the plugin has no engine for yet.

    py -3.13 -I tools/emit_rack.py            # writes RackLayout.h
    py -3.13 -I tools/emit_rack.py --check    # fails if RackLayout.h is stale
    py -3.13 -I tools/emit_rack.py --install  # copies the parts into content/rack/
"""

import json
import pathlib
import shutil
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
PARTS = ROOT / '.scratch' / 'stage4-3d' / 'mod1' / 'parts'
OUT = ROOT / 'source' / 'plugin' / 'RackLayout.h'
CONTENT = ROOT / 'content' / 'rack'

# --- what the parts move -------------------------------------------------------------------
# An id of a block FX FOCUS points (kFocusedBlocks: `mod1.rate`) is the lit layer's
# parameter, `piano.mod1.rate` or `synth.mod1.rate` (PanelGesture.h focusedId).

KNOBS = {
    2: 'synth.glide', 5: 'synth.osc.ctrl', 6: 'synth.osc.env.amt', 7: 'synth.filter.freq',
    8: 'synth.filter.res', 9: 'synth.filter.env', 10: 'master.level',
    11: 'mod1.rate', 12: 'mod1.amount', 13: 'mod2.rate', 14: 'mod2.amount',
    15: 'amp.drive', 16: 'amp.freq', 17: 'amp.bass', 18: 'amp.mid', 19: 'amp.treble',
    20: 'delay.tempo', 21: 'delay.feedback', 22: 'delay.mix', 23: 'comp.amount', 24: 'reverb.mix',
    3: 'synth.lfo.amount', 4: 'synth.lfo.rate',   # LFO MOD AMT and RATE/TIME (ticket 13)
    0: 'synth.arp.rate', 1: 'synth.arp.range',    # arpeggiator RATE/TIME and RANGE (ticket 14)
}
FADERS = {0: 'piano.a.level', 1: 'piano.b.level', 2: 'synth.a.level', 3: 'synth.b.level', 4: 'synth.c.level'}

# The three dials under the SYNTH display (encoders 1..3) are contextual: dial 0, 1, 2.
# Encoder 0 (PIANO SELECT's LIST) steps the piano, encoder 4 (PROGRAM) the program.
ENCODERS = {0: 'piano', 1: 0, 2: 1, 3: 2, 4: 'program'}   # a dial's index, or what it steps

# Buttons: (action, target[, extra]).
#   toggle p      flips toggle p
#   layer p       a PIANO or SYNTH layer's button, p its ON: a press focuses the layer, a hold flips p;
#                 its section off, a press turns the section on with this layer alone
#   step p [cap]  steps choice p on, wrapping; and lights `cap`, as context does
#   down/up p     steps choice p back / on, stopping at the ends
#   pick p opt    sets choice p to option opt
#   count p1 p2   steps through the toggles p1, p2 as a binary count (p1 the low bit)
#   context cap   lights the cap that gives the display's dials to its context, and
#                 puts out the other caps (kDialContexts); 'none' puts them all out
#   pageBack / pageOn / store   the program keys PAGE (BANK with Shift) and STORE (no parameter)
#   pianotype     PIANO SELECT's TYPE: a piano of the next type (no parameter)
BUTTONS = {
    1: ('count', 'piano.acoustics.soft_rel', 'piano.acoustics.string_res'),
    2: ('step', 'piano.unison'), 3: ('step', 'piano.touch'), 4: ('step', 'piano.dyncomp'),
    5: ('pianotype',), 6: ('down', 'piano.octave'), 7: ('up', 'piano.octave'),
    8: ('layer', 'piano.a.on'), 9: ('layer', 'piano.b.on'), 10: ('step', 'piano.timbre'),
    12: ('step', 'synth.mode'), 14: ('step', 'synth.voice'),
    18: ('down', 'synth.octave'), 19: ('up', 'synth.octave'),
    22: ('context', 'synth.osc.env'), 23: ('context', 'synth.filter.edit'), 24: ('context', 'synth.fenv'),
    25: ('context', 'none'), 26: ('step', 'synth.unison'), 15: ('step', 'synth.vibrato'),
    16: ('step', 'synth.lfo.wave', 'synth.lfo.menu'), 20: ('step', 'synth.lfo.dest'),   # LFO WAVEFORM, destination
    28: ('layer', 'synth.a.on'), 29: ('layer', 'synth.b.on'), 30: ('layer', 'synth.c.on'),
    33: ('context', 'synth.waveform'),
    35: ('toggle', 'morph.wheel'), 36: ('toggle', 'morph.at'), 37: ('toggle', 'morph.ctrlped'),
    38: ('toggle', 'split.on'), 39: ('clock',), 40: ('toggle', 'transp.on'),
    41: ('list', 'presets.piano'), 42: ('list', 'presets.synth'),
    43: ('pageBack',), 44: ('pageOn',), 45: ('toggle', 'plugin.bypass'), 46: ('store',),
    47: ('step', 'mod1.type'), 48: ('step', 'mod2.type'), 49: ('step', 'amp.type'),
    50: ('step', 'delay.effects'), 52: ('step', 'delay.filter'), 53: ('step', 'reverb.color'),
    54: ('step', 'reverb.type'), 56: ('pick', 'fx.focus', 'PIANO'), 57: ('pick', 'fx.focus', 'SYNTH'),
    58: ('toggle', 'delay.on'), 59: ('toggle', 'comp.on'), 60: ('toggle', 'reverb.on'),
    62: ('toggle', 'mod1.on'), 63: ('toggle', 'mod2.on'), 64: ('toggle', 'amp.on'),
    # the arpeggiator (ticket 14): the mode cap under the POLY and ARP lamps (the manifest names it
    # PATTERN, its Shift function) steps ARP, POLY; KB HOLD and ARP RUN flip
    13: ('step', 'synth.arp.mode'), 17: ('toggle', 'synth.kb.hold'), 27: ('toggle', 'synth.arp.run'),
    21: ('context', 'synth.pitch'),   # PITCH / SMP: the dials' PITCH and FINE (ticket 24)
    0: ('toggle', 'piano.section.on'), 11: ('toggle', 'synth.section.on'),
    31: ('context', 'synth.arp.menu'), 32: ('context', 'synth.vib.menu'),
    55: ('toggle', 'fx.on'),   # LAYER EFFECTS ON (patch-nav ticket 26)
    51: ('tap', 'delay.analog'),   # DELAY's TAP/SET, and the toggle its Shift flips
    61: ('follow',),   # FOLLOW FOCUS, and ALL FX OFF with Shift
    34: ('toggle', 'synth.filter.on'),
}

# Lamps: (kind, target[, options]). Kinds:
#   none p        dark, a click does nothing: toggle p's function is not built, its value stays the program's
#   on p [cap]    lit while toggle p is on; a click flips it (a Shift function's lamp), and shows cap's
#                 page as it goes on. A choice p is on off its first option, and goes on to its second
#   typed p o..   a unit's VARIATION p, under the word its TYPE gives it: as `on`, while TYPE is one of o
#   show p        lit while toggle p is on; not clickable (the lamp over a cap)
#   show p [q]    lit while level p is off 0 and toggle q is on; not clickable
#   option p o    lit while choice p is on one of the options o (a click steps nothing)
#   pick p o      as option, and a click sets p to o
#   step p o      as option, and a click steps p (the two VELOCITY lamps of AMP)
#   list w        lit while the MENU display lists w (programs, pianos, samples); a click opens or
#                 closes that list
#   zone p o      as pick, and a click on the lit lamp sets p back to its first option (OFF)
#   kbzone p u    zone u (1..4) of KB ZONE code p, lit as ZoneTable.h's lamps(); a click puts p
#                 on that zone alone, a click on the only lit lamp back on the whole keyboard
#   context cap   lit while cap has the dials ('none': while no cap has them); a click is a press of cap
#   morph p       lit while a Morph moves p (manual p. 39, "lit with a green light after a morph source has
#                 been assigned to the parameter"), in green whatever the manifest's lamp; not clickable
#   action f      never lit: a click does function f at once ('morph.clear': the Morphs of the MORPH
#                 ASSIGN sources whose key is lit; 'fx.off': RackGesture.h allFxOff; 'sound.init': SoundInit.h)
#   page g        lit while page g ('piano.info', 'split', 'clock') is open on the MENU display; a click opens or
#                 closes it ('clock', the MASTER CLOCK page: a press of TAP/SET)
#   split p u     lit while split p is on and its point u (1 Low, 2 Mid, 3 High) is in use; not clickable
#   follow        lit while FOLLOW FOCUS is on, a setting and no parameter (Settings.h followFx); a click does nothing
#   fxlayer p o   layer o's lamp over a section's FX FOCUS: lit while FX FOCUS is on the section and
#                 its FX layer focus p is on o, or its GROUP is on (manual p. 48: "In Group mode all
#                 LEDs for that Section are lit"); a click sets nothing
#   layer p       a layer's lamp: as show, dark with its section's ON; the focused layer's blinks while another of its section
#                 is on (manual p. 27: "the focused Layer is indicated by a blinking LED")
LAMPS = {
    # PIANO
    0: ('layer', 'piano.a.on'), 1: ('layer', 'piano.b.on'), 5: ('none', 'piano.acoustics.string_res'),
    6: ('none', 'piano.acoustics.ped_noise'), 7: ('option', 'piano.touch', ['LIGHT', 'MED']),
    8: ('on', 'piano.pedal.sustped'), 9: ('option', 'fx.focus', ['PIANO']),
    10: ('show', 'piano.acoustics.soft_rel'), 11: ('option', 'piano.unison', ['2', '3']),
    12: ('option', 'piano.unison', ['1', '3']), 13: ('option', 'piano.touch', ['LIGHT', 'HEAVY']),
    14: ('option', 'piano.dyncomp', ['2', '3']), 15: ('option', 'piano.dyncomp', ['1', '3']),
    16: ('on', 'piano.pedal.pstick'),
    17: ('option', 'piano.timbre', ['BRIGHT', 'DYNO 1']), 18: ('option', 'piano.timbre', ['MID', 'DYNO 1', 'DYNO 2']),
    19: ('option', 'piano.timbre', ['SOFT', 'DYNO 2']),
    4: ('show', 'piano.section.on'),
    # KB ZONE, the four lamps under OCTAVE SHIFT, zones 1 to 4 left to right: what the zone code
    # covers under the program's split points (source/plugin/ZoneTable.h)
    2: ('kbzone', 'piano.zone', ['1']), 3: ('kbzone', 'piano.zone', ['2']),
    20: ('kbzone', 'piano.zone', ['3']), 21: ('kbzone', 'piano.zone', ['4']),
    83: ('kbzone', 'synth.zone', ['1']), 84: ('kbzone', 'synth.zone', ['2']),
    24: ('kbzone', 'synth.zone', ['3']), 25: ('kbzone', 'synth.zone', ['4']),
    # SYNTH
    26: ('option', 'fx.focus', ['SYNTH']), 27: ('layer', 'synth.a.on'), 28: ('layer', 'synth.b.on'),
    29: ('layer', 'synth.c.on'), 33: ('show', 'synth.section.on'), 30: ('pick', 'synth.mode', ['ANALOG']), 31: ('context', 'none'),
    35: ('on', 'synth.pedal.sustped'), 36: ('on', 'synth.pedal.pstick'), 37: ('pick', 'synth.mode', ['SAMPLES']),
    45: ('context', 'synth.waveform'), 47: ('option', 'synth.voice', ['MONO']),
    48: ('option', 'synth.voice', ['LEGATO']), 67: ('on', 'synth.osc.env.pitch'),
    # LFO destination: OSC PITCH's lamp (64), OSC CTRL's (65), FILTER's name between them lights both
    # (read off the background's positions; the manifest's names for them are guessed, and 61 is
    # MOD AMT's). The cap steps the firmware's order (the ARM's kLFODst), OFF, OSC CTRL, PITCH, FILTER
    64: ('option', 'synth.lfo.dest', ['PITCH', 'FILTER']), 65: ('option', 'synth.lfo.dest', ['OSC CTRL', 'FILTER']),
    # VIBRATO, as the rack and the Stage 4 print it: WHL, DLY, ON from the top, A.T. between the first
    # two lamps and PED between the last two
    49: ('option', 'synth.vibrato', ['WHEEL', 'AT']), 50: ('option', 'synth.vibrato', ['DLY', 'AT', 'PEDAL']),
    51: ('option', 'synth.vibrato', ['ON', 'PEDAL']),
    32: ('show', 'synth.filter.on'),
    # the arpeggiator (ticket 14): ARP and POLY over the mode cap show the mode, KB HOLD and ARP RUN
    # their caps, MENU (43) its menu; EXCLUDE and KB SYNC are the focused layer's (patch-nav ticket 20)
    34: ('option', 'synth.arp.mode', ['ARP']), 40: ('option', 'synth.arp.mode', ['POLY']),
    38: ('morph', 'synth.arp.rate'), 42: ('morph', 'synth.arp.range'),
    61: ('morph', 'synth.lfo.amount'), 62: ('morph', 'synth.lfo.rate'), 68: ('morph', 'synth.osc.ctrl'),
    71: ('morph', 'synth.osc.env.amt'), 76: ('morph', 'synth.filter.env'), 77: ('morph', 'synth.filter.freq'),
    78: ('morph', 'synth.filter.res'),
    23: ('page', 'piano.info'), 46: ('action', 'sound.init'), 55: ('show', 'synth.kb.hold'), 56: ('show', 'synth.arp.run'),
    57: ('on', 'synth.kb.exclude'), 58: ('on', 'synth.arp.kbsync'),
    # SECTION, the Stage 4's GROUP of FILTER, the LFO and the arpeggiator (manual pp. 32, 34, 35; ticket 18)
    73: ('on', 'synth.filter.group'), 60: ('on', 'synth.lfo.group'), 44: ('on', 'synth.arp.group'),
    43: ('context', 'synth.arp.menu'), 52: ('context', 'synth.vib.menu'),
    41: ('on', 'synth.arp.pattern', ['synth.arp.menu2']),   # PATTERN, Shift + mode (the manifest names it VOICE)
    85: ('context', 'synth.panning.menu'),
    86: ('list', 'samples'), 87: ('list', 'samples'), 22: ('list', 'pianos'), 104: ('list', 'programs'),
    79: ('step', 'synth.ampenv.vel', ['1', '3']), 80: ('step', 'synth.ampenv.vel', ['2', '3']),   # both lit at 3, ASSUMED
    59: ('context', 'synth.lfo.menu'),   # over the LFO's WAVEFORM (the manifest names it PAN)
    # LO / HI, Shift + VOICE: a click picks one, a click on the lit one goes back to LAST
    53: ('zone', 'synth.voice.prio', ['LO']), 54: ('zone', 'synth.voice.prio', ['HI']),
    66: ('context', 'synth.pitch'),   # over PITCH / SMP (the manifest names it LIST)
    69: ('context', 'synth.osc.env'), 70: ('on', 'synth.osc.env.vel'), 72: ('context', 'synth.filter.edit'),
    74: ('context', 'synth.fenv'), 75: ('step', 'synth.filter.vel', ['ON']),
    81: ('option', 'synth.unison', ['2', '3']), 82: ('option', 'synth.unison', ['1', '3']),
    # MENU
    93: ('split', 'split.on', ['1']), 88: ('split', 'split.on', ['2']), 94: ('split', 'split.on', ['3']),
    95: ('page', 'split'), 100: ('page', 'store.as'), 89: ('show', 'morph.wheel'), 90: ('show', 'morph.at'),
    91: ('show', 'morph.ctrlped'), 92: ('action', 'morph.clear'), 96: ('page', 'clock'), 97: ('show', 'transp.on'),
    98: ('on', 'plugin.panic'), 101: ('list', 'presets.piano'), 102: ('list', 'presets.synth'),
    106: ('show', 'plugin.bypass'),
    # LAYER EFFECTS
    111: ('follow', None),   # FOLLOW FOCUS
    107: ('fxlayer', 'synth.fx.focus', ['A']), 108: ('fxlayer', 'synth.fx.focus', ['B']),
    109: ('fxlayer', 'synth.fx.focus', ['C']),
    151: ('fxlayer', 'piano.fx.focus', ['A']), 152: ('fxlayer', 'piano.fx.focus', ['B']),
    154: ('on', 'piano.fx.group'), 155: ('on', 'synth.fx.group'),   # GROUP (manual p. 48), the panel's SECTION
    118: ('show', 'fx.on'),   # LAYER EFFECTS ON
    # GLOBAL, a Shift function (Shift + ON, manual p. 48): the Stage 4 prints DELAY's, COMP's and REVERB's;
    # MOD 1's, MOD 2's and AMP's are this panel's own (docs/effects-spec.md).
    141: ('on', 'fx.global.delay'), 145: ('on', 'fx.global.comp'), 150: ('on', 'fx.global.reverb'),
    157: ('on', 'fx.global.mod1'), 158: ('on', 'fx.global.mod2'), 159: ('on', 'fx.global.amp'),
    # ON over DRIVE: "The Drive LED indicates that the overdrive is active" (manual p. 51)
    126: ('show', 'amp.drive', ['amp.on']),
    # the morphable knobs' lamps
    119: ('morph', 'mod1.rate'), 120: ('morph', 'mod1.amount'), 123: ('morph', 'mod2.rate'),
    124: ('morph', 'mod2.amount'), 127: ('morph', 'amp.drive'), 128: ('morph', 'amp.freq'),
    133: ('morph', 'delay.feedback'), 134: ('morph', 'delay.tempo'), 140: ('morph', 'delay.mix'),
    149: ('morph', 'reverb.mix'),
    153: ('action', 'fx.off'), 112: ('show', 'mod1.on'), 113: ('show', 'mod2.on'),
    114: ('show', 'amp.on'), 115: ('option', 'delay.filter', ['LP', 'BP']), 116: ('show', 'delay.on'),
    117: ('show', 'reverb.on'), 122: ('typed', 'mod1.variation', ['APAN', 'TREM', 'RM', 'AWAH']), 125: ('on', 'mod2.variation'),
    129: ('typed', 'amp.variation', ['SMALL', 'JC', 'TWIN']), 130: ('option', 'delay.effects', ['CHOR', 'FLAM']),
    131: ('option', 'delay.effects', ['VIBE', 'FLAM', 'SPACE']), 132: ('option', 'delay.effects', ['ENS', 'SPACE']),
    136: ('option', 'delay.filter', ['HP', 'BP']), 137: ('on', 'delay.variation'),
    138: ('on', 'delay.pingpong'), 139: ('on', 'delay.analog'),
    142: ('meter', None), 143: ('on', 'comp.fast'),   # ACTIVE: lit by the audio, not a parameter
    144: ('show', 'comp.on'), 146: ('pick', 'reverb.color', ['BRIGHT']), 147: ('pick', 'reverb.color', ['DARK']),
    148: ('on', 'reverb.variation'),
    156: ('typed', 'mod1.variation', ['WAH', 'PUMP']),   # PED (manual p. 49)
    # MST CLK, Shift + a RATE or TEMPO knob (manual pp. 34, 36, 49, 51): the Master Clock's subdivisions (ticket 21)
    39: ('on', 'synth.arp.mstclk'),
    63: ('on', 'synth.lfo.mstclk'),
    135: ('on', 'delay.mstclk'),
    121: ('on', 'mod1.mstclk'),
}

# The legend of a lamp a click acts on, its ink box on the background in pixels: a click on the words is
# a click on the lamp. Measured on background.jpg (patch-nav ticket 13), not read by eye.
LABELS = {
    8: (106, 800, 205, 817), 16: (297, 800, 372, 817), 22: (605, 1209, 690, 1238),
    30: (2201, 269, 2289, 286), 35: (914, 794, 1013, 811), 36: (1107, 793, 1240, 812), 37: (2201, 219, 2303, 236),
    23: (625, 964, 673, 982), 95: (718, 1660, 807, 1677), 41: (2643, 412, 2736, 429), 46: (2234, 712, 2310, 753), 153: (1452, 1691, 1562, 1705), 53: (2436, 738, 2459, 755), 54: (2523, 738, 2540, 755), 67: (1840, 985, 1987, 1002),
    70: (2107, 985, 2211, 1002), 75: (2580, 985, 2684, 1002), 79: (3004, 970, 3110, 992), 85: (1299, 779, 1357, 796),
    73: (2365, 986, 2457, 1002), 60: (1309, 979, 1401, 994), 44: (3042, 418, 3133, 433),
    57: (904, 1015, 1002, 1034), 58: (1097, 1015, 1191, 1034),
    86: (1816, 759, 1855, 776), 87: (2073, 760, 2112, 776), 92: (261, 1647, 427, 1665), 98: (1193, 1647, 1260, 1664), 100: (169, 1977, 303, 1995), 104: (1129, 1971, 1206, 1998),
    122: (2092, 1713, 2207, 1731), 156: (2271, 1660, 2308, 1677), 125: (2114, 2001, 2229, 2018), 129: (2155, 2294, 2270, 2312),
    137: (2755, 1760, 2871, 1777), 138: (2987, 1873, 3106, 1890), 139: (2534, 1968, 2621, 1985),
    141: (3022, 2031, 3108, 2048), 143: (2533, 2331, 2582, 2348), 145: (2546, 2510, 2631, 2527),
    146: (2762, 2110, 2842, 2127), 147: (2763, 2156, 2819, 2173), 148: (2936, 2330, 3097, 2353),
    150: (3026, 2511, 3111, 2528), 157: (2317, 1705, 2403, 1722), 158: (2317, 1986, 2403, 2003),
    159: (2317, 2502, 2403, 2519), 154: (1462, 2005, 1551, 2019), 155: (1462, 2406, 1551, 2420),
    39: (2439, 412, 2531, 430),
    63: (1346, 1222, 1439, 1240),
    135: (2532, 1730, 2622, 1747),
    121: (1659, 1704, 1749, 1722),
}

# The arrows printed over and under PAGE's two keys, in the background's pixels: each is its key, BANK's with Shift.
KEY_ARROWS = [(1060, 2045, 43, False), (1242, 2045, 44, False), (1060, 2180, 43, True), (1242, 2180, 44, True)]   # x, y, button, Shift

# Arrow selectors: each arrow (row, side) is one option of a choice; None is inert. PIANO SELECT's choice only
# names the types: its arrows show the loaded piano's and load one (RackGesture.h), and move no parameter.
SELECTORS = {
    0: ('piano.select', {(0, -1): 'ELECTRIC', (1, -1): 'UPRIGHT', (2, -1): 'GRAND',
                         (0, 1): 'CLAV', (1, 1): 'DIGITAL', (2, 1): 'MISC'}),
    1: ('mod1.type', {(0, -1): 'RM', (1, -1): 'TREM', (2, -1): 'APAN',
                       (0, 1): 'AWAH', (1, 1): 'WAH', (2, 1): 'PUMP'}),
    2: ('mod2.type', {(0, -1): 'CHOR', (1, -1): 'FLANG', (2, -1): 'PHAS',
                       (0, 1): 'VIBE', (1, 1): 'ENS', (2, 1): 'SPIN'}),
    3: ('amp.type', {(0, -1): 'SMALL', (1, -1): 'JC', (2, -1): 'TWIN',
                      (0, 1): None, (1, 1): 'LP', (2, 1): 'HP'}),
    4: ('reverb.type', {(0, -1): 'ROOM', (1, -1): 'BOOTH', (2, -1): 'SPRING',
                         (0, 1): 'STAGE', (1, 1): 'HALL', (2, 1): 'CATH'}),
}

# What the display's dials move in each context is kDialContexts (tools/emit_layout.py
# DIALED): dial 0, 1, 2 are the parts synth.attack, synth.decay, synth.release there, the
# amp envelope's when no cap is lit.


def cstr(s):
    return 'nullptr' if s is None else '"' + s.replace('\\', '\\\\').replace('"', '\\"') + '"'


def emit(m):
    out = ['#pragma once', '// Generated by tools/emit_rack.py from the Blender rack\'s manifest.json; do not edit.',
           '// Coordinates are pixels of the background (kRackWidth x kRackHeight).', '',
           '#include <cstddef>', '', 'namespace nordvst::rack {', '']
    bg = m['background']
    from PIL import Image
    w, h = Image.open(PARTS / bg).size
    strip = m['sprites']['knob']
    out += [f'inline constexpr float kRackWidth = {w}.0f;', f'inline constexpr float kRackHeight = {h}.0f;',
            f'inline constexpr int kKnobFrame = {strip["frame"]};', f'inline constexpr int kKnobColumns = {strip["columns"]};',
            f'inline constexpr int kKnobFrames = {strip["frames"]};',
            f'inline constexpr float kFaderAnchorX = {m["sprites"]["fader"]["anchor"][0]}.0f;',
            f'inline constexpr float kFaderAnchorY = {m["sprites"]["fader"]["anchor"][1]}.0f;', '']

    out += ['enum class Button { none, toggle, layer, step, down, up, pick, count, context, pageBack, pageOn, list, store, clock, pianotype, tap, follow };',
            'enum class Encoder { none, dial, pianoStep, programStep };',
            'enum class Lamp { none, on, typed, show, option, pick, step, zone, kbzone, context, list, fxlayer, layer, morph, meter, action, page, split, follow };', '',
            'struct Knob { const char* id; float x, y, radius; int frame; const char* param; };',
            'struct Fader { const char* id; float x, y, top, bottom; const char* param; };',
            'struct Ladder { const char* id; int fader; int count; float x[16], y[16]; };',
            'struct EncoderPart { const char* id; float x, y, radius; Encoder kind; int dial; };',
            'struct ButtonPart { const char* id; const char* sprite; float x0, y0, x1, y1; Button action;',
            '                    const char* param; const char* param2; const char* option; };',
            'struct LampPart { const char* id; const char* sprite; float x, y; Lamp kind; const char* param;',
            '                  const char* options[4]; int optionCount; float label[4]; };   // label: x0, y0, x1, y1; zeros for none',
            'struct Arrow { int selector; int row, side; float x, y; const char* option; };',
            'struct KeyArrow { float x, y; int button; bool shift; };',
            'struct Selector { const char* id; const char* param; };',
            'struct Screen { const char* id; float x0, y0, x1, y1; };', '']

    out.append('inline constexpr Knob kKnobs[] = {')
    for i, k in enumerate(m['knobs']):
        out.append(f'    {{{cstr(k["id"])}, {k["at"][0]}f, {k["at"][1]}f, {k["radius"]}.0f, {k["frame"]}, '
                   f'{cstr(KNOBS.get(i))}}},')
    out += ['};', '', 'inline constexpr Fader kFaders[] = {']
    for i, f in enumerate(m['faders']):
        out.append(f'    {{{cstr(f["id"])}, {f["at"][0]}f, {f["at"][1]}f, {f["top"]}f, {f["bottom"]}f, '
                   f'{cstr(FADERS.get(i))}}},')
    out += ['};', '', 'inline constexpr Ladder kLadders[] = {']
    for l in m['ladders']:
        fader = next(i for i, f in enumerate(m['faders']) if f['id'] == l['id'])
        seg = l['segments']
        assert len(seg) <= 16
        xs = ', '.join(f'{p[0]}f' for p in seg)
        ys = ', '.join(f'{p[1]}f' for p in seg)
        out.append(f'    {{{cstr(l["id"])}, {fader}, {len(seg)}, {{{xs}}}, {{{ys}}}}},')
    out += ['};', '', 'inline constexpr EncoderPart kEncoders[] = {']
    for i, e in enumerate(m['encoders']):
        what = ENCODERS.get(i)
        kind = ('dial' if isinstance(what, int) else 'pianoStep' if what == 'piano'
                else 'programStep' if what == 'program' else 'none')
        dial = what if isinstance(what, int) else -1
        out.append(f'    {{{cstr(e["id"])}, {e["at"][0]}f, {e["at"][1]}f, {e["radius"]}.0f, Encoder::{kind}, {dial}}},')
    out += ['};', '', 'inline constexpr ButtonPart kButtons[] = {']
    for i, b in enumerate(m['buttons']):
        x0, y0, x1, y1 = b['rect']
        spec = BUTTONS.get(i)
        act, p, p2, opt = 'none', None, None, None
        if spec:
            act = spec[0]
            if len(spec) > 2 and act in ('count', 'step'):
                p, p2 = spec[1], spec[2]
            elif act == 'pick':
                p, opt = spec[1], spec[2]
            elif len(spec) > 1:
                p = spec[1]
        out.append(f'    {{{cstr(b["id"])}, {cstr(b.get("kind", "key"))}, {x0}f, {y0}f, {x1}f, {y1}f, '
                   f'Button::{act}, {cstr(p)}, {cstr(p2)}, {cstr(opt)}}},')
    out += ['};', '', 'inline constexpr LampPart kLamps[] = {']
    for i, l in enumerate(m['lamps']):
        spec = LAMPS.get(i)
        kind, p, opts = 'none', None, []
        if spec:
            kind, p = spec[0], spec[1]
            opts = spec[2] if len(spec) > 2 else []
        assert len(opts) <= 4
        o = ', '.join(cstr(x) for x in opts) or 'nullptr'
        sprite = 'lamp_' + (l['kind'].replace('red', 'green') if kind == 'morph' else l['kind'])
        out.append(f'    {{{cstr(l["id"])}, {cstr(sprite)}, {l["at"][0]}f, {l["at"][1]}f, '
                   f'Lamp::{kind}, {cstr(p)}, {{{o}}}, {len(opts)}, '
                   f'{{{", ".join(f"{v}.0f" for v in LABELS.get(i, (0, 0, 0, 0)))}}}}},')
    out += ['};', '', 'inline constexpr Selector kSelectors[] = {']
    for i, s in enumerate(m['selectors']):
        out.append(f'    {{{cstr(s["id"])}, {cstr(SELECTORS[i][0])}}},')
    out += ['};', '', 'inline constexpr KeyArrow kKeyArrows[] = {']
    out += [f'    {{{x}.0f, {y}.0f, {b}, {str(shift).lower()}}},' for x, y, b, shift in KEY_ARROWS]
    out += ['};', '', 'inline constexpr Arrow kArrows[] = {']
    for i, s in enumerate(m['selectors']):
        for a in s['arrows']:
            out.append(f'    {{{i}, {a["row"]}, {a["side"]}, {a["at"][0]}f, {a["at"][1]}f, '
                       f'{cstr(SELECTORS[i][1][(a["row"], a["side"])])}}},')
    out += ['};', '', 'inline constexpr Screen kScreens[] = {']
    for s in m['screens']:
        x0, y0, x1, y1 = s['rect']
        out.append(f'    {{{cstr(s["id"])}, {x0}f, {y0}f, {x1}f, {y1}f}},')
    out += ['};', '', '// The sprites, by name.',
            'struct Sprite { const char* name; const char* file; };', 'inline constexpr Sprite kSprites[] = {']
    for name, s in m['sprites'].items():
        out.append(f'    {{{cstr(name)}, {cstr(s["file"])}}},')
    out += ['};', f'inline constexpr const char* kBackground = {cstr(bg)};', '', '}  // namespace nordvst::rack', '']
    return '\n'.join(out)


# The manifest's lists as the bindings were read off them; a renumbered rack fails here.
COUNTS = {'knobs': 25, 'encoders': 5, 'faders': 5, 'buttons': 65, 'lamps': 160, 'selectors': 5}


def verify(m):
    """The bindings against the design session's own reading of the rack: the lists
    have the lengths the indexes were read from, every bound index is in its list, and
    for a button that moves a parameter, the lamps bound to that parameter are the
    lamps the manifest's cycle for that button lights (actions.py), and stand within
    reach of it. Two numberings from two sessions: a shifted index breaks this."""
    problems = []
    for kind, n in COUNTS.items():
        if len(m[kind]) != n:
            problems.append(f'{kind}: {len(m[kind])} in the manifest, {n} when the bindings were read')
    for table, kind in ((KNOBS, 'knobs'), (FADERS, 'faders'), (ENCODERS, 'encoders'), (BUTTONS, 'buttons'),
                        (LAMPS, 'lamps'), (LABELS, 'lamps'), (SELECTORS, 'selectors')):
        problems += [f'{kind} {i}: no such part' for i in table if i >= len(m[kind])]
    from PIL import Image
    background = Image.open(PARTS / m['background']).convert('L')
    for i, (x0, y0, x1, y1) in LABELS.items():   # words reach from side to side of their box: ink in its first and last pixels
        for side in ((x0, y0, x0 + 6, y1 + 1), (x1 - 5, y0, x1 + 1, y1 + 1)):
            dark, light = background.crop(side).getextrema()
            if light - dark < 80:
                problems.append(f'lamp {i}: no words at the side of its label {(x0, y0, x1, y1)}')
    for x, y, b, _ in KEY_ARROWS:
        dark, light = background.crop((x - 7, y - 9, x + 8, y + 10)).getextrema()
        if light - dark < 80:
            problems.append(f'button {b}: no printed arrow at {(x, y)}')
    for i, spec in BUTTONS.items():
        if spec[0] not in ('step', 'toggle', 'layer', 'count') or i >= len(m['buttons']):
            continue
        b = m['buttons'][i]
        cycle = {lamp for state in b.get('cycle') or [] for lamp in state}
        params = set(spec[1:])
        # the manifest's SPLIT lights its middle lamp alone; the plugin, each point in use
        bound = {m['lamps'][j]['id'] for j, l in LAMPS.items()
                 if l[1] in params and j < len(m['lamps']) and (l[0] != 'split' or l[2] == ['2'])}
        if bound and not cycle:
            problems.append(f'button {i} {b["id"]}: lamps bound to {sorted(params)}, but the manifest gives it no cycle')
        elif cycle and bound and bound != cycle:
            problems.append(f'button {i} {b["id"]}: lamps {sorted(bound)} bound to {sorted(params)}, '
                            f'the manifest\'s cycle lights {sorted(cycle)}')
        x0, y0, x1, y1 = b['rect']
        for j, l in LAMPS.items():
            if l[1] in params and j < len(m['lamps']):
                x, y = m['lamps'][j]['at']
                if abs(x - (x0 + x1) / 2) >= 190 or abs(y - (y0 + y1) / 2) >= 190:
                    problems.append(f'lamp {j} for {l[1]} stands out of reach of button {i}')
    return problems


def main():
    m = json.loads((PARTS / 'manifest.json').read_text(encoding='utf-8'))
    problems = verify(m)
    for p in problems:
        print('  BINDING', p)
    if problems:
        sys.exit(1)
    if '--install' in sys.argv:
        CONTENT.mkdir(parents=True, exist_ok=True)
        files = [m['background']] + [s['file'] for s in m['sprites'].values()] + [s['demo'] for s in m['screens']]
        for f in files:
            shutil.copy2(PARTS / f, CONTENT / f)
        print(f'  {len(files)} parts -> {CONTENT}')
        return
    text = emit(m)
    if '--check' in sys.argv:
        ok = OUT.exists() and OUT.read_text(encoding='utf-8') == text
        print('  RackLayout.h matches the manifest' if ok else '  RackLayout.h is stale: run tools/emit_rack.py')
        sys.exit(0 if ok else 1)
    OUT.write_text(text, encoding='utf-8')
    print(f'  -> {OUT}')


if __name__ == '__main__':
    main()
