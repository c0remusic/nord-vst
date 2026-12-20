"""Copy the REVERB routines, words and golden vectors from nd-matrix-1 into C++ headers.

    python tools/fx_reverb_import.py <nd-matrix-1>/crates/nord-core/src/fx <nord-vst>

Reads Rust source by name and writes it as C++, recomputing nothing:
  - source/fx/spring_steps.h: the core 0x123F61 of kRvbType 0 and 1, one
    block per executed instruction (fw_rvb_steps.rs), translated statement
    for statement;
  - source/fx/rvbm_steps.h: the wrapper 0x120FDB and the packed core 0x120D8A
    of kRvbType 2..11 (fw_rvbm_steps_wrap.rs, fw_rvbm_steps_core.rs), the same
    way;
  - source/fx/reverb_words.h: the instance and type words of both routines
    (fw_rvb_words.rs, fw_rvbm_words.rs), the colour deltas
    (fw_rvbm_colors.rs) and the fs/4 Butterworth words (biquad.rs), with
    kRvbType 6 built from its captured words and type 7's tap block (type6());
  - tests/golden/reverb_golden.h: the oracle golden data of both routines and
    of the half-rate wrapper (tests_fw_rvb_golden_data.rs,
    tests_rvb_wrap_golden.rs, tests_fw_rvbm_golden_data.rs) and the colour
    fingerprint and measured tails of tests_fw_rvbm_color.rs.
The code and data are nd-matrix-1's (PolyForm Noncommercial 1.0.0).
"""

import csv
import re
import subprocess
import sys
from pathlib import Path

HEX = r'0x[0-9a-fA-F_]+'


def num(text):
    return int(text.replace('_', ''), 0)


def body(text, name):
    m = re.search(r'const ' + name + r'\b[^=]*=\s*(.*?);\r?\n', text, re.S)
    if not m:
        raise SystemExit(f'no constant {name}')
    return m.group(1)


def pairs(text, n=None):
    p = [(num(a), num(b)) for a, b in re.findall(r'\((-?(?:0x)?[0-9a-fA-F_]+),\s*(-?(?:0x)?[0-9a-fA-F_]+)\)', text)]
    if n is not None and len(p) != n:
        raise SystemExit(f'{len(p)} pairs, want {n}')
    return p


def hexes(ws):
    return [f'{w & 0xFFFFFFFF:#010x}' for w in ws]


def array(decl, ws, per=8, indent=''):
    out = [f'{indent}{decl} = {{']
    for i in range(0, len(ws), per):
        out.append(indent + '    ' + ', '.join(ws[i:i + per]) + ',')
    return out + [indent + '};']


# ---- the generated steps, statement for statement

def split_top(text, sep):
    """Split at `sep` outside (), [] and {}."""
    out, depth, cur = [], 0, ''
    for ch in text:
        if ch in '([{':
            depth += 1
        elif ch in ')]}':
            depth -= 1
        if ch == sep and depth == 0:
            out.append(cur)
            cur = ''
        else:
            cur += ch
    if cur.strip():
        out.append(cur)
    return [s.strip() for s in out if s.strip()]


CALLS = {'m.pass()': 'springPass(m)'}


def field(golden, name):
    """The value of `name: value,` in a Rust struct literal."""
    return re.search(name + r': ([^,\n]+),', golden).group(1)


def expr(e):
    e = re.sub(r'\[V::W\((.*?)\); 2\]', r'bc(\1)', e)
    e = re.sub(r'\b(0x[0-9a-fA-F]+)u32\b', r'\1u', e)
    e = e.replace('.wd()', '')
    e = re.sub(r'\bfl\.0\b', 'fl.an', e)
    e = re.sub(r'\bfl\.1\b', 'fl.az', e)
    if 'V::' in e or 'u32' in e or '::' in e:
        raise SystemExit(f'untranslated expression: {e}')
    return e


