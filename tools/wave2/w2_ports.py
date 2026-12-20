"""Turn the DSP host port writes of a `w2_boot.py --watch 0x62004018` log into a `sharc-org`
message script, so `w2_oracle.py` can replay them into one voice core.

The ARM writes a DSP word as `address, [0], value` on one port register: `[[0xC03B867C] + 0x40]`
= `0x62004018` or `+0x44` = `0x6200401C`, with the zero word only when byte `+0x90` / `+0x91` of
that object is set (listing `0xC0083038..0xC0083060`, `0xC0132958..0xC0132984`). The address
word picks the core with bit 23 (`0x2830xxxx` core 1, `0x28B0xxxx` core 2 of
the DSP on that port) and the data word is `(address & 0x7FFFFF) / 4`.

    py -3.13 -I tools/wave2/w2_ports.py LOG OUT [--port 0x6200401c] [--core 1] [--from N]

OUT gets one line `0 WORD VALUE` per data word (the last value the ARM wrote), for
`w2_oracle.py ... --msg-base 0 --msg-script OUT`; `--from N` keeps only the writes after the Nth
`MIDI in` line of the log (0: the whole log). `--selftest` pairs four captured store patterns whose
value has top byte 0x28.
"""

from __future__ import annotations

import argparse
import collections
import re
import sys
from pathlib import Path

WRITE = re.compile(r"WRITE (0x[0-9a-f]+) <- (0x[0-9a-f]+) \(4\) pc (0x[0-9a-f]+)")


def pairs(lines: list[str]) -> tuple[list[tuple[int, int, int]], collections.Counter]:
    """(port, address, value) in log order; groups that are not `addr, value` or `addr, 0, value`
    are counted in the second result and dropped. A word with top byte 0x28 opens a group, except
    the word after `addr` or after `addr, 0`: every store site stores the value after the filler
    zero, at pc + 4, + 8, + 12 or before it when the filler is out of line (0xC0122270, value at
    0xC0122160), and every group of the ticket 81 captures is `addr, 0, value` (wave2-port tickets
    29, 81). A port without the filler that writes a 0 value then an address loses both groups
    into the second result (none seen)."""
    out: list[tuple[int, int, int]] = []
    bad: collections.Counter = collections.Counter()
    open_groups: dict[int, list[int]] = {}

    def close(port: int) -> None:
        g = open_groups.pop(port, None)
        if not g:
            return
        if len(g) == 2:
            out.append((port, g[0], g[1]))
        elif len(g) == 3 and g[1] == 0:
            out.append((port, g[0], g[2]))
        else:
            bad[len(g) - 1] += 1

    for line in lines:
        m = WRITE.search(line)
        if not m:
            continue
        port, value = int(m[1], 16), int(m[2], 16)
        g = open_groups.get(port)
        if value >> 24 == 0x28 and (g is None or g[1:] not in ([], [0])):
            close(port)
            open_groups[port] = [value]
        elif g is not None:
            g.append(value)
        else:
            bad["orphan"] += 1
    for port in list(open_groups):
        close(port)
    return out, bad


# Groups of a wave-5 selection capture (ticket 81) whose value has top byte 0x28: stored 8 bytes
# after the filler (loop 0xC0132958) and 12 after (0xC0116EDC, boot word DM(0xB005E)). The last two
# groups are captured store patterns with their values (0x24DFE both) replaced by 0x28 words: the
# filler out of line (0xC0122270) before the value at 0xC0122160, and the value 4 bytes after it.
SELFTEST = """\
  WRITE 0x6200401c <- 0x28259c40 (4) pc 0xc0132974 lr 0x28259c40
  WRITE 0x6200401c <- 0x0 (4) pc 0xc013297c lr 0x28259c40
  WRITE 0x6200401c <- 0x289b2b00 (4) pc 0xc0132984 lr 0x28259c40
  WRITE 0x6200401c <- 0x282c0178 (4) pc 0xc0116edc lr 0xc0420cb0
  WRITE 0x6200401c <- 0x0 (4) pc 0xc0116ee4 lr 0xc0420cb0
  WRITE 0x6200401c <- 0x28062538 (4) pc 0xc0116ef0 lr 0xc0420cb0
  WRITE 0x6200401c <- 0x28305ad0 (4) pc 0xc0122158 lr 0xc03b867c
  WRITE 0x6200401c <- 0x0 (4) pc 0xc0122270 lr 0xc03b867c
  WRITE 0x6200401c <- 0x28000001 (4) pc 0xc0122160 lr 0xc03b867c
  WRITE 0x6200401c <- 0x28305ad4 (4) pc 0xc01221b0 lr 0xc03b867c
  WRITE 0x6200401c <- 0x0 (4) pc 0xc01221bc lr 0xc03b867c
  WRITE 0x6200401c <- 0x28000002 (4) pc 0xc01221c0 lr 0xc03b867c
"""
SELFTEST_WANT = [(0x6200401C, 0x28259C40, 0x289B2B00), (0x6200401C, 0x282C0178, 0x28062538),
                 (0x6200401C, 0x28305AD0, 0x28000001), (0x6200401C, 0x28305AD4, 0x28000002)]


def main(argv: list[str] | None = None) -> int:
    if argv is None:
        argv = sys.argv[1:]
    if argv == ["--selftest"]:
        found, bad = pairs(SELFTEST.splitlines())
        ok = found == SELFTEST_WANT and not bad
        print("selftest", "passes" if ok else f"FAILS: {[tuple(map(hex, f)) for f in found]}, dropped {dict(bad)}")
        return 0 if ok else 1
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("log", type=Path)
    ap.add_argument("out", type=Path)
    ap.add_argument("--port", type=lambda s: int(s, 0), default=0x6200401C)
    ap.add_argument("--core", type=int, choices=(1, 2), default=1)
    ap.add_argument("--from", dest="start", type=int, default=0)
    ns = ap.parse_args(argv)
    lines = ns.log.read_text().splitlines()
    if ns.start:
        marks = [i for i, line in enumerate(lines) if "MIDI in" in line]
        lines = lines[marks[ns.start - 1]:]
    found, bad = pairs(lines)
    top = 0x50 if ns.core == 1 else 0x51  # address >> 23: 0x28 and the core bit
    final: dict[int, int] = {}
    for port, address, value in found:
        if port == ns.port and address >> 23 == top:
            final[(address & 0x7FFFFF) // 4] = value
    ns.out.write_text("".join(f"0 {w:#x} {final[w]:#x}\n" for w in sorted(final)), newline="\n")
    print(f"{len(found)} writes paired, dropped {dict(bad)}; {len(final)} words of core {ns.core} "
          f"on port {ns.port:#x} to {ns.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
