"""Capture the Wave 2 sample vibrato in the SHARC oracle (wave2-port ticket 82).

The sample voice routine 0x1243A9 runs a modulation block at 0x12444C..0x1245E2 after its
interpolator (wave2-firmware.md 2.2.75). Its pitch output is the modulation word DM(-26, I6) of
the voice, which the head of the next pass folds into the stream request word,
`2 (s + s m)` (2.2.73). So in the oracle a pitch vibrato shows in the request word and not in the
samples: the stream hardware, not the DSP, plays the sample at the requested rate.

The words are the ARM's (`w2_smpvib_words.py --vib-words`): `smpvib-core1-words.txt` holds the
panel vibrato's words at pass 150 (`kVibratoMode`) and the sample vibrato's at pass 200
(`SmpVibState`, `SmpVibPitchModEnable`, `SmpVibPitchModC4`), after the boot's and the sample
bank's words (as `w2_smpflt.py`). Case `off` replays the pass-150 lines only, `on` both. Voice 0 is
fed a noise from pass 250 and keyed at pass 300; per pass the oracle records voice 0's request
word (R10 at the store 0x1243D4) and its eight filter-entry words (0x1245E4), kept as a digest.

    py -3.13 -I tools/wave2/w2_smpvib.py SHARC_ORG_EXE W2_VOICE_CORE_SRAM --json OUT
    py -3.13 -I tools/wave2/w2_smpvib.py SHARC_ORG_EXE W2_VOICE_CORE_SRAM --check GOLDEN
"""

from __future__ import annotations

import argparse
import hashlib
import json
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import w2_smpflt as m  # noqa: E402

VIB = m.BOOT.parent / "smpvib-core1-words.txt"
STORE = 0x1243D4
PASSES = 8000
NOTES = (48, 60, 72)


def vib_lines(on: bool) -> list[str]:
    return [line for line in VIB.read_text().splitlines() if on or not line.startswith("200 ")]


def run(exe: str, sram: str, on: bool, note: int) -> dict[str, object]:
    with tempfile.TemporaryDirectory() as tmp:
        script = Path(tmp) / "msgs.txt"
        lines = m.WORDS_TEXT.splitlines() + vib_lines(on)
        lines += [f"{m.FEED_PASS + i // 4} {m.FEED + i % 4:#x} {w:#x}" for i, w in enumerate(m.feed("noise"))]
        lines.append(f"{m.ON_PASS} {m.KEY:#x} {m.key_on(note, 100):#x}")
        script.write_text("\n".join(lines) + "\n", newline="\n")
        traces = {}
        for pc, dm in ((STORE, "0xc0000:1"), (m.ENTRY, f"{m.SAMPLES:#x}:8")):
            out = subprocess.run([sys.executable, "-I", str(m.ORACLE), exe, sram, "--passes", str(PASSES),
                                  "--msg-base", "0", "--msg-script", str(script),
                                  "--trace", f"{pc:#x}:{pc:#x}:{16 * PASSES + 16}", "--trace-dm", dm],
                                 check=True, capture_output=True, text=True).stdout
            traces[pc] = m.parse_trace(out) if pc == m.ENTRY else request_trace(out)
    first = m.ON_PASS + 1
    missing = [p for p in range(first, PASSES) if m.VOICE0 not in traces[STORE].get(p, {})
               or m.VOICE0 not in traces[m.ENTRY].get(p, {})]
    if missing:
        raise RuntimeError(f"note {note}: no voice 0 line at passes {missing[:4]}...")
    samples = "".join(traces[m.ENTRY][p][m.VOICE0] for p in range(first, PASSES))
    return {"request": [traces[STORE][p][m.VOICE0] for p in range(first, PASSES)],
            "samples_sha256": hashlib.sha256(samples.encode()).hexdigest()}


def request_trace(text: str) -> dict[int, dict[int, str]]:
    """Per pass, per I2 of a line at the request store, R10 (the request word)."""
    out: dict[int, dict[int, str]] = {}
    for line in text.splitlines():
        if line.startswith("pass "):
            current = out.setdefault(int(line.split()[1][:-1]), {})
        elif line.startswith("  trace pc"):
            t = line.split()
            current[int(t[t.index("I") + 3], 16)] = f"{int(t[t.index('R') + 11], 16):08x}"
    return out


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("exe")
    ap.add_argument("sram")
    ap.add_argument("--json", type=Path, help="write the golden candidate here")
    ap.add_argument("--check", type=Path, help="rerun and compare with this golden file")
    ns = ap.parse_args(argv)
    words = m.WORDS_TEXT + VIB.read_text()
    sha = hashlib.sha256(words.encode()).hexdigest()
    cases = [(f"{'on' if on else 'off'},note={n}", on, n) for on in (False, True) for n in NOTES]
    with ThreadPoolExecutor(6) as pool:
        results = list(pool.map(lambda c: run(ns.exe, ns.sram, c[1], c[2]), cases))
    got = dict(zip((c[0] for c in cases), results, strict=True))
    if ns.check:
        golden = json.loads(ns.check.read_text())
        if golden["words_sha256"] != sha:
            print("words differ from the golden's")
            return 1
        bad = [k for k in got if got[k] != golden["cases"][k]]
        for k in got:
            print(f"{k:16s} {'DIFFERS' if k in bad else 'ok'}")
        return 1 if bad else 0
    for k, r in got.items():
        req = [int(w, 16) for w in r["request"]]
        print(f"{k:16s} request min {min(req):08x} max {max(req):08x} samples {r['samples_sha256'][:16]}")
    if ns.json:
        out = {"source": "w2_smpvib.py: Wave 2 OS v1.24 voice core (image 1 core 1) in sharc-org, bank 4",
               "words_sha256": sha, "passes": PASSES, "on_pass": m.ON_PASS,
               "capture": {"request": f"voice 0's R10 at pc {STORE:#x} per pass from {m.ON_PASS + 1} (velocity 100)",
                           "samples_sha256": f"sha256 of DM({m.SAMPLES:#x}..+8) at pc {m.ENTRY:#x} for "
                                             f"I2 = {m.VOICE0:#x}, passes {m.ON_PASS + 1}..{PASSES - 1}, "
                                             "8 x 8 hex digits per pass"},
               "cases": got}
        ns.json.write_text(json.dumps(out, indent=1), newline="\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
