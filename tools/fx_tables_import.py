"""Copy the Mod 2 firmware law tables from nd-matrix-1 into a C++ header.

    python tools/fx_tables_import.py <nd-matrix-1>/crates/nord-core/src/fx source/fx/mod2_tables.h

Reads Rust constants by name and writes them as C++, per wired kFx2Type: the
instance row, the type words, the dense and joint 0-127 laws; plus the 44 knots
and the PHAS 0 and ENS LFO tables. The data is nd-matrix-1's (PolyForm Noncommercial
1.0.0), captured there from the ARM's writes and the FX image; nothing here
recomputes it.

The row is written as FwLawStage::build leaves it (fw_mod2_law_stage.rs): a
pointer into the row itself is relocated to the context, and the words the ARM
allocates (fix_pointers) are set, so a context built here compares word for
word with one dumped there. Mod2 resolves those words to its context and ring.
A variation (kFx2Type 3) gets its base type's words first, as build() writes
them: a switch from the base type writes only the words that differ.
"""

import re
import subprocess
import sys
from pathlib import Path

HEX = r'0x[0-9a-fA-F]+'
CTX_I1 = 0xB2040      # fw_chorus.rs: where the port's context sits
RING_BASE = 0xB4000
RING2_BASE = 0xB5000  # fw_mod2_run.rs: SPIN's second ring

# kFx2Type -> its spec, as spec() and fix_pointers() have it: the routine, the file and name of
# the row and its relocation base, the type words in the order build() writes them, the laws,
# the words fix_pointers sets, the phase increments (rescaled by F / fs) and delays (fs / F),
# and the words both laws write that are A(amt) R(rate) / R(64) rather than a joint law
# (FLANG's c[-15] is then overwritten by -100 - c[-16]; its laws stay, as nd-matrix-1 has them).
FLANG = dict(routine='Flang', file='data', row='ROW_FLANG', base=0, words=['WORDS_2'],
             amt='AMT_2', rate='RATE_2', joint=None, fix={-17: CTX_I1 - 0x13},
             phase=[-20], delay=[-16, -15], product=[-16, -15])
ENS = dict(routine='Ens', file='boot', row='ROW_ENS', base=0xC129E, words=['WORDS_8'],
           amt='AMT_8', rate='RATE_8', joint=None, fix={}, phase=[-6], delay=[], product=[])
# SPIN's pointer words c[27 .. 29] are its second ring's (build() relocates them there).
SPIN = dict(routine='Spin', file='boot', row='ROW_SPIN', base=0xC1174, words=['WORDS_10'],
            amt='AMT_10', rate='RATE_10', joint=None, fix={o: RING2_BASE for o in (27, 28, 29)},
            phase=[], delay=[], product=[])
# VIBE runs from nd-matrix-1's own stage (fw_vibe_stage.rs): a row of image and
# type words, closed-form laws (vibe.h), no tables. Type 7 runs with type 6's words.
VIBE = dict(routine='Vibe', stage='fw_vibe_stage.rs')
# CHOR's two routines run from nd-matrix-1's fw_mod2.rs, whose row and laws are
# code: chorus.h writes them, and the stage dump checks every word.
CHOR = dict(routine='ChorusSoft', stage='fw_mod2.rs')
TYPES = {
    0: dict(routine='Phas0', file='data', row='ROW_PHAS0', base=0, words=['WORDS_0'],
            amt='AMT_0', rate='RATE_0', joint='JOINT_0', fix={-31: CTX_I1 - 0x17, 26: RING_BASE + 0x100},
            phase=[-32], delay=[], product=[]),
    1: dict(routine='Phas1', file='boot', row='ROW_PHAS1', base=0xB0432, words=['WORDS_1'],
            amt='AMT_1', rate='RATE_1', joint=None, fix={}, phase=[-32], delay=[], product=[]),
    2: FLANG,
    3: {**FLANG, 'words': ['WORDS_2', 'WORDS_3'], 'amt': 'AMT_3', 'rate': 'RATE_3'},
    4: CHOR,
    5: {**CHOR, 'routine': 'ChorusVariation'},
    6: VIBE,
    7: VIBE,
    8: ENS,
    9: {**ENS, 'words': ['WORDS_8', 'WORDS_9'], 'amt': 'AMT_9', 'rate': 'RATE_9'},
    10: SPIN,
    11: {**SPIN, 'words': ['WORDS_10', 'WORDS_11'], 'amt': 'AMT_11', 'rate': 'RATE_11'},
}


