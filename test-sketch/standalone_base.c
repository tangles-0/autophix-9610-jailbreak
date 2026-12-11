/*
 * DM100 — STANDALONE firmware base  [SRAM, COLD-BOOT self-init]
 * ------------------------------------------------------------------
 * Brings up the board with zero help from the stock firmware:
 *   - Clock: HSE x6 PLL -> 72 MHz (matches stock RCC_CFGR=0x0011040A), HSI fallback.
 *   - GPIO: LCD data bus (GPIOB), LCD control + keypad (GPIOC), buzzer (PA8).
 *   - LCD: resets the panel, AUTO-DETECTS the controller by reading its ID, and
 *     runs the matching init table — exactly as the stock firmware does. The three
 *     init sequences + bring-up order were extracted from the decrypted vendor app
 *     by Unicorn emulation of lcd_init() (tools/emu_call_lcdinit.py), so they are
 *     byte-for-byte what the vendor sends, not guesses.
 *   - Buzzer: 3-note boot chime (audible proof of standalone bring-up).
 *   - Loop: OK (PC2) toggles the DOOM E1M1 riff; other keys play tones.
 *
 * Control pins (from the vendor bring-up, 0x08034a6a): PC5=RS PC6=WR PC7=CS
 * PC8=RD  PC10=RST (reset, pulse low)  PC9=BL (backlight, on at the end).
 * Detected controller ID is stored at 0x2000F100 (raw bytes at 0x2000F104).
 *
 * Test: `reset halt` -> load to SRAM 0x20002000 -> set SP/PC -> resume.
 * SRAM only, no flash writes. Power-cycle to restore stock firmware.
 */
#define REG(a) (*(volatile unsigned long *)(a))
/* RCC / FLASH */
#define RCC_CR      REG(0x40021000UL)
#define RCC_CFGR    REG(0x40021004UL)
#define RCC_APB2ENR REG(0x40021018UL)
#define FLASH_ACR   REG(0x40022000UL)
/* GPIO */
#define AFIO_MAPR   REG(0x40010004UL)
#define GPIOA_CRH   REG(0x40010804UL)
#define GPIOA_BSRR  REG(0x40010810UL)
#define GPIOB_CRL   REG(0x40010C00UL)
#define GPIOB_CRH   REG(0x40010C04UL)
#define GPIOB_ODR   REG(0x40010C0CUL)
#define GPIOB_IDR   REG(0x40010C08UL)
#define GPIOC_CRL   REG(0x40011000UL)
#define GPIOC_CRH   REG(0x40011004UL)
#define GPIOC_IDR   REG(0x40011008UL)
#define GPIOC_BSRR  REG(0x40011010UL)
#define GPIOC_BRR   REG(0x40011014UL)
/* LCD control bits on GPIOC  (CORRECTED: PC10=RST, PC9=BL) */
#define RS  0x20u   /* PC5 */
#define WR  0x40u   /* PC6 */
#define CS  0x80u   /* PC7 */
#define RD  0x100u  /* PC8 */
#define BL  0x200u  /* PC9  backlight */
#define RST 0x400u  /* PC10 reset */
#define PA8_SET 0x0100u
#define PA8_CLR 0x01000000u
#define OK_BIT 2
#define W 320u
#define H 240u
#define FLAG REG(0x2000F000UL)
#define IDREG REG(0x2000F100UL)        /* detected 16-bit controller ID */
#define IDRAW REG(0x2000F104UL)        /* raw 4 read bytes, packed */

static void dly(volatile unsigned n){ while(n--) __asm__ volatile(""); }

/* SysTick -> exact real-time delays (core clock 72 MHz) */
#define STK_CTRL REG(0xE000E010UL)
#define STK_LOAD REG(0xE000E014UL)
#define STK_VAL  REG(0xE000E018UL)
static void dwt_init(void){ STK_CTRL=0; STK_LOAD=71999u; STK_VAL=0; STK_CTRL=5u; }
static void delay_ms(unsigned ms){ (void)STK_CTRL; while(ms--){ while(!(STK_CTRL&(1u<<16))){} } }

static void clock_init(void){
    RCC_CR |= (1u<<16);                              /* HSEON */
    unsigned to=0x100000; while(!(RCC_CR&(1u<<17)) && --to){}
    if(RCC_CR&(1u<<17)){
        FLASH_ACR = 0x32u;
        RCC_CFGR = (RCC_CFGR & ~0x003F0000u)
                 | (1u<<16) | (4u<<18) | (4u<<8);     /* PLLSRC=HSE, x6, APB1 /2 */
        RCC_CR |= (1u<<24);
        to=0x100000; while(!(RCC_CR&(1u<<25)) && --to){}
        RCC_CFGR = (RCC_CFGR & ~3u) | 2u;            /* SW=PLL */
        to=0x100000; while(((RCC_CFGR>>2)&3u)!=2u && --to){}
    }
}

