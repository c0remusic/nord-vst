"""Boot the Wave 2 OS v1.24 host firmware in unicorn from its reset entry, step by step.

The method of nd-matrix-1's `arm_boot_full.py` (Stage 4), rebuilt for the Wave 2 image: run from
`0xC0000000`, and wherever the boot spins (a peripheral poll, a handshake), script the value it
waits for or return from the routine, until the boot reaches its main loop. Each run prints where
the PC spent the last chunk, so the next blocker is visible.

    uv run --no-project --python 3.13 --with unicorn --with capstone python -I tools/wave2/w2_boot.py \
        W2_CODE [--sram W2_SRAM] [--insns 50000000] [--chunk 2000000]
        [--ret ADDR=VALUE ...]   return VALUE from the function at ADDR without running it
        [--mem ADDR=VALUE ...]   word reads of ADDR always give VALUE (peripheral status)
        [--show ADDR ...] [--show-max N]   print the registers at ADDR (first N times, 3 by default)
        [--set-midi PC:ADDR=BYTE[/OLD] ...]   as --set-at, once the first MIDI message is in, and
                                 only over OLD when given (a panel edit carried by a CC)
        [--set-reg-midi PC:N=VALUE[/M=WHEN] ...]   once the first MIDI message is in, set register rN
                                 to VALUE when the PC reaches PC (and rM is WHEN): a panel value past a
                                 CC's 7 bits (wave2-port ticket 96)
        [--skip ADDR ...]        make the instruction at ADDR a no-op (e.g. the MMU-enable mcr)
        [--tick N]               take the 24 kHz timer interrupt (22) every N instructions
        [--watch ADDR ...]       print the pc of every write to the 16 bytes at ADDR
        [--sample-flash]         answer the sample flash mailbox with a blank flash (w2_flash.py)
        [--midi AT:BYTES ...]    MIDI bytes (hex) received on UART2 after AT instructions (w2_midi.py)
        [--snapshot DIR]         save all memory when the boot stops or the run ends

Every scripted value is a guess until a later stage shows it right: keep them in
docs/research/wave2-firmware.md with what each unblocked.
"""

from __future__ import annotations

import argparse
import collections
import sys
from pathlib import Path

import capstone
import unicorn

sys.path.insert(0, str(Path(__file__).resolve().parent))  # `-I` drops the script directory
from w2_flash import SampleFlash  # noqa: E402
from w2_midi import UART2_IRQ, MidiIn, event  # noqa: E402
from w2emu import LOAD_BASE, STACK_TOP, Emu  # noqa: E402


# Peripheral windows of the host SoC (TI AM1x / OMAP-L1x memory map: PSC, I2C, SPI, USB, GPIO
# at 0x01C0_0000..0x01FF_FFFF, EMIFA chip selects 0x6000_0000.., the AINTC 0xFFFE_E000).
PERIPHERALS = ((0x01C00000, 0x01FFFFFF), (0x60000000, 0x6FFFFFFF), (0xFFFE0000, 0xFFFEFFFF))


def in_peripheral(addr: int) -> bool:
    return any(lo <= addr <= hi for lo, hi in PERIPHERALS)


def unblock(emu: Emu, md: capstone.Cs, block: int) -> tuple[int, int, str] | None:
    """Read the poll loop starting at `block` and return (address, value, reason) that ends it.

    Handles `ldr{,h,b} rX, [rY, #imm]` on a peripheral, then `tst rX, #m` or `[and rX, #m]
    cmp rX, #k`, then a conditional branch back to the loop. A guess, logged by the caller.
    """
    from capstone import arm as A

    md.detail = True
    data = bytes(emu.uc.mem_read(block, 40))
    insns = list(md.disasm(data, block))
    addr = None
    reg = None
    mask = None
    for i, ins in enumerate(insns):
        if addr is None and ins.id in (A.ARM_INS_LDR, A.ARM_INS_LDRH, A.ARM_INS_LDRB):
            mem = ins.operands[1].mem
            if mem.base not in (A.ARM_REG_PC,) and mem.index == 0:
                base = emu.uc.reg_read(_uc_reg(mem.base))
                a = (base + mem.disp) & 0xFFFFFFFF
                if in_peripheral(a):
                    addr, reg = a, ins.operands[0].reg
            continue
        if addr is None:
            continue
        ops = ins.operands
        if ins.id == A.ARM_INS_AND and ops[0].reg == reg and ops[-1].type == A.ARM_OP_IMM:
            mask = ops[-1].imm
        elif ins.id == A.ARM_INS_TST and ops[0].reg == reg:
            m = ops[1].imm
            br = insns[i + 1] if i + 1 < len(insns) else None
            if br is None:
                return None
            loops_if_set = br.cc == A.ARM_CC_NE
            return addr & ~3, (0 if loops_if_set else m), f"tst {m:#x} {br.mnemonic}"
        elif ins.id == A.ARM_INS_CMP and ops[0].reg == reg and ops[1].type == A.ARM_OP_IMM:
            k = ops[1].imm
            br = insns[i + 1] if i + 1 < len(insns) else None
            if br is None:
                return None
            v = k if br.cc == A.ARM_CC_NE else k + 1
            return addr & ~3, v, f"cmp {k:#x} {br.mnemonic} (mask {mask})"
    return None


