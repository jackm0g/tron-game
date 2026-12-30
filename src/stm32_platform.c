// Nucleo Hardware Layer (stm32_platform.c)
// Sets up the STM32G031 for the game: a 1 ms SysTick clock, USART2 on PA2/PA3 at
// 115,200 baud to the PC through the ST-LINK, and the UART receive interrupt that
// passes each key press to the game. Uses the default 16 MHz clock.

#include "platform.h"
#include "sound.h"

#define RCC_IOPENR (*(volatile unsigned int *)0x40021034)
#define RCC_APBENR1 (*(volatile unsigned int *)0x4002103C)
#define RCC_IOPENR_GPIOAEN (1u << 0)
#define RCC_APBENR1_USART2EN (1u << 17)

#define GPIOA_MODER (*(volatile unsigned int *)0x50000000)
#define GPIOA_AFRL (*(volatile unsigned int *)0x50000020)

#define USART2_CR1 (*(volatile unsigned int *)0x40004400)
#define USART2_BRR (*(volatile unsigned int *)0x4000440C)
#define USART2_ISR (*(volatile unsigned int *)0x4000441C)
#define USART2_ICR (*(volatile unsigned int *)0x40004420)
#define USART2_RDR (*(volatile unsigned int *)0x40004424)
#define USART2_TDR (*(volatile unsigned int *)0x40004428)
#define USART_CR1_UE (1u << 0) // USART enable
#define USART_CR1_RE (1u << 2) // receiver enable
#define USART_CR1_TE (1u << 3) // transmitter enable
#define USART_CR1_RXNEIE (1u << 5) // interrupt when a byte arrives
#define USART_ISR_ORE (1u << 3) // overrun error flag
#define USART_ISR_RXNE (1u << 5) // received byte waiting
#define USART_ISR_TXE (1u << 7) // room to send
#define USART_ICR_ORECF (1u << 3) // clears the overrun flag

#define NVIC_ISER (*(volatile unsigned int *)0xE000E100)
#define USART2_IRQN 28

#define SYST_CSR (*(volatile unsigned int *)0xE000E010) // SysTick control
#define SYST_RVR (*(volatile unsigned int *)0xE000E014) // SysTick reload value
#define SYST_CVR (*(volatile unsigned int *)0xE000E018) // SysTick current value

static volatile uint32_t msTicks = 0;

void SysTick_Handler(void) // runs every 1 ms
{
    msTicks++;
    soundTick1ms();
}

uint32_t millis(void) // milliseconds since startup
{
    return msTicks;
}

void USART2_IRQHandler(void) // runs when a byte arrives from the PC
{
    if (USART2_ISR & USART_ISR_RXNE)
    {
        onRxByte((uint8_t)USART2_RDR); // reading RDR clears RXNE
    }
    if (USART2_ISR & USART_ISR_ORE)
    {
        USART2_ICR = USART_ICR_ORECF; // without this the interrupt fires forever
    }
}

void uartPutc(char c) // waits for room, then sends one character
{
    while ((USART2_ISR & USART_ISR_TXE) == 0) {}
    USART2_TDR = (unsigned char)c;
}

void platformIdle(void) // nothing to do on the board, keys arrive by interrupt
{
}

void platformInit(void) // sets up SysTick, USART2 and the sound
{
    SYST_RVR = 16000 - 1; // 16 MHz / 16,000 = 1 kHz
    SYST_CVR = 0;
    SYST_CSR = 7; // processor clock, interrupt on, counter on

    RCC_IOPENR |= RCC_IOPENR_GPIOAEN;
    RCC_APBENR1 |= RCC_APBENR1_USART2EN;
    GPIOA_AFRL &= ~((0xFu << (2 * 4)) | (0xFu << (3 * 4)));
    GPIOA_AFRL |= ((1u << (2 * 4)) | (1u << (3 * 4))); // PA2, PA3 = AF1 (USART2)
    GPIOA_MODER &= ~((3u << (2 * 2)) | (3u << (3 * 2)));
    GPIOA_MODER |= ((2u << (2 * 2)) | (2u << (3 * 2))); // alternate function mode

    USART2_BRR = 139; // 16 MHz / 115,200 = 138.9
    USART2_CR1 = USART_CR1_TE | USART_CR1_RE | USART_CR1_RXNEIE | USART_CR1_UE;
    NVIC_ISER = (1u << USART2_IRQN);

    soundInit();
}
