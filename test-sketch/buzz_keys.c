/*
 * DM100 — buzz on keypress  [ATTACH MODE, SRAM]
 * Buzzer = PA8 (passive, pitch-controllable). Each keypad button plays its own
 * note while held; silent when released. Shows the pressed pin's GPIO-C bit.
 * Proves the buzzer works on demand and that the keypad can drive sound.
 */
#define REG(a) (*(volatile unsigned long *)(a))
#define GPIOB_ODR  REG(0x40010C0CUL)
#define GPIOC_IDR  REG(0x40011008UL)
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
#define BTNS REG(0x2000F004UL)
#define PA8_SET 0x0100u
#define PA8_CLR 0x01000000u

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
static void show(int n){
    fill(40,55,280,185,BG);
    if(n<0){ fill(130,115,190,125,0x7BEF); return; }
    const unsigned s=16;
    if(n<10) digit(n,120,60,s,0x07E0);
    else { digit(n/10,70,60,s,0x07E0); digit(n%10,175,60,s,0x07E0); }
}
static void dly(volatile unsigned n){ while(n--) __asm__ volatile(""); }

static const int bl[8]={1,2,3,4,11,12,13,14};
static const unsigned short note[8]={1400,1247,1112,1049,933,833,742,700};
#define BURST 110000u   /* per-poll tone burst; held key = continuous */

__attribute__((section(".start"), used))
void _start(void){
    FLAG=0x9000;
    fill(0,0,W-1,H-1,BG);
    show(-1);
    GPIOA_CRH = (GPIOA_CRH & ~0xFu) | 0x3u;   /* PA8 output push-pull */
    GPIOA_BSRR = PA8_CLR;
    int last=-2;
    for(;;){
        unsigned idr=GPIOC_IDR; BTNS=idr;
        int idx=-1;
        for(int i=0;i<8;i++) if(!((idr>>bl[i])&1u)){ idx=i; break; }
        if(idx!=last){ last=idx; show(idx<0?-1:bl[idx]); FLAG=0x9000u|(idx<0?0xff:(unsigned)bl[idx]); }
        if(idx>=0){
            unsigned half=note[idx], t=BURST/half;
            while(t--){ GPIOA_BSRR=PA8_SET; dly(half); GPIOA_BSRR=PA8_CLR; dly(half); }
        }
    }
}
