/* smoke_light.h: the query of the smoke */
#ifndef SMOKE_LIGHT_H
#define SMOKE_LIGHT_H
#include "smoke.h"

#define SMOKE_MASS   1.25f       /* optical depth of a parcel over a cell of one 256th of the chamber's width */
#define SMOKE_THICK  0.0163f    /* cells a sheet thickens by, a root of a date */
#define SMOKE_FIRE   0.55f
#define SMOKE_SPREAD 1.25f      /* a parcel's sigma, in gaps to its neighbours */
#define SMOKE_SHEET  3.4f       /* cells of the chamber a cell of the skin may span and still be a sheet */
#define SMOKE_SHADOW 0.026f     /* optical depth along the key light, a parcel a cell */
#define SMOKE_MIRROR 0.165f     /* widths of the chamber the black glass mirrors before it is gone */

uint64_t smoke_light_bytes(int32_t w, int32_t h, int32_t lane, int32_t lanes, int32_t stripe);
int32_t  smoke_light_mount(void *mem, int32_t w, int32_t h, int32_t lane, int32_t lanes, int32_t stripe);
void     smoke_light_view(int32_t w, int32_t h, int32_t turn, float *s, float *cx, float *cy, float *c, float *n);   /* the camera of a surface */
void     smoke_light_turn(void *mem, int32_t turn1024);
typedef struct {
    int64_t  date;
    int32_t  live, ember[3];
    uint32_t pad[2];
    uint16_t thick[SMOKE_NZ / 2][SMOKE_NY / 2][SMOKE_NX / 2];      /* parcels in eight cells, 1/1024 */
    uint16_t parcel[SMOKE_N][4];                                   /* x, y, z / 2, crowd */
} SmokeSight;
uint32_t smoke_light_frame(void *mem, const SmokeSight *see, int32_t turn);   /* observers changed */
#endif
