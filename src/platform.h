// Platform Interface (platform.h)
// Lists the hardware functions the game uses: terminal output, a millisecond clock,
// an idle routine, the sound effects, and the key handler the hardware calls.

#ifndef PLATFORM_H
#define PLATFORM_H

#include <stdint.h>

void platformInit(void); // sets up clocks, UART, SysTick and interrupts
void uartPutc(char c); // sends one character to the terminal
uint32_t millis(void); // milliseconds since startup
void platformIdle(void); // runs while waiting (board: nothing, PC: reads keys)

void soundBeep(void); // countdown beep
void soundCrash(void); // crash noise
void soundVictory(void); // victory song
int soundBusy(void); // 1 while a sound is playing

void onRxByte(uint8_t b); // in game.c, handles each byte received from the terminal

#endif
