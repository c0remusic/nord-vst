"""Run the Nord Wave 2 synth voice DSP core in nd-matrix-1's SHARC oracle (`sharc-org`).

The Wave 2 OS v1.24 voice program (loader entry 0x12546F, image 1 core 1 of
`ns4_dsp_images.py`, the same program as image 1 core 2 and image 0 core 2) boots in the oracle
once these device reads and flag are scripted, each found by watching where the boot spun
(docs/research/wave2-firmware.md section 2.2):

| wait at pc | reads | needs |
|---|---|---|
| 0x1253FA | DM(0x3108D008) | 5 (as the Stage 4) |
| 0x1280A9 | DM(0x3108C06C) bit 0x400 | 0x400 (as the Stage 4 FX core 1) |
| 0x1280C4 | DM(0x3108C00C) bit 4 (handshake after setting bit 4 of 0x3108C008) | 4 |
| 0x1254AB | DM(0x28B00800) | non-zero |
| 0x1254B5 | FLAGS bit 0x4 (FLAG1 input) | high |

Then it idles in the mailbox poll loop at 0x1254C7 on DM(0xC0201) (the Stage 4's is 0x125DDF on
DM(0xB00E2)); each trigger runs one pass of about 4216 steps back to the loop.

    py -3.13 -I tools/wave2/w2_oracle.py SHARC_ORG_EXE W2_VOICE_CORE_SRAM [sharc-org options...]

Build `sharc-org` from nd-matrix-1 into a scratch target dir (`cargo build --release --locked -p
nord-sharc --bin sharc-org --target-dir <scratch>`); the SRAM image comes from
`ns4_dsp_ldr.py dsp_image_1_PNO.bin --sram DIR` run on the Wave 2's images. Extra options
(`--passes`, `--msg`, `--buf`, `--trace`, ...) are passed through; `--passes 1` is the default.
"""

from __future__ import annotations

import subprocess
import sys

ENTRY = "0x12546f"
TRIGGER = "0xc0201"
IDLE_PC = "0x1254c7"
BOOT = "2000000"
DEVICES = ["0x282c0380=1", "0x3108d008=5", "0x3108c06c=0x400", "0x3108c00c=4", "0x28b00800=1"]
FLAGS = ["1=1"]


def command(exe: str, sram: str, extra: list[str]) -> list[str]:
    cmd = [exe, sram, "--entry", ENTRY, "--boot", BOOT, "--trigger", TRIGGER, "--idle-pc", IDLE_PC]
    for d in DEVICES:
        cmd += ["--dev", d]
    for f in FLAGS:
        cmd += ["--flag", f]
    if "--passes" not in extra:
        cmd += ["--passes", "1"]
    return cmd + extra


def main(argv: list[str] | None = None) -> int:
    args = sys.argv[1:] if argv is None else argv
    if len(args) < 2:
        print(__doc__)
        return 2
    return subprocess.run(command(args[0], args[1], args[2:]), check=False).returncode


if __name__ == "__main__":
    sys.exit(main())
