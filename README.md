## What dis?

Getting custom firmware — and ultimately a **Doom** port — running on an **Autophix 9610
(DM100)** VW/Audi OBD scan tool. **Both done: it runs Doom.**

The device is a 2.8" 320×240 scan tool built on an **STM32F103xE** with a
32 MiB external SPI flash. Stock firmware is readout-protected (RDP-1) and its
update image is encrypted, both of which have now been dealt with.

## Status - Jailbroken 🎉 and running Doom

![image](./test-sketch/PXL_20261211_112939995.jpg)

Full-screen Doom (Freedoom E1), with sound and the full keypad, booting from our own firmware
in internal flash with game data on the NOR — all through the stock bootloader, non-destructively.
The flashable image and the how-to are in **[`doom/`](./doom/)**.

![image](./doom/PXL_20261212_025714722.jpg)

## Summary

- The microcontroller is a **STM32F103xE** (high-density, 512 KiB flash),
  Cortex-M3 r1p1.
- It ships with **readout protection at level 1** (RDP-1).
- Flash was read out anyway, non-destructively, with a **VTOR/exception-fetch
  bypass** over a cheap CMSIS-DAP probe — no glitching hardware.
- The **MCU image key is recovered and verified**: `McuCode.bin` is
  **AES-128-ECB**, key `92aa853f246a26f37d413d1cf6338d01`. It decrypts both the
  DM100 and DM300 vendor images, so it is the shared key for the whole line.

## Target identification

Read over SWD (openocd + Pico/CMSIS-DAP):

| Register | Value | Meaning |
|---|---|---|
| SWD DPIDR | `0x1BA01477` | ARM Cortex-M3 debug port |
| CPUID (`0xE000ED00`) | `0x411FC231` | ARM, Cortex-M3 r1p1 |
| DBGMCU_IDCODE (`0xE0042000`) | `0x10036414` | DEV_ID `0x414` (F103 high-density), REV_ID `0x1003` |
| FLASH_OBR (`0x4002201C`) | `0x03FFFFFE` | bit 1 `RDPRT = 1` → **read protection enabled** |

Flash size established empirically from the dump: live firmware up to
`0x08060474`, solid erased (`0xFFFFFFFE`) from there to `0x08080000` → **512 KiB**.

## bypassing RDP-1 for flash read-out

RDP-1 lets the debugger attach and halt the core and read SRAM and the SCS/debug
registers, but all reads of flash and the option bytes fault. Clearing RDP
to regain flash access triggers a mandatory mass-erase that would destroy the
(irreplaceable) vendor bootloader, so that route is a dead end for a unit you
want to keep.

Instead, the core still *fetches* from flash even when the debugger can't *read*
it. On exception entry the core loads the vector word into `PC`, so:

1. `reset halt`; point `VTOR` (`0xE000ED08`) at a 128-byte-aligned flash base.
2. Put a `b .` stub in SRAM, set `PC` to it, enable interrupts.
3. Pend an interrupt — external IRQs via **STIR** (`0xE000EF00`), after enabling
   in `ISER`; system exceptions via `ICSR`. (`cortex_m maskisr off` is required
   or single-step won't take it.)
4. **Single-step** → the core vectors into the handler and halts at its entry →
   `PC` = the flash word at `VTOR + 4·vector`. Read `PC`.

Cortex-M3 `VTOR` only honours 128-byte alignment, so stepping `VTOR` alone can't
reach every word; sweeping ~32 IRQ vectors per `VTOR` position fills each window.
~65 k reads per 256 KiB. Tooling: `vtor-dump/vtor_sweep.py`.

**Caveat — bit 0 clobber:** every leaked word passes through `PC`, whose Thumb
bit is cleared, so **bit 0 of every 32-bit word reads as 0**. Erased flash reads
`0xFFFFFFFE`. Any contiguous-bytes search must brute the lost LSBs.

## MCU image key

- Recovered with `tools/keysearch_lsb.c` — the stock `keysearch` plus a
  per-window **LSB brute-force** to undo the bit-0 clobber. Required; the stock
  tool would miss it.
- Found at dump **offset `0x1EAC` = flash `0x08001EAC`** (bootloader), with
  **lsb mask `0x4`** (one clobbered bit had to be set back to 1).

```
cipher : AES-128-ECB
key    : 92aa853f246a26f37d413d1cf6338d01
```

- **Verified:** decrypting the DM100 and DM300 `McuCode.bin` (package
  `9610_EN_DE_ES_V1.61`) yields valid Cortex-M images — SP into SRAM, reset
  vector into flash with the Thumb bit, entropy collapses to real code.
  DM100: SP `0x20007758`, reset `0x0804A4A1`.
- The key is identical across DM100 and DM300, consistent with the project's
  expectation that one extraction unlocks the whole product line.

Proven end-to-end: a custom firmware encrypted as `McuCode.bin` with
this key flashes through the **vendor USB bootloader** (`openphix-tool update`) and
boots with no RDP clearing and no mass erase, bootloader preserved. The non-destructive
way to run custom code on a locked unit.

## Hardware map

Peripheral bases referenced in literal pools (both the decrypted app and the
device dump): `GPIOA–GPIOE`, `SPI1` (`0x40013000`), `USART1/2`, `RCC`, `FLASH`,
and `USB` (bootloader, for the update protocol). **No FSMC references at all.**

- **LCD: ILI9341, GPIO bit-banged 16-bit parallel (Intel 8080), 320×240.** Data
  bus = PB0–PB15; control = PC5 RS, PC6 WR, PC7 CS, PC8 RD, PC9 RST, PC10 BL.
  Confirmed by live register decode + the bus write/command primitives, and the
  ILI9341 init stream (`0xCB/0xED/0xE8/0xF7/0xC0/0xC1/0xC5/0xE0/0xE1/0x2A/0x2B/0x2C`).
- **SPI1 is the external 32 MiB flash**, not the LCD (PA4 CS, PA5/6/7 SCK/MISO/MOSI).
- **Keypad: 8 buttons on GPIOC**, direct GPIO, active-low: PC1–4 and PC11–14
  (mapped live over SWD).

Full detail in `HARDWARE_MAP.md`.
