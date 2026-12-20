"""Turn the composed punch list into the browser mockup and its control table.

    python tools/emit_mockup.py

Writes `v24-test.html` and `index.html` into the design folder, and prints the
control table that `v24-ui-spec.md` carries.

**Why this is generated and not written.** The panel holds 196 controls. A
hand-written mockup of 196 controls is out of date the first time a box changes
width, and the version that matters — the punch list the faceplate is cut from —
would be the one that drifted silently, because nothing looks at a hole. So the
same rule as `compose_panel.py` writing both of its consumers applies again:
one source, three readers.

Every element carries `id` equal to the control's id in the punch list, which is
what the design skill's Phase 2 asks for and what lets a later implementation
bind to it. Clicking a control writes its id into the readout at the top — the
cheapest way to check that a legend belongs to the part it appears to label.

The mockup is not the shipping medium. This plugin paints its panel in JUCE;
HTML is here because it iterates in a browser refresh and a render does not.
"""

import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DESIGN = ROOT / '.scratch' / 'nord-plugin' / 'design'
OPENINGS = ROOT / 'tools' / 'blender' / 'panel_openings.json'

# One place, and it is the composer's. Importing keeps the mockup's palette and
# its scale from becoming a second opinion.
sys.path.insert(0, str(ROOT / 'tools'))
import compose_panel as cp                                      # noqa: E402

PX = cp.PX_PER_MM
NL = chr(10)


def rgb(t):
    return '#%02x%02x%02x' % t


CSS = f"""
:root {{
  --slate: {rgb(cp.SLATE)};
  --red: {rgb(cp.RED)};
  --pale: {rgb(cp.PALE)};
  --rule: {rgb(cp.RULE)};
  --ink-light: {rgb(cp.INK_LIGHT)};
  --ink-dark: {rgb(cp.INK_DARK)};
  --cap: #16181b;
  --cap-red: #b02820;
  --cap-light: #c4c7ca;
  --lamp-off: #4a2222;
  --lamp-on: #ff3b2f;
  --led-on: #5abe3c;
  --led-off: #2e3430;
  --glass: #0a0d10;
}}
* {{ box-sizing: border-box; }}
body {{
  margin: 0; padding: 24px; background: #14161a; color: #e8ebee;
  font: 13px/1.5 "Arial Narrow", Arial, sans-serif;
}}
#readout {{
  font: 12px/1.4 "Cascadia Mono", Consolas, monospace; color: #9aa3ac;
  margin: 0 0 12px; height: 18px;
}}
#readout b {{ color: #ff6a5e; font-weight: 600; }}
#panel {{
  position: relative; background: var(--red); overflow: hidden;
  border-radius: 6px; box-shadow: 0 18px 60px rgba(0,0,0,.6);
}}
#panel *, .panel * {{ position: absolute; }}
.panel {{ background: var(--red); border-radius: 6px; overflow: hidden;
         box-shadow: 0 18px 60px rgba(0,0,0,.6); }}
.plate {{ background: var(--slate); border-radius: 6px; }}
.plate.red {{ background: var(--red); }}
.box {{ border: 1px solid var(--rule); border-radius: 5px; background: none; }}
.box.plate {{ border: 0; background: var(--pale); }}
.header {{ background: var(--pale); border-radius: 4px; }}
.chassis {{ background: var(--red); border-radius: 4px; }}
.silk {{ white-space: pre; pointer-events: none; }}
.silk.light {{ color: var(--ink-light); }}
.silk.dark {{ color: var(--ink-dark); }}

.knob {{
  border-radius: 50%; background: radial-gradient(circle at 34% 28%, #3a3d43, #1a1c20 62%);
  box-shadow: 0 1px 2px rgba(0,0,0,.55);
}}
.knob i {{
  position: absolute; left: 50%; top: 8%; width: 2px; height: 34%;
  margin-left: -1px; background: var(--ink-light); border-radius: 1px;
}}
.button {{
  background: var(--cap); border-radius: 2px;
  box-shadow: inset 0 1px 0 rgba(255,255,255,.10), 0 1px 2px rgba(0,0,0,.5);
}}
.button.red {{ background: var(--cap-red); }}
.button.light {{ background: var(--cap-light); }}
.button.art {{ background: none; border: none; box-shadow: none; }}
.button.on {{ box-shadow: inset 0 0 0 1px #ff6a5e, 0 0 8px rgba(255,80,60,.5); }}
.lamp {{ border-radius: 50%; background: var(--lamp-off); }}
.lamp.on {{ background: var(--lamp-on); box-shadow: 0 0 6px rgba(255,60,45,.9); }}
.rocker {{ background: var(--cap); border-radius: 3px; }}
.rocker b, .rocker i {{
  position: absolute; left: 50%; margin-left: -4px;
  border: 4px solid transparent; width: 0; height: 0;
}}
.rocker b {{ bottom: 8%; border-top-color: #ce342a; border-bottom: 0; }}
.rocker i {{ top: 8%; border-bottom-color: #969aa0; border-top: 0; }}
.fader {{ background: transparent; }}
.fader .slot {{
  position: absolute; left: 50%; top: 0; width: 3px; height: 100%;
  margin-left: -1.5px; background: #14161a; border-radius: 2px;
}}
.fader .grip {{
  position: absolute; left: 0; width: 100%; height: 13%;
  background: linear-gradient(#2a2d33, #101215); border-radius: 2px;
  box-shadow: 0 1px 3px rgba(0,0,0,.6);
}}
.ladder {{ display: flex; flex-direction: column-reverse; gap: 1px; }}
.ladder span {{ position: static; flex: 1; background: var(--led-off); }}
.ladder span.on {{ background: var(--led-on); }}
.display {{
  background: var(--glass); border-radius: 2px;
  box-shadow: inset 0 0 12px rgba(0,0,0,.9), 0 1px 0 rgba(255,255,255,.08);
}}
.hit {{ cursor: pointer; }}
.hit:hover {{ outline: 1px solid rgba(255,120,100,.9); outline-offset: 1px; }}
"""

