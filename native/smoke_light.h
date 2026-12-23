/* smoke_light.h: what the law shows the light, and the query */
#ifndef SMOKE_LIGHT_H
#define SMOKE_LIGHT_H
#include "cavity.h"
#include "smoke.h"

/* ── all the light needs of a date, in widths of the chamber ───────────────────────────────────── */

enum { SMOKE_BREATH = 32768 };                            /* added to the age of a parcel that came from the lips */
typedef struct {
    int64_t  date;
    int32_t  n, flakes, from;                            /* parcels from `from` to below n may be seen */
    float    foot[3], axis[3], tip[3], length;           /* the cigarette; from its foot to the burning line */
    float    ash, bend[3];                               /* the ash still on it, and how far its end leans out */
    float    fire, lungs, pull;                          /* how hard it is drawn on, 1 at rest; how full the lungs are; how near the lips it is */
    int32_t  salt, still;                                /* the grain of this ash; steps when anything solid has moved */
    float    pad[8];
    uint8_t  shade[SMOKE_NZ / 2][SMOKE_NY / 2][SMOKE_NX / 2][2];   /* how much of the beam and of the low light comes to eight cells */
    float    flake[SMOKE_FLAKES][4];                     /* x, y, z, and the size in places plus the heat */
    float    parcel[SMOKE_N][4];                         /* the first is parcel `from`: x, y, z, and the age in dates plus an eighth of the gap in cells; below zero it is not seen */
} SmokeSight;
_Static_assert(sizeof(SmokeSight) % 16 == 0, "the sight is laid in fours");

/* the shade smoke throws on itself: parcels in eight cells, 1/1024, to what is left of each light */
void     smoke_shade(const uint16_t (*thick)[SMOKE_NY / 2][SMOKE_NX / 2], SmokeSight *o);
uint64_t smoke_light_bytes(int32_t w, int32_t h, int32_t lane, int32_t lanes, int32_t stripe);
int32_t  smoke_light_mount(void *mem, int32_t w, int32_t h, int32_t lane, int32_t lanes, int32_t stripe);
/* the frame between two dates, `between` of the way from a to b. returns observers changed. */
uint32_t smoke_light_frame(void *mem, const SmokeSight *a, const SmokeSight *b, float between, const CavityLens *lens);
#endif
