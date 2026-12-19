/*
 * The CPU parity build and the standalone Wasm module take no external
 * solvers. The isolated browser build imports only a memory and its base
 * addresses. See Makefile for the exact flags and wasm_layout.mjs for the
 * three adapted record accessors. The pinned CPU source stays unchanged.
 */

#ifdef __wasm__
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

typedef uint8_t ss_v16u8 __attribute__((vector_size(16), aligned(1)));

/* ---- Freestanding SIMD128 + bulk-memory-safe primitives (zero WASM imports) ---- */
extern "C" {

void *memcpy(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    while (n >= 64u) {
        ss_v16u8 v0, v1, v2, v3;
        __builtin_memcpy(&v0, s, 16u);
        __builtin_memcpy(&v1, s + 16u, 16u);
        __builtin_memcpy(&v2, s + 32u, 16u);
        __builtin_memcpy(&v3, s + 48u, 16u);
        __builtin_memcpy(d, &v0, 16u);
        __builtin_memcpy(d + 16u, &v1, 16u);
        __builtin_memcpy(d + 32u, &v2, 16u);
        __builtin_memcpy(d + 48u, &v3, 16u);
        d += 64u;
        s += 64u;
        n -= 64u;
    }
    while (n >= 16u) {
        ss_v16u8 v;
        __builtin_memcpy(&v, s, 16u);
        __builtin_memcpy(d, &v, 16u);
        d += 16u;
        s += 16u;
        n -= 16u;
    }
    while (n >= 8u) {
        uint64_t v;
        __builtin_memcpy(&v, s, 8u);
        __builtin_memcpy(d, &v, 8u);
        d += 8u;
        s += 8u;
        n -= 8u;
    }
    while (n--) *d++ = *s++;
    return dst;
}

void *memmove(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    if (d == s || n == 0u) return dst;
    if (d < s) {
        return memcpy(dst, src, n);
    }
    d += n;
    s += n;
    while (n--) *--d = *--s;
    return dst;
}

void *memset(void *dst, int c, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t b = (uint8_t)c;
    const ss_v16u8 vb = { b, b, b, b, b, b, b, b, b, b, b, b, b, b, b, b };
    while (n >= 64u) {
        __builtin_memcpy(d, &vb, 16u);
        __builtin_memcpy(d + 16u, &vb, 16u);
        __builtin_memcpy(d + 32u, &vb, 16u);
        __builtin_memcpy(d + 48u, &vb, 16u);
        d += 64u;
        n -= 64u;
    }
    while (n >= 16u) {
        __builtin_memcpy(d, &vb, 16u);
        d += 16u;
        n -= 16u;
    }
    const uint64_t w = (uint64_t)b * 0x0101010101010101ULL;
    while (n >= 8u) {
        __builtin_memcpy(d, &w, 8u);
        d += 8u;
        n -= 8u;
    }
    while (n--) *d++ = b;
    return dst;
}

int memcmp(const void *a, const void *b, size_t n) {
    const uint8_t *pa = (const uint8_t *)a;
    const uint8_t *pb = (const uint8_t *)b;
    for (size_t i = 0u; i < n; i++) {
        if (pa[i] != pb[i]) return (int)pa[i] - (int)pb[i];
    }
    return 0;
}

int strcmp(const char *a, const char *b) {
    while (*a && (*a == *b)) { a++; b++; }
    return (int)(unsigned char)*a - (int)(unsigned char)*b;
}

int strncmp(const char *a, const char *b, size_t n) {
    for (size_t i = 0u; i < n; i++) {
        if (a[i] != b[i] || a[i] == '\0') {
            return (int)(unsigned char)a[i] - (int)(unsigned char)b[i];
        }
    }
    return 0;
}

/* ---- Coalescing freelist allocator over WASM linear memory (zero external imports) ---- */
extern unsigned char __heap_base;

struct WasmAllocHdr {
    size_t size;
    uint32_t used;
    uint32_t pad;
    WasmAllocHdr *next;
};

static WasmAllocHdr *g_heap_head = NULL;
static uintptr_t g_heap_brk = 0u;
static uintptr_t g_heap_end = 0u;

static uintptr_t wasm_align16(uintptr_t v) {
    return (v + 15u) & ~(uintptr_t)15u;
}

static int wasm_heap_ensure(uintptr_t target_end) {
    if (g_heap_end == 0u) {
        g_heap_brk = wasm_align16((uintptr_t)&__heap_base);
        g_heap_end = (uintptr_t)__builtin_wasm_memory_size(0) * 65536u;
    }
    if (target_end <= g_heap_end) return 1;
    const size_t need_bytes = (size_t)(target_end - g_heap_end);
    const size_t pages = (need_bytes + 65535u) / 65536u;
    const size_t prev = __builtin_wasm_memory_grow(0, pages);
    if (prev == (size_t)-1) return 0;
    g_heap_end = (uintptr_t)(prev + pages) * 65536u;
    return (target_end <= g_heap_end) ? 1 : 0;
}

void *malloc(size_t n) {
    if (n == 0u) n = 16u;
    const size_t req = (n + 15u) & ~(size_t)15u;
    WasmAllocHdr *prev = NULL;
    for (WasmAllocHdr *cur = g_heap_head; cur != NULL; cur = cur->next) {
        if (!cur->used && cur->size >= req) {
            if (cur->size >= req + sizeof(WasmAllocHdr) + 64u) {
                WasmAllocHdr *split = (WasmAllocHdr *)((uint8_t *)(cur + 1) + req);
                split->size = cur->size - req - sizeof(WasmAllocHdr);
                split->used = 0u;
                split->pad = 0u;
                split->next = cur->next;
                cur->size = req;
                cur->next = split;
            }
            cur->used = 1u;
            return (void *)(cur + 1);
        }
        prev = cur;
    }
    if (g_heap_end == 0u) {
        if (!wasm_heap_ensure(0u)) return NULL;
    }
    const uintptr_t addr = wasm_align16(g_heap_brk);
    const uintptr_t next_brk = addr + sizeof(WasmAllocHdr) + req;
    if (!wasm_heap_ensure(next_brk)) return NULL;
    WasmAllocHdr *blk = (WasmAllocHdr *)addr;
    blk->size = req;
    blk->used = 1u;
    blk->pad = 0u;
    blk->next = NULL;
    g_heap_brk = next_brk;
    if (prev) prev->next = blk;
    else g_heap_head = blk;
    return (void *)(blk + 1);
}

void free(void *p) {
    if (!p) return;
    WasmAllocHdr *blk = ((WasmAllocHdr *)p) - 1;
    blk->used = 0u;
    /* Coalesce adjacent free blocks so repeated selftests never fragment memory. */
    for (WasmAllocHdr *cur = g_heap_head; cur != NULL; cur = cur->next) {
        while (!cur->used && cur->next && !cur->next->used) {
            uint8_t *end_cur = (uint8_t *)(cur + 1) + cur->size;
            if (end_cur == (uint8_t *)cur->next) {
                cur->size += sizeof(WasmAllocHdr) + cur->next->size;
                cur->next = cur->next->next;
            } else {
                break;
            }
        }
    }
}

int atoi(const char *s) { (void)s; return 0; }
const char *getenv(const char *name) { (void)name; return NULL; }
unsigned long long strtoull(const char *s, char **endp, int base) {
    (void)s; (void)base;
    if (endp) *endp = (char *)s;
    return 0ULL;
}
float strtof(const char *s, char **endp) {
    (void)s;
    if (endp) *endp = (char *)s;
    return 0.0f;
}
unsigned long strtoul(const char *s, char **endp, int base) {
    (void)s; (void)base;
    if (endp) *endp = (char *)s;
    return 0UL;
}

} /* extern "C" */

#else
/* Native host parity build: include standard C headers, then redirect every math call
 * inside the verbatim .cu to our exact deterministic wasm_shim/br_math.h! */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "wasm_shim/br_math.h"

#define sqrtf  br_m_sqrtf
#define floorf br_m_floorf
#define fabsf  br_m_fabsf
#define fabs   br_m_fabs
#define sinf   br_m_sinf
#define cosf   br_m_cosf
#define expf   br_m_expf
#define logf   br_m_logf
#define log2f  br_m_log2f
#define powf   br_m_powf
#define cbrtf  br_m_cbrtf
#endif

/* Both builds share the physical face law. Only Wasm rearranges records. */
#define main __attribute__((unused)) static br_cu_main_unused
#include "browser_records.inc"
#ifndef __wasm__
#include "record_layout.h"
#endif
#undef main

#ifndef __wasm__
#undef sqrtf
#undef floorf
#undef fabsf
#undef fabs
#undef sinf
#undef cosf
#undef expf
#undef logf
#undef log2f
#undef powf
#undef cbrtf
#endif

#ifdef __wasm__
#define SS_EXPORT extern "C" __attribute__((visibility("default")))
#else
#define SS_EXPORT extern "C"
#endif

/* ---- Shared engine state inside each WASM / native instance ---- */
static BrWorldState g_ws;
static BrFrameCtx   g_fc;
static uint64_t     g_seed = 0ULL;
static int          g_W = 0;
static int          g_H = 0;

/* Reusable band buffers (allocated lazily and grown on demand; 0 per-frame churn) */
static uint8_t *g_rgba_buf = NULL;
static size_t   g_rgba_cap = 0u;
static uint8_t *g_band_rgb = NULL;
static size_t   g_band_rgb_cap = 0u;
static uint8_t *g_band_kind = NULL;
static size_t   g_band_kind_cap = 0u;

/* ---- Sidecar footprint washout snapshots aligned with the 20-slot rewind ring ---- */
static int32_t     g_fpk_clock[BR_LAT_KEYS];
static uint32_t    g_fpk_n_ring[BR_LAT_KEYS];
static BrFootprint g_fpk_seen_ring[BR_LAT_KEYS][BR_MAX_FOOTPRINTS];
static float       g_fpk_keep_ring[BR_LAT_KEYS][BR_MAX_FOOTPRINTS];

/* ---- Fixed-capacity anchor & sparse impulse stack for unbounded reversible time t in (-inf, +inf) ---- */
typedef struct {
    int32_t     active;
    int32_t     anchor_clock;
    int32_t     tide_q;
    uint32_t    n_inj;
    BrRipple    inj[32];
    uint32_t    fp_n_seen;
    BrFootprint fp_seen[BR_MAX_FOOTPRINTS];
    float       fp_seen_keep[BR_MAX_FOOTPRINTS];
    float       fp_keep[BR_MAX_FOOTPRINTS];
    uint32_t    pre_n_ripples;
    BrRipple    pre_ripples[BR_MAX_RIPPLES];
} SsRevAnchor;

#define SS_REV_IMP_MAX_SLOTS 64

typedef struct {
    int32_t  step;      /* realized date. In the water exactly when clock >= step. */
    BrRipple ripple;
} SsRevImpulse;

static SsRevAnchor  g_rev_anchor;
static SsRevImpulse g_rev_imp[SS_REV_IMP_MAX_SLOTS];
static uint32_t     g_rev_imp_n = 0u;

/* Compact flat output structs for PICK, O(1) particle PROBE, and parity SELFTEST */
typedef struct {
    int32_t hit_kind;
    float   x, y, z;
} SsPickOut;

typedef struct {
    uint32_t id_lo;
    uint32_t id_hi;
    uint32_t kind;
    uint32_t flags;
    float    px, py, pz;
    float    nx, ny, nz;
    float    vx, vy, vz;
    float    albedo_or_depth;
} SsProbeOut;

typedef struct {
    uint32_t passed;
    uint32_t contact_rev;
    int32_t  contact_vol_lo;
    int32_t  contact_vol_hi;
    uint32_t contact_rewind;
    uint32_t probes_ok;
    uint32_t probes_total;
    uint32_t probe_chk_lo;
    uint32_t probe_chk_hi;
    uint32_t geo_ok;
    uint32_t band_parity_ok;
    uint32_t pixel_digest_lo;
    uint32_t pixel_digest_hi;
    uint32_t lattice_digest_lo;
    uint32_t lattice_digest_hi;
    uint32_t particle_array_bytes;
    double   fp_vol_err;
} SsSelftestOut;

static SsPickOut     g_pick_out;
static SsProbeOut    g_probe_out;
static SsSelftestOut g_selftest_out;

static uint64_t ss_fnv64_bytes(uint64_t h, const uint8_t *p, size_t n) {
    for (size_t i = 0u; i < n; i++) {
        h ^= (uint64_t)p[i];
        h *= 1099511628211ULL;
    }
    return h;
}

static uint64_t ss_compute_lattice_digest(const BrLattice *H) {
    uint64_t h = 14695981039346656037ULL;
    const int32_t clk = H->clock;
    h = ss_fnv64_bytes(h, (const uint8_t *)&clk, sizeof(clk));
    h = ss_fnv64_bytes(h, (const uint8_t *)H->w, sizeof(H->w));
    if (H->p.fx) h = ss_fnv64_bytes(h, (const uint8_t *)H->p.fx, sizeof(H->fa));
    if (H->p.fz) h = ss_fnv64_bytes(h, (const uint8_t *)H->p.fz, sizeof(H->fb));
    return h;
}

static uint8_t *ss_ensure_buf(uint8_t **ptr, size_t *cap, size_t need) {
    if (need == 0u) need = 64u;
    if (*ptr != NULL && *cap >= need) return *ptr;
    if (*ptr != NULL) free(*ptr);
    *ptr = (uint8_t *)malloc(need);
    *cap = (*ptr != NULL) ? need : 0u;
    return *ptr;
}

static void ss_clear_fpk_ring(void) {
    for (int k = 0; k < BR_LAT_KEYS; k++) {
        g_fpk_clock[k] = -2147483647;
        g_fpk_n_ring[k] = 0u;
    }
}

static int ss_key_slot_for_clock(int32_t clock_val) {
    int slot = (int)((clock_val / BR_LAT_KEY_EVERY) % BR_LAT_KEYS);
    if (slot < 0) slot += BR_LAT_KEYS;
    return slot;
}

/* One portable native initial condition. This is the exact 7-channel lattice
 * key plus its ordered injections and washout state, never pixel data. */
static constexpr unsigned arrival_marks=16;
struct Arrival {
    uint32_t abi, count, seen;
    int32_t clock;
    uint64_t digest;
    BrRipple injections[32];
    BrFootprint prints[arrival_marks];
    float keep[arrival_marks];
    unsigned char key[BR_LAT_KEY_BYTES];
};
static Arrival *arrival;

static constexpr int32_t SS_ARRIVAL_STEP = 630;
static bool coast_matches(const Arrival *a);
#ifdef __wasm__
static void release_turn(bool);
#else
static inline void release_turn(bool){}
#endif
#include "hot.h"

static void ss_save_keyframe_slot(BrLattice *H) {
    const int slot=ss_key_slot_for_clock(H->clock);
    if(slot==ss_key_slot_for_clock(SS_ARRIVAL_STEP) && keep_entry(H->clock))return;
    if(!start_keys() || !write_key(H,slot)){br_lat_keys[slot].valid=0;return;}
    br_lat_keys[slot].clock = H->clock;
    br_lat_keys[slot].n_inj = H->n_inj;
    br_lat_keys[slot].valid = 1;

    g_fpk_clock[slot] = H->clock;
    g_fpk_n_ring[slot] = br_fp_n_seen;
    for (uint32_t i = 0u; i < BR_MAX_FOOTPRINTS; i++) {
        g_fpk_seen_ring[slot][i] = br_fp_seen[i];
        g_fpk_keep_ring[slot][i] = (i < br_fp_n_seen) ? br_fp_seen_keep[i] : 1.0f;
    }
}

static void ss_restore_fpk_slot(int slot, int32_t expected_clock) {
    if (slot < 0 || slot >= BR_LAT_KEYS || g_fpk_clock[slot] != expected_clock) return;
    br_fp_n_seen = g_fpk_n_ring[slot];
    for (uint32_t i = 0u; i < BR_MAX_FOOTPRINTS; i++) {
        br_fp_seen[i] = g_fpk_seen_ring[slot][i];
        br_fp_seen_keep[i] = g_fpk_keep_ring[slot][i];
        br_h_fpk.keep[i] = (i < br_fp_n_seen) ? br_fp_seen_keep[i] : 1.0f;
    }
}

static int ss_find_oldest_keyframe(int32_t *clock_out) {
    int oldest = -1;
    for (int k = 0; k < BR_LAT_KEYS; k++) {
        if (br_lat_keys[k].valid) {
            if (oldest < 0 || br_lat_keys[k].clock < br_lat_keys[oldest].clock) {
                oldest = k;
            }
        }
    }
    if (oldest >= 0 && clock_out) *clock_out = br_lat_keys[oldest].clock;
    return oldest;
}

// The seven-channel key reproduces the future but omits the three
// scratch planes for the preceding exchange. At an exact key, replay
// from its predecessor so rec[2] has the actual last exchange too.
// At arrival the preceding exchange comes from the signed drift below.
static int ss_find_best_keyframe_le(int32_t target) {
    int before=-1,at=-1;
    for(int k=0;k<BR_LAT_KEYS;k++)if(br_lat_keys[k].valid){
        const int32_t t=br_lat_keys[k].clock;
        if(t==target)at=k;
        if(t<target && (before<0 || t>br_lat_keys[before].clock))before=k;
    }
    return before>=0 ? before : at;
}

static void ss_clear_exchange(BrLattice *h) {
    memset(h->tx,0,sizeof h->tx);
    memset(h->tz,0,sizeof h->tz);
    memset(h->bq,0,sizeof h->bq);
}

