/*
 * liquidlight_core.h: universal display-observer optical transport primitive (reference core, revision -00)
 *
 * Strict ISO C11, zero external dependencies, zero floating-point operations.
 *   native:  cc -O3 -std=c11 -Wall -Wextra -Werror -ffp-contract=off
 *   wasm32:  clang --target=wasm32 -O3 -msimd128 -mbulk-memory -fno-builtin -nostdlib (0 imports)
 *
 * Three layers (draft-lmtlssss-liquidlight-00):
 *   Layer 1  world cavity: entities on a reversible integer integrator plus exact additive accumulators
 *            per fine cell and per caustic-plate texel (abelian group, history-free inverse).
 *   Layer 2  observation field: 32 B LiquidLightCell32 operators named by Skilling 3D Hilbert keys on an
 *            observer-aligned lattice (columns x 8 depth slabs), folded up a bounded hierarchy, plus the
 *            16 B LiquidLightPlate16 caustic plate in light space. Display-bounded; independent of entity count.
 *   Layer 3  observer lattice: one persistent 16 B LiquidLightObserver16 per device pixel with an inline
 *            N3a wake state. A query reads at most LL_STEP_BUDGET = 12 Layer-2 records.
 *
 * Every mutation of an observer, a cell, or a plate texel records a sparse N2 XOR tuple and moves a
 * position-bound 128-bit additive SipHash-2-4-128 sum. One display opportunity commits one 224 B
 * IMP-9 envelope.
 */
#ifndef LIQUIDLIGHT_CORE_H
#define LIQUIDLIGHT_CORE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__wasm__)
#define LL_API __attribute__((visibility("default")))
#else
#define LL_API
#endif

/* ── Carrier constants ─────────────────────────────────────────────────────────────────────────── */

#define LL_VACUUM_WORD     UINT32_C(0x3F800000) /* IEEE-754 +1.0f: normal-shell [1.0, 2.0) base  */
#define LL_MANT_MASK       UINT32_C(0x007FFFFF) /* 23 mantissa bits per lane                      */
#define LL_CRC17_POLY      UINT32_C(0x1685B)    /* x^17+x^16+x^14+x^13+x^11+x^6+x^4+x^3+x+1       */
#define LL_STEP_BUDGET     12u                  /* K: Layer-2 records read by one observer query  */
#define LL_SLABS           8u                   /* depth slabs per column (slab_bits = 3)         */
#define LL_LOBE_LEVEL      4u                   /* hierarchy level of the coarse lobe tap         */
#define LL_PHASE_M         UINT32_C(1474560000) /* integer phase lattice modulus, 22,500 * 2^16   */

/* N3a wake state of an observer (2-bit inline field, zero extra bytes) */
#define LL_N3A_SLEEP          0u /* every record this observer reads is unchanged: 0 reads, 0 writes */
#define LL_N3A_PHASE_TRACK    1u /* smooth caustic drift: register-level advance, bounded residual   */
#define LL_N3A_DELTA_OBSERVE  2u /* one bounded K-step query                                         */
#define LL_N3A_DISCONTINUITY  3u /* sharp edge, refraction, or radiance shock: query, history reset  */

/* Closure regime of a cell (same 2-bit field position) */
#define LL_CELL_VACUUM  0u /* no matter: skipped                                                  */
#define LL_CELL_SOFT    1u /* consolidated moments: coverage ramp, mean normal, variance          */
#define LL_CELL_CONIC   2u /* one resolved entity: exact conic edge at pixel precision            */
#define LL_CELL_SOLID   3u /* consolidated and fully covered                                      */

/* Delta class of a caustic-plate texel (same 2-bit field position) */
#define LL_PLATE_STATIC 0u
#define LL_PLATE_SMOOTH 1u /* |dE| <= LL_SMOOTH_DE on every channel: PHASE_TRACK may consume it   */
#define LL_PLATE_SHOCK  2u

