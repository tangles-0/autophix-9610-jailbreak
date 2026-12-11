# DM100 LCD + keypad bring-up test

A 316-byte bare-metal program that validates the reverse-engineered hardware map:
the **ILI9341 16-bit parallel LCD** and the **GPIOC keypad**. See
[`../HARDWARE_MAP.md`](../HARDWARE_MAP.md) for the full pin map.

## What it does

1. Draws **8 vertical colour bars** across the whole 320×240 panel
   (red, green, blue, yellow, magenta, cyan, white, black) — exercises all 16
   data lines (PB0–15) and the RS/WR/CS control lines.
2. Enters a loop that paints a **48×48 square top-left**: **red** when no button
   is held, **green** while any key is pressed — proves the keypad readout.

It writes progress markers openocd can read back without needing to see the
screen: `0x2000F000` (FLAG: `B001`=fill done, `B002`=idle, `B003`=key down) and
`0x2000F004` (last `GPIOC_IDR`).

## Attach mode (what this is)

It runs from **SRAM** and assumes the **stock firmware already initialised**
clocks, GPIO and the ILI9341 (true whenever the device is at its normal/USB
screen). It does **no** init of its own — the safest possible first test, and it
touches **no flash** (nothing is written to the MCU's flash; the stock firmware
is untouched). **Power-cycle the device (unplug/replug) to restore stock.**

A fully standalone version (that resets the panel and runs the ILI9341 init
itself) is the next step — the vendor init sequence is extracted in
`../HARDWARE_MAP.md`. That one is needed only once we flash our own firmware.

## Build

```
make
```
Needs `arm-none-eabi-gcc` (tested 13.2). Produces `lcd_buttons_test.bin`
(entry at `0x20002000`).

## Run (over SWD, non-destructive)

With openocd running against the device:
```
openocd -f interface/cmsis-dap.cfg -f target/stm32f1x.cfg
```
then on its telnet console (`telnet localhost 4444`):
```
halt
load_image /home/tangles/autodoom/test-sketch/lcd_buttons_test.bin 0x20002000 bin
reg sp 0x2000E000
reg pc 0x20002001
resume
```
The bars appear immediately. Read `mdw 0x2000F000` / `mdw 0x2000F004` to see the
flag and live button state. Unplug/replug to return to stock firmware.

## Dependencies

Same rig as the flash dump — see [`../vtor-dump/README.md`](../vtor-dump/README.md)
(Pico debugprobe on SWD, openocd 0.12). Plus the ARM bare-metal toolchain:
`arm-none-eabi-gcc`, `arm-none-eabi-objcopy` (Debian/Ubuntu:
`gcc-arm-none-eabi binutils-arm-none-eabi`).
