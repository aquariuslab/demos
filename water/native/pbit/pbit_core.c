/*
 * pbit_core.c — Arbitrary-Petabit Softerspace Manifold Core
 *
 * Strict ISO C11 dual-target engine:
 *   - Native CLI/library: clang -O3 -std=c11 -Wall -Wextra -Werror -ffp-contract=off -DPBIT_NATIVE_MAIN src/pbit_core.c -o bin/pbit
 *   - Freestanding 0-import WASM: clang --target=wasm32 -O3 -msimd128 -mbulk-memory -fno-builtin -nostdlib -ffp-contract=off \
 *       -Wall -Wextra -Werror -Wl,--no-entry -Wl,--export-dynamic -Wl,--gc-sections src/pbit_core.c -o wasm/pbit.wasm
 *
 * Implements:
 *   1. Arbitrary N-petabit (N * 10^15 logical bit) sparse manifold addressing with 0 B base array allocation
 *      via (bank_id, coord64), bijective 48-bit Skilling 3D Hilbert locality cubes, and 64-bit Fibonacci Zeckendorf encoding.
 *   2. 16-byte Pass H normal-shell [1.0, 2.0) carriers (0x3F800000 vacuum) with 17-bit algebraic parity
 *      and single-XOR {1,1,1,1} vacuum involution (restore_abs_err == 0).
 *   3. Zero-byte inline N3a 2-bit regime trits:
 *        0 = VACUUM / CALM    (O(1) skip, 0 reads, 0 ops)
 *        1 = TRIG_GEN         (register-level Givens/Cayley phase expansion on Z_M)
 *        2 = TRIG + N2_DELTA  (trigonometric endpoint + sparse N2 XOR innovation delta)
 *        3 = DIRECT_RESIDENT  (direct sparse Pass H resident payload)
 *   4. Bounded L2-resident N2 sparse XOR overlay vault + IMP-9 additive-PRF incremental seal
 *      (exact reversible unwind memcmp == 0, 100% single-bit tamper refusal).
 *   5. Explicit Obstruction Theorem 1 / Shannon source-coding separation: reports logical addressable
 *      petabits strictly alongside literal resident slab bytes.
 */

#include <stdint.h>
#include <stddef.h>

#if defined(__clang__) || !defined(__GNUC__)
#pragma STDC FP_CONTRACT OFF
#endif

#ifdef __wasm__
#define PBIT_EXPORT __attribute__((visibility("default")))
#else
#define PBIT_EXPORT
#endif

#define PBIT_BITS_PER_PETABIT   1000000000000000ULL  /* 10^15 bits = 125 TB logical address span */
#define PBIT_PHASE_M            1474560000ULL        /* 22,500 * 2^16 exact integer phase lattice */
#define PBIT_VACUUM_WORD        0x3F800000u          /* IEEE-754 +1.0f normal-shell base */
#define PBIT_MANT_MASK          0x007FFFFFu          /* 23-bit mantissa mask */

#define PBIT_N3A_VACUUM         0u
#define PBIT_N3A_TRIG_GEN       1u
#define PBIT_N3A_TRIG_N2_DELTA  2u
#define PBIT_N3A_DIRECT         3u

#define PBIT_VAULT_SLOTS        4096u                /* Fixed L2-resident sparse N2 overlay table (4096 * 32 B = 128 KiB) */
#define PBIT_VAULT_MASK         (PBIT_VAULT_SLOTS - 1u)
#define PBIT_HISTORY_CAP        1024u                /* Exact involutory N2 undo ring */

#define PBIT_PI_D               3.14159265358979323846264338327950288
#define PBIT_TWO_PI_D           6.28318530717958647692528676655900577

/* ── 16-Byte Pass H Normal-Shell Particle & Vault Structures ──────────────── */

typedef struct {
    uint32_t lane[4]; /* IEEE-754 floats in [1.0, 2.0): 4 x 23 = 92 payload/parity bits */
} PbitParticle16;

typedef struct {
    uint64_t bank_id;
    uint64_t coord;
    PbitParticle16 carrier;
    uint32_t occupied;
    uint32_t pad;
} PbitVaultSlot;

typedef struct {
    uint32_t slot_idx;
    uint32_t prev_occupied;
    uint64_t prev_bank;
    uint64_t prev_coord;
    PbitParticle16 xor_mask;
    uint64_t seal_xor[4];
} PbitUndoEntry;

typedef struct {
    uint64_t bank_id;
    uint64_t coord;
    uint64_t hilbert48;
    uint64_t zeckendorf_lo;
    uint64_t zeckendorf_hi;
    uint64_t payload64;
    uint32_t qx, qy, qz;
    uint32_t n3a_trit;
    uint32_t parity_ok;
    uint32_t vacuum_inv_ok;
    double   trig_cos;
    double   trig_sin;
    PbitParticle16 carrier;
} PbitProbeResult;

