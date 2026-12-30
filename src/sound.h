// Sound Setup Interface (sound.h)
// Declares the two board-only sound functions that stm32_platform.c calls:
// the one-time timer setup and the 1 ms update from SysTick.

#ifndef SOUND_H
#define SOUND_H

void soundInit(void); // sets up the sound timers, called once from platformInit
void soundTick1ms(void); // steps the song and times the crash noise, called every 1 ms from SysTick

#endif
