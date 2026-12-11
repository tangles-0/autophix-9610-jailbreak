#!/usr/bin/env python3
"""
flash reader to recover lost key from RDP locked STM32F103 (So we can get DOOM running on
Autophix Audi/VW ODB Scan tool without having to blindly figure out how to drive the display!)

Mechanism (same family as the single-SVC sweep, generalised):
  the core fetches a vector word into PC on exception entry. We point VTOR at a
  128-byte-aligned base, software-trigger an interrupt via NVIC STIR, and
  SINGLE-STEP so the core takes the exception and halts exactly at the handler
  entry -> PC == the flash word at (VTOR + 4*vector_number). We read PC.

Why multiple vectors instead of a finer VTOR step:
  Cortex-M3 VTOR ignores bits [6:0] -> 0x80 (128-byte) alignment is the finest
  you can move the table. To fill a 128-byte window you must vary the vector
  number (offset = 4*N), not VTOR. External IRQs (vector 16+i, offset 0x40+4i)
  are the clean choice: STIR triggers any of them, and 32 of them (offsets
  0x40..0xBC) span a full 0x80 window AND reach 0x40 into the next one, so
  stepping VTOR by 0x80 gives continuous coverage from 0x08000040 upward
  (each window's low half is covered by the previous window's high IRQs).

Caveats (read before trusting the output):
  * Bit 0 of every word is forced to 0 (the value transits PC / Thumb bit).
    Erased flash reads as 0xFFFFFFFE. keysearch must brute the lost LSBs.
  * The first 0x40 bytes (0x08000000..0x0800003F, the real CPU vector table)
    are NOT covered by IRQ vectors (VTOR can't go below flash base). Left 0xFE.
    We already know reset=0x080041A6 and SP is in SRAM from the live halt.
  * maskisr MUST be off, or single-step won't take the pended interrupt.

Requires openocd already running with its telnet console on :4444, e.g.
  openocd -f interface/cmsis-dap.cfg -f target/stm32f1x.cfg
"""
import argparse, os, re, sys, time, telnetlib

HOST, PORT = 'localhost', 4444

# Cortex-M / NVIC registers
VTOR  = 0xE000ED08          # Vector Table Offset Register
STIR  = 0xE000EF00          # Software Trigger Interrupt Register
ISER0 = 0xE000E100          # Interrupt Set-Enable Register base

STUB  = 0x20000000          # SRAM: two `b .` halfwords (0xE7FE), valid start PC
STUB_WORD = 0xE7FEE7FE
STACK = 0x20000200          # SP for exception stacking (above the stub)

FLASH_BASE = 0x08000000
EMPTY = 0xFFFFFFFE          # erased word as seen through the bit-0 clobber


def cmd(tn, s):
    tn.write((s + '\n').encode())
    return tn.read_until(b'> ', timeout=5).decode()


def read_pc(tn):
    out = cmd(tn, 'reg pc')
    m = re.search(r'pc\b.*?(0x[0-9a-fA-F]+)', out) or re.search(r'0x[0-9a-fA-F]+', out)
    if not m:
        return None
    return int(m.group(1) if m.lastindex else m.group(0), 16)