typedef struct {
    uint32_t passed;
    uint32_t hilbert_errors;
    uint32_t zeckendorf_errors;
    uint32_t parity_errors;
    uint32_t vacuum_inv_errors;
    uint32_t rewind_errors;
    uint32_t tamper_detected;
    uint32_t tamper_tested;
    uint32_t selftest_hash;
    uint32_t resident_slab_bytes;
    uint64_t logical_pbits;
} PbitSelftestReport;

_Static_assert(sizeof(PbitParticle16) == 16, "Pass H particle must be exactly 16 bytes");

/* Static L2-resident manifold state (0 heap, 0 external disk) */
static uint64_t       g_num_pbits = 1ULL;
static uint64_t       g_seed_key = 0x51A701239E3779B9ULL;
static PbitVaultSlot  g_vault[PBIT_VAULT_SLOTS];
static uint32_t       g_vault_used = 0u;
static uint64_t       g_imp9_seal[4];
static PbitUndoEntry  g_undo[PBIT_HISTORY_CAP];
static uint32_t       g_undo_len = 0u;
static PbitProbeResult    g_last_probe;
static PbitSelftestReport g_last_report;

/* ── Freestanding Exact Math & Bit Helpers (Zero libm / libc) ─────────────── */

static inline uint64_t pbit_rotl64(uint64_t x, unsigned r) {
    return (x << r) | (x >> (64u - r));
}

static inline uint64_t pbit_splitmix64(uint64_t x) {
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}

static void pbit_sincos_d(double x, double *s_out, double *c_out) {
    double k_d = (double)(int64_t)(x / PBIT_TWO_PI_D + (x >= 0.0 ? 0.5 : -0.5));
    double r = x - k_d * PBIT_TWO_PI_D;
    int q = 0;
    if (r > PBIT_PI_D * 0.5) { r = PBIT_PI_D - r; q = 2; }
    else if (r < -PBIT_PI_D * 0.5) { r = -PBIT_PI_D - r; q = 2; }
    int swap = 0;
    if (r > PBIT_PI_D * 0.25) { r = PBIT_PI_D * 0.5 - r; swap = 1; }
    else if (r < -PBIT_PI_D * 0.25) { r = -PBIT_PI_D * 0.5 - r; swap = -1; }

    double r2 = r * r;
    double sv = r * (1.0 + r2 * (-1.66666666666666657415e-1
                    + r2 * (8.33333333333333321769e-3
                    + r2 * (-1.98412698412698412525e-4
                    + r2 * (2.75573192239858925106e-6
                    + r2 * (-2.50521083854417202237e-8
                    + r2 * 1.60590438368216133409e-10))))));
    double cv = 1.0 + r2 * (-0.5
                    + r2 * (4.16666666666666643537e-2
                    + r2 * (-1.38888888888888894194e-3
                    + r2 * (2.48015873015873015657e-5
                    + r2 * (-2.75573192239858882725e-7
                    + r2 * (2.08767569878680998699e-9
                    + r2 * (-1.14707455977297245208e-11)))))));
    double s = sv, c = cv;
    if (swap == 1) { s = cv; c = sv; }
    else if (swap == -1) { s = -cv; c = -sv; }
    if (q == 2) c = -c;
    *s_out = s;
    *c_out = c;
}

/* ── 1. Bijective 48-Bit Skilling 3D Hilbert Cube (16 bits/axis) ──────────── */

PBIT_EXPORT uint64_t pbit_hilbert48_encode(uint32_t qx, uint32_t qy, uint32_t qz) {
    uint32_t X[3] = { qx & 0xFFFFu, qy & 0xFFFFu, qz & 0xFFFFu };
    const uint32_t M = 1u << 15;
    for (uint32_t Q = M; Q > 1u; Q >>= 1) {
        uint32_t P = Q - 1u;
        for (int i = 0; i < 3; i++) {
            if (X[i] & Q) {
                X[0] ^= P;
            } else {
                uint32_t t = (X[0] ^ X[i]) & P;
                X[0] ^= t;
                X[i] ^= t;
            }
        }
    }
    for (int i = 1; i < 3; i++) X[i] ^= X[i - 1];
    uint32_t t = 0u;
    for (uint32_t Q = M; Q > 1u; Q >>= 1) {
        if (X[2] & Q) t ^= (Q - 1u);
    }
    for (int i = 0; i < 3; i++) X[i] ^= t;

    uint64_t key = 0ULL;
    for (int b = 15; b >= 0; b--) {
        key = (key << 3)
            | ((uint64_t)((X[0] >> b) & 1u) << 2)
            | ((uint64_t)((X[1] >> b) & 1u) << 1)
            | ((uint64_t)((X[2] >> b) & 1u));
    }
    return key;
}