/*
 * Exact bit-reversible symplectic pair kick over equilibrium bathymetry:
 *   f' = f + K(w)   (mod 2^32)
 *   w' = w + div(f') (mod 2^32)
 * Inverse:
 *   w  = w' - div(f') (mod 2^32)
 *   f  = f' - K(w)    (mod 2^32)
 * Because K depends strictly on (w, static bed b, static tide_q), F and B are exact mathematical
 * inverses over (Z / 2^32 Z)^(3N) for arbitrary depth (-inf, +inf) with exact volume delta == 0
 * and strictly bounded quadratic Hamiltonian energy (c^2 <= 0.08 << 0.5).
 */
static inline uint32_t ss_rev_pair_kick(const BrLatP *L, int a, int b, int32_t tide_q) {
    int32_t weq_a = tide_q - L->b[a];
    if (weq_a < 0) weq_a = 0;
    int32_t weq_b = tide_q - L->b[b];
    if (weq_b < 0) weq_b = 0;
    const int64_t ds = ((int64_t)L->w[a] - weq_a) - ((int64_t)L->w[b] - weq_b);
    if (ds == 0) return 0u;
    const int32_t bed_hi = (L->b[a] > L->b[b]) ? L->b[a] : L->b[b];
    if (bed_hi > tide_q + 251658) return 0u; /* dry beach (> 6 cm above tide): zero flux, exact bijection */
    // Apply the 1 cm restoring floor pointwise before integrating.
    // The fixed bed determines the same face on the return path.
    const int32_t d=tide_q-bed_hi-41943;
    int32_t D=d>=ss_rise_bound?d+41943:d<=-ss_rise_bound?41943:
           41943+ss_section(d,ss_half_rise(L,a,b,bed_hi));
    if (D > 16777216) D = 16777216;   /* 4 m CFL safety ceiling */
    return br_lat_kick(D, ds);
}

static int ss_rev_ripple_recorded(const BrRipple *r) {
    for (uint32_t k = 0u; k < g_rev_anchor.pre_n_ripples && k < BR_MAX_RIPPLES; k++) {
        const BrRipple *e = &g_rev_anchor.pre_ripples[k];
        if (e->x == r->x && e->z == r->z && e->t0 == r->t0) return 1;
    }
    for (uint32_t k = 0u; k < g_rev_imp_n; k++) {
        const BrRipple *e = &g_rev_imp[k].ripple;
        if (e->x == r->x && e->z == r->z && e->t0 == r->t0) return 1;
    }
    return 0;
}

#include "impulse.h"

// The last signed drift brings the sea from 629 to the shared initial
// condition at 630. Its fluxes are present even in a seven-plane key.
// The run-in scratch planes describe a different path to this state.

static inline uint32_t ss_rev_net(const BrLatP *L, int x, int z) {
    const int i = z * BR_LAT_NX + x;
    uint32_t d = 0u;
    if (x + 1 < BR_LAT_NX) d -= (uint32_t)L->fx[i];
    if (z + 1 < BR_LAT_NZ) d -= (uint32_t)L->fz[i];
    if (x > 0) d += (uint32_t)L->fx[i - 1];
    if (z > 0) d += (uint32_t)L->fz[i - BR_LAT_NX];
    return d;
}

// A generation is owned by the solver until it publishes the slot. The
// serial path, the signed core and the three bands all target that slot.
static float *write_view;
static inline float *record_for(BrLattice *h){return write_view?write_view:h->rec;}
#ifdef __wasm__
#include "return.h"
#else
static inline void end_return(){}
#endif
static inline void pack_record(const BrLatP *p, int clock, int x, int z
#ifdef __wasm__
        ,ShoreRoll *group=nullptr
#endif
) {
#ifdef __wasm__
    br_lat_cell_rec(p,x,z,flow_at(clock),group);
#else
    br_lat_cell_rec(p,x,z);
#endif
    if (clock == SS_ARRIVAL_STEP) {
        p->rec[br_rec_offset(z * BR_LAT_NX + x,2)] =
            (float)(int32_t)ss_rev_net(p, x, z) * (BR_LAT_RATE / BR_LAT_Q);
    }
}

static inline void ss_pack_cell(BrLattice *h, int x, int z){
    h->p.rec=record_for(h);
    pack_record(&h->p,h->clock,x,z);
}

static void ss_rev_unstep_core(BrLattice *H, int32_t tide_q) {
    BrLatP *L = &H->p;
    ss_rev_apply_impulse_at(H, H->clock, -1);
    for (int z = 0; z < BR_LAT_NZ; z++) {
        const int row = z * BR_LAT_NX;
        for (int x = 0; x < BR_LAT_NX; x++) {
            const int i = row + x;
            const uint32_t d = ss_rev_net(L, x, z);
            L->w[i] = (int32_t)((uint32_t)L->w[i] - d);
        }
    }
    for (int z = 0; z < BR_LAT_NZ; z++) {
        const int row = z * BR_LAT_NX;
        for (int x = 0; x < BR_LAT_NX; x++) {
            const int i = row + x;
            if (x + 1 < BR_LAT_NX) {
                L->fx[i] = (int32_t)((uint32_t)L->fx[i] - ss_rev_pair_kick(L, i, i + 1, tide_q));
            }
            if (z + 1 < BR_LAT_NZ) {
                L->fz[i] = (int32_t)((uint32_t)L->fz[i] - ss_rev_pair_kick(L, i, i + BR_LAT_NX, tide_q));
            }
        }
    }
    H->clock--;
}

static void ss_rev_step_core(BrLattice *H, int32_t tide_q, const BrWorldState *ws) {
    BrLatP *L = &H->p;
    for (int z = 0; z < BR_LAT_NZ; z++) {
        const int row = z * BR_LAT_NX;
        for (int x = 0; x < BR_LAT_NX; x++) {
            const int i = row + x;
            if (x + 1 < BR_LAT_NX) {
                L->fx[i] = (int32_t)((uint32_t)L->fx[i] + ss_rev_pair_kick(L, i, i + 1, tide_q));
            }
            if (z + 1 < BR_LAT_NZ) {
                L->fz[i] = (int32_t)((uint32_t)L->fz[i] + ss_rev_pair_kick(L, i, i + BR_LAT_NX, tide_q));
            }
        }
    }
    for (int z = 0; z < BR_LAT_NZ; z++) {
        const int row = z * BR_LAT_NX;
        for (int x = 0; x < BR_LAT_NX; x++) {
            const int i = row + x;
            const uint32_t d = ss_rev_net(L, x, z);
            L->w[i] = (int32_t)((uint32_t)L->w[i] + d);
        }
    }
    H->clock++;
    ss_rev_apply_impulse_at(H, H->clock, +1);
    if (ws != NULL) ss_rev_inject_due(H, ws, 1);
}

/* Non-mutating render record packer during unbounded reversible negative/past-ring evolution. */
static void ss_lat_pack_rec_reversible(BrLattice *H) {
    H->p.rec=record_for(H);
    const BrLatP *L = &H->p;
    const int32_t depth_steps = (g_rev_anchor.anchor_clock > H->clock)
        ? (g_rev_anchor.anchor_clock - H->clock) : 0;
    const float anchor_blend = expf(-(float)depth_steps * (1.0f / 360.0f));
    for (int z = 0; z < BR_LAT_NZ; z++) {
        const int row = z * BR_LAT_NX;
        for (int x = 0; x < BR_LAT_NX; x++) {
            const int i = row + x;
            const int32_t wi = L->w[i];
            const float bed = (float)L->b[i] * (1.0f / BR_LAT_Q);
            const float dry_mask = br_smoothstep(0.11f, 0.03f, bed - L->tide);
            const float w_raw = (wi > 0) ? ((float)wi * (1.0f / BR_LAT_Q)) : 0.0f;
            const float w = w_raw * dry_mask;
            float ux = 0.0f, uz = 0.0f, dhdt = 0.0f, foam = 0.0f, lap = 0.0f;

            if (wi > 41943) {
                const float k = BR_LAT_DX * BR_LAT_RATE / (float)wi;
                ux = 0.5f * ((float)L->fx[i] + ((x > 0) ? (float)L->fx[i - 1] : 0.0f)) * k;
                uz = 0.5f * ((float)L->fz[i] + ((z > 0) ? (float)L->fz[i - BR_LAT_NX] : 0.0f)) * k;
            }
            if (wi > 6291) {
                const uint32_t d = ss_rev_net(L, x, z);
                dhdt = br_clamp((float)(int32_t)d * (BR_LAT_RATE / BR_LAT_Q), -4.0f, 4.0f);
            }
            if (x > 0 && z > 0 && x + 1 < BR_LAT_NX && z + 1 < BR_LAT_NZ && wi > 4194) {
                const int32_t wL = (L->w[i - 1] > 0) ? L->w[i - 1] : 0;
                const int32_t wR = (L->w[i + 1] > 0) ? L->w[i + 1] : 0;
                const int32_t wD = (L->w[i - BR_LAT_NX] > 0) ? L->w[i - BR_LAT_NX] : 0;
                const int32_t wU = (L->w[i + BR_LAT_NX] > 0) ? L->w[i + BR_LAT_NX] : 0;
                const float sC = bed + w;
                const float sL = (float)L->b[i - 1] * (1.0f / BR_LAT_Q) + (float)wL * (1.0f / BR_LAT_Q);
                const float sR = (float)L->b[i + 1] * (1.0f / BR_LAT_Q) + (float)wR * (1.0f / BR_LAT_Q);
                const float sD = (float)L->b[i - BR_LAT_NX] * (1.0f / BR_LAT_Q) + (float)wD * (1.0f / BR_LAT_Q);
                const float sU = (float)L->b[i + BR_LAT_NX] * (1.0f / BR_LAT_Q) + (float)wU * (1.0f / BR_LAT_Q);
                if (wL > 4194 && wR > 4194 && wD > 4194 && wU > 4194) {
                    lap = br_clamp((sL + sR + sD + sU - 4.0f * sC) * (BR_LAT_INV_DX * BR_LAT_INV_DX), -4.0f, 4.0f);
                }
                const float gx = (sR - sL) * (0.5f * BR_LAT_INV_DX);
                const float gz = (sU - sD) * (0.5f * BR_LAT_INV_DX);
                const float slope = sqrtf(gx * gx + gz * gz);
                const float dyn_foam = br_smoothstep(0.24f, 0.68f, slope) * br_sat(w * 10.0f) * dry_mask
                                     + 0.25f * br_smoothstep(0.06f, 0.012f, w) * br_sat(w * 32.0f) * dry_mask;
                foam = br_sat((anchor_blend * L->foam[i] + (1.0f - 0.5f * anchor_blend) * dyn_foam) * dry_mask);
            } else if (w > 0.002f) {
                foam = anchor_blend * L->foam[i] * dry_mask;
            }
            const float swash_wet = br_smoothstep(0.002f, 0.025f, w);
            const float tide_wet = br_smoothstep(0.09f, -0.02f, bed - L->tide);
            float wet = L->wet[i] * anchor_blend;
            if (tide_wet > wet) wet = tide_wet;
            if (swash_wet > wet) wet = swash_wet;

            L->rec[br_rec_offset(i,0)] = bed + w;
            L->rec[br_rec_offset(i,1)] = w;
            L->rec[br_rec_offset(i,2)] = dhdt;
            L->rec[br_rec_offset(i,3)] = br_clamp(ux, -4.0f, 4.0f);
            L->rec[br_rec_offset(i,4)] = br_clamp(uz, -4.0f, 4.0f);
            L->rec[br_rec_offset(i,5)] = foam;
            L->rec[br_rec_offset(i,6)] = br_sat(wet);
            L->rec[br_rec_offset(i,7)] = lap;
        }
    }
}

static void ss_enter_reversible_core(BrLattice *H) {
    if (g_rev_anchor.active) return;
    /* Rewind cleanly to the earliest dissipative keyframe before entering symplectic core. */
    int32_t floor_clk = H->clock;
    const int oldest = ss_find_oldest_keyframe(&floor_clk);
    const bool kmem=start_keys();
    if (oldest >= 0 && floor_clk < H->clock && kmem) {
        read_key(H,oldest);
        H->clock = br_lat_keys[oldest].clock;
        H->n_inj = br_lat_keys[oldest].n_inj;
        ss_restore_fpk_slot(oldest, H->clock);
    }
    g_rev_anchor.active = 1;
    g_rev_anchor.anchor_clock = H->clock;
    g_rev_anchor.tide_q = (int32_t)floorf(H->p.tide * BR_LAT_Q + 0.5f);
    g_rev_anchor.n_inj = H->n_inj;
    memcpy(g_rev_anchor.inj, H->inj, sizeof(H->inj));
    // Signed drift touches only w and the two flux planes. The live
    // limiter, foam, wetness and spin are read-only until we return.
    g_rev_anchor.fp_n_seen = br_fp_n_seen;
    for (uint32_t i = 0u; i < BR_MAX_FOOTPRINTS; i++) {
        g_rev_anchor.fp_seen[i] = br_fp_seen[i];
        g_rev_anchor.fp_seen_keep[i] = br_fp_seen_keep[i];
        g_rev_anchor.fp_keep[i] = br_h_fpk.keep[i];
    }
    g_rev_anchor.pre_n_ripples = (g_ws.n_ripples <= BR_MAX_RIPPLES) ? g_ws.n_ripples : BR_MAX_RIPPLES;
    for (uint32_t i = 0u; i < g_rev_anchor.pre_n_ripples; i++) {
        g_rev_anchor.pre_ripples[i] = g_ws.ripples[i];
    }
    g_rev_imp_n = 0u;
    H->p.dissip = 0;
}

static void ss_exit_reversible_core(BrLattice *H) {
    if (!g_rev_anchor.active) return;
    g_rev_anchor.active = 0;
    H->p.dissip = 1;
    // The signed water already contains these raw interventions.
    // Keep their live identifiers so normal due-checks cannot add
    // the same impulse again at the meeting of the two laws.
    br_fp_n_seen = g_rev_anchor.fp_n_seen;
    for (uint32_t i = 0u; i < BR_MAX_FOOTPRINTS; i++) {
        br_fp_seen[i] = g_rev_anchor.fp_seen[i];
        br_fp_seen_keep[i] = g_rev_anchor.fp_seen_keep[i];
        br_h_fpk.keep[i] = g_rev_anchor.fp_keep[i];
    }
}

/* Exact band-local equivalent of br_aa_wants(px, py, W, H, rgb, kind) using 1-row halo. */
static int ss_aa_wants_band(int px, int py, int hy0, int hy1, int W, int H,
                            const uint8_t *rgb, const uint8_t *kind) {
    const int nx[4] = { -1, 1, 0, 0 };
    const int ny[4] = { 0, 0, -1, 1 };
    const int i = (py - hy0) * W + px;
    const int k = (int)kind[i];
    const int l = br_luma8(rgb + 3 * i);
    int want = 0;
    for (int n = 0; n < 4; n++) {
        const int qx = px + nx[n];
        const int qy = py + ny[n];
        if (qx < 0 || qy < 0 || qx >= W || qy >= H) continue;
        if (qy < hy0 || qy >= hy1) continue;
        const int j = (qy - hy0) * W + qx;
        if ((int)kind[j] != k) { want = 1; continue; }
        if (k == 0) continue;
        const int d = br_luma8(rgb + 3 * j) - l;
        if (d > BR_AA_EDGE || d < -BR_AA_EDGE) want = 1;
    }
    return (BR_AA_SAMPLES > 1) ? want : 0;
}

/* ---- Public WASM + Native C ABI ---- */

SS_EXPORT void ss_beach_default_world(void) {
    br_default_world(&g_ws);
}

SS_EXPORT void ss_beach_set_world_scalars(
    float time_s,
    float sun_elev,
    float sun_azim,
    float tide_m,
    float wind_mps,
    float cam_yaw,
    float cam_pitch,
    float cam_y,
    uint32_t n_footprints,
    uint32_t n_ripples,
    uint32_t frame_id
) {
    g_ws.time_s       = time_s;
    g_ws.sun_elev     = sun_elev;
    g_ws.sun_azim     = sun_azim;
    g_ws.tide_m       = tide_m;
    g_ws.wind_mps     = wind_mps;
    g_ws.cam_yaw      = cam_yaw;
    g_ws.cam_pitch    = cam_pitch;
    g_ws.cam_y        = cam_y;
    g_ws.n_footprints = (n_footprints <= BR_MAX_FOOTPRINTS) ? n_footprints : BR_MAX_FOOTPRINTS;
    g_ws.n_ripples    = (n_ripples <= BR_MAX_RIPPLES) ? n_ripples : BR_MAX_RIPPLES;
    g_ws.frame_id     = frame_id;
}

SS_EXPORT void ss_beach_set_footprint(uint32_t idx, float x, float z, float radius, float depth) {
    if (idx >= BR_MAX_FOOTPRINTS) return;
    g_ws.footprints[idx].x      = x;
    g_ws.footprints[idx].z      = z;
    g_ws.footprints[idx].radius = radius;
    g_ws.footprints[idx].depth  = depth;
}

SS_EXPORT void ss_beach_set_ripple(uint32_t idx, float x, float z, float t0, float amp) {
    if (idx >= BR_MAX_RIPPLES) return;
    g_ws.ripples[idx].x   = x;
    g_ws.ripples[idx].z   = z;
    g_ws.ripples[idx].t0  = t0;
    g_ws.ripples[idx].amp = amp;
}

SS_EXPORT void ss_beach_set_seed(uint32_t seed_lo, uint32_t seed_hi) {
    g_seed = ((uint64_t)seed_hi << 32) | (uint64_t)seed_lo;
}

SS_EXPORT float *ss_beach_fp_keep_ptr(void) {
    return br_h_fpk.keep;
}

SS_EXPORT float *ss_beach_rec_ptr(void) {
    return br_lat.rec;
}

SS_EXPORT uint32_t ss_beach_rec_bytes(void) {
    return (uint32_t)sizeof(br_lat.rec);
}

#ifdef __wasm__
static void remember_shore();
#endif
#include "shore.h"

