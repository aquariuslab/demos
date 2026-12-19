#ifndef SS_TABLE_FILM
#define SS_TABLE_FILM
#include <stdint.h>
#include "../include/softspace_optics_wasm.h"
#define FILM_SIDE 256
#define FILM_AREA (FILM_SIDE*FILM_SIDE)
typedef struct {
    // Node (0,0) is at (x,z). The outermost nodes always stay dry.
    float x,z,cell,peak;
    float share[SS_OPT_MAX_ENTITIES];
    // Gathered depth is valid for supported parcels in the pressure pass.
    float depth[SS_OPT_MAX_ENTITIES];
    float height[FILM_AREA];
    float slope_x[SS_OPT_MAX_ENTITIES],slope_z[SS_OPT_MAX_ENTITIES];
    double equivalent;
} Film;
extern Film film;
void table_layer(float d,int vessel,const uint8_t *inside,
                 const float *x,const float *y,const float *z,int for_pressure);
#endif