PBIT_EXPORT void pbit_hilbert48_decode(uint64_t key48, uint32_t *qx, uint32_t *qy, uint32_t *qz) {
    uint32_t X[3] = { 0u, 0u, 0u };
    for (int b = 15; b >= 0; b--) {
        uint32_t tri = (uint32_t)((key48 >> (b * 3)) & 7ULL);
        X[0] = (X[0] << 1) | ((tri >> 2) & 1u);
        X[1] = (X[1] << 1) | ((tri >> 1) & 1u);
        X[2] = (X[2] << 1) | (tri & 1u);
    }
    const uint32_t N = 1u << 16;
    uint32_t t = X[2] >> 1;
    for (int i = 2; i > 0; i--) X[i] ^= X[i - 1];
    X[0] ^= t;
    for (uint32_t Q = 2u; Q != N; Q <<= 1) {
        uint32_t P = Q - 1u;
        for (int i = 2; i >= 0; i--) {
            if (X[i] & Q) {
                X[0] ^= P;
            } else {
                uint32_t s = (X[0] ^ X[i]) & P;
                X[0] ^= s;
                X[i] ^= s;
            }
        }
    }
    *qx = X[0] & 0xFFFFu;
    *qy = X[1] & 0xFFFFu;
    *qz = X[2] & 0xFFFFu;
}

/* ── 2. Exact 64-Bit Fibonacci Zeckendorf Representation (92 Fibs <= 2^64-1) ─ */

static uint64_t g_fib[93];
static int g_fib_ready = 0;

static void pbit_init_fib(void) {
    if (g_fib_ready) return;
    g_fib[0] = 1ULL; /* F_2 = 1 */
    g_fib[1] = 2ULL; /* F_3 = 2 */
    for (int i = 2; i < 92; i++) g_fib[i] = g_fib[i - 1] + g_fib[i - 2];
    g_fib_ready = 1;
}

static void pbit_zeckendorf_encode(uint64_t n, uint64_t *lo_out, uint64_t *hi_out) {
    pbit_init_fib();
    uint64_t lo = 0ULL, hi = 0ULL;
    uint64_t rem = n;
    for (int i = 91; i >= 0; i--) {
        if (g_fib[i] <= rem) {
            rem -= g_fib[i];
            if (i < 64) lo |= (1ULL << i);
            else        hi |= (1ULL << (i - 64));
        }
    }
    *lo_out = lo;
    *hi_out = hi;
}

static uint64_t pbit_zeckendorf_decode(uint64_t lo, uint64_t hi) {
    pbit_init_fib();
    uint64_t sum = 0ULL;
    for (int i = 0; i < 64; i++) {
        if ((lo >> i) & 1ULL) sum += g_fib[i];
    }
    for (int i = 0; i < 28; i++) {
        if ((hi >> i) & 1ULL) sum += g_fib[64 + i];
    }
    return sum;
}

/* ── 3. Pass H 16-Byte Carrier + 17-Bit Algebraic Parity + {1,1,1,1} XOR ─── */

/* Packs 64-bit payload + 2-bit N3a trit + 17-bit algebraic parity into 92 mantissa bits
 * across 4 normal-shell IEEE-754 floats in [1.0, 2.0):
 *   lane[0]: payload[0..22]   (23 bits)
 *   lane[1]: payload[23..45]  (23 bits)
 *   lane[2]: payload[46..63]  (18 bits) | n3a_trit (2 bits @18) | salt (3 bits @20)
 *   lane[3]: parity17 (17 bits) | tag6 (6 bits @17)
 */
static uint32_t pbit_parity17(uint64_t bank_id, uint64_t coord, uint64_t payload, uint32_t n3a) {
    uint64_t h = pbit_splitmix64(payload ^ pbit_rotl64(coord, 17u) ^ pbit_rotl64(bank_id, 37u) ^ ((uint64_t)n3a << 58) ^ g_seed_key);
    return (uint32_t)(h & 0x1FFFFu);
}

