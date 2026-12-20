#!/usr/bin/env python3
"""The level a SYNTH voice reaches its layer's bus at on the Stage 4, from its firmware (OS v1.66).

    uv run --no-project --with unicorn --with numpy python -B tools/ns4_synth_level_oracle.py \\
        ND_MATRIX_1_TOOLS FW_DIR SHARC-SYS PNO_CORE2.bin SAMPLE.nsmp4 "J3 Open Sky.ns4p" "Acoustic Guitar.ns4p" \\
        WORK tests/golden/synth_level_oracle.h

nd-matrix-1 is only read. FW_DIR holds its firmware unpack (bank0_CODE.bin, bank0_SRAM.bin,
eeprom.bin), PNO_CORE2.bin is its `ns4_dsp_raw.py` image of the PNO chip's core 2, SHARC-SYS its
emulator's binary. WORK is a folder of the caller's for the captures (kept, reused) and the scripts.

Two programs of the factory bank go through the ARM (its arm_dsp_capture), which words the voice core:

- J3 Open Sky, layer A on the PURE saw. Its raw filter (stage B word 0x86125B79) in place of its own, so the
  voice record is the oscillator alone: the RMS the saw leaves it at.
- Acoustic Guitar, layer A in SAMPLES: the voice core's input stage 0x124C3A, fed as the SY chip
  feeds it (two frames a pass, the second word shifted right by one): its gain at DC, its clip.

Two things the capture does not carry are poked: the velocity words (setting 0: 1.0 and 0) and, so
the amp is at its plateau when measured, a fast attack. Checked here: the bus is the record times
the amp's V.
"""

import subprocess
import sys
from pathlib import Path

import numpy as np

sys.dont_write_bytecode = True
KEY = "k60"
ON, PASSES, FROM = 300, 12000, 8000   # the key's pass, the run, the first pass measured
RECORD, BUS, AMP, STAGE = 0xC1F89, 0xB135C, 0xC10B6, 0xC10B8
TAPS = ((RECORD, 8), (BUS, 48), (AMP, 2), (STAGE, 4))
POKES = {0xE0035: 0x3F800000, 0xE01A9: 0, 0xE001A: 0xC0000000}
RAW_FILTER = {0xE0001: 0x86125B79}
SAMPLE_STAGE = 0x124C3A
RING = 0xB0078   # the SY chip's frames, two words a lane


def capture(tools, fw, sample, program, work):
    """The ARM's rows for `program`, recalled from the EEPROM and keyed. Both of this EEPROM's records (clusters
    from 0xC0 and from 0x440) take the program: the second one is current."""
    sys.path.insert(0, str(tools))
    import arm_dsp_capture as cap
    import arm_program_load as apl
    import arm_store as st

    def build_image(blob, words, name):
        images = [bytearray(i) for i in st.split_image(blob)]
        for base in (0xC0, 0x440):
            body = b"".join(bytes(images[0][base + 4 + k * 128:base + (k + 1) * 128]) for k in range(7))
            pages = st.pack_clusters(apl.patch_stream(body, words, name))
            assert len(pages) == 7 * 128
            for k in range(7):
                images[0][base + 4 + k * 128:base + (k + 1) * 128] = pages[4 + k * 128:(k + 1) * 128]
        return st.join_image([bytes(i) for i in images])

    apl.build_image = build_image
    path = work / (cap.out_name(program) + ".txt.gz")
    if not path.exists():
        cap.write_rows(path, cap.capture(fw / "bank0_CODE.bin", fw / "bank0_SRAM.bin", fw / "eeprom.bin", program,
                                         sample.read_bytes()[:0x1000000]))
    return list(cap.read_rows(path))