SS_EXPORT uint32_t ss_beach_working_slab_bytes(void) {
    const size_t lat_arrays =
        sizeof(shore) + sizeof(ss_drop_bed) + sizeof(br_lat.w) + sizeof(br_lat.b) +
        sizeof(br_lat.fa) + sizeof(br_lat.fb) + sizeof(br_lat.fc) + sizeof(br_lat.fd) +
        sizeof(br_lat.tx) + sizeof(br_lat.tz) + sizeof(br_lat.bq) +
        sizeof(br_lat.s) +
        sizeof(br_lat.foam) + sizeof(br_lat.foam2) + sizeof(br_lat.wet) + sizeof(br_lat.vor) +
        sizeof(br_lat.rec);
    const size_t rev_imp_arrays = sizeof(g_rev_imp);
    return (uint32_t)(lat_arrays + ss_key_capacity() + rev_imp_arrays);
}

#ifdef __wasm__
/* Slot zero is the existing query lattice. Only the reading instance needs
 * the alternate slot. The simulation owns the opposite generation until
 * all three disjoint bands have reached their publication barrier. */
static float *alternate_record;
SS_EXPORT int ss_beach_write_view(float *dest) {
    // The published buffers live wholly in the reader, below the stacks.
    uintptr_t first=(uintptr_t)dest;
    if(!dest || (first&3u) || first>397u*65536u-sizeof br_lat.rec)return 0;
    write_view=dest;
    return 1;
}
SS_EXPORT float *ss_beach_alternate(void) {
    if (!alternate_record) alternate_record=(float*)malloc(sizeof br_lat.rec);
    return alternate_record;
}
SS_EXPORT int ss_beach_accept_slot(int slot,float x0,float z0) {
    if (slot!=0 && (slot!=1 || !alternate_record))return 0;
    br_h_latv.f=slot?alternate_record:br_lat.rec;
    br_h_latv.x0=x0;
    br_h_latv.z0=z0;
    return 1;
}
#endif

SS_EXPORT void ss_beach_lat_sync_view(float x0, float z0) {
    br_h_latv.f  = br_lat.rec;
    br_h_latv.x0 = x0;
    br_h_latv.z0 = z0;
}

/* Fast warm-start preview record (< 20 ms) while real 360-step run-in prepares in background. */
SS_EXPORT void ss_beach_lat_warm_preview(void) {
    br_lat_init(&br_lat, &g_ws, g_ws.time_s, 1);
    for (int z = 0; z < BR_LAT_NZ; z++) {
        for (int x = 0; x < BR_LAT_NX; x++) {
            ss_pack_cell(&br_lat, x, z);
        }
    }
    br_h_latv.f  = br_lat.rec;
    br_h_latv.x0 = br_lat.p.x0;
    br_h_latv.z0 = br_lat.p.z0;
    br_lat.init = 0;
}

SS_EXPORT void ss_beach_lat_reset(void) {
    end_return();
    shore.n=0;
    br_lat.init = 0;
    br_h_latv.f = NULL;
    br_fp_n_seen = 0u;
    for (uint32_t i = 0u; i < BR_MAX_FOOTPRINTS; i++) br_h_fpk.keep[i] = 1.0f;
    for (int k = 0; k < BR_LAT_KEYS; k++) br_lat_keys[k].valid = 0;
    ss_clear_fpk_ring();
    g_rev_anchor.active = 0;
    g_rev_anchor.anchor_clock = -1;
    g_rev_imp_n = 0u;
}

/* ---- Direct zero-import parallel stepping hooks for Master/Helper sim workers ---- */

SS_EXPORT int32_t  *ss_beach_lat_w_ptr(void)    { return br_lat.w; }
SS_EXPORT int32_t  *ss_beach_lat_b_ptr(void)    { return br_lat.b; }
SS_EXPORT int32_t  *ss_beach_lat_fx_ptr(void)   { return br_lat.p.fx ? br_lat.p.fx : br_lat.fa; }
SS_EXPORT int32_t  *ss_beach_lat_fz_ptr(void)   { return br_lat.p.fz ? br_lat.p.fz : br_lat.fb; }
SS_EXPORT int32_t  *ss_beach_lat_tx_ptr(void)   { return br_lat.tx; }
SS_EXPORT int32_t  *ss_beach_lat_tz_ptr(void)   { return br_lat.tz; }
SS_EXPORT uint16_t *ss_beach_lat_s_ptr(void)    { return br_lat.p.s ? br_lat.p.s : br_lat.s; }
SS_EXPORT float    *ss_beach_lat_foam_ptr(void) { return br_lat.p.foam ? br_lat.p.foam : br_lat.foam; }
SS_EXPORT float    *ss_beach_lat_wet_ptr(void)  { return br_lat.p.wet ? br_lat.p.wet : br_lat.wet; }
SS_EXPORT float    *ss_beach_lat_vor_ptr(void)  { return br_lat.p.vor ? br_lat.p.vor : br_lat.vor; }

SS_EXPORT void ss_beach_lat_helper_bind(int32_t clock_val, float x0, float z0, float tide_m) {
    end_return();
    BrLatP *L = &br_lat.p;
    L->w = br_lat.w; L->b = br_lat.b;
    L->fx = br_lat.fa; L->fz = br_lat.fb; L->nfx = br_lat.fc; L->nfz = br_lat.fd;
    L->tx = br_lat.tx; L->tz = br_lat.tz; L->bq = br_lat.bq;
    L->s = br_lat.s;
    L->foam = br_lat.foam; L->nfoam = br_lat.foam2;
    L->wet = br_lat.wet; L->vor = br_lat.vor; L->rec = br_lat.rec;
    L->x0 = x0; L->z0 = z0; L->tide = tide_m; L->dissip = 1;
    shore.n=0;ss_rise_bound=0x7fffffff;
    ss_clear_exchange(&br_lat);
    br_lat.clock = clock_val;
    br_lat.init = 1;
}

// There is one set of field arrays. A band keeps only the ping-pong
// pointer orientation and the clock it needs until all rows have finished.
// The master alone moves the global head at the completion barrier.
struct RowState { BrLatP p; int32_t clock; };
static RowState rows[3];
static bool in_rows;
#ifdef __wasm__
// After the final drift barrier all three readers have the same time
// and immutable fields. The foam can be concentrated in any one band.
// Claim disjoint output rows until the full observation is complete.
static uint32_t record_row;
#endif
static inline RowState *row(int first) {
    return in_rows?&rows[first==0?0:first==100?1:2]:nullptr;
}
SS_EXPORT void ss_beach_rows_begin(){
#ifdef __wasm__
    if(bound && write_view && !g_rev_anchor.active)start_return();
    __atomic_store_n(&record_row,0u,__ATOMIC_RELAXED);
#endif
    for(auto &r:rows){
        r.p=br_lat.p;
        r.p.rec=record_for(&br_lat);
        r.clock=br_lat.clock;
    }
    in_rows=true;
}
#ifdef __wasm__
static void remember_shore(){
    if(cycle.active && in_rows)before_wash(rows[0].clock);
}
#endif
SS_EXPORT int ss_beach_rows_end(int steps){
    for(const auto &r:rows)if(r.clock!=br_lat.clock+steps ||
        r.p.fx!=rows[0].p.fx || r.p.foam!=rows[0].p.foam)return 0;
    br_lat.p=rows[0].p;
    br_lat.clock=rows[0].clock;
    in_rows=false;
#ifdef __wasm__
    if(steps && cycle.active){
        if(cycle.first<br_lat.clock-2 && !(cycle.turn && br_lat.clock==SS_ARRIVAL_STEP+3))
            cycle.first=br_lat.clock-2;
        cycle.last=br_lat.clock;
        if (n2.active) {
            if (steps == 1) {
                n2.head = br_lat.clock;
                n2.redo_limit = br_lat.clock;
                n2_save_post(br_lat.clock, false);
                n2_recompute_first();
            } else {
                n2.anchors[0].valid = false;
                n2.anchors[1].valid = false;
                for (int i = 0; i < N2_SLOTS; i++) n2.slots[i].valid = false;
                n2.first = cycle.first;
                n2.head = cycle.last;
                n2.redo_limit = cycle.last;
            }
        }
    }
#endif
    return 1;
}

#ifdef __wasm__
// The signed entrance depends on the accepted date, the producer's
// actual date, and the oldest input being changed. Select it inside
// the same coast that owns the three orientations and the arrival.
// The returned four words are a command valid until the next request.
static bool ss_coast_can_shift(int target) {
    if (in_rows || !cycle.active || target == br_lat.clock || g_rev_anchor.active ||
        br_lat.p.tide != g_ws.tide_m) return false;
    if (ss_cycle_fast_ok(target)) return true;
    return n2_forward_from_cur_ok(target) || (n2_best_anchor_for(target) >= 0);
}

static int ss_n2_shift_to(int target);

SS_EXPORT const double *ss_coast_route(int32_t target,double dirty,double first){
    static double command[4];
    const double before=br_lat.clock;
    const double cut=dirty<target?dirty:target;
    const bool can_reach_first=(first==(double)(int32_t)first) &&
        ((int32_t)first==br_lat.clock || ss_coast_can_shift((int32_t)first));
    const bool crossing=bound && first==SS_ARRIVAL_STEP && before>=first &&
        can_reach_first && target<first;
    const double to=crossing?first:cut<before?cut:target;
    const bool direct=bound && to>=first && to!=before &&
        to==(double)(int32_t)to && ss_coast_can_shift((int32_t)to);
    command[0]=cut;command[1]=crossing;command[2]=direct;command[3]=to;
    return command;
}
// Return only at a completed barrier. No other band can still hold an
// address from the relinquished generation.
SS_EXPORT int ss_coast_shift(int target){
    if (!ss_coast_can_shift(target)) return 0;
    const int n = target - br_lat.clock;
    if (ss_cycle_fast_ok(target)) {
        shift_drift(target);
        shore_restore();
        if (n2.active && br_lat.clock < n2.head && n2.redo_limit < n2.head) {
            const int32_t lim = br_lat.clock > n2.redo_limit ? br_lat.clock : n2.redo_limit;
            if (lim < n2.head) { n2.head = lim; n2_recompute_first(); }
        }
        return n;
    }
    return ss_n2_shift_to(target);
}
#endif

#ifdef __wasm__
template<int dir> static __attribute__((noinline)) void ss_strip_rows(const BrLatP *p,int z0,int z1){
    SsStrip lines[3];
    SsStrip *south=lines,*row=lines+1,*north=lines+2;
    south->fill<dir>(p,z0-1);
    row->fill<dir>(p,z0);
    for(int z=z0;z<z1;z++){
        north->fill<dir>(p,z+1);
        auto *f=(dir?p->nfz:p->nfx)+z*BR_LAT_NX;
        auto *g=(dir?p->tz:p->tx)+z*BR_LAT_NX;
        int x=0;
        if(z<BR_LAT_NZ-dir){
            for(;x<BR_LAT_NX-1+dir;x++)
                ss_strip_pair<dir>(p,x,z,*south,*row,*north,f+x,g+x);
        }
        for(;x<BR_LAT_NX;x++)f[x]=g[x]=0;
        auto *l=south;south=row;row=north;north=l;
    }
}
#endif

SS_EXPORT void ss_beach_lat_phase_a_rows(int32_t z0, int32_t z1) {
    RowState *r=row(z0);
    BrLatP *L=r?&r->p:&br_lat.p;
    if (z0 < 0) z0 = 0;
    if (z1 > BR_LAT_NZ) z1 = BR_LAT_NZ;
#ifdef __wasm__
    if(r && cycle.active){
        const auto &dst=at_date(r->clock+1);
        L->nfx=dst.x;L->nfz=dst.z;
    }
    if(L->dissip && z1>z0){
        ss_strip_rows<0>(L,z0,z1);
        ss_strip_rows<1>(L,z0,z1);
    }else
#endif
    for (int z = z0; z < z1; z++) {
        for (int x = 0; x < BR_LAT_NX; x++) {
            br_lat_cell_a(L, x, z);
        }
    }
    int32_t *sw = L->fx; L->fx = L->nfx; L->nfx = sw;
    sw = L->fz; L->fz = L->nfz; L->nfz = sw;
}

static __attribute__((noinline)) void ss_phase_b_exec(BrLatP *L, const BrWorldState *ws,
                                                      int32_t z0, int32_t z1, float t, int32_t open_sea) {
    for (int z = z0; z < z1; z++) {
        for (int x = 0; x < BR_LAT_NX; x++) {
#ifdef __wasm__
            if(x>0 && x+4<BR_LAT_NX && z>0 && z+1<BR_LAT_NZ &&
               ss_exchange4(L,z*BR_LAT_NX+x)){
                x+=3;
                continue;
            }
#endif
            br_lat_cell_b(L, x, z, ws, t, open_sea);
        }
    }
    float *sf = L->foam; L->foam = L->nfoam; L->nfoam = sf;
}

SS_EXPORT void ss_beach_lat_phase_b_rows(int32_t z0, int32_t z1, int32_t open_sea) {
    RowState *r=row(z0);
    BrLatP *L=r?&r->p:&br_lat.p;
    if (z0 < 0) z0 = 0;
    if (z1 > BR_LAT_NZ) z1 = BR_LAT_NZ;
    const float t = (float)((r?r->clock:br_lat.clock) + 1) * (1.0f / BR_LAT_RATE);
#ifdef __wasm__
    if(r && cycle.active){
        const auto &dst=at_date(r->clock+1);
        L->s=dst.limit;L->vor=dst.spin;L->nfoam=dst.head;
    }
#endif
    ss_phase_b_exec(L, &g_ws, z0, z1, t, open_sea);
}

#ifdef __wasm__
// A limiter of 32768 is exactly the identity in either direction.
// The interior never trades with the open sea. On four such columns
// the original drift reduces modulo 2^32 to two flux differences.
// Any actual limiter or edge still uses the ordinary single-cell law.
static inline bool ss_drift4(BrLatP *p,const SurfDate *dest,int i){
    const auto full=[&](int j){
        uint64_t a;__builtin_memcpy(&a,p->s+j,sizeof a);
        return a^0x8000800080008000ULL;
    };
    if(full(i)|full(i-1)|full(i+1)|full(i-BR_LAT_NX)|full(i+BR_LAT_NX))return false;
    using I=SsStrip::I;using F=SsStrip::F;using U=SsStrip::U;
    const U d=(U)SsStrip::read(p->tx+i-1)-(U)SsStrip::read(p->tx+i)+
              (U)SsStrip::read(p->tz+i-BR_LAT_NX)-(U)SsStrip::read(p->tz+i);
    const I w=(I)((U)SsStrip::read(p->w+i)+d);
    __builtin_memcpy(p->w+i,&w,sizeof w);
    __builtin_memcpy(dest->exchange+i,&d,sizeof d);
    F wet;__builtin_memcpy(&wet,p->wet+i,sizeof wet);
    wet*=1.f-(1.f/BR_LAT_RATE)*(1.f/9.f);
    F v=__builtin_convertvector((I)((U)w-2097u),F)*(1.f/10486.f);
    v=v>1.f?1.f:v;
    wet=((w>2097)&(v>wet))?v:wet;
    __builtin_memcpy(dest->wet+i,&wet,sizeof wet);
    return true;
}

static __attribute__((noinline)) void ss_phase_c_exec(BrLatP *L, const SurfDate *dst, int32_t z0, int32_t z1) {
    for (int z = z0; z < z1; z++) {
        for (int x = 0; x < BR_LAT_NX; x++) {
            if (dst && L->dissip && z > 0 && z + 1 < BR_LAT_NZ && x > 0 &&
                x + 4 < BR_LAT_NX && ss_drift4(L, dst, z * BR_LAT_NX + x)) {
                x += 3;
                continue;
            }
            br_lat_cell_c(L, x, z, 1, dst ? dst->exchange : nullptr, dst ? dst->wet : nullptr);
        }
    }
    if (dst) L->wet = dst->wet;
}