#define LL_SMOOTH_DE       8   /* irradiance quanta (Q4.8) per display opportunity                 */
#define LL_TRACK_REFRESH   3u  /* PHASE_TRACK frames before an exact refresh                        */
#define LL_TRACK_EPSILON   16u /* stated residual bound of PHASE_TRACK in 10-bit radiance quanta    */
#define LL_SHOCK_DELTA     96u /* radiance step (10-bit quanta) classified as DISCONTINUITY         */

/* ── Binary layouts ────────────────────────────────────────────────────────────────────────────────
 *
 * All records are arrays of little-endian uint32 lanes. Every lane is 0x3F800000 | m with a 23-bit
 * mantissa field m, so every lane is an IEEE-754 float in [1.0, 2.0). The top 17 mantissa bits of the
 * last lane hold CRC-17 (generator 0x1685B, zero initial value, zero final XOR) over every lower mantissa
 * bit of the record. The all-ones-exponent-free vacuum record {1.0f, ...} is a valid codeword.
 *
 * LiquidLightObserver16 (16 B): one per device pixel, address a = y * W + x.
 *
 *   lane 0  m[22:0] = P[22:0]        lane 2  m[22:0] = P[68:46]
 *   lane 1  m[22:0] = P[45:23]       lane 3  m[3:0]  = P[72:69], m[5:4] = N3a, m[22:6] = CRC-17
 *
 *   73-bit payload P:
 *     [ 9: 0] radiance R (10-bit display-referred linear)        audited
 *     [19:10] radiance G                                          audited
 *     [29:20] radiance B                                          audited
 *     [41:30] dependency cell: level-4 Skilling Hilbert key       audited
 *     [42]    dependency cell valid                                audited
 *     [50:43] caustic sector mask (plate sectors read through refraction)   audited
 *     [62:51] floor sensitivity k (4 bits per channel)            audited
 *     [66:63] optical entropy                                      path-dependent
 *     [69:67] age (PHASE_TRACK frames since the last exact query)  path-dependent
 *     [72:70] epoch tag: 1 + (frame epoch mod 7) at the last touch  path-dependent
 *             (1..7 in every observed record, so only a never-observed observer is the vacuum record)
 *
 * LiquidLightPlate16 (16 B): one caustic-plate texel, same carrier codec, lane-aligned per channel.
 *     lane c (c = 0 r, 1 g, 2 b), mantissa bits:
 *       [11: 0] E_c xor E0_c  (irradiance Q4.8; vacuum reads as base irradiance)
 *       [19:12] dE_c (int8)   (change in the texel's last epoch)
 *       [22:20] epoch bits [3c+2 : 3c]
 *     lane 3: [3:0] epoch bits [12:9] | [5:4] delta class (STATIC, SMOOTH, SHOCK) | [22:6] CRC-17
 *     epoch is the frame epoch mod 8192 of the last change.
 *
 * LiquidLightCell32 (32 B): one Layer-2 transport operator (two paired 16 B particles, 8 lanes).
 *
 *   lane 0  alpha[7:0]  | tau_r[15:8] | amp[22:16]
 *   lane 1  tau_g[7:0]  | tau_b[15:8] | var[22:16]
 *   lane 2  eta[7:0]    | sigma[15:8] | lens[19:16] | count class[22:20]
 *   lane 3  nu[7:0]     | nv[15:8]    | Le_r[20:16] | epoch[1:0] at [22:21]
 *   lane 4  conic a     | conic b     | Le_g[20:16] | epoch[3:2] at [22:21]
 *   lane 5  conic c     | conic d     | Le_b[20:16] | epoch[5:4] at [22:21]
 *   lane 6  conic e     | conic f     | epoch[12:6] at [22:16]
 *   lane 7  reserved[3:0] = 0 | regime[5:4] | CRC-17[22:6]
 *
 *   alpha  mean coverage of the cell footprint (0..255)      amp    coverage inside the conic (0..127)
 *   tau    optical depth toward the observer, Q3.5 log2 units, 255 = opaque
 *   eta    refractive deflection gain                         sigma  scattering weight
 *   lens   radial (lens) deflection gain of a resolved droplet
 *   nu,nv  mean surface normal, lateral components, int8 (viewer-facing component from a table)
 *   var    microfacet variance (0 = flat facet, 127 = isotropic)
 *   Le     emission, 5 bits per channel
 *   conic  CONIC: A x^2 + B xy + C y^2 + D x + E y + F <= 0 in cell-normalized pixel coordinates (int8 each)
 *          SOFT:  d, e hold the coverage gradient
 *   epoch  frame epoch mod 8192 of the last content change (monotonic in forward time)
 */

