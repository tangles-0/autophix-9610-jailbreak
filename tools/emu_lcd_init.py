#!/usr/bin/env python3
# Emulate the DM100 stock firmware from the real flash dump, just far enough to
# capture the LCD init sequence it bit-bangs onto the parallel bus.
#
#   data bus  = GPIOB_ODR  0x40010C0C   (low byte = the command/data byte)
#   control   = GPIOC_BSRR 0x40011010 (set) / GPIOC_BRR 0x40011014 (reset)
#               PC5 = RS/DC   (low via BRR = command, high via BSRR = data)
#
# We don't model the LCD; we just log the bytes. Clock/SysTick/SPI reads are
# stubbed "ready" so the boot path can't spin forever.

import sys, struct
from unicorn import *
from unicorn.arm_const import *

FLASH_BASE = 0x08000000           # whole flash mapped; app image placed at APP_BASE
APP_BASE   = 0x08006000           # plain.bin link base (reset handler = sane startup code)
FLASH_SIZE = 0x00080000           # 512 KiB
SRAM_BASE  = 0x20000000
SRAM_SIZE  = 64 * 1024
PERIPH     = 0x40000000
PERIPH_SZ  = 0x00100000           # 0x40000000 .. 0x40100000
SYS        = 0xE0000000
SYS_SZ     = 0x00100000

GPIOB_ODR  = 0x40010C0C
GPIOC_BSRR = 0x40011010
GPIOC_BRR  = 0x40011014

RCC_CR     = 0x40021000
RCC_CFGR   = 0x40021004
FLASH_ACR  = 0x40022000
STK_CTRL   = 0xE000E010
STK_VAL    = 0xE000E018

dump = sys.argv[1] if len(sys.argv) > 1 else '/home/tangles/autodoom/dump/DM100_McuCode.plain.bin'
blob = open(dump, 'rb').read()

# plain.bin is the decrypted app; its vector table is at file offset 0, linked at APP_BASE
APP_SP, APP_RST = struct.unpack('<II', blob[:8])
print('app image %s: SP=0x%08X reset=0x%08X, placed at 0x%08X' %
      (dump.split('/')[-1], APP_SP, APP_RST, APP_BASE))

mu = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
try:
    mu.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_M3)   # enable M-profile sys instrs (msr PRIMASK, cps..)
    print('cpu model: Cortex-M3')
except Exception as e:
    print('warn: could not set cpu model:', e)
mu.mem_map(FLASH_BASE, FLASH_SIZE)       # whole flash, zero-filled
mu.mem_write(APP_BASE, blob)             # app image at its link base
mu.mem_map(SRAM_BASE, SRAM_SIZE)
mu.mem_map(PERIPH, PERIPH_SZ)
mu.mem_map(SYS, SYS_SZ)

rs_state = 1            # 1 = data, 0 = command
seq = []               # list of (rs, byte)
writes_seen = 0
saw_dispon = [False, 0] # stop a little after display-on so we don't log the whole framebuffer

def hook_write(uc, access, address, size, value, user):
    global rs_state, writes_seen
    if address == GPIOC_BSRR:
        if value & 0x20: rs_state = 1            # RS high -> data
    elif address == GPIOC_BRR:
        if value & 0x20: rs_state = 0            # RS low  -> command
    elif address == GPIOB_ODR:
        b = value & 0xFF
        seq.append((rs_state, b))
        writes_seen += 1
        if rs_state == 0 and b == 0x29:          # display ON = end of init
            saw_dispon[0] = True
        if saw_dispon[0]:
            saw_dispon[1] += 1
            if saw_dispon[1] > 40: uc.emu_stop()
        if writes_seen > 4000: uc.emu_stop()     # safety cap (never reach framebuffer fill)
    return True

def hook_read(uc, access, address, size, value, user):
    # supply "ready" values so the firmware never spins
    if address == RCC_CR:
        uc.mem_write(RCC_CR, struct.pack('<I', 0x0303C003))   # HSI/HSE/PLL on+ready
    elif address == RCC_CFGR:
        v = struct.unpack('<I', uc.mem_read(RCC_CFGR, 4))[0]
        v = (v & ~0xC) | ((v & 0x3) << 2)                      # SWS mirrors SW
        uc.mem_write(RCC_CFGR, struct.pack('<I', v))
    elif address == STK_CTRL:
        uc.mem_write(STK_CTRL, struct.pack('<I', (1 << 16) | 0x5))  # COUNTFLAG set
    elif address == STK_VAL:
        uc.mem_write(STK_VAL, struct.pack('<I', 0))
    elif 0x40013000 <= address <= 0x400140FF:                  # SPI1/SPI2 status
        uc.mem_write(address & ~0x3, struct.pack('<I', 0x1E3))  # TXE|RXNE|not busy
    return True

mu.hook_add(UC_HOOK_MEM_WRITE, hook_write, begin=PERIPH, end=PERIPH + PERIPH_SZ)
mu.hook_add(UC_HOOK_MEM_READ, hook_read, begin=PERIPH, end=PERIPH + PERIPH_SZ)
mu.hook_add(UC_HOOK_MEM_READ, hook_read, begin=SYS, end=SYS + SYS_SZ)

# tolerate stray unmapped accesses instead of aborting
def hook_unmapped(uc, access, address, size, value, user):
    try:
        base = address & ~0xFFF
        uc.mem_map(base, 0x1000)
    except Exception:
        pass
    return True
mu.hook_add(UC_HOOK_MEM_UNMAPPED, hook_unmapped)

# stop once we've clearly captured the init: display-on (0x29) then a pile of data
stop_after = {'armed': False, 'count': 0}
def hook_code(uc, address, size, user):
    # end detection handled by watching seq length in the write hook is simpler;
    # here we just enforce a hard ceiling via instruction count (set below)
    pass

# ring-buffer trace + hot-PC histogram to spot spin loops
trace = []
from collections import Counter
hot = Counter()
icount = [0]
def hook_code(uc, address, size, user):
    icount[0] += 1
    hot[address] += 1
    trace.append(address)
    if len(trace) > 64: trace.pop(0)
mu.hook_add(UC_HOOK_CODE, hook_code)

mu.reg_write(UC_ARM_REG_SP, APP_SP)
pc = APP_RST & ~1
print('starting emulation at PC=0x%08X SP=0x%08X' % (pc, APP_SP))

CAP = int(sys.argv[2]) if len(sys.argv) > 2 else 8_000_000
try:
    mu.emu_start(pc | 1, FLASH_BASE + FLASH_SIZE, count=CAP)
    print('emu returned normally (PC=0x%08X, instrs=%d, writes=%d)' %
          (mu.reg_read(UC_ARM_REG_PC), icount[0], writes_seen))
except UcError as e:
    print('emu stopped: %s  (PC=0x%08X, writes=%d)' % (e, mu.reg_read(UC_ARM_REG_PC), writes_seen))
    print('recent PC trace (last 24):')
    for a in trace[-24:]: print('   0x%08X' % a)
print('--- hottest PCs (likely spin loop if few dominate) ---')
for a, n in hot.most_common(12):
    print('   0x%08X  x%d' % (a, n))

print('captured %d bus writes' % len(seq))

# render
lines, run = [], 0
for rs, b in seq:
    if rs == 0:
        lines.append('CMD 0x%02X' % b)
        run = 0
    else:
        lines.append('    dat 0x%02X' % b)
        run += 1
out = '\n'.join(lines)
open('/home/tangles/autodoom/tools/lcd_init_emulated.txt', 'w').write(out)
# compact command view
print('--- first 160 transactions ---')
print('\n'.join(lines[:160]))