def run(exe, image, rows, work, pokes, frames=None, started=0):
    """The taps of PNO core 2 on those words, by address; `frames` (x, one a frame) on the SY chip's ring. The top bit
    of a pair's second word is `started`: the voice's envelopes stand at their first step while it is 0."""
    mine = [r for r in rows if r["chip"] == "PNO" and r["core"] == 2]
    scripts = {
        "load": [(0, r["dm"], r["w2"]) for r in mine if r["phase"] in ("load", "idle")],
        "key": [(ON, r["dm"], r["w2"]) for r in mine if r["phase"] == KEY] + [(ON - 50, a, v) for a, v in pokes.items()],
        "feed": []}
    if frames is not None:
        words = frames.astype("<f4").view("<u4")
        for p in range(len(words) // 2):
            a, b = int(words[2 * p]), int(words[2 * p + 1]) >> 1 | started << 31
            scripts["feed"] += [(p, RING + 2 * lane + k, w) for lane in range(8) for k, w in ((0, a), (1, b))]
    for name, lines in scripts.items():
        (work / f"{name}.s").write_text("".join(f"{p} {a:#x} {v:#x}\n" for p, a, v in lines))
    tap = work / "tap.bin"
    tap.unlink(missing_ok=True)
    cmd = [exe, image, "--passes", str(PASSES), "--warmup", "0", "--epdma", "--script-flat", str(work / "load.s")]
    for name in ("key", "feed"):
        if scripts[name]:
            cmd += ["--script-at", f"0:{work / name}.s"]
    for a, n in TAPS:
        cmd += ["--tap", f"{a:#x}:{n}"]
    subprocess.run(cmd + ["--tap-out", str(tap)], check=True, capture_output=True)
    raw = np.fromfile(tap, dtype="<u4").reshape(-1, sum(n for _, n in TAPS))[FROM:]
    at = np.cumsum([0] + [n for _, n in TAPS])
    return {a: raw[:, i:i + n] for (a, n), i in zip(TAPS, at)}


def real(words):
    return words.copy().view("<f4").astype(float)


def rms(x):
    return float(np.sqrt(np.mean(np.square(x))))


def main(tools, fw, exe, image, sample, saw_program, smp_program, work, out):
    tools, fw, sample, work = Path(tools), Path(fw), Path(sample), Path(work)
    work.mkdir(parents=True, exist_ok=True)

    t = run(exe, image, capture(tools, fw, sample, Path(saw_program), work), work, POKES | RAW_FILTER)
    record, bus, v = real(t[RECORD])[:, ::2], real(t[BUS])[:, 0:8:2], real(t[AMP])[:, :1]
    saw = rms(record)
    gain = rms(bus) / rms(record * v)
    print(f"the PURE saw at the voice record: RMS {saw:.6f}; the bus over record x V: {gain:.6f}")
    assert saw > 0 and abs(gain - 1) < 1e-4

    rows = capture(tools, fw, sample, Path(smp_program), work)

    def stage(frames):
        t = run(exe, image, rows, work, POKES, frames)
        assert SAMPLE_STAGE in t[STAGE][-1], [hex(w) for w in t[STAGE][-1]]
        record, bus, v = real(t[RECORD])[:, ::2], real(t[BUS])[:, 0:8:2], real(t[AMP])[:, :1]
        assert abs(rms(bus) / rms(record * v) - 1) < 1e-4, "the bus takes the record x V, as ANALOG's"
        return record

    n = np.arange(2 * PASSES)
    dc = {a: float(np.mean(stage(np.full(len(n), a)))) for a in (0.5, -0.5, 5.0, -5.0)}
    level = dc[0.5] / 0.5
    clip = dc[5.0] / level
    print(f"0x124C3A: gain {level:.5f} at DC, an input of 5 comes out as {clip:.4f}")
    assert abs(dc[-0.5] + dc[0.5]) < 1e-6 and abs(dc[-5.0] + dc[5.0]) < 1e-6
    for hz in (500, 2000, 4000, 8000, 12000, 16000):
        x = 0.5 * np.sin(2 * np.pi * hz * n / 43402.34375)
        print(f"    {hz:5d} Hz: {20 * np.log10(rms(stage(x)) * np.sqrt(2) / 0.5 / level):+.2f} dB")

    Path(out).write_text(
        "// Generated by tools/ns4_synth_level_oracle.py from the Nord Stage 4 OS v1.66 PNO core 2 image.\n"
        "// Do not edit. The firmware itself is not here: only what its voice core gives out.\n"
        "#pragma once\n\nnamespace golden::synth_level {\n\n"
        "// The PURE saw of note 60 at the voice record, RMS: the bus takes it times the amp's V.\n"
        f"inline constexpr double kSawRms = {saw:.6f};\n\n"
        "// The input stage of a SAMPLES voice (0x124C3A): its gain at DC, and the input it clips at.\n"
        f"inline constexpr float kSampleIn = {level:.5f}f;\n"
        f"inline constexpr float kSampleClip = {clip:.2f}f;\n\n"
        "}  // namespace golden::synth_level\n", encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main(*sys.argv[1:])