typedef struct { uint32_t lane[4]; } LiquidLightObserver16;
typedef struct { uint32_t lane[4]; } LiquidLightPlate16;
typedef struct { uint32_t lane[8]; } LiquidLightCell32;

/* LiquidLightFrameHeader (128 B, little-endian): one per display opportunity. */
typedef struct {
    uint32_t magic;            /*   0  "LLF0" = 0x30464C4C                                  */
    uint16_t version;          /*   4  0                                                    */
    uint16_t header_bytes;     /*   6  128                                                  */
    uint32_t width;            /*   8  observer lattice width in device pixels              */
    uint32_t height;           /*  12  observer lattice height in device pixels             */
    uint8_t  cell_shift;       /*  16  log2 device pixels per fine lateral cell             */
    uint8_t  lattice_bits;     /*  17  Lu: fine lateral level of the Hilbert hierarchy      */
    uint8_t  slab_bits;        /*  18  3                                                    */
    uint8_t  plate_bits;       /*  19  Lp: caustic plate is 2^Lp x 2^Lp texels              */
    uint8_t  step_budget;      /*  20  K = 12                                               */
    uint8_t  flags;            /*  21  LL_FRAME_*                                           */
    uint16_t max_steps;        /*  22  largest step count of any query in this frame        */
    int64_t  frame_epoch;      /*  24  signed reversible display clock                      */
    uint64_t world_tick;       /*  32  Layer-1 tick after this frame                        */
    uint32_t n3a_count[4];     /*  40  observers per N3a state after this frame             */
    uint32_t woken;            /*  56  observers touched by a query or a track advance      */
    uint32_t patch_observers;  /*  60  N2 tuples recorded for observers                     */
    uint32_t patch_cells;      /*  64  N2 tuples recorded for cells                         */
    uint32_t patch_plate;      /*  68  N2 tuples recorded for plate texels                  */
    uint64_t sum_obs[2];       /*  72  additive seal sum of the observer lattice (128-bit)  */
    uint64_t sum_cell[2];      /*  88  additive seal sum of the cell slab                   */
    uint64_t sum_plate[2];     /* 104  additive seal sum of the caustic plate               */
    uint64_t chain;            /* 120  running SipHash chain over all prior frame headers   */
} LiquidLightFrameHeader;

#define LL_FRAME_MAGIC       UINT32_C(0x30464C4C)
#define LL_FRAME_STEP_EXACT  0x01u /* this frame is held in the step-exact ring             */
#define LL_FRAME_ANCHOR      0x02u /* state equals the anchor                               */
#define LL_FRAME_REWOUND     0x04u /* reached by an involutory undo                         */

/* IMP-9 envelope (224 B): 64 B four-carrier header + 160 B frame, layout-compatible with
 * SsSealVault header[4] and SsHwm1Oracle160 of the softspace reference substrate. */
typedef struct {
    uint32_t magic;                /* [0..3]     "HWMO" = 0x4F4D5748                          */
    uint32_t flags;                /* [4..7]     SL(2, F_65521) step state: q | p << 16       */
    uint64_t epoch;                /* [8..15]    frame epoch (two's complement)               */
    uint8_t  dk_chain[32];         /* [16..47]   delayed-key chain, advanced once per commit  */
    uint8_t  prev_hash[32];        /* [48..79]   SHA-256 of the previous 160 B frame          */
    uint8_t  world_root[32];       /* [80..111]  SHA-256 binding lattice shape and three sums */
    uint8_t  payload_merkle16[32]; /* [112..143] 16-shard Merkle-SHA256 over header64 || frame header */
    uint8_t  siphash128[16];       /* [144..159] SipHash-2-4-128 over bytes [0..143]          */
} LiquidLightOracle160;

