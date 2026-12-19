#ifndef SS_EVALUATION_H
#define SS_EVALUATION_H
#include "film.h"

/* Only one synchronous evaluation owns this space. The liquid deposits
 * the table film, solves its pressure, then exposes a lens. The reader
 * consumes the last box before asking for the next one. The standalone
 * cutaway may instead issue a full colour band. None of these temporary
 * values belongs to either signed coordinate. Surface state, the table
 * height, solved displacements and the contact receipts stay outside. */
typedef uint8_t WaterBand[4u*1024u*1024u];
typedef struct {
    float tmp[FILM_AREA], wide[FILM_AREA], thin[FILM_AREA];
} FilmWork;

#define SS_PHOTON_N 64
#define SS_PHOTON_CELLS (SS_PHOTON_N * SS_PHOTON_N)
#define SS_SURF_N SS_OPT_SURFACE_N
#define SS_SURF_CELLS (SS_SURF_N * SS_SURF_N)

/* L1d-resident tiled scanline scratch (520 px * 17 B = 8,840 B <= 16 KiB L1d). */
typedef struct {
    float   r[SS_OPT_TILE_CAP];
    float   g[SS_OPT_TILE_CAP];
    float   b[SS_OPT_TILE_CAP];
    float   cf_t[SS_OPT_TILE_CAP];
    uint8_t edge[SS_OPT_TILE_CAP];
} SsOpticsRowTile;

/* Mutually exclusive stage slabs overlaid inside one static union:
 *   1. surf   (ss_build_liquid, prepare-only:        25,600 B)
 *   2. vol    (volume smoothing, prepare-only:      1,048,576 B)
 *   3. photon (ss_trace_photons, prepare-only:       57,600 B)
 *   4. row    (ss_opt_render_rows, render-only:       8,840 B <= 16 KiB L1d)
 * Eliminates 222,464 B (~217 KiB) of flat non-overlaid BSS vs separate slabs. */
typedef union SsOpticsStageArena {
    struct {
        float tmp[SS_OPT_VOL_CELLS];
    } vol;
    struct {
        float land[SS_PHOTON_CELLS * 6];           /* map coordinates (gx, gz) for R, G, B */
        float flux[SS_PHOTON_CELLS * 3];           /* transmitted R, G, B; R < 0 marks no landing */
    } photon;
    struct {
        float m[SS_SURF_CELLS * 4];                /* sum w, sum w y, sum w y^2, sum w speed */
    } surf;
    SsOpticsRowTile row;
} SsOpticsStageArena;

#ifdef SS_WATER
WaterBand *ss_water_band(void);
// The optical receiver survives the short passes in the low end of the
// band. A full CPU cutaway owns all four MiB and invalidates the receiver.
#define SS_HELD_BYTES (SS_SURF_CELLS*4+SS_OPT_CAUSTIC_CELLS*16+FILM_AREA*4)
#define SS_HELD_BEGIN (sizeof(WaterBand)-SS_HELD_BYTES)
#define SS_BEAM_BYTES (512u*1024u)
#define SS_BEAM_BEGIN (SS_HELD_BEGIN-SS_BEAM_BYTES)
void ss_release_plates(void);
SsOpticsStageArena *ss_water_light(void);
FilmWork *ss_water_film(void);
#endif
#endif
