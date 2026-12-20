"""Names what is wrong in nordvst_program_sweep's files (tools/program_sweep.cpp, whose head says their lines).

    python tools/program_sweep.py FILE.tsv... [--md OUT.md]

Prints a tab-separated line a fault: the fault, the item, its size and where, and what explains it when the
item's own settings do. The faults, worst first:

    unloaded    the importer refused it
    silent      no key sounds at velocity 120
    endless     still sounding, or a voice still held, 130 s after the key-up
    dead layer  a layer that is on and in its KB ZONE sounds on no key
    some keys   silent on some keys
    layer keys  a layer that sounds elsewhere does not on some keys of its zone, where another one does
    late        the first sound comes over half a second after the key
    backwards   120 plays quieter than 30 on most keys
    flat        120 and 30 within half a decibel of each other on every key
    loud note   one note above 0 dBFS
    loud chord  a four-note chord at velocity 100 above 0 dBFS
    long        still sounding 10 s after the key-up, and not endless
    missing     the importer says a sound is not in the library

What it does not see: a sound that is wrong, out of tune or cut short; scene II; a key off the 3-semitone grid;
a note under the pedal.
"""

import argparse
import statistics
import sys
from collections import Counter
from typing import NamedTuple

KEYS = list(range(21, 109, 3))
LAYERS = ["piano.a", "piano.b", "synth.a", "synth.b", "synth.c"]
SOURCES = ["wheel", "pressure", "pedal"]
HEARD, QUIET = -80.0, -100.0   # program_sweep.cpp's kHeard and kQuiet
ORDER = ["unloaded", "silent", "endless", "dead layer", "some keys", "layer keys", "late", "backwards", "flat", "loud note",
         "loud chord", "long", "missing"]


class Note(NamedTuple):
    first: float
    rms: float
    peak: float
    layers: list


class End(NamedTuple):
    key: int
    limit: float
    seconds: float
    before: float
    last: float
    voices: int


class Item:
    def __init__(self, kind, name, loaded, organ, note):
        self.kind, self.name, self.loaded, self.organ, self.note = kind, name, loaded == "1", organ == "1", note
        self.params, self.sounds, self.morphs, self.zones = {}, {}, {}, {}
        self.notes = {}          # (key, velocity): Note
        self.alone, self.ends, self.chords, self.odd = {}, [], {}, []
        self.done = False

    def on(self, layer):
        section = self.params.get(layer.split(".")[0] + ".section.on", 1.0)   # none in a file older than PIANO ON and SYNTH ON
        return self.params[layer + ".on"] > 0.5 and section > 0.5

    def level(self, layer):
        return self.params[layer + ".level"]


def read(paths):
    items = []
    for path in paths:
        for line in open(path, encoding="utf-8"):
            if not line.endswith("\n"):   # a run stopped as it wrote
                break
            what, *f = line.rstrip("\n").split("\t")
            if what == "ITEM":
                items.append(Item(*f))
                continue
            it = items[-1]
            if what == "P":
                it.params[f[0]] = float(f[1])
            elif what == "S":
                it.sounds[f[0]] = f[1]
            elif what == "M":
                it.morphs[f[0]] = [float(x) for x in f[1:]]
            elif what == "Z":
                it.zones[f[0]] = dict(zip(KEYS, map(float, f[1:])))
            elif what == "N":
                it.notes[int(f[0]), f[1]] = Note(*map(float, f[2:5]), [float(x) for x in f[5:]])
            elif what == "A":
                it.alone[int(f[0]), int(f[1])] = float(f[2])
            elif what == "E":
                it.ends.append(End(int(f[0]), *map(float, f[1:5]), int(f[5])))
            elif what == "C":
                it.chords[int(f[0])] = float(f[1])
            elif what == "X":
                it.odd.append(f[0])
            elif what == "DONE":
                it.done = True
    return items


def span(keys):
    """21 24 27 60 -> 21-27, 60"""
    out = []
    for k in keys:
        if out and k - out[-1][1] == 3:
            out[-1][1] = k
        else:
            out.append([k, k])
    return ", ".join(str(a) if a == b else f"{a}-{b}" for a, b in out)