typedef struct {
    uint32_t header[16];           /* four 16 B carriers: sealed bytes, epoch, 128-bit tag    */
    LiquidLightOracle160 frame;
} LiquidLightSeal224;

/* ── Configuration and ledgers ─────────────────────────────────────────────────────────────────── */

typedef struct {
    uint32_t width;         /* device pixels                                                  */
    uint32_t height;
    uint32_t cell_shift;    /* 3..5 (8, 16 or 32 device pixels per fine cell); 0 selects 4     */
    uint32_t plate_bits;    /* 7..11; 0 selects 10                                             */
    uint32_t max_entities;  /* Layer-1 capacity                                                */
    uint32_t ring_bytes;    /* byte budget of the step-exact N2 ring; 0 selects 32 MiB         */
    uint32_t flags;         /* LL_CFG_*                                                        */
    uint32_t reserved;      /* LL_CFG_SETTLED: lane [7:0], lanes [15:8], log2 rows of a stripe [19:16] (0 selects 5) */
    uint64_t seal_key[2];   /* 128-bit seal key                                                */
} LlConfig;

#define LL_CFG_FRAMEBUFFER 0x1u /* maintain an RGBA8 present buffer (W * H * 4 bytes)          */
#define LL_CFG_SETTLED     0x2u /* observers of an external law: see ll_settle_run              */
#define LL_CFG_CODED       0x4u /* settled samples stand in the display's own code: shown as they are, upper eight bits */
#define LL_CFG_BYTES       0x8u /* settled samples are the display's own bytes, R | G << 8 | B << 16, and the present buffer is the observers themselves */

/* Section 4 ledgers. Each column is reported on its own; no column is summed into another. */
typedef struct {
    /* Ledger 1: logical world */
    uint64_t entities;              /* logical world entities                                  */
    uint64_t entities_moving;       /* entities that emitted deltas in the last world step     */
    uint64_t deposit_updates;       /* accumulator updates in the last world step              */
    uint64_t accumulator_overflow;  /* validity bound of the additive accumulators exceeded    */
    /* Ledger 2: resident slab bytes */
    uint64_t bytes_observers;
    uint64_t bytes_cells;
    uint64_t bytes_plate;
    uint64_t bytes_accumulators;
    uint64_t bytes_entities;
    uint64_t bytes_ring;
    uint64_t bytes_xor_blocks_peak;
    uint64_t bytes_work;            /* wake map, lists, key tables                             */
    uint64_t bytes_framebuffer;
    uint64_t bytes_arena;
    /* Ledger 3: observer work, last frame */
    uint64_t observers;
    uint64_t woken;
    uint64_t n3a[4];
    uint64_t query_steps;           /* Layer-2 records read by queries                         */
    uint64_t query_count;
    uint64_t max_steps;             /* largest step count of any query since init              */
    uint64_t wake_candidates;       /* observer records read while resolving wake footprints   */
    uint64_t cells_changed;
    uint64_t plate_changed;
    uint64_t sharp_queries;         /* queries that crossed a resolved (conic) cell            */
    uint64_t soft_queries;          /* queries that crossed only consolidated cells            */
    uint64_t changed_queries;       /* queries whose audited bits differ from the stored observer */
    uint64_t track_advances;        /* PHASE_TRACK register-level advances (no query)          */
    uint64_t deferred_tiles;        /* tiles held for later because they lie outside the visible rectangle */
    /* cumulative transition counts t[from][to] */
    uint64_t transitions[4][4];
    /* Ledger 3b: rewind and integrity */
    uint64_t ring_frames;
    uint64_t ring_bytes_used;
    uint64_t folded_frames;
    uint64_t xor_blocks_in_use;
    uint64_t xor_blocks_peak;
    uint64_t freelist_fragments;
    uint64_t seal_commits;
} LlStats;

