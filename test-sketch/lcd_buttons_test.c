/*
 * Autophix 9610 (DM100) — LCD + keypad bring-up test  [ATTACH MODE]
 * ------------------------------------------------------------------
 * Runs from SRAM, loaded over SWD by openocd WITHOUT a reset. It assumes the
 * stock firmware has already initialised clocks, GPIO and the ILI9341 panel
 * (true whenever the device is sitting at its normal/USB screen). We only
 * drive the parallel bus — no clock/GPIO/LCD init — so this is the safest
 * first hardware test. Power-cycle the device to restore stock behaviour.
 *
 * Hardware map (reverse-engineered, see ../HARDWARE_MAP.md):
 *   LCD = ILI9341, bit-banged 16-bit parallel (Intel 8080):
 *     D0..D15 = PB0..PB15 (GPIOB_ODR)
 *     RS/DC=PC5  WR=PC6  CS=PC7  RD=PC8  RST=PC9  BL=PC10
 *     control driven via GPIOC_BSRR (set) / GPIOC_BRR (reset)
 *   Keypad = 8 buttons, active-low, on GPIOC inputs:
 *     PC1..PC4 and PC11..PC14   (mask 0x781E)
 *
 * Bus primitives are transcribed exactly from the vendor ROM
 * (writeCmd @0x2e36a, writeData @0x2e37c).
 */

#define REG(a) (*(volatile unsigned long *)(a))
#define GPIOB_ODR  REG(0x40010C0CUL)
#define GPIOC_IDR  REG(0x40011008UL)
#define GPIOC_BSRR REG(0x40011010UL)   /* write 1<<n -> set   PCn */
#define GPIOC_BRR  REG(0x40011014UL)   /* write 1<<n -> clear PCn */

#define RS 0x20u   /* PC5 */
#define WR 0x40u   /* PC6 */
#define CS 0x80u   /* PC7 */
#define RD 0x100u  /* PC8 */

#define BTN_MASK 0x781Eu  /* PC1-4, PC11-14 */

static void wr_cmd(unsigned v){
    GPIOC_BSRR = RD;    /* RD idle high      */
    GPIOC_BRR  = CS;    /* CS low  (select)  */
    GPIOC_BRR  = RS;    /* RS low  (command) */
    GPIOC_BRR  = WR;    /* WR low            */
    GPIOB_ODR  = v;     /* value on bus      */
    GPIOC_BSRR = WR;    /* WR high (latch)   */
    GPIOC_BSRR = CS;    /* CS high (release) */
}
static void wr_dat(unsigned v){
    GPIOC_BSRR = RD;
    GPIOC_BRR  = CS;    /* CS low            */
    GPIOC_BSRR = RS;    /* RS high (data)    */
    GPIOC_BRR  = WR;    /* WR low            */
    GPIOB_ODR  = v;
    GPIOC_BSRR = WR;    /* WR high (latch)   */
    GPIOC_BSRR = CS;
}

/* ILI9341 address window + start memory-write (landscape 320x240) */
static void window(unsigned x0,unsigned y0,unsigned x1,unsigned y1){
    wr_cmd(0x2A); wr_dat(x0>>8); wr_dat(x0&0xFF); wr_dat(x1>>8); wr_dat(x1&0xFF);
    wr_cmd(0x2B); wr_dat(y0>>8); wr_dat(y0&0xFF); wr_dat(y1>>8); wr_dat(y1&0xFF);
    wr_cmd(0x2C);
}
static void fill(unsigned x0,unsigned y0,unsigned x1,unsigned y1,unsigned c){
    window(x0,y0,x1,y1);
    unsigned n=(x1-x0+1)*(y1-y0+1);
    while(n--) wr_dat(c);
}

#define W 320u
#define H 240u

/* openocd reads these back to confirm execution without needing eyes */
#define FLAG REG(0x2000F000UL)   /* progress marker          */
#define BTNS REG(0x2000F004UL)   /* last GPIOC_IDR sample    */

__attribute__((section(".start"), used))
void _start(void){
    FLAG = 0xB000;

    /* 8 vertical colour bars across the full 320x240 panel.
       RGB565: red, green, blue, yellow, magenta, cyan, white, black */
    static const unsigned short bar[8] =
        {0xF800,0x07E0,0x001F,0xFFE0,0xF81F,0x07FF,0xFFFF,0x0000};
    window(0,0,W-1,H-1);
    for(unsigned y=0;y<H;y++)
        for(unsigned x=0;x<W;x++)
            wr_dat(bar[x/40]);
    FLAG = 0xB001;   /* fill complete */

    /* live keypad indicator: top-left 48x48 square,
       green while ANY button is held, red when idle */
    for(;;){
        unsigned idr = GPIOC_IDR;
        BTNS = idr;
        unsigned pressed = (idr & BTN_MASK) != BTN_MASK;
        fill(0,0,47,47, pressed ? 0x07E0 : 0xF800);
        FLAG = 0xB002 + (pressed?1:0);
    }
}
