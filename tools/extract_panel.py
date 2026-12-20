"""Render the Nord Electro 6 panel artwork from the user manual.

Ticket 07 established that the manual's panel overview is **vector artwork**,
not a photograph: straight-on and perspective-free by construction, and
scalable without limit. This turns that finding into something reproducible —
the first extraction lived only in a session scratchpad and was lost with it.

The crop is the project's scope. On the Electro 6 the section order is

    ORGAN | PIANO | PROGRAM | SAMPLE SYNTH | EFFECTS

and this project is Piano + Sample + Effects, so a single straight cut to the
right of the Organ yields the whole scope contiguous, with no seam. What
remains is a real Nord panel with its left end trimmed — which is why the
target is the Electro and not the Stage, whose Effects sit beyond an
out-of-scope Synth section.

Usage:
    python extract_panel.py <manual.pdf> <outdir> [dpi ...]
"""

import sys
from pathlib import Path

import pymupdf

# Page 7 of the Electro 6 manual, "THE ELECTRO 6 PANEL" (0-indexed 6).
PANEL_PAGE = 6

# Points, in the page's own coordinate system.
#
# The left cut sits in the gutter between the two sections, measured rather than
# tuned by eye: the Organ block ends at 243.4 and the Piano block begins at
# 245.3. An earlier value of 248 was inside the Piano block and sliced 2.7 pt off
# its left frame, taking the edge of the Octave Up, Octave Down and Mono buttons
# with it — the section had no flank and bled into the chassis strip.
#
# The vertical bounds are the panel's own filled body, found by taking the
# largest filled path on the page: Rect(42.52, 187.09, 552.76, 302.46), red.
# The top is pulled to 182.58 to take in the section headings, which are drawn
# just above the body. Nothing else belongs: the only paths below 302.46 are
# four pairs of zero-width vertical lines, which are the leader dots pointing at
# the section labels further down the page.
CROP = pymupdf.Rect(244.3, 182.58, 552.76, 302.46)

# What the crop must come out as, so a different manual edition fails loudly
# rather than silently producing the wrong picture.
EXPECTED_ASPECT = 2.57
ASPECT_TOLERANCE = 0.05

# The organ is out of scope, so the default cut drops it. Pass `--full` to keep
# the whole instrument: same body, from its left edge.
FULL_LEFT = 42.52

# Cutting at 248 leaves the instrument starting mid-body, with the Piano section
# flush against nothing. A real panel has a chassis edge, and without one the
# result reads as a sliced photograph however correct its dimensions are.
#
# So the scoped render is a composite: the panel's own left edge, a strip of
# plain red before the Master Level block begins, butted against the crop. One
# seam, in flat colour, where nothing is drawn.
#
# The strip's right edge is measured, not chosen. Sampling the render column by
# column, the chassis is 96 % red out to 46.0 pt and drops to 35 % at 46.3 where
# the Organ Model and Rotary blocks start. An earlier value of 48.0 took two
# points of those blocks and left two grey slivers down the left edge.
EDGE = pymupdf.Rect(FULL_LEFT, 182.58, 46.0, 302.46)


def render(pdf_path, outdir, dpis, full=False):
    crop = pymupdf.Rect(FULL_LEFT, CROP.y0, CROP.x1, CROP.y1) if full else CROP
    doc = pymupdf.open(pdf_path)
    if doc.page_count <= PANEL_PAGE:
        raise SystemExit(f"manual has {doc.page_count} pages, need > {PANEL_PAGE}")
    page = doc[PANEL_PAGE]

    aspect = crop.width / crop.height
    if not full and abs(aspect - EXPECTED_ASPECT) > ASPECT_TOLERANCE:
        raise SystemExit(
            f"crop aspect {aspect:.3f} is not the expected {EXPECTED_ASPECT} — "
            "the manual layout has changed, re-measure before trusting this"
        )

    # The panel is drawn, not placed: confirming there are vector paths inside
    # the crop is what distinguishes this from silently rendering blank page.
    paths = [d for d in page.get_drawings() if crop.intersects(d["rect"])]
    if len(paths) < 100:
        raise SystemExit(
            f"only {len(paths)} vector paths inside the crop — this page does "
            "not look like the panel artwork"
        )

    outdir = Path(outdir)
    outdir.mkdir(parents=True, exist_ok=True)
    written = []
    for dpi in dpis:
        body = page.get_pixmap(dpi=dpi, clip=crop)
        if full:
            pix = body
        else:
            edge = page.get_pixmap(dpi=dpi, clip=EDGE)
            # Same height by construction — both clips share the crop's y range.
            pix = pymupdf.Pixmap(body.colorspace, pymupdf.IRect(
                0, 0, edge.width + body.width, body.height), body.alpha)
            pix.set_rect(pix.irect, (255, 255, 255))
            edge.set_origin(0, 0)
            body.set_origin(edge.width, 0)
            pix.copy(edge, edge.irect)
            pix.copy(body, body.irect)
        stem = "electro6_full" if full else "electro6_panel"
        out = outdir / f"{stem}_{dpi}dpi.png"
        pix.save(out)
        written.append((out, pix.width, pix.height))
        print(f"  {pix.width:>5} x {pix.height:<5} @ {dpi:>5} dpi  ->  {out.name}")

    print(f"\ncrop {CROP.width:.1f} x {CROP.height:.1f} pt, aspect {aspect:.2f}")
    print(f"{len(paths)} vector paths inside the crop")
    return written


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    args = [a for a in sys.argv[3:] if not a.startswith("--")]
    dpi_list = [int(a) for a in args] or [150, 300, 600, 1200]
    render(sys.argv[1], sys.argv[2], dpi_list, full="--full" in sys.argv)