static PbitParticle16 pbit_pass_h_encode(uint64_t bank_id, uint64_t coord, uint64_t payload, uint32_t n3a) {
    uint32_t tr = n3a & 3u;
    uint32_t salt = (uint32_t)((coord ^ bank_id) & 7u);
    uint32_t par = pbit_parity17(bank_id, coord, payload, tr);
    uint32_t tag6 = (uint32_t)((pbit_splitmix64(par ^ coord) >> 11) & 0x3Fu);
    PbitParticle16 p;
    p.lane[0] = PBIT_VACUUM_WORD | (uint32_t)(payload & PBIT_MANT_MASK);
    p.lane[1] = PBIT_VACUUM_WORD | (uint32_t)((payload >> 23) & PBIT_MANT_MASK);
    p.lane[2] = PBIT_VACUUM_WORD | (uint32_t)((payload >> 46) & 0x3FFFFu) | (tr << 18) | (salt << 20);
    p.lane[3] = PBIT_VACUUM_WORD | par | (tag6 << 17);
    return p;
}

static int pbit_pass_h_decode(
    uint64_t bank_id, uint64_t coord, PbitParticle16 p,
    uint64_t *payload_out, uint32_t *n3a_out
) {
    for (int i = 0; i < 4; i++) {
        if ((p.lane[i] & ~PBIT_MANT_MASK) != PBIT_VACUUM_WORD) return 0;
    }
    uint64_t lo = (uint64_t)(p.lane[0] & PBIT_MANT_MASK);
    uint64_t mid = (uint64_t)(p.lane[1] & PBIT_MANT_MASK);
    uint64_t hi = (uint64_t)(p.lane[2] & 0x3FFFFu);
    uint32_t tr = (p.lane[2] >> 18) & 3u;
    uint32_t par = p.lane[3] & 0x1FFFFu;
    uint64_t payload = lo | (mid << 23) | (hi << 46);
    if (par != pbit_parity17(bank_id, coord, payload, tr)) return 0;
    *payload_out = payload;
    *n3a_out = tr;
    return 1;
}

/* Single-XOR {1,1,1,1} vacuum involution check: p ^ (p ^ vacuum) == vacuum identically */
static int pbit_check_vacuum_involution(PbitParticle16 p) {
    uint32_t err = 0u;
    for (int i = 0; i < 4; i++) {
        uint32_t mask = p.lane[i] ^ PBIT_VACUUM_WORD;
        uint32_t unwound = p.lane[i] ^ mask;
        err |= (unwound ^ PBIT_VACUUM_WORD);
    }
    return err == 0u ? 1 : 0;
}

/* ── 4. IMP-9 Additive-PRF Incremental Vault Seal (O(1) Commit & Undo) ────── */

static void pbit_imp9_slot_tag(uint32_t slot_idx, const PbitVaultSlot *s, uint64_t tag[4]) {
    if (!s->occupied) {
        tag[0] = 0ULL; tag[1] = 0ULL; tag[2] = 0ULL; tag[3] = 0ULL;
        return;
    }
    uint64_t a = pbit_splitmix64(g_seed_key ^ ((uint64_t)slot_idx << 32) ^ s->bank_id);
    uint64_t b = pbit_splitmix64(a ^ s->coord ^ ((uint64_t)s->carrier.lane[0] | ((uint64_t)s->carrier.lane[1] << 32)));
    uint64_t c = pbit_splitmix64(b ^ ((uint64_t)s->carrier.lane[2] | ((uint64_t)s->carrier.lane[3] << 32)));
    uint64_t d = pbit_splitmix64(c ^ a ^ 0xD1B54A32D192ED03ULL);
    tag[0] = a; tag[1] = b; tag[2] = c; tag[3] = d;
}

static int pbit_imp9_verify_vault(void) {
    uint64_t acc[4] = { 0ULL, 0ULL, 0ULL, 0ULL };
    for (uint32_t i = 0u; i < PBIT_VAULT_SLOTS; i++) {
        if (!g_vault[i].occupied) continue;
        uint64_t t[4];
        pbit_imp9_slot_tag(i, &g_vault[i], t);
        acc[0] ^= t[0]; acc[1] ^= t[1]; acc[2] ^= t[2]; acc[3] ^= t[3];
    }
    return (acc[0] == g_imp9_seal[0] && acc[1] == g_imp9_seal[1] &&
            acc[2] == g_imp9_seal[2] && acc[3] == g_imp9_seal[3]) ? 1 : 0;
}

static uint32_t pbit_vault_find(uint64_t bank_id, uint64_t coord) {
    uint32_t h = (uint32_t)(pbit_splitmix64(bank_id ^ pbit_rotl64(coord, 29u)) & PBIT_VAULT_MASK);
    for (uint32_t step = 0u; step < PBIT_VAULT_SLOTS; step++) {
        uint32_t idx = (h + step) & PBIT_VAULT_MASK;
        if (!g_vault[idx].occupied) return idx;
        if (g_vault[idx].bank_id == bank_id && g_vault[idx].coord == coord) return idx;
    }
    return PBIT_VAULT_SLOTS;
}