JS = """
const readout = document.getElementById('readout');
document.addEventListener('click', event => {
  const hit = event.target.closest('.hit');
  if (!hit) { return; }
  readout.innerHTML = '<b>' + hit.id + '</b> &nbsp; ' + hit.dataset.kind +
    ' &nbsp; ' + hit.dataset.at + (hit.dataset.legend ? ' &nbsp; “' +
    hit.dataset.legend + '”' : '');
  if (hit.classList.contains('button')) { hit.classList.toggle('on'); }
  if (hit.classList.contains('lamp')) { hit.classList.toggle('on'); }
});
"""


def px(v):
    return f'{v * PX:.2f}'


def rect_style(item):
    return (f'left:{px(item["x"])}px;top:{px(item["y"])}px;'
            f'width:{px(item["w"])}px;height:{px(item["h"])}px;')


def centred_style(w, h, x, y):
    return (f'left:{px(x - w * 0.5)}px;top:{px(y - h * 0.5)}px;'
            f'width:{px(w)}px;height:{px(h)}px;')


def element(item, boxes):
    kind = item['kind']
    id = item['id']
    legend = item.get('label', '') or ''
    at = f'{item["x"]:.1f}, {item["y"]:.1f} mm'
    data = (f'data-kind="{kind}" data-at="{at}"'
            + (f' data-legend="{legend}"' if legend else ''))

    if kind == 'knob':
        s = centred_style(item['d'], item['d'], item['x'], item['y'])
        return f'<div class="knob hit" id="{id}" style="{s}" {data}><i></i></div>'
    if kind == 'button':
        s = centred_style(item['w'], item['h'], item['x'], item['y'])
        tint = item.get('tint', 'black')
        cls = 'button hit' + ('' if tint == 'black' else f' {tint}')
        return f'<div class="{cls}" id="{id}" style="{s}" {data}></div>'
    if kind == 'lamp':
        s = centred_style(item['d'], item['d'], item['x'], item['y'])
        return f'<div class="lamp hit" id="{id}" style="{s}" {data}></div>'
    if kind == 'rocker':
        s = centred_style(item['w'], item['h'], item['x'], item['y'])
        return f'<div class="rocker hit" id="{id}" style="{s}" {data}><i></i><b></b></div>'
    if kind == 'display':
        s = centred_style(item['w'], item['h'], item['x'], item['y'])
        return f'<div class="display hit" id="{id}" style="{s}" {data}></div>'
    if kind == 'fader':
        s = centred_style(item['w'], item['h'], item['x'], item['y'])
        return (f'<div class="fader hit" id="{id}" style="{s}" {data}>'
                f'<div class="slot"></div><div class="grip" style="top:42%"></div></div>')
    if kind == 'ladder':
        s = centred_style(item['w'], item['h'], item['x'], item['y'])
        n = item['segments']
        lit = int(n * 0.6)
        cells = ''.join(f'<span class="{"on" if i < lit else ""}"></span>'
                        for i in range(n))
        return f'<div class="ladder" id="{id}" style="{s}" {data}>{cells}</div>'
    return ''


