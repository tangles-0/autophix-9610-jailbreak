/*
 * DM100 — read the LCD controller ID (8080 parallel read)  [SRAM]
 * Identifies the ILI9341-compatible clone so we can use its real init.
 * Drives GPIOB as a bidirectional bus: output to send the command, input to
 * read data bytes with RD pulses. Stores raw 16-bit GPIOB_IDR per read so we
 * can see whether IDs come back on D0-7 or D8-15.
 */
#define REG(a) (*(volatile unsigned long *)(a))
#define RCC_APB2ENR REG(0x40021018UL)
#define GPIOB_CRL  REG(0x40010C00UL)
#define GPIOB_CRH  REG(0x40010C04UL)
#define GPIOB_IDR  REG(0x40010C08UL)
#define GPIOB_ODR  REG(0x40010C0CUL)
#define GPIOC_CRL  REG(0x40011000UL)
#define GPIOC_CRH  REG(0x40011004UL)
#define GPIOC_BSRR REG(0x40011010UL)
#define GPIOC_BRR  REG(0x40011014UL)
#define RS 0x20u
#define WR 0x40u
#define CS 0x80u
#define RD 0x100u
#define RST 0x200u
#define BL  0x400u
#define OUT REG(0x2000F010UL)        /* results base */

static void dly(volatile unsigned n){ while(n--) __asm__ volatile(""); }
static void bus_out(void){ GPIOB_CRL=0x33333333u; GPIOB_CRH=0x33333333u; }
static void bus_in(void){  GPIOB_CRL=0x44444444u; GPIOB_CRH=0x44444444u; }

static void send_cmd(unsigned c){
    GPIOC_BSRR=RD; GPIOC_BRR=CS; GPIOC_BRR=RS; GPIOC_BRR=WR;
    GPIOB_ODR=c; GPIOC_BSRR=WR;
}
static unsigned read_byte(void){
    GPIOC_BRR=RD; dly(60);
    unsigned v=GPIOB_IDR;        /* full 16-bit bus */
    GPIOC_BSRR=RD;  dly(10);
    return v;
}
/* read register cmd, n data bytes -> store raw IDR words at out[] */
static volatile unsigned long *read_reg(unsigned cmd,int n,volatile unsigned long *out){
    bus_out();
    send_cmd(cmd);              /* command phase (RS low already set in send_cmd) */
    GPIOC_BSRR=RS;              /* RS high: data phase */
    bus_in();
    for(int i=0;i<n;i++) *out++ = read_byte();
    bus_out();
    GPIOC_BSRR=CS;
    return out;
}

__attribute__((section(".start"), used))
void _start(void){
    RCC_APB2ENR |= 0x1Cu;       /* IOPA/B/C clocks */
    GPIOC_CRL=0x33344444u; GPIOC_CRH=0x44444223u;   /* control pins output */
    GPIOC_BSRR = BL | RST | CS | RD;                /* idle: BL on, RST high, CS/RD high */
    bus_out();
    REG(0x2000F000UL)=0xF1D0;
    volatile unsigned long *q=&OUT;
    q=read_reg(0x04,4,q);       /* 0x04 RDDID  -> 4 words at F010 */
    q=read_reg(0xD3,4,q);       /* 0xD3 RDID4  -> 4 words at F020 */
    q=read_reg(0xDA,2,q);       /* 0xDA RDID1  -> 2 words */
    q=read_reg(0xDB,2,q);       /* 0xDB RDID2 */
    q=read_reg(0xDC,2,q);       /* 0xDC RDID3 */
    q=read_reg(0x09,5,q);       /* 0x09 RDDST  display status */
    REG(0x2000F000UL)=0xF1D1;   /* done */
    for(;;){}
}