def statement(s):
    m = re.fullmatch(r'let \((\w+), (\w+)\) = \((.*)\)', s)
    if m:
        a, b = split_top(m.group(3), ',')
        return [f'const auto {m.group(1)} = {expr(a)};', f'const auto {m.group(2)} = {expr(b)};']
    m = re.fullmatch(r'let (\w+) = (.*)', s)
    if m:
        value = expr(m.group(2))
        # a register element into a DAG register: one word, as m.uniform reads it
        if m.group(1).startswith('d_') and re.fullmatch(r'm\.rg\[\d+\]\[[01]\]', value):
            value = f'm.uniform({value})'
        return [f'const auto {m.group(1)} = {value};']
    return [expr(s) + ';']


def loop_head(count):
    # m.uniform: the count as one word, the same in every lane of a lane machine (rvb_lanes.h)
    return f'for (std::uint32_t n = 0, end = std::min<std::uint32_t>(m.uniform({expr(count)}), 64u); n < end; ++n)'


def translate(lines, name):
    """The body of one generated Rust function as C++ lines."""
    out, pending, depth = [], None, 0
    for raw in lines:
        line = raw.strip()
        pad = '    ' * (depth + 1)
        if not line or line == 'let m = self;':
            continue
        if line == 'm.rvbm_core();':
            out.append(pad + 'rvbmCore(m)' + ';')
            continue
        m = re.fullmatch(r'let (p\d+) = (m\.plain\(\d+, \d+\));', line)
        if m:
            if pending:
                raise SystemExit(f'{name}: two pending pre-modify addresses')
            pending = f'const auto {m.group(1)} = {m.group(2)};'
            continue
        m = re.fullmatch(r'for _ in 0\.\.(.+)\.min\(64\) \{ (m\.\w+\(\)); \}', line)
        if m:
            out.append(f'{pad}{loop_head(m.group(1))} {CALLS[m.group(2)]};')
            continue
        m = re.fullmatch(r'for _ in 0\.\.(.+)\.min\(64\) \{', line)
        if m:
            out.append(f'{pad}{loop_head(m.group(1))} {{')
            depth += 1
            continue
        if line == '}':
            depth -= 1
            out.append('    ' * (depth + 1) + '}')
            continue
        if line.startswith('{') and line.endswith('}'):
            stmts, pc = [], None
            for s in split_top(line[1:-1], ';'):
                t = re.fullmatch(r'm\.tick\((0x[0-9a-f]+)\)', s)
                if t:
                    pc = t.group(1)
                    continue
                stmts += statement(s)
            if pending:
                stmts.insert(0, pending)
                pending = None
            if pc is None:
                raise SystemExit(f'{name}: a block without its pc: {line}')
            out.append(f'{pad}{{ {" ".join(stmts)} }} // {pc}' if stmts else f'{pad}// {pc}: no operation')
            continue
        raise SystemExit(f'{name}: untranslated line: {line}')
    if pending or depth:
        raise SystemExit(f'{name}: unbalanced body')
    return out


def functions(text):
    """`fn name(&mut self)` bodies of a generated impl block: name -> lines."""
    found, cur, name = {}, None, None
    for line in text.splitlines():
        m = re.match(r'    (?:pub\(super\) )?fn (\w+)\(&mut self\) \{$', line)
        if m:
            name, cur = m.group(1), []
            continue
        if cur is not None:
            if line == '    }':
                found[name] = cur
                cur = None
            else:
                cur.append(line)
    return found


