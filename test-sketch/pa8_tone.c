/*
 * DM100 — PA8 buzzer tone test  [ATTACH MODE, SRAM]
 * Buzzer confirmed on PA8 (TIM1_CH1). Plays an ascending+descending major scale
 * by bit-banging a square wave at different frequencies. If distinct pitches are
 * heard, the buzzer is PASSIVE (pitch-controllable -> melodies/SFX possible).
 * A fixed beep regardless of note => active (on/off only).
 * Relative pitches are exact (ratios), absolute pitch depends on the (unknown)
 * core clock. Shows "8" on the LCD while playing.
 */
#define REG(a) (*(volatile unsigned long *)(a))
#define GPIOB_ODR  REG(0x40010C0CUL)
#define GPIOC_BSRR REG(0x40011010UL)
#define GPIOC_BRR  REG(0x40011014UL)
#define GPIOA_CRH  REG(0x40010804UL)
#define GPIOA_BSRR REG(0x40010810UL)
#define RS 0x20u
#define WR 0x40u
#define CS 0x80u
#define RD 0x100u
#define W 320u
#define H 240u
#define BG 0x0008u
#define FLAG REG(0x2000F000UL)
#define PA8_SET 0x0100u
#define PA8_CLR 0x01000000u   /* PA8 reset = bit (8+16) */

static void wr_cmd(unsigned v){GPIOC_BSRR=RD;GPIOC_BRR=CS;GPIOC_BRR=RS;GPIOC_BRR=WR;GPIOB_ODR=v;GPIOC_BSRR=WR;GPIOC_BSRR=CS;}
static void wr_dat(unsigned v){GPIOC_BSRR=RD;GPIOC_BRR=CS;GPIOC_BSRR=RS;GPIOC_BRR=WR;GPIOB_ODR=v;GPIOC_BSRR=WR;GPIOC_BSRR=CS;}
static void window(unsigned x0,unsigned y0,unsigned x1,unsigned y1){
    wr_cmd(0x2A);wr_dat(x0>>8);wr_dat(x0&0xFF);wr_dat(x1>>8);wr_dat(x1&0xFF);
    wr_cmd(0x2B);wr_dat(y0>>8);wr_dat(y0&0xFF);wr_dat(y1>>8);wr_dat(y1&0xFF);
    wr_cmd(0x2C);
}
static void fill(unsigned x0,unsigned y0,unsigned x1,unsigned y1,unsigned c){
    window(x0,y0,x1,y1); unsigned n=(x1-x0+1)*(y1-y0+1); while(n--) wr_dat(c);
}
static const unsigned char font[10][5]={
 {0x3E,0x51,0x49,0x45,0x3E},{0x00,0x42,0x7F,0x40,0x00},{0x42,0x61,0x51,0x49,0x46},
 {0x21,0x41,0x45,0x4B,0x31},{0x18,0x14,0x12,0x7F,0x10},{0x27,0x45,0x45,0x45,0x39},
 {0x3C,0x4A,0x49,0x49,0x30},{0x01,0x71,0x09,0x05,0x03},{0x36,0x49,0x49,0x49,0x36},
 {0x06,0x49,0x49,0x29,0x1E}};
static void digit(int d,unsigned x,unsigned y,unsigned s,unsigned fg){
    for(unsigned c=0;c<5;c++){unsigned b=font[d][c];
        for(unsigned r=0;r<7;r++) if((b>>r)&1) fill(x+c*s,y+r*s,x+c*s+s-1,y+r*s+s-1,fg);}
}
static void dly(volatile unsigned n){ while(n--) __asm__ volatile(""); }

/* half-period loop counts for a C-major scale (one octave). Smaller = higher. */
static const unsigned short note[8] = {1400,1247,1112,1049,933,833,742,700};
#define DURCONST 500000u   /* note duration constant: toggles = DURCONST/half */

static void play(unsigned half){
    unsigned toggles = DURCONST / half;
    while(toggles--){ GPIOA_BSRR=PA8_SET; dly(half); GPIOA_BSRR=PA8_CLR; dly(half); }
}

__attribute__((section(".start"), used))
void _start(void){
    FLAG=0x8000;
    fill(0,0,W-1,H-1,BG);
    digit(8,120,60,16,0x07FF);                 /* cyan "8" */
    /* PA8 -> output push-pull 50 MHz (CRH nibble 0) */
    GPIOA_CRH = (GPIOA_CRH & ~0xFu) | 0x3u;
    for(;;){
        for(int i=0;i<8;i++){ FLAG=0x8000u|i; play(note[i]); }      /* up   */
        for(int i=6;i>=1;i--){ FLAG=0x8000u|i; play(note[i]); }     /* down */
        dly(400000);                                                 /* rest */
    }
}
