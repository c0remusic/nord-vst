# Gig Performer already does this?

Type: research
Status: resolved

## Question

Does Gig Performer (or Cantabile, or MainStage) already deliver the workflow
this effort is about - a fixed one-screen panel of knobs and buttons bound to
hosted plugin parameters, with splits, a section mixer, and instant program
switching?

This was raised from memory and never verified. It matters more than any other
open question: if the answer is "yes, and a weekend of configuration gets you
there", the destination should be redrawn rather than built toward.

Resolve specifically:

- Does Gig Performer's panel/widget editor bind arbitrary widgets to hosted
  plugin parameters, and can panels be laid out freely over a background image?
- Do any of them run as a plugin inside a DAW, or standalone only?
- Can any of them express a signed-depth modulation of a hosted parameter from
  a wheel/aftertouch/pedal source - i.e. Morph - or only static bindings?

The third bullet is the discriminator. The first two probably already exist;
Morph is the feature nothing else was claimed to have.

## Ableton Live is a third candidate, and it already answers the discriminator

Checked against the Live manual on 2026-08-14, so this is documented rather than
remembered. Live is installed and owned.

- **Macro Controls are Morph.** "A bank of knobs, each capable of addressing any
  number of parameters from any devices in a Rack" — and the manual's own phrase
  for the use case is "defining exotic, **multi-parameter morphs**". The Mapping
  Browser lists every mapping with its **Min and Max ranges**, editable at any
  time and "quickly **inverted** with a context menu command". One source, many
  hosted-plugin parameters, each with its own range and direction. That is
  signed-depth modulation of hosted parameters, shipped, with a management UI.
- **Configure Mode is the panel problem.** Click a parameter in the plugin
  window and it appears on Live's panel; parameters reorder by drag, delete by
  key, and the set is saved with the Set. A configured plugin can be frozen into
  a Rack for reuse.
- **Macro Variations are Layer Scenes.** Stored states of the Macro Controls,
  launched instantly — the same job as Nord's Layer Scene I/II and arguably its
  Live-mode slots.

So the claim that "Morph is the one thing nothing else does" was wrong, and it
was load-bearing in the argument for building this at all. Resolve this ticket
against Live as seriously as against Gig Performer.

What Live still does not give: a Nord panel, a Nord program model, and running
as a plugin inside another DAW. Whether that residue is worth building is the
real question this ticket now decides.

## Answer

Checked against vendor documentation and vendor forum statements on 2026-08-14.
**No existing host already does this — but the reason is not Morph.** Morph is
now matched three separate ways, and the unique residue has collapsed to three
things, only one of which is substantial.

### Bullet 3 first, because it was named the discriminator

Signed-depth modulation of hosted plugin parameters from one source is **not**
unique. Three products ship it:

- **Ableton Live** — already documented above: Macro Controls, one knob to any
  number of parameters, per-mapping Min/Max, invertible from a context menu.
- **Gig Performer** — two mechanisms. The **26 Widget Groups (A–Z)** "enable you
  to control multiple parameters from any or all of the widgets assigned to that
  group": moving one widget moves every other widget in its group, each bound to
  its own plugin parameter. Each widget's mapping carries a **curve** between
  widget value and "Scaled Value" — the value actually sent to the parameter —
  and the curve has a **Reverse button that inverts it horizontally**. Per-target
  range and per-target direction, which is signed depth. Above that sits
  **GPScript**: give plugins GPScript handles, name the widget, and an
  `On WidgetValueChanged` callback calls `SetParameter(PluginName, ParamNumber,
  value)` for as many targets as you like — the manual's phrase is "virtually
  unlimited flexibility", no documented ceiling.
- **Cantabile** — the Bindings system maps a source to a target through a
  **Mapper** that "control[s] how values are mapped between the source and
  target values". Targets include hosted plugin parameters, reachable by opening
  the plugin editor and choosing *Create Parameter Binding*. Multiple bindings
  may share one source, so one controller drives many parameters.

