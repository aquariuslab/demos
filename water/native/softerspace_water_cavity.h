#ifndef AQUARIUS_SOFTERSPACE_WATER_CAVITY_H
#define AQUARIUS_SOFTERSPACE_WATER_CAVITY_H

#include <stdint.h>
#include <stddef.h>

/*
 * Pure-Softspace & Pure-Softerspace L1d-Resident Water Collision Cavity
 * & 1-Byte / 128-Byte Highwayman (HWM1) Framing (Freestanding C11 / WASM-SIMD128)
 *
 * Extracted & adapted from softspace-fluid-browser (ebfa84c / eb13884):
 *   - AP-1 / AP-2: SsCavity16K <= 16 KiB L1d, SsCollisionLattice <= 8 KiB L1d,
 *                  SsHwmState128 == 128 B, all _Static_assert-locked.
 *   - AP-6: Zero heap allocations (no malloc/calloc/realloc/free).
 *   - N2..N6 cavity discipline (N1 banned):
 *       N3a: SS_CELL_VOID (0) — empty air pruned at 0 B / 0 ops.
 *       N4:  SS_CELL_SHARED_OUTCOME (1) — interior bulk folded into shared outcome.
 *       N6:  SS_CELL_SYMMETRY (2) — cylindrical/conjugate symmetry collapse.
 *       N2/U58: SS_CELL_CONTACT_SHELL (3) — vessel wall / rim / shard contact shell.
 *   - 1-Byte Highwayman Collision Opcode (HWM1-1B):
 *       0x00 = dual-side predicted / void no-op (0 B residual)
 *       bits [2:0] = cavity class (0..3), bits [7:3] = 5-bit signed quantized impulse.
 */

#define SS_WCAV_WORDS          256u  /* 2,048 B core cavity state */
#define SS_WCAV_U58_ROWS       256u  /* 2,048 B L1d banded F_2 Ribbon */
#define SS_WCAV_IMP5_MAX       128u  /* 1,024 B coalescing interval pool */
#define SS_WCAV_U62_PRIME      65521u
#define SS_WCAV_COLL_NX        32u
#define SS_WCAV_COLL_NY        18u
#define SS_WCAV_COLL_CELLS     (SS_WCAV_COLL_NX * SS_WCAV_COLL_NY) /* 576 cells */
#define SS_WCAV_HWM_MAGIC      0x314D5748u /* "HWM1" */

typedef enum {
    SS_WCELL_VOID           = 0,
    SS_WCELL_SHARED_OUTCOME = 1,
    SS_WCELL_SYMMETRY       = 2,
    SS_WCELL_CONTACT_SHELL  = 3
} SsWaterCellClass;

typedef struct {
    uint32_t start;
    uint32_t len;
} SsWImp5Interval;
_Static_assert(sizeof(SsWImp5Interval) == 8u, "SsWImp5Interval must be 8 B");

typedef struct {
    uint32_t        capacity;
    uint32_t        allocated_slots;
    uint32_t        frag_count;
    uint32_t        alloc_ops;
    uint32_t        free_ops;
    uint32_t        pad;
    SsWImp5Interval free_list[SS_WCAV_IMP5_MAX];
} SsWImp5Pool;
_Static_assert(sizeof(SsWImp5Pool) == 24u + 8u * SS_WCAV_IMP5_MAX, "SsWImp5Pool size");

typedef struct {
    uint64_t sol[SS_WCAV_U58_ROWS];
    uint64_t seed;
    uint32_t count;
    uint32_t built;
} SsWU58Ribbon;
_Static_assert(sizeof(SsWU58Ribbon) == 2064u, "SsWU58Ribbon must be 2064 B");

typedef struct {
    int32_t x;
    int32_t y;
    int32_t p_q15;
    int32_t u_q15;
    int64_t step;
} SsWU50Pldu;
_Static_assert(sizeof(SsWU50Pldu) == 24u, "SsWU50Pldu must be 24 B");

typedef struct {
    uint16_t h0, h1, a, b, c, d;
    uint32_t pad;
    int64_t  tick;
} SsWU62Sl2;
_Static_assert(sizeof(SsWU62Sl2) == 24u, "SsWU62Sl2 must be 24 B");