def why_layer(it, layer, keys):
    """What its own settings say of a layer that is on and silent on `keys`."""
    said = [n for n in it.note.split(" | ") if n.startswith(("PIANO " + layer[-1].upper() + ":") if layer[0] == "p" else layer[-1].upper() + ":")
            and "silent" in n]
    if said:
        return said[0]
    if not it.sounds.get(layer) and (layer[0] == "p" or it.params[layer + ".mode"] < 0.5):
        return "no sound loaded"
    at = LAYERS.index(layer)
    up = [k for k in keys if (k, "m120") in it.notes and it.notes[k, "m120"].layers[at] >= HEARD]
    moved = [m for m in it.morphs if m.startswith(layer)]
    if it.level(layer) == 0.0:
        return "LEVEL 0" + (", heard with the Morphs up" if up else "")
    if up:
        return "heard with the Morphs up: " + ", ".join(m.removeprefix(layer + ".") for m in moved)
    return octave(it, layer, keys)


def octave(it, layer, keys):
    """The notes OCTAVE makes of `keys`, when it is shifted."""
    shift = 12 * (round(it.params[layer + ".octave"]) - 2)
    return f"{layer} OCTAVE {shift // 12:+d}: notes {span([k + shift for k in keys])}" if shift else ""


def faults(it):
    """(fault, size, where, why)"""
    if not it.loaded:
        yield "unloaded", 0.0, "", it.note
        return
    if "not in the library" in it.note:
        yield "missing", 0.0, "", it.note
    on = [l for l in LAYERS if it.on(l)]
    top = {k: it.notes[k, "120"] for k in KEYS}
    silent = [k for k in KEYS if top[k].peak < HEARD]

    def heard_by(keys):
        return sorted({SOURCES[s] for k in keys for s in range(3) if it.alone.get((k, s), -180.0) >= HEARD})

    if len(silent) == len(KEYS):
        why = []
        if not on:
            why.append("no PIANO nor SYNTH layer on" + (", ORGAN alone" if it.organ else ""))
        if by := heard_by(silent):
            why.append("heard with " + ", ".join(by) + " up")
        why += [f"{l}: {w}" for l in on if (w := why_layer(it, l, silent))]
        yield "silent", 0.0, "every key", "; ".join(why)
    elif silent:
        out = [k for k in silent if not any(it.zones[l][k] > 0.0 for l in on)]
        rest = [k for k in silent if k not in out]
        if out:
            yield "some keys", float(len(out)), span(out), "KB ZONE: no layer there" + (", ORGAN on" if it.organ else "")
        if rest:
            by = heard_by(rest)
            yield "some keys", float(len(rest)), span(rest), "heard with " + ", ".join(by) + " up" if by else "; ".join(w for l in on if (w := why_layer(it, l, rest)))

    for i, l in enumerate(LAYERS):
        if l not in on:
            continue
        zone = [k for k in KEYS if it.zones[l][k] > 0.0]
        dead = [k for k in zone if top[k].layers[i] < HEARD]
        if not zone:
            yield "dead layer", 0.0, l, "KB ZONE: no key"
        elif dead == zone:
            if len(silent) < len(KEYS):
                yield "dead layer", float(len(dead)), f"{l} {it.sounds.get(l, '')}: {span(dead)}", why_layer(it, l, dead)
        elif dead := [k for k in dead if k not in silent]:
            yield "layer keys", float(len(dead)), f"{l} {it.sounds.get(l, '')}: {span(dead)}", why_layer(it, l, dead)

    if late := [k for k in KEYS if top[k].first > 500.0]:
        yield "late", max(top[k].first for k in late), span(late), ""
    soft = {k: it.notes[k, "30"] for k in KEYS if (k, "30") in it.notes}   # none under --brief
    steps = [top[k].rms - soft[k].rms for k in soft if top[k].peak >= HEARD and soft[k].peak >= HEARD]
    if steps:
        middle = statistics.median(steps)
        if max(abs(s) for s in steps) < 0.5:
            yield "flat", middle, "", velocity(it)
        elif middle < -0.5:
            yield "backwards", middle, f"{min(steps):.1f} to {max(steps):.1f} dB", velocity(it)

    last = it.ends[-1]
    if last.limit == 130.0 and (last.last >= QUIET or last.voices > 0):
        yield "endless", last.last, f"key {last.key}, {last.voices} voices, {last.last - last.before:+.2f} dB in the last second", holds(it)
    elif long := [e for e in it.ends if e.limit == 10.0 and e.last >= QUIET]:
        yield "long", last.seconds if last.limit == 130.0 else 10.0, span([e.key for e in long]), holds(it)

    peak, key, at = max((n.peak, k, v) for (k, v), n in it.notes.items() if v != "m120")
    if peak > 0.0:
        yield "loud note", peak, f"key {key} at {at}", loudest(it, key)
    root = max(it.chords, key=it.chords.get, default=0)   # none under --brief
    if it.chords.get(root, 0.0) > 0.0:
        yield "loud chord", it.chords[root], f"root {root}", loudest(it, root)


