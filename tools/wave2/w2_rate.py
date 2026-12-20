"""Settle the Wave 2 voice core's frame rate, then the pitch of its saw (wave2-port ticket 88).

The voice core writes 4 frames per pass; nothing in the DSP says how many passes a second holds.
The host firmware does, without an oscillator's pitch:

- `vibrato`: the proof. The host turns a rate x in Hz (2.0 up by 6 / 61 a step, the display's 2..8)
  into int(x * 2^24 * s) << 8, s = 1 / 21701.17 a double literal (0xC0133C70..0xC0133CE8): the part
  of a 32-bit cycle an update takes. The oracle's vibrato (`smpvib-oracle.json`, knob 35, 5.44 Hz)
  gives its cycle in passes, from one crossing of the note's own pitch to the next: Hz times passes
  is the passes a second;
- `attack`: the amp attack knob's display strings ("54 ms") against the passes of the golden's
  attack stage. Weaker: it needs "attack time" to mean the whole ramp, half of it would say F.

Then the saw: its period in frames from `osc.json`'s samples (linear zero crossings of lane 0), in
Hz at that rate. The meter is calibrated first on saws of known period.

    py -3.13 -I tools/wave2/w2_rate.py W2_CODE
"""

from __future__ import annotations

import argparse
import json
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import w2_env  # noqa: E402

DATA = HERE.parents[1] / "docs/research/data/wave2"
BASE = 0xC0000000
F = 43402.34375
FRAMES_PER_PASS = 4
SECONDS = 0xC01342E0  # the double s
# DM(0xC20BD) per knob value, what the booted ARM writes (run 2026-12-15: w2_wheel.run with
# `--set-midi 0xc008d9c0:0x8001f600=0x88/0x58`, kVibratoRate carried on CC 12): twice the law's
# word (0xC010E978), which the DSP halves. 35 is the boot's, and the goldens'.
VIB_RUN = {0: 0xC1400, 10: 0x120400, 35: 0x20DE00, 60: 0x2FB800}
ATTACK_STRINGS = 0xC01DB2AC  # 128 strings, 8 bytes each, copied to the display list at 0xC00F8B58
CASES = {36: "note=36", 48: "note=48", 60: "default", 72: "note=72", 84: "note=84"}


def cases(name: str) -> dict:
    return json.loads((DATA / name).read_text())["cases"]


def attack_seconds(code: bytes, knob: int) -> float:
    o = ATTACK_STRINGS - BASE + 8 * knob
    value, unit = code[o:code.index(b"\0", o)].decode().split()
    return float(value) * {"ms": 1e-3, "s": 1.0}[unit]


def attack_passes(stage: list[list]) -> int | None:
    """Passes of the attack stage, from the key on to the decay stage (None: cut by the key off)."""
    passes = [p for p, _ in stage]
    end = passes[passes.index(w2_env.ON_PASS) + 1]
    return None if end >= w2_env.OFF_PASS else end - w2_env.ON_PASS


def period(x: list[float]) -> float:
    """Mean period of x, from its falling crossings of 0."""
    z = [i + x[i] / (x[i] - x[i + 1]) for i in range(len(x) - 1) if x[i] > 0 >= x[i + 1]]
    return (z[-1] - z[0]) / (len(z) - 1)


def saw_frames(case: dict) -> list[float]:
    """Lane 0's frames from the pass after the key on's, as a falling saw (its jump goes up)."""
    hexes = case["out"][5 * 64:]
    words = [struct.unpack(">f", bytes.fromhex(hexes[i:i + 8]))[0] for i in range(0, len(hexes), 8)]
    x = [w for p in range(0, len(words), 8) for w in words[p:p + FRAMES_PER_PASS]]
    return [-w for w in x] if sum(b > a for a, b in zip(x, x[1:])) > len(x) / 2 else x


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("code", type=Path)
    code = ap.parse_args(argv).code.read_bytes()
    bad = 0

    def check(ok: bool, what: str) -> None:
        nonlocal bad
        bad += not ok
        print(f"  {'ok  ' if ok else 'FAIL'}  {what}")

    s, = struct.unpack_from("<d", code, SECONDS - BASE)
    check({k: 2 * (int((2 + k * 6 / 61) * 2**24 * s) << 8) for k in VIB_RUN} == VIB_RUN,
          f"the ARM's vibrato words follow the law at {1 / s:.3f} updates a second")
    vib = cases("smpvib-oracle.json")
    own = int(vib["off,note=60"]["request"][0], 16)
    hz = 2 + 35 * 6 / 61
    cycle = period([float(int(w, 16) - own) for w in vib["on,note=60"]["request"]])
    check(abs(hz * cycle * s - 1) < 0.01,
          f"an update is a pass: {hz:.3f} Hz at {cycle:.1f} passes a cycle, {hz * cycle:.0f} passes a second")
    rate = FRAMES_PER_PASS / s
    check(abs(rate / (2 * F) - 1) < 1e-6, f"the voice writes {rate:.2f} frames a second, 2F")

    amp = cases("env-amp.json")
    for v in w2_env.TIME_VALUES:
        n = attack_passes(amp[f"attack={v}"]["stage"]) if f"attack={v}" in amp else None
        if n is None or n < 40:  # cut by the key off, or under the strings' two digits
            continue
        t = attack_seconds(code, v)
        check(abs(n / t * s - 1) < 0.05, f"attack {v}: {n} passes for {t * 1e3:g} ms, {n / t:.0f} a second")

    for p in (100.25, 331.615, 663.23):
        got = period([1 - 2 * ((i / p) % 1.0) for i in range(8000)])
        check(abs(got - p) < 0.01, f"calibration: a saw of {p} frames measures {got:.3f}")
    osc = cases("osc.json")
    for note, name in CASES.items():
        p = period(saw_frames(osc[name]))
        tempered = 440 * 2 ** ((note - 69) / 12)
        check(abs(rate / p / tempered - 1) < 1e-3,
              f"note {note}: {p:.3f} frames, {rate / p:.3f} Hz ({F / p:.3f} at F), tempered {tempered:.3f}")
    print(f"{bad} failures")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
