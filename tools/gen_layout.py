"""Emit the plugin's control map from the panel artwork.

The editor needs to know where every control sits. Hardcoding pixel positions
would tie it to one render resolution and silently rot the moment the crop
moves — which it has, twice. So the map is generated from the same PDF geometry
the artwork comes from, in fractions of the panel, and regenerating it after a
crop change is one command.

Controls are identified by position rather than by their labels: the panel's
screen printing is vector outlines, not text, so extracting words from the page
returns the OLED's contents and nothing else.

**Positions from the drawing, every size from the hardware.** The artwork is
the best authority there is on where a control sits and it is worthless on how
big one is, which was recorded as a rule after the corner radius came out of it
wrong. Three families in this one page prove it independently: calibrated on
the cap the knobs come out 5.8 % large, and the LEDs come out at 4.8 mm against
a part that measures 3.2 — half as big again as life, which is what a manual
does so the reader can see them. Nothing here reads a size off the page.

That leaves one scale to choose, and it is the cap's: 24.0 mm is the most
carefully measured dimension in the project, it is what profile_check.py and
verify_assets.py both check against, and the fit of a cap in its opening is
where the eye goes.

Usage:
    python gen_layout.py <manual.pdf> <out.h> [<openings.json>]

**Do not write that JSON to tools/blender/panel_openings.json.** That path is
the *composed* panel — this plugin's own controls, written by
tools/compose_panel.py — and what comes out of here is the Electro 6's
arrangement, which is Clavia's. They were the same file for one afternoon,
while the artwork was still being treated as the layout; it is now the metric
source and nothing more. Write it to panel_openings_electro.json.
"""

import collections
import json
import sys
from pathlib import Path

import pymupdf

from extract_panel import CROP, EDGE, PANEL_PAGE

# Every one of these is measured, and each names the instrument that measured
# it. They are the sizes the openings are cut to, whatever the page draws.
CAP = (24.0, 13.0)      # tools/blender/button.py BASE, against the 19 mm keys
KNOB = 17.3             # tools/blender/knob.py, against a cap in the same frame
LED = 3.2               # tools/blender/led.py, 8-9 px against a calibrated cap

# The one size here that is not measured, and it is flagged in the output rather
# than smoothed over. The page draws two knob classes about 1.10 apart, and only
# the smaller has ever been put against a photograph: the 24.4 mm Master Level
# sits left of the crop, beside the organ, so it is not the larger one. Its
# diameter is carried at the page's own ratio — a comparison between two
# instances in one drawing, which is the only kind of size reading this file
# allows, and still weaker than a measurement.

# Section boundaries in points, from the chassis gutters measured across the
# render. Only the Sample Synth is wired for now; the rest are here so the next
# section does not have to re-measure them.
SECTIONS = {
    "piano": (244.3, 292.0),
    "program": (292.0, 355.8),
    "sample": (355.8, 403.3),
    "effects": (403.3, 552.76),
}

# Within the Sample Synth, four knobs, ordered down the panel. Naming them by
# position is safe because the section's layout is fixed by the hardware.
SAMPLE_KNOBS = ["level", "attack", "sustain", "select"]


def panel_metrics():
    strip = EDGE.x1 - EDGE.x0
    return strip, strip + CROP.width, CROP.height


def knobs_in(page, x0, x1):
    found = []
    for drawing in page.get_drawings():
        rect = drawing["rect"]
        if not CROP.intersects(rect):
            continue
        w, h = rect.width, rect.height
        if w < 8.0 or abs(w - h) / max(w, h) > 0.12:
            continue
        kinds = collections.Counter(item[0] for item in drawing["items"])
        fill = drawing.get("fill")
        if kinds.get("c", 0) < 3 or not fill or max(fill) > 0.30:
            continue
        cx = rect.x0 + w / 2
        if x0 <= cx < x1:
            found.append((rect.y0 + h / 2, cx, w / 2))
    found.sort()
    return found


def inside_crop(rect):
    """Wholly inside, not merely intersecting.

    Intersecting lets a shape that straddles the left cut count as a control of
    this panel, and the cut runs down a gutter precisely so that it does not.
    """
    return (rect.x0 >= CROP.x0 - 0.5 and rect.x1 <= CROP.x1 + 0.5
            and rect.y0 >= CROP.y0 - 0.5 and rect.y1 <= CROP.y1 + 0.5)


