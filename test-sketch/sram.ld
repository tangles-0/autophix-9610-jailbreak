/* Load + run from SRAM, attach mode. STM32F103xE has 64 KiB SRAM
   (0x20000000..0x2000FFFF). We place code low and keep 0x2000F000+
   for openocd read-back flags; stack is set by openocd (reg sp). */
ENTRY(_start)
MEMORY { RAM (rwx) : ORIGIN = 0x20002000, LENGTH = 48K }
SECTIONS {
    .text : {
        KEEP(*(.start))
        *(.text*)
        *(.rodata*)
        *(.data*)
    } > RAM
    .bss : { *(.bss*) *(COMMON) } > RAM
    /DISCARD/ : { *(.ARM.exidx*) *(.comment) }
}
