# Doom on the Autophix 9610 / DM100

It runs. Full-screen Doom (Freedoom E1) on the scanner's 320×240 panel, with sound, booting
from our own firmware in internal flash and game data on the 32 MB SPI NOR.

![Doom running on the DM100](../test-sketch/PXL_20261211_112939995.jpg)
<!-- replace with the full-screen gameplay photo -->

## The image

| File | Size | What |
|---|---|---|
| `McuCode.bin` | 128,416 B | **flashable** firmware, AES-128-ECB encrypted with the recovered key (see repo root). Flash this. |
| `DOOM.BIN` | 128,412 B | the same firmware, plaintext (the ARM image). `McuCode.bin` decrypts to it. |

The firmware is an all-resident STM32F103 port of
[ArturBieniek4/DMC100-Doom](https://github.com/ArturBieniek4/DMC100-Doom) (GPL-2.0), which
runs Doom on a FNIRSI DMC-100 (AT32F415 — an STM32 clone). Our board has far more headroom
(512 KB flash / 64 KB SRAM / 32 MB NOR vs 99 KB / 32 KB / 4 MB), so the meter's code-overlay
streaming is dropped and the whole engine links resident. The firmware links at the app base
`0x08006000` (above the stock bootloader); `McuCode.bin` is it, encrypted for the vendor USB
updater. The engine build and the host-side WAD→NOR converter live in the separate `doom-port`
tree, not here.

## Flashing it

Two parts: the firmware goes to internal flash over USB; the game data goes to the external
NOR over SWD. **Back up the NOR first — writing the game data overwrites the vendor OBD image
and there is no other copy.**

1. **Back up the NOR** (read-only, ~4 min):
   `openphix-tool read-flash -o extflash_backup.bin`
2. **Write the game data** to the NOR (E1 image, 4 MB) with the SRAM NOR writer over SWD
   (`doom-port/tools/nor_flash.py` + `nor_writer`). This erases + programs + verifies. The
   same writer restores the backup verbatim if you ever want the scanner back.
3. **Flash the firmware** over the vendor USB bootloader:
   `openphix-tool update <pkg-with-bin/DM100/McuCode.bin> --mcu-only -y`
4. **Replug.** The bootloader validates our app (checks the SRAM stack pointer) and jumps to
   it. Powered off USB the bootloader may wait for a host; off plain power (a charger, a power
   bank, or the SWD header's 3.3 V pads) it boots straight to Doom.

Nothing above touches the bootloader or the recovered key. A bad app flash is always
recoverable: replug re-enters the bootloader, reflash. (Do **not** SWD-write internal flash —
RDP-1 is set, so any unlock mass-erases the bootloader and the key.)

## Controls

| Button | In game | In menus |
|---|---|---|
| D-pad ↑ ↓ | move forward / back | up / down |
| D-pad ← → | turn left / right | left / right |
| OK | fire | select (Enter) |
| Help / Read DTC | use (doors, switches) | select (Enter) |
| I/M | next weapon (1–7) | — |
| ESC / Back | menu | back / exit |

## Reverting to a scanner

Restore the NOR from your step-1 backup (the SRAM writer writes it back verbatim), then flash
the stock `McuCode.bin` through the USB updater. Bootloader and key are untouched throughout.