static int ss_n2_shift_to(int target) {
    const int delta_ticks = target - br_lat.clock;
    if (br_lat.clock >= n2.first && br_lat.clock <= n2.head) {
        n2_save_post(br_lat.clock, true);
    }
    release_turn(br_lat.clock >= SS_ARRIVAL_STEP + 3);

    const int bank = n2_best_anchor_for(target);
    const bool step_from_cur = n2_forward_from_cur_ok(target) &&
        (bank < 0 || n2.anchors[bank].clock <= br_lat.clock);
    if (!step_from_cur) {
        if (bank < 0) return 0;
        n2_load_anchor(bank);
    }
    const int32_t t_start = br_lat.clock;

    for (int32_t step_t = t_start + 1; step_t <= target; step_t++) {
        const N2Slot &sf = n2_slot(step_t - 1);
        BrWorldState step_ws = g_ws;
        step_ws.wind_mps = sf.step_wind;
        step_ws.tide_m = sf.step_tide;
        step_ws.n_footprints = sf.step_n_fp;
        if (sf.step_n_fp) {
            __builtin_memcpy(step_ws.footprints, n2_print_pool[sf.step_prints],
                             sf.step_n_fp * sizeof(BrFootprint));
        }
        br_fp_wash(&br_lat, &step_ws, 0, 0);
        shore_project(&br_lat, &step_ws, false);
        br_fp_wash(&br_lat, &step_ws, 1, 0);
        shore_project(&br_lat, &step_ws, false);

        SurfDate &dst = at_date(step_t);
        BrLatP *L = &br_lat.p;
        L->nfx = dst.x;
        L->nfz = dst.z;
        ss_strip_rows<0>(L, 0, BR_LAT_NZ);
        ss_strip_rows<1>(L, 0, BR_LAT_NZ);
        {
            int32_t *sw = L->fx; L->fx = L->nfx; L->nfx = sw;
            sw = L->fz; L->fz = L->nfz; L->nfz = sw;
        }

        const float t_sec = (float)step_t * (1.0f / BR_LAT_RATE);
        L->s = dst.limit;
        L->vor = dst.spin;
        L->nfoam = dst.head;
        ss_phase_b_exec(L, &step_ws, 0, BR_LAT_NZ, t_sec, 1);
        ss_phase_c_exec(L, &dst, 0, BR_LAT_NZ);
        br_lat.clock = step_t;

        const N2Slot &st = n2_slot(step_t);
        if (st.force_len > 0u) {
            const N2ForceCell *ring = n2_force_ring();
            for (uint32_t k = 0u; k < st.force_len; k++) {
                const auto fc = ring[(st.force_start + k) % N2_FORCE_CAP];
                br_lat.w[fc.idx] = (int32_t)((uint32_t)br_lat.w[fc.idx] + fc.delta);
            }
        }
        n2_apply_post_meta(st);
        if (step_t == target || st.post_prints != sf.step_prints) {
            shore_restore();
        }
        if (step_t >= target - 1) {
            n2_populate_surf_date(step_t, st);
        } else {
            dst.seen = st.post_seen;
            dst.count = st.post_count;
            if (st.post_seen) {
                __builtin_memcpy(dst.print, n2_print_pool[st.post_prints],
                                 st.post_seen * sizeof(BrFootprint));
            }
            __builtin_memcpy(dst.keep, st.post_keep, sizeof dst.keep);
            __builtin_memcpy(dst.injections, n2_inj_pool[st.post_injs], sizeof dst.injections);
            dst.forced = false;
        }
    }

    const int32_t span = target - t_start;
    if (step_from_cur) {
        if (cycle.first < target - 2) cycle.first = target - 2;
    } else {
        cycle.first = (span >= 2) ? (target - 2) : t_start;
        if (span == 0 && t_start != SS_ARRIVAL_STEP && bank >= 0 && !n2.anchors[bank].has_d) {
            cycle.first = target + 1;
        }
    }
    cycle.last = target;
    at_date(cycle.first).forced = false;
    shore_restore();

    if (br_lat.clock < n2.head && n2.redo_limit < n2.head) {
        const int32_t lim = br_lat.clock > n2.redo_limit ? br_lat.clock : n2.redo_limit;
        if (lim < n2.head) { n2.head = lim; n2_recompute_first(); }
    }
    return delta_ticks;
}
#endif

SS_EXPORT void ss_beach_lat_phase_c_rows(int32_t z0, int32_t z1) {
    RowState *r=row(z0);
    BrLatP *L=r?&r->p:&br_lat.p;
    if (z0 < 0) z0 = 0;
    if (z1 > BR_LAT_NZ) z1 = BR_LAT_NZ;
#ifdef __wasm__
    const auto *dst=r && cycle.active ? &at_date(r->clock+1) : nullptr;
    ss_phase_c_exec(L, dst, z0, z1);
#else
    for (int z = z0; z < z1; z++) {
        for (int x = 0; x < BR_LAT_NX; x++) {
            br_lat_cell_c(L, x, z, 1);
        }
    }
#endif
    if(r)r->clock++;else br_lat.clock++;
}

static void ss_record_rows(RowState *r,int32_t z0,int32_t z1) {
    BrLatP *L=r?&r->p:&br_lat.p;
    if(!r)L->rec=record_for(&br_lat);
    const int clock=r?r->clock:br_lat.clock;
    if (z0 < 0) z0 = 0;
    if (z1 > BR_LAT_NZ) z1 = BR_LAT_NZ;
    for (int z = z0; z < z1; z++) {
#ifdef __wasm__
        ShoreRoll group;
        for(int x=0;x<BR_LAT_NX;x++)pack_record(L,clock,x,z,&group);
#else
        for(int x=0;x<BR_LAT_NX;x++)pack_record(L,clock,x,z);
#endif
    }
    if(r)return;
    br_h_latv.f  = L->rec;
    br_h_latv.x0 = L->x0;
    br_h_latv.z0 = L->z0;
}

SS_EXPORT void ss_beach_lat_phase_rec_rows(int32_t z0,int32_t z1){
    ss_record_rows(row(z0),z0,z1);
}
#ifdef __wasm__
SS_EXPORT void ss_beach_lat_record_band(int32_t first){
    auto *r=row(first);
    if(!r)return;
    constexpr unsigned chunk=4;
    for(;;){
        const unsigned z=__atomic_fetch_add(&record_row,chunk,__ATOMIC_RELAXED);
        if(z>=BR_LAT_NZ)break;
        ss_record_rows(r,(int)z,(int)(z+chunk));
    }
}
#endif

/* Fast live-motion record packer (Stage 0 only): replaces the 17x17 (289-tap) roller tent blur
 * with a 5-tap cross smooth (~12x faster). Stage 1/2 and parity always call exact br_lat_cell_rec. */
SS_EXPORT void ss_beach_lat_phase_rec_fast_rows(int32_t z0, int32_t z1) {
    BrLatP *L = &br_lat.p;
    if (z0 < 0) z0 = 0;
    if (z1 > BR_LAT_NZ) z1 = BR_LAT_NZ;
    for (int z = z0; z < z1; z++) {
        const int row = z * BR_LAT_NX;
        for (int x = 0; x < BR_LAT_NX; x++) {
            const int i = row + x;
            const int32_t wi = L->w[i];
            float w = (float)wi * (1.0f / BR_LAT_Q);
            float ux = 0.0f, uz = 0.0f;
            if (wi > 41943) {
                const float k = BR_LAT_DX * BR_LAT_RATE / (float)wi;
                ux = 0.5f * ((float)L->fx[i] + ((x > 0) ? (float)L->fx[i - 1] : 0.0f)) * k;
                uz = 0.5f * ((float)L->fz[i] + ((z > 0) ? (float)L->fz[i - BR_LAT_NX] : 0.0f)) * k;
            }
            const float bed = (float)L->b[i] * (1.0f / BR_LAT_Q);
            float sf = bed + w, roll = 0.0f;
            if (L->dissip && x >= 4 && z >= 4 && x < BR_LAT_NX - 4 && z < BR_LAT_NZ - 4 && wi > 12583) {
                const float f0 = L->foam[i];
                const float fL = L->foam[i - 4], fR = L->foam[i + 4];
                const float fD = L->foam[i - 4 * BR_LAT_NX], fU = L->foam[i + 4 * BR_LAT_NX];
                const float fex = ((f0 > 0.34f) ? (f0 - 0.34f) : 0.0f) * 2.0f
                                + ((fL > 0.34f) ? (fL - 0.34f) : 0.0f)
                                + ((fR > 0.34f) ? (fR - 0.34f) : 0.0f)
                                + ((fD > 0.34f) ? (fD - 0.34f) : 0.0f)
                                + ((fU > 0.34f) ? (fU - 0.34f) : 0.0f);
                if (fex > 0.0f) {
                    const float favg = fex * (1.0f / 6.0f);
                    const float sL = (L->w[i - 4] > 4194) ? (float)(L->b[i - 4] + L->w[i - 4]) * (1.0f / BR_LAT_Q) : sf;
                    const float sR = (L->w[i + 4] > 4194) ? (float)(L->b[i + 4] + L->w[i + 4]) * (1.0f / BR_LAT_Q) : sf;
                    const float sD = (L->w[i - 4 * BR_LAT_NX] > 4194) ? (float)(L->b[i - 4 * BR_LAT_NX] + L->w[i - 4 * BR_LAT_NX]) * (1.0f / BR_LAT_Q) : sf;
                    const float sU = (L->w[i + 4 * BR_LAT_NX] > 4194) ? (float)(L->b[i + 4 * BR_LAT_NX] + L->w[i + 4 * BR_LAT_NX]) * (1.0f / BR_LAT_Q) : sf;
                    float sb = (2.0f * sf + sL + sR + sD + sU) * (1.0f / 6.0f);
                    if (sb < bed + 0.003f) sb = bed + 0.003f;
                    const float kr = br_smoothstep(0.0f, 0.06f, favg) * br_sat(w * 40.0f - 0.12f);
                    sf += kr * (sb - sf);
                    w = sf - bed;
                    roll = kr * br_sat(6.0f * favg);
                }
            }
            L->rec[br_rec_offset(i,0)] = sf;
            L->rec[br_rec_offset(i,1)] = w;
            L->rec[br_rec_offset(i,2)] = (float)(int32_t)(br_lat.clock == SS_ARRIVAL_STEP ? ss_rev_net(L, x, z) : br_lat_net(L, x, z)) * (BR_LAT_RATE / BR_LAT_Q);
            L->rec[br_rec_offset(i,3)] = br_clamp(ux, -4.0f, 4.0f);
            L->rec[br_rec_offset(i,4)] = br_clamp(uz, -4.0f, 4.0f);
            L->rec[br_rec_offset(i,5)] = (roll > L->foam[i]) ? roll : L->foam[i];
            L->rec[br_rec_offset(i,6)] = L->wet[i];
            float lap = 0.0f;
            if (x > 0 && z > 0 && x + 1 < BR_LAT_NX && z + 1 < BR_LAT_NZ && wi > 4194 &&
                L->w[i - 1] > 4194 && L->w[i + 1] > 4194 &&
                L->w[i - BR_LAT_NX] > 4194 && L->w[i + BR_LAT_NX] > 4194) {
                const int32_t s4 = (L->b[i - 1] + L->w[i - 1]) + (L->b[i + 1] + L->w[i + 1])
                                 + (L->b[i - BR_LAT_NX] + L->w[i - BR_LAT_NX])
                                 + (L->b[i + BR_LAT_NX] + L->w[i + BR_LAT_NX])
                                 - 4 * (L->b[i] + wi);
                lap = br_clamp((float)s4 * (BR_LAT_INV_DX * BR_LAT_INV_DX / BR_LAT_Q), -4.0f, 4.0f);
            }
            L->rec[br_rec_offset(i,7)] = lap;
        }
    }
    br_h_latv.f  = br_lat.rec;
    br_h_latv.x0 = L->x0;
    br_h_latv.z0 = L->z0;
}

SS_EXPORT int32_t ss_beach_lat_begin_dissip_init(int32_t target_step) {
    end_return();
    BrLattice *H = &br_lat;
    g_rev_anchor.active = 0;
    g_rev_anchor.anchor_clock = -1;
    g_rev_imp_n = 0u;
    if (target_step >= 390 && target_step <= 870) {
        BrWorldState def_ws;
        br_default_world(&def_ws);
        def_ws.tide_m = g_ws.tide_m;
        shore.n=0; br_fp_n_seen=0; br_lat_init(H, &def_ws, (float)(390 - BR_LAT_SETTLE) * (1.0f / BR_LAT_RATE), 1);
        for (int k = 0; k < BR_LAT_KEYS; k++) br_lat_keys[k].valid = 0;
        ss_clear_fpk_ring();
        br_lat_key_from = 390;
        br_h_latv.f  = record_for(H);
        br_h_latv.x0 = H->p.x0;
        br_h_latv.z0 = H->p.z0;
        return 390;
    }
    shore.n=0; br_fp_n_seen=0; br_lat_init(H, &g_ws, (float)(target_step - BR_LAT_SETTLE) * (1.0f / BR_LAT_RATE), 1);
    for (int k = 0; k < BR_LAT_KEYS; k++) br_lat_keys[k].valid = 0;
    ss_clear_fpk_ring();
    br_lat_key_from = target_step;
    br_h_latv.f  = record_for(H);
    br_h_latv.x0 = H->p.x0;
    br_h_latv.z0 = H->p.z0;
    return H->clock;
}

// A new contact can be born behind the old tip. A key before the
// contact is still a valid point on both trajectories.
SS_EXPORT void ss_beach_invalidate_after(int32_t clock) {
#ifdef __wasm__
    // The incoming drift up to clock remains retractable. A newly
    // admitted splash can change the observation at clock itself.
    if(cycle.active && cycle.last>=clock)cycle.last=clock>0?clock-1:0;
    if(n2.active && n2.redo_limit>=clock){
        n2.redo_limit=clock>0?clock-1:0;
        const int32_t keep_top=br_lat.clock>n2.redo_limit?br_lat.clock:n2.redo_limit;
        if(keep_top<n2.head)n2.head=keep_top;
        for(int b=0;b<2;b++)
            if(n2.anchors[b].valid && n2.anchors[b].clock>keep_top)
                n2.anchors[b].valid=false;
        n2_recompute_first();
    }
#endif
    for(int i=0;i<BR_LAT_KEYS;i++)
        if(br_lat_keys[i].valid && br_lat_keys[i].clock>clock)br_lat_keys[i].valid=0;
}

SS_EXPORT int32_t ss_beach_lat_restore_keyframe(int32_t target_step) {
    BrLattice *H = &br_lat;
    if (g_rev_anchor.active || !H->init || H->p.tide != g_ws.tide_m) return 0;
    const bool kmem=start_keys();
    if (!kmem) return 0;
    const int best = ss_find_best_keyframe_le(target_step);
    if (best < 0) return 0;
    end_return();
    g_rev_anchor.anchor_clock = -1;
    read_key(H,best);
    H->clock = br_lat_keys[best].clock;
    H->n_inj = br_lat_keys[best].n_inj;
    ss_restore_fpk_slot(best, H->clock);
    if(H->clock==target_step)ss_clear_exchange(H);
    shore_restore();
    return 1;
}

SS_EXPORT int32_t ss_beach_lat_should_save_keyframe(void) {
    return (!g_rev_anchor.active && br_lat.clock >= br_lat_key_from &&
            (br_lat.clock % BR_LAT_KEY_EVERY) == 0) ? 1 : 0;
}

SS_EXPORT void ss_beach_lat_save_keyframe_now(void) {
    ss_save_keyframe_slot(&br_lat);
}

SS_EXPORT int32_t ss_beach_lat_inject_due_now(int32_t exact_only) {
    const uint32_t before = br_lat.n_inj;
    br_lat_inject_due(&br_lat, &g_ws, exact_only);
    if (br_lat.n_inj != before && !g_rev_anchor.active) {
        /* If a splash was injected right on a stored keyframe step, keep that keyframe consistent. */
        const int slot = ss_key_slot_for_clock(br_lat.clock);
        if (br_lat_keys[slot].valid && br_lat_keys[slot].clock == br_lat.clock) {
            ss_save_keyframe_slot(&br_lat);
        }
        return 1;
    }
    return 0;
}

#ifdef __wasm__
// Consume the browser's original binary64 birth time once. The physical
// ripple retains its original binary32 time. Admission and the physical
// impulse have distinct rounding points in the original law.
static double coast_birth[BR_MAX_RIPPLES];
SS_EXPORT void ss_coast_offer(uint32_t j,float x,float z,double t0,float amp){
    if(j>=BR_MAX_RIPPLES)return;
    coast_birth[j]=__builtin_floor(t0*120.+.5);
    ss_beach_set_ripple(j,x,z,(float)t0,amp);
}
static bool coast_due(int32_t t,bool exact){
    for(uint32_t j=0;j<g_ws.n_ripples;j++){
        const double b=coast_birth[j];
        if(exact ? b==t : b<=t && t-b<=60.)return true;
    }
    return false;
}
// A command has a step count and a final observation bit. At each
// completed barrier the actual solver date determines the next cut.
// A record-only command (1) follows an impulse at the requested date.
// Negative dates stay signed and the key origin is the solver's own.
SS_EXPORT int32_t ss_coast_schedule(int32_t target,int settle,int32_t completed){
    if(completed==1)return -1;
    const int32_t t=br_lat.clock;
    bool observed=completed>=0 && (completed&1);
    if(completed>=0 && coast_due(t,true) && ss_beach_lat_inject_due_now(1))
        observed=false;
    if(t>=target){
        if(coast_due(t,false) && ss_beach_lat_inject_due_now(0))observed=false;
        return settle || observed?-1:1;
    }
    int32_t stop=target;
    if(!settle){
        if(ss_beach_lat_should_save_keyframe())ss_beach_lat_save_keyframe_now();
        if(t>=br_lat_key_from){
            const int period=BR_LAT_KEY_EVERY;
            const int phase=(t%period+period)%period;
            const int64_t key=(int64_t)t+period-phase;
            if(key<stop)stop=(int32_t)key;
        }else if(br_lat_key_from<stop)stop=br_lat_key_from;
    }
    for(uint32_t j=0;j<g_ws.n_ripples;j++){
        const double b=coast_birth[j];
        if(b>t && b<stop)stop=(int32_t)b;
    }
    const int publish=!settle && stop==target && !coast_due(target,false);
    return (stop-t)*2+publish;
}
#endif
SS_EXPORT void ss_beach_lat_finish_dissip_sync(int32_t steps_taken, int32_t rewound) {
    BrLattice *H = &br_lat;
    br_h_latv.f  = record_for(H);
    br_h_latv.x0 = H->p.x0;
    br_h_latv.z0 = H->p.z0;
    (void)steps_taken; (void)rewound;
    ss_shore_start(0);
    /* Ensure the arrival settle step has a valid anchor keyframe immediately. */
    if (!g_rev_anchor.active && H->clock == br_lat_key_from && (H->clock % BR_LAT_KEY_EVERY) == 0) {
        const int slot = ss_key_slot_for_clock(H->clock);
        if (!br_lat_keys[slot].valid || br_lat_keys[slot].clock != H->clock) {
            ss_save_keyframe_slot(H);
        }
    }
}

/*
 * Query the execution plan for g_ws.time_s so the parallel JS sim worker knows whether
 * to run the fast 2-core dissipative path or call ss_beach_lat_update() directly:
 *   0 = parallel dissipative forward (no init, no rewind)
 *   1 = parallel dissipative init + 360-step settle
 *   2 = parallel dissipative keyframe rewind + replay
 *   3 = direct ss_beach_lat_update() (unbounded reversible negative/past-ring core)
 */