def read_word(tn, vtor, irq):
    """Uncover the flash word at vtor + 0x40 + 4*irq (external vector 16+irq).

    Returns the 32-bit value with bit 0 already clobbered to 0 by the hardware.
    """
    # Clean slate: core-only reset halts at the reset vector; SRAM (our stub)
    # survives, but VTOR/NVIC/PRIMASK are back to defaults, so re-arm them.
    cmd(tn, 'reset halt')
    cmd(tn, f'mww 0x{VTOR:08X} 0x{vtor:08X}')
    cmd(tn, f'mww 0x{STUB:08X} 0x{STUB_WORD:08X}')        # b . ; b .  (thumb)
    cmd(tn, f'reg pc 0x{STUB:08X}')
    cmd(tn, f'reg sp 0x{STACK:08X}')
    cmd(tn, 'reg xpsr 0x01000000')                        # Thumb bit set, no active exc
    cmd(tn, 'reg primask 0')                              # interrupts enabled
    iser = ISER0 + 4 * (irq // 32)
    cmd(tn, f'mww 0x{iser:08X} 0x{1 << (irq % 32):08X}')  # enable this IRQ
    cmd(tn, f'mww 0x{STIR:08X} 0x{irq:08X}')              # pend it in software
    cmd(tn, 'step')                                       # take the exception -> PC = vector
    return read_pc(tn)


def build_bin(data, start, end):
    """Flatten the addr->word dict into a contiguous image, EMPTY for gaps."""
    buf = bytearray()
    for addr in range(start, end, 4):
        buf += data.get(addr, EMPTY).to_bytes(4, 'little')
    return buf


def main():
    ap = argparse.ArgumentParser(description="Full multi-vector VTOR flash read-out")
    ap.add_argument('--host', default=HOST)
    ap.add_argument('--port', type=int, default=PORT)
    ap.add_argument('--start', type=lambda x: int(x, 0), default=0x08000000)
    # DEV_ID 0x414 is 256-512 KiB; default 256 KiB. Bump to 0x08080000 for 512 KiB.
    ap.add_argument('--end', type=lambda x: int(x, 0), default=0x08040000)
    ap.add_argument('--irqs', type=int, default=32, help="IRQ vectors per window (0..N-1)")
    ap.add_argument('--out-bin', default=os.path.expanduser('~/autodoom/dump/vtor_flash_full.bin'))
    ap.add_argument('--out-txt', default=os.path.expanduser('~/autodoom/dump/vtor_flash_full.txt'))
    ap.add_argument('--flush-every', type=int, default=2000)
    args = ap.parse_args()

    os.makedirs(os.path.dirname(args.out_bin), exist_ok=True)

    # Resume: pick up anything already recorded in the txt log.
    data = {}
    if os.path.exists(args.out_txt):
        with open(args.out_txt) as f:
            for line in f:
                m = re.match(r'0x([0-9a-fA-F]+)\s+0x([0-9a-fA-F]+)', line)
                if m:
                    data[int(m.group(1), 16)] = int(m.group(2), 16)
        print(f'resuming: {len(data)} words already present')

    tn = telnetlib.Telnet(args.host, args.port, timeout=5)
    tn.read_until(b'> ')
    cmd(tn, 'cortex_m maskisr off')   # let single-step service the pended IRQ

    vtors = list(range(args.start, args.end, 0x80))
    total = len(vtors) * args.irqs
    t0 = time.time()
    done = 0
    errors = 0

    ft = open(args.out_txt, 'a')
    try:
        for vtor in vtors:
            for irq in range(args.irqs):
                addr = vtor + 0x40 + 4 * irq
                done += 1
                if addr >= args.end or addr in data:
                    continue
                word = read_word(tn, vtor, irq)
                if word is None:
                    errors += 1
                    word = EMPTY
                data[addr] = word
                ft.write(f'0x{addr:08X} 0x{word:08X}\n')

                if done % args.flush_every == 0:
                    ft.flush()
                    with open(args.out_bin, 'wb') as fb:
                        fb.write(build_bin(data, args.start, args.end))
                    rate = done / max(1e-6, time.time() - t0)
                    eta = (total - done) / max(1e-6, rate)
                    print(f'{done}/{total}  addr 0x{addr:08X}  '
                          f'{rate:.1f}/s  eta {eta/60:.1f} min  errors {errors}')
                    sys.stdout.flush()
    finally:
        ft.flush()
        ft.close()
        with open(args.out_bin, 'wb') as fb:
            fb.write(build_bin(data, args.start, args.end))
        tn.close()

    covered = len(data)
    span = (args.end - args.start) // 4
    print(f'done. {covered}/{span} words covered '
          f'({100*covered/span:.1f}%), {errors} read errors')
    print(f'  bin: {args.out_bin}')
    print(f'  txt: {args.out_txt}')


if __name__ == '__main__':
    main()
