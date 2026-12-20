"""Summarise the `player` JSON of w2_arp.py: event counts and the event words both firmwares hand
the listener, for one case.

    py -3.13 -I tools/wave2/events_summary.py PLAYER_JSON [CASE_SUBSTRING]
"""

from __future__ import annotations

import json
import sys
from pathlib import Path


def main() -> int:
    rows = json.loads(Path(sys.argv[1]).read_text())["player"]
    want = sys.argv[2] if len(sys.argv) > 2 else None
    empty = sum(1 for r in rows if not r["events_w2"])
    total = sum(len(r["events_w2"]) for r in rows)
    print(f"{len(rows)} runs, {total} W2 events, {empty} runs without events")
    for r in rows:
        if want and want in r["case"]:
            print(f"== {r['case']} grid {r['grid']} gate flag {r['gate_flag']}")
            for a, b in zip(r["events_ns4"], r["events_w2"], strict=False):
                print(f"   NS4 {[hex(x) for x in a]}\n    W2 {[hex(x) for x in b]}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
