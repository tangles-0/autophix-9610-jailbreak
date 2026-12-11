#!/usr/bin/env python3
# Call the stock firmware's lcd_init() directly in Unicorn and log the exact
# parallel-bus byte stream it emits. Bypasses boot/flash/clock entirely.
#
#   lcd_init  entry = 0x08034500   (push {r7,lr}; writeCmd(0xCF); ...)
#   writeCmd        = 0x0803436A   (r0 = command byte)   RS low
#   writeData       = 0x0803437C   (r0 = data byte)      RS high
#   data bus = GPIOB_ODR 0x40010C0C ; control = GPIOC_BSRR/BRR (PC5 = RS)

import sys, struct
from unicorn import *
from unicorn.arm_const import *

FLASH_BASE, FLASH_SIZE = 0x08000000, 0x00080000
APP_BASE   = 0x08006000
SRAM_BASE, SRAM_SIZE   = 0x20000000, 64 * 1024
PERIPH, PERIPH_SZ      = 0x40000000, 0x00100000
SYS, SYS_SZ            = 0xE0000000, 0x00100000

LCD_INIT   = 0x08034500
WRITECMD   = 0x0803436A
WRITEDATA  = 0x0803437C
GPIOB_ODR  = 0x40010C0C
GPIOC_BSRR = 0x40011010
GPIOC_BRR  = 0x40011014
STK_CTRL   = 0xE000E010
SENTINEL   = 0x08005F00            # fake return address; emu stops when reached

blob = open('/home/tangles/autodoom/dump/DM100_McuCode.plain.bin', 'rb').read()

mu = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
mu.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_M3)
mu.mem_map(FLASH_BASE, FLASH_SIZE)
mu.mem_write(APP_BASE, blob)
mu.mem_map(SRAM_BASE, SRAM_SIZE)
mu.mem_map(PERIPH, PERIPH_SZ)
mu.mem_map(SYS, SYS_SZ)

rs_state = 1
seq = []
delay_calls = []

def hook_write(uc, access, address, size, value, user):
    global rs_state
    if address == GPIOC_BSRR:
        if value & 0x20: rs_state = 1
    elif address == GPIOC_BRR:
        if value & 0x20: rs_state = 0
    elif address == GPIOB_ODR:
        seq.append((rs_state, value & 0xFF))
        if len(seq) > 6000: uc.emu_stop()
    return True

def hook_read(uc, access, address, size, value, user):
    if address == STK_CTRL:
        uc.mem_write(STK_CTRL, struct.pack('<I', (1 << 16) | 0x5))  # SysTick COUNTFLAG set
    return True

mu.hook_add(UC_HOOK_MEM_WRITE, hook_write, begin=PERIPH, end=PERIPH + PERIPH_SZ)
mu.hook_add(UC_HOOK_MEM_READ, hook_read, begin=SYS, end=SYS + SYS_SZ)

# detect/skip any software delay loop that would spin: cap per-call via code hook
spin = {}
def hook_code(uc, address, size, user):
    # stop cleanly when lcd_init returns to our sentinel
    if address == (SENTINEL & ~1):
        uc.emu_stop()
        return
    # watchdog against unforeseen tight loops
    spin[address] = spin.get(address, 0) + 1
    if spin[address] > 2_000_000:
        print('  !! spin at 0x%08X — stopping' % address)
        uc.emu_stop()
mu.hook_add(UC_HOOK_CODE, hook_code)

def hook_unmapped(uc, access, address, size, value, user):
    try: uc.mem_map(address & ~0xFFF, 0x1000)
    except Exception: pass
    return True
mu.hook_add(UC_HOOK_MEM_UNMAPPED, hook_unmapped)

# set up the direct call
mu.reg_write(UC_ARM_REG_SP, 0x20008000)
mu.reg_write(UC_ARM_REG_LR, SENTINEL | 1)
print('calling lcd_init() @0x%08X' % LCD_INIT)
try:
    mu.emu_start(LCD_INIT | 1, FLASH_BASE + FLASH_SIZE, count=60_000_000)
except UcError as e:
    print('emu error: %s (PC=0x%08X)' % (e, mu.reg_read(UC_ARM_REG_PC)))

print('captured %d bus writes' % len(seq))

# render as command/data groups
lines = []
cur = None
for rs, b in seq:
    if rs == 0:
        if cur: lines.append(cur)
        cur = 'CMD 0x%02X   ' % b
    else:
        if cur is None: cur = '(data-before-cmd) '
        cur += '%02X ' % b
if cur: lines.append(cur)
txt = '\n'.join(lines)
open('/home/tangles/autodoom/tools/lcd_init_emulated.txt', 'w').write(txt + '\n')
print(txt)