def const_body(text, name):
    m = re.search(r'pub\(super\) const ' + name + r'\b[^=]*=\s*(.*?);\n', text, re.S)
    if not m:
        raise SystemExit(f'no constant {name}')
    return m.group(1)


def pairs(text, name):
    return [(int(o), int(w, 16)) for o, w in re.findall(r'\((-?\d+),\s*(' + HEX + r')\)', const_body(text, name))]


def dense(text, name):
    out = []
    for off, flt, words in re.findall(
            r'DenseLaw \{ off: (-?\d+), float: (true|false), words: \[(.*?)\] \}', const_body(text, name)):
        out.append((int(off), flt == 'true', re.findall(HEX, words)))
    return out


def joint(text, name):
    out = []
    for off, r0, r127 in re.findall(
            r'JointLaw \{ off: (-?\d+), rate0: \[(.*?)\], rate127: \[(.*?)\] \}', const_body(text, name), re.S):
        out.append((int(off), re.findall(HEX, r0), re.findall(HEX, r127)))
    return out


def row(text, name, base, fix):
    """The row as FwLawStage::build writes it into the context."""
    out = {}
    for o, w in pairs(text, name):
        if not -0x20 <= o <= 0x2A:
            continue
        if 0xB1000 <= w < 0xB2100:
            w = RING_BASE
        elif base and base - 0x20 <= w <= base + 0x2A:
            w = CTX_I1 + w - base
        out[o] = w
    out.update(fix)
    return sorted(out.items())


def words(ws, indent='    '):
    return '\n'.join(indent + ', '.join(ws[i:i + 8]) + ',' for i in range(0, len(ws), 8))


def vibe_row(text):
    """The context FwVibeStage::new builds, before its host-rate tap (vibe.h)."""
    def table(name):
        body = re.search(r'const ' + name + r': \[\(i32, u32\); \d+\] = \[(.*?)\];', text, re.S).group(1)
        return [(int(o), int(w.replace('_', ''), 0)) for o, w in re.findall(r'\((-?\d+),\s*(0x[0-9A-Fa-f_]+|\d+)\)', body)]
    gain = int(re.search(r'const GAIN_WORD: u32 = (0x[0-9A-Fa-f_]+);', text).group(1).replace('_', ''), 16)
    tap = int(re.search(r'const DELAY_WORD: u32 = \((-?\d+)i32\) as u32;', text).group(1))
    out = dict(table('IMAGE'))
    out.update(table('TYPE_WORDS'))
    out.update({2: gain, -32: tap & 0xFFFFFFFF, -31: RING_BASE, -30: RING_BASE, -22: CTX_I1 - 0x19})
    return sorted(out.items())


def int_list(name, items):
    return f'inline constexpr std::array<int, {len(items)}> {name} = {{{", ".join(map(str, items))}}};'


def word_list(name, items):
    return [f'inline constexpr Word {name}[] = {{'] + [f'    {{{o}, {w:#x}}},' for o, w in items] + ['};']