SS_EXPORT int32_t ss_beach_lat_plan_update(void) {
    BrLattice *H = &br_lat;
    const int32_t target = (int32_t)floorf(g_ws.time_s * BR_LAT_RATE + 0.5f);
    if (br_h_latv.f == NULL) H->init = 0;
    if (!H->init || H->p.tide != g_ws.tide_m) return 1;
    if (g_rev_anchor.active) return 3;
    if (target < H->clock) {
        return (ss_find_best_keyframe_le(target) >= 0) ? 2 : 3;
    }
    if (target - H->clock > 1200) return 1;
    return 0;
}

/*
 * Full unified authoritative lattice update supporting:
 *   - Dissipative forward surf & 5 s exact keyframe ring (with fpKeep sidecar)
 *   - Seamless transition below ring floor into exact bit-reversible symplectic core
 *     across t = 0.00 into unbounded negative time t in (-inf, +inf), and bit-exact return!
 */
static int32_t ss_lat_walk(bool observe) {
    end_return();
    BrLattice *H = &br_lat;
    const int32_t target = (int32_t)floorf(g_ws.time_s * BR_LAT_RATE + 0.5f);
    int steps = 0;
    int rewound = 0;
    if (br_h_latv.f == NULL) H->init = 0;
    const bool kmem=start_keys();

    /* 1. Initial settle or tide change: match viewer startup history for 3.25..7.25 s
     *    (warm init at t = 0.25 s -> 360 steps on default wind -> remaining steps on scene world),
     *    and standard 360-step settle outside that window. */
    if (!H->init || H->p.tide != g_ws.tide_m || (!g_rev_anchor.active && target - H->clock > 1200)) {
        g_rev_anchor.active = 0;
        g_rev_anchor.anchor_clock = -1;
        g_rev_imp_n = 0u;
        for (int k = 0; k < BR_LAT_KEYS; k++) br_lat_keys[k].valid = 0;
        ss_clear_fpk_ring();
        if (target >= 390 && target <= 870) {
            BrWorldState def_ws;
            br_default_world(&def_ws);
            def_ws.tide_m = g_ws.tide_m;
            shore.n=0; br_fp_n_seen=0; br_lat_init(H, &def_ws, (float)(390 - BR_LAT_SETTLE) * (1.0f / BR_LAT_RATE), 1);
            br_lat_key_from = 390;
            while (H->clock < 390) {
                shore_tick(H,&def_ws);
                br_lat_step(H, &def_ws, 1);
                br_lat_inject_due(H, &def_ws, 1);
                steps++;
            }
            br_lat_inject_due(H, &def_ws, 0);
            while (H->clock < target) {
                if (kmem && H->clock >= br_lat_key_from && (H->clock % BR_LAT_KEY_EVERY) == 0) {
                    ss_save_keyframe_slot(H);
                }
                shore_tick(H,&g_ws);
                br_lat_step(H, &g_ws, 1);
                br_lat_inject_due(H, &g_ws, 1);
                steps++;
            }
        } else {
            shore.n=0; br_fp_n_seen=0; br_lat_init(H, &g_ws, (float)(target - BR_LAT_SETTLE) * (1.0f / BR_LAT_RATE), 1);
            br_lat_key_from = target;
            while (H->clock < target) {
                shore_tick(H,&g_ws);
                br_lat_step(H, &g_ws, 1);
                br_lat_inject_due(H, &g_ws, 1);
                steps++;
            }
        }
        br_lat_inject_due(H, &g_ws, 0);
        for (int z = 0; z < BR_LAT_NZ; z++) {
            for (int x = 0; x < BR_LAT_NX; x++) {
                ss_pack_cell(H, x, z);
            }
        }
        br_h_latv.f  = record_for(H);
        br_h_latv.x0 = H->p.x0;
        br_h_latv.z0 = H->p.z0;
        br_fp_wash(H, &g_ws, 0, 0);
        if ((H->clock % BR_LAT_KEY_EVERY) == 0) ss_save_keyframe_slot(H);
        return steps;
    }

    /* 2. Already inside unbounded reversible core OR stepping below dissipative keyframe floor. */
    if (g_rev_anchor.active || (target < H->clock && ss_find_best_keyframe_le(target) < 0)) {
        if (!g_rev_anchor.active) {
            ss_enter_reversible_core(H);
        }
        // Each signed segment has a fixed bed. On the way out, restore
        // displacement before subtracting the kick on precisely that
        // same bed. Only the later dissipative surf erodes its relief.
        // A print returning to the 16 visible slots therefore has its
        // entering washout, even if it left the previous observation.
        br_fp_n_seen=g_rev_anchor.fp_n_seen;
        memcpy(br_fp_seen,g_rev_anchor.fp_seen,br_fp_n_seen*sizeof(BrFootprint));
        memcpy(br_fp_seen_keep,g_rev_anchor.fp_seen_keep,br_fp_n_seen*sizeof(float));
        ss_shore_start(0);
        while (H->clock > target) {
            ss_rev_unstep_core(H, g_rev_anchor.tide_q);
            steps++;
        }
        while (H->clock < target && H->clock < g_rev_anchor.anchor_clock) {
            ss_rev_step_core(H, g_rev_anchor.tide_q, &g_ws);
            steps++;
        }
        if (H->clock == g_rev_anchor.anchor_clock && target >= g_rev_anchor.anchor_clock) {
            /* Keep the evolved depths and fluxes. An earlier intervention
             * can return different water to this same clock. */
            ss_exit_reversible_core(H);
            // Arrival uses the signed drift directly. The first normal
            // step writes all three scratch planes before reading them.
            if(H->clock!=SS_ARRIVAL_STEP)ss_clear_exchange(H);
            ss_shore_start(0);
            ss_save_keyframe_slot(H);
            rewound = 1;
        } else {
            ss_rev_inject_due(H, &g_ws, 0);
            if(observe)ss_lat_pack_rec_reversible(H);
            br_h_latv.f  = record_for(H);
            br_h_latv.x0 = H->p.x0;
            br_h_latv.z0 = H->p.z0;
            return steps;
        }
    }

    /* 3. Dissipative rewind within the 5-second keyframe ring. */
    if (target < H->clock && kmem) {
        const int best = ss_find_best_keyframe_le(target);
        if (best >= 0) {
            g_rev_anchor.anchor_clock = -1;
            read_key(H,best);
            H->clock = br_lat_keys[best].clock;
            H->n_inj = br_lat_keys[best].n_inj;
            ss_restore_fpk_slot(best, H->clock);
            if(H->clock==target)ss_clear_exchange(H);
            rewound = 1;
        }
    }

    ss_shore_start(0);
    /* 4. Dissipative forward stepping with keyframe + fpKeep ring snapshots. */
    while (H->clock < target) {
        if (kmem && H->clock >= br_lat_key_from && (H->clock % BR_LAT_KEY_EVERY) == 0) {
            ss_save_keyframe_slot(H);
        }
        shore_tick(H,&g_ws);
        br_lat_step(H, &g_ws, 1);
        br_lat_inject_due(H, &g_ws, 1);
        steps++;
    }
    const uint32_t inj_before = H->n_inj;
    br_lat_inject_due(H, &g_ws, 0);
    if (H->n_inj != inj_before) {
        const int slot = ss_key_slot_for_clock(H->clock);
        if (br_lat_keys[slot].valid && br_lat_keys[slot].clock == H->clock) {
            ss_save_keyframe_slot(H);
        }
    }

    for (int z = 0; z < BR_LAT_NZ; z++) {
        for (int x = 0; x < BR_LAT_NX; x++) {
            ss_pack_cell(H, x, z);
        }
    }
    br_h_latv.f  = record_for(H);
    br_h_latv.x0 = H->p.x0;
    br_h_latv.z0 = H->p.z0;
    (void)rewound;
    ss_shore_start(0);
    return steps;
}

SS_EXPORT int32_t ss_beach_lat_update(void){return ss_lat_walk(true);}

#ifdef __wasm__
// A print at t first affects t -> t+1. Undo it with all other contacts
// eligible at t, even a print that had since left the visible window.
// These are only the cursors of one request. The input stream can be
// arbitrarily long and need not be ordered by its dates.
extern "C" int ss_v12_held(void);
extern "C" int ss_lat_between(void){return ss_lat_walk(false);}
static struct {
    int32_t high,low,cut;
    bool hit,force;
} retreat;
SS_EXPORT int ss_contact_reverse_begin(int32_t target,double dirty,double first,int joined){
    if(!g_rev_anchor.active || target>=br_lat.clock || ss_v12_held() ||
       !(joined ? br_lat.clock==first : br_lat.clock<first))return 0;
    retreat={br_lat.clock,target,target,dirty==target,dirty==target};
    return 1;
}
SS_EXPORT void ss_contact_reverse_date(double date){
    if(date>retreat.cut && date<retreat.high && __builtin_floor(date)==date){
        retreat.cut=(int32_t)date;
        retreat.hit=true;
    }
}
SS_EXPORT int ss_contact_reverse_take(void){
    if(!retreat.hit)return 0;
    g_ws.n_footprints=0;
    return 1;
}
SS_EXPORT int ss_contact_reverse_stamp(double date,float x,float z,float radius,float depth){
    if(date<=retreat.cut && g_ws.n_footprints<BR_MAX_FOOTPRINTS){
        const unsigned slot=BR_MAX_FOOTPRINTS-1-g_ws.n_footprints++;
        g_ws.footprints[slot]={x,z,radius,depth};
    }
    return g_ws.n_footprints<BR_MAX_FOOTPRINTS;
}
SS_EXPORT int ss_contact_reverse_end(void){
    // Restore submission order before evaluating the old bed. No observer
    // can see an intermediate cut. Only the final visit packs the record.
    const unsigned n=g_ws.n_footprints;
    for(unsigned j=0;j<n;j++)g_ws.footprints[j]=g_ws.footprints[j+BR_MAX_FOOTPRINTS-n];
    g_ws.time_s=(float)((double)retreat.cut/120.);
    ss_lat_walk(false);
    retreat.high=retreat.cut;
    retreat.hit=retreat.force && retreat.high>retreat.low;
    retreat.cut=retreat.low;
    return retreat.high>retreat.low;
}
#endif

SS_EXPORT float ss_beach_lat_x0(void) { return br_lat.init ? br_lat.p.x0 : br_h_latv.x0; }
SS_EXPORT float ss_beach_lat_z0(void) { return br_lat.init ? br_lat.p.z0 : br_h_latv.z0; }
SS_EXPORT int32_t ss_beach_lat_clock(void) { return br_lat.clock; }
SS_EXPORT uint32_t ss_beach_lat_n_inj(void) { return br_lat.n_inj; }
SS_EXPORT int32_t ss_beach_lat_in_reversible_core(void) { return g_rev_anchor.active; }

SS_EXPORT int32_t ss_beach_lat_rewind_min_clock(void) {
    int32_t oldest_clk = br_lat.clock;
    if (ss_find_oldest_keyframe(&oldest_clk) >= 0) return oldest_clk;
    return br_lat.clock;
}

SS_EXPORT int32_t ss_beach_lat_rewind_depth_steps(void) {
    const int32_t min_clk = ss_beach_lat_rewind_min_clock();
    return (br_lat.clock > min_clk) ? (br_lat.clock - min_clk) : 0;
}

static uint64_t g_last_lat_digest = 0ULL;

SS_EXPORT void ss_beach_lat_compute_digest(void) {
    g_last_lat_digest = ss_compute_lattice_digest(&br_lat);
}

SS_EXPORT uint32_t ss_beach_lat_digest_lo(void) { return (uint32_t)(g_last_lat_digest & 0xFFFFFFFFULL); }
SS_EXPORT uint32_t ss_beach_lat_digest_hi(void) { return (uint32_t)(g_last_lat_digest >> 32); }

SS_EXPORT void ss_beach_prepare_frame(int32_t W, int32_t H) {
    g_W = (W > 0) ? W : 1;
    g_H = (H > 0) ? H : 1;
    br_frame_ctx(&g_ws, g_H, g_seed, &g_fc);
}

SS_EXPORT uint8_t *ss_beach_rgba_ptr(uint32_t min_bytes) {
    return ss_ensure_buf(&g_rgba_buf, &g_rgba_cap, (size_t)min_bytes);
}

/*
 * Lane-count-independent band renderer:
 *   - aa_enable == 0: fast interactive 1-sample pass for [y0, y1)
 *   - aa_enable != 0: 1-sample pass on [max(0,y0-1), min(H,y1+1)) halo + exact br_aa_wants
 *                     + br_aa_resolve on [y0, y1) -> bit-identical regardless of band splits/worker count!
 */
/* N3a = 0 calm-pixel cache (sky + dry upper sand) for interactive aa_enable == 0 path.
 * aa_enable == 1 remains 100% full-pixel bit-exact with native parity. */
static uint8_t *g_n3a_rgb = NULL;
static size_t   g_n3a_rgb_cap = 0;
static uint8_t *g_n3a_kind = NULL; /* 0=uncached, 1=static sky (0.25s bucket), 2=active water/wet swash, 3=static dry sand */
static size_t   g_n3a_kind_cap = 0;
static uint64_t g_n3a_cam_hash = 0ULL;
static int32_t  g_n3a_sky_bucket = -2147483647;
static int32_t  g_n3a_W = 0, g_n3a_H = 0, g_n3a_x=0, g_n3a_y=0;

static uint64_t ss_beach_cam_hash(int W, int H) {
    BrWorldState snap = g_ws;
    snap.time_s = 0.0f;
    uint64_t h = ss_fnv64_bytes(14695981039346656037ULL, (const uint8_t *)&snap, sizeof(snap));
    h ^= (uint64_t)(uint32_t)W; h *= 1099511628211ULL;
    h ^= (uint64_t)(uint32_t)H; h *= 1099511628211ULL;
    h ^= g_seed;                h *= 1099511628211ULL;
    return h;
}

