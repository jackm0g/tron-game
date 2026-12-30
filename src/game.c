// Tron Light Cycles Game (game.c)
// Runs the two-player game: keeps the arena grid, moves both bikes each tick, checks for
// crashes, draws changed cells to the terminal, decodes keyboard input into turn queues,
// and runs the countdown, rounds, score and first-to-3 match. Contains no hardware code.

#include "platform.h"

#define BOARD_W 58 // playable width in cells
#define BOARD_H 33 // playable height in cells
#define GRID_W (BOARD_W + 2) // width including walls
#define GRID_H (BOARD_H + 2) // height including walls
#define WINS_NEEDED 3
#define TICK_START 100 // ms per move at the start of a round
#define TICK_MIN 50 // fastest ms per move
#define TICK_STEP 5 // ms faster each ramp step
#define RAMP_MS 2000 // ms between ramp steps
#define CHECKERBOARD 1 // 1 = checkerboard background, 0 = plain black (faster draw)

enum { EMPTY = 0, WALL, P1, P2, CRASH }; // what a grid cell holds

static const uint8_t BG_CODE[] = { 40, 107, 106, 101, 103 }; // ANSI background color for each cell type
#define BG_DARK 40
#define BG_LIGHT 100

enum { RIGHT = 0, DOWN, LEFT, UP };
static const int8_t DX[4] = { 1, 0, -1, 0 }; // x step for each direction
static const int8_t DY[4] = { 0, 1, 0, -1 }; // y step for each direction

typedef struct {
    int x, y;
    int d; // current direction
    uint8_t id; // P1 or P2
} Bike;

typedef struct { // holds up to 2 turns; the interrupt writes head, the main loop reads tail
    volatile uint8_t q[4];
    volatile uint8_t head, tail;
} TurnQueue;

static uint8_t grid[GRID_W][GRID_H];
static Bike bikes[2];
static TurnQueue turns[2];
static int score[2];

static volatile uint8_t startPressed = 0; // set by Space
static volatile uint8_t restartPressed = 0; // set by R

static void uartPuts(const char *s) // sends a string
{
    while (*s) { uartPutc(*s++); }
}

static void uartPutNum(unsigned int n) // sends a number as decimal text
{
    char buf[10];
    int i = 0;
    do { buf[i++] = (char)('0' + n % 10); n /= 10; } while (n);
    while (i) { uartPutc(buf[--i]); }
}

static void moveTo(int row, int col) // moves the terminal cursor (ESC [ row ; col H)
{
    uartPuts("\x1b[");
    uartPutNum((unsigned)row);
    uartPutc(';');
    uartPutNum((unsigned)col);
    uartPutc('H');
}

static void setBg(int code) // sets the background color (ESC [ code m)
{
    uartPuts("\x1b[");
    uartPutNum((unsigned)code);
    uartPutc('m');
}

static void statusLine(const char *msg) // writes the scores and a message on the top line
{
    moveTo(1, 1);
    uartPuts("\x1b[0m P1 (cyan): ");
    uartPutNum((unsigned)score[0]);
    uartPuts("   P2 (red): ");
    uartPutNum((unsigned)score[1]);
    uartPuts("   ");
    uartPuts(msg);
    uartPuts("\x1b[K"); // erase the rest of the line
}

static int cellColor(int x, int y) // picks the color code for a cell
{
    uint8_t k = grid[x][y];
    if (k == EMPTY)
    {
        if (CHECKERBOARD && ((x + y) & 1)) { return BG_LIGHT; }
        return BG_DARK;
    }
    return BG_CODE[k];
}

static void drawCell(int x, int y) // redraws one cell as two colored spaces; row 1 is the status line
{
    moveTo(y + 2, 2 * x + 1);
    setBg(cellColor(x, y));
    uartPuts("  ");
}

static void newBoard(void) // resets the grid, places both bikes and draws the arena
{
    for (int x = 0; x < GRID_W; x++)
    {
        for (int y = 0; y < GRID_H; y++)
        {
            int edge = (x == 0 || x == GRID_W - 1 || y == 0 || y == GRID_H - 1);
            grid[x][y] = edge ? WALL : EMPTY;
        }
    }

    int mid = GRID_H / 2;
    bikes[0] = (Bike){ GRID_W / 4, mid, RIGHT, P1 };
    bikes[1] = (Bike){ GRID_W - 1 - GRID_W / 4, mid, LEFT, P2 };
    for (int i = 0; i < 2; i++) { grid[bikes[i].x][bikes[i].y] = bikes[i].id; }

    uartPuts("\x1b[?7l"); // no line wrap
    uartPuts("\x1b[?25l"); // hide cursor
    uartPuts("\x1b[40m"); // black background
    uartPuts("\x1b[2J"); // clear screen
    for (int y = 0; y < GRID_H; y++)
    {
        for (int x = 0; x < GRID_W; x++)
        {
            if (CHECKERBOARD || grid[x][y] != EMPTY) { drawCell(x, y); }
        }
    }
}

static void queueTurn(int p, int d) // adds a turn for player p (called from the receive interrupt)
{
    TurnQueue *t = &turns[p];
    uint8_t count = (uint8_t)(t->head - t->tail);
    if (count >= 2) { return; } // queue full

    int last = count ? t->q[(t->head - 1) & 3] : bikes[p].d;
    if (d == last) { return; } // same direction, ignore
    if (d == ((last + 2) & 3)) { return; } // 180 degree reversal, ignore

    t->q[t->head & 3] = (uint8_t)d;
    t->head++;
}