/* ── Arena and lifecycle ───────────────────────────────────────────────────────────────────────── */

LL_API uint64_t ll_arena_bytes(const LlConfig *cfg);
/* Returns 0 on success. The arena is caller-provided, 16-byte aligned, and zero-filled or not: the core
 * writes every byte it reads. One instance per process (or per wasm module instance). */
LL_API int32_t  ll_init(void *arena, uint64_t arena_bytes, const LlConfig *cfg);
LL_API const LlStats *ll_stats(void);
LL_API const LiquidLightFrameHeader *ll_frame_header(void);
LL_API uint32_t ll_lattice_info(uint32_t which); /* 0 U, 1 V, 2 Lu, 3 Lp, 4 cells, 5 texels, 6 cell_shift */

/* ── Layer 1: world cavity ─────────────────────────────────────────────────────────────────────── */

#define LL_KIND_SHARD    0u /* thin refractive disc; projects to an ellipse                      */
#define LL_KIND_DROPLET  1u /* refractive sphere; projects to a circle                           */
#define LL_KIND_EMITTER  2u /* emissive, scattering parcel (adapters)                            */

typedef struct {
    uint8_t tau[3];   /* optical depth toward the observer per channel, Q3.5                     */
    uint8_t eta;      /* deflection gain                                                         */
    uint8_t sigma;    /* scattering weight                                                       */
    uint8_t var;      /* intrinsic microfacet variance, 0..127                                   */
    uint8_t lens;     /* 0..15                                                                   */
    uint8_t le[3];    /* emission, 5 bits per channel                                            */
    uint8_t shadow[3];/* optical depth along the key light per channel, Q3.5                     */
    uint8_t focus;    /* caustic focus gain, Q4 (16 = all intercepted light lands in the spot)   */
    uint8_t pad[2];
} LlMaterial;

LL_API int32_t ll_material_set(uint32_t slot, const LlMaterial *m); /* slots 0..15 */

/* Adds an entity at rest. pos is world (X right, Y up, Z away) in Q8 device pixels; radius in Q4.
 * tilt and azimuth are orientation phases on Z_M. Returns the entity id or a negative code. */
LL_API int32_t ll_entity_add(uint32_t kind, uint32_t material, int32_t x, int32_t y, int32_t z,
                             uint32_t radius_q4, uint32_t tilt_phase, uint32_t azimuth_phase);
/* Sets velocity (Q8 px per tick) and tumble rate; the entity becomes ballistic at the next world step. */
LL_API int32_t ll_entity_launch(uint32_t id, int32_t vx, int32_t vy, int32_t vz, uint32_t omega);
LL_API uint32_t ll_entity_count(void);

/* Direct additive deposit into one fine cell. sign is +1 or -1; the caller removes exactly what it added.
 * area_q8 is covered device pixels * 256. The deposit is a boundary event: the core logs it and a rewind
 * removes it. Returns -3, with the state unchanged, when the event log is full. */
LL_API int32_t ll_deposit_cell(uint32_t cu, uint32_t cv, uint32_t slab, uint32_t material,
                               uint32_t area_q8, int32_t nu, int32_t nv, int32_t sign);
/* The same deposit for a client that owns a reversible world of its own. The core keeps no event for it,
 * so its count is unbounded. Rewind contract: before ll_undo_frame or ll_unfold_to_anchor the client applies
 * the opposite exchange for every exchange it made after the state it returns to. */
LL_API int32_t ll_exchange_cell(uint32_t cu, uint32_t cv, uint32_t slab, uint32_t material,
                                uint32_t area_q8, int32_t nu, int32_t nv, int32_t sign);
/* The same contract for a whole entity: ll_entity_add's contribution enters (+1) or leaves (-1), unlogged. */
LL_API int32_t ll_exchange_entity(uint32_t kind, uint32_t material, int32_t x, int32_t y, int32_t z,
                                  uint32_t radius_q4, uint32_t tilt_phase, uint32_t azimuth_phase, int32_t sign);
