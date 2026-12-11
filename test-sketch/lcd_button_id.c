/*
 * DM100 — on-screen button identifier  [ATTACH MODE, SRAM]
 * Shows the GPIO-C bit number of whatever keypad button is held, big and white,
 * so the physical button can be matched to its pin. Idle = a grey dash.
 * Same bus map / primitives as lcd_buttons_test.c (ILI9341 16-bit parallel).
 */
#define REG(a) (*(volatile unsigned long *)(a))
#define GPIOB_ODR  REG(0x40010C0CUL)
#define GPIOC_IDR  REG(0x40011008UL)
#define GPIOC_BSRR REG(0x40011010UL)
#define GPIOC_BRR  REG(0x40011014UL)
#define RS 0x20u
#define WR 0x40u
#define CS 0x80u
#define RD 0x100u
#define W 320u
#define H 240u
#define BG 0x0008u      /* near-black */
#define FLAG REG(0x2000F000UL)
#define BTNS REG(0x2000F004UL)

static void wr_cmd(unsigned v){GPIOC_BSRR=RD;GPIOC_BRR=CS;GPIOC_BRR=RS;GPIOC_BRR=WR;GPIOB_ODR=v;GPIOC_BSRR=WR;GPIOC_BSRR=CS;}
static void wr_dat(unsigned v){GPIOC_BSRR=RD;GPIOC_BRR=CS;GPIOC_BSRR=RS;GPIOC_BRR=WR;GPIOB_ODR=v;GPIOC_BSRR=WR;GPIOC_BSRR=CS;}

static void window(unsigned x0,unsigned y0,unsigned x1,unsigned y1){
    wr_cmd(0x2A);wr_dat(x0>>8);wr_dat(x0&0xFF);wr_dat(x1>>8);wr_dat(x1&0xFF);
    wr_cmd(0x2B);wr_dat(y0>>8);wr_dat(y0&0xFF);wr_dat(y1>>8);wr_dat(y1&0xFF);
    wr_cmd(0x2C);
}
static void fill(unsigned x0,unsigned y0,unsigned x1,unsigned y1,unsigned c){
    window(x0,y0,x1,y1);
    unsigned n=(x1-x0+1)*(y1-y0+1);
    while(n--) wr_dat(c);
}

/* 5x7 column-major digit font, 0-9 */
static const unsigned char font[10][5] = {
 {0x3E,0x51,0x49,0x45,0x3E},{0x00,0x42,0x7F,0x40,0x00},{0x42,0x61,0x51,0x49,0x46},
 {0x21,0x41,0x45,0x4B,0x31},{0x18,0x14,0x12,0x7F,0x10},{0x27,0x45,0x45,0x45,0x39},
 {0x3C,0x4A,0x49,0x49,0x30},{0x01,0x71,0x09,0x05,0x03},{0x36,0x49,0x49,0x49,0x36},
 {0x06,0x49,0x49,0x29,0x1E}};

static void digit(int d,unsigned x,unsigned y,unsigned s,unsigned fg){
    for(unsigned col=0;col<5;col++){
        unsigned bits=font[d][col];
        for(unsigned row=0;row<7;row++)
            if((bits>>row)&1) fill(x+col*s,y+row*s,x+col*s+s-1,y+row*s+s-1,fg);
    }
}

__attribute__((section(".start"), used))
void _start(void){
    FLAG=0xC000;
    fill(0,0,W-1,H-1,BG);
    static const int bl[8]={1,2,3,4,11,12,13,14};
    int last=-2;
    const unsigned s=16;          /* digit scale: 5*16=80 wide, 7*16=112 tall */
    for(;;){
        unsigned idr=GPIOC_IDR; BTNS=idr;
        int bit=-1;
        for(int i=0;i<8;i++) if(!((idr>>bl[i])&1u)){ bit=bl[i]; break; }
        if(bit!=last){
            last=bit;
            fill(40,55,280,185,BG);           /* clear number area */
            if(bit<0){
                fill(130,115,190,125,0x7BEF); /* grey dash = idle */
            }else if(bit<10){
                digit(bit,120,60,s,0xFFFF);
            }else{
                digit(bit/10, 70,60,s,0xFFFF);
                digit(bit%10,175,60,s,0xFFFF);
            }
            FLAG=0xC000u|(unsigned)(bit&0xff);
        }
    }
}