static void gpio_init(void){
    RCC_APB2ENR |= 0x1Du;          /* AFIO + IOPA + IOPB + IOPC */
    AFIO_MAPR = (AFIO_MAPR & ~(7u<<24)) | (2u<<24);    /* SWJ_CFG=010: JTAG off, SWD kept -> frees PB3/PB4 as GPIO */
    GPIOB_CRL=0x33333333u; GPIOB_CRH=0x33333333u;      /* PB0-15 output PP 50MHz (data bus) */
    GPIOC_CRL=0x33344444u; GPIOC_CRH=0x44444223u;      /* PC5-10 out, PC0-4/11-15 in */
    GPIOA_CRH = (GPIOA_CRH & ~0xFu) | 0x3u;            /* PA8 output PP (buzzer) */
    GPIOA_BSRR = PA8_CLR;
}

/* ---- parallel LCD bus ---- */
static void wr_cmd(unsigned v){GPIOC_BSRR=RD;GPIOC_BRR=CS;GPIOC_BRR=RS;GPIOC_BRR=WR;GPIOB_ODR=v;GPIOC_BSRR=WR;GPIOC_BSRR=CS;}
static void wr_dat(unsigned v){GPIOC_BSRR=RD;GPIOC_BRR=CS;GPIOC_BSRR=RS;GPIOC_BRR=WR;GPIOB_ODR=v;GPIOC_BSRR=WR;GPIOC_BSRR=CS;}

/* read one bus byte (CS already low, RS high, PB configured as input) */
static unsigned rd_byte(void){
    unsigned v; GPIOC_BRR=RD; dly(40); v=GPIOB_IDR; GPIOC_BSRR=RD; dly(10); return v&0xFFu;
}
/* RDDID (0x04): id = (3rd<<8)|4th, matching vendor readID @0x80343c8 */
static unsigned read_id(void){
    unsigned b1,b2,b3,b4;
    wr_cmd(0x04);
    GPIOB_CRL=0x44444444u; GPIOB_CRH=0x44444444u;      /* PB input */
    GPIOC_BRR=CS; GPIOC_BSRR=RS;                        /* CS low, RS high */
    b1=rd_byte(); b2=rd_byte(); b3=rd_byte(); b4=rd_byte();
    GPIOC_BSRR=CS;
    GPIOB_CRL=0x33333333u; GPIOB_CRH=0x33333333u;      /* PB output again */
    IDRAW = (b1<<24)|(b2<<16)|(b3<<8)|b4;
    return ((b3<<8)|b4)&0xFFFFu;
}

/* run a {cmd, nargs, args...} table */
static void run_init(const unsigned char *p, unsigned len){
    unsigned i=0;
    while(i<len){ unsigned cmd=p[i++], n=p[i++]; wr_cmd(cmd); while(n--) wr_dat(p[i++]); }
}

/* --- captured init tables (Unicorn emu of vendor lcd_init variants) --- */
static const unsigned char init_ili9341[]={   /* default fallback */
 0xCF,3,0x00,0xC1,0x30, 0xED,4,0x64,0x03,0x12,0x81, 0xE8,3,0x85,0x10,0x78,
 0xCB,5,0x39,0x2C,0x00,0x34,0x02, 0xF7,1,0x20, 0xEA,2,0x00,0x00,
 0xB4,2,0x00,0x00, 0xB1,2,0x00,0x13, 0xB6,2,0x0A,0xC2, 0xC0,1,0x21,
 0xC1,1,0x13, 0xC5,2,0x30,0x4C, 0xC7,1,0xAD, 0x36,1,0x68, 0xF6,2,0x01,0x30,
 0xF2,1,0x00, 0x26,1,0x01, 0x3A,1,0x55,
 0xE0,15,0x0F,0x1E,0x1C,0x0A,0x0E,0x09,0x47,0xB7,0x39,0x0B,0x14,0x05,0x0C,0x07,0x00,
 0xE1,15,0x00,0x21,0x23,0x05,0x11,0x06,0x38,0x48,0x47,0x04,0x0B,0x0A,0x33,0x37,0x0F,
 0x2A,4,0x00,0x00,0x00,0xEF, 0x2B,4,0x00,0x00,0x01,0x3F, 0x2C,0
};
static const unsigned char init_st7789[]={    /* ID 0x8552 */
 0x36,1,0xA0, 0x3A,1,0x65, 0xB2,5,0x0C,0x0C,0x00,0x33,0x33, 0xB7,1,0x35,
 0xBB,1,0x2B, 0xC0,1,0x2C, 0xC2,1,0x01, 0xC3,1,0x11, 0xC4,1,0x20, 0xC6,1,0x0F,
 0xD0,2,0xA4,0xA1,
 0xE0,14,0xD0,0x00,0x05,0x0E,0x15,0x0D,0x37,0x43,0x47,0x09,0x15,0x12,0x16,0x19,
 0xE1,14,0xD0,0x00,0x05,0x0D,0x0C,0x06,0x2D,0x44,0x40,0x0E,0x1C,0x18,0x16,0x19
};
static const unsigned char init_gc9307[]={    /* ID 0x9307 */
 0xFE,0, 0xEF,0, 0x36,1,0xE8, 0x3A,1,0x65, 0x21,0, 0x86,1,0x98, 0x89,1,0x03,
 0x8B,1,0x84, 0x8D,1,0x33, 0x8E,1,0x0F, 0xE8,2,0x12,0x00, 0xFF,1,0x62,
 0x99,1,0x3E, 0x9D,1,0x4B, 0x98,1,0x3E, 0x9C,1,0x4B, 0xC3,1,0x30, 0xC4,1,0x0B,
 0xC9,1,0x00,
 0xF0,6,0x88,0x00,0x1F,0x16,0x0B,0x3B, 0xF1,6,0x4F,0xB7,0x97,0x25,0x29,0xBF,
 0xF2,6,0x4B,0x00,0x00,0x19,0x0D,0x39, 0xF3,6,0x4A,0xF5,0xB4,0x1D,0x21,0xCF,
 0x35,1,0x00, 0x44,2,0x00,0x0A, 0x11,0
};