def steps_header(rev, sources, doc, funcs):
    lines = ['// GENERATED by tools/fx_reverb_import.py; do not edit.',
             f'// From nd-matrix-1 {rev}, crates/nord-core/src/fx/{sources}',
             '// (PolyForm Noncommercial 1.0.0), statement for statement: one block per',
             '// executed instruction, its pc after it. Every right-hand side reads the',
             '// state before the instruction, then the effects commit together.']
    lines += ['// ' + d for d in doc]
    lines += ['#pragma once', '', '#include "fx/rvb_machine.h"', '', '#include <algorithm>', '#include <cstdint>', '',
              'namespace nordvst::fx::rvb {', '']
    lines += [f'template <class M> inline void {cpp}(M& m);' for cpp, _ in funcs] + ['']
    for cpp, src in funcs:
        lines += [f'template <class M> inline void {cpp}(M& m) {{'] + src + ['}', '']
    return lines + ['} // namespace nordvst::fx::rvb', '']


# ---- kRvbType 6, built from captured words (ticket 22)

# The tap block: the 9 words at 0x94384 and the two PM lists behind them.
TAPS = range(0x94384, 0x943AE)
LENGTHS = (0x9438D, 0x9439E)   # the PM lists' length words, inside the block
OUTSIDE = range(0xB2F00, 0xB3000)  # colour words outside the routine's windows


def read_csv(path, keep=lambda r: True):
    with open(path, newline='') as f:
        return [(int(r['dm_word'], 16), int(r['word'], 16)) for r in csv.DictReader(f) if keep(r)]


def type6(data, words7):
    """kRvbType 6 from type 7's tap block and type 6's own other words.

    nd-matrix-1's capture of type 6 (fx-reverb-type6.csv) holds the harness's
    saturated tap block, which the same harness writes for types 2 and 7 too
    (fx-rvb-stage-capture.csv); its other words are genuine. The tap block is
    type 7's: each CHORALE pair 8/9 and 10/11 shares its tap block word for
    word, and type 6 differs from 7 only in the words that separate those pairs.
    """
    own = dict(read_csv(data / 'fx-reverb-type6.csv'))
    if sorted(own) != sorted(a for a, _ in words7):
        raise SystemExit('fx-reverb-type6.csv: not the addresses of type 7')
    if any(own[a] != w for a, w in words7 if a in LENGTHS):
        raise SystemExit('fx-reverb-type6.csv: length words differ from type 7')
    words = [(a, w if a in TAPS else own[a]) for a, w in words7]
    colors = [sorted(read_csv(data / 'fx-reverb-colors.csv',
                              lambda r, c=c: (r['type'], r['color']) == ('6', str(c))
                              and int(r['dm_word'], 16) not in OUTSIDE)) for c in (1, 2)]
    # Type 6's colours touch no tap word, where type 7's rewrite six (ticket 23).
    if not all(colors) or any(a in TAPS or a not in own for d in colors for a, _ in d):
        raise SystemExit('fx-reverb-colors.csv: type 6 colour words missing or outside its block')
    return words, colors


# ---- words and goldens

