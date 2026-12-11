.syntax unified
.cpu cortex-m3
.thumb

.global _start
_start:
    cpsid i
    ldr r0, =0xE000ED08
    ldr r1, =0x20000000
    str r1, [r0]          @ VTOR to SRAM vector table
    ldr r0, =0x20000000
    ldr r1, =0x20001000
    str r1, [r0]          @ dummy MSP
    b .
