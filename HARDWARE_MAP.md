# Autophix 9610 (DM100) — hardware map (work in progress)

Goal: recover enough of the board design from the decrypted vendor firmware to write own firmware for it.

Sources:
- `dump/DM100_McuCode.plain.bin` — decrypted vendor application (reference).
- `dump/vtor_flash_full.bin` — the device's own 512 KiB flash (bootloader + app).
- Live SWD reads of the running chip.

## Confirmed

- **MCU:** STM32F103xE, Cortex-M3 r1p1, 512 KiB flash, ~64 KiB SRAM
  (SP seen at `0x20007758`).
- **Peripherals used** (exact base addresses found in literal pools, in both the
  package app and the device dump):

  | Peripheral | Base | Notes |
  |---|---|---|
  | RCC | `0x40021000` | clock tree |
  | FLASH | `0x40022000` | flash latency / programming |
  | GPIOA | `0x40010800` | SPI1 (PA4–7) = external flash; PA13/14 = SWD |
  | GPIOB | `0x40010C00` | **LCD 16-bit data bus** (PB0–15, all output PP) |
  | GPIOC | `0x40011000` | **LCD control** (PC5–10) + **keypad** (PC0–4,11–15 in) |
  | GPIOD/E | `0x40011400/800` | not clocked by stock fw (unused) |
  | SPI1 | `0x40013000` | **external 32 MiB flash**, NOT the LCD |
  | USART1/2 | `0x40013800 / 0x40004400` | serial (K-line? debug?) |
  | USB | `0x40005C00` | bootloader — the vendor USB update protocol |

- **No FSMC** - the LCD is a **GPIO bit-banged 16-bit parallel (Intel 8080)** panel.

## LCD — CONFIRMED (live register decode + disassembly of the bus primitives)

**Controller: ST7789 (ID 0x8552), 16-bit parallel (8080-II), 320×240.** The stock fw
**auto-detects** the panel by reading RDDID (cmd `0x04`) and branches to one of three
init tables: **`0x8552`→ST7789, `0x9307`→GC9307, else→ILI9341 (fallback)**. This unit
reads `0x85 0x85 0x52` = **ST7789**. All three init sequences were extracted byte-exact by
Unicorn-emulating the vendor `lcd_init` variants (`tools/emu_call_lcdinit.py`); the
readID method is `(3rd_byte<<8)|4th_byte` after 2 dummy reads.

**Pin map** (from `GPIOx` config read live + the write primitive at `0x2e37c`,
command primitive at `0x2e36a`):

| Signal | Pin(s) | Notes |
|---|---|---|
| Data D0–D15 | **PB0–PB15** | all output PP @50 MHz; `GPIOB_ODR` = data word |
| RS / DC | **PC5** | 0 = command, 1 = data |
| WR | **PC6** | active-low; data latched on rising edge |
| CS | **PC7** | active-low, framed per transfer |
| RD | **PC8** | active-low read strobe (readback via `GPIOB_IDR`) |
| RST | **PC10** | reset, pulsed low 20 ms / high 150 ms at bring-up |
| Backlight | **PC9** | driven high at the end of init (after display-on) |

Write cmd = RS low, word on PB, pulse WR. Write data = RS high, word on PB, pulse WR.
Control toggled via `GPIOC_BSRR` (0x40011010 set) / `BRR` (0x40011014 reset).
SPI1 (PA4 CS, PA5 SCK, PA6 MISO, PA7 MOSI, mode 0, 8-bit) = the **external flash**.

> **GOTCHA — custom fw must disable JTAG first.** PB3=JTDO and PB4=NJTRST are JTAG pins by
> default and double as LCD data bits **D3/D4**. Until JTAG is turned off, every bus write
> corrupts bits 3–4 (→ white screen) and `GPIOB_IDR` reads return the JTAG pin state
> (`0x10`). Set `AFIO_MAPR` SWJ_CFG=`010` (JTAG off, **SWD kept**) in GPIO init — *not* `100`
> (that would also kill SWD). Attach-mode tests escaped this only because the stock fw had
> already disabled JTAG.

## Keypad — CONFIRMED (live SWD mapping)

8 buttons, direct GPIO on **GPIOC**, active-low with pull-ups (rest = 1, press = 0).
Mapped by reading `GPIOC_IDR` live while pressing each key:

| GPIO pin | Button |
|---|---|
| PC1  | DOWN |
| PC2  | OK / ENTER  |
| PC3  | ESC / BACK |
| PC4  | Help / Read DTC |
| PC11 | RIGHT |
| PC12 | LEFT |
| PC13 | I/M |
| PC14 | UP |

Active-low with pull-ups. Clocks enabled by stock firmware:
`RCC_APB2ENR = 0x101D` (AFIO, GPIOA/B/C, SPI1). **PA12 is USB D+/CAN_TX, not a
button** — ignore.

## Buzzer (empirical pin sweep)

**Buzzer is on PA8 = TIM1_CH1.** Found by driving each free GPIOA pin with a
square wave (`test-sketch/buzzer_sweep.c`) — PA8 was the one that sounded. Being
TIM1_CH1 means we can drive it with **hardware PWM** for clean, exact-frequency tones.

- **PASSIVE buzzer confirmed** — a scale on PA8 (`test-sketch/pa8_tone.c`) played
  distinct, correct rising/falling pitches. So we fully control pitch.
- **Music: feasible.** Monophonic square-wave melodies, pitch sweeps and SFX all
  work (one buzzer, so no polyphony). `test-sketch/buzz_keys.c` turns the keypad
  into an 8-note instrument (each button = its own note while held).
- Next for audio: drive PA8 via **TIM1_CH1 hardware PWM** instead of bit-banging,
  for rock-steady frequencies and near-zero CPU cost

## Clocks

Stock `RCC_CFGR = 0x0011040A`, `RCC_CR = 0x03035283`, `FLASH_ACR = 0x32`:
**PLL from HSE ×6 → 72 MHz sysclk**, AHB /1 (72), APB1 /2 (36), APB2 /1 (72),
flash 2 wait-states. HSE crystal ≈ 12 MHz. Reproduced from cold in
`test-sketch/standalone_base.c` (brought the chip from cold HSI to this exact
config).

## Standalone cold-boot base — WORKING (MCU side)

`test-sketch/standalone_base.c` self-initialises from a true `reset halt` (cold
peripheral state), with no reliance on the vendor firmware: clock (→72 MHz,
matches stock), GPIO (data bus + control + keypad + PA8), then a boot chime,
LCD init, colour bars, and a loop (OK = DOOM riff, keys = tones). It disables JTAG,
resets the panel, reads the controller ID, runs the matching captured init table
(ST7789 for this unit), then draws bars. **Verified end-to-end: colour bars confirmed
on the physical panel 2026-12-11** (FLAG=0xE005; ID read = `0x8552`).

The LCD init is no longer a guess: all three variant sequences were lifted byte-exact
from the decrypted vendor app by Unicorn-emulating `lcd_init()` (see `tools/`), so the
standalone drives the panel with the real vendor init. This is a complete from-cold
bring-up (clock + GPIO + LCD + buzzer) — the foundation for flashable firmware.

## Tooling present

- `arm-none-eabi-objdump` (installed), `objdump`. No capstone (could
  `pip install capstone` for scripted disassembly).