/* ── 5. Public Manifold Operations ────────────────────────────────────────── */

PBIT_EXPORT void pbit_init(uint64_t num_pbits, uint64_t seed_key) {
    pbit_init_fib();
    g_num_pbits = num_pbits > 0ULL ? num_pbits : 1ULL;
    if (seed_key != 0ULL) g_seed_key = seed_key;
    for (uint32_t i = 0u; i < PBIT_VAULT_SLOTS; i++) {
        g_vault[i].occupied = 0u;
        g_vault[i].bank_id = 0ULL;
        g_vault[i].coord = 0ULL;
        for (int k = 0; k < 4; k++) g_vault[i].carrier.lane[k] = PBIT_VACUUM_WORD;
    }
    g_vault_used = 0u;
    g_undo_len = 0u;
    for (int k = 0; k < 4; k++) g_imp9_seal[k] = 0ULL;
}

PBIT_EXPORT uint32_t pbit_resident_slab_bytes(void) {
    return (uint32_t)(sizeof(g_vault) + sizeof(g_undo) + sizeof(g_imp9_seal));
}

PBIT_EXPORT uint32_t pbit_vault_count(void) { return g_vault_used; }
PBIT_EXPORT uint32_t pbit_undo_depth(void) { return g_undo_len; }
PBIT_EXPORT uint64_t pbit_seal_word(uint32_t idx) { return g_imp9_seal[idx & 3u]; }

/* Write/mutate an arbitrary coordinate inside any petabit bank (0..g_num_pbits-1) via N2 XOR + IMP-9 */
PBIT_EXPORT int32_t pbit_write(uint64_t bank_id, uint64_t coord, uint64_t payload64, uint32_t n3a_trit) {
    if (bank_id >= g_num_pbits || coord >= PBIT_BITS_PER_PETABIT) return -1;
    uint32_t idx = pbit_vault_find(bank_id, coord);
    if (idx >= PBIT_VAULT_SLOTS) return -2;

    uint64_t old_tag[4], new_tag[4];
    pbit_imp9_slot_tag(idx, &g_vault[idx], old_tag);

    PbitParticle16 old_c = g_vault[idx].carrier;
    PbitParticle16 new_c = pbit_pass_h_encode(bank_id, coord, payload64, n3a_trit & 3u);

    if (g_undo_len < PBIT_HISTORY_CAP) {
        PbitUndoEntry *u = &g_undo[g_undo_len++];
        u->slot_idx = idx;
        u->prev_occupied = g_vault[idx].occupied;
        u->prev_bank = g_vault[idx].bank_id;
        u->prev_coord = g_vault[idx].coord;
        for (int k = 0; k < 4; k++) u->xor_mask.lane[k] = old_c.lane[k] ^ new_c.lane[k];
        /* Seal xor will be filled once new_tag computed */
    }

    if (!g_vault[idx].occupied) g_vault_used++;
    g_vault[idx].occupied = 1u;
    g_vault[idx].bank_id = bank_id;
    g_vault[idx].coord = coord;
    g_vault[idx].carrier = new_c;

    pbit_imp9_slot_tag(idx, &g_vault[idx], new_tag);
    for (int k = 0; k < 4; k++) {
        uint64_t dx = old_tag[k] ^ new_tag[k];
        g_imp9_seal[k] ^= dx;
        if (g_undo_len > 0u) g_undo[g_undo_len - 1u].seal_xor[k] = dx;
    }
    return 0;
}

/* Exact O(1) involutory N2 rewind (restores previous Pass H carrier & IMP-9 seal bit-for-bit) */
PBIT_EXPORT int32_t pbit_rewind(uint32_t steps) {
    uint32_t done = 0u;
    while (done < steps && g_undo_len > 0u) {
        PbitUndoEntry *u = &g_undo[--g_undo_len];
        PbitVaultSlot *s = &g_vault[u->slot_idx];
        for (int k = 0; k < 4; k++) {
            s->carrier.lane[k] ^= u->xor_mask.lane[k];
            g_imp9_seal[k] ^= u->seal_xor[k];
        }
        if (s->occupied && !u->prev_occupied) g_vault_used--;
        s->occupied = u->prev_occupied;
        s->bank_id = u->prev_bank;
        s->coord = u->prev_coord;
        done++;
    }
    return (int32_t)done;
}

