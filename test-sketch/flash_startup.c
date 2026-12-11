/* Minimal flash startup for the DM100 app region (0x08006000).
 * Provides the Cortex-M vector table the bootloader needs (initial SP + reset),
 * copies .data, zeroes .bss, points VTOR at our table, then runs _start(). */
extern unsigned _sidata, _sdata, _edata, _sbss, _ebss, _estack;
extern void _start(void);

void Reset_Handler(void){
    unsigned *s=&_sidata, *d=&_sdata;
    while(d<&_edata) *d++=*s++;          /* copy initialised data to RAM */
    for(d=&_sbss; d<&_ebss;) *d++=0;     /* zero bss */
    *(volatile unsigned*)0xE000ED08u = 0x08006000u;  /* VTOR -> our table */
    _start();
    for(;;){}
}
static void Default_Handler(void){ for(;;){} }

__attribute__((section(".isr_vector"), used))
void (* const g_vectors[16])(void) = {
    (void(*)(void))&_estack,  /* 0  initial SP */
    Reset_Handler,            /* 1  reset */
    Default_Handler,          /* 2  NMI */
    Default_Handler,          /* 3  HardFault */
    Default_Handler,          /* 4  MemManage */
    Default_Handler,          /* 5  BusFault */
    Default_Handler,          /* 6  UsageFault */
    0,0,0,0,                  /* 7-10 reserved */
    Default_Handler,          /* 11 SVCall */
    Default_Handler,          /* 12 DebugMon */
    0,                        /* 13 reserved */
    Default_Handler,          /* 14 PendSV */
    Default_Handler,          /* 15 SysTick */
};