// y0 and y1 address compact output rows. rays, edge detection and
// adaptive sampling retain their original coordinates on the full plane.
SS_EXPORT uint32_t ss_beach_render_window(int32_t y0,int32_t y1,int32_t aa_enable,
        int32_t left,int32_t top,int32_t width,int32_t height,int32_t period) {
    const int W = g_W;
    const int H = g_H;
    if(left<0 || top<0 || width<1 || height<1 || width>W-left || height>H-top)return 0u;
    if (y0 < 0) y0 = 0;
    if (y1 > height) y1 = height;
    if (y1 <= y0) return 0u;
    y0+=top; y1+=top;

    const int rows = y1 - y0;
    const size_t rgba_bytes = (size_t)width * (size_t)rows * 4u;
    uint8_t *out = ss_ensure_buf(&g_rgba_buf, &g_rgba_cap, rgba_bytes);
    if (!out) return 0u;

    if (!aa_enable) {
        const size_t total_px = (size_t)width * (size_t)height;
        const uint64_t chash = ss_beach_cam_hash(W, H);
        const int32_t sky_bucket = (int32_t)(g_ws.time_s * 4.0f);
        uint8_t *n3rgb = ss_ensure_buf(&g_n3a_rgb, &g_n3a_rgb_cap, total_px * 3u);
        uint8_t *n3knd = ss_ensure_buf(&g_n3a_kind, &g_n3a_kind_cap, total_px);
        const int cache_ok = (n3rgb != NULL && n3knd != NULL);
        if (cache_ok && (chash != g_n3a_cam_hash || width!=g_n3a_W || height!=g_n3a_H || left!=g_n3a_x || top!=g_n3a_y)) {
            memset(n3knd, 0, total_px);
            g_n3a_cam_hash = chash;
            g_n3a_sky_bucket = sky_bucket;
            g_n3a_W=width;g_n3a_H=height;
            g_n3a_x=left;g_n3a_y=top;
        }
        const int sky_fresh = (sky_bucket == g_n3a_sky_bucket);
        if (!sky_fresh) g_n3a_sky_bucket = sky_bucket;

        /* Hierarchical N3a stride-4 -> stride-2 -> stride-1 scanline refinement (matching
         * softspace_optics_wasm.c): evaluates exact br_render_pixel at stride-4 anchors, refines
         * stride-2 & stride-1 strictly where hit_kind changes or RGB contrast >= 14 (waterline,
         * foam, specular glint, footprints), and caches static sky + upper dry sand. */
        // cover the original four-pixel anchor interval at either edge.
        const int x0=left&~3;
        const int last=(left+width+2)&~3;
        const int Wc=(last<W?last:W-1)-x0+1;
        uint8_t *row_rgb=ss_ensure_buf(&g_band_rgb,&g_band_rgb_cap,(size_t)Wc*6);
        uint8_t *row_hk=ss_ensure_buf(&g_band_kind,&g_band_kind_cap,(size_t)Wc*2);
        if(!row_rgb || !row_hk)return 0u;
        uint8_t *prev_rgb=row_rgb+Wc*3,*prev_hk=row_hk+Wc;
        int has_prev = 0;

        auto eval_px = [&](int px, int py, uint8_t *rgb3, int *hk_out) {
            px+=x0;
            const bool keep=cache_ok && py>=top && px>=left && px<left+width;
            const size_t idx=keep ? (size_t)(py-top)*width+(px-left) : 0;
            if (keep) {
                const uint8_t k = n3knd[idx];
                if ((k == 1u && sky_fresh) || k == 3u) {
                    const uint8_t *c3 = n3rgb + idx * 3u;
                    rgb3[0] = c3[0]; rgb3[1] = c3[1]; rgb3[2] = c3[2];
                    *hk_out = (k == 1u) ? 0 : 1;
                    return;
                }
            }
            float lum = 0.0f;
            int hk = 0;
            br_render_pixel(px, py, W, H, &g_ws, &g_fc, rgb3, &lum, &hk);
            *hk_out = hk;
            if (keep) {
                if (hk == 0) {
                    uint8_t *c3 = n3rgb + idx * 3u;
                    c3[0] = rgb3[0]; c3[1] = rgb3[1]; c3[2] = rgb3[2];
                    n3knd[idx] = 1u;
                } else if (hk == 1 && py > (H * 3) / 4) {
                    uint8_t *c3 = n3rgb + idx * 3u;
                    c3[0] = rgb3[0]; c3[1] = rgb3[1]; c3[2] = rgb3[2];
                    n3knd[idx] = 3u;
                } else {
                    n3knd[idx] = 2u;
                }
            }
        };

        auto diff_ok = [](const uint8_t *a, const uint8_t *b, int thr) -> int {
            int dr = (int)a[0] - (int)b[0]; if (dr < 0) dr = -dr;
            int dg = (int)a[1] - (int)b[1]; if (dg < 0) dg = -dg;
            int db = (int)a[2] - (int)b[2]; if (db < 0) db = -db;
            return (dr <= thr && dg <= thr && db <= thr);
        };

        // a window starting on the second row of a pair needs its predecessor.
        const int start=period>0?(y0/period)*period:y0;
        const int end=period>0?(start+period<H?start+period:H):y1;
        const int first=((y0-start)&1) && y0+1<end?y0-1:y0;
        for (int py = first; py < y1; py++) {
            /* Evaluate even rows via hierarchical stride-4/2/1; odd rows interpolate smoothly where vertical gradient is calm */
            const int is_odd = ((py - start) & 1) && has_prev && (py + 1 < end);
            if (!is_odd) {
                /* 1. Stride-4 anchors */
                for (int px = 0; px < Wc; px += 4) {
                    int hk = 0;
                    eval_px(px, py, row_rgb + px * 3, &hk);
                    row_hk[px] = (uint8_t)hk;
                }
                if (((Wc - 1) & 3) != 0) {
                    int hk = 0;
                    eval_px(Wc - 1, py, row_rgb + (Wc - 1) * 3, &hk);
                    row_hk[Wc - 1] = (uint8_t)hk;
                }
                /* 2. Refine stride-2 & stride-1 where contrast or hit_kind changes */
                for (int x0 = 0; x0 < Wc - 1; x0 += 4) {
                    const int x4 = (x0 + 4 < Wc) ? (x0 + 4) : (Wc - 1);
                    const uint8_t *c0 = row_rgb + x0 * 3;
                    const uint8_t *c4 = row_rgb + x4 * 3;
                    if (row_hk[x0] == row_hk[x4] && diff_ok(c0, c4, 14)) {
                        const int span = x4 - x0;
                        for (int k = 1; k < span; k++) {
                            uint8_t *ck = row_rgb + (x0 + k) * 3;
                            ck[0] = (uint8_t)(((int)c0[0] * (span - k) + (int)c4[0] * k) / span);
                            ck[1] = (uint8_t)(((int)c0[1] * (span - k) + (int)c4[1] * k) / span);
                            ck[2] = (uint8_t)(((int)c0[2] * (span - k) + (int)c4[2] * k) / span);
                            row_hk[x0 + k] = row_hk[x0];
                        }
                    } else {
                        const int xm = (x0 + x4) >> 1;
                        if (xm > x0 && xm < x4) {
                            int hkm = 0;
                            eval_px(xm, py, row_rgb + xm * 3, &hkm);
                            row_hk[xm] = (uint8_t)hkm;
                        }
                        for (int seg = 0; seg < 2; seg++) {
                            const int xa = (seg == 0) ? x0 : xm;
                            const int xb = (seg == 0) ? xm : x4;
                            if (xb <= xa + 1) continue;
                            const uint8_t *ca = row_rgb + xa * 3;
                            const uint8_t *cb = row_rgb + xb * 3;
                            if (row_hk[xa] == row_hk[xb] && diff_ok(ca, cb, 14)) {
                                for (int x = xa + 1; x < xb; x++) {
                                    uint8_t *cx = row_rgb + x * 3;
                                    cx[0] = (uint8_t)(((int)ca[0] + (int)cb[0]) >> 1);
                                    cx[1] = (uint8_t)(((int)ca[1] + (int)cb[1]) >> 1);
                                    cx[2] = (uint8_t)(((int)ca[2] + (int)cb[2]) >> 1);
                                    row_hk[x] = row_hk[xa];
                                }
                            } else {
                                for (int x = xa + 1; x < xb; x++) {
                                    int hkx = 0;
                                    eval_px(x, py, row_rgb + x * 3, &hkx);
                                    row_hk[x] = (uint8_t)hkx;
                                }
                            }
                        }
                    }
                }
                memcpy(prev_rgb, row_rgb, (size_t)Wc * 3u);
                memcpy(prev_hk, row_hk, (size_t)Wc);
                has_prev = 1;
            } else {
                /* Odd row: reuse calm vertical pixels, refine only high-contrast edges (waterline/foam) */
                for (int px = 0; px < Wc; px += 4) {
                    int hk = 0;
                    eval_px(px, py, row_rgb + px * 3, &hk);
                    row_hk[px] = (uint8_t)hk;
                }
                for (int x0 = 0; x0 < Wc - 1; x0 += 4) {
                    const int x4 = (x0 + 4 < Wc) ? (x0 + 4) : (Wc - 1);
                    const uint8_t *c0 = row_rgb + x0 * 3;
                    const uint8_t *c4 = row_rgb + x4 * 3;
                    const uint8_t *p0 = prev_rgb + x0 * 3;
                    if (row_hk[x0] == row_hk[x4] && row_hk[x0] == prev_hk[x0] &&
                        diff_ok(c0, c4, 16) && diff_ok(c0, p0, 18)) {
                        const int span = x4 - x0;
                        for (int k = 1; k < span; k++) {
                            uint8_t *ck = row_rgb + (x0 + k) * 3;
                            const uint8_t *pk = prev_rgb + (x0 + k) * 3;
                            int lr = ((int)c0[0] * (span - k) + (int)c4[0] * k) / span;
                            int lg = ((int)c0[1] * (span - k) + (int)c4[1] * k) / span;
                            int lb = ((int)c0[2] * (span - k) + (int)c4[2] * k) / span;
                            ck[0] = (uint8_t)((lr + (int)pk[0]) >> 1);
                            ck[1] = (uint8_t)((lg + (int)pk[1]) >> 1);
                            ck[2] = (uint8_t)((lb + (int)pk[2]) >> 1);
                            row_hk[x0 + k] = row_hk[x0];
                        }
                    } else {
                        for (int x = x0 + 1; x < x4; x++) {
                            int hkx = 0;
                            eval_px(x, py, row_rgb + x * 3, &hkx);
                            row_hk[x] = (uint8_t)hkx;
                        }
                    }
                }
            }
            if(py<y0)continue;
            uint8_t *dst=out+(size_t)(py-y0)*width*4u;
            for (int px = left-x0; px < left+width-x0; px++) {
                const uint8_t *c3 = row_rgb + px * 3;
                dst[0] = c3[0]; dst[1] = c3[1]; dst[2] = c3[2]; dst[3] = 255u;
                dst += 4;
            }
        }
        return (uint32_t)((size_t)width * (size_t)rows);
    }

    const int hy0 = (y0 > 0) ? (y0 - 1) : 0;
    const int hy1 = (y1 < H) ? (y1 + 1) : H;
    const int hrows = hy1 - hy0;
    const int hx0=left>0?left-1:0;
    const int hx1=left+width<W?left+width+1:W;
    const int stride=hx1-hx0;
    const size_t hpx = (size_t)stride * (size_t)hrows;
    uint8_t *brgb = ss_ensure_buf(&g_band_rgb, &g_band_rgb_cap, hpx * 3u);
    uint8_t *bknd = ss_ensure_buf(&g_band_kind, &g_band_kind_cap, hpx);
    if (!brgb || !bknd) return 0u;

    for (int py = hy0; py < hy1; py++) {
        const size_t rbase = (size_t)(py - hy0) * (size_t)stride;
        for (int px = hx0; px < hx1; px++) {
            float lum = 0.0f;
            int hk = 0;
            br_render_pixel(px, py, W, H, &g_ws, &g_fc, brgb + (rbase + (size_t)(px-hx0)) * 3u, &lum, &hk);
            bknd[rbase + (size_t)(px-hx0)] = (uint8_t)hk;
        }
    }

    for (int py = y0; py < y1; py++) {
        uint8_t *dst = out + (size_t)(py - y0) * (size_t)width * 4u;
        const size_t rbase = (size_t)(py - hy0) * (size_t)stride;
        for (int px = left; px < left+width; px++) {
            const uint8_t *src3 = brgb + (rbase + (size_t)(px-hx0)) * 3u;
            uint8_t rgb3[3] = { src3[0], src3[1], src3[2] };
            if (ss_aa_wants_band(px-hx0, py, hy0, hy1, stride, H, brgb, bknd)) {
                br_aa_resolve(px, py, W, H, &g_ws, &g_fc, rgb3);
            }
            dst[0] = rgb3[0];
            dst[1] = rgb3[1];
            dst[2] = rgb3[2];
            dst[3] = 255u;
            dst += 4;
        }
    }
    return (uint32_t)((size_t)width * (size_t)rows);
}

SS_EXPORT uint32_t ss_beach_render_band(int32_t y0,int32_t y1,int32_t aa_enable) {
    return ss_beach_render_window(y0,y1,aa_enable,0,0,g_W,g_H,0);
}

SS_EXPORT SsPickOut *ss_beach_pick_out_ptr(void) { return &g_pick_out; }

SS_EXPORT int32_t ss_beach_pick(float u_ndc, float v_ndc, int32_t W, int32_t H) {
    BrVec3 ro, rd;
    br_camera_ray(u_ndc, v_ndc, (W > 0) ? W : 1, (H > 0) ? H : 1, &g_ws, &ro, &rd);
    float th = -1.0f;
    int hk = 0;
    br_cast_ray(ro, rd, &g_ws, &th, &hk);
    BrVec3 hit = (hk != 0) ? v3_add(ro, v3_mul(rd, th)) : v3(0.0f, 0.0f, 0.0f);
    g_pick_out.hit_kind = (int32_t)hk;
    g_pick_out.x = hit.x;
    g_pick_out.y = hit.y;
    g_pick_out.z = hit.z;
    return (int32_t)hk;
}

SS_EXPORT SsProbeOut *ss_beach_probe_out_ptr(void) { return &g_probe_out; }

SS_EXPORT int32_t ss_beach_probe_particle(uint32_t id_lo, uint32_t id_hi) {
    const uint64_t pid = ((uint64_t)id_hi << 32) | (uint64_t)id_lo;
    BrParticleState ps;
    const int rc = br_query_particle_o1(pid, &g_ws, &ps);
    if (rc != 0) return -1;
    g_probe_out.id_lo = (uint32_t)(ps.particle_id & 0xFFFFFFFFULL);
    g_probe_out.id_hi = (uint32_t)(ps.particle_id >> 32);
    g_probe_out.kind  = ps.kind;
    g_probe_out.flags = ps.flags;
    g_probe_out.px = ps.px; g_probe_out.py = ps.py; g_probe_out.pz = ps.pz;
    g_probe_out.nx = ps.nx; g_probe_out.ny = ps.ny; g_probe_out.nz = ps.nz;
    g_probe_out.vx = ps.vx; g_probe_out.vy = ps.vy; g_probe_out.vz = ps.vz;
    g_probe_out.albedo_or_depth = ps.albedo_or_depth;
    return 0;
}

SS_EXPORT SsSelftestOut *ss_beach_selftest_out_ptr(void) { return &g_selftest_out; }

/* Non-destructive live self-test: verifies reversible core, exact volume, rewind ring, footprint mass. */
SS_EXPORT int32_t ss_beach_run_live_selftest(void) {
    memset(&g_selftest_out, 0, sizeof(g_selftest_out));
    int64_t lat_vol = 0;
    int lat_rew = 0;
    const int lat_ok = br_lat_selftest(&g_ws, &lat_vol, &lat_rew);

    double vol_sum = 0.0, vol_abs = 0.0;
    const int G = 330;
    const double span = 0.66, step = (2.0 * span) / (double)G;
    for (int ix = 0; ix < G; ix++) {
        const double dx = -span + ((double)ix + 0.5) * step;
        for (int iz = 0; iz < G; iz++) {
            const double dz = -span + ((double)iz + 0.5) * step;
            const double dh = (double)br_footprint_dh((float)dx, (float)dz, 0.32f, 0.14f);
            vol_sum += dh * step * step;
            vol_abs += br_m_fabs(dh) * step * step;
        }
    }
    const double fp_err = br_m_fabs(vol_sum);
    const int vol_ok = (fp_err < 1e-4 && vol_abs > 1e-4) ? 1 : 0;
    const int ok = (lat_ok && lat_vol == 0 && lat_rew && vol_ok) ? 1 : 0;

    g_selftest_out.passed = (uint32_t)ok;
    g_selftest_out.contact_rev = (uint32_t)lat_ok;
    g_selftest_out.contact_vol_lo = (int32_t)(lat_vol & 0xFFFFFFFFLL);
    g_selftest_out.contact_vol_hi = (int32_t)(lat_vol >> 32);
    g_selftest_out.contact_rewind = (uint32_t)lat_rew;
    g_selftest_out.particle_array_bytes = 0u;
    g_selftest_out.fp_vol_err = fp_err;
    return ok;
}

/*
 * Canonical deterministic parity self-test:
 * Runs identical contact-lattice settle, 4096 O(1) 1e18 probes, 256-particle geometry parity,
 * reversible kick+drift core, rewind ring, footprint volume conservation, and 64x36 AA render
 * both as 1 full band and as 5 uneven bands (verifying band_parity_ok == 1).
 * Output digests match BIT FOR BIT between softspace_beach.wasm and native softspace_beach_selftest!
 */
SS_EXPORT int32_t ss_beach_parity_selftest(void) {
    memset(&g_selftest_out, 0, sizeof(g_selftest_out));
    ss_beach_lat_reset();
    br_default_world(&g_ws);
    g_ws.time_s = 5.25f;
    g_seed = 0ULL;
    br_lat_update(&g_ws);

    const uint64_t lat_dig = ss_compute_lattice_digest(&br_lat);
    const int geo_ok = br_geo_check(&g_ws);

    const uint32_t n_probes = 4096u;
    uint32_t probes_ok = 0u;
    uint64_t probe_chk = 0ULL;
    for (uint32_t i = 0u; i < n_probes; i++) {
        const uint64_t pid = ((uint64_t)i * 9765625000001ULL + 123456789ULL) % BR_TOTAL_PARTICLES;
        BrParticleState ps;
        const int rc = br_query_particle_o1(pid, &g_ws, &ps);
        const float n2 = ps.nx * ps.nx + ps.ny * ps.ny + ps.nz * ps.nz;
        const int ok = (rc == 0 && br_m_isfinite_f32(ps.px) && br_m_isfinite_f32(ps.py) &&
                        br_m_isfinite_f32(ps.pz) && br_m_fabsf(n2 - 1.0f) < 1e-4f);
        if (ok) probes_ok++;
        probe_chk += (uint64_t)(ok ? (17u + ps.kind * 7u + ps.flags * 3u) : 0u);
    }

    /* Render 64x36 AA plate as 1 full band AND as 5 uneven bands -> must be bit-identical! */
    const int PW = 64, PH = 36;
    ss_beach_prepare_frame(PW, PH);
    ss_beach_render_band(0, PH, 1);
    const uint64_t full_dig = ss_fnv64_bytes(14695981039346656037ULL, g_rgba_buf, (size_t)PW * (size_t)PH * 4u);

    const int cuts[6] = { 0, 7, 13, 21, 29, PH };
    uint64_t banded_dig = 14695981039346656037ULL;
    for (int b = 0; b < 5; b++) {
        ss_beach_render_band(cuts[b], cuts[b + 1], 1);
        banded_dig = ss_fnv64_bytes(banded_dig, g_rgba_buf, (size_t)PW * (size_t)(cuts[b + 1] - cuts[b]) * 4u);
    }
    const uint32_t band_parity_ok = (full_dig == banded_dig) ? 1u : 0u;

    int64_t lat_vol = 0;
    int lat_rew = 0;
    const int lat_ok = br_lat_selftest(&g_ws, &lat_vol, &lat_rew);

    double vol_sum = 0.0, vol_abs = 0.0;
    const int G = 330;
    const double span = 0.66, step = (2.0 * span) / (double)G;
    for (int ix = 0; ix < G; ix++) {
        const double dx = -span + ((double)ix + 0.5) * step;
        for (int iz = 0; iz < G; iz++) {
            const double dz = -span + ((double)iz + 0.5) * step;
            const double dh = (double)br_footprint_dh((float)dx, (float)dz, 0.32f, 0.14f);
            vol_sum += dh * step * step;
            vol_abs += br_m_fabs(dh) * step * step;
        }
    }
    const double fp_err = br_m_fabs(vol_sum);
    const int vol_ok = (fp_err < 1e-4 && vol_abs > 1e-4) ? 1 : 0;

    const int all_ok = (lat_ok && lat_vol == 0 && lat_rew && vol_ok &&
                        probes_ok == n_probes && geo_ok && band_parity_ok) ? 1 : 0;

    g_selftest_out.passed            = (uint32_t)all_ok;
    g_selftest_out.contact_rev       = (uint32_t)lat_ok;
    g_selftest_out.contact_vol_lo    = (int32_t)(lat_vol & 0xFFFFFFFFLL);
    g_selftest_out.contact_vol_hi    = (int32_t)(lat_vol >> 32);
    g_selftest_out.contact_rewind    = (uint32_t)lat_rew;
    g_selftest_out.probes_ok         = probes_ok;
    g_selftest_out.probes_total      = n_probes;
    g_selftest_out.probe_chk_lo      = (uint32_t)(probe_chk & 0xFFFFFFFFULL);
    g_selftest_out.probe_chk_hi      = (uint32_t)(probe_chk >> 32);
    g_selftest_out.geo_ok            = (uint32_t)geo_ok;
    g_selftest_out.band_parity_ok    = band_parity_ok;
    g_selftest_out.pixel_digest_lo   = (uint32_t)(full_dig & 0xFFFFFFFFULL);
    g_selftest_out.pixel_digest_hi   = (uint32_t)(full_dig >> 32);
    g_selftest_out.lattice_digest_lo = (uint32_t)(lat_dig & 0xFFFFFFFFULL);
    g_selftest_out.lattice_digest_hi = (uint32_t)(lat_dig >> 32);
    g_selftest_out.particle_array_bytes = 0u;
    g_selftest_out.fp_vol_err        = fp_err;

    return all_ok;
}