def build(data):
    panels = data['panels']
    boxes = data['boxes']
    parts = []

    for p in panels:
        cls = 'plate red' if p['tone'] == 'red' else 'plate'
        parts.append(f'<div class="{cls}" style="{rect_style(p)}"></div>')
    for c in data.get('chassis', []):
        parts.append(f'<div class="chassis" style="{rect_style(c)}"></div>')
    for h in data.get('headers', []):
        parts.append(f'<div class="header" style="{rect_style(h)}"></div>')
    for b in boxes:
        cls = 'box plate' if b.get('plate') else 'box'
        parts.append(f'<div class="{cls}" style="{rect_style(b)}"></div>')
    for item in data['openings']:
        parts.append(element(item, boxes))

    for s in data['silkscreen']:
        cx, cy = s['x'] + s['w'] * 0.5, s['y'] + s['h'] * 0.5
        pale = data.get('headers', []) + [b for b in boxes if b.get('plate')]
        on_box = any(b['x'] <= cx <= b['x'] + b['w']
                     and b['y'] <= cy <= b['y'] + b['h'] for b in pale)
        # The ink box is the cap height; the browser wants a font size, so the
        # same cap ratio the composer measured converts one to the other, and
        # the text lands where the punch list says it does.
        em = cp.em_for(s['cap'], s['bold']) * PX
        dx, dy, _, _ = cp.text_ink(s['text'], s['cap'], s['bold'],
                                   s.get('track', 0.0))
        style = (f'left:{px(s["x"] - dx)}px;top:{px(s["y"] - dy)}px;'
                 f'font-size:{em:.2f}px;line-height:1;'
                 f'font-weight:{"700" if s["bold"] else "400"};')
        if s.get('track'):
            style += f'letter-spacing:{s["track"] * PX:.2f}px;'
        cls = 'silk ' + ('dark' if on_box else 'light')
        if any(abs(cy - b['y']) < 0.6 and b['x'] <= cx <= b['x'] + b['w']
               for b in boxes):
            style += 'padding:0 3px;margin-left:-3px;background:var(--slate);'
            if any(p['tone'] == 'red' and p['x'] <= cx <= p['x'] + p['w']
                   and p['y'] <= cy <= p['y'] + p['h'] for p in data['panels']):
                style = style.replace('var(--slate)', 'var(--red)')
        parts.append(f'<div class="{cls}" style="{style}">{s["text"]}</div>')

    return '\n'.join(parts)