def main(fx, out):
    fx = Path(fx)
    src = {'data': (fx / 'fw_mod2_data.rs').read_text(encoding='utf-8'),
           'boot': (fx / 'fw_mod1_data.rs').read_text(encoding='utf-8')}
    dn = (fx / 'fw_mod2_dense.rs').read_text(encoding='utf-8')
    tables = (fx / 'fw_mod2_tables.rs').read_text(encoding='utf-8')
    rev = subprocess.run(['git', '-C', str(fx), 'rev-parse', '--short', 'HEAD'],
                         capture_output=True, text=True).stdout.strip() or 'unknown'
    knots = re.findall(r'\b\d+\b', const_body(dn, 'KNOTS').split('=', 1)[-1])
    n = len(knots)
    lines = [
        '// GENERATED by tools/fx_tables_import.py; do not edit.',
        f'// Mod 2 laws and tables of nd-matrix-1 {rev}, crates/nord-core/src/fx/',
        '// fw_mod2_data.rs, fw_mod1_data.rs, fw_mod2_dense.rs, fw_mod2_tables.rs',
        '// (PolyForm Noncommercial 1.0.0).',
        '#pragma once',
        '#include <array>',
        '#include <cstdint>',
        '#include <span>',
        '',
        'namespace nordvst::fx::mod2_tables {',
        '',
        'struct Word { int offset; std::uint32_t word; };',
        f'struct DenseLaw {{ int offset; bool isFloat; std::uint32_t words[{n}]; }};',
        f'struct JointLaw {{ int offset; std::uint32_t rate0[{n}]; std::uint32_t rate127[{n}]; }};',
        '',
        '// None, first, is what a kFx2Type not wired here gets.',
        f'enum class Routine {{ None, {", ".join(dict.fromkeys(t["routine"] for t in TYPES.values()))} }};',
        '',
        '// One kFx2Type: the routine it runs, its instance row as built (c[offset],',
        "// pointers relocated as nd-matrix-1 does), the words the ARM writes at the",
        '// switch to it, and its kFx2Amt / kFx2Rate laws. A word both laws write is the',
        '// joint law where there is one, else A(amount) R(rate) / R(64).',
        'struct Type {',
        '    Routine routine;',
        '    std::span<const Word> row, words;',
        '    std::span<const DenseLaw> amount, rate;',
        '    std::span<const JointLaw> joint;',
        '    // Phase increments, per call of the routine, rescaled by F / fs; delays, in',
        '    // DSP frames, by fs / F. Every one is written by a law, so it is rescaled',
        '    // each time the laws are applied.',
        '    std::span<const int> phase, delay;',
        '};',
        '',
        '// Where nd-matrix-1 puts c[0] and the ring (fw_chorus.rs CTX_I1, RING_BASE): the',
        '// relocated words of the rows point there, and so do its golden contexts.',
        f'inline constexpr std::uint32_t kContextAddress = {CTX_I1:#x};',
        f'inline constexpr std::uint32_t kRingAddress = {RING_BASE:#x};',
        f'inline constexpr std::uint32_t kRing2Address = {RING2_BASE:#x};   // SPIN\'s second ring',
        '',
        '// kFx2Amt / kFx2Rate values at which the ARM writes were captured.',
        f'inline constexpr std::uint32_t kKnots[{n}] = {{', words(knots), '};', '',
    ]
    summary = []
    for ty, t in TYPES.items():
        if t.get('stage') == 'fw_mod2.rs':
            summary.append(f'type {ty}: {t["routine"]}, row and laws in chorus.h')
            continue
        if 'stage' in t:
            r = vibe_row((fx / t['stage']).read_text(encoding='utf-8'))
            lines += [f'namespace type{ty} {{', '', f'// {t["stage"]}: the row FwVibeStage::new builds.']
            lines += word_list('kRow', r) + ['', f'}} // namespace type{ty}', '']
            summary.append(f'type {ty}: row {len(r)} from {t["stage"]}, closed-form laws')
            continue
        f, rname, base, wnames, aname, tname, jname, fix, phase, delay = (
            t[k] for k in ('file', 'row', 'base', 'words', 'amt', 'rate', 'joint', 'fix', 'phase', 'delay'))
        laws = {o for o, _, _ in dense(dn, aname) + dense(dn, tname)}
        both = {o for o, _, _ in dense(dn, aname)} & {o for o, _, _ in dense(dn, tname)}
        if both - {o for o, _, _ in (joint(dn, jname) if jname else [])} != set(t['product']):
            raise SystemExit(f'type {ty}: words {sorted(both)} written by both laws: a joint law or a listed product')
        if not set(phase) | set(delay) <= laws:
            raise SystemExit(f'type {ty}: rescaled words {phase + delay} not all written by a law')
        typewords = {}
        for wname in wnames:
            typewords.update(pairs(src['data'], wname))
        typewords = sorted(typewords.items())
        r = row(src[f], rname, base, fix)
        lines += [f'namespace type{ty} {{', '']
        lines += [f'// {rname}, as built.'] + word_list('kRow', r) + ['']
        lines += [f'// {" then ".join(wnames)}: written at the switch to kFx2Type {ty}.'] + word_list('kWords', typewords) + ['']
        for cname, lname in (('kAmount', aname), ('kRate', tname)):
            lines.append(f'// {lname}: one word per knot, linear between them.')
            lines.append(f'inline constexpr DenseLaw {cname}[] = {{')
            for off, flt, ws in dense(dn, lname):
                lines += [f'    {{{off}, {"true" if flt else "false"}, {{', words(ws, '        '), '    }},']
            lines += ['};', '']
        if jname:
            lines.append(f'// {jname}: the word both laws write, bilinear in the rate.')
            lines.append('inline constexpr JointLaw kJoint[] = {')
            for off, r0, r127 in joint(dn, jname):
                lines += [f'    {{{off}, {{', words(r0, '        '), '    }, {', words(r127, '        '), '    }},']
            lines += ['};', '']
        lines += [int_list('kPhase', phase), int_list('kDelay', delay), '']
        lines += [f'}} // namespace type{ty}', '']
        summary.append(f'type {ty}: row {len(r)}, words {len(typewords)}, '
                       f'amount {len(dense(dn, aname))}, rate {len(dense(dn, tname))}, '
                       f'joint {len(joint(dn, jname)) if jname else 0}')
    lines.append('// Indexed by kFx2Type; a type not wired is Routine::None.')
    lines.append('inline constexpr Type kTypes[] = {')
    for ty in range(max(TYPES) + 1):
        if ty not in TYPES:
            lines.append(f'    {{}},  // kFx2Type {ty}')
            continue
        t = TYPES[ty]
        if t.get('stage') == 'fw_mod2.rs':
            lines.append(f'    {{Routine::{t["routine"]}}},')
            continue
        if 'stage' in t:
            lines.append(f'    {{Routine::{t["routine"]}, type{ty}::kRow, {{}}, {{}}, {{}}, {{}}, {{}}, {{}}}},')
            continue
        j = f'type{ty}::kJoint' if t['joint'] else '{}'
        lines.append(f'    {{Routine::{t["routine"]}, type{ty}::kRow, type{ty}::kWords, type{ty}::kAmount, type{ty}::kRate, {j},'
                     f' type{ty}::kPhase, type{ty}::kDelay}},')
    lines += ['};', '']
    table = re.findall(HEX, const_body(tables, 'PHAS_TABLE').split('=', 1)[-1])
    ens = re.findall(HEX, const_body(tables, 'ENS_TABLE').split('=', 1)[-1])
    lines += ['// The PHAS 0 LFO table c[26] points at.', f'inline constexpr std::uint32_t kPhasTable[{len(table)}] = {{',
              words(table), '};', '',
              '// The ENS LFO table (DM 0xC0BD4): 1024 points and a guard copy of the first.',
              f'inline constexpr std::uint32_t kEnsTable[{len(ens)}] = {{', words(ens), '};', '',
              '} // namespace nordvst::fx::mod2_tables']
    Path(out).write_text('\n'.join(lines) + '\n', encoding='utf-8', newline='\n')
    print('\n'.join(summary), f'\nknots {n}, PHAS table {len(table)}, ENS table {len(ens)} ->', out)


if __name__ == '__main__':
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    main(*sys.argv[1:])
