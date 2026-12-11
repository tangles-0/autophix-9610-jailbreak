/* Show the JAILBROKEN splash on the DM100 LCD (SRAM, attach-mode) — for a photo.
 * Reuses the proven standalone bring-up (clock, GPIO+JTAG-off, ST7789 init), then
 * blits a 160x120 RGB565 image 2x-scaled to the 320x240 panel. Static (no loop work)
 * so the picture holds still. SRAM only; power-cycle restores stock. */
#include "jail_img.h"
#define REG(a) (*(volatile unsigned long *)(a))
#define RCC_CR      REG(0x40021000UL)
#define RCC_CFGR    REG(0x40021004UL)
#define RCC_APB2ENR REG(0x40021018UL)
#define FLASH_ACR   REG(0x40022000UL)
#define AFIO_MAPR   REG(0x40010004UL)
#define GPIOB_CRL   REG(0x40010C00UL)
#define GPIOB_CRH   REG(0x40010C04UL)
#define GPIOB_ODR   REG(0x40010C0CUL)
#define GPIOC_CRL   REG(0x40011000UL)
#define GPIOC_CRH   REG(0x40011004UL)
#define GPIOC_BSRR  REG(0x40011010UL)
#define GPIOC_BRR   REG(0x40011014UL)
#define RS  0x20u   /* PC5 */
#define WR  0x40u   /* PC6 */
#define CS  0x80u   /* PC7 */
#define RD  0x100u  /* PC8 */
#define BL  0x200u  /* PC9  backlight */
#define RST 0x400u  /* PC10 reset */
#define FLAG REG(0x2000F000UL)

#define STK_CTRL REG(0xE000E010UL)
#define STK_LOAD REG(0xE000E014UL)
#define STK_VAL  REG(0xE000E018UL)
static void dwt_init(void){ STK_CTRL=0; STK_LOAD=71999u; STK_VAL=0; STK_CTRL=5u; }
static void delay_ms(unsigned ms){ (void)STK_CTRL; while(ms--){ while(!(STK_CTRL&(1u<<16))){} } }

static void clock_init(void){
    RCC_CR |= (1u<<16);
    unsigned to=0x100000; while(!(RCC_CR&(1u<<17)) && --to){}
    if(RCC_CR&(1u<<17)){
        FLASH_ACR = 0x32u;
        RCC_CFGR = (RCC_CFGR & ~0x003F0000u) | (1u<<16) | (4u<<18) | (4u<<8);
        RCC_CR |= (1u<<24);
        to=0x100000; while(!(RCC_CR&(1u<<25)) && --to){}
        RCC_CFGR = (RCC_CFGR & ~3u) | 2u;
        to=0x100000; while(((RCC_CFGR>>2)&3u)!=2u && --to){}
    }
}
static void gpio_init(void){
    RCC_APB2ENR |= 0x1Du;
    AFIO_MAPR = (AFIO_MAPR & ~(7u<<24)) | (2u<<24);   /* JTAG off (frees PB3/PB4), SWD kept */
    GPIOB_CRL=0x33333333u; GPIOB_CRH=0x33333333u;
    GPIOC_CRL=0x33344444u; GPIOC_CRH=0x44444223u;
}
static void wr_cmd(unsigned v){GPIOC_BSRR=RD;GPIOC_BRR=CS;GPIOC_BRR=RS;GPIOC_BRR=WR;GPIOB_ODR=v;GPIOC_BSRR=WR;GPIOC_BSRR=CS;}
static void wr_dat(unsigned v){GPIOC_BSRR=RD;GPIOC_BRR=CS;GPIOC_BSRR=RS;GPIOC_BRR=WR;GPIOB_ODR=v;GPIOC_BSRR=WR;GPIOC_BSRR=CS;}

static void run_init(const unsigned char *p, unsigned len){
    unsigned i=0; while(i<len){ unsigned cmd=p[i++], n=p[i++]; wr_cmd(cmd); while(n--) wr_dat(p[i++]); }
}
static const unsigned char init_st7789[]={   /* ID 0x8552 (Tim's panel) */
 0x36,1,0xA0, 0x3A,1,0x65, 0xB2,5,0x0C,0x0C,0x00,0x33,0x33, 0xB7,1,0x35,
 0xBB,1,0x2B, 0xC0,1,0x2C, 0xC2,1,0x01, 0xC3,1,0x11, 0xC4,1,0x20, 0xC6,1,0x0F,
 0xD0,2,0xA4,0xA1,
 0xE0,14,0xD0,0x00,0x05,0x0E,0x15,0x0D,0x37,0x43,0x47,0x09,0x15,0x12,0x16,0x19,
 0xE1,14,0xD0,0x00,0x05,0x0D,0x0C,0x06,0x2D,0x44,0x40,0x0E,0x1C,0x18,0x16,0x19
};
static void lcd_init(void){
    GPIOC_BSRR = CS|RD;
    GPIOC_BRR  = RST; delay_ms(20);
    GPIOC_BSRR = RST; delay_ms(150);
    wr_cmd(0x11);     delay_ms(120);
    run_init(init_st7789, sizeof init_st7789);
    wr_cmd(0x29);     delay_ms(20);
    GPIOC_BSRR = BL;
}
static void window(unsigned x0,unsigned y0,unsigned x1,unsigned y1){
    wr_cmd(0x2A);wr_dat(x0>>8);wr_dat(x0&0xFF);wr_dat(x1>>8);wr_dat(x1&0xFF);
    wr_cmd(0x2B);wr_dat(y0>>8);wr_dat(y0&0xFF);wr_dat(y1>>8);wr_dat(y1&0xFF);
    wr_cmd(0x2C);
}
static void draw_image(void){
    window(0,0,319,239);
    for(unsigned y=0;y<IMG_H;y++){
        const unsigned short *row=&jail_img[y*IMG_W];
        for(unsigned rep=0;rep<2;rep++)                 /* each source row drawn twice (2x V) */
            for(unsigned x=0;x<IMG_W;x++){ unsigned c=row[x]; wr_dat(c); wr_dat(c); }  /* 2x H */
    }
}

__attribute__((section(".start"), used))
void _start(void){
    FLAG=0xD000;
    clock_init(); dwt_init(); gpio_init(); FLAG=0xD001;
    lcd_init();   FLAG=0xD002;
    draw_image(); FLAG=0xD005;
    for(;;){}
}