Sources: aftertouch is a first-class message class in Gig Performer — channel
pressure is recognised in Learn mode (to the point that the manual warns it can
be learned by accident while a note is held), and MIDI In block parameters are
themselves widget-drivable. Mod wheel and expression pedal are ordinary CCs and
need no special support anywhere.

**Consequence: the argument for building this cannot rest on Morph.** That was
already conceded against Live; it now also fails against two hosts the user does
not even own. The map's warning was correct.

### Bullet 1 — panel editor over a background image

**Half.** Widget-to-parameter binding is first-class in Gig Performer: a plugin
drop-down, a searchable parameter list, and a **Learn Parameter** button that
opens the plugin's own editor and turns red while learning. Widgets are freely
positioned on panels with alignment and distribution tools.

**But the background image is not there.** Panel appearance is a choice of fill
colour, outline, roundness and a built-in texture — no user-supplied image.
Widget appearance is a choice among built-in widget types; no filmstrips, no
PNG skins. A community request for "the possibility of loading custom images"
drew no developer answer. On the extensions SDK the answer was explicit: asked
whether custom widgets can be added to a rack panel, a Gig Performer developer
replied **"No, it does not"**, adding that a separate window of custom widgets
is possible but that there is no way to place them on a rack panel.

So the one estimate the whole panel plan rests on — a photograph of the Nord
panel as the UI background — **is not reachable in Gig Performer at all.** It is
not reachable in Live or Cantabile either; neither has a free-layout graphic
panel surface.

### Bullet 2 — plugin inside a DAW

**No, for every candidate.** Gig Performer is a standalone host and is not
designed to run as a plugin; the integration story is **GP Relayer**, a plugin
that relays audio and MIDI between a still-standalone Gig Performer and the DAW.
Cantabile is likewise a standalone host. Live is a DAW, not a plugin.

### MainStage

Ruled out on platform without further research: macOS only, and this project is
Windows. It is also standalone, not a plugin.

### What this ticket decides

The residue that no product on this machine or off it provides, in order of
weight:

1. **A Nord panel.** The only genuinely unmatched capability. Every candidate
   binds hosted parameters well; none will draw a user-supplied panel image with
   controls placed on it. If the panel is what the user wants, it must be built.
2. **Plugin form factor inside a DAW.** Unmatched, but its value depends on
   whether the instrument is ever wanted inside a session rather than in front
   of one.
3. **The Nord program model.** Unmatched, and cheap once 1 exists.

**Morph is struck from the justification.** The destination should be redrawn
around the panel, or abandoned — and that is a decision for the user, carried by
ticket 05 (*Morph scope*) and by the panel tickets 02 and 07, not by this one.
Note the ordering trap this creates: **ticket 07 (*Panel image obtainable?*) is
now load-bearing for the entire effort**, not a downstream detail. If no usable
panel image exists, reason 1 evaporates and with it most of the case for
building anything.

Sources:
[Panels view](https://gigperformer.com/docs/GP4UserManual/panels-view.html) ·
[Widget Properties inspector](https://gigperformer.com/docs/GP4UserManual/widget-properties-inspector.html) ·
[Control multiple parameters with one widget](https://gigperformer.com/docs/GP4UserManual/how-to-control-multiple-parameters-with-widget.html) ·
[Working with panels and widgets](https://gigperformer.com/working-with-panels-and-widgets) ·
[Widgets (GP5)](https://gigperformer.com/docs_5_0/UserManualOnline/widgets.html) ·
[Custom widget images (forum)](https://community.gigperformer.com/t/custom-widgets-images/17222) ·
[Custom widgets — SDK answer (forum)](https://community.gigperformer.com/t/custom-widgets/26944) ·
[Gig Performer 5](https://gigperformer.com/gig-performer-5) ·
[VST version of Gig Performer (forum)](https://community.gigperformer.com/t/vst-version-of-gig-performer/11140) ·
[Cantabile Bindings](https://www.cantabilesoftware.com/guides/bindings) ·
[Controlling a parameter with aftertouch (forum)](https://community.gigperformer.com/t/controlling-a-parameter-with-aftertouch/2796)