/* Boundary events (entity add and launch, cell deposit, ripple toggle, fracture, scene build) share one log of
 * LL_EVENT_LOG_CAPACITY entries between anchors. A full log refuses the next event (code -4, or -3 for a cell
 * deposit) before any state changes; ll_anchor empties the log. */
#define LL_EVENT_LOG_CAPACITY 4096u

/* Optics and camera constants of the query frame. Valid only while the lattice is still vacuum (before the
 * first deposit and the first frame); returns 0 on success. index selects the channel or component. */
#define LL_OPT_E0            1u  /* base irradiance of the reference surface, Q4.8, index 0..2            */
#define LL_OPT_LIGHT         2u  /* direction toward the key light, Q7, index 0..2 (u, v, viewer)         */
#define LL_OPT_HALF          3u  /* half vector, Q7, index 0..2                                           */
#define LL_OPT_KEY           4u  /* key light radiance, 65535 = display full scale, index 0..2            */
#define LL_OPT_ENV_LO        5u
#define LL_OPT_ENV_HI        6u
#define LL_OPT_FLOOR_A       7u  /* reference-surface albedo 0..255, index 0..2                           */
#define LL_OPT_FLOOR_B       8u
#define LL_OPT_FLOOR_LINE    9u
#define LL_OPT_FLOOR_PERIOD  10u /* log2 of the grid period in device pixels                              */
#define LL_OPT_DISPERSION    11u /* per-channel deflection gain, Q8, index 0..2                           */
#define LL_OPT_DEFL_MAX      12u /* bound of the accumulated deflection, Q4 device pixels (<= 1024)       */
#define LL_OPT_CAMERA        13u /* index 0 cos pitch Q14, 1 sin pitch Q14, 2 origin row Q8, 3 near depth Q8, 4 slab thickness Q8 */
#define LL_OPT_GRAVITY       14u /* Q8 device pixels per tick squared                                     */
#define LL_OPT_SHADOW        15u /* index 0 kx Q14, 1 kz Q14 (reference-surface shadow offset per unit height) */
LL_API int32_t ll_optics_set(uint32_t field, uint32_t index, int32_t value);
/* Holds every observer for one exact re-observation at the next frame (camera or presentation change). */
LL_API void    ll_invalidate_all(void);
/* The same for the fine columns that overlap a device-pixel rectangle (half-open). */
LL_API void    ll_invalidate_rect(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1);

/* Reference scene: a glass of water built from n bonded fragments on the reference surface. */
LL_API int32_t ll_scene_glass_build(uint32_t n_entities, uint64_t seed);
LL_API int32_t ll_scene_ripple(uint32_t on);   /* calm ripple of the water surface (exact 8-tick period) */
LL_API int32_t ll_scene_fracture(void);        /* releases every bond with the impact impulse           */
LL_API uint32_t ll_scene_info(uint32_t which); /* 0 glass px (bbox area), 1 shards, 2 droplets, 3 ripple entities */

/* ── Frame protocol: exactly one of these sequences per display opportunity ────────────────────── */

/* World step (world_ticks may be 0), accumulator projection, hierarchy fold, wake resolution.
 * Returns the number of active observers. */
LL_API uint32_t ll_frame_begin(uint32_t world_ticks);
LL_API uint32_t ll_active_count(void);
LL_API const uint32_t *ll_active_list(void); /* observer addresses (y * width + x) */
/* Query and commit active observers [first, first + count). Returns the largest step count. */
LL_API uint32_t ll_observe_batch(uint32_t first, uint32_t count);
/* Split form for an external query backend (Metal): samples are 3 words per active observer. */
LL_API void     ll_commit_batch(uint32_t first, uint32_t count, const uint32_t *samples);
/* Sleep transitions, N2 frame close, seal commit. */
LL_API void     ll_frame_end(void);

