/* smoke.h: the chamber, the cigarette and the dials of the law */
#ifndef SMOKE_H
#define SMOKE_H
#include <stdint.h>

enum {
    SMOKE_NX = 64, SMOKE_NY = 64, SMOKE_NZ = 128,        /* cells of the chamber: twice as tall as it is wide */
    SMOKE_CELL = 10,                                     /* 1,024 places a cell, 2^49 places in all */
    SMOKE_WX = SMOKE_NX << SMOKE_CELL, SMOKE_WZ = SMOKE_NZ << SMOKE_CELL,
    SMOKE_SLOTS = 254, SMOKE_REGISTERS = 256, SMOKE_N = SMOKE_SLOTS * SMOKE_REGISTERS,
    SMOKE_PER_DATE = 8, SMOKE_BURN = SMOKE_N / SMOKE_PER_DATE,
    SMOKE_AGES = 16384,
    /* the cigarette stands on its filter: 33,000 places tall, 3,300 wide */
    SMOKE_TIP = 33000, SMOKE_END = 12400, SMOKE_RADIUS = 1650, SMOKE_RING = 1850,
    /* the dials of the law */
    SMOKE_TURN0 = 150,                                   /* how the chamber stands on arrival, in 1/1024 of a right angle */
    SMOKE_PSI = 5, SMOKE_WIND = 16, SMOKE_LIFT = 3
};
#define SMOKE_COOL_Q32 UINT64_C(8497424)                 /* 1 - 2^(-1/350) in 1/2^32: heat halves every 350 dates */

typedef struct {
    int64_t  date;
    uint64_t seed[2];
    uint64_t pad;
    uint64_t film[2][SMOKE_REGISTERS][512];              /* 512 registers of 4,096 bytes */
} SmokeWorld;

uint64_t smoke_scratch_bytes(void);
void     smoke_arrive(SmokeWorld *w, void *scratch, const uint64_t seed[2]);
void     smoke_run(SmokeWorld *w, void *scratch, int32_t dates);           /* signed: the law or its inverse */
void     smoke_ember(const SmokeWorld *w, int64_t t, int32_t *ex, int32_t *ey, int32_t *ez);
void     smoke_carried(const SmokeWorld *w, int64_t t, int32_t *x, int32_t *y, int32_t *z);   /* where the hand holds it at date t */
int32_t  smoke_stirred(const SmokeWorld *w, int64_t t, int32_t out[5]);   /* a finger in the smoke at date t: place and speed on the camera plane, and the plane */
int32_t  smoke_places(const void *scratch, int32_t first, int32_t count, int32_t *x, int32_t *y, int32_t *z, int32_t *crowd);
const int32_t *smoke_density(const void *scratch);
int32_t  smoke_live(const void *scratch);
void     smoke_stats(const void *scratch, int32_t out[6]);
#endif
