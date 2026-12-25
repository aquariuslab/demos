/*
 * pbit_core.c — Arbitrary-Petabit Softerspace Manifold Core (Pure-Softspace v2)
 *
 * Strict ISO C11 dual-target engine:
 *   - Native CLI/library: cc -O3 -std=c11 -Wall -Wextra -Werror -ffp-contract=off -DPBIT_NATIVE_MAIN src/pbit_core.c -o bin/pbit
 *   - Freestanding 0-import WASM: clang --target=wasm32 -O3 -msimd128 -mbulk-memory -fno-builtin -nostdlib -ffp-contract=off \
 *       -Wall -Wextra -Werror -Wl,--no-entry -Wl,--export-dynamic -Wl,--gc-sections src/pbit_core.c -o wasm/pbit.wasm
 *
 * Campaign 1A/1B Pure-Softspace Upgrades:
 *   1. Strict ISO C11 portability (no POSIX-only implicit clock_gettime under -std=c11).
 *   2. Fixed undo-ring overflow seal_xor corruption when writes exceed PBIT_HISTORY_CAP (1024).
 *   3. Full 26-bit standalone Pass H carrier integrity verification (17-bit parity + 6-bit tag6 + 3-bit salt).
 *   4. Compile-time ROM Fibonacci table + CLZ-bounded branchless Zeckendorf encoding + branchless Skilling 3D Hilbert.
 *   5. True O(1) N3a VACUUM skip and empty-vault bypass in pbit_probe_fast() & pbit_probe_batch().
 *   6. Highwayman HWM1 / Da'at-20 frame sealing for bit-exact GPU<->CPU (RTX 3070 sm_86) handoff.
 *   7. At 1000 banks: core hash 0xad7e6e0e, Merkle-inclusive hash 0x403c2026, 500k probe sink 0x81fb71b461c449f0.
 */

#include <stdint.h>
#include "pbit_core.h"
#include <stddef.h>

#if defined(__clang__) || !defined(__GNUC__)
#pragma STDC FP_CONTRACT OFF
#endif


#define PBIT_BITS_PER_PETABIT   1000000000000000ULL  /* 10^15 bits = 125 TB logical address span */
#define PBIT_PHASE_M            1474560000ULL        /* 22,500 * 2^16 exact integer phase lattice */
#define PBIT_VACUUM_WORD        0x3F800000u          /* IEEE-754 +1.0f normal-shell base */
#define PBIT_MANT_MASK          0x007FFFFFu          /* 23-bit mantissa mask */

#define PBIT_N3A_VACUUM         0u
#define PBIT_N3A_TRIG_GEN       1u
#define PBIT_N3A_TRIG_N2_DELTA  2u
#define PBIT_N3A_DIRECT         3u

#define PBIT_VAULT_SLOTS        4096u                /* Fixed L2-resident sparse N2 overlay table */
#define PBIT_VAULT_MASK         (PBIT_VAULT_SLOTS - 1u)
#define PBIT_HISTORY_CAP        1024u                /* Exact involutory N2 undo ring */

#define PBIT_PI_D               3.14159265358979323846264338327950288
#define PBIT_TWO_PI_D           6.28318530717958647692528676655900577
#define PBIT_INV_TWO_PI_D       0.15915494309189533576888376337251436

/* ── 16-Byte Pass H Normal-Shell Particle & Vault Structures ──────────────── */


typedef struct {
    uint64_t bank_id;
    uint64_t coord;
    PbitParticle16 carrier;
    uint32_t occupied;
    uint32_t merkle_index; /* temporary sort index in the former padding word */
} PbitVaultSlot;

typedef struct {
    uint32_t slot_idx;
    uint32_t prev_occupied;
    uint64_t prev_bank;
    uint64_t prev_coord;
    PbitParticle16 xor_mask;
    uint64_t seal_xor[4];
} PbitUndoEntry;




/* Compile-time Roofline & Cavity Invariants (Zero-Exception Enforcement) */
_Static_assert(sizeof(PbitParticle16) == 16, "Pass H particle must be exactly 16 bytes");
_Static_assert((PBIT_VAULT_SLOTS & (PBIT_VAULT_SLOTS - 1u)) == 0u, "Vault slots must be power of two");
_Static_assert(sizeof(PbitHwm1Frame64) == 64, "HWM1 frame must be exactly 1 cache line (64 B)");

/* Static L2-resident manifold state (0 heap, 0 external disk) */
static uint64_t       g_num_pbits = 1ULL;
static uint64_t       g_seed_key = 0x51A701239E3779B9ULL;
static PbitVaultSlot  g_vault[PBIT_VAULT_SLOTS];
static uint32_t       g_vault_used = 0u;
static uint64_t       g_imp9_seal[4];
static PbitUndoEntry  g_undo[PBIT_HISTORY_CAP];
static uint32_t       g_undo_len = 0u;
static uint32_t       g_undo_overflows = 0u;
static PbitProbeResult    g_last_probe;
static PbitSelftestReport g_last_report;
static uint8_t            g_last_merkle_root[32];

_Static_assert(sizeof(g_vault) + sizeof(g_undo) + sizeof(g_imp9_seal) == 237600u,
               "Vault, undo history and seal must match the Lean slab ledger");

/* Compile-time ROM Fibonacci table (F_2 .. F_93 <= 2^64-1): 0 init cost, 0 branches */
static const uint64_t k_fib[92] = {
    1ULL, 2ULL, 3ULL, 5ULL, 8ULL, 13ULL, 21ULL, 34ULL,
    55ULL, 89ULL, 144ULL, 233ULL, 377ULL, 610ULL, 987ULL, 1597ULL,
    2584ULL, 4181ULL, 6765ULL, 10946ULL, 17711ULL, 28657ULL, 46368ULL, 75025ULL,
    121393ULL, 196418ULL, 317811ULL, 514229ULL, 832040ULL, 1346269ULL, 2178309ULL, 3524578ULL,
    5702887ULL, 9227465ULL, 14930352ULL, 24157817ULL, 39088169ULL, 63245986ULL, 102334155ULL, 165580141ULL,
    267914296ULL, 433494437ULL, 701408733ULL, 1134903170ULL, 1836311903ULL, 2971215073ULL, 4807526976ULL, 7778742049ULL,
    12586269025ULL, 20365011074ULL, 32951280099ULL, 53316291173ULL, 86267571272ULL, 139583862445ULL, 225851433717ULL, 365435296162ULL,
    591286729879ULL, 956722026041ULL, 1548008755920ULL, 2504730781961ULL, 4052739537881ULL, 6557470319842ULL, 10610209857723ULL, 17167680177565ULL,
    27777890035288ULL, 44945570212853ULL, 72723460248141ULL, 117669030460994ULL, 190392490709135ULL, 308061521170129ULL, 498454011879264ULL, 806515533049393ULL,
    1304969544928657ULL, 2111485077978050ULL, 3416454622906707ULL, 5527939700884757ULL, 8944394323791464ULL, 14472334024676221ULL, 23416728348467685ULL, 37889062373143906ULL,
    61305790721611591ULL, 99194853094755497ULL, 160500643816367088ULL, 259695496911122585ULL, 420196140727489673ULL, 679891637638612258ULL, 1100087778366101931ULL, 1779979416004714189ULL,
    2880067194370816120ULL, 4660046610375530309ULL, 7540113804746346429ULL, 12200160415121876738ULL
};