def classify(page):
    """Every opening on the crop, by shape family, in points.

    Families were read off a census of the page rather than guessed: 37 landscape
    button frames at 15.6 x 8.1, four portrait ones at 6.9 x 14.1, sixteen knobs
    in two classes at 11.9 and 13.1, and the lamps as a cloud of small circles.
    The bands below are wide enough to survive a redraw and narrow enough that
    two families cannot merge; the counts are asserted in main(), so a page that
    does not look like this one fails loudly rather than emitting a short list.
    """
    buttons, knobs, lamps = [], [], []

    for drawing in page.get_drawings():
        rect = drawing["rect"]
        if not inside_crop(rect):
            continue

        w, h = rect.width, rect.height
        if w <= 0 or h <= 0:
            continue

        centre = (rect.x0 + w / 2, rect.y0 + h / 2)
        kinds = collections.Counter(item[0] for item in drawing["items"])
        round_ = abs(w - h) / max(w, h) < 0.05

        if 15.0 < w < 16.2 and 7.6 < h < 8.6:
            buttons.append((centre, "landscape", w))
        elif 6.4 < w < 7.4 and 13.4 < h < 14.8:
            buttons.append((centre, "portrait", h))
        elif round_ and 11.5 < w < 13.6:
            knobs.append((centre, w))
        elif round_ and 2.4 < w < 3.4 and kinds.get("c", 0) >= 4:
            lamps.append((centre,))

    # Tolerances are half the part's own short side, and that is the whole
    # argument: two parts of one family cannot sit closer than they are wide, so
    # anything nearer than half of it is one part drawn twice. Chosen by
    # coincidence instead — 1.2 pt, which looked generous — it left eight
    # buttons doubled, because the page's repeats are *offset* copies rather
    # than exact ones and the largest offset is 3.4 pt. There are no exact
    # duplicates at all: 37 records at 37 distinct centres.
    return cluster(buttons, 4.0), knobs, cluster(lamps, 1.5)


def cluster(items, tolerance):
    """One part per position, not one per stroke.

    The page draws a control several times over — a lamp as concentric bezel,
    lens and highlight, a button as an outline and a fill offset by a fraction
    of a point. Counted naively there are 185 lamps where the panel has a
    fraction of that, and two portrait buttons arrive as four. Grouping by
    centre is what turns strokes back into parts.

    `items` are `(centre, *payload)`; the first record at a position keeps its
    payload, since duplicates of one part agree about what it is.
    """
    kept = []

    for item in sorted(items):
        (x, y), payload = item[0], item[1:]
        for index, (cx, cy, n, held) in enumerate(kept):
            if abs(cx / n - x) < tolerance and abs(cy / n - y) < tolerance:
                kept[index] = (cx + x, cy + y, n + 1, held)
                break
        else:
            kept.append((x, y, 1, payload))

    return [((x / n, y / n), *held) for x, y, n, held in kept]


def openings(page):
    """The punch list, in millimetres from the crop's top left corner."""
    buttons, knobs, lamps = classify(page)

    if not buttons or not knobs:
        raise SystemExit("no button or knob family on the page — has it moved?")

    # The scale, and the only place a page dimension becomes a millimetre. The
    # median of the family's long side rather than any one frame: it is 41 draws
    # of one moulding and they do not agree to the hundredth of a point. Both
    # orientations contribute, each measured along the cap's own 24 mm axis.
    pt_per_mm = median([long_side for _, _, long_side in buttons]) / CAP[0]

    small = min(w for _, w in knobs)
    items = []

    for (x, y), kind, _ in buttons:
        w, h = (CAP if kind == "landscape" else (CAP[1], CAP[0]))
        items.append({"kind": "button", "orientation": kind,
                      "x": (x - CROP.x0) / pt_per_mm, "y": (y - CROP.y0) / pt_per_mm,
                      "w": w, "h": h})

    for (x, y), w in knobs:
        large = w > small * 1.05
        items.append({"kind": "knob",
                      "x": (x - CROP.x0) / pt_per_mm, "y": (y - CROP.y0) / pt_per_mm,
                      "d": KNOB * (w / small) if large else KNOB,
                      "measured": not large})

    for ((x, y),) in lamps:
        items.append({"kind": "lamp",
                      "x": (x - CROP.x0) / pt_per_mm, "y": (y - CROP.y0) / pt_per_mm,
                      "d": LED})

    return {
        "note": "positions from the manual's vector artwork; every size measured "
                "on hardware. See the module docstring.",
        "scale_pt_per_mm": pt_per_mm,
        "panel_mm": [CROP.width / pt_per_mm, CROP.height / pt_per_mm],
        "cap_gap_mm": cap_gap(items),
        "openings": items,
    }