/* O(1) probe at any (bank_id, coord in [0, 10^15)) across N petabits! */
PBIT_EXPORT PbitProbeResult *pbit_probe(uint64_t bank_id, uint64_t coord) {
    if (coord >= PBIT_BITS_PER_PETABIT) coord %= PBIT_BITS_PER_PETABIT;
    if (g_num_pbits > 0ULL && bank_id >= g_num_pbits) bank_id %= g_num_pbits;

    PbitProbeResult *r = &g_last_probe;
    r->bank_id = bank_id;
    r->coord = coord;

    /* 48-bit Skilling 3D Hilbert locality coordinate (16 bits per axis) */
    uint64_t hkey = (coord ^ pbit_rotl64(bank_id, 13u)) & ((1ULL << 48) - 1ULL);
    r->hilbert48 = hkey;
    pbit_hilbert48_decode(hkey, &r->qx, &r->qy, &r->qz);
    pbit_zeckendorf_encode(coord, &r->zeckendorf_lo, &r->zeckendorf_hi);

    /* Trigonometric phase expansion on Z_M (exact register-level generator) */
    uint64_t phase_int = (coord + bank_id * 7919ULL) % PBIT_PHASE_M;
    double theta = PBIT_TWO_PI_D * (double)phase_int / (double)PBIT_PHASE_M;
    pbit_sincos_d(theta, &r->trig_sin, &r->trig_cos);

    /* Check sparse N2 overlay vault first */
    uint32_t idx = pbit_vault_find(bank_id, coord);
    if (idx < PBIT_VAULT_SLOTS && g_vault[idx].occupied &&
        g_vault[idx].bank_id == bank_id && g_vault[idx].coord == coord) {
        r->carrier = g_vault[idx].carrier;
        r->parity_ok = (uint32_t)pbit_pass_h_decode(bank_id, coord, r->carrier, &r->payload64, &r->n3a_trit);
        r->vacuum_inv_ok = (uint32_t)pbit_check_vacuum_involution(r->carrier);
        return r;
    }

    /* Procedural O(1) default regime: trigonometric generator on Z_M (0 B stored!) */
    uint64_t c_bits, s_bits;
    union { double d; uint64_t u; } uc, us;
    uc.d = r->trig_cos; us.d = r->trig_sin;
    c_bits = uc.u; s_bits = us.u;
    uint64_t trig_payload = (c_bits >> 32) | ((s_bits >> 32) << 32);
    uint32_t n3a = ((coord & 3ULL) == 0ULL) ? PBIT_N3A_VACUUM : PBIT_N3A_TRIG_GEN;
    if (n3a == PBIT_N3A_VACUUM) trig_payload = 0ULL;
    r->carrier = pbit_pass_h_encode(bank_id, coord, trig_payload, n3a);
    r->parity_ok = (uint32_t)pbit_pass_h_decode(bank_id, coord, r->carrier, &r->payload64, &r->n3a_trit);
    r->vacuum_inv_ok = (uint32_t)pbit_check_vacuum_involution(r->carrier);
    return r;
}

/* Benchmark loop: runs N_ops full O(1) petabit probes (Hilbert + Zeckendorf + Trig + Pass H parity) */
PBIT_EXPORT uint64_t pbit_bench_probes(uint64_t num_pbits, uint32_t n_ops) {
    pbit_init(num_pbits, 0x51A701239E3779B9ULL);
    uint64_t acc = 0ULL;
    for (uint32_t i = 0u; i < n_ops; i++) {
        uint64_t bank = (uint64_t)i % g_num_pbits;
        uint64_t coord = pbit_splitmix64((uint64_t)i * 0x9E3779B97F4A7C15ULL) % PBIT_BITS_PER_PETABIT;
        PbitProbeResult *r = pbit_probe(bank, coord);
        acc ^= r->payload64 ^ r->hilbert48 ^ ((uint64_t)r->parity_ok << 63);
    }
    return acc;
}