def table(data):
    """The control table the ui-spec carries, grouped by the panel it sits on."""
    panels = data['panels']

    def home(item):
        for p in panels:
            if (p['x'] <= item['x'] <= p['x'] + p['w']
                    and p['y'] <= item['y'] <= p['y'] + p['h']):
                return p['id']
        return '—'

    rows = {}
    for item in data['openings']:
        rows.setdefault(home(item), []).append(item)

    out = []
    for name in [p['id'] for p in panels]:
        group = rows.get(name, [])
        out.append(f'\n### {name} — {len(group)} controls\n')
        out.append('| id | class | centre mm | size mm | legend |')
        out.append('|---|---|---|---|---|')
        for item in group:
            size = (f'⌀ {item["d"]:.1f}' if 'd' in item
                    else f'{item["w"]:.1f} x {item["h"]:.1f}')
            out.append(f'| `{item["id"]}` | {item["kind"]} | '
                       f'{item["x"]:.1f}, {item["y"]:.1f} | {size} | '
                       f'{item.get("label", "") or "—"} |')
    return '\n'.join(out)


def page(title, bodies):
    return f"""<!DOCTYPE html>
<meta charset="utf-8">
<title>{title}</title>
<style>{CSS}</style>
<p id="readout">click a control</p>
{bodies}
<script>{JS}</script>
"""


def variants():
    """One page, both densities, everything but the density frozen.

    Side by side in one tab rather than PNGs in separate messages, because the
    question the set exists to settle — how much instrument belongs on the
    screen — is answered by scrolling between them at the same zoom, and a
    remembered comparison is not a comparison.

    **Two, not three.** `tight` was never a mode: `compose_panel.py` reads
    `FILLED = mode == 'filled'`, so any name it did not recognise composed
    `base` under another one and wrote a byte-identical variant beside it. The
    file it named is deleted and the composer refuses the name now.
    `filled` writes the cutter's own table rather than a variant, so it is read
    from there.
    """
    order = [('base', DESIGN / 'v25-var-density-base.json',
              'what this project has decided it needs'),
             ('filled', OPENINGS,
              "plus the controls the Stage 4 carries on the same sections")]

    blocks = []
    for name, path, note in order:
        data = json.loads(Path(path).read_text(encoding='utf-8'))
        w, h = data['panel_mm']
        n = len(data['openings'])
        blocks.append(
            f'<h2 style="position:static;margin:26px 0 8px;font:600 15px Arial">'
            f'{name} &nbsp;<span style="color:#8b949e;font-weight:400">'
            f'{w:.0f} x {h:.0f} mm &middot; {w * PX:.0f} x {h * PX:.0f} px at 1x '
            f'&middot; {w / h:.2f} : 1 &middot; {n} controls &middot; {note}'
            f'</span></h2>'
            f'<div class="panel" id="panel-{name}" '
            f'style="position:relative;width:{px(w)}px;height:{px(h)}px">'
            f'{build(data)}</div>')

    out = DESIGN / 'v25-var-density.html'
    out.write_text(page('v25 — density, three ways', NL.join(blocks)),
                   encoding='utf-8')
    print(f'  -> {out}')


def main():
    if len(sys.argv) > 1 and sys.argv[1] == '--variants':
        variants()
        return

    data = json.loads(OPENINGS.read_text(encoding='utf-8'))
    w, h = data['panel_mm']

    body = (f'<div id="panel" style="width:{px(w)}px;height:{px(h)}px">' + NL
            + build(data) + NL + '</div>')
    html = page('Nord workflow plugin — v24 panel', body)

    test = DESIGN / 'v24-test.html'
    test.write_text(html, encoding='utf-8')
    (DESIGN / 'index.html').write_text(html, encoding='utf-8')

    if len(sys.argv) > 1 and sys.argv[1] == '--table':
        print(table(data))
        return

    print(f'  {len(data["openings"])} controls, {len(data["silkscreen"])} legends')
    print(f'  window {w * PX:.0f} x {h * PX:.0f} px at 1x')
    print(f'  -> {test}')
    print(f'  -> {DESIGN / "index.html"}')


if __name__ == '__main__':
    main()