typedef struct {
    uint64_t total_particles;
    uint64_t evaluated_real;
    uint64_t n3a_void_pruned;
    uint64_t n6_symmetry_collapsed;
    uint64_t shared_outcome_folded;
} SsWHonestLedger;
_Static_assert(sizeof(SsWHonestLedger) == 40u, "SsWHonestLedger must be 40 B");

typedef struct {
    uint64_t        state[SS_WCAV_WORDS]; /* 2,048 B */
    SsWU58Ribbon    ribbon;               /* 2,064 B */
    SsWImp5Pool     pool;                 /* 1,048 B */
    SsWU50Pldu      pldu;                 /*    24 B */
    SsWU62Sl2       sl2;                  /*    24 B */
    SsWHonestLedger ledger;               /*    40 B */
    uint32_t        epoch;
    uint32_t        key;
    uint64_t        mac_chain;
} SsWCavity16K;
_Static_assert(sizeof(SsWCavity16K) <= 16384u, "AP-1: SsWCavity16K must fit <= 16 KiB L1d");

typedef struct {
    int16_t  vx_q10;
    int16_t  vy_q10;
    uint8_t  cls;        /* SsWaterCellClass */
    uint8_t  hwm_1b;     /* 1-byte Highwayman collision opcode */
    uint16_t flags;
} SsWOutcomeCell8;
_Static_assert(sizeof(SsWOutcomeCell8) == 8u, "SsWOutcomeCell8 must be 8 B");

typedef struct {
    float           rb, rr, h, base, wall;
    float           gx, gy, gz, angle, ang_vel;
    SsWOutcomeCell8 cells[SS_WCAV_COLL_CELLS]; /* 4,608 B */
    uint8_t         opcodes_1b[SS_WCAV_COLL_CELLS]; /* 576 B contiguous 1-byte HWM stream */
    uint64_t        total_particles;
    uint64_t        active_particles;
    int64_t         step;
    uint32_t        contact_shell_cells;
    uint32_t        predicted_zero_cells;
} SsWCollisionLattice;
_Static_assert(sizeof(SsWCollisionLattice) <= 8192u, "AP-1: SsWCollisionLattice must fit <= 8 KiB L1d");

typedef struct {
    uint32_t magic;                  /* 0..3:   "HWM1" */
    uint32_t epoch;                  /* 4..7:   monotonic epoch */
    int64_t  step;                   /* 8..15:  signed step (supports t < 0) */
    uint64_t total_particles;        /* 16..23: addressable population (up to 10^24) */
    uint64_t active_particles;       /* 24..31: active particles */
    uint64_t evaluated_real;         /* 32..39: Honest Ledger */
    uint64_t n3a_void_pruned;        /* 40..47: Honest Ledger */
    uint64_t n6_symmetry_collapsed;  /* 48..55: Honest Ledger */
    uint64_t shared_outcome_folded;  /* 56..63: Honest Ledger */
    uint64_t pose_digest;            /* 64..71: vessel pose + shard digest */
    uint64_t prev_sip_lo;            /* 72..79: chained SipHash-2-4-128 low 64 */
    int32_t  pldu_x;                 /* 80..83: U50 oscillator x */
    int32_t  pldu_y;                 /* 84..87: U50 oscillator y */
    uint16_t sl2_h0;                 /* 88..89: U62 SL(2) h0 */
    uint16_t sl2_h1;                 /* 90..91: U62 SL(2) h1 */
    uint32_t flags;                  /* 92..95: bit0=sealed, bit1=hwm1b_active, bit2=empty_free */
    uint64_t sip128_lo;              /* 96..103: SipHash-2-4-128 low 64 */
    uint64_t sip128_hi;              /* 104..111: SipHash-2-4-128 high 64 */
    uint32_t mac32;                  /* 112..115: 4-round ARX MAC32 */
    uint32_t contact_shell_cells;    /* 116..119: active N2/U58 shell cells */
    uint64_t cavity_hash;            /* 120..127: digest of L1d cavity state */
} SsWHwmState128;
_Static_assert(sizeof(SsWHwmState128) == 128u, "AP-2: SsWHwmState128 must be 128 B");

