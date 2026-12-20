# 01: The editor's redraw cost and its look at every display scale

**What to build:** The panel stays sharp at every Windows display scale and on a window sized up, and moving one control redraws only what changed, so the editor costs little while a knob turns or a meter moves. The work starts by measuring; a change lands only where a measurement shows the cost or a capture shows the blur.

**Blocked by:** None (can start immediately).

**Status:** done, no change to the editor (see Measured)

## What the code does today (read on 2026-12-04, master 432d238, JUCE 8.0.6, the JUCE 9.0.6 source read for the renderer)

- **Redraw:** `NordVstEditor::timerCallback` runs at 30 Hz and calls `repaint()` with no area whenever any of the parameters it watches has moved (`source/plugin/PluginEditor.cpp:106`). Every repaint fills the window, draws the whole background, every meter segment, arrow, lamp, every knob frame and every fader cap (`NordVstEditor::paint`). Other `repaint()` calls in the editor are whole-window too (lines 134, 315, 337, 373, 390, 399, 409, 430, 447).
- **Renderer:** on Windows a JUCE window draws with Direct2D unless it runs under Wine (VERIFIED in the JUCE 9.0.6 source: `juce_Windowing_windows.cpp:4979`, `renderer = juce_isRunningInWine() ? 0 : 1`, index 1 of `contextDescriptors<GDIRenderContext, D2DRenderContext>`). The plugin does not choose an engine. So OpenGL would replace a GPU path, not a software one; it is not the first lever.
- **Display scale:** the code never calls `juce::Displays`. The background is cached at the window's physical size: `g.getInternalContext().getPhysicalPixelScaleFactor()` times the rack's bounds, rescaled with high quality, and re-made whenever that size changes, which covers a move between monitors of different scale. The rack image is 3195 x 2594 px (`RackLayout.h`), so the background is downscaled up to a physical width of 3195 px and upscaled (soft) past it: at 200 % that is a window wider than about 1597 logical px; the default is 1400.
- **Sprites:** knob frames (160 px), lamps, arrows, segments and fader caps are drawn from their rack-pixel images and scaled by `drawImage` at every paint, at the context's default resampling quality, not cached per scale. At the default size a 160 px knob frame lands at about 70 logical px (2.3x down at 100 %). Whether that looks aliased or soft has not been looked at.

None of this is measured. The renderer line is VERIFIED; the rest is read from the code, not seen on screen.

## Acceptance

- [ ] Measured first: the editor's paint time and the message thread's load while one knob is turned and while the meters move, at the default size and at full screen, on Direct2D. The numbers decide whether the redraw work below is worth doing.
- [ ] If it is: a moved control repaints only its own area (and the meter only its ladder), and the measured paint time drops; a test or a capture shows a control's change still draws (a known-bad case: a missed area leaves the old frame on screen).
- [ ] The panel captured at 100 %, 150 % and 200 % display scale (or the same scales forced on the graphics context in a headless render), at the default size and at full screen, each crop judged against the rack image at the same physical size: background, a knob, a lamp, a fader cap, the screen text. Blur or aliasing found is fixed (for instance sprites cached at the physical scale, as the background is) and recaptured.
- [ ] OpenGL is tried only if Direct2D measured above still costs too much, and the result is measured the same way.

## Measured (2026-12-05, master 47c80a5, JUCE 9.0.6)

Tools: `nordvst_editor_bench` (`tools/editor_bench.cpp`) times every `paint()` of the editor, on screen in its own window (Direct2D) while a timer moves the GLIDE knob at 60 Hz, then headless through the software renderer. `nordvst_editor_bench --snap <dir>` writes the editor at the rack's own size and at each width x physical scale, and `tools/editor_scale_check.py <dir> [montage.png]` compares crops (a knob, a fader cap, a lamp, the SYNTH screen, a background patch) with the 1:1 render resampled by Lanczos to the same physical size.

Display of the run: one monitor, 3440 x 1392 work area, scale 1.0.

| Case | Paints | Median | p95 | Max | Message thread |
|---|---|---|---|---|---|
| On screen, width 1400, nothing moves | 6 in 2 s | 0.40 ms | 0.71 | 0.71 | 0.1 % |
| On screen, width 1400, knob at 60 Hz | 119 in 4 s | 0.35 ms | 0.49 | 0.56 | 1.1 % |
| On screen, width 1666 (full height), knob at 60 Hz | 118 in 4 s | 0.36 ms | 0.45 | 0.48 | 1.1 % |
| Headless software, width 1400, scale 1 / 2 | 30 | 0.66 / 0.80 ms | 0.86 / 0.99 | | |
| Headless software, width 1666, scale 1 / 2 | 30 | 0.69 / 0.83 ms | 0.96 / 1.17 | | |

The editor repaints at its timer's 30 Hz however fast the knob moves. A whole-window paint costs under 1 ms on both renderers, about 1 % of the message thread. **Area-only repaint and OpenGL are not worth doing** on these numbers: there is under a millisecond a frame to win. Not measured: the GPU flush Direct2D runs after `paint()` returns (the timing covers the drawing commands only), and a slower machine.

Scale (`editor_scale_check.py`; sharp = the crop's mean gradient over the reference's):

| Render | knob | fader | lamp | screen text | background |
|---|---|---|---|---|---|
| 1400 x 1.0 | 0.91 | 0.96 | 0.80 | 1.01 | 0.86 |
| 1400 x 1.5 | 0.95 | 0.92 | 0.88 | 0.91 | 0.94 |
| 1400 x 2.0 | 1.02 | 0.98 | 1.01 | 1.00 | 1.04 |
| 1666 x 1.0 | 0.92 | 0.93 | 0.85 | 0.92 | 0.89 |
| 1666 x 1.5 | 0.97 | 0.95 | 0.92 | 0.98 | 0.97 |
| 1666 x 2.0 | 1.02 | 1.00 | 1.06 | 0.99 | 1.06 |

At 100 % the sprites and the background land slightly softer than a Lanczos resample (0.80 to 0.96); at 150 % and 200 % within 0.08 of it. The montage of the 100 % crops beside their references shows no blur or stair-stepping an eye picks out. **No fix.** Known bad, seen: the same render blurred (Gaussian 1.2 px) reads 0.42 to 0.74; nearest-neighbour downscaling (aliased) reads only 1.03 to 1.13, so the check is weak on aliasing and the montage carries that half. The screen text's rms (7 to 22 of 255) is vector text drawn at each size against downscaled text, not a defect.

Not covered: Windows actually set to 150 % or 200 % (the renders force the scale on JUCE's software renderer; this display runs at 100 %, and the system scale was not changed), Direct2D's own image resampling (it may differ from the software renderer's), and a second monitor of another scale. Reopen if a slower machine or a real 150 % / 200 % display shows otherwise.
