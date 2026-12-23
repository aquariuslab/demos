/* smoke_body.h: the cigarette on the glass, grain by grain */
#ifndef SMOKE_BODY_H
#define SMOKE_BODY_H
#include "cavity.h"
#include "smoke_roll.h"
#include "grain.h"

typedef struct SmokeFallen_ { float x[3][3], s, age; } SmokeFallen;      /* a body of ash off the rod: its three grains, how far over the coal it had burnt when it left, and the dates since; below zero it is on the rod */
typedef struct {
    float foot[3], ex[3], ey[3], axis[3];                 /* its frame in the chamber, in the chamber's widths */
    float front, top;                                     /* how far from its foot the paper burns, and where its ash ends */
    const struct SmokeFallen_ *fallen;                    /* what has left it */
    float bend[3], fire;                                  /* how far the end of the ash leans out; how hard it is drawn on, 1 at rest */
} SmokeStick;

/* how it stands, taken once when it moves: which = 0 as the lens has it, 1 as the black gloss does */
void smoke_body_set(const SmokeRoll *r, const SmokeStick *k, const CavityLens *l, int which);
/* how far about it a body of ash at such a height keeps the light from the table, and 0 when it keeps none */
float smoke_body_shade(const SmokeRoll *r, int32_t b, float h);
/* lays every grain of it that may be seen in the columns and rows of the glass */
void smoke_body_lay(GrainGlass *G, const SmokeRoll *r, int which);
/* the light of one row of the glass, columns x0 to x1: what is there times how much of the observer it covers, and that */
void smoke_body_row(const GrainGlass *G, const SmokeRoll *r, const CavityLens *l, int which, int32_t y, int32_t x0, int32_t x1, f4 *out);
#endif
