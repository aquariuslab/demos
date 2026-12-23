/* smoke_light.h: what the law shows the light, and the query */
#ifndef SMOKE_LIGHT_H
#define SMOKE_LIGHT_H
#include "cavity.h"
#include "smoke.h"
#include "smoke_body.h"

/* ── all the light needs of a date, in widths of the chamber ───────────────────────────────────── */

enum { SMOKE_BREATH = 32768 };                            /* added to the age of a parcel that came from the lips */
typedef struct {
    int64_t  date;
    int32_t  n, stirred, from;                            /* parcels from `from` to below n may be seen; steps when any ash that has left the rod has moved */
    float    foot[3], axis[3], ex[3], tip[3], length;    /* the cigarette, and which way its seam faces; from its foot to the burning line */
    float    ash, bend[3];                               /* the ash still on it, and how far its end leans out */
    float    fire, lungs, pull;                          /* how hard it is drawn on, 1 at rest; how full the lungs are; how near the lips it is */
    int32_t  salt, still, laid;                          /* the grain of this ash; the names of the two that follow: they are other names where anything in them is another */
    /* a lane keeps the light of the room and of the coal for as long as they stand. what they are the light of is said here, once
     * for every lane, so that all of them keep the same whenever they come: the room as it was when the cigarette last moved, and
     * the coal as it was when it had last burnt far enough to be looked at */
    struct { float tip[3], length, ash, fire; } room;
    struct { float bend[3], length, ash, fire; } coal;
    int32_t  seen, pad[3];                               /* the sights before this one: a date shows the one film on the way out and the other on the way back */
    uint8_t  shade[SMOKE_NZ / 2][SMOKE_NY / 2][SMOKE_NX / 2][2];   /* how much of the beam and of the low light comes to eight cells */
    SmokeFallen ash_[ASH_BODIES];                        /* the bodies of its ash */
    float    parcel[SMOKE_N][4];                         /* the first is parcel `from`: x, y, z, and the age in dates plus an eighth of the gap in cells; below zero it is not seen */
} SmokeSight;
_Static_assert(sizeof(SmokeSight) % 16 == 0, "the sight is laid in fours");

/* the shade smoke throws on itself: parcels in eight cells, 1/1024, to what is left of each light */
void     smoke_shade(const uint16_t (*thick)[SMOKE_NY / 2][SMOKE_NX / 2], SmokeSight *o);
uint32_t smoke_touching(const void *mem, const SmokeSight *s);                       /* the points where what is solid rests on itself, less what has burnt, and three for every body of ash that has left it */
uint64_t smoke_light_bytes(int32_t w, int32_t h, int32_t lanes);
int32_t  smoke_light_mount(void *mem, int32_t w, int32_t h, int32_t lanes);
/* a frame between two dates, `between` of the way from a to b. it is opened once in every lane, and then its bands are drawn, each by
 * whichever lane is free. `whole` when the lane was not the last to draw that band. returns observers changed. */
void     smoke_light_open(void *mem, const SmokeSight *a, const SmokeSight *b, float between, const CavityLens *lens);
uint32_t smoke_light_band(void *mem, int32_t band, int whole);
#endif
