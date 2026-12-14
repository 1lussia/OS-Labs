#ifndef KP_GAME_H
#define KP_GAME_H
#include "common.h"
#define SIDE 10
#define SHIPS 10
typedef struct {
    BYTE cells[100];
    BYTE shots[100];
    int placed, hits;
} Board;
extern const int Fleet[SHIPS];
int Coordinate(const char *s, int *x, int *y);
int Place(Board *b, int x, int y, int horizontal);
void AutoPlace(Board *b, DWORD seed);
int Shoot(Board *b, int x, int y);
void Draw(Text *t, const Board *b, int hide);
#endif