static void lcd_init(void){
    GPIOC_BSRR = CS|RD;                 /* idle: CS high, RD high */
    GPIOC_BRR  = RST; delay_ms(20);     /* PC10 reset: low 20ms */
    GPIOC_BSRR = RST; delay_ms(150);    /* high 150ms */
    wr_cmd(0x11);     delay_ms(120);    /* sleep out, wait */
    unsigned id = read_id(); IDREG = id;
    if(id==0x8552)      run_init(init_st7789, sizeof init_st7789);
    else if(id==0x9307) run_init(init_gc9307, sizeof init_gc9307);
    else                run_init(init_ili9341, sizeof init_ili9341);
    wr_cmd(0x29);     delay_ms(20);     /* display on */
    GPIOC_BSRR = BL;                    /* backlight on (PC9) */
}

static void window(unsigned x0,unsigned y0,unsigned x1,unsigned y1){
    wr_cmd(0x2A);wr_dat(x0>>8);wr_dat(x0&0xFF);wr_dat(x1>>8);wr_dat(x1&0xFF);
    wr_cmd(0x2B);wr_dat(y0>>8);wr_dat(y0&0xFF);wr_dat(y1>>8);wr_dat(y1&0xFF);
    wr_cmd(0x2C);
}
static void bars(void){
    static const unsigned short c[8]={0xF800,0x07E0,0x001F,0xFFE0,0xF81F,0x07FF,0xFFFF,0x0000};
    window(0,0,W-1,H-1);
    for(unsigned y=0;y<H;y++) for(unsigned x=0;x<W;x++) wr_dat(c[x/40]);
}

/* ---- buzzer ---- */
static void tone(unsigned half,unsigned toggles){
    while(toggles--){ GPIOA_BSRR=PA8_SET; dly(half); GPIOA_BSRR=PA8_CLR; dly(half); }
}
#define TIMEC 240000u
enum { E2=1409, E3=700, D3=786, C3=882, AS2=987, B2=939 };
static const unsigned short mel[28]={E2,E2,E3,E2,E2,D3,E2,E2,C3,E2,E2,AS2,E2,E2,B2,C3,E2,E2,E3,E2,E2,D3,E2,E2,C3,E2,E2,AS2};
static const unsigned char meld[28]={1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,6};

static const int bl_pin[8]={1,2,3,4,11,12,13,14};
static const unsigned short keynote[8]={1400,1247,1112,1049,933,833,742,700};

__attribute__((section(".start"), used))
void _start(void){
    FLAG=0xE000;
    clock_init();  FLAG=0xE001;
    dwt_init();
    gpio_init();   FLAG=0xE002;
    tone(1200,500); dly(60000); tone(950,600); dly(60000); tone(700,800);
    FLAG=0xE003;
    lcd_init();    FLAG=0xE004;
    bars();        FLAG=0xE005;

    int playing=0, idx=0, prev=1;
    for(;;){
        int ok=(GPIOC_IDR>>OK_BIT)&1u;
        if(prev && !ok){ playing^=1; idx=0; FLAG=0xE010|playing;
            while(!((GPIOC_IDR>>OK_BIT)&1u)){} dly(150000); prev=1; continue; }
        prev=ok;
        if(playing){
            unsigned half=mel[idx]; tone(half,(TIMEC/half)*meld[idx]); dly(24000);
            if(++idx>=28) idx=0;
        } else {
            int k=-1;
            for(int i=0;i<8;i++) if(!((GPIOC_IDR>>bl_pin[i])&1u)){k=i;break;}
            if(k>=0) tone(keynote[k],110000u/keynote[k]);
            else dly(40000);
        }
    }
}
