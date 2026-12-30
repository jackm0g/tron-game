// Game Sound (sound.c)
// Makes all three sounds on one piezo: the countdown beep and victory song with TIM3 PWM
// on PA6, and the crash noise on PA8, where TIM1 outputs random LFSR bits at 8 kHz.
// The noise samples are fed by the CPU in an interrupt (NOISE_USE_DMA 0) or by DMA (1).
// Only one sound plays at a time; the idle pin is set to analog so it doesn't load the other.

#include <stdint.h>
#include "platform.h"
#include "sound.h"

#define NOISE_USE_DMA 0 // 0 = CPU feeds the noise samples, 1 = DMA feeds them

#define RCC_IOPENR (*(volatile unsigned int *)0x40021034)
#define RCC_AHBENR (*(volatile unsigned int *)0x40021038)
#define RCC_APBENR1 (*(volatile unsigned int *)0x4002103C)
#define RCC_APBENR2 (*(volatile unsigned int *)0x40021040)
#define RCC_IOPENR_GPIOAEN (1u << 0)
#define RCC_AHBENR_DMA1EN (1u << 0) // DMA1 and DMAMUX clock
#define RCC_APBENR1_TIM3EN (1u << 1)
#define RCC_APBENR2_TIM1EN (1u << 11)

#define GPIOA_MODER (*(volatile unsigned int *)0x50000000)
#define GPIOA_AFRL (*(volatile unsigned int *)0x50000020)
#define GPIOA_AFRH (*(volatile unsigned int *)0x50000024)

#define TIM3_CR1 (*(volatile unsigned int *)0x40000400)
#define TIM3_EGR (*(volatile unsigned int *)0x40000414)
#define TIM3_CCMR1 (*(volatile unsigned int *)0x40000418)
#define TIM3_CCER (*(volatile unsigned int *)0x40000420)
#define TIM3_PSC (*(volatile unsigned int *)0x40000428)
#define TIM3_ARR (*(volatile unsigned int *)0x4000042C)
#define TIM3_CCR1 (*(volatile unsigned int *)0x40000434)

#define TIM1_CR1 (*(volatile unsigned int *)0x40012C00)
#define TIM1_DIER (*(volatile unsigned int *)0x40012C0C)
#define TIM1_SR (*(volatile unsigned int *)0x40012C10)
#define TIM1_EGR (*(volatile unsigned int *)0x40012C14)
#define TIM1_CCMR1 (*(volatile unsigned int *)0x40012C18)
#define TIM1_CCER (*(volatile unsigned int *)0x40012C20)
#define TIM1_CNT (*(volatile unsigned int *)0x40012C24)
#define TIM1_PSC (*(volatile unsigned int *)0x40012C28)
#define TIM1_ARR (*(volatile unsigned int *)0x40012C2C)
#define TIM1_CCR1 (*(volatile unsigned int *)0x40012C34)
#define TIM1_BDTR (*(volatile unsigned int *)0x40012C44)
#define TIM1_CCR1_ADDR 0x40012C34u

#define TIM_CR1_CEN (1u << 0) // counter on
#define TIM_CR1_ARPE (1u << 7) // new ARR waits for the end of a cycle (no clicks)
#define TIM_EGR_UG (1u << 0) // loads PSC and ARR now
#define TIM_CCMR1_PWM1 (6u << 4) // PWM mode 1: high while CNT < CCR1
#define TIM_CCMR1_OC1PE (1u << 3) // CCR1 preload
#define TIM_CCER_CC1E (1u << 0) // channel 1 output on
#define TIM_DIER_UIE (1u << 0) // update interrupt
#define TIM_DIER_UDE (1u << 8) // update DMA request
#define TIM_SR_UIF (1u << 0)
#define TIM1_BDTR_MOE (1u << 15) // TIM1 outputs stay off until MOE is set

#define DMA1_ISR (*(volatile unsigned int *)0x40020000)
#define DMA1_IFCR (*(volatile unsigned int *)0x40020004)
#define DMA1_CCR2 (*(volatile unsigned int *)0x4002001C)
#define DMA1_CNDTR2 (*(volatile unsigned int *)0x40020020)
#define DMA1_CPAR2 (*(volatile unsigned int *)0x40020024)
#define DMA1_CMAR2 (*(volatile unsigned int *)0x40020028)
#define DMAMUX1_C1CR (*(volatile unsigned int *)0x40020804) // DMAMUX channel 1 feeds DMA1 channel 2
#define DMAREQ_TIM1_UP 25u
#define DMA_CCR_EN (1u << 0)
#define DMA_CCR_TCIE (1u << 1) // interrupt at the end of the buffer
#define DMA_CCR_HTIE (1u << 2) // interrupt halfway through the buffer
#define DMA_CCR_DIR (1u << 4) // memory to peripheral
#define DMA_CCR_CIRC (1u << 5) // loop back to the start
#define DMA_CCR_MINC (1u << 7) // step through memory
#define DMA_CCR_PSIZE16 (1u << 8) // 16-bit peripheral writes
#define DMA_CCR_MSIZE16 (1u << 10) // 16-bit memory reads
#define DMA_ISR_CH2_ALL (0xFu << 4)
#define DMA_ISR_TCIF2 (1u << 5)
#define DMA_ISR_HTIF2 (1u << 6)