/* The settled lattice (LL_CFG_SETTLED): observers of an external law that finds its own changes.
 *
 * The arena is 4 B per device pixel with LL_CFG_BYTES, or 4 B and 4 B more with LL_CFG_FRAMEBUFFER. It holds no cell, no plate, no active list and no
 * ring: the law owns the world, the law's inverse owns the past, and a frame is a run of samples between
 * ll_frame_begin(0) and ll_frame_end(). An observer that already holds its sample sleeps through the run with 0 writes.
 * Any other takes the sample and is at rest again at once, and a count of its row goes with the change.
 *
 * An observer is held open as one word. Its 16-byte record is a function of that word alone, written when it is asked for,
 * so the seal of a surface is a function of the picture and of nothing else: the way back gives the seal of the way out.
 *
 * One surface is dealt to `lanes` instances in stripes of rows. A lane allocates its own rows only and addresses, hashes
 * and seals every observer by its place on the whole surface, so the sums of the lanes add to the sum of the whole. */
LL_API uint32_t ll_settle_run(uint32_t x0, uint32_t y, uint32_t n, const uint32_t *rgb10); /* R[9:0] | G[19:10] | B[29:20]; returns observers changed */
LL_API int32_t  ll_settled_seal(void);       /* seals what has changed since the last seal. 1, or 0 when an observer was written by anything but a run */
LL_API int32_t  ll_settled_words(uint32_t x, uint32_t y, uint32_t *out4);        /* the record of one observer of this lane, as it stands in the seal */
LL_API void     ll_settled_sum_add(uint64_t sum[2], const uint64_t other[2]);   /* the observer sums of two lanes, as one */
LL_API int32_t  ll_settled_row(uint32_t y);  /* row of this lane's present buffer that holds surface row y, or -1 */
LL_API void     ll_settled_forget(uint32_t y0, uint32_t y1);                     /* gives up rows [y0, y1): another instance holds them now. the seal goes with them */
LL_API int32_t  ll_settled_span(uint32_t y, uint32_t *out2);                     /* the columns [out2[0], out2[1]) of row y that changed in this frame, or 0: what there is to send to the screen */
LL_API uint32_t ll_settled_audit_row(uint32_t y, const uint32_t *rgb10); /* observers of row y that differ from a fresh query */

/* Pure query of one pixel against the current Layer 2 (no state change). out3 receives the sample. */
LL_API void     ll_query_pixel(uint32_t x, uint32_t y, uint32_t *out3);
/* Full-recompute audit of rows [y0, y1): compares every observer's audited fields against a fresh query.
 * Returns the number of state_mismatch observers. Track residuals are collected into the audit ledger. */
LL_API uint32_t ll_audit_rows(uint32_t y0, uint32_t y1);
/* Same audit against externally computed samples (3 words per pixel, row-major from row y0). */
LL_API uint32_t ll_audit_rows_external(uint32_t y0, uint32_t y1, const uint32_t *samples);
LL_API uint32_t ll_audit_info(uint32_t which); /* 0 track observers seen, 1 max track residual, 2 residual violations, 3 deferred skipped */
LL_API void     ll_audit_reset(void);

/* Visible rectangle in device pixels (half-open). Observers outside it keep their addresses on the
 * full camera plane and are held; they are observed when the rectangle next covers them. */
LL_API void     ll_set_visible_rect(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1);

/* Present buffer (only with LL_CFG_FRAMEBUFFER): RGBA8, row-major, plus the dirty rectangle of the frame. */
LL_API uint8_t *ll_framebuffer(void);
/* Derives the whole present buffer from the observer lattice (after a restore). Returns the number of pixels
 * whose bytes changed. A rewind keeps the buffer in step by itself and reports its rectangle below. */
LL_API uint32_t ll_framebuffer_rebuild(void);
LL_API uint32_t ll_present_rect(uint32_t which); /* 0 x0, 1 y0, 2 x1, 3 y1 (empty when x0 >= x1) */

/* ── N2 involutory rewind ──────────────────────────────────────────────────────────────────────── */

/* Declares the current state the anchor. Requires zero active observers. Returns 0 on success. */
LL_API int32_t  ll_anchor(void);
/* Undoes the newest step-exact frame (world, cells, plate, observers, envelope). Returns 1 when a
 * frame was undone, 0 when the ring is empty. */
