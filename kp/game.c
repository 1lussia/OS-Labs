#include "game.h"
const int Fleet[SHIPS] = {4, 3, 3, 2, 2, 2, 1, 1, 1, 1};
int Coordinate(const char *s, int *x, int *y) {
    DWORD row;
    char c = s[0];
    if (c >= 'a' && c <= 'j') {
        c = (char)(c - 'a' + 'A');
    }
    if (c < 'A' || c > 'J' || !UInt(s + 1, &row) || row < 1 || row > 10) {
        return 0;
    }
    *x = c - 'A';
    *y = (int)row - 1;
    return 1;
}

int Place(Board *b, int x, int y, int horizontal) {
    int len, dx = horizontal ? 1 : 0, dy = horizontal ? 0 : 1;
    if (b->placed >= SHIPS || x < 0 || y < 0) {
        return 0;
    }
    len = Fleet[b->placed];
    if (x + dx * (len - 1) >= SIDE || y + dy * (len - 1) >= SIDE) {
        return 0;
    }
    for (int i = 0; i < len; ++i) {
        int cx = x + dx * i, cy = y + dy * i;
        for (int yy = cy - 1; yy <= cy + 1; ++yy) {
            for (int xx = cx - 1; xx <= cx + 1; ++xx) {
                if (xx >= 0 && xx < SIDE && yy >= 0 && yy < SIDE && b->cells[yy * SIDE + xx]) {
                    return 0;
                }
            }
        }
    }
    for (int i = 0; i < len; ++i) {
        b->cells[(y + dy * i) * SIDE + x + dx * i] = (BYTE)(b->placed + 1);
    }
    ++b->placed;
    return 1;
}

static DWORD Random(DWORD *s) {
    *s = *s * 1664525u + 1013904223u;
    return *s;
}

void AutoPlace(Board *b, DWORD seed) {
    for (int attempt = 0; attempt < 100; ++attempt) {
        ZeroMemory(b, sizeof(*b));
        for (int tries = 0; tries < 2000 && b->placed < SHIPS; ++tries) {
            int x = (int)((Random(&seed) >> 8) % 10);
            int y = (int)((Random(&seed) >> 8) % 10);
            Place(b, x, y, (int)((Random(&seed) >> 8) & 1));
        }
        if (b->placed == SHIPS) {
            return;
        }
    }
    ZeroMemory(b, sizeof(*b));
    Place(b, 0, 0, 1);
    Place(b, 0, 2, 1);
    Place(b, 5, 2, 1);
    Place(b, 0, 4, 1);
    Place(b, 4, 4, 1);
    Place(b, 8, 4, 1);
    Place(b, 0, 6, 1);
    Place(b, 3, 6, 1);
    Place(b, 6, 6, 1);
    Place(b, 9, 6, 1);
}

int Shoot(Board *b, int x, int y) {
    int at = y * SIDE + x;
    BYTE ship = b->cells[at];
    if (b->shots[at]) {
        return -1;
    }
    b->shots[at] = 1;
    if (!ship) {
        return 0;
    }
    if (++b->hits == 20) {
        return 3;
    }
    for (int i = 0; i < 100; ++i) {
        if (b->cells[i] == ship && !b->shots[i]) {
            return 1;
        }
    }
    return 2;
}

void Draw(Text *t, const Board *b, int hide) {
    Append(t, "   A B C D E F G H I J\n");
    for (int y = 0; y < SIDE; ++y) {
        if (y < 9) {
            Append(t, " ");
        }
        Number(t, (DWORD)y + 1);
        Append(t, " ");
        for (int x = 0; x < SIDE; ++x) {
            int i = y * SIDE + x;
            char s[3] = {b->shots[i] ? (b->cells[i] ? 'X' : 'o')
                                     : (!hide && b->cells[i] ? '#' : '.'),
                         ' ', 0};
            Append(t, s);
        }
        Append(t, "\n");
    }
}
