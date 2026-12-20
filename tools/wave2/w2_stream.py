"""Capture the Wave 2 sample stream door in the SHARC oracle (wave2-port ticket 78).

The sample voice routine 0x1243A9 writes one request word per voice per pass to the out block,
DM(DM(0xC0204) + v), and reads four words per voice from the in block, DM(DM(0xC0205) + 4 v)
(wave2-firmware.md 2.2.73). With the boot's and the sample bank's words (as `w2_smpflt.py`),
voice 0 keyed at pass 300, this records:

- `request`: voice 0's request word (R10 at the store 0x1243D4) for several notes;
- `impulse`: for each of the four buffer words, 1.0 written at one pass (zero elsewhere), voice
  0's eight sample words at the sample filter's entry 0x1245E4 over the following passes (four
  samples per pass, lanes x and y interleaved);
- `silent`: the same with no feed at all (the failing path: every word stays 0).

    py -3.13 -I tools/wave2/w2_stream.py SHARC_ORG_EXE W2_VOICE_CORE_SRAM --json OUT
"""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import w2_smpflt as m  # noqa: E402

STORE = 0x1243D4
NOTES = (36, 48, 60, 72, 84)
AT = m.ON_PASS + 10
AFTER = 8


def oracle(exe: str, sram: str, feed: dict[int, list[float]], note: int, passes: int, pc: int, dm: str) -> str:
    with tempfile.TemporaryDirectory() as tmp:
        script = Path(tmp) / "msgs.txt"
        lines = m.WORDS_TEXT.splitlines()
        lines += [f"{p} {m.FEED + k:#x} {m.f2w(v):#x}" for p, vs in sorted(feed.items()) for k, v in enumerate(vs)]
        lines.append(f"{m.ON_PASS} {m.KEY:#x} {m.key_on(note, 100):#x}")
        script.write_text("\n".join(lines) + "\n", newline="\n")
        return subprocess.run([sys.executable, "-I", str(m.ORACLE), exe, sram, "--passes", str(passes),
                               "--msg-base", "0", "--msg-script", str(script),
                               "--trace", f"{pc:#x}:{pc:#x}:{16 * passes + 16}", "--trace-dm", dm],
                              check=True, capture_output=True, text=True).stdout


def request(exe: str, sram: str, note: int) -> str:
    """Voice 0's R10 at the request store, on the pass after the key on."""
    out, cur = oracle(exe, sram, {}, note, m.ON_PASS + 2, STORE, "0xc0000:1"), None
    for line in out.splitlines():
        if line.startswith("pass "):
            cur = int(line.split()[1][:-1])
        elif line.startswith("  trace pc") and cur == m.ON_PASS + 1:
            t = line.split()
            if int(t[t.index("I") + 3], 16) == m.VOICE0:
                return f"{int(t[t.index('R') + 11], 16):08x}"
    raise RuntimeError(f"note {note}: no voice 0 request")


def samples(exe: str, sram: str, word: int | None) -> list[str]:
    """Voice 0's eight filter-entry words per pass from AT, with 1.0 on buffer word `word` at AT."""
    passes = AT + AFTER
    feed = {} if word is None else {p: [1.0 if p == AT and k == word else 0.0 for k in range(4)]
                                     for p in range(m.FEED_PASS, passes)}
    tr = m.parse_trace(oracle(exe, sram, feed, 60, passes, m.ENTRY, f"{m.SAMPLES:#x}:8"))
    return [tr[p][m.VOICE0] for p in range(AT, passes)]


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("exe")
    ap.add_argument("sram")
    ap.add_argument("--json", type=Path, required=True)
    ns = ap.parse_args(argv)
    with ThreadPoolExecutor(6) as pool:
        req = dict(zip(NOTES, pool.map(lambda n: request(ns.exe, ns.sram, n), NOTES), strict=True))
        imp = list(pool.map(lambda w: samples(ns.exe, ns.sram, w), [0, 1, 2, 3, None]))
    out = {"source": "w2_stream.py: Wave 2 OS v1.24 voice core (image 1 core 1) in sharc-org, bank 4, boot words",
           "capture": {"request": f"voice 0's R10 at pc {STORE:#x} on pass {m.ON_PASS + 1}, per MIDI note (velocity 100)",
                       "impulse": f"per buffer word 0..3, 1.0 at pass {AT}: DM({m.SAMPLES:#x}..+8) at pc {m.ENTRY:#x} "
                                  f"for I2 = {m.VOICE0:#x}, passes {AT}..{AT + AFTER - 1}, note 60",
                       "silent": "the same with no feed"},
           "request": {str(n): w for n, w in req.items()},
           "impulse": {str(w): imp[w] for w in range(4)},
           "silent": imp[4]}
    ns.json.write_text(json.dumps(out, indent=1), newline="\n")
    for n, w in req.items():
        print(f"note {n:3d} request {w}")
    for w in range(4):
        print(f"word {w}: {imp[w][0]}")
    print("silent all zero:", set("".join(imp[4])) == {"0"})
    return 0


if __name__ == "__main__":
    sys.exit(main())