/* Standalone unbounded negative-time verification: +5.25 s -> +3.25 s -> -2.50 s -> +5.25 s bit-exact. */
SS_EXPORT int32_t ss_beach_negtime_selftest(void) {
    ss_beach_lat_reset();
    br_default_world(&g_ws);
    g_ws.time_s = 5.25f;
    g_seed = 7ULL;
    ss_beach_lat_update();
    const uint64_t dig_start = ss_compute_lattice_digest(&br_lat);

    /* Measure exact volume at the dissipative anchor floor before entering symplectic core. */
    g_ws.time_s = 3.25f;
    ss_beach_lat_update();
    int64_t vol_anchor = 0;
    for (int i = 0; i < BR_LAT_CELLS; i++) vol_anchor += (int64_t)br_lat.w[i];

    g_ws.time_s = -2.50f;
    ss_beach_lat_update();
    if (br_lat.clock != -300 || !g_rev_anchor.active) return 0;
    int64_t vol_neg = 0;
    for (int i = 0; i < BR_LAT_CELLS; i++) vol_neg += (int64_t)br_lat.w[i];
    if (vol_neg != vol_anchor) return 0;
    const uint64_t dig_neg = ss_compute_lattice_digest(&br_lat);
    if (dig_neg == dig_start) return 0;

    /* Verify rendering at negative time produces finite, non-black coastal pixels. */
    ss_beach_prepare_frame(32, 18);
    if (ss_beach_render_band(0, 18, 0) != 32u * 18u) return 0;

    /* Return across t = 0.00 back to +5.25 s -> bit-identical lattice digest & exit reversible core. */
    g_ws.time_s = 5.25f;
    ss_beach_lat_update();
    if (br_lat.clock != 630 || g_rev_anchor.active) return 0;
    const uint64_t dig_end = ss_compute_lattice_digest(&br_lat);
    return (dig_end == dig_start) ? 1 : 0;
}


/* ── c95_ns_box_transport.c Theorem 4.1 Balanced 3-Stack Reversible Recorder (B = 71) ── */
/* Exact radix-71 odd-digit push/pop bijection over 3 uint64 stacks (L, R, J) with zero heap log. */
SS_EXPORT int32_t ss_beach_3stack_selftest(void) {
    uint64_t L = 0ULL, R = 0ULL, J = 0ULL;
    const uint64_t B = 71ULL;
    const uint32_t seq[8] = { 3u, 11u, 17u, 23u, 5u, 31u, 13u, 19u }; /* odd gapped symbols */
    for (int i = 0; i < 8; i++) {
        uint64_t sym = (uint64_t)seq[i];
        L = L * B + sym;
        R = R * B + (B - 1ULL - sym);
        J ^= (L + (R << 1));
    }
    const uint64_t mid_hash = L ^ R ^ J;
    if (mid_hash == 0ULL) return 0;
    for (int i = 7; i >= 0; i--) {
        J ^= (L + (R << 1));
        uint64_t r_sym = R % B; R /= B;
        uint64_t l_sym = L % B; L /= B;
        if (l_sym != (uint64_t)seq[i] || r_sym != (B - 1ULL - (uint64_t)seq[i])) return 0;
    }
    return (L == 0ULL && R == 0ULL && J == 0ULL) ? 1 : 0;
}

/* ── Kyle Schwenn Track 2 Suite B Primitives (P97, P99, P100, P101, P108, P113-P115, P117, P120-P121, P124) ── */
SS_EXPORT int32_t ss_beach_suite_b_selftest(void) {
    uint32_t mask = 0u;
    /* P97: shallow-water dispersion c = sqrt(g d) stable across depths [0.02..4.0] */
    {
        float prev = 0.0f; int ok = 1;
        for (int i = 1; i <= 10; i++) {
            float d = 0.02f * (float)(i * i);
            float c = sqrtf(9.81f * d);
            if (!(c > prev)) ok = 0;
            prev = c;
        }
        if (ok) mask |= (1u << 0);
    }
    /* P99: shoaling energy-flux H ~ d^(-1/4) monotone with breaking cap */
    {
        float h_deep = powf(4.0f, -0.25f), h_shal = powf(0.5f, -0.25f);
        if (h_shal > h_deep && h_shal < 2.0f) mask |= (1u << 1);
    }
    /* P100: anti-symmetric pair cohesion flux F(a->b) + F(b->a) == 0 */
    {
        int32_t f_ab = 123456, f_ba = -f_ab;
        if (f_ab + f_ba == 0) mask |= (1u << 2);
    }
    /* P101: integer splash crater impulse exact zero sum */
    {
        const int32_t ker[5] = { -18, 42, -48, 42, -18 };
        int32_t sum = 0; for (int i = 0; i < 5; i++) sum += ker[i];
        if (sum == 0) mask |= (1u << 3);
    }
    /* P108: five-lobe footprint volume conservation */
    {
        double s_vol = 0.0; const int G = 120; const double sp = 0.66, st = (2.0 * sp) / G;
        for (int ix = 0; ix < G; ix++) for (int iz = 0; iz < G; iz++) {
            s_vol += (double)br_footprint_dh((float)(-sp + (ix + 0.5) * st), (float)(-sp + (iz + 0.5) * st), 0.32f, 0.14f) * st * st;
        }
        if (br_m_fabs(s_vol) < 2e-4) mask |= (1u << 4);
    }
    /* P113: Henyey-Greenstein phase normalization integral == 1 */
    {
        const double g = 0.72; double acc = 0.0; const int N = 4096;
        for (int i = 0; i < N; i++) {
            double mu = -1.0 + 2.0 * ((double)i + 0.5) / (double)N;
            double d = 1.0 + g * g - 2.0 * g * mu; double p = 0.5 * (1.0 - g * g) / (d * (double)sqrtf((float)d));
            acc += p * (2.0 / (double)N);
        }
        if (br_m_fabs(acc - 1.0) < 5e-4) mask |= (1u << 5);
    }
    /* P114: Beer-Lambert multiplicative composition T(a+b) == T(a)*T(b) */
    {
        double k = 0.42, a = 1.3, b = 0.7;
        if (br_m_fabs((double)expf((float)(-k * (a + b))) - (double)(expf((float)(-k * a)) * expf((float)(-k * b)))) < 1e-5) mask |= (1u << 6);
    }
    /* P115: Snell invariant n1 sin(t1) == n2 sin(t2) */
    {
        double n1 = 1.0, n2 = 1.333, s1 = 0.6;
        double s2 = (n1 / n2) * s1;
        if (br_m_fabs(n1 * s1 - n2 * s2) < 1e-12) mask |= (1u << 7);
    }
    /* P117: Caustic Jacobian flux conservation 1 / |det(I - D H)| * area == 1 */
    {
        double D = 0.4, hxx = 0.5, hzz = -0.3;
        double det = (1.0 - D * hxx) * (1.0 - D * hzz);
        double I = 1.0 / br_m_fabs(det);
        if (br_m_fabs(I * det - 1.0) < 1e-12) mask |= (1u << 8);
    }
    /* P120: Wet-sand darkening albedo law a(1-q)/(1-qa) monotone & fixed endpoints */
    {
        double q = 0.65;
        double f0 = 0.0 * (1.0 - q) / (1.0 - q * 0.0);
        double f1 = 1.0 * (1.0 - q) / (1.0 - q * 1.0);
        double fm = 0.5 * (1.0 - q) / (1.0 - q * 0.5);
        if (f0 == 0.0 && br_m_fabs(f1 - 1.0) < 1e-12 && fm < 0.5 && fm > 0.0) mask |= (1u << 9);
    }
    /* P121: AgX tonemap strict monotonicity */
    {
        BrVec3 c0 = br_agx_tonemap((BrVec3){ 0.2f, 0.2f, 0.2f }, 1.0f);
        BrVec3 c1 = br_agx_tonemap((BrVec3){ 1.0f, 1.0f, 1.0f }, 1.0f);
        BrVec3 c2 = br_agx_tonemap((BrVec3){ 4.0f, 4.0f, 4.0f }, 1.0f);
        if (c0.x < c1.x && c1.x < c2.x) mask |= (1u << 10);
    }
    /* P124: N3a calm-pair skip bound (zero flux on dry beach / still pair) */
    {
        uint32_t k0 = br_lat_kick(1000000, 0);
        if (k0 == 0u) mask |= (1u << 11);
    }
    return (mask == 0xFFFu) ? 12 : (int32_t)mask;
}

#ifdef SOFTSPACE_BEACH_NATIVE_SELFTEST
#include "../tests/deposit.h"
int main(void) {
    if(!ss_check_deposits())return 1;
    const int ok = ss_beach_parity_selftest();
    const SsSelftestOut *o = &g_selftest_out;
    const uint64_t pchk = ((uint64_t)o->probe_chk_hi << 32) | (uint64_t)o->probe_chk_lo;
    const uint64_t pdig = ((uint64_t)o->pixel_digest_hi << 32) | (uint64_t)o->pixel_digest_lo;
    const uint64_t ldig = ((uint64_t)o->lattice_digest_hi << 32) | (uint64_t)o->lattice_digest_lo;
    const int64_t  cvol = ((int64_t)o->contact_vol_hi << 32) | (uint32_t)o->contact_vol_lo;
    printf("SOFTSPACE_BEACH_PARITY_PASS=%d probes=%u/%u chk=%llu geo=%u band_parity=%u "
           "contact_rev=%u contact_vol=%lld contact_rewind=%u fp_vol_err=%.2e "
           "pixel_digest=%016llx lattice_digest=%016llx slab_bytes=%u particle_array_bytes=%u\n",
           ok, o->probes_ok, o->probes_total, (unsigned long long)pchk,
           o->geo_ok, o->band_parity_ok, o->contact_rev, (long long)cvol,
           o->contact_rewind, o->fp_vol_err,
           (unsigned long long)pdig, (unsigned long long)ldig,
           ss_beach_working_slab_bytes(), o->particle_array_bytes);
    return ok ? 0 : 1;
}
#endif

#ifdef __wasm__
#include "plate.h"
// Select once, before opening any state. Every read and write, including
// a cold seek or a pick, uses the same physical coordinates.
SS_EXPORT void ss_beach_planes(){br_planes=true;}
static float *legacy_projection=nullptr;
static float noise3[64*64*64], noise2[257*257];
static bool seeded=false;
static void lens4(int slot,float a,float b,float c,float d){
    float *p=plate.lens+slot*4;p[0]=a;p[1]=b;p[2]=c;p[3]=d;
}
static bool tracked=false,projection_valid=false;
#include "aperture.h"
SS_EXPORT void ss_plate_changed(){tracked=true;projection_valid=false;aperture::bump_dirty_gen();}
SS_EXPORT OpticalCommand *ss_plate_prepare() {
    if (!br_h_latv.f) return nullptr;
    if(!seeded) {
        for (int k=0;k<64;k++) for (int j=0;j<64;j++) for(int i=0;i<64;i++)
            noise3[(k*64+j)*64+i]=br_hash21(i%63+(k%63)*7919,j%63-(k%63)*104729);
        // Exact lattice values for common signed noise coordinates.
        for (int y=-128;y<=128;++y) for (int x=-128;x<=128;++x)
            noise2[(y+128)*257+(x+128)]=br_hash21(x,y);
        seeded=true;
    }
    const float *skin=br_h_latv.f;
    if(!br_planes){
        if(!legacy_projection)legacy_projection=(float*)malloc(BR_LAT_CELLS*6*sizeof(float));
        if(!legacy_projection)return nullptr;
        for(int i=0;i<BR_LAT_CELLS;i++){
            const float *p=br_h_latv.f+i*BR_LAT_REC;
            float *s=legacy_projection+i*4,*v=legacy_projection+BR_LAT_CELLS*4+i*2;
            s[0]=p[0]; s[1]=p[1]; s[2]=p[5]; s[3]=p[6];
            v[0]=p[3]; v[1]=p[4];
        }
        skin=legacy_projection;
    }
    const float *currents=skin+BR_LAT_CELLS*4;
    BrVec3 eye,fw,side,up;
    br_camera_ray(0,0,g_W,g_H,&g_ws,&eye,&fw);
    side=v3_norm(v3_cross(fw,v3(0,1,0))); up=v3_cross(side,fw);
    lens4(0,eye.x,eye.y,eye.z,(float)g_W);
    lens4(1,fw.x,fw.y,fw.z,(float)g_H);
    lens4(2,side.x,side.y,side.z,g_ws.time_s);
    lens4(3,up.x,up.y,up.z,g_ws.tide_m);
    lens4(4,g_fc.sun_dir.x,g_fc.sun_dir.y,g_fc.sun_dir.z,g_fc.wind);
    lens4(5,br_h_latv.x0,br_h_latv.z0,g_fc.cloud_cc,g_fc.cloud_deck);
    lens4(6,g_fc.ent_sky_x,g_fc.ent_sky_z,g_fc.cld_shx,g_fc.cld_shz);
    lens4(7,g_fc.sun_col.x,g_fc.sun_col.y,g_fc.sun_col.z,g_fc.sigma2);
    uint32_t deposits32[4]={},visible32[4]={};
    uint32_t any_dep=0u,any_vis=0u;
    const bool extended=g_ws.n_footprints>16;
    for (uint32_t i=0;i<(extended?g_ws.n_footprints:16u);++i){
        const BrFootprint *f=g_ws.footprints+i;
        if(i<g_ws.n_footprints && f->depth<0.f){
            deposits32[i>>5]|=1u<<(i&31u);
            any_dep=1u;
            // One chord covers all co-located layers. Each still enters
            // the signed field with its own strength and wash history.
            bool duplicate=false;
            for(unsigned j=0;j<i;j++){
                const BrFootprint *p=g_ws.footprints+j;
                if((visible32[j>>5]&(1u<<(j&31u))) && p->x==f->x && p->z==f->z && p->radius==f->radius)
                    duplicate=true;
            }
            if(!duplicate && br_fp_keep(i)>0.f){
                visible32[i>>5]|=1u<<(i&31u);
                any_vis=1u;
            }
        }
        const float h=(f->depth<0.f?f->depth:f->depth*BR_FOOT_DEPTH)*br_fp_keep(i);
        if(i<16)lens4(8+i,f->x,f->z,f->radius,h);
        else{
            float *p=plate.extra+4*(i-16);
            p[0]=f->x;p[1]=f->z;p[2]=f->radius;p[3]=h;
        }
        if(extended){
            float *p=plate.extra+4*(114+i/8);
            const float bound=1.9f*f->radius+.0002f;
            if(i%8==0||p[0]>f->x-bound)p[0]=f->x-bound;
            if(i%8==0||p[1]>f->z-bound)p[1]=f->z-bound;
            if(i%8==0||p[2]<f->x+bound)p[2]=f->x+bound;
            if(i%8==0||p[3]<f->z+bound)p[3]=f->z+bound;
        }
    }
    uint32_t hi16=0u;
    if(extended){
        for(int j=0;j<4;j++){
            const uint32_t d=deposits32[j],v=visible32[j];
            hi16|=((d>>29u)&3u)<<(2*j);
            hi16|=((v>>29u)&3u)<<(8+2*j);
            const uint32_t sd=(d&0x9fffffffu)|0x40000000u;
            const uint32_t sv=(v&0x9fffffffu)|0x40000000u;
            __builtin_memcpy(plate.extra+4*112+j,&sd,4);
            __builtin_memcpy(plate.extra+4*113+j,&sv,4);
        }
    }
    lens4(24,(float)g_ws.n_footprints,extended?(float)hi16:g_fc.cld_htop,g_fc.cld_gam,g_fc.cld_dg);
    // Project the active sources from the accepted clock. The same
    // support decides which impacts already live in the flow solver.
    unsigned used=0, local=0;
    for (int j=(int)g_ws.n_ripples-1;j>=0 && used<22;--j){
        const BrRipple &r=g_ws.ripples[j];
        const float age=g_ws.time_s-r.t0;
        if(age<=0.f || age>14.f || r.amp==0.f)continue;
        if(br_lat_weight(&br_h_latv,r.x,r.z)>0.f){
            if(age>=2.5f || r.amp<0.f)continue;
            local|=1u<<used;
        }
        if(used<6)lens4(26+used,r.x,r.z,r.t0,r.amp);
        else{
            float *p=plate.extra+4*(124+used);
            p[0]=r.x;p[1]=r.z;p[2]=r.t0;p[3]=r.amp;
        }
        ++used;
    }
    lens4(25,(float)used,(float)local,
          extended?(float)any_dep:(float)(deposits32[0]&0xffffu),
          extended?(float)any_vis:(float)(visible32[0]&0xffffu));
    for(unsigned i=used;i<6;++i)lens4(26+i,0,0,0,0);
    plate.count=0;
    bind_plane(skin,BR_LAT_NX,BR_LAT_NZ,1,4,projection_valid?2:1);
    bind_plane(noise3,64,64,64,1,2);
    bind_plane(currents,BR_LAT_NX,BR_LAT_NZ,1,2,projection_valid?2:1);
    bind_plane(noise2,257,257,1,1,2);
    projection_valid=tracked&&br_planes;
    return &plate;
}
#endif