def main(fx, root):
    fx, root = Path(fx), Path(root)
    read = lambda n: (fx / n).read_text(encoding='utf-8')
    rev = subprocess.run(['git', '-C', str(fx), 'rev-parse', '--short', 'HEAD'],
                         capture_output=True, text=True).stdout.strip() or 'unknown'

    # steps
    spring = functions(read('fw_rvb_steps.rs'))
    wrap, core = functions(read('fw_rvbm_steps_wrap.rs')), functions(read('fw_rvbm_steps_core.rs'))
    write(root / 'source/fx/spring_steps.h', steps_header(
        rev, 'fw_rvb_steps.rs', ['The reverb core 0x123F61 of kRvbType 0 and 1 and its 21-pass loop.',
              'Templates on the machine: rvb::Machine, or the lane machine running several',
              'SPRINGs side by side (rvb_lanes.h).'],
        [('springPass', translate(spring['pass'], 'pass')),
         ('springCore', translate(spring['run_steps'], 'run_steps'))]))
    write(root / 'source/fx/rvbm_steps.h', steps_header(
        rev, 'fw_rvbm_steps_wrap.rs and fw_rvbm_steps_core.rs',
        ['The multi-tap reverb of kRvbType 2..11: the wrapper 0x120FDB around the', 'packed core 0x120D8A.',
         'Templates on the machine: rvb::Machine.'],
        [('rvbmCore', translate(core['rvbm_core'], 'rvbm_core')),
         ('rvbmWrapper', translate(wrap['rvbm_wrapper'], 'rvbm_wrapper'))]))

    # words
    sw, mw, colors, biquad = read('fw_rvb_words.rs'), read('fw_rvbm_words.rs'), read('fw_rvbm_colors.rs'), read('biquad.rs')
    regions = re.findall(r'const (REGION_\w+): u8 = (\d+);', sw)
    if len(regions) != 5:
        raise SystemExit(f'fw_rvb_words.rs: {len(regions)} regions')
    s_inst, s_ptrs = pairs(body(sw, 'INSTANCE'), 35), pairs(body(sw, 'INSTANCE_PTRS'), 11)
    s_types = [pairs(t, 39) for t in re.findall(r'\[\s*(\(.*?)\],', body(sw, 'TYPE_WORDS'), re.S)]
    m_types = [num(t) for t in re.findall(r'\d+', body(mw, 'TYPES'))]
    m_inst = pairs(body(mw, 'INSTANCE'), 34)
    m_words = [pairs(t, 64) for t in re.findall(r'\[\s*(\(.*?)\],', body(mw, 'TYPE_WORDS'), re.S)]
    deltas = re.findall(r'&\[(.*?)\]', body(colors, 'COLOR_WORDS'), re.S)
    m_colors = [[pairs(deltas[2 * k]), pairs(deltas[2 * k + 1])] for k in range(len(deltas) // 2)]
    butter = [num(w) for w in re.findall(r'0x[0-9A-Fa-f_]+|\b0\b', body(biquad, 'FW_BUTTERWORTH_FS4_WORDS'))]
    if len(s_types) != 2 or len(m_types) != 9 or len(m_words) != 9 or len(m_colors) != 9 or len(butter) != 5:
        raise SystemExit('word tables: unexpected shapes')
    k7 = m_types.index(7)
    words6, colors6 = type6(fx.parents[3] / 'docs/research/data', m_words[k7])
    m_types.insert(k7, 6)
    m_words.insert(k7, words6)
    m_colors.insert(k7, colors6)
    scalar = lambda name: num(re.search(r'const ' + name + r': u32 = (' + HEX + r'|\d+);', mw).group(1))
    longest = max(len(d) for t in m_colors for d in t)
    w = lambda ps: [f'{{{a:#x}, {b & 0xFFFFFFFF:#010x}u}}' if a > 255 else f'{{{a}, {b & 0xFFFFFFFF:#010x}u}}' for a, b in ps]

    L = ['// GENERATED by tools/fx_reverb_import.py; do not edit.',
         f'// REVERB words of nd-matrix-1 {rev}, crates/nord-core/src/fx/',
         '// fw_rvb_words.rs, fw_rvbm_words.rs, fw_rvbm_colors.rs, biquad.rs, and',
         '// docs/research/data/fx-reverb-type6.csv, fx-reverb-colors.csv',
         '// (PolyForm Noncommercial 1.0.0).',
         '#pragma once', '#include <cstdint>', '', 'namespace nordvst::fx::reverb_words {', '',
         'struct Offset { int offset; std::uint32_t word; };   // c[offset]',
         'struct Region { int offset; int region; };            // c[offset] holds a region base',
         'struct Word { std::uint32_t address; std::uint32_t word; };', '',
         '// biquad.rs FW_BUTTERWORTH_FS4_WORDS: b0 b1 b2 a1 a2 of both wrappers\' stages.']
    L += array('inline constexpr std::uint32_t kButterworth[5]', hexes(butter))
    L += ['', '// fw_rvb_words.rs: kRvbType 0 and 1, the core 0x123F61, as c[] offsets.']
    L += [f'inline constexpr int k{"".join(p.capitalize() for p in n.split("_"))} = {v};' for n, v in regions]
    L += array('inline constexpr Offset kSpringInstance[35]', w(s_inst), 4)
    L += array('inline constexpr Region kSpringPointers[11]', [f'{{{o}, {r}}}' for o, r in s_ptrs], 6)
    L += ['inline constexpr Offset kSpringType[2][39] = {']
    for t in s_types:
        L += ['    {'] + array('', w(t), 4, '    ')[1:-1] + ['    },']
    L += ['};', '',
          '// fw_rvbm_words.rs: kRvbType 2..11, the wrapper 0x120FDB, as DM addresses.',
          '// kRvbType 6 (STAGE without CHORALE) is built here, not in nd-matrix-1: its own',
          '// captured words (fx-reverb-type6.csv) except the tap block 0x94384 .. 0x943AD,',
          "// which is type 7's. VERIFIED: the captured tap block is the ARM harness's",
          '// saturated block, written for types 2 and 7 as well (fx-rvb-stage-capture.csv),',
          "// and with it the routine is silent. INFERRED: type 6's real tap block is type",
          "// 7's, as the CHORALE pairs 8/9 and 10/11 share theirs word for word and type 6",
          '// differs from 7 only in the five words that separate those pairs. Ticket 22.',
          f'inline constexpr std::uint32_t kMultiContext = {scalar("CTX"):#x}u;',
          f'inline constexpr std::uint32_t kMultiRow = {scalar("ROW"):#x}u;',
          f'inline constexpr std::uint32_t kMultiRowWords = {scalar("ROW_WORDS")}u;']
    n = len(m_types)
    L += array(f'inline constexpr int kMultiTypes[{n}]', [str(t) for t in m_types], n)
    L += array('inline constexpr Word kMultiInstance[34]', w(m_inst), 4)
    L += [f'inline constexpr Word kMultiType[{n}][64] = {{']
    for t in m_words:
        L += ['    {'] + array('', w(t), 4, '    ')[1:-1] + ['    },']
    L += ['};', '',
          '// fw_rvbm_colors.rs: the deltas of kRvbColor 1 (Dark) and 2 (Bright) per type;',
          "// type 6's from fx-reverb-colors.csv, without its words outside the windows.",
          f'inline constexpr int kMaxColorWords = {longest};',
          'struct ColorDelta { int count; Word words[kMaxColorWords]; };',
          f'inline constexpr ColorDelta kMultiColor[{n}][2] = {{']
    for t in m_colors:
        L += ['    {']
        for d in t:
            L += [f'        {{{len(d)}, {{']
            L += array('', w(d), 4, '        ')[1:-1]
            L += ['        }},']
        L += ['    },']
    L += ['};', '', '} // namespace nordvst::fx::reverb_words', '']
    write(root / 'source/fx/reverb_words.h', L)

    # goldens
    sg, wg, mg, mc, mt = (read(n) for n in ('tests_fw_rvb_golden_data.rs', 'tests_rvb_wrap_golden.rs',
                                            'tests_fw_rvbm_golden_data.rs', 'tests_fw_rvbm_color.rs',
                                            'tests_fw_rvbm_golden.rs'))
    G = ['// GENERATED by tools/fx_reverb_import.py; do not edit.',
         f'// REVERB golden data of nd-matrix-1 {rev}, crates/nord-core/src/fx/',
         '// tests_fw_rvb_golden_data.rs, tests_rvb_wrap_golden.rs, tests_fw_rvbm_golden*.rs,',
         '// tests_fw_rvbm_color.rs (PolyForm Noncommercial 1.0.0): sharc-fx oracle output',
         '// of the 40-bit routines, and the f32 path\'s measured tails.',
         '#pragma once', '#include <cstdint>', '', 'namespace golden::reverb {', '']
    G += [f'inline constexpr int kSpringCalls = {num(body(sg, "CALLS"))};',
          f'inline constexpr std::uint32_t kSeed = {num(body(sg, "SEED")):#010x}u;',
          'struct Sample { int call; std::uint32_t words[8]; };',
          'struct Spring { int type; std::uint32_t send, dry; bool noise; std::uint64_t hash;',
          '                int nonzero, first, samples; Sample sample[8]; };',
          'inline constexpr Spring kSpring[] = {']
    for g in re.findall(r'Golden \{(.*?)\n    \},', body(sg, 'GOLDEN'), re.S):
        f = lambda k: field(g, k)
        samples = re.findall(r'\(\s*(\d+),\s*\[(.*?)\],\s*\)', g, re.S)
        if len(samples) > 8:
            raise SystemExit('more than 8 spring samples')
        G += [f'    {{{f("rvb_type")}, {f("send")}u, {f("dry")}u, {f("noise")}, {f("hash")}ull, '
              f'{f("nonzero")}, {f("first")}, {len(samples)}, {{']
        for call, ws in samples:
            G += [f'        {{{call}, {{{", ".join(hexes(num(x) for x in re.findall(HEX, ws)))}}}}},']
        G += ['    }},']
    G += ['};', '', '// tests_rvb_wrap_golden.rs: 0x12417E on 8 calls of the synthetic input and wet.']
    G += array('inline constexpr std::uint32_t kWrapOut4[64]', hexes(num(x) for x in re.findall(HEX, body(wg, 'GOLDEN_OUT4'))))
    G += array('inline constexpr std::uint32_t kWrapStates[24]', hexes(num(x) for x in re.findall(HEX, body(wg, 'GOLDEN_STATES'))))
    amt = lambda n: [num(x) for x in re.findall(HEX, body(mt, n))]
    G += ['', '// tests_fw_rvbm_golden*.rs: 0x120FDB fingerprints (FNV-1a, -0 as +0) and the kRvbAmt words.',
          f'inline constexpr std::uint32_t kAmount127[2] = {{{", ".join(hexes(amt("AMT_127")))}}};',
          f'inline constexpr std::uint32_t kAmount63[2] = {{{", ".join(hexes(amt("AMT_63")))}}};',
          'struct Multi { int type; bool noise; int amount, calls; std::uint64_t hash; int nonzero, first; };',
          'inline constexpr Multi kMulti[] = {']
    for g in re.findall(r'Golden \{(.*?)\n    \},', body(mg, 'GOLDEN'), re.S):
        f = lambda k: field(g, k)
        G += [f'    {{{f("rvb_type")}, {f("noise")}, {f("amount")}, {f("calls")}, {f("hash")}ull, {f("nonzero")}, {f("first")}}},']
    fs_dsp = re.search(r'const FS_DSP: f64 = ([\d_.]+);', mc).group(1).replace('_', '')
    tails = re.findall(r'\((\d+), (\d), ([\d.]+)\)', re.search(r'for \(t, c, want\) in \[(.*?)\]', mc, re.S).group(1))
    G += ['};', '', '// tests_fw_rvbm_color.rs: the colour words\' fingerprint and the MEASURED f32 tails',
          '// (T60 within 3 %, 20 000 calls of an impulse at amount 127, frame rate kFsDsp).',
          f'inline constexpr std::uint64_t kColorFingerprint = {num(body(mc, "FINGERPRINT"))}ull;',
          f'inline constexpr double kFsDsp = {fs_dsp};',
          'struct Tail { int type, color; double t60; };',
          'inline constexpr Tail kTails[] = {'] + [f'    {{{t}, {c}, {v}}},' for t, c, v in tails]
    G += ['};', '', '} // namespace golden::reverb', '']
    write(root / 'tests/golden/reverb_golden.h', G)
    print(f'reverb headers: nd-matrix-1 {rev}')


def write(path, lines):
    path.write_text('\n'.join(lines), encoding='utf-8', newline='\n')


if __name__ == '__main__':
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    main(sys.argv[1], sys.argv[2])