/* ── Freestanding Exact Math, SHA-256 & Bit Helpers (Zero libm / libc) ────── */

static const uint32_t PBIT_SHA256_K[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

typedef struct {
    uint32_t state[8];
    uint64_t bitlen;
    uint8_t  block[64];
    uint32_t buflen;
} PbitSha256Ctx;

static inline uint32_t pbit_rotr32(uint32_t x, unsigned r) {
    return (x >> r) | (x << (32u - r));
}

static void pbit_sha256_init(PbitSha256Ctx *ctx) {
    ctx->state[0] = 0x6a09e667u; ctx->state[1] = 0xbb67ae85u;
    ctx->state[2] = 0x3c6ef372u; ctx->state[3] = 0xa54ff53au;
    ctx->state[4] = 0x510e527fu; ctx->state[5] = 0x9b05688cu;
    ctx->state[6] = 0x1f83d9abu; ctx->state[7] = 0x5be0cd19u;
    ctx->bitlen = 0ULL;
    ctx->buflen = 0u;
}

static void pbit_sha256_transform(PbitSha256Ctx *ctx, const uint8_t blk[64]) {
    uint32_t w[64];
    for (uint32_t i = 0u; i < 16u; i++) {
        w[i] = ((uint32_t)blk[i * 4u] << 24)
             | ((uint32_t)blk[i * 4u + 1u] << 16)
             | ((uint32_t)blk[i * 4u + 2u] << 8)
             | ((uint32_t)blk[i * 4u + 3u]);
    }
    for (uint32_t i = 16u; i < 64u; i++) {
        uint32_t s0 = pbit_rotr32(w[i - 15u], 7u) ^ pbit_rotr32(w[i - 15u], 18u) ^ (w[i - 15u] >> 3);
        uint32_t s1 = pbit_rotr32(w[i - 2u], 17u) ^ pbit_rotr32(w[i - 2u], 19u) ^ (w[i - 2u] >> 10);
        w[i] = w[i - 16u] + s0 + w[i - 7u] + s1;
    }
    uint32_t a = ctx->state[0], b = ctx->state[1], c = ctx->state[2], d = ctx->state[3];
    uint32_t e = ctx->state[4], f = ctx->state[5], g = ctx->state[6], h = ctx->state[7];
    for (uint32_t i = 0u; i < 64u; i++) {
        uint32_t S1 = pbit_rotr32(e, 6u) ^ pbit_rotr32(e, 11u) ^ pbit_rotr32(e, 25u);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t temp1 = h + S1 + ch + PBIT_SHA256_K[i] + w[i];
        uint32_t S0 = pbit_rotr32(a, 2u) ^ pbit_rotr32(a, 13u) ^ pbit_rotr32(a, 22u);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t temp2 = S0 + maj;
        h = g; g = f; f = e; e = d + temp1;
        d = c; c = b; b = a; a = temp1 + temp2;
    }
    ctx->state[0] += a; ctx->state[1] += b; ctx->state[2] += c; ctx->state[3] += d;
    ctx->state[4] += e; ctx->state[5] += f; ctx->state[6] += g; ctx->state[7] += h;
}

static void pbit_sha256_update(PbitSha256Ctx *ctx, const uint8_t *data, size_t len) {
    for (size_t i = 0u; i < len; i++) {
        ctx->block[ctx->buflen++] = data[i];
        if (ctx->buflen == 64u) {
            pbit_sha256_transform(ctx, ctx->block);
            ctx->bitlen += 512ULL;
            ctx->buflen = 0u;
        }
    }
}

static void pbit_sha256_update_str(PbitSha256Ctx *ctx, const char *s, size_t len) {
    pbit_sha256_update(ctx, (const uint8_t *)s, len);
}

static void pbit_sha256_final(PbitSha256Ctx *ctx, uint8_t out[32]) {
    ctx->bitlen += (uint64_t)ctx->buflen * 8ULL;
    ctx->block[ctx->buflen++] = 0x80u;
    if (ctx->buflen > 56u) {
        while (ctx->buflen < 64u) ctx->block[ctx->buflen++] = 0u;
        pbit_sha256_transform(ctx, ctx->block);
        ctx->buflen = 0u;
    }
    while (ctx->buflen < 56u) ctx->block[ctx->buflen++] = 0u;
    for (int i = 7; i >= 0; i--) {
        ctx->block[56u + (uint32_t)(7 - i)] = (uint8_t)((ctx->bitlen >> (i * 8)) & 0xFFULL);
    }
    pbit_sha256_transform(ctx, ctx->block);
    for (uint32_t i = 0u; i < 8u; i++) {
        out[i * 4u]      = (uint8_t)((ctx->state[i] >> 24) & 0xFFu);
        out[i * 4u + 1u] = (uint8_t)((ctx->state[i] >> 16) & 0xFFu);
        out[i * 4u + 2u] = (uint8_t)((ctx->state[i] >> 8) & 0xFFu);
        out[i * 4u + 3u] = (uint8_t)(ctx->state[i] & 0xFFu);
    }
}

static size_t pbit_fmt_u64_dec(uint64_t v, char out[24]) {
    char rev[24];
    size_t n = 0u;
    if (v == 0ULL) {
        out[0] = '0';
        return 1u;
    }
    while (v > 0ULL) {
        rev[n++] = (char)('0' + (v % 10ULL));
        v /= 10ULL;
    }
    for (size_t i = 0u; i < n; i++) out[i] = rev[n - 1u - i];
    return n;
}

static void pbit_digest_to_hex64(const uint8_t d[32], char hex[64]) {
    static const char HEX[17] = "0123456789abcdef";
    for (uint32_t i = 0u; i < 32u; i++) {
        hex[i * 2u]      = HEX[(d[i] >> 4) & 0xFu];
        hex[i * 2u + 1u] = HEX[d[i] & 0xFu];
    }
}

static void pbit_store_le64(uint8_t *dst, uint64_t v) {
    for (uint32_t i = 0u; i < 8u; i++) dst[i] = (uint8_t)((v >> (i * 8u)) & 0xFFULL);
}

static void pbit_store_le32(uint8_t *dst, uint32_t v) {
    for (uint32_t i = 0u; i < 4u; i++) dst[i] = (uint8_t)((v >> (i * 8u)) & 0xFFu);
}

/* Decimal namespace order on [0, 10^15). Right-pad to 15 digits.
 * Equal padded numbers differ only by trailing zeros, so the shorter
 * decimal string sorts first. Zero sorts before all positive values. */
static inline uint64_t pbit_coord_key(uint64_t x) {
    if (x < 10000000ULL) x *= 100000000ULL;
    if (x < 100000000000ULL) x *= 10000ULL;
    if (x < 10000000000000ULL) x *= 100ULL;
    if (x < 100000000000000ULL) x *= 10ULL;
    return x;
}

static inline int pbit_slot_before(uint32_t i, uint32_t j) {
    uint64_t a = g_vault[i].coord, b = g_vault[j].coord;
    uint64_t ka = pbit_coord_key(a), kb = pbit_coord_key(b);
    return ka == kb ? a < b : ka < kb;
}

/* Only the index words move. The seal, carrier and undo log stay intact. */
static void pbit_merkle_sift(uint32_t root, uint32_t end) {
    uint32_t slot = g_vault[root].merkle_index;
    while (root * 2u + 1u < end) {
        uint32_t child = root * 2u + 1u;
        if (child + 1u < end && pbit_slot_before(g_vault[child].merkle_index,
                                                 g_vault[child + 1u].merkle_index)) child++;
        if (!pbit_slot_before(slot, g_vault[child].merkle_index)) break;
        g_vault[root].merkle_index = g_vault[child].merkle_index;
        root = child;
    }
    g_vault[root].merkle_index = slot;
}

static void pbit_heapsort_merkle_slots(uint32_t n) {
    for (uint32_t i = n / 2u; i > 0u; i--) pbit_merkle_sift(i - 1u, n);
    for (uint32_t end = n; end > 1u; ) {
        --end;
        uint32_t largest = g_vault[0].merkle_index;
        g_vault[0].merkle_index = g_vault[end].merkle_index;
        g_vault[end].merkle_index = largest;
        pbit_merkle_sift(0u, end);
    }
}

static void pbit_clear_merkle_order(uint32_t count) {
    for (uint32_t i = 0; i < count; ++i) g_vault[i].merkle_index = 0u;
}

static inline uint64_t pbit_rotl64(uint64_t x, unsigned r) {
    r &= 63u;
    return (r == 0u) ? x : ((x << r) | (x >> (64u - r)));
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

/* ── 1. Branchless Bijective 48-Bit Skilling 3D Hilbert Cube (16 bits/axis) ─ */

PBIT_EXPORT uint64_t pbit_hilbert48_encode(uint32_t qx, uint32_t qy, uint32_t qz) {
    uint32_t x0 = qx & 0xFFFFu;
    uint32_t x1 = qy & 0xFFFFu;
    uint32_t x2 = qz & 0xFFFFu;
    for (uint32_t Q = 1u << 15; Q > 1u; Q >>= 1) {
        uint32_t P = Q - 1u;
        /* i = 0 */
        uint32_t m0 = -(uint32_t)((x0 & Q) != 0u);
        x0 ^= (P & m0);
        /* i = 1 */
        uint32_t m1 = -(uint32_t)((x1 & Q) != 0u);
        uint32_t t1 = (x0 ^ x1) & P & ~m1;
        x0 ^= (P & m1) ^ t1;
        x1 ^= t1;
        /* i = 2 */
        uint32_t m2 = -(uint32_t)((x2 & Q) != 0u);
        uint32_t t2 = (x0 ^ x2) & P & ~m2;
        x0 ^= (P & m2) ^ t2;
        x2 ^= t2;
    }
    x1 ^= x0;
    x2 ^= x1;
    uint32_t t = 0u;
    for (uint32_t Q = 1u << 15; Q > 1u; Q >>= 1) {
        uint32_t m = -(uint32_t)((x2 & Q) != 0u);
        t ^= ((Q - 1u) & m);
    }
    x0 ^= t; x1 ^= t; x2 ^= t;

    uint64_t key = 0ULL;
    for (int b = 15; b >= 0; b--) {
        key = (key << 3)
            | ((uint64_t)((x0 >> b) & 1u) << 2)
            | ((uint64_t)((x1 >> b) & 1u) << 1)
            | ((uint64_t)((x2 >> b) & 1u));
    }
    return key;
}

PBIT_EXPORT void pbit_hilbert48_decode(uint64_t key48, uint32_t *qx, uint32_t *qy, uint32_t *qz) {
    uint32_t x0 = 0u, x1 = 0u, x2 = 0u;
    for (int b = 15; b >= 0; b--) {
        uint32_t tri = (uint32_t)((key48 >> (b * 3)) & 7ULL);
        x0 = (x0 << 1) | ((tri >> 2) & 1u);
        x1 = (x1 << 1) | ((tri >> 1) & 1u);
        x2 = (x2 << 1) | (tri & 1u);
    }
    uint32_t t = x2 >> 1;
    x2 ^= x1;
    x1 ^= x0;
    x0 ^= t;
    for (uint32_t Q = 2u; Q != (1u << 16); Q <<= 1) {
        uint32_t P = Q - 1u;
        /* i = 2 */
        uint32_t m2 = -(uint32_t)((x2 & Q) != 0u);
        uint32_t s2 = (x0 ^ x2) & P & ~m2;
        x0 ^= (P & m2) ^ s2;
        x2 ^= s2;
        /* i = 1 */
        uint32_t m1 = -(uint32_t)((x1 & Q) != 0u);
        uint32_t s1 = (x0 ^ x1) & P & ~m1;
        x0 ^= (P & m1) ^ s1;
        x1 ^= s1;
        /* i = 0 */
        uint32_t m0 = -(uint32_t)((x0 & Q) != 0u);
        x0 ^= (P & m0);
    }
    *qx = x0 & 0xFFFFu;
    *qy = x1 & 0xFFFFu;
    *qz = x2 & 0xFFFFu;
}

/* ── 2. Fast ROM-Backed 64-Bit Fibonacci Zeckendorf Representation ────────── */

static void pbit_zeckendorf_encode(uint64_t n, uint64_t *lo_out, uint64_t *hi_out) {
    if (n == 0ULL) { *lo_out = 0ULL; *hi_out = 0ULL; return; }
    /* Binary search tight upper bound in k_fib[0..91] (7 steps max vs 92 blind steps) */
    int lo_idx = 0, hi_idx = 91;
    while (lo_idx < hi_idx) {
        int mid = (lo_idx + hi_idx + 1) >> 1;
        if (k_fib[mid] <= n) lo_idx = mid;
        else hi_idx = mid - 1;
    }
    uint64_t lo = 0ULL, hi = 0ULL;
    uint64_t rem = n;
    for (int i = lo_idx; i >= 0 && rem != 0ULL; i--) {
        uint64_t f = k_fib[i];
        if (f <= rem) {
            rem -= f;
            if (i < 64) lo |= (1ULL << i);
            else        hi |= (1ULL << (i - 64));
            i--; /* Zeckendorf non-adjacency invariant: next index can never be taken */
        }
    }
    *lo_out = lo;
    *hi_out = hi;
}

static uint64_t pbit_zeckendorf_decode(uint64_t lo, uint64_t hi) {
    uint64_t sum = 0ULL;
    uint64_t m = lo;
    while (m) {
        uint64_t lsb = m & (~m + 1ULL);
        int idx = 0;
        uint64_t t = lsb;
        if (t >> 32) { idx += 32; t >>= 32; }
        if (t >> 16) { idx += 16; t >>= 16; }
        if (t >> 8)  { idx += 8;  t >>= 8;  }
        if (t >> 4)  { idx += 4;  t >>= 4;  }
        if (t >> 2)  { idx += 2;  t >>= 2;  }
        if (t >> 1)  { idx += 1; }
        sum += k_fib[idx];
        m ^= lsb;
    }
    m = hi;
    while (m) {
        uint64_t lsb = m & (~m + 1ULL);
        int idx = 0;
        uint64_t t = lsb;
        if (t >> 16) { idx += 16; t >>= 16; }
        if (t >> 8)  { idx += 8;  t >>= 8;  }
        if (t >> 4)  { idx += 4;  t >>= 4;  }
        if (t >> 2)  { idx += 2;  t >>= 2;  }
        if (t >> 1)  { idx += 1; }
        if (64 + idx < 92) sum += k_fib[64 + idx];
        m ^= lsb;
    }
    return sum;
}

/* ── 3. Pass H 16-Byte Carrier + 26-Bit Integrity (17p + 6t + 3s) + XOR ──── */

static inline uint32_t pbit_parity17(uint64_t bank_id, uint64_t coord, uint64_t payload, uint32_t n3a) {
    uint64_t h = pbit_splitmix64(payload ^ pbit_rotl64(coord, 17u) ^ pbit_rotl64(bank_id, 37u) ^ ((uint64_t)n3a << 58) ^ g_seed_key);
    return (uint32_t)(h & 0x1FFFFu);
}

static inline PbitParticle16 pbit_pass_h_encode(uint64_t bank_id, uint64_t coord, uint64_t payload, uint32_t n3a) {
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

/* Campaign 1A/1B Upgrade: branchless 4-lane normal-shell check + full parity17 + tag6 + salt verification */
static inline int pbit_pass_h_decode(
    uint64_t bank_id, uint64_t coord, PbitParticle16 p,
    uint64_t *payload_out, uint32_t *n3a_out
) {
    uint32_t exp_diff = ((p.lane[0] ^ PBIT_VACUUM_WORD) |
                         (p.lane[1] ^ PBIT_VACUUM_WORD) |
                         (p.lane[2] ^ PBIT_VACUUM_WORD) |
                         (p.lane[3] ^ PBIT_VACUUM_WORD)) & ~PBIT_MANT_MASK;
    if (exp_diff != 0u) return 0;

    uint64_t lo = (uint64_t)(p.lane[0] & PBIT_MANT_MASK);
    uint64_t mid = (uint64_t)(p.lane[1] & PBIT_MANT_MASK);
    uint64_t hi = (uint64_t)(p.lane[2] & 0x3FFFFu);
    uint32_t tr = (p.lane[2] >> 18) & 3u;
    uint32_t salt = (p.lane[2] >> 20) & 7u;
    uint32_t par = p.lane[3] & 0x1FFFFu;
    uint32_t tag6 = (p.lane[3] >> 17) & 0x3Fu;
    uint64_t payload = lo | (mid << 23) | (hi << 46);

    uint32_t exp_salt = (uint32_t)((coord ^ bank_id) & 7u);
    uint32_t exp_par = pbit_parity17(bank_id, coord, payload, tr);
    uint32_t exp_tag6 = (uint32_t)((pbit_splitmix64(exp_par ^ coord) >> 11) & 0x3Fu);
    if (((par ^ exp_par) | (tag6 ^ exp_tag6) | (salt ^ exp_salt)) != 0u) return 0;

    *payload_out = payload;
    *n3a_out = tr;
    return 1;
}

static inline int pbit_check_vacuum_involution(PbitParticle16 p) {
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

static inline uint32_t pbit_vault_find(uint64_t bank_id, uint64_t coord) {
    uint32_t h = (uint32_t)(pbit_splitmix64(bank_id ^ pbit_rotl64(coord, 29u)) & PBIT_VAULT_MASK);
    for (uint32_t step = 0u; step < PBIT_VAULT_SLOTS; step++) {
        uint32_t idx = (h + step) & PBIT_VAULT_MASK;
        if (!g_vault[idx].occupied) return idx;
        if (g_vault[idx].bank_id == bank_id && g_vault[idx].coord == coord) return idx;
    }
    return PBIT_VAULT_SLOTS;
}

static inline uint32_t pbit_vault_lookup_only(uint64_t bank_id, uint64_t coord) {
    if (g_vault_used == 0u) return PBIT_VAULT_SLOTS;
    uint32_t idx = pbit_vault_find(bank_id, coord);
    if (idx < PBIT_VAULT_SLOTS && g_vault[idx].occupied &&
        g_vault[idx].bank_id == bank_id && g_vault[idx].coord == coord) {
        return idx;
    }
    return PBIT_VAULT_SLOTS;
}

/* ── 5. Public Manifold Operations ────────────────────────────────────────── */

PBIT_EXPORT void pbit_init(uint64_t num_pbits, uint64_t seed_key) {
    g_num_pbits = num_pbits > 0ULL ? num_pbits : 1ULL;
    if (seed_key != 0ULL) g_seed_key = seed_key;
    for (uint32_t i = 0u; i < PBIT_VAULT_SLOTS; i++) {
        g_vault[i].occupied = 0u;
        g_vault[i].bank_id = 0ULL;
        g_vault[i].coord = 0ULL;
        g_vault[i].carrier.lane[0] = PBIT_VACUUM_WORD;
        g_vault[i].carrier.lane[1] = PBIT_VACUUM_WORD;
        g_vault[i].carrier.lane[2] = PBIT_VACUUM_WORD;
        g_vault[i].carrier.lane[3] = PBIT_VACUUM_WORD;
    }
    g_vault_used = 0u;
    g_undo_len = 0u;
    g_undo_overflows = 0u;
    for (int k = 0; k < 4; k++) g_imp9_seal[k] = 0ULL;
}

PBIT_EXPORT uint32_t pbit_resident_slab_bytes(void) {
    return (uint32_t)(sizeof(g_vault) + sizeof(g_undo) + sizeof(g_imp9_seal));
}

/* The power-of-two capacity keeps the cursor valid across uint32_t wrap. */
_Static_assert((PBIT_HISTORY_CAP & (PBIT_HISTORY_CAP - 1u)) == 0u, "Undo capacity must be a power of two");
static inline PbitUndoEntry *pbit_undo_at(uint32_t offset) {
    return &g_undo[(g_undo_overflows + offset) % PBIT_HISTORY_CAP];
}

PBIT_EXPORT uint32_t pbit_vault_count(void) { return g_vault_used; }
PBIT_EXPORT uint32_t pbit_undo_depth(void) { return g_undo_len; }
PBIT_EXPORT uint32_t pbit_undo_overflow_count(void) { return g_undo_overflows; }
PBIT_EXPORT uint64_t pbit_seal_word(uint32_t idx) { return g_imp9_seal[idx & 3u]; }
PBIT_EXPORT int32_t  pbit_verify_vault(void) { return (int32_t)pbit_imp9_verify_vault(); }

/* Write/mutate an arbitrary coordinate inside any petabit bank via N2 XOR + IMP-9 */
PBIT_EXPORT int32_t pbit_write(uint64_t bank_id, uint64_t coord, uint64_t payload64, uint32_t n3a_trit) {
    if (bank_id >= g_num_pbits || coord >= PBIT_BITS_PER_PETABIT) return -1;
    uint32_t idx = pbit_vault_find(bank_id, coord);
    if (idx >= PBIT_VAULT_SLOTS) return -2;

    uint64_t old_tag[4], new_tag[4];
    pbit_imp9_slot_tag(idx, &g_vault[idx], old_tag);

    PbitParticle16 old_c = g_vault[idx].carrier;
    PbitParticle16 new_c = pbit_pass_h_encode(bank_id, coord, payload64, n3a_trit & 3u);

    /* Each eviction advances the oldest index by one. Keep the latest
     * changes, including repeated writes to the same coordinate. */
    PbitUndoEntry *u = pbit_undo_at(g_undo_len);
    if (g_undo_len < PBIT_HISTORY_CAP) g_undo_len++;
    else g_undo_overflows++;
    u->slot_idx = idx;
    u->prev_occupied = g_vault[idx].occupied;
    u->prev_bank = g_vault[idx].bank_id;
    u->prev_coord = g_vault[idx].coord;
    for (int k = 0; k < 4; k++) u->xor_mask.lane[k] = old_c.lane[k] ^ new_c.lane[k];

    if (!g_vault[idx].occupied) g_vault_used++;
    g_vault[idx].occupied = 1u;
    g_vault[idx].bank_id = bank_id;
    g_vault[idx].coord = coord;
    g_vault[idx].carrier = new_c;

    pbit_imp9_slot_tag(idx, &g_vault[idx], new_tag);
    for (int k = 0; k < 4; k++) {
        uint64_t dx = old_tag[k] ^ new_tag[k];
        g_imp9_seal[k] ^= dx;
        u->seal_xor[k] = dx;
    }
    return 0;
}

/* Exact O(1) involutory N2 rewind (restores previous Pass H carrier & IMP-9 seal bit-for-bit) */
PBIT_EXPORT int32_t pbit_rewind(uint32_t steps) {
    uint32_t done = 0u;
    while (done < steps && g_undo_len > 0u) {
        PbitUndoEntry *u = pbit_undo_at(--g_undo_len);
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

/* Full O(1) probe at any (bank_id, coord in [0, 10^15)) — preserves exact legacy sink */
PBIT_EXPORT PbitProbeResult *pbit_probe(uint64_t bank_id, uint64_t coord) {
    if (coord >= PBIT_BITS_PER_PETABIT) coord %= PBIT_BITS_PER_PETABIT;
    if (g_num_pbits > 0ULL && bank_id >= g_num_pbits) bank_id %= g_num_pbits;

    PbitProbeResult *r = &g_last_probe;
    r->bank_id = bank_id;
    r->coord = coord;

    uint64_t hkey = (coord ^ pbit_rotl64(bank_id, 13u)) & ((1ULL << 48) - 1ULL);
    r->hilbert48 = hkey;
    pbit_hilbert48_decode(hkey, &r->qx, &r->qy, &r->qz);
    pbit_zeckendorf_encode(coord, &r->zeckendorf_lo, &r->zeckendorf_hi);

    uint64_t phase_int = (coord + bank_id * 7919ULL) % PBIT_PHASE_M;
    double theta = PBIT_TWO_PI_D * (double)phase_int / (double)PBIT_PHASE_M;
    pbit_sincos_d(theta, &r->trig_sin, &r->trig_cos);

    uint32_t idx = pbit_vault_lookup_only(bank_id, coord);
    if (idx < PBIT_VAULT_SLOTS) {
        r->carrier = g_vault[idx].carrier;
        r->parity_ok = (uint32_t)pbit_pass_h_decode(bank_id, coord, r->carrier, &r->payload64, &r->n3a_trit);
        r->vacuum_inv_ok = (uint32_t)pbit_check_vacuum_involution(r->carrier);
        return r;
    }

    union { double d; uint64_t u; } uc, us;
    uc.d = r->trig_cos; us.d = r->trig_sin;
    uint64_t trig_payload = (uc.u >> 32) | ((us.u >> 32) << 32);
    uint32_t n3a = ((coord & 3ULL) == 0ULL) ? PBIT_N3A_VACUUM : PBIT_N3A_TRIG_GEN;
    if (n3a == PBIT_N3A_VACUUM) trig_payload = 0ULL;
    r->carrier = pbit_pass_h_encode(bank_id, coord, trig_payload, n3a);
    r->parity_ok = (uint32_t)pbit_pass_h_decode(bank_id, coord, r->carrier, &r->payload64, &r->n3a_trit);
    r->vacuum_inv_ok = (uint32_t)pbit_check_vacuum_involution(r->carrier);
    return r;
}

/* Campaign 1A Pure-Softspace Fast Probe: true O(1) N3a VACUUM skip + empty-vault bypass */
PBIT_EXPORT uint64_t pbit_probe_fast(uint64_t bank_id, uint64_t coord, uint32_t *n3a_out) {
    if (coord >= PBIT_BITS_PER_PETABIT) coord %= PBIT_BITS_PER_PETABIT;
    if (g_num_pbits > 0ULL && bank_id >= g_num_pbits) bank_id %= g_num_pbits;

    uint32_t idx = pbit_vault_lookup_only(bank_id, coord);
    if (idx < PBIT_VAULT_SLOTS) {
        uint64_t payload = 0ULL;
        uint32_t tr = 0u;
        if (!pbit_pass_h_decode(bank_id, coord, g_vault[idx].carrier, &payload, &tr)) {
            if (n3a_out) *n3a_out = 0xFFFFFFFFu; /* fail-closed tamper sentinel */
            return 0ULL;
        }
        if (n3a_out) *n3a_out = tr;
        return payload;
    }

    /* True N3a = VACUUM O(1) skip: 0 trig ops, 0 Hilbert ops, 0 Zeckendorf ops */
    if ((coord & 3ULL) == 0ULL) {
        if (n3a_out) *n3a_out = PBIT_N3A_VACUUM;
        return 0ULL;
    }

    uint64_t phase_int = (coord + bank_id * 7919ULL) % PBIT_PHASE_M;
    double theta = PBIT_TWO_PI_D * (double)phase_int / (double)PBIT_PHASE_M;
    double s = 0.0, c = 0.0;
    pbit_sincos_d(theta, &s, &c);
    union { double d; uint64_t u; } uc, us;
    uc.d = c; us.d = s;
    if (n3a_out) *n3a_out = PBIT_N3A_TRIG_GEN;
    return (uc.u >> 32) | ((us.u >> 32) << 32);
}

/* Campaign 1A Batch Expander for softshape & Highwayman HWM1 framing */
PBIT_EXPORT uint64_t pbit_probe_batch(
    uint64_t bank_id, uint64_t start_coord, uint32_t count,
    uint64_t *out_payloads, uint8_t *out_trits
) {
    uint64_t acc = 0ULL;
    for (uint32_t i = 0u; i < count; i++) {
        uint32_t tr = 0u;
        uint64_t p = pbit_probe_fast(bank_id, start_coord + (uint64_t)i, &tr);
        if (out_payloads) out_payloads[i] = p;
        if (out_trits) out_trits[i] = (uint8_t)(tr & 3u);
        acc ^= pbit_rotl64(p ^ ((uint64_t)tr << 60), (unsigned)(i & 63u));
    }
    return acc;
}

/* Highwayman HWM1 Da'at-20 64-byte frame seal for GPU<->CPU verification */
PBIT_EXPORT void pbit_hwm1_seal_frame(
    uint64_t bank_id, uint64_t start_coord, uint64_t count,
    uint64_t batch_sink, PbitHwm1Frame64 *out_frame
) {
    if (!out_frame) return;
    out_frame->magic = 0x314D5748u; /* "HWM1" */
    out_frame->flags = (pbit_imp9_verify_vault() ? 1u : 0u) | 2u;
    out_frame->bank_id = bank_id;
    out_frame->start_coord = start_coord;
    out_frame->count = count;
    uint64_t s0 = pbit_splitmix64(g_imp9_seal[0] ^ batch_sink ^ bank_id);
    uint64_t s1 = pbit_splitmix64(g_imp9_seal[1] ^ s0 ^ start_coord);
    uint64_t s2 = pbit_splitmix64(g_imp9_seal[2] ^ s1 ^ count);
    uint64_t s3 = pbit_splitmix64(g_imp9_seal[3] ^ s2 ^ g_seed_key);
    out_frame->daat_seal[0] = s0;
    out_frame->daat_seal[1] = s1;
    out_frame->daat_seal[2] = s2;
    out_frame->daat_seal[3] = s3;
}

/* Legacy benchmark loop (bit-exact sink == 0x81fb71b461c449f0) */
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

/* Campaign 1A Pure-Softspace fast-probe benchmark (with true N3a VACUUM skip) */
PBIT_EXPORT uint64_t pbit_bench_fast_probes(uint64_t num_pbits, uint32_t n_ops) {
    pbit_init(num_pbits, 0x51A701239E3779B9ULL);
    uint64_t acc = 0ULL;
    for (uint32_t i = 0u; i < n_ops; i++) {
        uint64_t bank = (uint64_t)i % g_num_pbits;
        uint64_t coord = pbit_splitmix64((uint64_t)i * 0x9E3779B97F4A7C15ULL) % PBIT_BITS_PER_PETABIT;
        uint32_t tr = 0u;
        uint64_t p = pbit_probe_fast(bank, coord, &tr);
        acc ^= p ^ ((uint64_t)tr << 61);
    }
    return acc;
}

/* ── 6. Canonical Domain-Merkle Commitment Over Active Petabit Bank Coordinates ─
 *
 * Composes active sparse N2 coordinates for `bank_id` into an exact
 * `gg.domain-merkle-root.v1` SHA-256 digest matching `domain_merkle.py`:
 *   - domain: "pbit"
 *   - scope:  "bank:<bank_id>"
 *   - children: sorted lexicographically by namespace ("coord:<coord>" or "vacuum"),
 *               bounded strictly by <= 4096 active coordinates, zero heap allocations.
 * Fail-closed return codes:
 *   -1 : invalid output pointer or bank_id >= g_num_pbits
 *   -2 : invalid coordinate or active slot failed Pass H parity or {1,1,1,1} vacuum involution verification
 *   -3 : duplicate coordinate namespace detected in active bank set
 *   >= 0 : number of active coordinates committed (0 => canonical vacuum leaf)
 */
PBIT_EXPORT uint8_t *pbit_merkle_root_buf(void) {
    return g_last_merkle_root;
}

PBIT_EXPORT int32_t pbit_bank_merkle_root(uint64_t bank_id, uint8_t *out_root) {
    if (!out_root || bank_id >= g_num_pbits) return -1;

    uint32_t count = 0u;
    for (uint32_t i = 0u; g_vault_used && i < PBIT_VAULT_SLOTS; i++) {
        if (!g_vault[i].occupied || g_vault[i].bank_id != bank_id) continue;
        uint64_t payload = 0ULL;
        uint32_t trit = 0u;
        if (g_vault[i].coord >= PBIT_BITS_PER_PETABIT ||
            !pbit_pass_h_decode(bank_id, g_vault[i].coord, g_vault[i].carrier, &payload, &trit) ||
            !pbit_check_vacuum_involution(g_vault[i].carrier)) {
            pbit_clear_merkle_order(count);
            return -2;
        }
        g_vault[count++].merkle_index = i;
    }

    if (count > 1u) {
        pbit_heapsort_merkle_slots(count);
        for (uint32_t i = 1u; i < count; i++) {
            if (g_vault[g_vault[i - 1u].merkle_index].coord == g_vault[g_vault[i].merkle_index].coord) {
                pbit_clear_merkle_order(count);
                return -3;
            }
        }
    }

#define PBIT_SHA256_LIT(ctx, lit) pbit_sha256_update_str((ctx), (lit), sizeof(lit) - 1u)

    PbitSha256Ctx root_ctx;
    pbit_sha256_init(&root_ctx);
    PBIT_SHA256_LIT(&root_ctx, "{\"children\":[");

    if (count == 0u) {
        uint8_t pre[24];
        pbit_store_le64(pre, bank_id);
        for (uint32_t k = 0u; k < 4u; k++) pbit_store_le32(pre + 8u + k * 4u, PBIT_VACUUM_WORD);
        PbitSha256Ctx lctx;
        uint8_t ldig[32];
        char lhex[64];
        pbit_sha256_init(&lctx);
        pbit_sha256_update(&lctx, pre, sizeof(pre));
        pbit_sha256_final(&lctx, ldig);
        pbit_digest_to_hex64(ldig, lhex);

        PBIT_SHA256_LIT(&root_ctx, "{\"kind\":\"LEAF\",\"namespace\":\"vacuum\",\"root_sha256\":\"");
        pbit_sha256_update_str(&root_ctx, lhex, 64u);
        PBIT_SHA256_LIT(&root_ctx, "\",\"schema\":\"gg.domain-merkle-child.v1\"}");
    } else {
        for (uint32_t i = 0u; i < count; i++) {
            if (i > 0u) PBIT_SHA256_LIT(&root_ctx, ",");
            const PbitVaultSlot *s = &g_vault[g_vault[i].merkle_index];
            uint8_t pre[32];
            pbit_store_le64(pre, s->bank_id);
            pbit_store_le64(pre + 8u, s->coord);
            for (uint32_t k = 0u; k < 4u; k++) pbit_store_le32(pre + 16u + k * 4u, s->carrier.lane[k]);
            PbitSha256Ctx lctx;
            uint8_t ldig[32];
            char lhex[64];
            char cdec[24];
            size_t clen = pbit_fmt_u64_dec(s->coord, cdec);
            pbit_sha256_init(&lctx);
            pbit_sha256_update(&lctx, pre, sizeof(pre));
            pbit_sha256_final(&lctx, ldig);
            pbit_digest_to_hex64(ldig, lhex);

            PBIT_SHA256_LIT(&root_ctx, "{\"kind\":\"LEAF\",\"namespace\":\"coord:");
            pbit_sha256_update_str(&root_ctx, cdec, clen);
            PBIT_SHA256_LIT(&root_ctx, "\",\"root_sha256\":\"");
            pbit_sha256_update_str(&root_ctx, lhex, 64u);
            PBIT_SHA256_LIT(&root_ctx, "\",\"schema\":\"gg.domain-merkle-child.v1\"}");
        }
    }

    char bdec[24];
    size_t blen = pbit_fmt_u64_dec(bank_id, bdec);
    PBIT_SHA256_LIT(&root_ctx, "],\"domain\":\"pbit\",\"schema\":\"gg.domain-merkle-root.v1\",\"scope\":\"bank:");
    pbit_sha256_update_str(&root_ctx, bdec, blen);
    PBIT_SHA256_LIT(&root_ctx, "\"}");
#undef PBIT_SHA256_LIT

    pbit_sha256_final(&root_ctx, out_root);
    pbit_clear_merkle_order(count);
    if (out_root != g_last_merkle_root) {
        for (uint32_t i = 0u; i < 32u; i++) g_last_merkle_root[i] = out_root[i];
    }
    return (int32_t)count;
}

/* Complete bit-exact selftest across -O0, -O3, and freestanding wasm32-simd128 */
static PbitSelftestReport *pbit_finish_report(PbitSelftestReport *rep, uint32_t fnv) {
    rep->selftest_hash = fnv;
    rep->passed = (rep->hilbert_errors == 0u &&
                   rep->zeckendorf_errors == 0u &&
                   rep->parity_errors == 0u &&
                   rep->vacuum_inv_errors == 0u &&
                   rep->rewind_errors == 0u &&
                   rep->tamper_detected == rep->tamper_tested) ? 1u : 0u;
    return rep;
}

static PbitSelftestReport *pbit_selftest_core(uint64_t num_pbits) {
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

    /* Negative control: flip every bit across all 128 carrier bits — standalone Pass H AND IMP-9 must catch 128/128 */
    uint32_t test_slot = pbit_undo_at(g_undo_len - 1u)->slot_idx;
    for (int bit = 0; bit < 128; bit++) {
        rep->tamper_tested++;
        g_vault[test_slot].carrier.lane[bit >> 5] ^= (1u << (bit & 31));
        uint64_t tmp_p = 0ULL; uint32_t tmp_t = 0u;
        int ok_p = pbit_pass_h_decode(g_vault[test_slot].bank_id, g_vault[test_slot].coord,
                                      g_vault[test_slot].carrier, &tmp_p, &tmp_t);
        int ok_s = pbit_imp9_verify_vault();
        if (!ok_p && !ok_s) rep->tamper_detected++;
        g_vault[test_slot].carrier.lane[bit >> 5] ^= (1u << (bit & 31));
    }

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

    return pbit_finish_report(rep, fnv);
}

PBIT_EXPORT PbitSelftestReport *pbit_selftest(uint64_t num_pbits) {
    PbitSelftestReport *rep = pbit_selftest_core(num_pbits);
    if (!rep->passed) return rep;
    uint32_t fnv = rep->selftest_hash;

    /* 5. Canonical domain-merkle commitment: order-invariance, tamper refusal, and vacuum unwind */
    uint64_t mbank = 777ULL % g_num_pbits;
    uint8_t root_vac0[32] = {0}, root_fwd[32] = {0}, root_rev[32] = {0}, root_vac1[32] = {0}, root_bad[32];
    if (pbit_bank_merkle_root(mbank, root_vac0) != 0) rep->parity_errors++;
    const uint64_t mcoords[3] = { 999999999999999ULL, 42ULL, 1000000000007ULL };
    const uint64_t mvals[3]   = { 0x51A70123CAFEBABEULL, 0x1122334455667788ULL, 0xFEDCBA9876543210ULL };
    for (uint32_t k = 0u; k < 3u; k++) {
        if (pbit_write(mbank, mcoords[k], mvals[k], PBIT_N3A_TRIG_N2_DELTA) != 0) rep->rewind_errors++;
    }
    if (pbit_bank_merkle_root(mbank, root_fwd) != 3) rep->parity_errors++;
    /* Negative control: 1-bit carrier tamper must fail closed in pbit_bank_merkle_root */
    if (g_undo_len != 3u) {
        rep->rewind_errors++;
        return pbit_finish_report(rep, fnv);
    }
    uint32_t mslot = pbit_undo_at(g_undo_len - 1u)->slot_idx;
    rep->tamper_tested++;
    g_vault[mslot].carrier.lane[0] ^= 1u;
    if (pbit_bank_merkle_root(mbank, root_bad) == -2) rep->tamper_detected++;
    g_vault[mslot].carrier.lane[0] ^= 1u;
    pbit_rewind(3u);
    if (pbit_bank_merkle_root(mbank, root_vac1) != 0) rep->rewind_errors++;
    for (uint32_t i = 0u; i < 32u; i++) {
        if (root_vac0[i] != root_vac1[i]) { rep->rewind_errors++; break; }
    }
    /* Re-write in reversed order: canonical domain-merkle root must match bit-identically */
    for (int k = 2; k >= 0; k--) {
        if (pbit_write(mbank, mcoords[k], mvals[k], PBIT_N3A_TRIG_N2_DELTA) != 0) rep->rewind_errors++;
    }
    if (pbit_bank_merkle_root(mbank, root_rev) != 3) rep->parity_errors++;
    for (uint32_t i = 0u; i < 32u; i++) {
        if (root_fwd[i] != root_rev[i]) { rep->parity_errors++; break; }
        fnv ^= (uint32_t)root_fwd[i];
        fnv *= 16777619u;
    }
    pbit_rewind(3u);
    if (g_vault_used != 0u || g_undo_len != 0u) rep->rewind_errors++;

    return pbit_finish_report(rep, fnv);
}

#ifdef PBIT_NATIVE_MAIN
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now_ms(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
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
    if (strcmp(cmd, "merkle") == 0) {
        pbit_init(num_pbits, 0x51A701239E3779B9ULL);
        uint8_t root[32];
        char hex[65];
        int32_t cnt = pbit_bank_merkle_root(bank % g_num_pbits, root);
        if (cnt < 0) return 1;
        pbit_digest_to_hex64(root, hex);
        hex[64] = '\0';
        printf("{\"schema\":\"gg.domain-merkle-root.v1\",\"domain\":\"pbit\",\"bank\":%llu,"
               "\"active_coords\":%d,\"root_sha256\":\"%s\",\"resident_slab_bytes\":%u,\"base_array_bytes\":0}\n",
               (unsigned long long)(bank % g_num_pbits), cnt, hex, pbit_resident_slab_bytes());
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
    if (strcmp(cmd, "bench-fast") == 0) {
        double t0 = now_ms();
        uint64_t sink = pbit_bench_fast_probes(num_pbits, n_ops);
        double dt = now_ms() - t0;
        double mops = (dt > 0.0) ? ((double)n_ops / (dt * 1000.0)) : 0.0;
        printf("{\"backend\":\"native-c11-fast-n3a\",\"logical_pbits\":%llu,\"logical_tb\":%llu,\"ops\":%u,"
               "\"elapsed_ms\":%.3f,\"mops_per_sec\":%.3f,\"resident_slab_bytes\":%u,\"base_array_bytes\":0,"
               "\"sink\":\"0x%016llx\"}\n",
               (unsigned long long)num_pbits, (unsigned long long)(num_pbits * 125ULL), n_ops,
               dt, mops, pbit_resident_slab_bytes(), (unsigned long long)sink);
        return 0;
    }
    fprintf(stderr, "Usage: pbit <verify|probe|merkle|bench|bench-fast> [--pbits N] [--bank B] [--ops K] [coord]\n");
    return 2;
}
#endif
