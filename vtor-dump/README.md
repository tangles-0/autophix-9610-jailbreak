# vtor-dump — reading RDP-locked STM32F103 flash over SWD

`vtor_sweep.py` reads out the internal flash of the Autophix 9610 (DM100), an
STM32F103xE whose readout protection (RDP level 1) blocks the debugger from
reading flash directly. It does it by abusing exception vector fetches: the
core still fetches instructions from flash even when the debugger can't read
it, so pointing `VTOR` at a chosen base and taking an exception lands a flash
word in `PC`, which we can read. See `../FINDINGS.md` for the full method.

## Hardware

- **Target:** Autophix 9610 / DM100 (STM32F103xE, USB `0483:5265`). Powered by
  its own USB cable.
- **SWD probe:** a Raspberry Pi Pico running the **debugprobe** firmware
  (`debugprobe_on_pico.uf2`, from github.com/raspberrypi/debugprobe releases).
  It then enumerates as a CMSIS-DAP adapter, USB `2e8a:000c`.
- **Wiring** (3 leads):
  - Pico `GP2` → target `SWCLK`
  - Pico `GP3` → target `SWDIO`
  - Pico `GND` → target `GND`
  - Do **not** connect the Pico's 3V3 — the target powers itself from USB.

## Software dependencies

| Dependency | Version used | Install (Debian/Ubuntu) | Why |
|---|---|---|---|
| openocd | 0.12.0 | `apt install openocd` | drives SWD; ships the two cfg files below; opens the telnet console on :4444 |
| libusb-1.0-0 | 1.0.27 | pulled in by openocd | USB access to the CMSIS-DAP probe |
| python3 | 3.12 | system | runs `vtor_sweep.py` (stdlib only) |

- **No pip packages.** `vtor_sweep.py` imports only the standard library
  (`argparse, os, re, sys, time, telnetlib`).
- **Python 3.13+ caveat:** `telnetlib` was removed in 3.13. On 3.13+ the script
  needs its telnet client swapped for a raw `socket` (small change).
- **udev / permissions:** openocd talks to the **probe** (`2e8a:000c`), so the
  probe needs device access — a `plugdev`/`uaccess` udev rule, or run openocd
  with `sudo`. (The `99-openphix.rules` installed for this project is for the
  *target* `0483:5265`, used by `openphix-tool`, not by openocd.)
- The cfg files `interface/cmsis-dap.cfg` and `target/stm32f1x.cfg` are shipped
  inside openocd at `/usr/share/openocd/scripts/`; no local copies needed.

## Running it

**Terminal 1 — start openocd and leave it running** (opens the telnet console
on `localhost:4444` that the script drives):

```bash
openocd -f interface/cmsis-dap.cfg -f target/stm32f1x.cfg
```

**Terminal 2 — run the sweep:**

```bash
python3 vtor_sweep.py                      # default: 0x08000000..0x08040000 (256 KiB)
python3 vtor_sweep.py --end 0x08080000     # full 512 KiB (this chip)
```

- Output: `~/autodoom/dump/vtor_flash_full.{bin,txt}` (flat image + address log).
- **Resumable:** re-run the same command and it skips words already in the
  `.txt`. If openocd dies (e.g. a reboot), just restart it and re-run.
- Prints a rate + ETA every 2000 reads. ~65 k reads per 256 KiB.

## Things to know about the output

- **Bit 0 of every word is forced to 0** — the value passes through `PC`, whose
  Thumb bit is cleared. Erased flash therefore reads as `0xFFFFFFFE`, not
  `0xFFFFFFFF`. Downstream tools must brute the lost LSBs (see
  `../tools/keysearch_lsb.c`).
- The script sets `cortex_m maskisr off` so single-step takes the pended IRQ;
  without it every read returns the stub address.
- The first 64 bytes (`0x08000000..0x0800003F`, the CPU vector table) aren't
  covered — `VTOR` can't point below the flash base. Reset = `0x080041A6`,
  known from the live halt.

## Files

- `vtor_sweep.py` — the sweep (multi-vector: STIR-triggered IRQs + single-step).
- `vtor_bypass.S` — a small reference stub for the VTOR-relocation idea.
