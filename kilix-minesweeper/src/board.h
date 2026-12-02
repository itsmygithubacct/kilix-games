#ifndef BOARD_H
#define BOARD_H
#include <stdint.h>
#include <stdbool.h>
enum { MAX_W = 30, MAX_H = 20, CAP = MAX_W * MAX_H };
enum { WATER, FLAG, MAYBE, OPEN };
enum { READY, ACTIVE, CLEARED, SUNK };
typedef struct {
    int w, h, mines, phase, opened, hit;
    uint32_t seed;
    uint8_t clues[CAP], cover[CAP]; /* 9 denotes a mine. */
} Board;
bool valid_size(int w, int h, int mines);
void blank(Board *b, int w, int h, int mines, uint32_t seed);
bool generate(Board *b, int first, bool logic);
void reveal(Board *b, int cell);
void mark(Board *b, int cell);
int flags(const Board *b);
bool deduce(Board *b); /* One pass of deductions from visible information. */
#endif