#define NVIC_ISER (*(volatile unsigned int *)0xE000E100)
#define DMA1_CH2_3_IRQN 10
#define TIM1_UP_IRQN 13

#define IRQ_OFF() __asm volatile ("cpsid i" ::: "memory") // disable interrupts
#define IRQ_ON() __asm volatile ("cpsie i" ::: "memory") // enable interrupts

static void pa6Timer(void) // PA6 to TIM3_CH1 output (AF1)
{
    GPIOA_AFRL = (GPIOA_AFRL & ~(0xFu << (6 * 4))) | (1u << (6 * 4));
    GPIOA_MODER = (GPIOA_MODER & ~(3u << (6 * 2))) | (2u << (6 * 2));
}

static void pa6Off(void) // PA6 to analog (high impedance)
{
    GPIOA_MODER |= (3u << (6 * 2));
}

static void pa8Timer(void) // PA8 to TIM1_CH1 output (AF2)
{
    GPIOA_AFRH = (GPIOA_AFRH & ~(0xFu << (0 * 4))) | (2u << (0 * 4));
    GPIOA_MODER = (GPIOA_MODER & ~(3u << (8 * 2))) | (2u << (8 * 2));
}

static void pa8Off(void) // PA8 to analog (high impedance)
{
    GPIOA_MODER |= (3u << (8 * 2));
}

#define REST 0u
#define C5 1910u // ARR values: TIM3 counts at 1 MHz, so ARR = 1,000,000 / f - 1
#define E5 1516u
#define G5 1275u
#define A5 1135u
#define C6 955u
#define NOTE_GAP_MS 20 // silence at the end of each note so repeated notes sound separate

typedef struct {
    uint16_t arr; // pitch (REST = silence)
    uint16_t ms; // length
} Note;

static const Note BEEP[] = { { A5, 100 } };

static const Note VICTORY[] = { // original 10-note fanfare plus 2 rests
    { C5, 150 }, { E5, 150 }, { G5, 150 }, { C6, 150 }, { REST, 150 },
    { G5, 150 }, { C6, 150 }, { REST, 150 },
    { E5, 150 }, { G5, 150 }, { C6, 150 }, { C6, 600 },
};

static const Note *volatile seq = 0; // what TIM3 is playing (0 = nothing)
static volatile uint8_t seqLen, seqPos;
static volatile uint16_t noteLeft; // ms left in the current note

static void tim3Play(uint16_t arr) // sets TIM3 to a note, or silence for REST
{
    if (arr == REST)
    {
        TIM3_CCR1 = 0; // keeps the output low
    }
    else
    {
        TIM3_ARR = arr;
        TIM3_CCR1 = (arr + 1u) / 2u; // 50% duty
    }
}

static void seqStop(void) // stops the beep or song
{
    seq = 0;
    TIM3_CCR1 = 0;
    pa6Off();
}

#define NOISE_MS 500
#define NOISE_HIGH 2000u // CCR1 above ARR (1999) holds the output high for a whole period
#define NOISE_LEN 512

static uint16_t lfsr = 0xACE1u; // any nonzero seed
static volatile uint16_t noiseLeft = 0; // ms of noise left (0 = off)

static uint16_t nextSample(void) // steps the 16-bit Galois LFSR (taps 0xB400), returns 0 or NOISE_HIGH
{
    unsigned int lsb = lfsr & 1u;
    lfsr >>= 1;
    if (lsb) { lfsr ^= 0xB400u; }
    return (lfsr & 1u) ? NOISE_HIGH : 0u;
}

#if NOISE_USE_DMA
static uint16_t noiseBuf[NOISE_LEN]; // played on a loop by DMA

static void fillNoise(int start, int count) // fills part of the buffer with new samples
{
    for (int i = 0; i < count; i++) { noiseBuf[start + i] = nextSample(); }
}

void DMA1_Channel2_3_IRQHandler(void) // refills the half of the buffer DMA just finished
{
    unsigned int isr = DMA1_ISR;
    if (isr & DMA_ISR_HTIF2)
    {
        DMA1_IFCR = DMA_ISR_HTIF2;
        fillNoise(0, NOISE_LEN / 2);
    }
    if (isr & DMA_ISR_TCIF2)
    {
        DMA1_IFCR = DMA_ISR_TCIF2;
        fillNoise(NOISE_LEN / 2, NOISE_LEN / 2);
    }
}
#else
void TIM1_BRK_UP_TRG_COM_IRQHandler(void) // on every TIM1 update (8 kHz), loads the next sample
{
    TIM1_SR = ~TIM_SR_UIF; // clear the update flag
    TIM1_CCR1 = nextSample();
}
#endif

