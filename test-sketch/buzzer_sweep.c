/*
 * DM100 — buzzer pin finder  [ATTACH MODE, SRAM]
 * The buzzer can only be on a free GPIOA pin (PA0-3, PA8-10, PA15); stock fw
 * leaves them all floating ("Not implemented yet"). This sweeps each candidate:
 * shows its number on the LCD, configures it as output, drives a ~square wave
 * for ~1 s, then restores it to input. Watch the screen + listen: the number
 * showing when you hear a buzz is the pin (PAx).
 *
 * Safe: only touches known-free GPIOA pins (never PA4-7 flash SPI, never
 * PA11-14 USB/SWD). Attach mode, SRAM only, no flash writes. Power-cycle to
 * restore stock.
 */
#define REG(a) (*(volatile unsigned long *)(a))
#define GPIOB_ODR  REG(0x40010C0CUL)
#define GPIOC_BSRR REG(0x40011010UL)
#define GPIOC_BRR  REG(0x40011014UL)
#define GPIOA_CRL  REG(0x40010800UL)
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
static void show(int n,unsigned colr){
    fill(40,55,280,185,BG);
    const unsigned s=16;
    if(n<10) digit(n,120,60,s,colr);
    else { digit(n/10,70,60,s,colr); digit(n%10,175,60,s,colr); }
}
static void dly(volatile unsigned n){ while(n--) __asm__ volatile(""); }

static void pin_mode(int p,unsigned nib){
    if(p<8){unsigned sh=p*4; GPIOA_CRL=(GPIOA_CRL&~(0xFu<<sh))|(nib<<sh);}
    else   {unsigned sh=(p-8)*4; GPIOA_CRH=(GPIOA_CRH&~(0xFu<<sh))|(nib<<sh);}
}
static void buzz(int p,unsigned toggles,unsigned half){
    unsigned setm=1u<<p, clrm=1u<<(p+16);
    for(unsigned i=0;i<toggles;i++){GPIOA_BSRR=setm; dly(half); GPIOA_BSRR=clrm; dly(half);}
}

__attribute__((section(".start"), used))
void _start(void){
    FLAG=0xBA00;
    fill(0,0,W-1,H-1,BG);
    static const int cand[8]={0,1,2,3,8,9,10,15};
    /* ~square wave: half-period delay 'half', 'toggles' pairs ~= 1 s.
       Frequency is approximate (clock unknown) but easily audible either way. */
    const unsigned half=1200, toggles=1800;
    for(;;){
        for(int i=0;i<8;i++){
            int p=cand[i];
            show(p,0xFFE0);                 /* yellow number = about to drive PAp */
            FLAG=0xBA00u|(unsigned)p;
            pin_mode(p,0x3u);               /* output push-pull 50 MHz */
            buzz(p,toggles,half);
            pin_mode(p,0x4u);               /* restore floating input */
            show(p,0x4208);                 /* dim number = done */
            dly(600000);                    /* gap between pins */
        }
        show(0,BG); dly(1500000);           /* longer gap, then repeat sweep */
    }
}