def _uc_reg(capstone_reg: int) -> int:
    from capstone import arm as A
    from unicorn import arm_const as U

    names = {A.ARM_REG_R0 + i: getattr(U, f"UC_ARM_REG_R{i}") for i in range(13)}
    names[A.ARM_REG_SB] = U.UC_ARM_REG_R9
    names[A.ARM_REG_SL] = U.UC_ARM_REG_R10
    names[A.ARM_REG_FP] = U.UC_ARM_REG_R11
    names[A.ARM_REG_IP] = U.UC_ARM_REG_R12
    names[A.ARM_REG_SP] = U.UC_ARM_REG_SP
    names[A.ARM_REG_LR] = U.UC_ARM_REG_LR
    return names[capstone_reg]


def save_snapshot(emu: Emu, out: Path) -> None:
    """Every mapped region as `<start>-<end>.bin` in `out`, for `w2emu.Emu.from_snapshot`."""
    out.mkdir(parents=True, exist_ok=True)
    for old in out.glob("*.bin"):
        old.unlink()
    for begin, end, _perms in emu.uc.mem_regions():
        (out / f"{begin:08x}-{end:08x}.bin").write_bytes(bytes(emu.uc.mem_read(begin, end - begin + 1)))


AINTC = 0xFFFEE000
TIMER_IRQ = 22  # 0x800007DC: adds 1 to the time base 0x8000C008, drains the context 3 ring
SENTINEL = 0xC0FFFF00  # inside the image, which the firmware's page table maps (0x7010_0000 is not)