static void noiseStop(void) // stops the crash noise
{
    TIM1_CR1 = 0;
    TIM1_DIER = 0;
#if NOISE_USE_DMA
    DMA1_CCR2 = 0;
#endif
    TIM1_CCR1 = 0;
    pa8Off();
    noiseLeft = 0;
}

void soundInit(void) // turns on the clocks and sets up TIM3 and TIM1
{
    RCC_IOPENR |= RCC_IOPENR_GPIOAEN;
    RCC_APBENR1 |= RCC_APBENR1_TIM3EN;
    RCC_APBENR2 |= RCC_APBENR2_TIM1EN;
    RCC_AHBENR |= RCC_AHBENR_DMA1EN;

    pa6Off();
    pa8Off();

    TIM3_PSC = 15; // 16 MHz / 16 = 1 MHz count
    TIM3_ARR = A5;
    TIM3_CCR1 = 0;
    TIM3_CCMR1 = TIM_CCMR1_PWM1 | TIM_CCMR1_OC1PE;
    TIM3_CCER = TIM_CCER_CC1E;
    TIM3_EGR = TIM_EGR_UG;
    TIM3_CR1 = TIM_CR1_ARPE | TIM_CR1_CEN; // left running, silent while CCR1 = 0

    TIM1_PSC = 0;
    TIM1_ARR = NOISE_HIGH - 1u; // 16 MHz / 2000 = 8 kHz sample rate
    TIM1_CCR1 = 0;
    TIM1_CCMR1 = TIM_CCMR1_PWM1 | TIM_CCMR1_OC1PE;
    TIM1_CCER = TIM_CCER_CC1E;
    TIM1_BDTR = TIM1_BDTR_MOE;
    TIM1_EGR = TIM_EGR_UG;

#if NOISE_USE_DMA
    NVIC_ISER = (1u << DMA1_CH2_3_IRQN);
#else
    NVIC_ISER = (1u << TIM1_UP_IRQN);
#endif
}

void soundTick1ms(void) // called every 1 ms from SysTick: steps the song, times the noise
{
    if (seq)
    {
        if (noteLeft == NOTE_GAP_MS) { TIM3_CCR1 = 0; } // short gap before the next note
        if (--noteLeft == 0)
        {
            seqPos++;
            if (seqPos >= seqLen)
            {
                seqStop();
            }
            else
            {
                noteLeft = seq[seqPos].ms;
                tim3Play(seq[seqPos].arr);
            }
        }
    }

    if (noiseLeft)
    {
        if (--noiseLeft == 0) { noiseStop(); }
    }
}

static void startSequence(const Note *s, uint8_t len) // starts the beep or song on TIM3
{
    IRQ_OFF();
    noiseStop();
    seqPos = 0;
    seqLen = len;
    noteLeft = s[0].ms;
    tim3Play(s[0].arr);
    seq = s;
    pa6Timer();
    IRQ_ON();
}

void soundBeep(void)
{
    startSequence(BEEP, sizeof(BEEP) / sizeof(BEEP[0]));
}

void soundVictory(void)
{
    startSequence(VICTORY, sizeof(VICTORY) / sizeof(VICTORY[0]));
}

void soundCrash(void) // starts 0.5 s of LFSR noise on TIM1
{
    IRQ_OFF();
    seqStop(); // only one sound at a time
    noiseStop();
    TIM1_CNT = 0;
    TIM1_SR = 0;

#if NOISE_USE_DMA
    fillNoise(0, NOISE_LEN);
    DMA1_IFCR = DMA_ISR_CH2_ALL; // clear old flags
    DMA1_CPAR2 = TIM1_CCR1_ADDR; // destination: TIM1_CCR1
    DMA1_CMAR2 = (unsigned int)(uintptr_t)noiseBuf; // source: the noise buffer
    DMA1_CNDTR2 = NOISE_LEN;
    DMAMUX1_C1CR = DMAREQ_TIM1_UP; // TIM1 update triggers DMA1 channel 2
    DMA1_CCR2 = DMA_CCR_DIR | DMA_CCR_CIRC | DMA_CCR_MINC | DMA_CCR_PSIZE16 |
                DMA_CCR_MSIZE16 | DMA_CCR_HTIE | DMA_CCR_TCIE | DMA_CCR_EN;
    TIM1_DIER = TIM_DIER_UDE; // each update requests one DMA transfer
#else
    TIM1_DIER = TIM_DIER_UIE; // each update interrupts the CPU
#endif

    pa8Timer();
    TIM1_CR1 = TIM_CR1_CEN;
    noiseLeft = NOISE_MS;
    IRQ_ON();
}

int soundBusy(void) // 1 while the beep, song or noise is playing
{
    return (seq != 0) || (noiseLeft != 0);
}