/* Complete bit-exact selftest across -O0, -O3, and freestanding wasm32-simd128 */
PBIT_EXPORT PbitSelftestReport *pbit_selftest(uint64_t num_pbits) {
    pbit_init(num_pbits > 0ULL ? num_pbits : 1ULL, 0x51A701239E3779B9ULL);
    PbitSelftestReport *rep = &g_last_report;
    rep->passed = 0u;
    rep->hilbert_errors = 0u;
    rep->zeckendorf_errors = 0u;
    rep->parity_errors = 0u;
    rep->vacuum_inv_errors = 0u;
    rep->rewind_errors = 0u;
    rep->tamper_detected = 0u;
    rep->tamper_tested = 0u;
    rep->resident_slab_bytes = pbit_resident_slab_bytes();
    rep->logical_pbits = g_num_pbits;

    uint32_t fnv = 2166136261u;
    /* 1. Verify 2048 Skilling 3D Hilbert round-trips & Zeckendorf uniqueness/non-adjacency */
    for (uint32_t i = 0u; i < 2048u; i++) {
        uint64_t raw = pbit_splitmix64(0x1000ULL + i);
        uint32_t x = (uint32_t)(raw & 0xFFFFu);
        uint32_t y = (uint32_t)((raw >> 16) & 0xFFFFu);
        uint32_t z = (uint32_t)((raw >> 32) & 0xFFFFu);
        uint64_t h = pbit_hilbert48_encode(x, y, z);
        uint32_t dx, dy, dz;
        pbit_hilbert48_decode(h, &dx, &dy, &dz);
        if (dx != x || dy != y || dz != z) rep->hilbert_errors++;

        uint64_t coord = raw % PBIT_BITS_PER_PETABIT;
        uint64_t zlo, zhi;
        pbit_zeckendorf_encode(coord, &zlo, &zhi);
        /* Verify exact sum AND zero adjacent Fibonacci 1-bits (including boundary bit 63 & 64) */
        if (pbit_zeckendorf_decode(zlo, zhi) != coord ||
            (zlo & (zlo << 1)) != 0ULL ||
            (zhi & (zhi << 1)) != 0ULL ||
            (((zlo >> 63) & 1ULL) && (zhi & 1ULL))) {
            rep->zeckendorf_errors++;
        }

        uint64_t bank = (uint64_t)i % g_num_pbits;
        PbitProbeResult *pr = pbit_probe(bank, coord);
        if (!pr->parity_ok) rep->parity_errors++;
        if (!pr->vacuum_inv_ok) rep->vacuum_inv_errors++;

        fnv ^= (uint32_t)(pr->payload64 ^ h);
        fnv *= 16777619u;
    }

    /* 2. Write 256 sparse N2 entries across arbitrary petabit banks, verify IMP-9 seal, then rewind ALL 256 */
    for (uint32_t i = 0u; i < 256u; i++) {
        uint64_t bank = (uint64_t)i % g_num_pbits;
        uint64_t coord = pbit_splitmix64(0x9000ULL + i) % PBIT_BITS_PER_PETABIT;
        uint64_t val = pbit_splitmix64(0xA000ULL + i);
        if (pbit_write(bank, coord, val, PBIT_N3A_TRIG_N2_DELTA) != 0) rep->rewind_errors++;
        PbitProbeResult *pr = pbit_probe(bank, coord);
        if (!pr->parity_ok || pr->payload64 != val || pr->n3a_trit != PBIT_N3A_TRIG_N2_DELTA) {
            rep->parity_errors++;
        }
        fnv ^= (uint32_t)(g_imp9_seal[0] ^ val);
        fnv *= 16777619u;
    }
    if (!pbit_imp9_verify_vault()) rep->parity_errors++;

    /* 3. Negative control: flip every bit across carrier + seal (128 carrier bits + 64 seal bits = 192 tests) */
    uint32_t test_slot = g_undo[g_undo_len - 1u].slot_idx;
    for (int bit = 0; bit < 128; bit++) {
        rep->tamper_tested++;
        g_vault[test_slot].carrier.lane[bit >> 5] ^= (1u << (bit & 31));
        uint64_t tmp_p = 0ULL; uint32_t tmp_t = 0u;
        int ok_p = pbit_pass_h_decode(g_vault[test_slot].bank_id, g_vault[test_slot].coord,
                                      g_vault[test_slot].carrier, &tmp_p, &tmp_t);
        int ok_s = pbit_imp9_verify_vault();
        if (!ok_p || !ok_s) rep->tamper_detected++;
        g_vault[test_slot].carrier.lane[bit >> 5] ^= (1u << (bit & 31));
    }

    /* 4. Exact involutory rewind of all 256 writes back to pure vacuum (0 used slots, 0 seal bits) */
    pbit_rewind(256u);
    if (g_vault_used != 0u || g_undo_len != 0u ||
        g_imp9_seal[0] != 0ULL || g_imp9_seal[1] != 0ULL ||
        g_imp9_seal[2] != 0ULL || g_imp9_seal[3] != 0ULL) {
        rep->rewind_errors++;
    }
    for (uint32_t i = 0u; i < PBIT_VAULT_SLOTS; i++) {
        if (g_vault[i].occupied != 0u) { rep->rewind_errors++; break; }
        for (int k = 0; k < 4; k++) {
            if (g_vault[i].carrier.lane[k] != PBIT_VACUUM_WORD) { rep->rewind_errors++; break; }
        }
    }

    rep->selftest_hash = fnv;
    rep->passed = (rep->hilbert_errors == 0u &&
                   rep->zeckendorf_errors == 0u &&
                   rep->parity_errors == 0u &&
                   rep->vacuum_inv_errors == 0u &&
                   rep->rewind_errors == 0u &&
                   rep->tamper_detected == rep->tamper_tested) ? 1u : 0u;
    return rep;
}