class Intc:
    """The AINTC state the firmware programs: which system interrupts it enabled, and where.

    Enable state follows the writes to EISR (+0x28, index set), EICR (+0x2C, index clear),
    ESR1..4 (+0x300, bits set) and ECR1..4 (+0x380, bits clear); GER (+0x10) bit 0 and HIER IRQ
    (+0x1500 bit 1, or HIEISR +0x34 = 1) gate the IRQ line. The ISR of interrupt n is the word at
    VBR (+0x50) + 4n (VSR +0x54 is 0: 4-byte entries), which the vector at 0xFFFF008C jumps to
    with `ldr pc, [HIPVR2]` as a plain call in SYS mode with IRQs on, so a call runs it.
    """

    def __init__(self) -> None:
        self.enabled: set[int] = set()
        self.ger = False
        self.hier_irq = False

    def on_write(self, offset: int, value: int) -> None:
        if offset == 0x28:
            self.enabled.add(value & 0x7F)
        elif offset == 0x2C:
            self.enabled.discard(value & 0x7F)
        elif 0x300 <= offset < 0x310 or 0x380 <= offset < 0x390:
            base = 32 * ((offset & 0xF) // 4)
            for b in range(32):
                if value >> b & 1:
                    (self.enabled.add if offset < 0x380 else self.enabled.discard)(base + b)
        elif offset == 0x10:
            self.ger = bool(value & 1)
        elif offset == 0x34 and value == 1:
            self.hier_irq = True
        elif offset == 0x38 and value == 1:
            self.hier_irq = False
        elif offset == 0x1500:
            self.hier_irq = bool(value & 2)

    def can_take(self, emu: Emu, irq: int) -> bool:
        cpsr = emu.uc.reg_read(unicorn.arm_const.UC_ARM_REG_CPSR)
        return self.ger and self.hier_irq and irq in self.enabled and not cpsr & 0x80

    def isr(self, emu: Emu, irq: int) -> int:
        return emu.read32(emu.read32(AINTC + 0x50) + 4 * irq)


def call_preserving(emu: Emu, fn: int, limit: int = 2_000_000) -> str:
    """Run `fn()` below the current stack and restore every register (an interrupt taken here)."""
    saved = [emu.reg(n) for n in range(16)]
    cpsr = emu.uc.reg_read(unicorn.arm_const.UC_ARM_REG_CPSR)
    emu.set_reg(13, (saved[13] - 0x800) & ~7)
    emu.set_reg(14, SENTINEL)
    status = "ok"
    try:
        emu.uc.emu_start(fn, SENTINEL, count=limit)
        if emu.reg(15) != SENTINEL:
            status = f"isr {fn:#x} did not return (pc {emu.reg(15):#x})"
    except unicorn.UcError as exc:
        status = f"isr {fn:#x} fault at {emu.reg(15):#x}: {exc}"
    finally:
        for n in range(16):
            emu.set_reg(n, saved[n])
        emu.uc.reg_write(unicorn.arm_const.UC_ARM_REG_CPSR, cpsr)
    return status


def assign(text: str) -> tuple[int, int]:
    a, v = text.split("=")
    return int(a, 0), int(v, 0)


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("code", type=Path)
    ap.add_argument("--sram", type=Path)
    ap.add_argument("--insns", type=int, default=50_000_000)
    ap.add_argument("--chunk", type=int, default=2_000_000)
    ap.add_argument("--ret", action="append", type=assign, default=[])
    ap.add_argument("--mem", action="append", type=assign, default=[])
    ap.add_argument("--toggle", action="append", type=assign, default=[],
                    help="ADDR=MASK: reads of ADDR flip the MASK bits each time (a running clock)")
    ap.add_argument("--poke", action="append", type=assign, default=[],
                    help="write a word before the boot (e.g. the bootloader hand-off words)")
    ap.add_argument("--skip", action="append", type=lambda s: int(s, 0), default=[])
    ap.add_argument("--entry", type=lambda s: int(s, 0), default=LOAD_BASE)
    ap.add_argument("--clock", type=lambda s: int(s, 0), help="time base word to advance on reads")
    ap.add_argument("--clock-step", type=lambda s: int(s, 0), default=16)
    ap.add_argument("--set-at", action="append", default=[],
                    type=lambda s: (int(s.split(":")[0], 0), *assign(s.split(":")[1])),
                    help="PC:ADDR=BYTE: write a byte when the PC reaches PC (forcing a flag)")
    ap.add_argument("--set-midi", action="append", default=[],
                    type=lambda s: (int(s.split(":")[0], 0), *assign(s.split(":")[1].split("/")[0]),
                                    int(s.split("/")[1], 0) if "/" in s else None),
                    help="as --set-at, once the first MIDI message is in, and only over OLD if /OLD")
    ap.add_argument("--set-reg-midi", action="append", default=[],
                    type=lambda s: (int(s.split(":")[0], 0), *assign(s.split(":")[1].split("/")[0]),
                                    assign(s.split("/")[1]) if "/" in s else None),
                    help="PC:N=VALUE[/M=WHEN]: once the first MIDI message is in, rN = VALUE at PC (if rM == WHEN)")
    ap.add_argument("--snapshot", type=Path, help="save all memory here when the boot stops")
    ap.add_argument("--auto", type=int, default=0,
                    help="up to N times, end a peripheral poll loop by scripting the awaited value")
    ap.add_argument("--show", action="append", type=lambda s: int(s, 0), default=[],
                    help="print the registers the first --show-max times the PC reaches ADDR")
    ap.add_argument("--show-max", type=int, default=3, help="how many times --show prints (default 3)")
    ap.add_argument("--tick", type=int, default=0,
                    help="every N instructions, take the 24 kHz timer interrupt (22) if enabled")
    ap.add_argument("--sample-flash", action="store_true",
                    help="answer the sample flash mailbox with a blank CFI flash (w2_flash.py)")
    ap.add_argument("--midi", action="append", type=event, default=[],
                    help="AT:BYTES: hex MIDI bytes received on UART2 once AT instructions have run")
    ap.add_argument("--watch", action="append", type=lambda s: int(s, 0), default=[],
                    help="print the pc of every write to the 16 bytes at ADDR")
    ns = ap.parse_args(argv)
    emu = Emu.load(ns.code, ns.sram)
    if ns.sample_flash:
        SampleFlash().install(emu)
    midi = MidiIn(ns.midi)
    midi.install(emu)
    uc = emu.uc
    intc = Intc()
    for w in ns.watch:
        def on_watch(_uc, _access, address, size, value, _user) -> None:  # noqa: ANN001
            print(f"  WRITE {address:#010x} <- {value & 0xFFFFFFFF:#x} ({size}) pc {emu.reg(15):#010x}"
                  f" lr {emu.reg(14):#010x}")

        uc.hook_add(unicorn.UC_HOOK_MEM_WRITE, on_watch, begin=w, end=w + 15)

    def on_intc(_uc, _access, address, _size, value, _user) -> None:  # noqa: ANN001
        intc.on_write(address - AINTC, value & 0xFFFFFFFF)

    uc.hook_add(unicorn.UC_HOOK_MEM_WRITE, on_intc, begin=AINTC, end=AINTC + 0x1FFF)
    ticks = collections.Counter()
    for addr, value in ns.poke:
        emu.write32(addr, value)
    for addr, value in ns.ret:
        emu.add_stub(addr, lambda _e, v=value: v)
    fixed = dict(ns.mem)
    toggles = dict(ns.toggle)
    toggle_state: dict[int, int] = {}

    def on_read(_uc, _access, address, _size, _value, _user) -> None:  # noqa: ANN001
        if address in fixed:
            uc.mem_write(address, fixed[address].to_bytes(4, "little"))
        elif address in toggles:
            # a clock line: the masked bits flip on every read
            v = toggle_state.get(address, 0) ^ toggles[address]
            toggle_state[address] = v
            uc.mem_write(address, v.to_bytes(4, "little"))

    for lo, hi in PERIPHERALS:
        uc.hook_add(unicorn.UC_HOOK_MEM_READ, on_read, begin=lo, end=hi)
    if ns.clock is not None:
        # The 64-bit time base the timer IRQ would advance: every read of its low word adds
        # `--clock-step` units, so timeouts expire.
        def on_clock(_uc, _access, address, _size, _value, _user) -> None:  # noqa: ANN001
            if address == ns.clock:
                t = int.from_bytes(uc.mem_read(ns.clock, 8), "little") + ns.clock_step
                uc.mem_write(ns.clock, t.to_bytes(8, "little"))

        uc.hook_add(unicorn.UC_HOOK_MEM_READ, on_clock, begin=ns.clock, end=ns.clock + 7)
    for a in ns.skip:
        uc.hook_add(unicorn.UC_HOOK_CODE, lambda _u, addr, _s, _d: emu.set_reg(15, addr + 4),
                    begin=a, end=a)
    for pc_at, addr, value in ns.set_at:
        def on_set(_u, _a, _s, _d, addr=addr, value=value) -> None:  # noqa: ANN001
            uc.mem_write(addr, bytes([value & 0xFF]))
            print(f"  SET byte {addr:#x}={value:#x} at pc {pc_at:#x}")

        uc.hook_add(unicorn.UC_HOOK_CODE, on_set, begin=pc_at, end=pc_at)
    midi_in = [False]
    for pc_at, addr, value, old in ns.set_midi:
        def on_set_midi(_u, _a, _s, _d, addr=addr, value=value, old=old) -> None:  # noqa: ANN001
            if midi_in[0] and (old is None or uc.mem_read(addr, 1)[0] == old):
                uc.mem_write(addr, bytes([value & 0xFF]))

        uc.hook_add(unicorn.UC_HOOK_CODE, on_set_midi, begin=pc_at, end=pc_at)
    for pc_at, n, value, when in ns.set_reg_midi:
        def on_set_reg(_u, _a, _s, _d, n=n, value=value, when=when) -> None:  # noqa: ANN001
            if midi_in[0] and (when is None or emu.reg(when[0]) == when[1]):
                emu.set_reg(n, value)

        uc.hook_add(unicorn.UC_HOOK_CODE, on_set_reg, begin=pc_at, end=pc_at)
    shown: collections.Counter[int] = collections.Counter()
    for a in ns.show:
        def on_show(_u, addr, _s, _d) -> None:  # noqa: ANN001
            shown[addr] += 1
            if shown[addr] <= ns.show_max:
                regs = " ".join(f"r{i}={emu.reg(i):#x}" for i in range(13))
                print(f"  at {addr:#010x}: {regs} lr={emu.reg(14):#x}")
                print("    came from blocks: " + " ".join(f"{b:#010x}" for b in list(recent)[-48:]))

        uc.hook_add(unicorn.UC_HOOK_CODE, on_show, begin=a, end=a)
    md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_ARM)
    pcs: collections.Counter[int] = collections.Counter()

    recent: collections.deque[int] = collections.deque(maxlen=64)

    in_isr = [False]

    def on_block(_uc, address, _size, _user) -> None:  # noqa: ANN001
        if in_isr[0]:
            return  # interrupt blocks would hide a poll loop from the spread count
        pcs[address] += 1
        recent.append(address)

    uc.hook_add(unicorn.UC_HOOK_BLOCK, on_block)
    auto_left = [ns.auto]
    emu.set_reg(13, STACK_TOP - 0x1000)
    pc = ns.entry
    done = 0
    while done < ns.insns:
        pcs.clear()
        try:
            if ns.tick:
                # the chunk in tick-sized slices, the timer interrupt taken between two slices
                for k in range(max(1, ns.chunk // ns.tick)):
                    uc.emu_start(pc, 0xFFFFFFFF, count=ns.tick)
                    pc = emu.reg(15)
                    at = done + (k + 1) * ns.tick
                    if midi.due(at) and intc.can_take(emu, UART2_IRQ):
                        st = call_preserving(emu, intc.isr(emu, UART2_IRQ))
                        print(f"  MIDI in at {at} insns: {st}")
                        midi_in[0] = True
                    if intc.can_take(emu, TIMER_IRQ):
                        in_isr[0] = True
                        st = call_preserving(emu, intc.isr(emu, TIMER_IRQ))
                        in_isr[0] = False
                        ticks[st] += 1
                        if st != "ok":
                            print("  " + st)
                    else:
                        ticks["masked"] += 1
            else:
                uc.emu_start(pc, 0xFFFFFFFF, count=ns.chunk)
        except unicorn.UcError as exc:
            pc = emu.reg(15)
            print(f"fault at {pc:#010x}: {exc}")
            print("  last blocks: " + " ".join(f"{a:#010x}" for a in recent))
            print("  " + " ".join(f"r{i}={emu.reg(i):#x}" for i in range(15)))
            if ns.snapshot:
                save_snapshot(emu, ns.snapshot)
                print(f"  snapshot written to {ns.snapshot}")
            break
        pc = emu.reg(15)
        done += ns.chunk
        top = pcs.most_common(4)
        spread = len(pcs)
        print(f"{done:>11d} insns  pc {pc:#010x}  {spread} blocks  hot: "
              + " ".join(f"{a:#010x}x{n}" for a, n in top)
              + (f"  ticks {dict(ticks)}" if ns.tick else ""))
        if spread <= 6:
            fix = None
            if auto_left[0] > 0:
                for block, _n in top:
                    fix = unblock(emu, md, block)
                    if fix:
                        break
            if fix:
                auto_left[0] -= 1
                a, v, why = fix
                fixed[a] = v
                print(f"  AUTO --mem {a:#x}={v:#x}  ({why}, loop {top[0][0]:#010x})")
                continue
            print("  last blocks: " + " ".join(f"{a:#010x}" for a in recent))
            print("  " + " ".join(f"r{i}={emu.reg(i):#x}" for i in range(15)))
            if ns.snapshot:
                save_snapshot(emu, ns.snapshot)
                print(f"  snapshot written to {ns.snapshot}")
            data = bytes(uc.mem_read(pc & ~3, 32))
            md.detail = False
            for ins in md.disasm(data, pc & ~3):
                print(f"    {ins.address:#010x}  {ins.mnemonic} {ins.op_str}")
            break
    else:
        if ns.snapshot:  # the run used up --insns without stopping: save where it is
            save_snapshot(emu, ns.snapshot)
            print(f"  snapshot written to {ns.snapshot}")
    print(f"auto-mapped pages: {len(emu.auto_mapped)} "
          + " ".join(f"{p:#x}" for p in emu.auto_mapped[:12]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