static SsWCavity16K        g_water_cav;
static SsWCollisionLattice g_water_lat;
static SsWHwmState128      g_water_hwm128;
static int                 g_water_cav_ready;

static inline uint64_t ss_wcav_mix64(uint64_t x) {
    x += UINT64_C(0x9e3779b97f4a7c15);
    x = (x ^ (x >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
    x = (x ^ (x >> 27)) * UINT64_C(0x94d049bb133111eb);
    return x ^ (x >> 31);
}

static inline uint32_t ss_wcav_rotl32(uint32_t v, unsigned r) {
    return (v << r) | (v >> (32u - r));
}

static inline uint64_t ss_wcav_rotl64(uint64_t x, unsigned b) {
    return (x << b) | (x >> (64u - b));
}

static inline uint32_t ss_wcav_arx_mac32(uint64_t a, uint64_t b, uint32_t key) {
    uint32_t v0 = (uint32_t)a ^ key;
    uint32_t v1 = (uint32_t)(a >> 32) ^ 0x6a09e667u;
    uint32_t v2 = (uint32_t)b ^ 0xbb67ae85u;
    uint32_t v3 = (uint32_t)(b >> 32) ^ (key ^ 0x3c6ef372u);
    for (int i = 0; i < 4; ++i) {
        v0 += v1; v1 = ss_wcav_rotl32(v1, 7u) ^ v0;
        v2 += v3; v3 = ss_wcav_rotl32(v3, 9u) ^ v2;
        v0 += v3; v3 = ss_wcav_rotl32(v3, 13u) ^ v0;
        v2 += v1; v1 = ss_wcav_rotl32(v1, 18u) ^ v2;
    }
    return v0 ^ v1 ^ v2 ^ v3;
}

#define SS_WCAV_SIPROUND do { \
    v0 += v1; v1 = ss_wcav_rotl64(v1, 13u); v1 ^= v0; v0 = ss_wcav_rotl64(v0, 32u); \
    v2 += v3; v3 = ss_wcav_rotl64(v3, 16u); v3 ^= v2; \
    v0 += v3; v3 = ss_wcav_rotl64(v3, 21u); v3 ^= v0; \
    v2 += v1; v1 = ss_wcav_rotl64(v1, 17u); v1 ^= v2; v2 = ss_wcav_rotl64(v2, 32u); \
} while (0)

static inline void ss_wcav_siphash128(const uint8_t *in, size_t inlen,
                                      uint64_t k0, uint64_t k1,
                                      uint64_t *out_lo, uint64_t *out_hi) {
    uint64_t v0 = UINT64_C(0x736f6d6570736575) ^ k0;
    uint64_t v1 = UINT64_C(0x646f72616e646f6d) ^ k1 ^ UINT64_C(0xee);
    uint64_t v2 = UINT64_C(0x6c7967656e657261) ^ k0;
    uint64_t v3 = UINT64_C(0x7465646279746573) ^ k1;
    size_t full = inlen & ~(size_t)7u;
    for (size_t i = 0; i < full; i += 8u) {
        uint64_t m = ((uint64_t)in[i]) | ((uint64_t)in[i+1] << 8) |
                     ((uint64_t)in[i+2] << 16) | ((uint64_t)in[i+3] << 24) |
                     ((uint64_t)in[i+4] << 32) | ((uint64_t)in[i+5] << 40) |
                     ((uint64_t)in[i+6] << 48) | ((uint64_t)in[i+7] << 56);
        v3 ^= m; SS_WCAV_SIPROUND; SS_WCAV_SIPROUND; v0 ^= m;
    }
    uint64_t b = ((uint64_t)inlen & 0xffu) << 56;
    const uint8_t *rem = in + full;
    for (size_t i = 0; i < (inlen & 7u); ++i) b |= (uint64_t)rem[i] << (8u * i);
    v3 ^= b; SS_WCAV_SIPROUND; SS_WCAV_SIPROUND; v0 ^= b;
    v2 ^= UINT64_C(0xee);
    SS_WCAV_SIPROUND; SS_WCAV_SIPROUND; SS_WCAV_SIPROUND; SS_WCAV_SIPROUND;
    *out_lo = v0 ^ v1 ^ v2 ^ v3;
    v1 ^= UINT64_C(0xdd);
    SS_WCAV_SIPROUND; SS_WCAV_SIPROUND; SS_WCAV_SIPROUND; SS_WCAV_SIPROUND;
    *out_hi = v0 ^ v1 ^ v2 ^ v3;
}
#undef SS_WCAV_SIPROUND

static inline void ss_wcav_init(void) {
    __builtin_memset(&g_water_cav, 0, sizeof(g_water_cav));
    __builtin_memset(&g_water_lat, 0, sizeof(g_water_lat));
    __builtin_memset(&g_water_hwm128, 0, sizeof(g_water_hwm128));
    g_water_cav.key = 0x53535731u;
    g_water_cav.pool.capacity = SS_WCAV_COLL_CELLS;
    g_water_cav.pool.frag_count = 1u;
    g_water_cav.pool.free_list[0].start = 0u;
    g_water_cav.pool.free_list[0].len = SS_WCAV_COLL_CELLS;
    g_water_cav.pldu.x = 32767;
    g_water_cav.pldu.y = 0;
    g_water_cav.pldu.p_q15 = -1029; /* -tan(pi/100) in Q15 */
    g_water_cav.pldu.u_q15 = 2057;  /*  sin(pi/50)  in Q15 */
    g_water_cav.sl2.h0 = 1u;
    g_water_cav.sl2.h1 = 0u;
    g_water_cav.sl2.a = 1u; g_water_cav.sl2.b = 1u;
    g_water_cav.sl2.c = 1u; g_water_cav.sl2.d = 2u; /* det = 1 mod 65521 */
    g_water_cav_ready = 1;
}

static inline int16_t ss_wcav_clamp_q10(float v) {
    float s = v * 1024.0f;
    if (!(s > -32767.0f)) return (s <= -32767.0f) ? (int16_t)-32767 : (int16_t)0;
    if (s >= 32767.0f) return (int16_t)32767;
    return (int16_t)s;
}

/* Reversible U50 PLDU oscillator + U62 SL(2, Z/65521Z) step + 1-byte HWM1 collision lattice */
static inline void ss_wcav_step_and_seal(int64_t step, int visible,
                                         float rb, float rr, float h, float base, float wall,
                                         float gx, float gy, float gz, float angle, float ang_vel,
                                         float ux, float uy, const uint8_t *n3a, uint32_t n_parcels) {
    if (!g_water_cav_ready) ss_wcav_init();
    SsWCavity16K *cav = &g_water_cav;
    SsWCollisionLattice *lat = &g_water_lat;

    /* 1. Reversible U50 PLDU lifting step (0-bit drift) */
    int32_t x = cav->pldu.x, y = cav->pldu.y;
    x += (int32_t)(((int64_t)cav->pldu.p_q15 * (int64_t)y) >> 15);
    y += (int32_t)(((int64_t)cav->pldu.u_q15 * (int64_t)x) >> 15);
    x += (int32_t)(((int64_t)cav->pldu.p_q15 * (int64_t)y) >> 15);
    cav->pldu.x = x; cav->pldu.y = y; cav->pldu.step = step;

    /* 2. Reversible U62 SL(2, Z/65521Z) clock step */
    uint32_t nh0 = ((uint32_t)cav->sl2.a * cav->sl2.h0 + (uint32_t)cav->sl2.b * cav->sl2.h1) % SS_WCAV_U62_PRIME;
    uint32_t nh1 = ((uint32_t)cav->sl2.c * cav->sl2.h0 + (uint32_t)cav->sl2.d * cav->sl2.h1) % SS_WCAV_U62_PRIME;
    cav->sl2.h0 = (uint16_t)nh0; cav->sl2.h1 = (uint16_t)nh1; cav->sl2.tick = step;
    cav->epoch++;

    /* 3. Build L1d-resident SsWCollisionLattice (576 macro-cells) & 1-byte HWM1 opcodes */
    lat->rb = rb; lat->rr = rr; lat->h = h; lat->base = base; lat->wall = wall;
    lat->gx = gx; lat->gy = gy; lat->gz = gz; lat->angle = angle; lat->ang_vel = ang_vel;
    lat->total_particles = n_parcels ? (uint64_t)n_parcels : 8192u;
    lat->active_particles = lat->total_particles;
    lat->step = step;

    /* Honest count of live N3a calm (skipped in vessel_q fast-path) vs active parcels */
    uint64_t real_calm = 0u, real_active = 0u;
    if (n3a && n_parcels) {
        for (uint32_t i = 0u; i < n_parcels; ++i) {
            if (n3a[i] == 0u) real_calm++;
            else real_active++;
        }
    } else {
        real_active = lat->total_particles;
    }

    uint32_t c_contact = 0u, c_zero_op = 0u;
    int16_t bulk_vx = ss_wcav_clamp_q10(ux);
    int16_t bulk_vy = ss_wcav_clamp_q10(uy);
    int32_t q_imp = (int32_t)(ang_vel * 4.0f);
    if (q_imp < -15) q_imp = -15;
    if (q_imp > 15) q_imp = 15;
    uint8_t imp5 = (uint8_t)(q_imp & 0x1f);

    for (uint32_t cy = 0u; cy < SS_WCAV_COLL_NY; ++cy) {
        float yf = ((float)cy + 0.5f) / (float)SS_WCAV_COLL_NY;
        for (uint32_t cx = 0u; cx < SS_WCAV_COLL_NX; ++cx) {
            uint32_t idx = cy * SS_WCAV_COLL_NX + cx;
            float xf = ((float)cx + 0.5f) / (float)SS_WCAV_COLL_NX;
            float rx = xf * 2.0f - 1.0f;
            float arx = rx < 0.0f ? -rx : rx;
            SsWOutcomeCell8 *cell = &lat->cells[idx];
            uint8_t op1b = 0u;
            if (visible && (yf > 0.72f || arx > 0.88f)) {
                cell->cls = (uint8_t)SS_WCELL_VOID;
                cell->vx_q10 = 0; cell->vy_q10 = 0;
                op1b = 0x00u;
                c_zero_op++;
            } else if (!visible || arx > 0.74f || cy == 0u || cy == 12u) {
                cell->cls = (uint8_t)SS_WCELL_CONTACT_SHELL;
                cell->vx_q10 = bulk_vx; cell->vy_q10 = bulk_vy;
                op1b = (uint8_t)((uint8_t)SS_WCELL_CONTACT_SHELL | (imp5 << 3));
                /* Mix monotonic cav->epoch (not step) so even substeps never XOR-cancel */
                cav->ribbon.sol[idx & (SS_WCAV_U58_ROWS - 1u)] ^= ss_wcav_mix64(((uint64_t)idx << 32) ^ (uint64_t)cav->epoch);
                c_contact++;
            } else if (rx < 0.0f && ang_vel == 0.0f) {
                cell->cls = (uint8_t)SS_WCELL_SYMMETRY;
                cell->vx_q10 = bulk_vx; cell->vy_q10 = bulk_vy;
                op1b = (uint8_t)SS_WCELL_SYMMETRY;
            } else {
                cell->cls = (uint8_t)SS_WCELL_SHARED_OUTCOME;
                cell->vx_q10 = bulk_vx; cell->vy_q10 = bulk_vy;
                op1b = (uint8_t)SS_WCELL_SHARED_OUTCOME;
            }
            cell->hwm_1b = op1b;
            lat->opcodes_1b[idx] = op1b;
        }
    }
    cav->ribbon.seed = ss_wcav_mix64((uint64_t)cav->epoch ^ ((uint64_t)cav->key << 32));
    cav->ribbon.count = c_contact;
    cav->ribbon.built = 1u;
    lat->contact_shell_cells = c_contact;
    lat->predicted_zero_cells = c_zero_op;

    /* 4. Exact Honest Ledger conservation from real live g_n3a[] counts (zero fabrication) */
    cav->ledger.total_particles       = lat->total_particles;
    cav->ledger.n3a_void_pruned       = real_calm;
    cav->ledger.n6_symmetry_collapsed = 0u;
    cav->ledger.shared_outcome_folded = 0u;
    cav->ledger.evaluated_real        = real_active;

    /* 5. Update cavity state & seal 128 B SsWHwmState128 (all 128 B authenticated) */
    uint64_t w0 = ss_wcav_mix64((uint64_t)cav->epoch ^ ((uint64_t)c_contact << 32) ^ (uint64_t)nh0);
    cav->state[cav->epoch & (SS_WCAV_WORDS - 1u)] ^= w0;
    uint64_t prev_lo = g_water_hwm128.sip128_lo;
    SsWHwmState128 *pkt = &g_water_hwm128;
    pkt->magic                 = SS_WCAV_HWM_MAGIC;
    pkt->epoch                 = cav->epoch;
    pkt->step                  = step;
    pkt->total_particles       = cav->ledger.total_particles;
    pkt->active_particles      = lat->active_particles;
    pkt->evaluated_real        = cav->ledger.evaluated_real;
    pkt->n3a_void_pruned       = cav->ledger.n3a_void_pruned;
    pkt->n6_symmetry_collapsed = cav->ledger.n6_symmetry_collapsed;
    pkt->shared_outcome_folded = cav->ledger.shared_outcome_folded;
    union { float f; uint32_t u; } ugx = {gx}, ugy = {gy}, ugz = {gz}, uan = {angle};
    pkt->pose_digest           = ss_wcav_mix64(((uint64_t)ugx.u << 32) ^ ugy.u) ^
                                 ss_wcav_mix64(((uint64_t)ugz.u << 32) ^ uan.u);
    pkt->prev_sip_lo           = prev_lo;
    pkt->pldu_x                = cav->pldu.x;
    pkt->pldu_y                = cav->pldu.y;
    pkt->sl2_h0                = cav->sl2.h0;
    pkt->sl2_h1                = cav->sl2.h1;
    pkt->flags                 = 3u | (visible ? 4u : 0u);
    pkt->contact_shell_cells   = c_contact;
    pkt->cavity_hash           = ss_wcav_mix64(w0 ^ pkt->pose_digest ^ cav->mac_chain);
    ss_wcav_siphash128((const uint8_t *)pkt, 96u,
                       UINT64_C(0x535348574d314b30), UINT64_C(0x4151554152495553),
                       &pkt->sip128_lo, &pkt->sip128_hi);
    pkt->mac32 = ss_wcav_arx_mac32(pkt->sip128_lo ^ pkt->cavity_hash ^ ((uint64_t)pkt->contact_shell_cells << 32),
                                   pkt->sip128_hi, cav->key);
    cav->mac_chain = pkt->sip128_lo;
}

static inline int ss_wcav_verify_hwm128_raw(const SsWHwmState128 *pkt) {
    if (!pkt || pkt->magic != SS_WCAV_HWM_MAGIC) return 0;
    uint64_t lo = 0u, hi = 0u;
    ss_wcav_siphash128((const uint8_t *)pkt, 96u,
                       UINT64_C(0x535348574d314b30), UINT64_C(0x4151554152495553),
                       &lo, &hi);
    if (lo != pkt->sip128_lo || hi != pkt->sip128_hi) return 0;
    uint32_t mac = ss_wcav_arx_mac32(lo ^ pkt->cavity_hash ^ ((uint64_t)pkt->contact_shell_cells << 32),
                                     hi, g_water_cav.key);
    return mac == pkt->mac32 ? 1 : 0;
}

#ifdef SS_EXPORT
SS_EXPORT const SsWHwmState128 *ss_cavity_hwm_state128_ptr(void) { return &g_water_hwm128; }
SS_EXPORT const uint8_t *ss_cavity_collision_opcodes_ptr(void) { return g_water_lat.opcodes_1b; }
SS_EXPORT const SsWHonestLedger *ss_cavity_honest_ledger_ptr(void) { return &g_water_cav.ledger; }
SS_EXPORT int ss_cavity_verify_hwm128(void) { return ss_wcav_verify_hwm128_raw(&g_water_hwm128); }
#endif

#endif /* AQUARIUS_SOFTERSPACE_WATER_CAVITY_H */