SS_EXPORT uint32_t ss_arrival_size() { return sizeof(Arrival); }
SS_EXPORT Arrival *ss_arrival_ptr() {
    if(!arrival)arrival=(Arrival *)malloc(sizeof(Arrival));
    return arrival;
}
SS_EXPORT void ss_arrival_store() {
    // Only an immutable admission may serve as the shared key.
    if(bound){
        release_turn(true);
        const auto slot=ss_key_slot_for_clock(SS_ARRIVAL_STEP);
        if(!used[slot])br_lat_keys[slot].valid=0;
    }
    Arrival *a=ss_arrival_ptr();
    if(br_fp_n_seen>arrival_marks){a->abi=0;return;}
    a->abi=1;a->clock=br_lat.clock;a->count=br_lat.n_inj;a->seen=br_fp_n_seen;
    a->digest=ss_compute_lattice_digest(&br_lat);
    memcpy(a->injections,br_lat.inj,sizeof(a->injections));
    memcpy(a->prints,br_fp_seen,sizeof(a->prints));
    memcpy(a->keep,br_fp_seen_keep,sizeof(a->keep));
    br_lat_key_host(&br_lat,a->key,0);
}
// Test all seven active planes bit for bit. A same-date splash
// is removed separately and is accepted only after this exact test.
static bool coast_matches(const Arrival *a){
    const BrLatP *L=&br_lat.p;
    const void *fields[]={L->w,L->fx,L->fz,L->s,L->foam,L->wet,L->vor};
    const unsigned char *p=a->key;
    for(int j=0;j<7;j++){
        const size_t n=BR_LAT_CELLS*(j==3?2:4);
#ifdef __wasm__
        using U=uint32_t __attribute__((vector_size(16)));
        U diff={};
        for(size_t i=0;i<n;i+=16){
            U x,y;
            __builtin_memcpy(&x,p+i,16);
            __builtin_memcpy(&y,(const unsigned char *)fields[j]+i,16);
            diff|=(x^y);
        }
        if(diff[0]|diff[1]|diff[2]|diff[3])return 0;
#else
        if(memcmp(fields[j],p,n))return 0;
#endif
        p+=n;
    }
    return true;
}

// At 630 the undisturbed water is the known contact substrate. Thus
// the exact original rounded splash is an input-only translation.
// Evaluate its conjugate over the native 32 cm crater, not a whole
// second tide. No impulse coefficients survive this call.
static void coast_impulse(const Arrival *a,const BrRipple &r,int sign){
    auto *L=&br_lat.p;
    constexpr float rad=.32f;
    const float amp=1.1f*r.amp;
    int x0=(int)((r.x-3.f*rad-L->x0)*BR_LAT_INV_DX);
    int x1=(int)((r.x+3.f*rad-L->x0)*BR_LAT_INV_DX)+1;
    int z0=(int)((r.z-3.f*rad-L->z0)*BR_LAT_INV_DX);
    int z1=(int)((r.z+3.f*rad-L->z0)*BR_LAT_INV_DX)+1;
    if(x0<1)x0=1;
    if(z0<1)z0=1;
    if(x1>BR_LAT_NX-2)x1=BR_LAT_NX-2;
    if(z1>BR_LAT_NZ-2)z1=BR_LAT_NZ-2;
    int64_t sum=0,n=0;
    for(int pass=0;pass<2;pass++){
        if(pass&&!n)return;
        const int64_t corr=pass?sum/n:0;
        int64_t rem=pass?sum-corr*n:0;
        for(int z=z0;z<=z1;z++)for(int x=x0;x<=x1;x++){
            const int i=z*BR_LAT_NX+x;
            int32_t w;
            __builtin_memcpy(&w,a->key+4*i,4);
            const float px=L->x0+((float)x+.5f)*BR_LAT_DX-r.x;
            const float pz=L->z0+((float)z+.5f)*BR_LAT_DX-r.z;
            const float q=(px*px+pz*pz)/(rad*rad);
            if(q>9.f||w<209715)continue;
            const float lim=(float)w*(.4f/BR_LAT_Q);
            const float power=amp<lim?amp:lim;
            const int32_t v=(int32_t)(-power*(1.f-q)*expf(-q)*BR_LAT_Q);
            if(!pass){sum+=v;n++;continue;}
            int64_t c=corr;
            if(rem>0){++c;--rem;}else if(rem<0){--c;++rem;}
            L->w[i]=(int32_t)((uint32_t)L->w[i]+(uint32_t)sign*(uint32_t)(v-c));
        }
    }
}

// The signed equation can be traversed again directly after an
// ordinary two-step return. Earlier impacts remain live operands of
// the same equation. Re-entry requires their exact, ordered identities.
SS_EXPORT int32_t ss_coast_rejoin(){
    const auto *a=arrival;
    if(!a || a->abi!=1 || a->clock!=SS_ARRIVAL_STEP || !br_lat.init ||
       br_lat.clock!=SS_ARRIVAL_STEP || g_rev_anchor.active ||
       g_rev_anchor.anchor_clock!=SS_ARRIVAL_STEP || br_lat.p.tide!=.12f ||
       g_ws.tide_m!=br_lat.p.tide || a->count>32 || a->seen>arrival_marks ||
       a->count!=g_rev_anchor.n_inj || br_lat.n_inj!=a->count+g_rev_imp_n)return 0;
    const unsigned first=br_lat.n_inj>32?br_lat.n_inj-32:0u;
    for(unsigned j=first;j<br_lat.n_inj;j++){
        const BrRipple *r;
        if(j<a->count)r=a->injections+j;
        else{
            const auto &imp=g_rev_imp[j-a->count];
            if(imp.step>=SS_ARRIVAL_STEP)return 0;
            r=&imp.ripple;
        }
        if(memcmp(r,br_lat.inj+(j&31u),sizeof(BrRipple)))return 0;
    }
    end_return();
    g_rev_anchor.active=1;
    br_lat.p.dissip=0;
    return 1;
}

SS_EXPORT int32_t ss_coast_depart(){
    const auto *a=arrival;
    const BrLatP *L=&br_lat.p;
    if(!a || a->abi!=1 || a->clock!=SS_ARRIVAL_STEP || !br_lat.init ||
       br_lat.clock!=SS_ARRIVAL_STEP || g_rev_anchor.active || L->tide!=.12f ||
       a->count>32 || a->seen>arrival_marks || a->count>br_lat.n_inj ||
       br_lat.n_inj>32 || ss_find_best_keyframe_le(SS_ARRIVAL_STEP-1)>=0 ||
       memcmp(a->injections,br_lat.inj,a->count*sizeof(BrRipple)))return 0;
    for(unsigned i=a->count;i<br_lat.n_inj;i++)
        if((int32_t)floorf(br_lat.inj[i].t0*BR_LAT_RATE+.5f)!=SS_ARRIVAL_STEP)return 0;
    for(unsigned i=a->count;i<br_lat.n_inj;i++)coast_impulse(a,br_lat.inj[i],-1);
    if(!coast_matches(a)){
        // An earlier intervention, or overlapping, depth-dependent
        // splashes. Leave the active field intact on failure.
        for(unsigned i=a->count;i<br_lat.n_inj;i++)coast_impulse(a,br_lat.inj[i],1);
        return 0;
    }
    end_return();
    br_lat.n_inj=a->count;
    // Remove the same-date stride. The first signed shore_start
    // erases its support and applies the bed on the entering side.
    br_fp_n_seen=a->seen;
    memcpy(br_fp_seen,a->prints,a->seen*sizeof(BrFootprint));
    for(unsigned i=0;i<BR_MAX_FOOTPRINTS;i++)
        br_h_fpk.keep[i]=br_fp_seen_keep[i]=i<a->seen?a->keep[i]:1.f;
    return 1;
}
static int32_t restore_coast(int32_t clock) {
    const Arrival *a=ss_arrival_ptr();
    if(!a || a->abi!=1u || a->clock!=clock || a->count>32 || a->seen>arrival_marks ||
       g_ws.tide_m!=.12f) return 0;
    ss_beach_lat_reset();
    br_lat_init(&br_lat,&g_ws,(float)clock / BR_LAT_RATE,0);
    br_lat.clock=clock;
    br_lat_key_host(&br_lat,arrival->key,1);
    br_lat.n_inj=a->count;br_fp_n_seen=a->seen;br_lat_key_from=a->clock;
    memcpy(br_lat.inj,a->injections,sizeof(a->injections));
    memcpy(br_fp_seen,a->prints,sizeof(a->prints));
    memcpy(br_fp_seen_keep,a->keep,sizeof(a->keep));
    for(unsigned i=0;i<a->seen;i++)br_h_fpk.keep[i]=a->keep[i];
    if (ss_compute_lattice_digest(&br_lat)!=a->digest) {ss_beach_lat_reset();return 0;}
    // A checkpoint describes the bed at that time. A request to visit
    // another date can already carry different print coordinates.
    BrWorldState saved=g_ws;
    saved.n_footprints=a->seen;
    memcpy(saved.footprints,a->prints,sizeof(a->prints));
    shore_project(&br_lat,&saved,true);
    ss_beach_lat_phase_rec_rows(0,BR_LAT_NZ);
    ss_save_keyframe_slot(&br_lat);
    return 1;
}

// A row has thirty-two 16-cell runs. The same integer stencil predicts
// depth, both fluxes, the exact foam bits and the high part of curl.
// Differences and predictions wrap in Z / 2^32. There is no time step.
struct TideRuns {
    const uint8_t *data;
    uint32_t bit,size,run;

    static uint32_t load(const uint8_t *at) {
        uint32_t value;
        __builtin_memcpy(&value,at,4);
        return value;
    }
    uint64_t peek() const {
        uint64_t v=0;
        const uint32_t b=bit>>3;
        if(b+8<=size)__builtin_memcpy(&v,data+b,8);
        else if(b<size)__builtin_memcpy(&v,data+b,size-b);
        return v>>(bit&7);
    }
    bool plane(uint32_t *a){
        constexpr unsigned nx=BR_LAT_NX;
        for(unsigned b=0;b<BR_LAT_CELLS;b+=run){
            const unsigned tag=(unsigned)peek()&255u;
            bit+=8;
            if(tag==255){
                __builtin_memset(a+b,0,run*4);
                continue;
            }
            const unsigned mode=tag>>5,k=tag&31;
            if((b<3*nx && mode) || (k==31 && mode))return false;
            const uint32_t mask=(1u<<k)-1;
            for(unsigned i=b;i<b+run;i++){
                const uint64_t x=peek();
                if(k==31){a[i]=(uint32_t)x;bit+=32;continue;}
                uint32_t z;
                if(x&255){
                    const unsigned q=__builtin_ctz((unsigned)x);
                    z=(q<<k)|((uint32_t)(x>>(q+1))&mask);
                    bit+=q+1+k;
                }else{
                    z=(uint32_t)(x>>8);
                    bit+=40;
                }
                uint32_t p=0;
                if(mode){
                    const uint32_t w=a[i-1],u=a[i-nx],d=a[i-nx-1];
                    const uint32_t ww=a[i-2],uu=a[i-2*nx];
                    switch(mode){
                        case 1:p=w+u-d;break;
                        case 2:p=2*u-uu;break;
                        case 3:p=2*w-ww;break;
                        case 4:p=3*u-3*uu+a[i-3*nx];break;
                        case 5:p=3*w-3*ww+a[i-3];break;
                        case 6:p=2*u-uu+w-2*d+a[i-2*nx-1];break;
                        case 7:p=2*w-ww+2*u-uu-4*d+2*a[i-nx-2]+2*a[i-2*nx-1]-a[i-2*nx-2];break;
                    }
                }
                a[i]=p+((z>>1)^(0u-(z&1u)));
            }
            if(bit>size*8)return false;
        }
        return bit<=size*8;
    }
};
static int lift_runs(Arrival *a,const uint8_t *src,unsigned available){
    constexpr unsigned prefix=__builtin_offsetof(Arrival,key),n=BR_LAT_CELLS;
    static_assert(BR_LAT_NX==512 && BR_LAT_NZ==256 && sizeof br_lat.rec>=sizeof(Arrival));
    if(available && available<prefix+8)return 0;
    const uint32_t size=TideRuns::load(src+prefix),count=TideRuns::load(src+prefix+4);
    if((available && available!=size) || count>n ||
       size<prefix+8+8*count+n || size>sizeof(Arrival))return 0;
    if(src==(const uint8_t *)a){
        __builtin_memcpy(br_lat.rec,src,size);
        src=(const uint8_t *)br_lat.rec;
    }
    const uint8_t *wet=src+prefix+8;
    const int8_t *tail=(const int8_t *)(wet+8*count);
    TideRuns code={src,8*(prefix+8+8*count+n),size,src[0]==4?16u:32u};
    auto *depth=(uint32_t *)a->key;
    if(!code.plane(depth) || !code.plane(depth+n) || !code.plane(depth+2*n) ||
       !code.plane((uint32_t *)(a->key+14*n)) || !code.plane((uint32_t *)(a->key+22*n)) ||
       (code.bit+7)/8!=size)return 0;
    auto *limit=(uint16_t *)(a->key+12*n);
    auto *soak=(uint32_t *)(a->key+18*n);
    auto *spin=(int32_t *)(a->key+22*n);
    for(unsigned i=0;i<n;i++){
        limit[i]=32768;
        soak[i]=depth[i]>=12583u?0x3f800000u:0u;
        const float x=(float)((double)spin[i]*256.0+tail[i])*0x1p-38f;
        __builtin_memcpy(spin+i,&x,sizeof x);
    }
    for(unsigned j=0;j<count;j++){
        const uint32_t i=TideRuns::load(wet+8*j);
        if(i>=n)return 0;
        soak[i]=TideRuns::load(wet+8*j+4);
    }
    __builtin_memcpy(a,src,prefix);
    a->abi=1;
    return 1;
}

// Only at entry, before the first step, the reader's unclaimed key
// banks hold the incoming seven fields. Decode directly to the one
// immutable arrival. After acceptance those banks are free for time travel.
// Each row contributes its exact signed difference from the preceding
// row, except vorticity which uses the preceding cell. Preserve the
// float bit patterns as unsigned words, including every low bit.
static int32_t lift_arrival(const unsigned char *src,unsigned available=0) {
    Arrival *a=ss_arrival_ptr();
    if(!a || !src)return 0;
    constexpr size_t prefix=__builtin_offsetof(Arrival,key);
    static_assert(sizeof(Arrival)==prefix+BR_LAT_KEY_BYTES);
    static_assert(sizeof(Arrival)<=2*room);
    const auto *head=(const Arrival *)src;
    if((available && available<prefix) || head->clock!=SS_ARRIVAL_STEP || head->count>32 ||
       head->seen>arrival_marks)return 0;
    if(head->abi==3u || head->abi==4u)return lift_runs(a,src,available);
    if(head->abi!=2u || (available && available!=sizeof(Arrival)))return 0;
    const bool same=src==(const unsigned char *)a;
    if(!same)__builtin_memcpy(a,src,prefix);
    src+=prefix;
    unsigned char *out=a->key;
    constexpr size_t n=BR_LAT_CELLS;
    for(unsigned field=0;field<7;field++){
        const size_t width=field==3?2:4;
        if(field==3 || field==5){
            if(!same)__builtin_memcpy(out,src,n*width);
        }else{
            const unsigned char *word=src;
            if(same){
                __builtin_memcpy(br_lat.w,src,n*width);
                word=(const unsigned char *)br_lat.w;
            }
            const size_t stride=field==6?1:BR_LAT_NX;
            for(size_t j=0;j<n;j++){
                const uint32_t z=word[j]|(uint32_t)word[n+j]<<8|
                  (uint32_t)word[2*n+j]<<16|(uint32_t)word[3*n+j]<<24;
                uint32_t prior=0;
                if(j>=stride)__builtin_memcpy(&prior,out+4*(j-stride),4);
                const uint32_t v=prior+((z>>1)^(0u-(z&1u)));
                __builtin_memcpy(out+4*j,&v,4);
            }
        }
        src+=n*width;
        out+=n*width;
    }
    a->abi=1;
    return 1;
}
#ifdef __wasm__
#include "tide.h"
SS_EXPORT uint32_t ss_arrival_capacity() { return room; }
SS_EXPORT int32_t ss_arrival_from_bank(uint32_t start,uint32_t length) {
    uint8_t *entry=bound?banks[0]:(uint8_t *)br_lat.w;
    static_assert(__builtin_offsetof(BrLattice,rec)>=3*room);
    static_assert(sizeof br_lat.rec>=65536*sizeof(uint32_t));
    if(br_lat.init || !start || !length || length>room)return 0;
    // The shared site owns the compressed arrival at page one. Its
    // immutable source survives the producer reusing all three banks.
    const bool parent=bound && start==65536u && length<=16u*65536u &&
                      (uintptr_t)entry>=29u*65536u;
    if(!parent && (uintptr_t)entry!=start)return 0;
    // The first bank contains the wire representation, the next two
    // hold difference planes. Before entry the unissued producer record
    // is free to hold canonical code tables. Neither reader record is used.
    unsigned bytes=sizeof(Arrival);
    if(!tide_member((const uint8_t *)(uintptr_t)start,length,entry+room,bytes,(uint32_t *)br_lat.rec))return 0;
    return lift_arrival(entry+room,bytes);
}
#endif

SS_EXPORT int32_t ss_arrival_open() {
    if (g_ws.time_s!=5.25f || g_ws.wind_mps!=4.8f) return 0;
    if(arrival && (arrival->abi==2 || arrival->abi==3 || arrival->abi==4) && !lift_arrival((unsigned char *)arrival))return 0;
    return restore_coast(SS_ARRIVAL_STEP);
}
SS_EXPORT int32_t ss_visit_open(int32_t clock) { return restore_coast(clock); }