def velocity(it):
    """Each layer's settings that velocity reaches."""
    return "; ".join(f"{l}: " + ", ".join(f"{n} {it.params.get(f'{l}.{n}', 0.0):g}" for n in
                                          (["touch"] if l[0] == "p" else ["ampenv.vel", "filter.vel", "osc.env.vel"]))
                     for l in LAYERS if it.on(l))


def holds(it):
    """What may hold a sound after the key."""
    out = []
    for l in LAYERS:
        if not it.on(l):
            continue
        p = {n: it.params.get(f"{l}.{n}") for n in ("release", "arp.run", "delay.on", "delay.feedback", "reverb.on", "kb.exclude")}
        if l[0] == "s" and it.params.get("synth.kb.hold", 0.0) > 0.5 and not p["kb.exclude"]:
            out.append(f"{l} KB HOLD")
        if p["delay.on"] and (p["delay.feedback"] or 0.0) > 0.7:
            out.append(f"{l} DELAY feedback {p['delay.feedback']:.2f}")
        if l[0] == "s" and (p["release"] or 0.0) > 0.7:
            out.append(f"{l} RELEASE {p['release']:.2f}")
        if p["reverb.on"]:
            out.append(f"{l} REVERB")
    return ", ".join(out)


def loudest(it, key):
    near = min(KEYS, key=lambda k: abs(k - key))
    peaks = it.notes[near, "120"].layers
    return ", ".join(f"{l} {peaks[i]:.1f}" for i, l in enumerate(LAYERS) if peaks[i] >= -20.0)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("files", nargs="+")
    parser.add_argument("--md")
    args = parser.parse_args()
    items = read(args.files)
    cut = [i.name for i in items if not i.done]
    items = [i for i in items if i.done]
    rows = [(f, i.name, size, where, why) for i in items for f, size, where, why in faults(i)]
    rows.sort(key=lambda r: (ORDER.index(r[0]), -abs(r[2]), r[1]))
    for f, name, size, where, why in rows:
        print(f"{f}\t{name}\t{size:.2f}\t{where}\t{why}")
    print(f"{len(items)} items, {len(items) - len({r[1] for r in rows})} with no fault; "
          + ", ".join(f"{n} {f}" for f, n in sorted(Counter(r[0] for r in rows).items(), key=lambda x: ORDER.index(x[0]))), file=sys.stderr)
    for name in cut:
        print(f"CUT SHORT: {name}", file=sys.stderr)
    for i in items:
        for what in sorted(set(i.odd)):
            print(f"ODD: {i.name}: {what}", file=sys.stderr)
    if args.md:
        with open(args.md, "w", encoding="utf-8", newline="\n") as out:
            for fault in ORDER:
                mine = [r for r in rows if r[0] == fault]
                if not mine:
                    continue
                out.write(f"\n### {fault}: {len(mine)}\n\n| Item | Size | Where | Why |\n|---|---|---|---|\n")
                for _, name, size, where, why in mine:
                    out.write("| " + " | ".join(x.replace("|", "/") for x in (name, f"{size:.1f}", where, why)) + " |\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
