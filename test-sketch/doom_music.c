/*
 * DM100 — DOOM E1M1 "At Doom's Gate" on the PA8 buzzer  [ATTACH MODE, SRAM]
 * Press OK (PC2) to start/stop the riff (it loops). Buzzer = PA8, passive,
 * bit-banged square wave. Screen shows a green block while playing, red when
 * stopped.
 *
 * Melody: the signature opening riff of E1M1 (first 4 bars), from the MIT-
 * licensed community transcription (sheaivey/Arduino-Music, "At Doom's Gate").
 * Pitches are delay-loop half-periods chosen so the intervals are exact and the
 * tune lands in the buzzer's good range (absolute key depends on the MCU clock,
 * which doesn't change the recognisable melody).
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
#define FLAG REG(0x2000F000UL)
#define PA8_SET 0x0100u
#define PA8_CLR 0x01000000u
#define OK_BIT 2            /* PC2 = OK/Enter */

static void wr_cmd(unsigned v){GPIOC_BSRR=RD;GPIOC_BRR=CS;GPIOC_BRR=RS;GPIOC_BRR=WR;GPIOB_ODR=v;GPIOC_BSRR=WR;GPIOC_BSRR=CS;}
static void wr_dat(unsigned v){GPIOC_BSRR=RD;GPIOC_BRR=CS;GPIOC_BSRR=RS;GPIOC_BRR=WR;GPIOB_ODR=v;GPIOC_BSRR=WR;GPIOC_BSRR=CS;}
static void fillrect(unsigned x0,unsigned y0,unsigned x1,unsigned y1,unsigned c){
    wr_cmd(0x2A);wr_dat(x0>>8);wr_dat(x0&0xFF);wr_dat(x1>>8);wr_dat(x1&0xFF);
    wr_cmd(0x2B);wr_dat(y0>>8);wr_dat(y0&0xFF);wr_dat(y1>>8);wr_dat(y1&0xFF);
    wr_cmd(0x2C);
    unsigned n=(x1-x0+1)*(y1-y0+1); while(n--) wr_dat(c);
}
static void dly(volatile unsigned n){ while(n--) __asm__ volatile(""); }

/* half-period loop counts: K/freq, K=115500 -> intervals exact, range ~700-1410 */
enum { E2=1409, E3=700, D3=786, C3=882, AS2=987, B2=939 };
static const unsigned short mel_half[28] = {
    E2,E2,E3,E2,E2,D3,E2,E2,  C3,E2,E2,AS2,E2,E2,B2,C3,
    E2,E2,E3,E2,E2,D3,E2,E2,  C3,E2,E2,AS2
};
static const unsigned char mel_dur[28] = {   /* eighth notes = 1; final = dotted half */
    1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1,
    1,1,1,1,1,1,1,1, 1,1,1,6
};
#define NOTES 28
#define TIMEC 240000u      /* eighth-note length constant (toggles = TIMEC/half) */

/* play one note, but bail early (return 1) if OK is pressed mid-note */
static int play_note(int i){
    unsigned half=mel_half[i];
    unsigned toggles=(TIMEC/half)*mel_dur[i];
    while(toggles--){
        GPIOA_BSRR=PA8_SET; dly(half);
        GPIOA_BSRR=PA8_CLR; dly(half);
        if(!((GPIOC_IDR>>OK_BIT)&1u)) return 1;   /* OK down -> interrupt */
    }
    dly(24000);   /* short staccato gap */
    return 0;
}

static void indicator(int playing){
    fillrect(110,90,210,150, playing?0x07E0:0xF800);  /* green play / red stop */
}

__attribute__((section(".start"), used))
void _start(void){
    FLAG=0xD000;
    fillrect(0,0,W-1,H-1,0x0008);
    GPIOA_CRH = (GPIOA_CRH & ~0xFu) | 0x3u;  /* PA8 output push-pull */
    GPIOA_BSRR = PA8_CLR;
    int playing=0, idx=0, prev=1;
    indicator(0);
    for(;;){
        int ok=(GPIOC_IDR>>OK_BIT)&1u;
        if(prev && !ok){                     /* falling edge = OK pressed */
            playing^=1; idx=0; indicator(playing); FLAG=0xD000u|playing;
            while(!((GPIOC_IDR>>OK_BIT)&1u)); /* wait release */
            dly(150000); prev=1; continue;
        }
        prev=ok;
        if(playing){
            if(play_note(idx)){              /* interrupted by OK: stop */
                playing=0; indicator(0); FLAG=0xD000;
                while(!((GPIOC_IDR>>OK_BIT)&1u)); dly(150000); prev=1; continue;
            }
            if(++idx>=NOTES) idx=0;          /* loop the riff */
        } else dly(40000);
    }
}