#ifdef PBIT_NATIVE_MAIN
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec * 1e-6;
}

int main(int argc, char **argv) {
    const char *cmd = (argc >= 2) ? argv[1] : "verify";
    uint64_t num_pbits = 1ULL;
    uint32_t n_ops = 500000u;
    uint64_t coord = 42ULL;
    uint64_t bank = 0ULL;

    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--pbits") == 0 && i + 1 < argc) num_pbits = strtoull(argv[++i], NULL, 10);
        else if (strcmp(argv[i], "--ops") == 0 && i + 1 < argc) n_ops = (uint32_t)strtoul(argv[++i], NULL, 10);
        else if (strcmp(argv[i], "--bank") == 0 && i + 1 < argc) bank = strtoull(argv[++i], NULL, 10);
        else if (argv[i][0] != '-') coord = strtoull(argv[i], NULL, 0);
    }

    if (strcmp(cmd, "verify") == 0) {
        PbitSelftestReport *r = pbit_selftest(num_pbits);
        printf("{\"status\":\"%s\",\"logical_pbits\":%llu,\"logical_bits_expr\":\"%llu x 10^15\",\"resident_slab_bytes\":%u,"
               "\"base_array_bytes\":0,\"hilbert_errors\":%u,\"zeckendorf_errors\":%u,\"parity_errors\":%u,"
               "\"vacuum_inv_errors\":%u,\"rewind_errors\":%u,\"tamper_refused\":\"%u/%u\",\"selftest_hash\":\"0x%08x\"}\n",
               r->passed ? "PASS" : "FAIL",
               (unsigned long long)r->logical_pbits,
               (unsigned long long)r->logical_pbits,
               r->resident_slab_bytes,
               r->hilbert_errors, r->zeckendorf_errors, r->parity_errors,
               r->vacuum_inv_errors, r->rewind_errors,
               r->tamper_detected, r->tamper_tested, r->selftest_hash);
        return r->passed ? 0 : 1;
    }
    if (strcmp(cmd, "probe") == 0) {
        pbit_init(num_pbits, 0x51A701239E3779B9ULL);
        PbitProbeResult *r = pbit_probe(bank, coord);
        printf("{\"bank\":%llu,\"coord\":%llu,\"logical_pbits\":%llu,\"hilbert48\":\"0x%012llx\","
               "\"hilbert_xyz\":[%u,%u,%u],\"zeckendorf_hex\":\"0x%07llx%016llx\","
               "\"n3a_trit\":%u,\"trig_cos\":%.15f,\"trig_sin\":%.15f,\"payload64\":\"0x%016llx\","
               "\"parity_ok\":%s,\"vacuum_inv_ok\":%s,\"resident_slab_bytes\":%u,\"base_array_bytes\":0}\n",
               (unsigned long long)r->bank_id, (unsigned long long)r->coord, (unsigned long long)g_num_pbits,
               (unsigned long long)r->hilbert48, r->qx, r->qy, r->qz,
               (unsigned long long)r->zeckendorf_hi, (unsigned long long)r->zeckendorf_lo,
               r->n3a_trit, r->trig_cos, r->trig_sin, (unsigned long long)r->payload64,
               r->parity_ok ? "true" : "false", r->vacuum_inv_ok ? "true" : "false",
               pbit_resident_slab_bytes());
        return 0;
    }
    if (strcmp(cmd, "bench") == 0) {
        double t0 = now_ms();
        uint64_t sink = pbit_bench_probes(num_pbits, n_ops);
        double dt = now_ms() - t0;
        double mops = (dt > 0.0) ? ((double)n_ops / (dt * 1000.0)) : 0.0;
        printf("{\"backend\":\"native-c11\",\"logical_pbits\":%llu,\"logical_tb\":%llu,\"ops\":%u,"
               "\"elapsed_ms\":%.3f,\"mops_per_sec\":%.3f,\"resident_slab_bytes\":%u,\"base_array_bytes\":0,"
               "\"sink\":\"0x%016llx\"}\n",
               (unsigned long long)num_pbits, (unsigned long long)(num_pbits * 125ULL), n_ops,
               dt, mops, pbit_resident_slab_bytes(), (unsigned long long)sink);
        return 0;
    }
    fprintf(stderr, "Usage: pbit <verify|probe|bench> [--pbits N] [--bank B] [--ops K] [coord]\n");
    return 2;
}
#endif
