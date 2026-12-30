// Laptop Test Layer (pc_platform.c)
// Lets the same game.c run in a Mac or Linux terminal (WSL on Windows) for testing
// without the board: uses the computer's clock and keyboard in place of SysTick and
// the UART, and leaves the sounds silent. Not used on the Nucleo.
// Build: cc -std=c11 -Wall -O2 game.c pc_platform.c -o tron

#define _POSIX_C_SOURCE 200809L
#include "platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

static struct termios savedTerm;
static int haveTerm = 0;

static void restoreTerminal(void) // puts the terminal back to normal on exit
{
    printf("\x1b[0m\x1b[?25h\x1b[?7h\x1b[2J\x1b[H");
    fflush(stdout);
    if (haveTerm) { tcsetattr(STDIN_FILENO, TCSANOW, &savedTerm); }
}

static void onSignal(int sig) // Ctrl-C exits cleanly
{
    (void)sig;
    exit(0);
}

void platformInit(void) // switches the terminal to one-key-at-a-time input with no echo
{
    if (tcgetattr(STDIN_FILENO, &savedTerm) == 0)
    {
        struct termios raw = savedTerm;
        raw.c_lflag &= ~(tcflag_t)(ICANON | ECHO);
        raw.c_cc[VMIN] = 0; // reads never block
        raw.c_cc[VTIME] = 0;
        tcsetattr(STDIN_FILENO, TCSANOW, &raw);
        haveTerm = 1;
    }
    atexit(restoreTerminal);
    signal(SIGINT, onSignal);
    setvbuf(stdout, NULL, _IOFBF, 1 << 16);
}

void uartPutc(char c)
{
    putchar(c);
}

uint32_t millis(void) // milliseconds from the computer's clock
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)(t.tv_sec * 1000u + t.tv_nsec / 1000000u);
}

void soundBeep(void) {}
void soundCrash(void) {}
void soundVictory(void) {}
int soundBusy(void) { return 0; }

void platformIdle(void) // stands in for the UART interrupt: passes typed keys to the game
{
    unsigned char b;
    fflush(stdout);
    while (read(STDIN_FILENO, &b, 1) == 1) { onRxByte(b); }
    struct timespec nap = { 0, 1000000 }; // 1 ms
    nanosleep(&nap, NULL);
}