static int popTurn(int p) // takes the next turn for player p, or -1 if none
{
    TurnQueue *t = &turns[p];
    if (t->head == t->tail) { return -1; }
    int d = t->q[t->tail & 3];
    t->tail++;
    return d;
}

static void clearTurns(void) // empties both turn queues
{
    for (int p = 0; p < 2; p++) { turns[p].tail = turns[p].head; }
}

void onRxByte(uint8_t b) // decodes each received key; arrow keys arrive as ESC [ A (or ESC O A)
{
    static uint8_t escState = 0; // 0 = normal, 1 = got ESC, 2 = got ESC [

    if (escState == 1)
    {
        if (b == '[' || b == 'O') { escState = 2; return; }
        escState = 0; // not an arrow key, handle b normally below
    }
    else if (escState == 2)
    {
        escState = 0;
        switch (b)
        {
            case 'A': queueTurn(1, UP); break;
            case 'B': queueTurn(1, DOWN); break;
            case 'C': queueTurn(1, RIGHT); break;
            case 'D': queueTurn(1, LEFT); break;
            default: break;
        }
        return;
    }

    switch (b)
    {
        case 0x1B: escState = 1; break;
        case 'w': case 'W': queueTurn(0, UP); break;
        case 'a': case 'A': queueTurn(0, LEFT); break;
        case 's': case 'S': queueTurn(0, DOWN); break;
        case 'd': case 'D': queueTurn(0, RIGHT); break;
        case ' ': startPressed = 1; break;
        case 'r': case 'R': restartPressed = 1; break;
        default: break;
    }
}

static int waitForSpace(void) // waits for Space; returns 0 if R was pressed
{
    startPressed = 0;
    while (!startPressed)
    {
        if (restartPressed) { return 0; }
        platformIdle();
    }
    return 1;
}

static int waitMs(uint32_t ms) // waits ms milliseconds; returns 0 if R was pressed
{
    uint32_t start = millis();
    while ((millis() - start) < ms)
    {
        if (restartPressed) { return 0; }
        platformIdle();
    }
    return 1;
}

static int countdown(void) // shows 3, 2, 1 with a beep each second; returns 0 if R was pressed
{
    static const char *const msg[] = { "Get ready: 3", "Get ready: 2", "Get ready: 1" };
    for (int i = 0; i < 3; i++)
    {
        statusLine(msg[i]);
        soundBeep();
        if (!waitMs(1000)) { return 0; }
    }
    statusLine("GO!");
    return 1;
}

static int step(void) // one tick: applies turns, moves bikes, checks crashes; bit 0 = P1 crashed, bit 1 = P2 crashed
{
    int tx[2], ty[2], hit[2];

    for (int i = 0; i < 2; i++)
    {
        int d = popTurn(i);
        if (d >= 0) { bikes[i].d = d; }
        tx[i] = bikes[i].x + DX[bikes[i].d];
        ty[i] = bikes[i].y + DY[bikes[i].d];
        hit[i] = (grid[tx[i]][ty[i]] != EMPTY);
    }
    if (tx[0] == tx[1] && ty[0] == ty[1]) { hit[0] = hit[1] = 1; } // same cell, draw

    for (int i = 0; i < 2; i++)
    {
        Bike *b = &bikes[i];
        if (hit[i])
        {
            grid[b->x][b->y] = CRASH;
        }
        else
        {
            b->x = tx[i];
            b->y = ty[i];
            grid[b->x][b->y] = b->id;
        }
        drawCell(b->x, b->y);
    }
    return hit[0] | (hit[1] << 1);
}

static int playRound(void) // plays until a crash; returns the crash bits, or -1 if R was pressed
{
    uint32_t roundStart = millis();
    uint32_t nextTick = roundStart;
    uint32_t tickMs = TICK_START;

    clearTurns();
    for (;;)
    {
        nextTick += tickMs;
        while ((int32_t)(millis() - nextTick) < 0)
        {
            if (restartPressed) { return -1; }
            platformIdle();
        }

        int crashed = step();
        if (crashed) { return crashed; }

        uint32_t faster = TICK_STEP * ((millis() - roundStart) / RAMP_MS); // 5 ms faster every 2 s, down to 50 ms
        tickMs = (faster < TICK_START - TICK_MIN) ? TICK_START - faster : TICK_MIN;
    }
}

int main(void)
{
    platformInit();

    for (;;) // one match per pass
    {
        score[0] = score[1] = 0;
        restartPressed = 0;
        newBoard();
        statusLine("P1: W A S D   P2: arrow keys   Space to start, R to restart");
        if (!waitForSpace()) { continue; }

        for (;;) // one round per pass
        {
            if (!countdown()) { break; }

            int crashed = playRound();
            if (crashed < 0) { break; } // R pressed

            if (crashed == 1) { score[1]++; } // P1 crashed, P2 scores
            if (crashed == 2) { score[0]++; } // P2 crashed, P1 scores
            soundCrash();

            if (score[0] == WINS_NEEDED || score[1] == WINS_NEEDED)
            {
                statusLine(score[0] == WINS_NEEDED ? "Player 1 wins the match!  Press R for a new match"
                                                   : "Player 2 wins the match!  Press R for a new match");
                while (soundBusy()) { platformIdle(); } // let the crash noise finish
                soundVictory();
                while (!restartPressed) { platformIdle(); }
                break;
            }

            if (crashed == 3) { statusLine("Draw!  Space for the next round"); }
            else if (crashed == 1) { statusLine("Player 2 wins the round!  Space for the next round"); }
            else { statusLine("Player 1 wins the round!  Space for the next round"); }

            if (!waitForSpace()) { break; }
            newBoard();
        }
    }
}
