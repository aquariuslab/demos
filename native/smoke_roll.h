/* smoke_roll.h: the cigarette, rolled once and then only burnt.
 *
 * every part of it is laid by contact. the paper is fibre on fibre, each resting on those already there. the leaf is cut
 * into shreds that push each other aside until none stands in another. the filter is twelve thousand filaments that never
 * cross. the skin of ash is the same paper, shrunk on what it is glued to until its bonds tear. what the light sees of
 * each is a grain with a place, a frame and an address, and nothing else is drawn. */
#ifndef SMOKE_ROLL_H
#define SMOKE_ROLL_H
#include <stdint.h>
#include "smoke.h"

enum {
    ROLL_U = 640, ROLL_V = 2048, ROLL_LEVELS = 5,         /* cells of the paper about and along it, 41 micrometres each */
    ROLL_A = 80, ROLL_B = 256, ROLL_STEP = 8,             /* its nodes, eight cells apart */
    ROLL_FROM = 82,                                       /* the first row of nodes over the filter */
    ROLL_FINE = 4, ROLL_SKIN = (ROLL_B - ROLL_FROM) * ROLL_FINE, ROLL_ROUND = ROLL_A * ROLL_FINE,     /* the grains of its ash, two cells apart */
    ROLL_PIECES = 1024,
    ROLL_SHREDS = 260, ROLL_LINKS = 30, ROLL_LEAF = 256,  /* shreds in one length of the rod, the most links of one, cells of the leaf they are cut from */
    ROLL_TOW = 12000, ROLL_DEPTH = 5                      /* filaments, and the depths at which each is known */
};
#define ROLL_PERIOD 4.f                                   /* the packing comes again after four radii, turned */

typedef struct { float u, v, lift; int16_t nodes, tone, y0, y1, x0, wide; } RollPiece;      /* the middle of a piece of the skin, in nodes; how far its edges curl; the rows and columns its grains lie in */
typedef struct { float p[3], w[3]; } RollLink;                            /* a link of a shred: its place in radii, and the way of its width */
typedef struct { int16_t links; int16_t leaf[2]; int16_t turn; RollLink link[ROLL_LINKS]; } RollShred;

typedef struct {
    int32_t   pieces;
    RollPiece piece[ROLL_PIECES];
    uint16_t  of[ROLL_SKIN][ROLL_ROUND];                  /* the piece each grain of the skin goes with when it is ash */
} SmokeSkin;
typedef struct {
    uint32_t  paper[ROLL_U * ROLL_V * 4 / 3 + 1024];      /* each cell: its slope about and along, its tone, its ink. five levels, each the mean of four */
    uint32_t  broad[ROLL_U / 4 * (ROLL_V / 4)];           /* sixteen cells: what is even over many fibres, four of it */
    uint32_t  leaf[ROLL_LEAF * ROLL_LEAF * 4 / 3 + 64];
    SmokeSkin skin;
    RollShred shred[ROLL_SHREDS];
    int16_t   tow[ROLL_DEPTH][ROLL_TOW][2];               /* in 1/16,384 of a radius */
    int32_t   filaments;
    uint32_t  touch[ROLL_B + 1];                          /* the points where one part of it rests on another, counted from the foot to each row of nodes */
} SmokeRoll;

void smoke_roll(SmokeRoll *r, uint64_t seed);
void smoke_roll_skin(SmokeSkin *r, uint64_t seed);        /* the skin alone, for the law: the same pieces */
void     smoke_ash_date(SmokeAsh *a, const SmokeSkin *s, const SmokePlan *p, int64_t t, int dir);
uint32_t smoke_ash_held(const SmokeAsh *a);                                 /* what is on the rod holds nothing: how much of it does not stand so */
#endif