def cap_gap(items):
    """The smallest clear space between two neighbouring caps, in millimetres.

    This is what says the scale is right, and it is the only check available
    that does not need a dimension nobody has. Calibrating on the cap leaves the
    closest pair of caps clearing each other by 1.5 mm, which is a Nord panel.
    The obvious alternative — scaling the drawn chassis to the instrument's
    published 1064 mm — is 1.36 times coarser and opens the same gap to 5 mm of
    bare panel between neighbouring buttons, which is not a panel anybody makes.
    A number that cannot be measured directly can still be cornered by what it
    implies.
    """
    caps = [i for i in items if i["kind"] == "button"]
    gaps = []

    for a in caps:
        for b in caps:
            if a is b:
                continue
            dx = abs(a["x"] - b["x"]) - 0.5 * (a["w"] + b["w"])
            dy = abs(a["y"] - b["y"]) - 0.5 * (a["h"] + b["h"])
            if dx > -0.5 and dy < 0.0:          # side by side, rows overlapping
                gaps.append(dx)
            elif dy > -0.5 and dx < 0.0:        # stacked, columns overlapping
                gaps.append(dy)

    return min(gaps) if gaps else None


def median(values):
    ordered = sorted(values)
    mid = len(ordered) // 2
    return (ordered[mid] if len(ordered) % 2
            else 0.5 * (ordered[mid - 1] + ordered[mid]))


def main(pdf_path, out_path, json_path=None):
    page = pymupdf.open(pdf_path)[PANEL_PAGE]
    strip, width, height = panel_metrics()

    sample = knobs_in(page, *SECTIONS["sample"])
    if len(sample) != len(SAMPLE_KNOBS):
        raise SystemExit(
            f"expected {len(SAMPLE_KNOBS)} knobs in the Sample Synth section, "
            f"found {len(sample)} — the crop or the section bounds have moved"
        )

    lines = [
        "// Generated by tools/gen_layout.py — do not edit.",
        "//",
        "// Control positions as fractions of the panel image, taken from the same",
        "// PDF geometry the artwork is rendered from. Regenerate after any change",
        "// to the crop in tools/extract_panel.py.",
        "",
        "#pragma once",
        "",
        "namespace nordvst::panel {",
        "",
        "struct KnobSpec {",
        "    const char* id;",
        "    float x, y, radius;  // fractions of panel width and height",
        "};",
        "",
        f"inline constexpr float kPanelAspect = {width / height:.4f}f;",
        "",
        "inline constexpr KnobSpec kSampleKnobs[] = {",
    ]
    for name, (cy, cx, r) in zip(SAMPLE_KNOBS, sample):
        fx = (strip + cx - CROP.x0) / width
        fy = (cy - CROP.y0) / height
        fr = r / width
        lines.append(f'    {{"{name}", {fx:.5f}f, {fy:.5f}f, {fr:.5f}f}},')
        print(f"  {name:8} x={fx:.4f} y={fy:.4f} r={fr:.4f}")
    lines += [
        "};",
        "",
        "}  // namespace nordvst::panel",
        "",
    ]
    Path(out_path).write_text("\n".join(lines), encoding="utf-8")
    print(f"  -> {out_path}")

    if json_path is None:
        return

    punch = openings(page)
    counts = collections.Counter(item["kind"] for item in punch["openings"])

    # Loud rather than short. A band that stops matching after a redraw silently
    # drops a family, and a faceplate with no lamps in it looks deliberate.
    expected = {"button": 33, "knob": 16, "lamp": 63}
    for kind, want in expected.items():
        if counts[kind] != want:
            raise SystemExit(
                f"expected {want} {kind}s on the panel, classified {counts[kind]}"
                " — the artwork or the shape bands have moved"
            )

    Path(json_path).write_text(json.dumps(punch, indent=2), encoding="utf-8")

    w, h = punch["panel_mm"]
    print(f"  panel {w:.1f} x {h:.1f} mm at "
          f"{punch['scale_pt_per_mm']:.4f} pt/mm")
    print(f"  tightest gap between two caps {punch['cap_gap_mm']:.1f} mm"
          "  (a Nord panel, and what says the scale is right)")
    for kind, n in sorted(counts.items()):
        print(f"  {kind:8} x{n}")
    unmeasured = sum(1 for i in punch["openings"]
                     if i["kind"] == "knob" and not i["measured"])
    if unmeasured:
        print(f"  {unmeasured} knobs carry the drawing's ratio, not a measurement")
    print(f"  -> {json_path}")


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    main(*sys.argv[1:4])
