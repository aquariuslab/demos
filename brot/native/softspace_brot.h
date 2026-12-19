#ifndef SOFTSPACE_BROT_H
#define SOFTSPACE_BROT_H

#include <stdint.h>
#include <stddef.h>

#define BROT_UNIFORM_SLOTS     64
#define BROT_BIG_LIMBS         24    /* Local child-chart Q32.736 window; parent boundaries sealed every 128 bits */
#define BROT_BIG_WORDS         (BROT_BIG_LIMBS + 1) /* [0]=sign (0/1), [1..24]=limbs */
#define BROT_PAGE_STEPS        1024  /* Pass H bounded streaming page length */
#define BROT_RING_PAGES        8     /* 8 resident 1024-step Pass H pages inside constant slab */
#define BROT_REF_MAX_LEN       (BROT_PAGE_STEPS * BROT_RING_PAGES) /* 8192 resident slots */
#define BROT_BLA_MIN_STEP      8
#define BROT_BLA_LEVELS        11    /* steps: 8, 16, 32, ..., 8192 */
#define BROT_BLA_MAX_NODES     2048  /* fine BLA + 1024-step Pass H super-BLA inside constant slab */
#define BROT_BLA_NODE_BYTES    56    /* 5 f64 (40 B) + 4 i32 (16 B) */
#define BROT_PAGE_BLA_MAX      512   /* up to 512 x 1024 = 524,288+ streamed steps in constant slab */

typedef enum {
    BROT_FAM_MANDELBROT   = 0,
    BROT_FAM_NEBULABROT   = 1,
    BROT_FAM_BUDDHABROT   = 2,
    BROT_FAM_BURNING_SHIP = 3,
    BROT_FAM_JULIA        = 4,
    BROT_FAM_TRICORN      = 5,
    BROT_FAM_MULTIBROT    = 6,
    BROT_FAM_NEWTON       = 7
} BrotFamily;

typedef enum {
    BROT_PAL_OBSIDIAN_SILVER    = 0,
    BROT_PAL_AQUARIUS_AMBER     = 1,
    BROT_PAL_SPECTRAL_BLACKBODY = 2,
    BROT_PAL_DISTANCE_RELIEF    = 3
} BrotPalette;

/* Uniform indices in Float64Array(64) */
enum {
    U_FAMILY          = 0,
    U_PALETTE         = 1,
    U_WIDTH           = 2,
    U_HEIGHT          = 3,
    U_CENTER_RE       = 4,
    U_CENTER_IM       = 5,
    U_LOG10_ZOOM      = 6,
    U_HALF_H_BASE     = 7,
    U_MAX_ITER        = 8,
    U_USE_PERTURB     = 9,
    U_JULIA_RE        = 10,
    U_JULIA_IM        = 11,
    U_POWER           = 12,
    U_EXPOSURE        = 13,
    U_PHASE_SHIFT     = 14,
    U_PSCALE_MANT     = 15,
    U_PSCALE_EXP      = 16,
    U_REF_LEN         = 17,
    U_BLA_NODES       = 18,
    U_BLA_LEVELS      = 19,
    U_DC_BOUND_MANT   = 20,
    U_DC_BOUND_EXP    = 21,
    U_NOVA_FLAG       = 22,
    U_METRO_BAND      = 23,
    U_METRO_MIN_ITER  = 24,
    U_METRO_MAX_ITER  = 25,
    U_METRO_PROPOSALS = 26,
    U_METRO_SEED_LO   = 27,
    U_METRO_SEED_HI   = 28,
    U_METRO_NORM_R    = 29,
    U_METRO_NORM_G    = 30,
    U_METRO_NORM_B    = 31,
    U_METRO_MONO      = 32,
    U_VESSEL_HARMONIC = 33,
    U_SSAA_GRID       = 34, /* 1 = single sample, 2 = 2x2, 3 = 3x3 linear-averaged SSAA */
    U_OUTPUT_X        = 35,
    U_OUTPUT_Y        = 36,
    U_OUTPUT_WIDTH    = 37  /* zero retains the full native row */
};

/* Exported WASM / C11 ABI */
double   *ss_brot_uniforms_ptr(void);
uint32_t *ss_brot_center_re_ptr(void);
uint32_t *ss_brot_center_im_ptr(void);
double   *ss_brot_ref_orbit_ptr(void);
uint8_t  *ss_brot_bla_ptr(void);
double   *ss_brot_probe_out_ptr(void);
uint32_t *ss_brot_rgba_ptr(uint32_t byte_len);
float    *ss_brot_tonemap_slab_ptr(uint32_t float_count);
float    *ss_brot_density_ptr(uint32_t float_count);
uint32_t  ss_brot_working_slab_bytes(void);

uint32_t  ss_brot_build_ref_bla(int32_t family, int32_t max_iter);
uint32_t  ss_brot_ingest_ref_page(int32_t family, int32_t page_idx, int32_t page_len, int32_t is_final);
uint32_t  ss_brot_load_dyn_page(int32_t page_idx, int32_t page_len);
int32_t   ss_brot_missed_page(void);
uint32_t  ss_brot_total_ref_len(void);
void      ss_brot_sync_paged_meta(int32_t total_len, int32_t dyn_page, int32_t tail_page, int32_t page_bla_cnt, int32_t bla_mode);
void      ss_brot_prepare_scene(void);
uint32_t  ss_brot_render_rows(int32_t y0, int32_t y1, uint32_t *rgba_out);
uint32_t  ss_brot_last_glitch_rebases(void);
uint32_t  ss_brot_probe_pixel(int32_t px, int32_t py);

/* Reversible Metropolis-Hastings Nebulabrot / Buddhabrot band integrator & tone mapper */
void      ss_brot_metro_clear(uint32_t pixel_count);
uint32_t  ss_brot_metro_accumulate(int32_t band, uint32_t proposals, uint32_t seed_lo, uint32_t seed_hi);
uint32_t  ss_brot_metro_last_accepted(void);
uint32_t  ss_brot_metro_tonemap_rows(int32_t y0, int32_t y1, uint32_t *rgba_out);
uint32_t  ss_brot_metro_tonemap_strip(int32_t y0, int32_t y1, int32_t src_y0, int32_t src_rows, uint32_t *rgba_out);

#endif /* SOFTSPACE_BROT_H */