LL_API int32_t  ll_undo_frame(void);
/* Unwinds every frame since the anchor: ring frames in reverse, then the per-slot XOR blocks, and every
 * boundary event since the anchor, including events that no frame has absorbed yet.
 * Returns the number of frames unwound. */
LL_API int32_t  ll_unfold_to_anchor(void);

/* ── Integrity ─────────────────────────────────────────────────────────────────────────────────── */

LL_API const LiquidLightSeal224 *ll_seal_envelope(void);
LL_API int32_t  ll_seal_verify_envelope(void);          /* O(1): 224 B envelope against the running sums */
LL_API int32_t  ll_seal_audit(void);                    /* O(lattice): recompute all three sums          */
LL_API uint32_t ll_parity_scan(void);                   /* O(lattice): records whose shell or CRC fails  */
LL_API int32_t  ll_observer_read(uint32_t address, uint32_t *out_rgb10, uint32_t *out_n3a); /* fail-closed */
LL_API uint32_t *ll_observer_words(void);               /* raw lattice (tests and mutation checks)       */
LL_API uint32_t *ll_cell_words(void);
LL_API uint32_t *ll_plate_words(void);
LL_API uint32_t *ll_seal_words(void);                   /* raw 224 B envelope (mutation checks)          */
/* Recomputes every cell and texel from the accumulators and compares content with the stored slab. */
LL_API uint32_t ll_verify_layer2(void);
/* Verification and backend access: 0 cell accumulators, 1 plate accumulators, 2 entities,
 * 3 level-4 Hilbert key table (2048 words), 4 query frame constants (LlQueryFrame). */
LL_API void    *ll_debug_ptr(uint32_t which);
LL_API uint64_t ll_debug_bytes(uint32_t which);
/* Zeroes every accumulator and deposits every entity again (entity-only worlds). */
LL_API void     ll_rebuild_accumulators(void);

/* ── Primitives exposed for verification ───────────────────────────────────────────────────────── */

LL_API uint64_t ll_hilbert3_encode(uint32_t x, uint32_t y, uint32_t z, uint32_t bits);
LL_API void     ll_hilbert3_decode(uint64_t key, uint32_t bits, uint32_t *x, uint32_t *y, uint32_t *z);
LL_API uint32_t ll_crc17(const uint32_t *lanes, uint32_t n_lanes);
LL_API int32_t  ll_carrier16_check(const uint32_t *lanes);
LL_API int32_t  ll_cell32_check(const uint32_t *lanes);
LL_API void     ll_siphash24_128(const uint8_t key[16], const uint8_t *msg, uint32_t len, uint8_t out[16]);
LL_API void     ll_sha256(const uint8_t *msg, uint32_t len, uint8_t out[32]);
LL_API void     ll_merkle16_sha256(const uint8_t *msg, uint32_t len, uint8_t out[32]);

/* Independent per-entity reference (verification and cost control): transmittance of the pixel's ray through
 * every entity, composed one entity at a time with no Layer 2. Work is O(entities). out3 is Q16 per channel. */
LL_API void     ll_naive_transmittance(uint32_t x, uint32_t y, uint32_t *out3);
/* Rebuilds the 224 B envelope of the current frame `reps` times without advancing its chains (timing only). */
LL_API void     ll_bench_seal_commit(uint32_t reps);
/* Computes `reps` position-bound carrier tags and returns their folded sum (timing only). */
LL_API uint64_t ll_bench_carrier_tags(uint32_t reps);

/* Negative-control hooks (verification only). Each makes one counter leave zero. */
#define LL_NC_SUPPRESS_WAKE   1u /* the next frame drops the primary wake of every changed cell   */
#define LL_NC_LEAK_BLOCK      2u /* the next unfold keeps one XOR block allocated                 */
#define LL_NC_SKIP_FOLD       3u /* the next frame skips one hierarchy fold                       */
LL_API void     ll_negative_control(uint32_t which);

#ifdef __cplusplus
}
#endif

#endif /* LIQUIDLIGHT_CORE_H */
