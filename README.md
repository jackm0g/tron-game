# Tron Game

Two-player Tron light-cycle game in bare-metal C on an STM32 Nucleo-G031K8. The game runs on the board and is displayed in a serial terminal.

This was the final project for my Digital Design Lab class, done with a partner. I wrote most of the firmware and drew the schematic. My partner built the circuit and tested the game.

![Gameplay](docs/mid-round.png)

## Features

- Direct register access, no HAL
- Interrupt-driven UART input at 115,200 baud, with a turn queue for each player
- PWM sound effects and a victory song
- Crash noise from a shift-register random generator at 8 kHz
- Bikes speed up as the round goes on
- Game logic is separate from the hardware code, so it also runs on a laptop

## Files

| File | Description |
|---|---|
| [game.c](src/game.c) | Game rules, drawing and input |
| [stm32_platform.c](src/stm32_platform.c) | Clock and UART |
| [sound.c](src/sound.c) | Sound effects |
| [pc_platform.c](src/pc_platform.c) | Lets the game run on a laptop, without sound |

## Schematic

![Schematic](docs/schematic.png)

## Running it

**On a laptop (Mac or Linux):**

```bash
cd src
cc -std=c11 -O2 game.c pc_platform.c -o tron
./tron
```

The terminal needs to be at least 120 x 36.

**On the board:** create an STM32CubeIDE project for the Nucleo-G031K8. Add `game.c`, `sound.c`, `stm32_platform.c` and the headers, and delete the generated `main.c`. Then open a serial terminal at 115,200 baud.

## Controls

| Key | Action |
|---|---|
| W A S D | Player 1 |
| Arrow keys | Player 2 |
| Space | Start |
| R | Restart |

## What I learned

- Random noise generation using a shift register
- UART interfacing between a laptop and MCU