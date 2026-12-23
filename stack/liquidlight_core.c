/*
 * liquidlight_core.c: universal display-observer optical transport primitive (reference core, revision -00)
 *
 * Strict ISO C11. Zero external dependencies. Zero floating-point operations.
 *   native: cc -O3 -std=c11 -Wall -Wextra -Werror -ffp-contract=off -c native/liquidlight_core.c
 *   wasm32: clang --target=wasm32 -O3 -msimd128 -mbulk-memory -fno-builtin -nostdlib -ffp-contract=off \
 *           -Wall -Wextra -Werror -Wl,--no-entry -Wl,--export-dynamic native/liquidlight_core.c
 *
 * See liquidlight_core.h for the binary layouts and the frame protocol.
 */
#include "liquidlight_core.h"
#include "liquidlight_query.h"

_Static_assert(sizeof(LiquidLightObserver16) == 16, "LiquidLightObserver16 is 16 B");
_Static_assert(sizeof(LiquidLightPlate16) == 16, "LiquidLightPlate16 is 16 B");
_Static_assert(sizeof(LiquidLightCell32) == 32, "LiquidLightCell32 is 32 B");
_Static_assert(sizeof(LiquidLightFrameHeader) == 128, "LiquidLightFrameHeader is 128 B");
_Static_assert(sizeof(LiquidLightOracle160) == 160, "LiquidLightOracle160 is 160 B");
_Static_assert(sizeof(LiquidLightSeal224) == 224, "IMP-9 envelope is 224 B");

/* ── Freestanding helpers ──────────────────────────────────────────────────────────────────────── */

static void ll_zero(void *p, uint64_t n) {
    uint8_t *b = (uint8_t *)p;
    for (uint64_t i = 0; i < n; i++) b[i] = 0u;
}

static void ll_copy(void *dst, const void *src, uint64_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (uint64_t i = 0; i < n; i++) d[i] = s[i];
}

static void ll_move_down(void *dst, const void *src, uint64_t n) { /* dst < src, ranges may overlap */
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (uint64_t i = 0; i < n; i++) d[i] = s[i];
}

#if defined(__wasm__) && !defined(COLONY_CAVITY_SHIM)
/* The compiler may still synthesize these for aggregate copies; keep the module at 0 imports. A cavity that links
 * several stock cores into one module defines COLONY_CAVITY_SHIM and supplies the three once. */
void *memcpy(void *dst, const void *src, size_t n) { ll_copy(dst, src, n); return dst; }
void *memset(void *dst, int c, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    for (size_t i = 0; i < n; i++) d[i] = (uint8_t)c;
    return dst;
}
void *memmove(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    if (d < s) { for (size_t i = 0; i < n; i++) d[i] = s[i]; }
    else { for (size_t i = n; i > 0; i--) d[i - 1] = s[i - 1]; }
    return dst;
}
#endif

static inline uint64_t ll_rotl64(uint64_t x, unsigned r) { return (x << r) | (x >> (64u - r)); }
static inline uint32_t ll_rotr32(uint32_t x, unsigned r) { return (x >> r) | (x << (32u - r)); }

static inline uint64_t ll_splitmix64(uint64_t x) {
    x += UINT64_C(0x9E3779B97F4A7C15);
    x = (x ^ (x >> 30)) * UINT64_C(0xBF58476D1CE4E5B9);
    x = (x ^ (x >> 27)) * UINT64_C(0x94D049BB133111EB);
    return x ^ (x >> 31);
}

static inline uint32_t ll_bitlen32(uint32_t v) { uint32_t n = 0; while (v) { n++; v >>= 1; } return n; }
static inline uint32_t ll_bitlen64(uint64_t v) { uint32_t n = 0; while (v) { n++; v >>= 1; } return n; }

/* floor(v / 2^n) for either sign */
static inline int64_t ll_fshr64(int64_t v, unsigned n) {
    if (v >= 0) return (int64_t)((uint64_t)v >> n);
    return -(int64_t)((((uint64_t)(-v)) + ((UINT64_C(1) << n) - 1u)) >> n);
}

static inline int32_t ll_clamp32(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline int64_t ll_abs64(int64_t v) { return v < 0 ? -v : v; }

static uint64_t ll_isqrt64(uint64_t v) {
    uint64_t r = 0, bit = UINT64_C(1) << 62;
    while (bit > v) bit >>= 2;
    while (bit) {
        if (v >= r + bit) { v -= r + bit; r = (r >> 1) + bit; } else { r >>= 1; }
        bit >>= 2;
    }
    return r;
}

static uint32_t ll_icbrt64(uint64_t v) {
    uint32_t r = 0;
    for (int b = 20; b >= 0; b--) {
        uint64_t t = (uint64_t)r | (UINT64_C(1) << b);
        if (t * t * t <= v) r = (uint32_t)t;
    }
    return r;
}

/* -log2(x / 65536) * 8192 for x in [1, 65536] */
static uint32_t ll_nlog2(uint32_t x) {
    if (x >= 65536u) return 0u;
    if (x == 0u) x = 1u;
    uint32_t bl = 0u;
    for (uint32_t v = x; v; v >>= 1) bl++;
    const uint32_t m = x << (16u - bl);
    const uint32_t i = (m - 32768u) >> 7, f = (m - 32768u) & 127u;
    const uint32_t a = LL_NLOG2[i], b = LL_NLOG2[i + 1u];
    return (16u - bl) * 8192u + a - (((a - b) * f + 64u) >> 7);
}

/* 65536 * 2^(-lam / 8192) */
static uint32_t ll_exp2n(uint32_t lam) {
    const uint32_t oct = lam >> 13, fr = lam & 8191u;
    if (oct >= 17u) return 0u;
    const uint32_t i = fr >> 5, f = fr & 31u;
    const uint32_t a = LL_EXP2F[i], b = LL_EXP2F[i + 1u];
    return (a - (((a - b) * f + 16u) >> 5)) >> oct;
}

static inline void ll_store32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static inline void ll_store64(uint8_t *p, uint64_t v) {
    ll_store32(p, (uint32_t)v); ll_store32(p + 4, (uint32_t)(v >> 32));
}
static inline uint64_t ll_load64(const uint8_t *p) {
    uint64_t v = 0;
    for (int i = 7; i >= 0; i--) v = (v << 8) | p[i];
    return v;
}

/* ── 128-bit modular sums ──────────────────────────────────────────────────────────────────────── */

typedef struct { uint64_t lo, hi; } LlU128;

static inline void ll_u128_add(LlU128 *a, LlU128 b) {
    uint64_t lo = a->lo + b.lo;
    a->hi += b.hi + (lo < a->lo ? 1u : 0u);
    a->lo = lo;
}
static inline void ll_u128_sub(LlU128 *a, LlU128 b) {
    uint64_t lo = a->lo - b.lo;
    a->hi -= b.hi + (a->lo < b.lo ? 1u : 0u);
    a->lo = lo;
}

/* ── SipHash-2-4-128 ───────────────────────────────────────────────────────────────────────────── */

#define LL_SIPROUND(v0, v1, v2, v3) do { \
    v0 += v1; v1 = ll_rotl64(v1, 13); v1 ^= v0; v0 = ll_rotl64(v0, 32); \
    v2 += v3; v3 = ll_rotl64(v3, 16); v3 ^= v2; \
    v0 += v3; v3 = ll_rotl64(v3, 21); v3 ^= v0; \
    v2 += v1; v1 = ll_rotl64(v1, 17); v1 ^= v2; v2 = ll_rotl64(v2, 32); } while (0)

LL_API void ll_siphash24_128(const uint8_t key[16], const uint8_t *msg, uint32_t len, uint8_t out[16]) {
    const uint64_t k0 = ll_load64(key), k1 = ll_load64(key + 8);
    uint64_t v0 = UINT64_C(0x736f6d6570736575) ^ k0;
    uint64_t v1 = UINT64_C(0x646f72616e646f6d) ^ k1 ^ 0xeeu;
    uint64_t v2 = UINT64_C(0x6c7967656e657261) ^ k0;
    uint64_t v3 = UINT64_C(0x7465646279746573) ^ k1;
    const uint32_t blocks = len / 8u;
    for (uint32_t i = 0; i < blocks; i++) {
        const uint64_t m = ll_load64(msg + i * 8u);
        v3 ^= m; LL_SIPROUND(v0, v1, v2, v3); LL_SIPROUND(v0, v1, v2, v3); v0 ^= m;
    }
    uint64_t b = ((uint64_t)(len & 0xffu)) << 56;
    const uint8_t *tail = msg + blocks * 8u;
    for (uint32_t i = 0; i < (len & 7u); i++) b |= (uint64_t)tail[i] << (8u * i);
    v3 ^= b; LL_SIPROUND(v0, v1, v2, v3); LL_SIPROUND(v0, v1, v2, v3); v0 ^= b;
    v2 ^= 0xeeu;
    for (int i = 0; i < 4; i++) LL_SIPROUND(v0, v1, v2, v3);
    ll_store64(out, v0 ^ v1 ^ v2 ^ v3);
    v1 ^= 0xddu;
    for (int i = 0; i < 4; i++) LL_SIPROUND(v0, v1, v2, v3);
    ll_store64(out + 8, v0 ^ v1 ^ v2 ^ v3);
}

/* Position-bound carrier tag T_i = SipHash-2-4-128(K, LE64(i) || lane0..lane3): the 24-byte special case. */
static inline LlU128 ll_tag128(uint64_t k0, uint64_t k1, uint64_t index, const uint32_t *lanes) {
    uint64_t v0 = UINT64_C(0x736f6d6570736575) ^ k0;
    uint64_t v1 = UINT64_C(0x646f72616e646f6d) ^ k1 ^ 0xeeu;
    uint64_t v2 = UINT64_C(0x6c7967656e657261) ^ k0;
    uint64_t v3 = UINT64_C(0x7465646279746573) ^ k1;
    uint64_t m = index;
    v3 ^= m; LL_SIPROUND(v0, v1, v2, v3); LL_SIPROUND(v0, v1, v2, v3); v0 ^= m;
    m = (uint64_t)lanes[0] | ((uint64_t)lanes[1] << 32);
    v3 ^= m; LL_SIPROUND(v0, v1, v2, v3); LL_SIPROUND(v0, v1, v2, v3); v0 ^= m;
    m = (uint64_t)lanes[2] | ((uint64_t)lanes[3] << 32);
    v3 ^= m; LL_SIPROUND(v0, v1, v2, v3); LL_SIPROUND(v0, v1, v2, v3); v0 ^= m;
    m = (uint64_t)24u << 56;
    v3 ^= m; LL_SIPROUND(v0, v1, v2, v3); LL_SIPROUND(v0, v1, v2, v3); v0 ^= m;
    v2 ^= 0xeeu;
    for (int i = 0; i < 4; i++) LL_SIPROUND(v0, v1, v2, v3);
    LlU128 t;
    t.lo = v0 ^ v1 ^ v2 ^ v3;
    v1 ^= 0xddu;
    for (int i = 0; i < 4; i++) LL_SIPROUND(v0, v1, v2, v3);
    t.hi = v0 ^ v1 ^ v2 ^ v3;
    return t;
}

/* ── SHA-256 and the 16-shard Merkle root ──────────────────────────────────────────────────────── */

static const uint32_t LL_SHA_K[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

static void ll_sha256_block(uint32_t st[8], const uint8_t blk[64]) {
    uint32_t w[64];
    for (int i = 0; i < 16; i++) {
        w[i] = ((uint32_t)blk[4 * i] << 24) | ((uint32_t)blk[4 * i + 1] << 16)
             | ((uint32_t)blk[4 * i + 2] << 8) | (uint32_t)blk[4 * i + 3];
    }
    for (int i = 16; i < 64; i++) {
        const uint32_t s0 = ll_rotr32(w[i - 15], 7) ^ ll_rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        const uint32_t s1 = ll_rotr32(w[i - 2], 17) ^ ll_rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = st[0], b = st[1], c = st[2], d = st[3], e = st[4], f = st[5], g = st[6], h = st[7];
    for (int i = 0; i < 64; i++) {
        const uint32_t S1 = ll_rotr32(e, 6) ^ ll_rotr32(e, 11) ^ ll_rotr32(e, 25);
        const uint32_t ch = (e & f) ^ ((~e) & g);
        const uint32_t t1 = h + S1 + ch + LL_SHA_K[i] + w[i];
        const uint32_t S0 = ll_rotr32(a, 2) ^ ll_rotr32(a, 13) ^ ll_rotr32(a, 22);
        const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        const uint32_t t2 = S0 + maj;
        h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    st[0] += a; st[1] += b; st[2] += c; st[3] += d; st[4] += e; st[5] += f; st[6] += g; st[7] += h;
}

LL_API void ll_sha256(const uint8_t *msg, uint32_t len, uint8_t out[32]) {
    uint32_t st[8] = { 0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
                       0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u };
    uint32_t off = 0;
    while (off + 64u <= len) { ll_sha256_block(st, msg + off); off += 64u; }
    uint8_t blk[64];
    const uint32_t rem = len - off;
    for (uint32_t i = 0; i < 64u; i++) blk[i] = i < rem ? msg[off + i] : 0u;
    blk[rem] = 0x80u;
    if (rem >= 56u) { ll_sha256_block(st, blk); for (uint32_t i = 0; i < 64u; i++) blk[i] = 0u; }
    const uint64_t bits = (uint64_t)len * 8u;
    for (int i = 0; i < 8; i++) blk[63 - i] = (uint8_t)(bits >> (8 * i));
    ll_sha256_block(st, blk);
    for (int i = 0; i < 8; i++) {
        out[4 * i] = (uint8_t)(st[i] >> 24); out[4 * i + 1] = (uint8_t)(st[i] >> 16);
        out[4 * i + 2] = (uint8_t)(st[i] >> 8); out[4 * i + 3] = (uint8_t)st[i];
    }
}

/* 16 leaves of ceil(len / 16) bytes each, pairwise SHA-256 to one root (same shape as ss_hwm_merkle16_sha256). */
LL_API void ll_merkle16_sha256(const uint8_t *msg, uint32_t len, uint8_t out[32]) {
    uint8_t lv[16][32];
    const uint32_t chunk = (len + 15u) / 16u;
    for (uint32_t i = 0; i < 16u; i++) {
        const uint32_t off = i * chunk;
        const uint32_t take = off < len ? (off + chunk <= len ? chunk : len - off) : 0u;
        ll_sha256(msg + (take ? off : 0u), take, lv[i]);
    }
    for (uint32_t n = 16u; n > 1u; n /= 2u) {
        for (uint32_t i = 0; i < n / 2u; i++) {
            uint8_t pair[64];
            ll_copy(pair, lv[2u * i], 32u);
            ll_copy(pair + 32, lv[2u * i + 1u], 32u);
            ll_sha256(pair, 64u, lv[i]);
        }
    }
    ll_copy(out, lv[0], 32u);
}

/* ── CRC-17 algebraic parity ───────────────────────────────────────────────────────────────────── */

static inline uint32_t ll_crc_byte(uint32_t r, uint32_t byte) {
    return ((r << 8) & 0x1FFFFu) ^ LL_CRC17_TAB[((r >> 9) ^ byte) & 0xFFu];
}

/* Reference (bit-serial) form over the data bits of an n-lane record: every mantissa bit below the CRC field,
 * most significant data bit first. The table forms below are checked against this one by the test suite. */
LL_API uint32_t ll_crc17(const uint32_t *lanes, uint32_t n_lanes) {
    uint32_t r = 0;
    const int nbits = (int)(23u * (n_lanes - 1u) + 6u);
    for (int bit = nbits - 1; bit >= 0; bit--) {
        const uint32_t lane = (uint32_t)bit / 23u;
        const uint32_t pos = (uint32_t)bit % 23u;
        const uint32_t d = (lanes[lane] >> pos) & 1u;
        const uint32_t top = ((r >> 16) & 1u) ^ d;
        r = (r << 1) & 0x1FFFFu;
        if (top) r ^= LL_CRC17_POLY;
    }
    return r;
}

static inline uint32_t ll_crc17_c16(uint64_t plo, uint32_t phi9, uint32_t trit) {
    uint32_t r = 0;
    r = ll_crc_byte(r, (phi9 >> 8) | (trit << 1));
    r = ll_crc_byte(r, phi9 & 0xFFu);
    for (int i = 7; i >= 0; i--) r = ll_crc_byte(r, (uint32_t)(plo >> (8 * i)) & 0xFFu);
    return r;
}

static inline uint32_t ll_crc17_c32(const uint32_t *l) {
    const uint64_t m0 = l[0] & LL_MANT_MASK, m1 = l[1] & LL_MANT_MASK, m2 = l[2] & LL_MANT_MASK;
    const uint64_t m3 = l[3] & LL_MANT_MASK, m4 = l[4] & LL_MANT_MASK, m5 = l[5] & LL_MANT_MASK;
    const uint64_t m6 = l[6] & LL_MANT_MASK, m7 = l[7] & 0x3Fu;
    const uint64_t w0 = m0 | (m1 << 23) | ((m2 & 0x3FFFFu) << 46);
    const uint64_t w1 = (m2 >> 18) | (m3 << 5) | (m4 << 28) | ((m5 & 0x1FFFu) << 51);
    const uint64_t w2 = (m5 >> 13) | (m6 << 10) | (m7 << 33);
    uint32_t r = 0;
    for (int i = 4; i >= 0; i--) r = ll_crc_byte(r, (uint32_t)(w2 >> (8 * i)) & 0xFFu);
    for (int i = 7; i >= 0; i--) r = ll_crc_byte(r, (uint32_t)(w1 >> (8 * i)) & 0xFFu);
    for (int i = 7; i >= 0; i--) r = ll_crc_byte(r, (uint32_t)(w0 >> (8 * i)) & 0xFFu);
    return r;
}

/* ── 16 B carrier codec (observer, plate texel, seal header) ───────────────────────────────────── */

static inline void ll_c16_pack(uint32_t out[4], uint64_t plo, uint32_t phi9, uint32_t trit) {
    out[0] = LL_VACUUM_WORD | (uint32_t)(plo & LL_MANT_MASK);
    out[1] = LL_VACUUM_WORD | (uint32_t)((plo >> 23) & LL_MANT_MASK);
    out[2] = LL_VACUUM_WORD | (uint32_t)((plo >> 46) & 0x3FFFFu) | ((phi9 & 0x1Fu) << 18);
    out[3] = LL_VACUUM_WORD | ((phi9 >> 5) & 0xFu) | ((trit & 3u) << 4) | (ll_crc17_c16(plo, phi9 & 0x1FFu, trit & 3u) << 6);
}

static inline void ll_c16_fields(const uint32_t l[4], uint64_t *plo, uint32_t *phi9, uint32_t *trit) {
    const uint64_t m0 = l[0] & LL_MANT_MASK, m1 = l[1] & LL_MANT_MASK, m2 = l[2] & LL_MANT_MASK;
    *plo = m0 | (m1 << 23) | ((m2 & 0x3FFFFu) << 46);
    *phi9 = (uint32_t)(m2 >> 18) | ((l[3] & 0xFu) << 5);
    *trit = (l[3] >> 4) & 3u;
}

/* 1 when the record is a codeword: normal shell on every lane and matching CRC-17. */
LL_API int32_t ll_carrier16_check(const uint32_t *l) {
    uint32_t bad = 0;
    for (int i = 0; i < 4; i++) bad |= (l[i] & ~LL_MANT_MASK) ^ LL_VACUUM_WORD;
    uint64_t plo; uint32_t phi9, trit;
    ll_c16_fields(l, &plo, &phi9, &trit);
    bad |= ((l[3] >> 6) & 0x1FFFFu) ^ ll_crc17_c16(plo, phi9, trit);
    return bad == 0u ? 1 : 0;
}

/* ── 32 B cell codec ───────────────────────────────────────────────────────────────────────────── */

typedef struct {
    uint32_t regime;    /* LL_CELL_*                              */
    uint32_t alpha;     /* 0..255                                 */
    uint32_t amp;       /* 0..127                                 */
    uint32_t tau[3];    /* 0..255                                 */
    uint32_t eta, sigma;/* 0..255                                 */
    uint32_t lens;      /* 0..15                                  */
    uint32_t cc;        /* count class 0..7                       */
    int32_t  nu, nv;    /* -127..127                              */
    uint32_t var;       /* 0..127                                 */
    uint32_t le[3];     /* 0..31                                  */
    int32_t  q[6];      /* -127..127                              */
    uint32_t epoch;     /* 0..8191                                */
} LlCellFields;

static void ll_cell_pack(uint32_t l[8], const LlCellFields *f) {
    const uint32_t ep = f->epoch & 0x1FFFu;
    l[0] = LL_VACUUM_WORD | (f->alpha & 255u) | ((f->tau[0] & 255u) << 8) | ((f->amp & 127u) << 16);
    l[1] = LL_VACUUM_WORD | (f->tau[1] & 255u) | ((f->tau[2] & 255u) << 8) | ((f->var & 127u) << 16);
    l[2] = LL_VACUUM_WORD | (f->eta & 255u) | ((f->sigma & 255u) << 8) | ((f->lens & 15u) << 16) | ((f->cc & 7u) << 20);
    l[3] = LL_VACUUM_WORD | ((uint32_t)f->nu & 255u) | (((uint32_t)f->nv & 255u) << 8) | ((f->le[0] & 31u) << 16) | ((ep & 3u) << 21);
    l[4] = LL_VACUUM_WORD | ((uint32_t)f->q[0] & 255u) | (((uint32_t)f->q[1] & 255u) << 8) | ((f->le[1] & 31u) << 16) | (((ep >> 2) & 3u) << 21);
    l[5] = LL_VACUUM_WORD | ((uint32_t)f->q[2] & 255u) | (((uint32_t)f->q[3] & 255u) << 8) | ((f->le[2] & 31u) << 16) | (((ep >> 4) & 3u) << 21);
    l[6] = LL_VACUUM_WORD | ((uint32_t)f->q[4] & 255u) | (((uint32_t)f->q[5] & 255u) << 8) | (((ep >> 6) & 127u) << 16);
    l[7] = LL_VACUUM_WORD | ((f->regime & 3u) << 4);
    l[7] |= ll_crc17_c32(l) << 6;
}

static void ll_cell_unpack(const uint32_t l[8], LlCellFields *f) {
    f->alpha = l[0] & 255u; f->tau[0] = (l[0] >> 8) & 255u; f->amp = (l[0] >> 16) & 127u;
    f->tau[1] = l[1] & 255u; f->tau[2] = (l[1] >> 8) & 255u; f->var = (l[1] >> 16) & 127u;
    f->eta = l[2] & 255u; f->sigma = (l[2] >> 8) & 255u; f->lens = (l[2] >> 16) & 15u; f->cc = (l[2] >> 20) & 7u;
    f->nu = llq_sext8(l[3]); f->nv = llq_sext8(l[3] >> 8); f->le[0] = (l[3] >> 16) & 31u;
    f->q[0] = llq_sext8(l[4]); f->q[1] = llq_sext8(l[4] >> 8); f->le[1] = (l[4] >> 16) & 31u;
    f->q[2] = llq_sext8(l[5]); f->q[3] = llq_sext8(l[5] >> 8); f->le[2] = (l[5] >> 16) & 31u;
    f->q[4] = llq_sext8(l[6]); f->q[5] = llq_sext8(l[6] >> 8);
    f->epoch = ((l[3] >> 21) & 3u) | (((l[4] >> 21) & 3u) << 2) | (((l[5] >> 21) & 3u) << 4) | (((l[6] >> 16) & 127u) << 6);
    f->regime = (l[7] >> 4) & 3u;
}

LL_API int32_t ll_cell32_check(const uint32_t *l) {
    uint32_t bad = 0;
    for (int i = 0; i < 8; i++) bad |= (l[i] & ~LL_MANT_MASK) ^ LL_VACUUM_WORD;
    bad |= l[7] & 0xFu; /* reserved field is zero */
    bad |= ((l[7] >> 6) & 0x1FFFFu) ^ ll_crc17_c32(l);
    return bad == 0u ? 1 : 0;
}

/* ── Skilling 3D Hilbert transform, b bits per axis ────────────────────────────────────────────── */

LL_API uint64_t ll_hilbert3_encode(uint32_t x, uint32_t y, uint32_t z, uint32_t bits) {
    if (bits == 0u) return 0u;
    const uint32_t mask = bits >= 32u ? 0xFFFFFFFFu : ((1u << bits) - 1u);
    uint32_t X[3] = { x & mask, y & mask, z & mask };
    const uint32_t M = 1u << (bits - 1u);
    for (uint32_t Q = M; Q > 1u; Q >>= 1) {
        const uint32_t P = Q - 1u;
        for (int i = 0; i < 3; i++) {
            if (X[i] & Q) { X[0] ^= P; }
            else { const uint32_t t = (X[0] ^ X[i]) & P; X[0] ^= t; X[i] ^= t; }
        }
    }
    for (int i = 1; i < 3; i++) X[i] ^= X[i - 1];
    uint32_t t = 0u;
    for (uint32_t Q = M; Q > 1u; Q >>= 1) { if (X[2] & Q) t ^= (Q - 1u); }
    for (int i = 0; i < 3; i++) X[i] ^= t;
    uint64_t key = 0u;
    for (int b = (int)bits - 1; b >= 0; b--) {
        key = (key << 3) | ((uint64_t)((X[0] >> b) & 1u) << 2) | ((uint64_t)((X[1] >> b) & 1u) << 1)
            | (uint64_t)((X[2] >> b) & 1u);
    }
    return key;
}

LL_API void ll_hilbert3_decode(uint64_t key, uint32_t bits, uint32_t *x, uint32_t *y, uint32_t *z) {
    uint32_t X[3] = { 0u, 0u, 0u };
    if (bits == 0u) { *x = 0u; *y = 0u; *z = 0u; return; }
    for (int b = (int)bits - 1; b >= 0; b--) {
        const uint32_t tri = (uint32_t)((key >> (b * 3)) & 7u);
        X[0] = (X[0] << 1) | ((tri >> 2) & 1u);
        X[1] = (X[1] << 1) | ((tri >> 1) & 1u);
        X[2] = (X[2] << 1) | (tri & 1u);
    }
    const uint32_t N = 1u << bits;
    uint32_t t = X[2] >> 1;
    for (int i = 2; i > 0; i--) X[i] ^= X[i - 1];
    X[0] ^= t;
    for (uint32_t Q = 2u; Q != N; Q <<= 1) {
        const uint32_t P = Q - 1u;
        for (int i = 2; i >= 0; i--) {
            if (X[i] & Q) { X[0] ^= P; }
            else { const uint32_t s = (X[0] ^ X[i]) & P; X[0] ^= s; X[i] ^= s; }
        }
    }
    *x = X[0]; *y = X[1]; *z = X[2];
}

/* ── State ─────────────────────────────────────────────────────────────────────────────────────── */

#define LL_MAX_LEVELS      13u
#define LL_EVENT_CAP       LL_EVENT_LOG_CAPACITY
#define LL_XB_CARRIERS     4096u   /* carriers per XOR block (64 KiB)                 */
#define LL_RING_MAX_FRAMES 1024u
#define LL_SLAB_OBS        0u
#define LL_SLAB_CELL       1u
#define LL_SLAB_PLATE      2u

/* wake causes (one byte per observer during a frame) */
#define LL_C_CELL     0x01u /* a cell of the observer's own column changed inside its support     */
#define LL_C_DEP      0x02u /* the recorded dependency cell changed                               */
#define LL_C_PSMOOTH  0x04u /* the directly read plate texel changed, smooth class               */
#define LL_C_PSHOCK   0x08u /* a read plate texel changed, shock class or through refraction      */
#define LL_C_STALE    0x10u /* never observed, or revealed by the visible rectangle               */
#define LL_C_SETTLE   0x20u /* leaving PHASE_TRACK: one exact query before sleep                  */

/* column flags (one byte per fine column during a frame) */
#define LL_COL_SCAN     0x01u
#define LL_COL_PLATECHK 0x02u
#define LL_COL_DEPCHK   0x04u
#define LL_COL_REFR     0x80u /* persistent: the column holds refractive matter                  */

#define LL_ES_BONDED    0u
#define LL_ES_BALLISTIC 1u
#define LL_ES_LANDED    2u
#define LL_EF_RIPPLE    0x01u
#define LL_EF_FRACTURED 0x02u

typedef struct {
    int32_t  pos[3];   /* world X, Y (up), Z (away), Q8 device pixels                              */
    int32_t  vel[3];   /* Q8 per tick; while landed: (0, floor penetration, 0)                    */
    int32_t  rest[3];  /* dormant register: impact velocity (landed) or base position (ripple)    */
    uint32_t tilt;     /* orientation phase on Z_M: angle between facet normal and viewer axis    */
    uint32_t azim;     /* orientation phase on Z_M: azimuth of the normal in the screen plane     */
    uint32_t omega;    /* tilt step per tick                                                      */
    uint32_t t_event;  /* tick of the landing step                                                */
    uint16_t radius_q4;
    uint8_t  kind;
    uint8_t  material;
    uint8_t  state;
    uint8_t  flags;
    uint16_t pad;
    uint32_t pad2;
} LlEntity;
_Static_assert(sizeof(LlEntity) == 64, "LlEntity is 64 B");

/* Exact additive accumulators of one fine cell: an abelian group under wrapping 32-bit addition. */
typedef struct {
    int32_t  n;        /* deposited pieces                                                        */
    uint32_t area;     /* covered device pixels * 256, coverage-weighted                          */
    int32_t  mx, my;   /* first moments of coverage in cell pixel coordinates                     */
    int32_t  nu, nv;   /* area-weighted normal, lateral components                                */
    uint32_t nw;       /* area-weighted normal, viewer-facing component                           */
    uint32_t tau[3];
    uint32_t eta, sigma, var, lens;
    uint32_t le[3];
    uint32_t amp;
    int32_t  q[6];     /* conic coefficients (meaningful while n == 1)                            */
    uint32_t lam[3];   /* independent-cover log transmittance: sum of -log2(1 - f (1 - t)), 8192 per octave */
    uint32_t kap;      /* independent-cover log clearance: sum of -log2(1 - f)                    */
} LlAcc;
_Static_assert(sizeof(LlAcc) == 112, "LlAcc is 112 B");

typedef struct { uint32_t tl[3]; uint32_t flux; } LlPlateAcc;

typedef struct {
    uint32_t tick;
    uint32_t kind;     /* 1 ripple toggle, 2 fracture, 3 launch, 4 add, 5 cell deposit, 6 scene   */
    int32_t  a[8];
} LlEvent;

typedef struct {
    uint32_t bytes;    /* this frame record, header included                                      */
    uint32_t entries;
    uint32_t ticks;
    uint32_t ev_mark;  /* event-log length when the previous frame ended                          */
    uint64_t tick_before;
    LiquidLightFrameHeader prev_hdr;
    LiquidLightSeal224 prev_seal;
} LlRingFrame;

typedef struct {
    int32_t cam_c, cam_s;      /* cosine and sine of the camera pitch, Q14                        */
    int32_t v0_q8;             /* screen row of the world origin                                  */
    int32_t w_min_q8;          /* depth of the near face of slab 0                                */
    int32_t slab_thick_q8;
    int32_t light_kx, light_kz;/* reference-surface shadow offset per unit height, Q14            */
    int32_t drop_ax[2][2];     /* droplet shadow conjugate axes per unit radius, Q14              */
    int32_t gravity_q8;
    int32_t ripple_amp_q8;
    int32_t glass_x, glass_z, glass_r, glass_h; /* Q8                                             */
    uint64_t seed;
    uint32_t n_shards, n_drops, n_ripple, glass_px;
} LlScene;

typedef struct { uint32_t start, len; } LlFreeInterval;

typedef struct {
    int ready;
    LlConfig cfg;
    uint32_t W, H, cs, bc, U, V, Lu, Lp, T, n_cells, n_fine, n_tiles;
    uint32_t lvl_u[LL_MAX_LEVELS], lvl_v[LL_MAX_LEVELS], lvl_s[LL_MAX_LEVELS], lvl_off[LL_MAX_LEVELS];

    uint32_t *obs;
    uint8_t  *cause;
    uint32_t *active, *prev_active;
    uint32_t n_active, n_prev;
    uint32_t *cells;
    uint64_t *cell_key;
    uint8_t  *cell_flag;
    uint32_t *cell_queue;
    uint32_t n_queue;
    LlAcc    *acc;
    uint32_t *plate;
    LlPlateAcc *pacc;
    uint8_t  *plate_flag;
    uint32_t *plate_queue;
    uint32_t n_pqueue;
    uint8_t  *tile_stamp;
    uint32_t *tile_list;
    uint32_t n_tile_list;
    uint8_t  *col_flag;
    uint8_t  *col_stale;
    uint32_t *col_scan;
    uint32_t n_scan;
    uint8_t  dep_dirty[512];
    uint32_t sector_dirty;
    uint32_t *hil4;
    LlEntity *ent;
    uint32_t n_ent;
    uint8_t  *fb;

    /* N2 ring and XOR blocks */
    uint8_t  *ring;
    uint64_t ring_cap, ring_lo, ring_hi, ring_cur;
    uint64_t ring_off[LL_RING_MAX_FRAMES];
    uint32_t ring_head, ring_frames;
    int      cur_open, cur_direct;
    LlRingFrame cur_frame;
    uint32_t ev_mark_prev;   /* event-log length when the previous frame ended */
    uint8_t  *xb_pool;
    uint32_t xb_total, xb_in_use;
    uint32_t *xb_tab[3];
    uint32_t xb_tab_n[3];
    LlFreeInterval *fl;
    uint32_t fl_n, fl_cap;

    /* seal */
    uint64_t key_obs[2], key_cell[2], key_plate[2];
    uint8_t  key_hdr[16], key_frame[16];
    LlU128   sum_obs, sum_cell, sum_plate;
    LiquidLightSeal224 seal;
    LiquidLightFrameHeader hdr;
    LiquidLightSeal224 anchor_seal;
    LiquidLightFrameHeader anchor_hdr;
    uint64_t anchor_tick;

    /* world */
    LlScene  sc;
    LlMaterial mat[16];
    uint64_t world_tick;
    uint32_t ripple_on, ripple_phase;
    LlEvent  ev[LL_EVENT_CAP];
    uint32_t n_ev;
    uint32_t frame_ticks;

    LlQueryFrame qf;
    LlStats  st;
    uint32_t vis[4];
    int      vis_changed;
    int      in_frame;
    uint32_t nc_suppress_wake, nc_leak_block, nc_skip_fold;
    uint32_t audit[4];
    uint32_t prect[4];
    uint32_t etag;             /* 1 + (frame epoch mod 7): the tag written by this frame's commits */
    /* settled lattice (LL_CFG_SETTLED): the rows this instance holds, the count that goes with each, its part of the seal
     * and whether it has changed since */
    uint32_t settled, lane, lanes, stl, rows;
    uint32_t *row_count, (*row_sum)[4], (*row_span)[2]; uint8_t *row_stale, *row_set; int64_t sealed_epoch;
} LlState;

static LlState G;

/* ── Lattice shape and arena layout ────────────────────────────────────────────────────────────── */

typedef struct {
    uint32_t W, H, cs, U, V, Lu, Lp, T, n_cells, n_fine, n_tiles, max_ent;
    uint32_t lvl_u[LL_MAX_LEVELS], lvl_v[LL_MAX_LEVELS], lvl_s[LL_MAX_LEVELS], lvl_off[LL_MAX_LEVELS];
    uint32_t xb_n[3], xb_total, fl_cap;
    uint64_t ring_cap;
    uint64_t o_obs, o_cause, o_active_a, o_active_b, o_cells, o_cell_key, o_cell_flag, o_cell_queue, o_acc;
    uint64_t o_kx, o_ky, o_count, o_sum, o_span, o_stale, o_set;   /* settled lattice: the powers of its seal, and what is kept of a row */
    uint64_t o_plate, o_pacc, o_plate_flag, o_plate_queue, o_tile_stamp, o_tile_list;
    uint64_t o_col_flag, o_col_stale, o_col_scan, o_hil4, o_ent, o_ring, o_xb_pool, o_xb_tab[3], o_fl, o_fb;
    uint64_t total;
} LlLayout;

/* a module whose surfaces are all settled is built with LL_SETTLED_ONLY: the lattice of cells, its plate, its ring and its
 * scenes are then never reached, and the linker leaves them out. */
#if defined(LL_SETTLED_ONLY)
#define LL_IS_SETTLED 1u
#define LL_IS_SETTLED_CFG(c) 1
#else
#define LL_IS_SETTLED G.settled
#define LL_IS_SETTLED_CFG(c) ((c)->flags & LL_CFG_SETTLED)
#endif

static uint64_t ll_bump(uint64_t *cursor, uint64_t bytes) {
    const uint64_t at = (*cursor + 15u) & ~UINT64_C(15);
    *cursor = at + bytes;
    return at;
}

/* Rows of a surface of h rows that lane `lane` of `lanes` holds, in stripes of 1 << stl rows dealt in turn. */
static uint32_t ll_stripe_rows(uint32_t h, uint32_t lane, uint32_t lanes, uint32_t stl) {
    uint32_t n = 0u;
    for (uint32_t s = lane; (s << stl) < h; s += lanes) {
        const uint32_t left = h - (s << stl);
        n += left < (1u << stl) ? left : (1u << stl);
    }
    return n;
}

static int ll_layout(const LlConfig *cfg, LlLayout *L) {
    if (!cfg || cfg->width == 0u || cfg->height == 0u || cfg->width > 32768u || cfg->height > 32768u) return 0;
#if defined(LL_SETTLED_ONLY)
    if (!(cfg->flags & LL_CFG_SETTLED)) return 0;
#endif
    if (LL_IS_SETTLED_CFG(cfg)) {
        const uint32_t lane = cfg->reserved & 255u, lanes = (cfg->reserved >> 8) & 255u ? (cfg->reserved >> 8) & 255u : 1u;
        const uint32_t stl = (cfg->reserved >> 16) & 15u ? (cfg->reserved >> 16) & 15u : 5u;
        if (lane >= lanes) return 0;
        ll_zero(L, sizeof *L);
        L->W = cfg->width; L->H = cfg->height; L->cs = 4u; L->Lu = 4u; L->Lp = 7u;
        const uint64_t rows = ll_stripe_rows(L->H, lane, lanes, stl), local = (uint64_t)L->W * rows;
        uint64_t at = 0u;
        L->o_obs = ll_bump(&at, local * 4u);
        L->o_fb = cfg->flags & LL_CFG_BYTES ? L->o_obs : (cfg->flags & LL_CFG_FRAMEBUFFER) ? ll_bump(&at, local * 4u) : 0u;
        L->o_kx = ll_bump(&at, (uint64_t)L->W * 64u);
        L->o_ky = ll_bump(&at, (uint64_t)L->H * 16u);
        L->o_count = ll_bump(&at, rows * 4u); L->o_sum = ll_bump(&at, rows * 16u); L->o_span = ll_bump(&at, rows * 8u); L->o_stale = ll_bump(&at, rows); L->o_set = ll_bump(&at, rows);
        L->total = (at + 15u) & ~UINT64_C(15);
        return 1;
    }
    L->W = cfg->width; L->H = cfg->height;
    L->cs = cfg->cell_shift ? cfg->cell_shift : 4u;
    if (L->cs < 3u || L->cs > 5u) return 0;
    L->Lp = cfg->plate_bits ? cfg->plate_bits : 10u;
    if (L->Lp < 7u || L->Lp > 11u) return 0;
    L->U = ((L->W - 1u) >> L->cs) + 1u;
    L->V = ((L->H - 1u) >> L->cs) + 1u;
    uint32_t lu = 4u;
    while (lu < LL_MAX_LEVELS - 1u && (1u << lu) < (L->U > L->V ? L->U : L->V)) lu++;
    if ((1u << lu) < (L->U > L->V ? L->U : L->V)) return 0;
    L->Lu = lu;
    uint32_t off = 0u;
    for (uint32_t l = 0; l <= lu; l++) {
        L->lvl_u[l] = ((L->U - 1u) >> (lu - l)) + 1u;
        L->lvl_v[l] = ((L->V - 1u) >> (lu - l)) + 1u;
        L->lvl_s[l] = l >= 3u ? LL_SLABS : (1u << l);
        L->lvl_off[l] = off;
        off += L->lvl_u[l] * L->lvl_v[l] * L->lvl_s[l];
    }
    L->n_cells = off;
    L->n_fine = L->U * L->V * LL_SLABS;
    L->T = 1u << (2u * L->Lp);
    L->n_tiles = 1u << (2u * (L->Lp - 4u));
    L->max_ent = cfg->max_entities ? cfg->max_entities : 1024u;
    L->ring_cap = cfg->ring_bytes ? cfg->ring_bytes : (UINT64_C(32) << 20);
    const uint64_t px = (uint64_t)L->W * L->H;
    L->xb_n[0] = (uint32_t)((px + LL_XB_CARRIERS - 1u) / LL_XB_CARRIERS);
    L->xb_n[1] = (L->n_cells * 2u + LL_XB_CARRIERS - 1u) / LL_XB_CARRIERS;
    L->xb_n[2] = (L->T + LL_XB_CARRIERS - 1u) / LL_XB_CARRIERS;
    L->xb_total = L->xb_n[0] + L->xb_n[1] + L->xb_n[2];
    L->fl_cap = L->xb_total / 2u + 2u;
    uint64_t c = 0u;
    L->o_obs = ll_bump(&c, px * 16u);
    L->o_cause = ll_bump(&c, px);
    L->o_active_a = ll_bump(&c, px * 4u);
    L->o_active_b = ll_bump(&c, px * 4u);
    L->o_cells = ll_bump(&c, (uint64_t)L->n_cells * 32u);
    L->o_cell_key = ll_bump(&c, (uint64_t)L->n_cells * 8u);
    L->o_cell_flag = ll_bump(&c, L->n_cells);
    L->o_cell_queue = ll_bump(&c, (uint64_t)L->n_cells * 4u);
    L->o_acc = ll_bump(&c, (uint64_t)L->n_fine * sizeof(LlAcc));
    L->o_plate = ll_bump(&c, (uint64_t)L->T * 16u);
    L->o_pacc = ll_bump(&c, (uint64_t)L->T * sizeof(LlPlateAcc));
    L->o_plate_flag = ll_bump(&c, L->T);
    L->o_plate_queue = ll_bump(&c, (uint64_t)L->T * 4u);
    L->o_tile_stamp = ll_bump(&c, L->n_tiles);
    L->o_tile_list = ll_bump(&c, (uint64_t)L->n_tiles * 4u);
    L->o_col_flag = ll_bump(&c, (uint64_t)L->U * L->V);
    L->o_col_stale = ll_bump(&c, (uint64_t)L->U * L->V);
    L->o_col_scan = ll_bump(&c, (uint64_t)L->U * L->V * 4u);
    L->o_hil4 = ll_bump(&c, 2048u * 4u);
    L->o_ent = ll_bump(&c, (uint64_t)L->max_ent * sizeof(LlEntity));
    L->o_ring = ll_bump(&c, L->ring_cap);
    for (int s = 0; s < 3; s++) L->o_xb_tab[s] = ll_bump(&c, (uint64_t)L->xb_n[s] * 4u);
    L->o_fl = ll_bump(&c, (uint64_t)L->fl_cap * sizeof(LlFreeInterval));
    L->o_fb = (cfg->flags & LL_CFG_FRAMEBUFFER) ? ll_bump(&c, px * 4u) : 0u;
    L->o_xb_pool = ll_bump(&c, (uint64_t)L->xb_total * (LL_XB_CARRIERS * 16u));
    L->total = (c + 15u) & ~UINT64_C(15);
    return 1;
}

LL_API uint64_t ll_arena_bytes(const LlConfig *cfg) {
    LlLayout L;
    return ll_layout(cfg, &L) ? L.total : 0u;
}

static inline uint32_t ll_cell_index(uint32_t level, uint32_t u, uint32_t v, uint32_t s) {
    if (level == G.Lu) return G.lvl_off[level] + (((v * G.lvl_u[level] + u) << 3) | s);
    return G.lvl_off[level] + (s * G.lvl_v[level] + v) * G.lvl_u[level] + u;
}

/* ── IMP-9 seal: subkeys, envelope, verification ───────────────────────────────────────────────── */

static void ll_subkey(const uint64_t master[2], uint64_t label, uint8_t out[16]) {
    uint8_t key[16], msg[16];
    ll_store64(key, master[0]); ll_store64(key + 8, master[1]);
    ll_store64(msg, label); ll_store64(msg + 8, UINT64_C(0x3030514C4C)); /* "LLQ00" */
    ll_siphash24_128(key, msg, 16u, out);
}

static void ll_seal_header_carriers(uint32_t out[16], LlU128 total, uint64_t nbytes, uint64_t epoch) {
    uint8_t msg[40], tag[16];
    ll_store64(msg, total.lo); ll_store64(msg + 8, total.hi);
    ll_store64(msg + 16, nbytes); ll_store64(msg + 24, epoch);
    ll_store64(msg + 32, UINT64_C(0x30514C4C)); /* "LLQ0" */
    ll_siphash24_128(G.key_hdr, msg, 40u, tag);
    ll_c16_pack(out + 0, nbytes, 0x4Cu, 2u);
    ll_c16_pack(out + 4, epoch, 0x4Cu, 2u);
    ll_c16_pack(out + 8, ll_load64(tag), 0x51u, 2u);
    ll_c16_pack(out + 12, ll_load64(tag + 8), 0x30u, 2u);
}

static LlU128 ll_total_sum(void) {
    LlU128 t = G.sum_obs;
    ll_u128_add(&t, G.sum_cell);
    ll_u128_add(&t, G.sum_plate);
    return t;
}

/* Local row of a settled lattice to row of the surface. */
static inline uint32_t ll_surface_row(uint32_t local) {
    if (G.lanes <= 1u) return local;
    return ((((local >> G.stl) * G.lanes) + G.lane) << G.stl) | (local & ((1u << G.stl) - 1u));
}

static uint64_t ll_sealed_bytes(void) {
    if (LL_IS_SETTLED) return (uint64_t)G.W * G.rows * 16u;
    return (uint64_t)G.W * G.H * 16u + (uint64_t)G.n_cells * 32u + (uint64_t)G.T * 16u;
}

static void ll_world_root(uint8_t out[32]) {
    uint8_t msg[24 + 16 + 48];
    static const char dom[24] = "liquidlight.world.v0";
    for (int i = 0; i < 24; i++) msg[i] = (uint8_t)dom[i];
    ll_store32(msg + 24, G.W); ll_store32(msg + 28, G.H);
    ll_store32(msg + 32, G.cs); ll_store32(msg + 36, G.Lp);
    ll_store64(msg + 40, G.sum_obs.lo); ll_store64(msg + 48, G.sum_obs.hi);
    ll_store64(msg + 56, G.sum_cell.lo); ll_store64(msg + 64, G.sum_cell.hi);
    ll_store64(msg + 72, G.sum_plate.lo); ll_store64(msg + 80, G.sum_plate.hi);
    ll_sha256(msg, 88u, out);
}

static void ll_seal_payload(uint8_t out[192], const uint32_t header[16]) {
    for (int i = 0; i < 16; i++) ll_store32(out + 4 * i, header[i]);
    ll_copy(out + 64, &G.hdr, 128u);
}

/* Builds the envelope of the current frame header and sums. advance != 0 steps the chains forward. */
static void ll_seal_commit(int advance) {
    LiquidLightSeal224 *s = &G.seal;
    uint8_t payload[192], raw[160];
    if (advance) {
        uint8_t prev[160], dom[36];
        ll_copy(prev, &s->frame, 160u);
        ll_sha256(prev, 160u, s->frame.prev_hash);
        dom[0] = 'D'; dom[1] = 'K'; dom[2] = 'C'; dom[3] = 'H';
        ll_copy(dom + 4, s->frame.dk_chain, 32u);
        ll_sha256(dom, 36u, s->frame.dk_chain);
        const uint32_t q = s->frame.flags & 0xFFFFu, p = s->frame.flags >> 16;
        s->frame.flags = ((2u * q + p) % 65521u) | (((q + p) % 65521u) << 16);
        G.st.seal_commits++;
    }
    ll_seal_header_carriers(s->header, ll_total_sum(), ll_sealed_bytes(), (uint64_t)G.hdr.frame_epoch);
    s->frame.magic = UINT32_C(0x4F4D5748);
    s->frame.epoch = (uint64_t)G.hdr.frame_epoch;
    ll_world_root(s->frame.world_root);
    ll_seal_payload(payload, s->header);
    ll_merkle16_sha256(payload, 192u, s->frame.payload_merkle16);
    ll_copy(raw, &s->frame, 160u);
    ll_siphash24_128(G.key_frame, raw, 144u, s->frame.siphash128);
}

LL_API const LiquidLightSeal224 *ll_seal_envelope(void) { return &G.seal; }
LL_API uint32_t *ll_seal_words(void) { return (uint32_t *)(void *)&G.seal; }

LL_API int32_t ll_seal_verify_envelope(void) {
    if (!G.ready) return 0;
    const LiquidLightSeal224 *s = &G.seal;
    uint32_t expect[16];
    uint8_t payload[192], raw[160], h[32], tag[16];
    uint32_t bad = 0;
    for (int i = 0; i < 4; i++) bad |= (uint32_t)(ll_carrier16_check(s->header + 4 * i) ^ 1);
    ll_seal_header_carriers(expect, ll_total_sum(), ll_sealed_bytes(), (uint64_t)G.hdr.frame_epoch);
    for (int i = 0; i < 16; i++) bad |= expect[i] ^ s->header[i];
    bad |= s->frame.magic ^ UINT32_C(0x4F4D5748);
    bad |= (uint32_t)(s->frame.epoch ^ (uint64_t)G.hdr.frame_epoch) | (uint32_t)((s->frame.epoch ^ (uint64_t)G.hdr.frame_epoch) >> 32);
    ll_world_root(h);
    for (int i = 0; i < 32; i++) bad |= (uint32_t)(h[i] ^ s->frame.world_root[i]);
    ll_seal_payload(payload, s->header);
    ll_merkle16_sha256(payload, 192u, h);
    for (int i = 0; i < 32; i++) bad |= (uint32_t)(h[i] ^ s->frame.payload_merkle16[i]);
    ll_copy(raw, &s->frame, 160u);
    ll_siphash24_128(G.key_frame, raw, 144u, tag);
    for (int i = 0; i < 16; i++) bad |= (uint32_t)(tag[i] ^ s->frame.siphash128[i]);
    return bad == 0u ? 1 : 0;
}

/* the settled lattice seals its records with a polynomial instead of a tag each. a record is the four integers its words
 * stand above vacuum. word i of the record at (x, y) is multiplied by a^(4x+i+1) b^(y+1) in the field of 2^31 - 1, at four
 * points (a, b) drawn from the seal key, and the four sums are the seal: linear, so a row that changed adds the difference
 * of its part and lanes add to the whole. two different surfaces of W by H share all four sums with probability at most
 * ((4W + H) / (2^31 - 2))^4. the envelope over the sums is unchanged. */
#define LL_P31 INT64_C(0x7FFFFFFF)
static int32_t (*g_kx)[4][4];             /* [x][point][word] */
static uint32_t (*g_ky)[4];               /* [y][point] */
static inline int64_t ll_fold31(int64_t a) { return (a & LL_P31) + (a >> 31); }
static inline uint32_t ll_mod31(int64_t a) { a = ll_fold31(ll_fold31(a)); while (a < 0) a += LL_P31; while (a >= LL_P31) a -= LL_P31; return (uint32_t)a; }
static void ll_points_add(LlU128 *s, const uint32_t r[4]) {
    uint32_t t[4] = { (uint32_t)s->lo, (uint32_t)(s->lo >> 32), (uint32_t)s->hi, (uint32_t)(s->hi >> 32) };
    for (int k = 0; k < 4; k++) t[k] = ll_mod31((int64_t)t[k] + r[k]);
    s->lo = (uint64_t)t[0] | ((uint64_t)t[1] << 32); s->hi = (uint64_t)t[2] | ((uint64_t)t[3] << 32);
}
LL_API void ll_settled_sum_add(uint64_t sum[2], const uint64_t other[2]) {
    LlU128 s = { sum[0], sum[1] };
    const uint32_t r[4] = { (uint32_t)other[0], (uint32_t)(other[0] >> 32), (uint32_t)other[1], (uint32_t)(other[1] >> 32) };
    ll_points_add(&s, r);
    sum[0] = s.lo; sum[1] = s.hi;
}
/* an observer at rest is one open word: its sample, and that it has one. its record is a function of that word alone, so it
 * is written when somebody asks for it and nothing is packed only to be unpacked. with LL_CFG_BYTES the open word is the
 * pixel itself, red first and alpha whole, and there is no other buffer: what the screen is sent is what the lattice holds. */
#define LL_HELD (LL_IS_BYTES ? UINT32_C(0x00FFFFFF) : UINT32_C(0x3FFFFFFF))
#define LL_SEEN (LL_IS_BYTES ? UINT32_C(0xFF000000) : UINT32_C(0x40000000))
#define LL_IS_BYTES (G.cfg.flags & LL_CFG_BYTES)
static uint32_t ll_ten(uint32_t b) { return (b << 2) | (b >> 6); }                            /* the ten bits a byte of the display stands for */
static uint32_t ll_settled_sample(uint32_t open) { return LL_IS_BYTES ? ll_ten(open & 255u) | ll_ten((open >> 8) & 255u) << 10 | ll_ten((open >> 16) & 255u) << 20 : open & LL_HELD; }
static uint32_t g_settled_crc[4][1024];
static void ll_settled_record(uint32_t open, uint32_t w[4]) {
    if (!(open & LL_SEEN)) { for (int i = 0; i < 4; i++) w[i] = LL_VACUUM_WORD; return; }
    const uint32_t v = ll_settled_sample(open);
    w[0] = LL_VACUUM_WORD | (v & LL_MANT_MASK);
    w[1] = LL_VACUUM_WORD | (v >> 23);
    w[2] = LL_VACUUM_WORD;
    w[3] = LL_VACUUM_WORD | 2u | (g_settled_crc[0][v & 1023u] ^ g_settled_crc[1][(v >> 10) & 1023u] ^ g_settled_crc[2][v >> 20] ^ g_settled_crc[3][128]);
}
static void ll_settled_row_sum(uint32_t r[4], uint32_t y, const uint32_t *p) {   /* one row from its observers */
    int64_t acc[4] = { 0, 0, 0, 0 };
    for (uint32_t x = 0; x < G.W; x++) {
        if (!(p[x] & LL_SEEN)) continue;
        uint32_t w[4];
        ll_settled_record(p[x], w);
        for (int k = 0; k < 4; k++) {                /* the differences stand below bit 23, so 128 of them add in 64 bits unreduced */
            for (int i = 0; i < 4; i++) acc[k] += (int64_t)g_kx[x][k][i] * (int64_t)(w[i] - LL_VACUUM_WORD);
            if ((x & 31u) == 31u) acc[k] = ll_fold31(acc[k]);
        }
    }
    for (int k = 0; k < 4; k++) r[k] = ll_mod31((int64_t)ll_mod31(acc[k]) * g_ky[y][k]);
}
static void ll_settled_keys(uint8_t *kx, uint8_t *ky) {
    static const uint32_t none[4] = { 0u, 0u, 0u, 0u };
    g_kx = (int32_t (*)[4][4])(void *)kx; g_ky = (uint32_t (*)[4])(void *)ky;
    for (uint32_t k = 0; k < 4u; k++) {
        const LlU128 t = ll_tag128(G.key_obs[0], G.key_obs[1], UINT64_C(0x706F696E74000000) + k, none);
        const int64_t a = 2 + (int64_t)((t.lo >> 1) % (uint64_t)(LL_P31 - 3)), b = 2 + (int64_t)((t.hi >> 1) % (uint64_t)(LL_P31 - 3));
        int64_t q = a;
        for (uint32_t x = 0; x < G.W; x++) for (int i = 0; i < 4; i++) { g_kx[x][k][i] = (int32_t)q; q = ll_mod31(q * a); }
        q = b;
        for (uint32_t y = 0; y < G.H; y++) { g_ky[y][k] = (uint32_t)q; q = ll_mod31(q * b); }
    }
}

static void ll_sums_recompute(LlU128 *so, LlU128 *sc, LlU128 *sp) {
    LlU128 a = { 0u, 0u }, b = { 0u, 0u }, c = { 0u, 0u };
    if (LL_IS_SETTLED) {
        for (uint32_t r = 0; r < G.rows; r++) {
            uint32_t part[4];
            if (!G.row_set[r]) continue;
            ll_settled_row_sum(part, ll_surface_row(r), G.obs + (uint64_t)r * G.W);
            ll_points_add(&a, part);
        }
        *so = a; *sc = b; *sp = c;
        return;
    }
    const uint64_t px = (uint64_t)G.W * G.H;
    for (uint64_t i = 0; i < px; i++) ll_u128_add(&a, ll_tag128(G.key_obs[0], G.key_obs[1], i, G.obs + i * 4u));
    for (uint32_t i = 0; i < G.n_cells; i++) {
        const uint64_t pos = G.cell_key[i] * 2u;
        ll_u128_add(&b, ll_tag128(G.key_cell[0], G.key_cell[1], pos, G.cells + (uint64_t)i * 8u));
        ll_u128_add(&b, ll_tag128(G.key_cell[0], G.key_cell[1], pos + 1u, G.cells + (uint64_t)i * 8u + 4u));
    }
    for (uint32_t i = 0; i < G.T; i++) ll_u128_add(&c, ll_tag128(G.key_plate[0], G.key_plate[1], i, G.plate + (uint64_t)i * 4u));
    *so = a; *sc = b; *sp = c;
}

static uint32_t ll_settled_recount(uint32_t r);
/* Full audit: recompute the three additive sums from every carrier, then check the envelope. */
LL_API int32_t ll_seal_audit(void) {
    if (!G.ready || (LL_IS_SETTLED && !ll_settled_seal())) return 0;
    LlU128 a, b, c;
    ll_sums_recompute(&a, &b, &c);
    const uint64_t diff = (a.lo ^ G.sum_obs.lo) | (a.hi ^ G.sum_obs.hi) | (b.lo ^ G.sum_cell.lo) | (b.hi ^ G.sum_cell.hi)
                        | (c.lo ^ G.sum_plate.lo) | (c.hi ^ G.sum_plate.hi);
    return (diff == 0u && ll_seal_verify_envelope()) ? 1 : 0;
}

LL_API uint32_t ll_parity_scan(void) {
    if (!G.ready) return 0xFFFFFFFFu;
    uint32_t bad = 0;
    if (LL_IS_SETTLED) { for (uint32_t r = 0; r < G.rows; r++) bad += ll_settled_recount(r) != G.row_count[r]; }
    else { const uint64_t px = (uint64_t)G.W * G.H; for (uint64_t i = 0; i < px; i++) bad += (uint32_t)(ll_carrier16_check(G.obs + i * 4u) ^ 1); }
    for (uint32_t i = 0; i < G.n_cells; i++) bad += (uint32_t)(ll_cell32_check(G.cells + (uint64_t)i * 8u) ^ 1);
    for (uint32_t i = 0; i < G.T; i++) bad += (uint32_t)(ll_carrier16_check(G.plate + (uint64_t)i * 4u) ^ 1);
    for (int i = 0; i < 4; i++) bad += (uint32_t)(ll_carrier16_check(G.seal.header + 4 * i) ^ 1);
    return bad;
}

/* ── N2: per-slot XOR blocks behind a coalescing free list, and the step-exact ring ────────────── */

static void ll_fl_reset(void) {
    G.fl[0].start = 0u; G.fl[0].len = G.xb_total; G.fl_n = G.xb_total ? 1u : 0u;
    G.xb_in_use = 0u;
}

static uint32_t ll_fl_alloc(void) { /* returns slot + 1, or 0 when exhausted */
    if (G.fl_n == 0u) return 0u;
    const uint32_t slot = G.fl[0].start;
    G.fl[0].start++; G.fl[0].len--;
    if (G.fl[0].len == 0u) {
        for (uint32_t i = 1; i < G.fl_n; i++) G.fl[i - 1u] = G.fl[i];
        G.fl_n--;
    }
    G.xb_in_use++;
    if (G.xb_in_use > G.st.xor_blocks_peak) G.st.xor_blocks_peak = G.xb_in_use;
    return slot + 1u;
}

static void ll_fl_free(uint32_t slot) {
    uint32_t i = 0;
    while (i < G.fl_n && G.fl[i].start < slot) i++;
    const int merge_prev = i > 0u && G.fl[i - 1u].start + G.fl[i - 1u].len == slot;
    const int merge_next = i < G.fl_n && slot + 1u == G.fl[i].start;
    if (merge_prev && merge_next) {
        G.fl[i - 1u].len += 1u + G.fl[i].len;
        for (uint32_t k = i + 1u; k < G.fl_n; k++) G.fl[k - 1u] = G.fl[k];
        G.fl_n--;
    } else if (merge_prev) {
        G.fl[i - 1u].len++;
    } else if (merge_next) {
        G.fl[i].start = slot; G.fl[i].len++;
    } else if (G.fl_n < G.fl_cap) {
        for (uint32_t k = G.fl_n; k > i; k--) G.fl[k] = G.fl[k - 1u];
        G.fl[i].start = slot; G.fl[i].len = 1u;
        G.fl_n++;
    }
    G.xb_in_use--;
}

static inline uint32_t *ll_slab_words(uint32_t slab) {
    return slab == LL_SLAB_OBS ? G.obs : (slab == LL_SLAB_CELL ? G.cells : G.plate);
}

static inline uint64_t ll_slab_carriers(uint32_t slab) {
    return slab == LL_SLAB_OBS ? (uint64_t)G.W * G.H : (slab == LL_SLAB_CELL ? (uint64_t)G.n_cells * 2u : (uint64_t)G.T);
}

/* XOR one carrier delta into the per-slot plate of its slab. */
static void ll_xb_xor(uint32_t slab, uint64_t carrier, const uint32_t x[4]) {
    const uint32_t b = (uint32_t)(carrier / LL_XB_CARRIERS);
    uint32_t slot1 = G.xb_tab[slab][b];
    if (slot1 == 0u) {
        slot1 = ll_fl_alloc();
        if (slot1 == 0u) return; /* pool is sized for every block; unreachable */
        G.xb_tab[slab][b] = slot1;
        ll_zero(G.xb_pool + (uint64_t)(slot1 - 1u) * (LL_XB_CARRIERS * 16u), LL_XB_CARRIERS * 16u);
    }
    uint32_t *w = (uint32_t *)(void *)(G.xb_pool + (uint64_t)(slot1 - 1u) * (LL_XB_CARRIERS * 16u))
                + (carrier % LL_XB_CARRIERS) * 4u;
    w[0] ^= x[0]; w[1] ^= x[1]; w[2] ^= x[2]; w[3] ^= x[3];
}

static void ll_fb_sync(uint32_t addr);   /* present-buffer bytes of one observer follow its record */

static void ll_xb_release_all(int apply) {
    for (uint32_t slab = 0; slab < 3u; slab++) {
        uint32_t *words = ll_slab_words(slab);
        const uint64_t total = ll_slab_carriers(slab);
        for (uint32_t b = 0; b < G.xb_tab_n[slab]; b++) {
            const uint32_t slot1 = G.xb_tab[slab][b];
            if (slot1 == 0u) continue;
            if (apply) {
                const uint32_t *x = (const uint32_t *)(const void *)(G.xb_pool + (uint64_t)(slot1 - 1u) * (LL_XB_CARRIERS * 16u));
                const uint64_t first = (uint64_t)b * LL_XB_CARRIERS;
                const uint64_t n = first + LL_XB_CARRIERS <= total ? LL_XB_CARRIERS : total - first;
                uint32_t *dst = words + first * 4u;
                for (uint64_t i = 0; i < n * 4u; i++) dst[i] ^= x[i];
                if (slab == LL_SLAB_OBS && G.fb) for (uint64_t i = 0; i < n; i++) ll_fb_sync((uint32_t)(first + i));
            }
            if (G.nc_leak_block) { G.nc_leak_block = 0u; continue; } /* negative control: this block stays allocated */
            G.xb_tab[slab][b] = 0u;
            ll_fl_free(slot1 - 1u);
        }
    }
}

static void ll_ring_read_frame(uint64_t off, LlRingFrame *f) { ll_copy(f, G.ring + off, sizeof(LlRingFrame)); }
static void ll_ring_write_frame(uint64_t off, const LlRingFrame *f) { ll_copy(G.ring + off, f, sizeof(LlRingFrame)); }

/* Applies the entries of one ring frame: to the slabs (undo) or to the XOR blocks (fold). */
static void ll_ring_apply(uint64_t off, const LlRingFrame *f, int to_blocks) {
    const uint32_t *e = (const uint32_t *)(const void *)(G.ring + off + sizeof(LlRingFrame));
    for (uint32_t i = 0; i < f->entries; i++) {
        const uint32_t head = *e++;
        const uint32_t slab = head >> 30, index = head & 0x3FFFFFFFu;
        if (slab == LL_SLAB_CELL) {
            if (to_blocks) { ll_xb_xor(slab, (uint64_t)index * 2u, e); ll_xb_xor(slab, (uint64_t)index * 2u + 1u, e + 4); }
            else { uint32_t *p = G.cells + (uint64_t)index * 8u; for (int k = 0; k < 8; k++) p[k] ^= e[k]; }
            e += 8;
        } else {
            if (to_blocks) { ll_xb_xor(slab, index, e); }
            else {
                uint32_t *p = ll_slab_words(slab) + (uint64_t)index * 4u;
                for (int k = 0; k < 4; k++) p[k] ^= e[k];
                if (slab == LL_SLAB_OBS && G.fb) ll_fb_sync(index);
            }
            e += 4;
        }
    }
}

static void ll_ring_fold_oldest(void) {
    LlRingFrame f;
    const uint64_t off = G.ring_off[G.ring_head];
    ll_ring_read_frame(off, &f);
    ll_ring_apply(off, &f, 1);
    G.ring_lo = off + f.bytes;
    G.ring_head++;
    G.ring_frames--;
    G.st.folded_frames++;
    if (G.ring_frames == 0u && !G.cur_open) { G.ring_lo = 0u; G.ring_hi = 0u; G.ring_head = 0u; }
}

static void ll_ring_compact(void) {
    if (G.ring_lo == 0u) return;
    const uint64_t shift = G.ring_lo;
    ll_move_down(G.ring, G.ring + shift, G.ring_hi - shift);
    for (uint32_t i = 0; i < G.ring_frames; i++) G.ring_off[i] = G.ring_off[G.ring_head + i] - shift;
    G.ring_head = 0u;
    G.ring_cur -= shift;
    G.ring_hi -= shift;
    G.ring_lo = 0u;
}

/* Ensures `need` contiguous bytes at ring_hi. Returns 0 when the open frame had to leave the ring. */
static int ll_ring_room(uint64_t need) {
    while (G.ring_frames > 0u && G.ring_cap - (G.ring_hi - G.ring_lo) < need) ll_ring_fold_oldest();
    if (G.ring_hi + need > G.ring_cap) ll_ring_compact();
    if (G.ring_hi + need <= G.ring_cap) return 1;
    if (G.cur_open && !G.cur_direct) { /* the open frame alone exceeds the ring: it folds as it is written */
        ll_ring_apply(G.ring_cur, &G.cur_frame, 1);
        G.ring_lo = 0u; G.ring_hi = 0u; G.ring_head = 0u;
        G.cur_direct = 1;
    }
    return 0;
}

static void ll_n2_emit(uint32_t slab, uint32_t index, const uint32_t *old_w, const uint32_t *new_w, uint32_t lanes) {
    if (!G.cur_open) return;
    uint32_t x[8] = { 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u };
    for (uint32_t k = 0; k < lanes; k++) x[k] = old_w[k] ^ new_w[k];
    if (!G.cur_direct && ll_ring_room(4u + 4u * lanes)) {
        uint32_t *e = (uint32_t *)(void *)(G.ring + G.ring_hi);
        e[0] = (slab << 30) | index;
        for (uint32_t k = 0; k < lanes; k++) e[1u + k] = x[k];
        G.ring_hi += 4u + 4u * lanes;
        G.cur_frame.entries++;
        G.cur_frame.bytes += 4u + 4u * lanes;
        return;
    }
    if (slab == LL_SLAB_CELL) { ll_xb_xor(slab, (uint64_t)index * 2u, x); ll_xb_xor(slab, (uint64_t)index * 2u + 1u, x + 4); }
    else ll_xb_xor(slab, index, x);
}

static void ll_n2_open(uint32_t ticks) {
    G.cur_open = 0; G.cur_direct = 0;
    if (G.ring_frames >= LL_RING_MAX_FRAMES - 1u) ll_ring_fold_oldest();
    if (G.ring_head + G.ring_frames >= LL_RING_MAX_FRAMES - 1u) {
        for (uint32_t i = 0; i < G.ring_frames; i++) G.ring_off[i] = G.ring_off[G.ring_head + i];
        G.ring_head = 0u;
    }
    const int ok = ll_ring_room(sizeof(LlRingFrame));
    ll_zero(&G.cur_frame, sizeof G.cur_frame);
    G.cur_frame.bytes = (uint32_t)sizeof(LlRingFrame);
    G.cur_frame.ticks = ticks;
    G.cur_frame.ev_mark = G.ev_mark_prev;
    G.cur_frame.tick_before = G.world_tick;
    G.cur_frame.prev_hdr = G.hdr;
    G.cur_frame.prev_seal = G.seal;
    G.cur_open = 1;
    if (!ok) { G.cur_direct = 1; return; }
    G.ring_cur = G.ring_hi;
    G.ring_hi += sizeof(LlRingFrame);
}

static void ll_n2_close(void) {
    if (G.cur_open && !G.cur_direct) {
        ll_ring_write_frame(G.ring_cur, &G.cur_frame);
        G.ring_off[G.ring_head + G.ring_frames] = G.ring_cur;
        G.ring_frames++;
        G.hdr.flags |= LL_FRAME_STEP_EXACT;
    } else if (G.cur_open) {
        G.st.folded_frames++;
    }
    G.cur_open = 0; G.cur_direct = 0;
    G.ev_mark_prev = G.n_ev;
}

/* ── Record writers: every mutation passes through exactly one of these ────────────────────────── */

static void ll_put_obs(uint32_t addr, const uint32_t nw[4]) {
    uint32_t *p = G.obs + (uint64_t)addr * 4u;
    const uint32_t t_old = (p[3] >> 4) & 3u, t_new = (nw[3] >> 4) & 3u;
    G.hdr.n3a_count[t_old]--; G.hdr.n3a_count[t_new]++;
    G.st.transitions[t_old][t_new]++;
    ll_n2_emit(LL_SLAB_OBS, addr, p, nw, 4u);
    ll_u128_sub(&G.sum_obs, ll_tag128(G.key_obs[0], G.key_obs[1], addr, p));
    ll_u128_add(&G.sum_obs, ll_tag128(G.key_obs[0], G.key_obs[1], addr, nw));
    p[0] = nw[0]; p[1] = nw[1]; p[2] = nw[2]; p[3] = nw[3];
    G.hdr.patch_observers++;
}

static void ll_put_cell(uint32_t idx, const uint32_t nw[8]) {
    uint32_t *p = G.cells + (uint64_t)idx * 8u;
    const uint64_t pos = G.cell_key[idx] * 2u;
    ll_n2_emit(LL_SLAB_CELL, idx, p, nw, 8u);
    ll_u128_sub(&G.sum_cell, ll_tag128(G.key_cell[0], G.key_cell[1], pos, p));
    ll_u128_sub(&G.sum_cell, ll_tag128(G.key_cell[0], G.key_cell[1], pos + 1u, p + 4));
    ll_u128_add(&G.sum_cell, ll_tag128(G.key_cell[0], G.key_cell[1], pos, nw));
    ll_u128_add(&G.sum_cell, ll_tag128(G.key_cell[0], G.key_cell[1], pos + 1u, nw + 4));
    for (int k = 0; k < 8; k++) p[k] = nw[k];
    G.hdr.patch_cells++;
    G.st.cells_changed++;
}

static void ll_put_plate(uint32_t t, const uint32_t nw[4]) {
    uint32_t *p = G.plate + (uint64_t)t * 4u;
    ll_n2_emit(LL_SLAB_PLATE, t, p, nw, 4u);
    ll_u128_sub(&G.sum_plate, ll_tag128(G.key_plate[0], G.key_plate[1], t, p));
    ll_u128_add(&G.sum_plate, ll_tag128(G.key_plate[0], G.key_plate[1], t, nw));
    p[0] = nw[0]; p[1] = nw[1]; p[2] = nw[2]; p[3] = nw[3];
    G.hdr.patch_plate++;
    G.st.plate_changed++;
}

/* ── Layer 1: entity shapes and exact additive deposits ────────────────────────────────────────── */

typedef struct {
    int32_t  cu, cv;        /* centre on the observer lattice, Q4 device pixels                   */
    int32_t  p1[2], p2[2];  /* conjugate semi-axes of the projected ellipse, Q4                   */
    int32_t  nu, nv;        /* facet normal, lateral components, -127..127                        */
    uint32_t nz;
    uint32_t slab;
    uint32_t amp;           /* coverage inside the conic, 1..127                                  */
    uint32_t r_eff;         /* footprint radius after the sub-pixel floor, Q4                     */
    int32_t  fu, fv;        /* shadow centre on the reference surface, Q4 device pixels           */
    int32_t  f1[2], f2[2];  /* shadow conjugate semi-axes, Q4                                     */
    int      droplet;
} LlShape;

static inline int32_t ll_sin_phase(uint32_t phase) {
    return LL_SIN1024[(uint32_t)(((uint64_t)phase << 10) / LL_PHASE_M) & 1023u];
}
static inline int32_t ll_cos_phase(uint32_t phase) {
    return LL_SIN1024[((uint32_t)(((uint64_t)phase << 10) / LL_PHASE_M) + 256u) & 1023u];
}

static void ll_entity_shape(const LlEntity *e, LlShape *sh) {
    const int64_t X = e->pos[0], Y = e->pos[1], Z = e->pos[2];
    const int64_t c = G.sc.cam_c, s = G.sc.cam_s;
    const int64_t v_q8 = (int64_t)G.sc.v0_q8 - ll_fshr64(Y * c + Z * s, 14);
    const int64_t w_q8 = ll_fshr64(-Y * s + Z * c, 14);
    sh->cu = (int32_t)ll_fshr64(X, 4);
    sh->cv = (int32_t)ll_fshr64(v_q8, 4);
    const int64_t d = w_q8 - (int64_t)G.sc.w_min_q8;
    sh->slab = d <= 0 ? 0u : (uint32_t)(d / G.sc.slab_thick_q8 > 7 ? 7 : d / G.sc.slab_thick_q8);
    const uint32_t r = e->radius_q4;
    const int64_t re = r < 12u ? 12 : (int64_t)r;
    sh->r_eff = (uint32_t)re;
    sh->amp = r >= 12u ? 127u : (r == 0u ? 1u : ((127u * r * r) / 144u ? (127u * r * r) / 144u : 1u));
    sh->droplet = e->kind != LL_KIND_SHARD;
    int64_t fx = X + ll_fshr64((int64_t)G.sc.light_kx * Y, 14);
    int64_t fz = Z + ll_fshr64((int64_t)G.sc.light_kz * Y, 14);
    sh->fu = (int32_t)ll_fshr64(fx, 4);
    sh->fv = (int32_t)ll_fshr64((int64_t)G.sc.v0_q8 - ll_fshr64(fz * s, 14), 4);
    if (sh->droplet) {
        sh->p1[0] = (int32_t)re; sh->p1[1] = 0; sh->p2[0] = 0; sh->p2[1] = (int32_t)re;
        sh->nu = 0; sh->nv = 0;
        sh->f1[0] = (int32_t)ll_fshr64((int64_t)G.sc.drop_ax[0][0] * re, 14);
        sh->f1[1] = (int32_t)ll_fshr64((int64_t)G.sc.drop_ax[0][1] * re, 14);
        sh->f2[0] = (int32_t)ll_fshr64((int64_t)G.sc.drop_ax[1][0] * re, 14);
        sh->f2[1] = (int32_t)ll_fshr64((int64_t)G.sc.drop_ax[1][1] * re, 14);
    } else {
        int64_t st = ll_sin_phase(e->tilt), ct = ll_cos_phase(e->tilt);
        const int64_t sp = ll_sin_phase(e->azim), cp = ll_cos_phase(e->azim);
        if (ct < 0) { ct = -ct; st = -st; }
        const int64_t cte = ct < 1024 ? 1024 : ct;
        sh->p1[0] = (int32_t)ll_fshr64(-sp * re, 14);
        sh->p1[1] = (int32_t)ll_fshr64(cp * re, 14);
        sh->p2[0] = (int32_t)ll_fshr64(cp * cte * re, 28);
        sh->p2[1] = (int32_t)ll_fshr64(sp * cte * re, 28);
        sh->nu = ll_clamp32((int32_t)ll_fshr64(st * cp, 21), -127, 127);
        sh->nv = ll_clamp32((int32_t)ll_fshr64(st * sp, 21), -127, 127);
        /* facet tangents in view coordinates (u, v, viewer), Q14, carried to the reference surface */
        const int64_t t1[3] = { -sp, cp, 0 };
        const int64_t t2[3] = { ll_fshr64(cp * cte, 14), ll_fshr64(sp * cte, 14), -st };
        for (int k = 0; k < 2; k++) {
            const int64_t *t = k == 0 ? t1 : t2;
            const int64_t tY = ll_fshr64(-c * t[1] + s * t[2], 14);
            const int64_t tZ = ll_fshr64(-s * t[1] - c * t[2], 14);
            const int64_t dX = t[0] + ll_fshr64((int64_t)G.sc.light_kx * tY, 14);
            const int64_t dZ = tZ + ll_fshr64((int64_t)G.sc.light_kz * tY, 14);
            const int64_t du = dX, dv = ll_fshr64(-s * dZ, 14);
            int32_t *f = k == 0 ? sh->f1 : sh->f2;
            f[0] = (int32_t)ll_fshr64(du * re, 14);
            f[1] = (int32_t)ll_fshr64(dv * re, 14);
        }
    }
    sh->nz = LLQ_NZ[(uint32_t)(sh->nu * sh->nu + sh->nv * sh->nv) >> 7];
}

static inline void ll_acc_i(int32_t *f, int64_t v) { *f = (int32_t)((uint32_t)*f + (uint32_t)(int32_t)v); }
static inline void ll_acc_u(uint32_t *f, int64_t v) { *f = *f + (uint32_t)(int32_t)v; }

static inline void ll_queue_cell(uint32_t idx) {
    if (!(G.cell_flag[idx] & 1u)) { G.cell_flag[idx] |= 1u; G.cell_queue[G.n_queue++] = idx; }
}
static inline void ll_queue_texel(uint32_t t) {
    if (!(G.plate_flag[t] & 1u)) { G.plate_flag[t] |= 1u; G.plate_queue[G.n_pqueue++] = t; }
}

static void ll_acc_apply(uint32_t cu, uint32_t cv, uint32_t slab, const LlMaterial *m, int sign, uint32_t area,
                         int64_t mx, int64_t my, int32_t nu, int32_t nv, uint32_t nz, uint32_t amp, uint32_t lens,
                         const int32_t q[6]) {
    const uint32_t local = ((cv * G.U + cu) << 3) | slab;
    LlAcc *a = &G.acc[local];
    const int64_t sa = (int64_t)sign * (int64_t)area;
    ll_acc_i(&a->n, sign);
    ll_acc_u(&a->area, sa);
    ll_acc_i(&a->mx, (int64_t)sign * mx);
    ll_acc_i(&a->my, (int64_t)sign * my);
    ll_acc_i(&a->nu, sa * nu);
    ll_acc_i(&a->nv, sa * nv);
    ll_acc_u(&a->nw, sa * (int64_t)nz);
    for (int k = 0; k < 3; k++) { ll_acc_u(&a->tau[k], sa * m->tau[k]); ll_acc_u(&a->le[k], sa * (m->le[k] & 31u)); }
    ll_acc_u(&a->eta, sa * m->eta);
    ll_acc_u(&a->sigma, sa * m->sigma);
    ll_acc_u(&a->var, sa * (m->var & 127u));
    ll_acc_u(&a->lens, (int64_t)sign * (int64_t)lens);
    ll_acc_u(&a->amp, (int64_t)sign * (int64_t)amp);
    for (int k = 0; k < 6; k++) ll_acc_i(&a->q[k], (int64_t)sign * q[k]);
    {   /* independent-cover closure: this piece covers a fraction f of the cell with transmittance t */
        const uint64_t cell_area = (uint64_t)G.bc * G.bc * 256u;
        uint64_t f = ((uint64_t)area * 256u) / cell_area;
        if (f > 256u) f = 256u;
        /* interface loss of the piece: a facet at its normal; a sphere averaged over its disc, where the
         * grazing term (1 - c)^5 integrates to 2 B(2,6) = 1/21, so the mean loss is 10 + 245/21 = 22 of 255 */
        const uint32_t fres = !m->eta ? 0u : (lens ? 22u : (10u + ((245u * LLQ_POW5[nz]) >> 8)));
        for (int k = 0; k < 3; k++) {
            const uint32_t t = (LLQ_EXP2[m->tau[k]] * (255u - fres)) / 255u;
            const uint32_t x = 65536u - (uint32_t)((f * (65536u - t)) >> 8);
            ll_acc_u(&a->lam[k], (int64_t)sign * (int64_t)ll_nlog2(x ? x : 1u));
        }
        const uint32_t y = 65536u - (uint32_t)(f << 8);
        ll_acc_u(&a->kap, (int64_t)sign * (int64_t)ll_nlog2(y ? y : 1u));
    }
    if (a->area > UINT32_C(0x40000000) || a->kap > UINT32_C(0x40000000)) G.st.accumulator_overflow++;
    G.st.deposit_updates++;
    ll_queue_cell(G.lvl_off[G.Lu] + local);
}

/* Adds (sign = +1) or removes (sign = -1) every accumulator contribution of one entity. The contribution is
 * a pure function of the entity state, so remove(state) after add(state) restores every accumulator bit. */
static void ll_deposit_entity(const LlEntity *e, int sign) {
    LlShape sh;
    ll_entity_shape(e, &sh);
    const LlMaterial *m = &G.mat[e->material & 15u];
    const int32_t bcm = (int32_t)G.bc - 1;
    const uint32_t wgt = (256u * sh.amp + 63u) / 127u;

    {   /* observer lattice */
        const int64_t g1u = sh.p2[1], g1v = -sh.p2[0], g2u = -sh.p1[1], g2v = sh.p1[0];
        const int64_t det = (int64_t)sh.p1[0] * sh.p2[1] - (int64_t)sh.p1[1] * sh.p2[0];
        const int64_t det2 = det * det;
        const int32_t ru = (int32_t)ll_isqrt64((uint64_t)((int64_t)sh.p1[0] * sh.p1[0] + (int64_t)sh.p2[0] * sh.p2[0])) + 1;
        const int32_t rv = (int32_t)ll_isqrt64((uint64_t)((int64_t)sh.p1[1] * sh.p1[1] + (int64_t)sh.p2[1] * sh.p2[1])) + 1;
        int32_t x_lo = (int32_t)ll_fshr64((int64_t)sh.cu - ru, 4), x_hi = (int32_t)ll_fshr64((int64_t)sh.cu + ru, 4);
        int32_t y_lo = (int32_t)ll_fshr64((int64_t)sh.cv - rv, 4), y_hi = (int32_t)ll_fshr64((int64_t)sh.cv + rv, 4);
        if (x_lo < 0) x_lo = 0;
        if (y_lo < 0) y_lo = 0;
        if (x_hi > (int32_t)G.W - 1) x_hi = (int32_t)G.W - 1;
        if (y_hi > (int32_t)G.H - 1) y_hi = (int32_t)G.H - 1;
        if (x_lo <= x_hi && y_lo <= y_hi) {
            for (int32_t cv = y_lo >> G.cs; cv <= (y_hi >> G.cs); cv++) {
                for (int32_t cu = x_lo >> G.cs; cu <= (x_hi >> G.cs); cu++) {
                    const int32_t bx0 = cu << G.cs, by0 = cv << G.cs;
                    const int32_t px0 = x_lo > bx0 ? x_lo : bx0, px1 = x_hi < bx0 + bcm ? x_hi : bx0 + bcm;
                    const int32_t py0 = y_lo > by0 ? y_lo : by0, py1 = y_hi < by0 + bcm ? y_hi : by0 + bcm;
                    int64_t count = 0, sx = 0, sy = 0;
                    for (int32_t py = py0; py <= py1; py++) {
                        const int64_t dy = (int64_t)py * 16 + 8 - sh.cv;
                        for (int32_t px = px0; px <= px1; px++) {
                            const int64_t dx = (int64_t)px * 16 + 8 - sh.cu;
                            const int64_t a1 = g1u * dx + g1v * dy, a2 = g2u * dx + g2v * dy;
                            if (a1 * a1 + a2 * a2 <= det2) {
                                count++;
                                sx += 2 * (px - bx0) - bcm;
                                sy += 2 * (py - by0) - bcm;
                            }
                        }
                    }
                    if (count == 0) continue;
                    /* conic of the whole entity in this cell's normalized pixel coordinates */
                    const int64_t du = ((int64_t)bx0 * 16 + (int64_t)G.bc * 8) - sh.cu;
                    const int64_t dv = ((int64_t)by0 * 16 + (int64_t)G.bc * 8) - sh.cv;
                    const int64_t G1 = g1u * du + g1v * dv, G2 = g2u * du + g2v * dv;
                    const int64_t bc = G.bc, bc2 = bc * bc;
                    int64_t t[6];
                    t[0] = 64 * (g1u * g1u + g2u * g2u) * bc2;
                    t[1] = 128 * (g1u * g1v + g2u * g2v) * bc2;
                    t[2] = 64 * (g1v * g1v + g2v * g2v) * bc2;
                    t[3] = 16 * (g1u * G1 + g2u * G2) * bc;
                    t[4] = 16 * (g1v * G1 + g2v * G2) * bc;
                    t[5] = G1 * G1 + G2 * G2 - det2;
                    int64_t mag = 0;
                    for (int k = 0; k < 6; k++) if (ll_abs64(t[k]) > mag) mag = ll_abs64(t[k]);
                    const uint32_t bl = ll_bitlen64((uint64_t)mag);
                    const unsigned shq = bl > 7u ? bl - 7u : 0u;
                    int32_t q[6];
                    for (int k = 0; k < 6; k++) {
                        int64_t v = ll_abs64(t[k]);
                        if (shq) v = (v + (INT64_C(1) << (shq - 1u))) >> shq;
                        if (v > 127) v = 127;
                        q[k] = (int32_t)(t[k] < 0 ? -v : v);
                    }
                    uint32_t lens = 0u;
                    if (sh.droplet && m->lens) {
                        const uint32_t gmag = ((uint32_t)(q[0] < 0 ? -q[0] : q[0]) * sh.r_eff) / 4u;
                        const uint32_t shift = gmag <= 127u ? 0u : ll_bitlen32((gmag - 1u) / 127u);
                        lens = shift + 1u > 15u ? 15u : shift + 1u;
                    }
                    ll_acc_apply((uint32_t)cu, (uint32_t)cv, sh.slab, m, sign, (uint32_t)count * wgt,
                                 sx * (int64_t)wgt, sy * (int64_t)wgt, sh.nu, sh.nv, sh.nz, sh.amp, lens, q);
                }
            }
        }
    }

    if (m->shadow[0] | m->shadow[1] | m->shadow[2] | m->focus) {   /* caustic plate */
        const int64_t g1u = sh.f2[1], g1v = -sh.f2[0], g2u = -sh.f1[1], g2v = sh.f1[0];
        const int64_t det = (int64_t)sh.f1[0] * sh.f2[1] - (int64_t)sh.f1[1] * sh.f2[0];
        const int64_t det2 = det * det;
        const int32_t ru = (int32_t)ll_isqrt64((uint64_t)((int64_t)sh.f1[0] * sh.f1[0] + (int64_t)sh.f2[0] * sh.f2[0])) + 1;
        const int32_t rv = (int32_t)ll_isqrt64((uint64_t)((int64_t)sh.f1[1] * sh.f1[1] + (int64_t)sh.f2[1] * sh.f2[1])) + 1;
        int32_t x_lo = (int32_t)ll_fshr64((int64_t)sh.fu - ru, 4), x_hi = (int32_t)ll_fshr64((int64_t)sh.fu + ru, 4);
        int32_t y_lo = (int32_t)ll_fshr64((int64_t)sh.fv - rv, 4), y_hi = (int32_t)ll_fshr64((int64_t)sh.fv + rv, 4);
        if (x_lo < 0) x_lo = 0;
        if (y_lo < 0) y_lo = 0;
        if (x_hi > (int32_t)G.W - 1) x_hi = (int32_t)G.W - 1;
        if (y_hi > (int32_t)G.H - 1) y_hi = (int32_t)G.H - 1;
        const int32_t cxp = (int32_t)ll_fshr64(sh.fu, 4), cyp = (int32_t)ll_fshr64(sh.fv, 4);
        const int centre_in = cxp >= 0 && cyp >= 0 && cxp < (int32_t)G.W && cyp < (int32_t)G.H;
        const uint64_t ta_q8 = (((uint64_t)G.W * G.H) << 8) >> (2u * G.Lp);
        uint32_t covered = 0u, focused = 0u;
        if (x_lo <= x_hi && y_lo <= y_hi) {
            const uint32_t i0 = ((uint32_t)x_lo * G.qf.plate_su) >> 16, i1 = ((uint32_t)x_hi * G.qf.plate_su) >> 16;
            const uint32_t j0 = ((uint32_t)y_lo * G.qf.plate_sv) >> 16, j1 = ((uint32_t)y_hi * G.qf.plate_sv) >> 16;
            for (uint32_t j = j0; j <= j1; j++) {
                const int64_t dy = (int64_t)(((uint64_t)(2u * j + 1u) * G.H * 8u) >> G.Lp) - sh.fv;
                for (uint32_t i = i0; i <= i1; i++) {
                    const int64_t dx = (int64_t)(((uint64_t)(2u * i + 1u) * G.W * 8u) >> G.Lp) - sh.fu;
                    const int64_t a1 = g1u * dx + g1v * dy, a2 = g2u * dx + g2v * dy;
                    if (a1 * a1 + a2 * a2 > det2) continue;
                    const uint32_t t = (j << G.Lp) | i;
                    for (int k = 0; k < 3; k++) ll_acc_u(&G.pacc[t].tl[k], (int64_t)sign * (int64_t)(m->shadow[k] * wgt));
                    if (m->focus && 9 * (a1 * a1 + a2 * a2) <= det2) {
                        /* intercepted light lands on the inner third of the shadow: nine times the flux density */
                        ll_acc_u(&G.pacc[t].flux, (int64_t)sign * (int64_t)(9u * m->focus * wgt));
                        focused++;
                    }
                    G.st.deposit_updates++;
                    ll_queue_texel(t);
                    covered++;
                }
            }
        }
        if (centre_in) {
            const uint32_t t = llq_plate_index(&G.qf, (uint32_t)cxp, (uint32_t)cyp);
            if (covered == 0u) {   /* shadow smaller than one texel: deposit its area fraction */
                const uint64_t area_q8 = (804u * (uint64_t)ll_abs64(det)) >> 8;
                uint64_t frac = ta_q8 ? (area_q8 * 256u) / ta_q8 : 256u;
                if (frac > 256u) frac = 256u;
                frac = (frac * sh.amp + 63u) / 127u;
                for (int k = 0; k < 3; k++) ll_acc_u(&G.pacc[t].tl[k], (int64_t)sign * (int64_t)(m->shadow[k] * frac));
                G.st.deposit_updates++;
                ll_queue_texel(t);
            }
            if (m->focus && focused == 0u) {   /* focus smaller than one texel: deposit the whole flux there */
                const uint64_t true_q8 = (804u * (uint64_t)e->radius_q4 * e->radius_q4) >> 8;
                uint64_t frac = ta_q8 ? (true_q8 * 256u) / ta_q8 : 256u;
                if (frac > 65535u) frac = 65535u;
                ll_acc_u(&G.pacc[t].flux, (int64_t)sign * (int64_t)(frac * m->focus));
                G.st.deposit_updates++;
                ll_queue_texel(t);
            }
        }
    }
}

/* ── Layer 1: reversible integer integrator, boundary events, history-free inverse ─────────────── */

#define LL_RIPPLE_OMEGA (LL_PHASE_M / 8u)

static inline uint32_t ll_phase_add(uint32_t p, uint32_t d) { return (uint32_t)(((uint64_t)p + d) % LL_PHASE_M); }
static inline uint32_t ll_phase_sub(uint32_t p, uint32_t d) { return (uint32_t)(((uint64_t)p + LL_PHASE_M - (d % LL_PHASE_M)) % LL_PHASE_M); }

static inline int32_t ll_ripple_offset(const LlEntity *e, uint32_t phase) {
    const int64_t a = G.sc.ripple_amp_q8;
    return (int32_t)ll_fshr64(a * ((int64_t)ll_sin_phase(ll_phase_add(phase, e->tilt)) - ll_sin_phase(e->tilt)), 14);
}

static inline int32_t ll_rest_height(const LlEntity *e) {
    const int32_t r_q8 = (int32_t)e->radius_q4 * 16;
    return e->kind == LL_KIND_SHARD ? (r_q8 >> 3) : r_q8;
}

static void ll_world_step(void) {
    uint64_t moving = 0;
    const uint32_t tick = (uint32_t)G.world_tick;
    if (G.ripple_on) G.ripple_phase = ll_phase_add(G.ripple_phase, LL_RIPPLE_OMEGA);
    for (uint32_t i = 0; i < G.n_ent; i++) {
        LlEntity *e = &G.ent[i];
        if (e->state == LL_ES_LANDED) continue;
        if (e->state == LL_ES_BONDED) {
            if (!(G.ripple_on && (e->flags & LL_EF_RIPPLE))) continue;
            ll_deposit_entity(e, -1);
            e->pos[1] = e->rest[1] + ll_ripple_offset(e, G.ripple_phase);
            ll_deposit_entity(e, +1);
            moving++;
            continue;
        }
        ll_deposit_entity(e, -1);
        e->vel[1] -= G.sc.gravity_q8;
        e->pos[0] += e->vel[0]; e->pos[1] += e->vel[1]; e->pos[2] += e->vel[2];
        e->tilt = ll_phase_add(e->tilt, e->omega);
        const int32_t h = ll_rest_height(e);
        if (e->pos[1] < h) {   /* reversible landing: the impact velocity moves into the dormant register */
            const int32_t pen = h - e->pos[1];
            e->pos[1] = h;
            e->rest[0] = e->vel[0]; e->rest[1] = e->vel[1]; e->rest[2] = e->vel[2];
            e->vel[0] = 0; e->vel[1] = pen; e->vel[2] = 0;
            e->state = LL_ES_LANDED;
            e->t_event = tick;
        }
        ll_deposit_entity(e, +1);
        moving++;
    }
    G.world_tick++;
    G.st.entities_moving = moving;
}

static void ll_world_unstep(void) {
    G.world_tick--;
    const uint32_t tick = (uint32_t)G.world_tick;
    if (G.ripple_on) G.ripple_phase = ll_phase_sub(G.ripple_phase, LL_RIPPLE_OMEGA);
    for (uint32_t i = 0; i < G.n_ent; i++) {
        LlEntity *e = &G.ent[i];
        if (e->state == LL_ES_BONDED) {
            if (!(G.ripple_on && (e->flags & LL_EF_RIPPLE))) continue;
            ll_deposit_entity(e, -1);
            e->pos[1] = e->rest[1] + ll_ripple_offset(e, G.ripple_phase);
            ll_deposit_entity(e, +1);
            continue;
        }
        if (e->state == LL_ES_LANDED && e->t_event != tick) continue;
        ll_deposit_entity(e, -1);
        if (e->state == LL_ES_LANDED) {
            e->pos[1] -= e->vel[1];
            e->vel[0] = e->rest[0]; e->vel[1] = e->rest[1]; e->vel[2] = e->rest[2];
            e->rest[0] = 0; e->rest[1] = 0; e->rest[2] = 0;
            e->t_event = 0u;
            e->state = LL_ES_BALLISTIC;
        }
        e->tilt = ll_phase_sub(e->tilt, e->omega);
        e->pos[0] -= e->vel[0]; e->pos[1] -= e->vel[1]; e->pos[2] -= e->vel[2];
        e->vel[1] += G.sc.gravity_q8;
        ll_deposit_entity(e, +1);
    }
}

static void ll_fracture_impulse(uint32_t id, const LlEntity *e, int32_t out[3], uint32_t *omega) {
    const uint64_t h = ll_splitmix64(G.sc.seed ^ (UINT64_C(0xF7AC) << 32) ^ id);
    const uint64_t h2 = ll_splitmix64(h);
    int64_t dx = (int64_t)e->pos[0] - G.sc.glass_x, dz = (int64_t)e->pos[2] - G.sc.glass_z;
    int64_t len = (int64_t)ll_isqrt64((uint64_t)(dx * dx + dz * dz));
    if (len < 256) {   /* near the axis: hashed direction */
        const uint32_t a = (uint32_t)(h2 % LL_PHASE_M);
        dx = ll_cos_phase(a); dz = ll_sin_phase(a); len = 16384;
    }
    const int64_t v0 = G.sc.glass_r / 8;   /* Q8 device pixels per tick */
    const int64_t vr = (v0 * (int64_t)(410u + (h & 1023u) * 6u / 10u)) >> 10;         /* 0.40 .. 1.00 */
    const int64_t vy = (v0 * ((int64_t)((h >> 10) & 1023u) * 14 / 10 - 205)) >> 10;   /* -0.20 .. 1.20 */
    out[0] = (int32_t)((dx * vr) / len);
    out[1] = (int32_t)vy;
    out[2] = (int32_t)((dz * vr) / len);
    *omega = (uint32_t)((h >> 24) % (LL_PHASE_M / 48u));
}

/* A boundary event is accepted only while the log has room. Every entry point checks this before it changes
 * state and refuses otherwise, so a refused event leaves the state unchanged and the rewind stays exact. */
static inline int ll_event_room(void) { return G.n_ev < LL_EVENT_CAP; }

static void ll_event_push(uint32_t kind, const int32_t *a, int n) {
    if (G.n_ev >= LL_EVENT_CAP) return;   /* unreachable: callers check ll_event_room first */
    LlEvent *ev = &G.ev[G.n_ev++];
    ev->tick = (uint32_t)G.world_tick;
    ev->kind = kind;
    for (int i = 0; i < 8; i++) ev->a[i] = i < n ? a[i] : 0;
}

static void ll_event_undo(const LlEvent *ev) {
    if (ev->kind == 1u) {
        G.ripple_on = (uint32_t)ev->a[0];
    } else if (ev->kind == 2u) {
        for (uint32_t i = 0; i < G.n_ent; i++) {
            LlEntity *e = &G.ent[i];
            if (!(e->flags & LL_EF_FRACTURED)) continue;
            int32_t imp[3]; uint32_t om;
            ll_fracture_impulse(i, e, imp, &om);
            e->vel[0] -= imp[0]; e->vel[1] -= imp[1]; e->vel[2] -= imp[2];
            e->omega = 0u;
            e->state = LL_ES_BONDED;
            e->flags &= (uint8_t)~LL_EF_FRACTURED;
            if (e->flags & LL_EF_RIPPLE) { e->rest[0] = e->pos[0]; e->rest[1] = e->pos[1]; e->rest[2] = e->pos[2]; }
        }
    } else if (ev->kind == 3u) {
        LlEntity *e = &G.ent[(uint32_t)ev->a[0]];
        e->vel[0] = ev->a[1]; e->vel[1] = ev->a[2]; e->vel[2] = ev->a[3];
        e->omega = (uint32_t)ev->a[4];
        e->state = (uint8_t)ev->a[5];
    } else if (ev->kind == 4u) {
        ll_deposit_entity(&G.ent[G.n_ent - 1u], -1);
        G.n_ent--;
    } else if (ev->kind == 6u) {
        const uint32_t first = (uint32_t)ev->a[0];
        while (G.n_ent > first) { ll_deposit_entity(&G.ent[G.n_ent - 1u], -1); G.n_ent--; }
    } else if (ev->kind == 5u) {
        static const int32_t zero6[6] = { 0, 0, 0, 0, 0, 0 };
        const uint32_t area = (uint32_t)ev->a[4];
        const uint32_t amp = (uint32_t)ev->a[7];
        ll_acc_apply((uint32_t)ev->a[0], (uint32_t)ev->a[1], (uint32_t)ev->a[2], &G.mat[(uint32_t)ev->a[3] & 15u],
                     -ev->a[6], area, 0, 0, llq_sext8((uint32_t)ev->a[5]), llq_sext8((uint32_t)ev->a[5] >> 8),
                     LLQ_NZ[((uint32_t)(llq_sext8((uint32_t)ev->a[5]) * llq_sext8((uint32_t)ev->a[5]))
                           + (uint32_t)(llq_sext8((uint32_t)ev->a[5] >> 8) * llq_sext8((uint32_t)ev->a[5] >> 8))) >> 7],
                     amp, 0u, zero6);
    }
}

/* Steps the world back to (tick, event mark): inverse ticks, with boundary events undone in LIFO order. */
static void ll_world_rewind_to(uint64_t tick, uint32_t ev_mark) {
    for (;;) {
        if (G.n_ev > ev_mark && G.ev[G.n_ev - 1u].tick == (uint32_t)G.world_tick) {
            ll_event_undo(&G.ev[G.n_ev - 1u]);
            G.n_ev--;
            continue;
        }
        if (G.world_tick > tick) { ll_world_unstep(); continue; }
        break;
    }
}

static void ll_dirty_discard(void) {
    for (uint32_t i = 0; i < G.n_queue; i++) G.cell_flag[G.cell_queue[i]] &= 0xF0u;
    for (uint32_t i = 0; i < G.n_pqueue; i++) G.plate_flag[G.plate_queue[i]] = 0u;
    G.n_queue = 0u; G.n_pqueue = 0u;
}

LL_API int32_t ll_material_set(uint32_t slot, const LlMaterial *m) {
    if (!G.ready || slot >= 16u || !m) return -1;
    G.mat[slot] = *m;
    return 0;
}

LL_API uint32_t ll_entity_count(void) { return G.n_ent; }

LL_API int32_t ll_entity_add(uint32_t kind, uint32_t material, int32_t x, int32_t y, int32_t z,
                             uint32_t radius_q4, uint32_t tilt_phase, uint32_t azimuth_phase) {
    if (!G.ready) return -1;
    if (G.n_ent >= G.cfg.max_entities || kind > LL_KIND_EMITTER || material >= 16u) return -2;
    if (radius_q4 == 0u || radius_q4 > 16368u) return -3;
    if (!ll_event_room()) return -4;
    LlEntity *e = &G.ent[G.n_ent];
    ll_zero(e, sizeof *e);
    e->pos[0] = x; e->pos[1] = y; e->pos[2] = z;
    e->tilt = tilt_phase % LL_PHASE_M;
    e->azim = azimuth_phase % LL_PHASE_M;
    e->radius_q4 = (uint16_t)radius_q4;
    e->kind = (uint8_t)kind;
    e->material = (uint8_t)material;
    e->state = LL_ES_BONDED;
    G.n_ent++;
    ll_deposit_entity(e, +1);
    ll_event_push(4u, 0, 0);
    G.st.entities = G.n_ent;
    return (int32_t)(G.n_ent - 1u);
}

LL_API int32_t ll_entity_launch(uint32_t id, int32_t vx, int32_t vy, int32_t vz, uint32_t omega) {
    if (!G.ready || id >= G.n_ent) return -1;
    LlEntity *e = &G.ent[id];
    if (e->state == LL_ES_LANDED) return -2;
    if (!ll_event_room()) return -4;
    const int32_t a[6] = { (int32_t)id, e->vel[0], e->vel[1], e->vel[2], (int32_t)e->omega, (int32_t)e->state };
    ll_event_push(3u, a, 6);
    e->vel[0] = vx; e->vel[1] = vy; e->vel[2] = vz;
    e->omega = omega % LL_PHASE_M;
    e->state = LL_ES_BALLISTIC;
    return 0;
}

static int32_t ll_apply_cell(uint32_t cu, uint32_t cv, uint32_t slab, uint32_t material,
                             uint32_t area_q8, int32_t nu, int32_t nv, int32_t sign, int record) {
    static const int32_t zero6[6] = { 0, 0, 0, 0, 0, 0 };
    if (!G.ready || LL_IS_SETTLED || cu >= G.U || cv >= G.V || slab >= LL_SLABS || material >= 16u) return -1;
    if ((sign != 1 && sign != -1) || area_q8 == 0u) return -2;
    if (record && !ll_event_room()) return -3;
    nu = ll_clamp32(nu, -127, 127); nv = ll_clamp32(nv, -127, 127);
    const uint32_t cell_area = G.bc * G.bc * 256u;
    uint32_t amp = (uint32_t)(((uint64_t)area_q8 * 127u) / cell_area);
    if (amp > 127u) amp = 127u;
    if (amp == 0u) amp = 1u;
    const uint32_t nz = LLQ_NZ[(uint32_t)(nu * nu + nv * nv) >> 7];
    const uint32_t packed = ((uint32_t)nu & 255u) | (((uint32_t)nv & 255u) << 8);
    if (record) {
        const int32_t a[8] = { (int32_t)cu, (int32_t)cv, (int32_t)slab, (int32_t)material, (int32_t)area_q8,
                               (int32_t)packed, sign, (int32_t)amp };
        ll_event_push(5u, a, 8);
    }
    ll_acc_apply(cu, cv, slab, &G.mat[material], sign, area_q8, 0, 0, nu, nv, nz, amp, 0u, zero6);
    return 0;
}

LL_API int32_t ll_deposit_cell(uint32_t cu, uint32_t cv, uint32_t slab, uint32_t material,
                               uint32_t area_q8, int32_t nu, int32_t nv, int32_t sign) {
    return ll_apply_cell(cu, cv, slab, material, area_q8, nu, nv, sign, 1);
}

LL_API int32_t ll_exchange_cell(uint32_t cu, uint32_t cv, uint32_t slab, uint32_t material,
                                uint32_t area_q8, int32_t nu, int32_t nv, int32_t sign) {
    return ll_apply_cell(cu, cv, slab, material, area_q8, nu, nv, sign, 0);
}

/* One entity of a client's own reversible world enters (+1) or leaves (-1): its first moments, its conic and its
 * caustic texels, exactly as ll_entity_add would deposit them. Nothing is logged and nothing is stored. */
LL_API int32_t ll_exchange_entity(uint32_t kind, uint32_t material, int32_t x, int32_t y, int32_t z,
                                  uint32_t radius_q4, uint32_t tilt_phase, uint32_t azimuth_phase, int32_t sign) {
    if (!G.ready || LL_IS_SETTLED || kind > LL_KIND_EMITTER || material >= 16u || radius_q4 > 65535u) return -1;
    if (sign != 1 && sign != -1) return -2;
    LlEntity e;
    ll_zero(&e, sizeof e);
    e.pos[0] = x; e.pos[1] = y; e.pos[2] = z;
    e.tilt = tilt_phase % LL_PHASE_M; e.azim = azimuth_phase % LL_PHASE_M;
    e.radius_q4 = (uint16_t)radius_q4; e.kind = (uint8_t)kind; e.material = (uint8_t)material;
    ll_deposit_entity(&e, sign);
    return 0;
}

/* ── Layer 2: accumulator projection, canonical hierarchy fold, wake resolution ────────────────── */

#define LL_COL_OCC 0x40u /* persistent: the column holds matter */

static const uint32_t LL_CC_COUNT[8] = { 0u, 1u, 2u, 4u, 16u, 256u, 4096u, 65536u };

static inline uint32_t ll_count_class(uint64_t n) {
    return n == 0u ? 0u : n == 1u ? 1u : n < 4u ? 2u : n < 16u ? 3u : n < 256u ? 4u : n < 4096u ? 5u : n < 65536u ? 6u : 7u;
}

static inline void ll_mark_col(uint32_t col, uint32_t flag) {
    if (!(G.col_flag[col] & LL_COL_SCAN)) G.col_scan[G.n_scan++] = col;
    G.col_flag[col] |= (uint8_t)(LL_COL_SCAN | flag);
}

static uint32_t ll_variance(uint64_t var_mean, int64_t nu, int64_t nv, int64_t nw, int64_t weight) {
    uint64_t v = var_mean;
    if (weight > 0) {
        const uint64_t den = (uint64_t)(weight * weight) * 16129u;
        uint64_t rr = den ? ((uint64_t)(nu * nu + nv * nv + nw * nw) * 256u) / den : 256u;
        if (rr > 256u) rr = 256u;
        v += ((256u - rr) * 127u) >> 8;
    }
    return v > 127u ? 127u : (uint32_t)v;
}

/* tau (Q3.5) such that (1 - alpha) + alpha * 2^(-tau/32) equals the mean transmittance tbar (Q16). */
static uint32_t ll_tau_from_mean(uint32_t tbar, uint32_t alpha) {
    if (alpha == 0u) return 0u;
    const int64_t num = (int64_t)tbar * 255 - (int64_t)(255u - alpha) * 65536;
    int64_t t = num / (int64_t)alpha;
    if (t < 1) t = 1;
    if (t > 65536) t = 65536;
    const uint32_t tau = (ll_nlog2((uint32_t)t) + 128u) >> 8;
    return tau > 255u ? 255u : tau;
}

/* Mean transmittance (Q16) of a stored cell over its footprint, per channel. */
static void ll_cell_mean_t(const LlCellFields *c, uint32_t out[3]) {
    uint32_t fres = 0u;
    if (c->regime == LL_CELL_CONIC && c->eta)
        fres = 10u + ((245u * LLQ_POW5[LLQ_NZ[(uint32_t)(c->nu * c->nu + c->nv * c->nv) >> 7]]) >> 8);
    for (int k = 0; k < 3; k++) {
        uint32_t t = LLQ_EXP2[c->tau[k]];
        if (c->regime == LL_CELL_CONIC) t = (t * (255u - fres)) / 255u;
        out[k] = ((255u - c->alpha) * 65536u + c->alpha * t) / 255u;
    }
}

/* Canonical projection of one fine cell's exact accumulators onto the 32 B operator (epoch left at 0). */
static void ll_fields_from_acc(const LlAcc *a, LlCellFields *f) {
    ll_zero(f, sizeof *f);
    if (a->n <= 0 || a->area == 0u) return;
    const uint64_t ar = a->area;
    const uint64_t cell_area = (uint64_t)G.bc * G.bc * 256u;
    uint64_t alpha = (ar * 255u + cell_area / 2u) / cell_area;
    f->alpha = alpha > 255u ? 255u : (uint32_t)alpha;
    for (int k = 0; k < 3; k++) {
        uint64_t t = ((uint64_t)a->tau[k] + ar / 2u) / ar;
        f->tau[k] = t > 255u ? 255u : (uint32_t)t;
        t = ((uint64_t)a->le[k] + ar / 2u) / ar;
        f->le[k] = t > 31u ? 31u : (uint32_t)t;
    }
    uint64_t t = ((uint64_t)a->eta + ar / 2u) / ar; f->eta = t > 255u ? 255u : (uint32_t)t;
    t = ((uint64_t)a->sigma + ar / 2u) / ar; f->sigma = t > 255u ? 255u : (uint32_t)t;
    f->nu = ll_clamp32((int32_t)((int64_t)a->nu / (int64_t)ar), -127, 127);
    f->nv = ll_clamp32((int32_t)((int64_t)a->nv / (int64_t)ar), -127, 127);
    const int64_t an = (int64_t)(ar >> 8);
    f->var = ll_variance(((uint64_t)a->var + ar / 2u) / ar, (int64_t)a->nu / 256, (int64_t)a->nv / 256,
                         (int64_t)(a->nw >> 8), an);
    f->cc = ll_count_class((uint64_t)a->n);
    if (a->n == 1) {
        f->regime = LL_CELL_CONIC;
        for (int k = 0; k < 6; k++) f->q[k] = ll_clamp32(a->q[k], -127, 127);
        f->amp = a->amp > 127u ? 127u : a->amp;
        f->lens = a->lens > 15u ? 15u : a->lens;
    } else {
        /* consolidated cell: expected coverage 1 - 2^-kap and expected transmittance 2^-lam of independently
         * placed pieces, stored as the (alpha, tau) pair that reproduces that mean under the query's mix */
        const uint32_t cov16 = 65536u - ll_exp2n(a->kap);
        const uint32_t al = (cov16 * 255u + 32768u) >> 16;
        f->alpha = al > 255u ? 255u : al;
        for (int k = 0; k < 3; k++) f->tau[k] = ll_tau_from_mean(ll_exp2n(a->lam[k]), f->alpha);
        const int64_t den = 2 * (int64_t)ar * (int64_t)G.bc;
        f->q[3] = ll_clamp32((int32_t)((3 * (int64_t)f->alpha * (int64_t)a->mx) / den), -127, 127);
        f->q[4] = ll_clamp32((int32_t)((3 * (int64_t)f->alpha * (int64_t)a->my) / den), -127, 127);
        f->regime = (f->alpha == 255u && f->q[3] == 0 && f->q[4] == 0) ? LL_CELL_SOLID : LL_CELL_SOFT;
    }
}

/* Canonical reduction of one parent from its children (4 lateral children for level >= 3, else 8).
 * Mean transmittance is linear under lateral union, so the parent keeps the area mean of its children's mean
 * transmittance; two slabs at one lateral position compose by product. Other fields are coverage-weighted means. */
static void ll_fields_from_children(uint32_t level, uint32_t u, uint32_t v, uint32_t s, LlCellFields *f) {
    const uint32_t cl = level + 1u;
    const uint32_t ns = level >= 3u ? 1u : 2u;
    uint64_t W = 0, le[3] = { 0, 0, 0 }, eta = 0, sigma = 0, var = 0, cnt = 0, tsum[3] = { 0, 0, 0 }, asum = 0;
    int64_t nu = 0, nv = 0, nw = 0, left = 0, right = 0, top = 0, bottom = 0;
    uint32_t nonvac = 0;
    ll_zero(f, sizeof *f);
    for (uint32_t j = 0; j < 2u; j++) {
        for (uint32_t i = 0; i < 2u; i++) {
            uint32_t tpos[3] = { 65536u, 65536u, 65536u }, clear = 255u;
            const uint32_t cu = 2u * u + i, cv = 2u * v + j;
            for (uint32_t ks = 0; ks < ns && cu < G.lvl_u[cl] && cv < G.lvl_v[cl]; ks++) {
                const uint32_t cs_ = level >= 3u ? s : 2u * s + ks;
                LlCellFields c;
                uint32_t tm[3];
                ll_cell_unpack(G.cells + (uint64_t)ll_cell_index(cl, cu, cv, cs_) * 8u, &c);
                if (c.regime == LL_CELL_VACUUM) continue;
                nonvac++;
                const uint64_t w = c.alpha;
                W += w;
                for (int k = 0; k < 3; k++) le[k] += w * c.le[k];
                eta += w * c.eta; sigma += w * c.sigma; var += w * c.var;
                nu += (int64_t)w * c.nu; nv += (int64_t)w * c.nv;
                nw += (int64_t)w * (int64_t)LLQ_NZ[(uint32_t)(c.nu * c.nu + c.nv * c.nv) >> 7];
                cnt += LL_CC_COUNT[c.cc];
                ll_cell_mean_t(&c, tm);
                for (int k = 0; k < 3; k++) tpos[k] = (uint32_t)(((uint64_t)tpos[k] * tm[k]) >> 16);
                clear = (clear * (255u - c.alpha) + 127u) / 255u;
            }
            const uint32_t apos = 255u - clear;
            asum += apos;
            for (int k = 0; k < 3; k++) tsum[k] += tpos[k];
            if (i) right += (int64_t)apos; else left += (int64_t)apos;
            if (j) bottom += (int64_t)apos; else top += (int64_t)apos;
        }
    }
    if (nonvac == 0u || W == 0u) return;
    const uint64_t alpha = (asum + 2u) >> 2;
    if (alpha == 0u) return;
    f->alpha = alpha > 255u ? 255u : (uint32_t)alpha;
    for (int k = 0; k < 3; k++) {
        f->tau[k] = ll_tau_from_mean((uint32_t)((tsum[k] + 2u) >> 2), f->alpha);
        f->le[k] = (uint32_t)((le[k] + W / 2u) / W);
    }
    f->eta = (uint32_t)((eta + W / 2u) / W);
    f->sigma = (uint32_t)((sigma + W / 2u) / W);
    f->nu = ll_clamp32((int32_t)(nu / (int64_t)W), -127, 127);
    f->nv = ll_clamp32((int32_t)(nv / (int64_t)W), -127, 127);
    f->var = ll_variance((var + W / 2u) / W, nu, nv, nw, (int64_t)W);
    f->q[3] = ll_clamp32((int32_t)((right - left) / 4), -127, 127);
    f->q[4] = ll_clamp32((int32_t)((bottom - top) / 4), -127, 127);
    f->regime = (f->alpha == 255u && f->q[3] == 0 && f->q[4] == 0) ? LL_CELL_SOLID : LL_CELL_SOFT;
    f->cc = ll_count_class(cnt);
}

/* Packs f and compares content with the stored cell. The epoch moves only when content moves. */
static int ll_cell_changed(uint32_t idx, LlCellFields *f, uint32_t out[8]) {
    const uint32_t *p = G.cells + (uint64_t)idx * 8u;
    if (f->regime == LL_CELL_VACUUM) {
        ll_zero(f, sizeof *f);
    } else {
        LlCellFields old;
        ll_cell_unpack(p, &old);
        f->epoch = old.epoch;
    }
    ll_cell_pack(out, f);
    uint32_t diff = 0;
    for (int k = 0; k < 8; k++) diff |= out[k] ^ p[k];
    if (diff == 0u) return 0;
    if (f->regime != LL_CELL_VACUUM) {
        f->epoch = (uint32_t)((uint64_t)G.hdr.frame_epoch & 0x1FFFu);
        ll_cell_pack(out, f);
    }
    return 1;
}

static void ll_column_refresh(uint32_t cu, uint32_t cv) {
    uint8_t flag = 0;
    for (uint32_t s = 0; s < LL_SLABS; s++) {
        const uint32_t *p = G.cells + (uint64_t)ll_cell_index(G.Lu, cu, cv, s) * 8u;
        if (((p[7] >> 4) & 3u) == 0u) continue;
        flag |= LL_COL_OCC;
        if (p[2] & 255u) flag |= LL_COL_REFR;
    }
    const uint32_t col = cv * G.U + cu;
    G.col_flag[col] = (uint8_t)((G.col_flag[col] & ~(LL_COL_OCC | LL_COL_REFR)) | flag);
}

/* Primary wake: exactly the pixels of this cell's block whose coverage is nonzero before or after. */
static void ll_wake_cell(uint32_t cu, uint32_t cv, const uint32_t *ow, const uint32_t *nw) {
    if (G.nc_suppress_wake) return;   /* negative control: no primary wake during this frame */
    const uint32_t ro = (ow[7] >> 4) & 3u, rn = (nw[7] >> 4) & 3u;
    const uint32_t o0 = ow[0] & LL_MANT_MASK, o4 = ow[4] & LL_MANT_MASK, o5 = ow[5] & LL_MANT_MASK, o6 = ow[6] & LL_MANT_MASK;
    const uint32_t n0 = nw[0] & LL_MANT_MASK, n4 = nw[4] & LL_MANT_MASK, n5 = nw[5] & LL_MANT_MASK, n6 = nw[6] & LL_MANT_MASK;
    const uint32_t x0 = cu << G.cs, y0 = cv << G.cs;
    const int32_t bcm = (int32_t)G.bc - 1;
    uint32_t any = 0;
    for (uint32_t py = 0; py < G.bc && y0 + py < G.H; py++) {
        uint8_t *row = G.cause + (uint64_t)(y0 + py) * G.W + x0;
        const int32_t yq = 2 * (int32_t)py - bcm;
        for (uint32_t px = 0; px < G.bc && x0 + px < G.W; px++) {
            const int32_t xq = 2 * (int32_t)px - bcm;
            if (llq_coverage(ro, o0, o4, o5, o6, xq, yq, G.cs) | llq_coverage(rn, n0, n4, n5, n6, xq, yq, G.cs)) {
                row[px] |= LL_C_CELL;
                any = 1u;
            }
        }
    }
    if (any) ll_mark_col(cv * G.U + cu, 0u);
}

/* Secondary wake: observers whose recorded dependency cell is this level-4 cell. Resolved exactly by the
 * active-list scan, which compares each candidate's stored Hilbert key against the changed-key set. */
static void ll_wake_lobe(uint32_t u4, uint32_t v4, uint32_t s) {
    const uint32_t key = G.hil4[(s << 8) | (v4 << 4) | u4] & 0xFFFu;
    G.dep_dirty[key >> 3] |= (uint8_t)(1u << (key & 7u));
    const uint32_t sh = G.Lu - LL_LOBE_LEVEL;
    for (uint32_t cv = v4 << sh; cv < ((v4 + 1u) << sh) && cv < G.V; cv++) {
        for (uint32_t cu = u4 << sh; cu < ((u4 + 1u) << sh) && cu < G.U; cu++) {
            const uint32_t col = cv * G.U + cu;
            if (G.col_flag[col] & LL_COL_OCC) ll_mark_col(col, LL_COL_DEPCHK);
        }
    }
}

/* Processes the dirty queue breadth-first: fine cells first, then each coarser level once. */
static void ll_fold_all(void) {
    uint32_t qi = 0;
    while (qi < G.n_queue) {
        const uint32_t idx = G.cell_queue[qi++];
        const uint32_t level = G.cell_flag[idx] >> 4;
        const uint32_t local = idx - G.lvl_off[level];
        uint32_t u, v, s;
        if (level == G.Lu) {
            s = local & 7u;
            const uint32_t col = local >> 3;
            u = col % G.U;
            v = col / G.U;
        } else {
            u = local % G.lvl_u[level];
            v = (local / G.lvl_u[level]) % G.lvl_v[level];
            s = local / (G.lvl_u[level] * G.lvl_v[level]);
        }
        G.cell_flag[idx] &= 0xF0u;
        LlCellFields f;
        uint32_t ow[8], nw[8];
        for (int k = 0; k < 8; k++) ow[k] = G.cells[(uint64_t)idx * 8u + k];
        if (level == G.Lu) {
            ll_fields_from_acc(&G.acc[local], &f);
        } else {
            if (G.nc_skip_fold) { G.nc_skip_fold = 0u; continue; }   /* negative control */
            ll_fields_from_children(level, u, v, s, &f);
        }
        if (!ll_cell_changed(idx, &f, nw)) continue;
        ll_put_cell(idx, nw);
        if (level == G.Lu) { ll_column_refresh(u, v); ll_wake_cell(u, v, ow, nw); }
        if (level == LL_LOBE_LEVEL) ll_wake_lobe(u, v, s);
        if (level > 0u) {
            const uint32_t pidx = ll_cell_index(level - 1u, u >> 1, v >> 1, level >= 4u ? s : s >> 1);
            if (!(G.cell_flag[pidx] & 1u)) { G.cell_flag[pidx] |= 1u; G.cell_queue[G.n_queue++] = pidx; }
        }
    }
    G.n_queue = 0u;
}

static inline uint32_t ll_plate_x_lo(uint32_t i, uint32_t su) {
    return (uint32_t)((((uint64_t)i << 16) + su - 1u) / su);
}

/* Projects one caustic-plate texel from its accumulators and resolves the reverse-projected footprint. */
static void ll_project_texel(uint32_t t) {
    const uint32_t *p = G.plate + (uint64_t)t * 4u;
    const LlPlateAcc *a = &G.pacc[t];
    uint32_t e_new[3], lane[3];
    int smooth = 1, same = 1;
    const uint32_t ep = (uint32_t)((uint64_t)G.hdr.frame_epoch & 0x1FFFu);
    for (int c = 0; c < 3; c++) {
        const uint32_t e_old = (p[c] & 0xFFFu) ^ G.qf.e0[c];
        const uint32_t ti = a->tl[c] >> 8;
        uint64_t e = ((uint64_t)G.qf.e0[c] * LLQ_EXP2[ti > 255u ? 255u : ti]) >> 16;
        e += ((uint64_t)G.qf.e0[c] * a->flux) >> 12;
        e_new[c] = e > 4095u ? 4095u : (uint32_t)e;
        const int32_t d = (int32_t)e_new[c] - (int32_t)e_old;
        if (d != 0) same = 0;
        if (d > LL_SMOOTH_DE || d < -LL_SMOOTH_DE) smooth = 0;
        lane[c] = (e_new[c] ^ G.qf.e0[c]) | (((uint32_t)ll_clamp32(d, -128, 127) & 255u) << 12) | (((ep >> (3 * c)) & 7u) << 20);
    }
    if (same) return;
    uint32_t nw[4];
    const uint64_t plo = (uint64_t)lane[0] | ((uint64_t)lane[1] << 23) | (((uint64_t)lane[2] & 0x3FFFFu) << 46);
    const uint32_t phi9 = (lane[2] >> 18) | (((ep >> 9) & 15u) << 5);
    ll_c16_pack(nw, plo, phi9, smooth ? LL_PLATE_SMOOTH : LL_PLATE_SHOCK);
    ll_put_plate(t, nw);

    /* reverse projection: the device pixels whose direct floor tap is this texel */
    const uint32_t mask = (1u << G.Lp) - 1u;
    const uint32_t i = t & mask, j = t >> G.Lp;
    const uint32_t x_lo = ll_plate_x_lo(i, G.qf.plate_su), y_lo = ll_plate_x_lo(j, G.qf.plate_sv);
    uint32_t x_hi = ll_plate_x_lo(i + 1u, G.qf.plate_su), y_hi = ll_plate_x_lo(j + 1u, G.qf.plate_sv);
    if (x_hi > G.W) x_hi = G.W;
    if (y_hi > G.H) y_hi = G.H;
    const uint8_t bits = smooth ? LL_C_PSMOOTH : LL_C_PSHOCK;
    for (uint32_t y = y_lo; y < y_hi; y++) {
        uint8_t *row = G.cause + (uint64_t)y * G.W;
        for (uint32_t x = x_lo; x < x_hi; x++) row[x] |= bits;
    }
    if (x_lo < x_hi && y_lo < y_hi) {
        for (uint32_t cv = y_lo >> G.cs; cv <= ((y_hi - 1u) >> G.cs); cv++)
            for (uint32_t cu = x_lo >> G.cs; cu <= ((x_hi - 1u) >> G.cs); cu++) ll_mark_col(cv * G.U + cu, 0u);
    }
    G.sector_dirty |= 1u << llq_plate_sector(&G.qf, t);

    /* refracted taps have bounded reach: flag refractive columns inside the dilated footprint of the tile */
    const uint32_t tile = ((j >> 4) << (G.Lp - 4u)) | (i >> 4);
    if (!G.tile_stamp[tile]) {
        G.tile_stamp[tile] = 1u;
        G.tile_list[G.n_tile_list++] = tile;
        const uint32_t reach = (((G.qf.defl_max * 280u) >> 8) >> 4) + 2u;
        const uint32_t tx0 = ll_plate_x_lo(i & ~15u, G.qf.plate_su), ty0 = ll_plate_x_lo(j & ~15u, G.qf.plate_sv);
        const uint32_t tx1 = ll_plate_x_lo((i | 15u) + 1u, G.qf.plate_su), ty1 = ll_plate_x_lo((j | 15u) + 1u, G.qf.plate_sv);
        const uint32_t cx0 = (tx0 > reach ? tx0 - reach : 0u) >> G.cs, cy0 = (ty0 > reach ? ty0 - reach : 0u) >> G.cs;
        uint32_t cx1 = (tx1 + reach) >> G.cs, cy1 = (ty1 + reach) >> G.cs;
        if (cx1 >= G.U) cx1 = G.U - 1u;
        if (cy1 >= G.V) cy1 = G.V - 1u;
        for (uint32_t cv = cy0; cv <= cy1 && cv < G.V; cv++)
            for (uint32_t cu = cx0; cu <= cx1 && cu < G.U; cu++) {
                const uint32_t col = cv * G.U + cu;
                if (G.col_flag[col] & LL_COL_REFR) ll_mark_col(col, LL_COL_PLATECHK);
            }
    }
}

static void ll_project_plate(void) {
    for (uint32_t k = 0; k < G.n_pqueue; k++) {
        const uint32_t t = G.plate_queue[k];
        G.plate_flag[t] = 0u;
        ll_project_texel(t);
    }
    G.n_pqueue = 0u;
}

/* ── Layer 3: active list, bounded query, commit ───────────────────────────────────────────────── */

#define LL_AUDITED_MASK UINT64_C(0x7FFFFFFFFFFFFFFF)

static inline uint64_t ll_audited_from_sample(const uint32_t s3[3]) {
    return (uint64_t)(s3[0] & 0x3FFFFFFFu) | ((uint64_t)(s3[1] & 0xFFFu) << 30) | ((uint64_t)(s3[2] & 1u) << 42)
         | ((uint64_t)((s3[1] >> 12) & 0xFFu) << 43) | ((uint64_t)(s3[1] >> 20) << 51);
}

static inline int ll_obs_is_vacuum(const uint32_t *p) {
    return ((p[0] ^ LL_VACUUM_WORD) | (p[1] ^ LL_VACUUM_WORD) | (p[2] ^ LL_VACUUM_WORD) | (p[3] ^ LL_VACUUM_WORD)) == 0u;
}

static inline int ll_col_visible(uint32_t cu, uint32_t cv) {
    const uint32_t x0 = cu << G.cs, y0 = cv << G.cs;
    return x0 < G.vis[2] && x0 + G.bc > G.vis[0] && y0 < G.vis[3] && y0 + G.bc > G.vis[1];
}

static uint32_t g_n_stale;

static void ll_build_active(void) {
    if (g_n_stale) {   /* held columns that the visible rectangle now covers */
        for (uint32_t cv = 0; cv < G.V; cv++) {
            for (uint32_t cu = 0; cu < G.U; cu++) {
                const uint32_t col = cv * G.U + cu;
                if (!G.col_stale[col] || !ll_col_visible(cu, cv)) continue;
                G.col_stale[col] = 0u; g_n_stale--;
                const uint32_t x0 = cu << G.cs, y0 = cv << G.cs;
                for (uint32_t py = 0; py < G.bc && y0 + py < G.H; py++) {
                    uint8_t *row = G.cause + (uint64_t)(y0 + py) * G.W + x0;
                    for (uint32_t px = 0; px < G.bc && x0 + px < G.W; px++) row[px] |= LL_C_STALE;
                }
                ll_mark_col(col, 0u);
            }
        }
    }
    G.n_active = 0u;
    for (uint32_t k = 0; k < G.n_scan; k++) {
        const uint32_t col = G.col_scan[k];
        const uint32_t cu = col % G.U, cv = col / G.U;
        const uint32_t flags = G.col_flag[col];
        const uint32_t x0 = cu << G.cs, y0 = cv << G.cs;
        const int visible = ll_col_visible(cu, cv);
        if (!visible) {
            if (!G.col_stale[col]) { G.col_stale[col] = 1u; g_n_stale++; G.st.deferred_tiles++; }
        }
        const uint32_t check = flags & (LL_COL_PLATECHK | LL_COL_DEPCHK);
        for (uint32_t py = 0; py < G.bc && y0 + py < G.H; py++) {
            const uint64_t rowa = (uint64_t)(y0 + py) * G.W + x0;
            for (uint32_t px = 0; px < G.bc && x0 + px < G.W; px++) {
                const uint32_t addr = (uint32_t)(rowa + px);
                uint32_t c = G.cause[addr];
                if (!visible) { G.cause[addr] = 0u; continue; }
                if (!c && !check) continue;
                if (check || ((c & (LL_C_PSMOOTH | LL_C_PSHOCK)) && !(c & (LL_C_CELL | LL_C_STALE)))) {
                    const uint32_t *p = G.obs + (uint64_t)addr * 4u;
                    uint64_t plo; uint32_t phi9, trit;
                    ll_c16_fields(p, &plo, &phi9, &trit);
                    G.st.wake_candidates++;
                    const uint32_t mask = (uint32_t)(plo >> 43) & 0xFFu;
                    const uint32_t khat = (uint32_t)(plo >> 51) & 0xFFFu;
                    const uint32_t dep = (uint32_t)(plo >> 30) & 0xFFFu;
                    if (!(c & (LL_C_CELL | LL_C_STALE)) && (mask != 0u || khat == 0u)) c &= ~(uint32_t)(LL_C_PSMOOTH | LL_C_PSHOCK);
                    if ((flags & LL_COL_PLATECHK) && (mask & G.sector_dirty)) c |= LL_C_PSHOCK;
                    if ((flags & LL_COL_DEPCHK) && ((plo >> 42) & 1u) && ((G.dep_dirty[dep >> 3] >> (dep & 7u)) & 1u)) c |= LL_C_DEP;
                }
                G.cause[addr] = (uint8_t)c;
                if (c) G.active[G.n_active++] = addr;
            }
        }
    }
    /* observers that were awake and are not woken again: settle a tracked value exactly, or sleep */
    for (uint32_t k = 0; k < G.n_prev; k++) {
        const uint32_t addr = G.prev_active[k];
        if (G.cause[addr]) continue;
        const uint32_t *p = G.obs + (uint64_t)addr * 4u;
        uint64_t plo; uint32_t phi9, trit;
        ll_c16_fields(p, &plo, &phi9, &trit);
        if (trit == LL_N3A_PHASE_TRACK) {
            G.cause[addr] = LL_C_SETTLE;
            G.active[G.n_active++] = addr;
        } else if (trit != LL_N3A_SLEEP) {
            uint32_t nw[4];
            ll_c16_pack(nw, plo, phi9, LL_N3A_SLEEP);
            ll_put_obs(addr, nw);
        }
    }
}

static inline void ll_present_pixel(uint32_t addr, uint32_t x, uint32_t y, uint64_t aud) {
    if (x < G.prect[0]) G.prect[0] = x;
    if (y < G.prect[1]) G.prect[1] = y;
    if (x + 1u > G.prect[2]) G.prect[2] = x + 1u;
    if (y + 1u > G.prect[3]) G.prect[3] = y + 1u;
    if (G.fb) {
        uint8_t *px = G.fb + (uint64_t)addr * 4u;
        px[0] = (uint8_t)LL_GAMMA[aud & 1023u];
        px[1] = (uint8_t)LL_GAMMA[(aud >> 10) & 1023u];
        px[2] = (uint8_t)LL_GAMMA[(aud >> 20) & 1023u];
        px[3] = 255u;
    }
}

static uint32_t g_fb_changed;

/* the byte a ten-bit channel shows. a settled query that already works in the code of the display says so at init. */
static uint32_t g_coded;
static inline uint8_t ll_shown(uint32_t v) { return (uint8_t)(g_coded ? v >> 2 : LL_GAMMA[v]); }

/* Rewind and restore: the present buffer is a function of the observer record alone. */
static void ll_fb_sync(uint32_t addr) {
    const uint32_t *p = G.obs + (uint64_t)addr * 4u;
    uint8_t *px = G.fb + (uint64_t)addr * 4u;
    uint8_t v[4] = { 0u, 0u, 0u, 0u };
    if (!ll_obs_is_vacuum(p)) {
        const uint32_t rgb = (p[0] & LL_MANT_MASK) | ((p[1] & 0x7Fu) << 23);
        v[0] = ll_shown(rgb & 1023u);
        v[1] = ll_shown((rgb >> 10) & 1023u);
        v[2] = ll_shown((rgb >> 20) & 1023u);
        v[3] = 255u;
    }
    if (((uint32_t)(px[0] ^ v[0]) | (uint32_t)(px[1] ^ v[1]) | (uint32_t)(px[2] ^ v[2]) | (uint32_t)(px[3] ^ v[3])) == 0u) return;
    px[0] = v[0]; px[1] = v[1]; px[2] = v[2]; px[3] = v[3];
    const uint32_t x = addr % G.W, y = addr / G.W;
    if (x < G.prect[0]) G.prect[0] = x;
    if (y < G.prect[1]) G.prect[1] = y;
    if (x + 1u > G.prect[2]) G.prect[2] = x + 1u;
    if (y + 1u > G.prect[3]) G.prect[3] = y + 1u;
    g_fb_changed++;
}

LL_API uint32_t ll_framebuffer_rebuild(void) {
    if (!G.ready || G.in_frame || !G.fb) return 0u;
    G.prect[0] = G.W; G.prect[1] = G.H; G.prect[2] = 0u; G.prect[3] = 0u;
    g_fb_changed = 0u;
    if (LL_IS_SETTLED) {
        for (uint32_t r = 0; r < G.rows && !LL_IS_BYTES; r++) for (uint32_t x = 0; x < G.W; x++) {
            const uint64_t a = (uint64_t)r * G.W + x; const uint32_t v = G.row_set[r] ? G.obs[a] : 0u; uint8_t *q = G.fb + a * 4u;
            const uint8_t is[4] = { ll_shown(v & 1023u), ll_shown((v >> 10) & 1023u), ll_shown((v >> 20) & 1023u), v & LL_SEEN ? 255u : 0u };
            g_fb_changed += q[0] != is[0] || q[1] != is[1] || q[2] != is[2] || q[3] != is[3];
            for (int i = 0; i < 4; i++) q[i] = is[i];
        }
        G.prect[0] = 0u; G.prect[1] = 0u; G.prect[2] = G.W; G.prect[3] = G.H;
        return g_fb_changed;
    }
    const uint64_t px = (uint64_t)G.W * G.H;
    for (uint64_t a = 0; a < px; a++) ll_fb_sync((uint32_t)a);
    return g_fb_changed;
}

/* Column-coherent batch query cache: for active pixels sharing one fine column (cu, cv),
 * every cell-invariant shading term (all SOFT/SOLID slabs, zero-lens CONIC shards, and
 * level-4 scattering lobes) is computed once per column from its 256-byte contiguous fine
 * cells, producing bit-exact LlSample values identical to llq_observe. */
typedef struct {
    uint8_t  s, regime, dynamic, sigma, eta, lens, vlev, alpha0;
    uint8_t  cov2, le[3], tau[3], pad;
    int8_t   nu, nv, qa, qb, qc, qd, qe, qf;
    uint32_t sh[3];
    uint32_t t[3];
    int32_t  eta_nu, eta_nv;
    uint32_t lobe_amb[3];
    uint32_t lobe_dep;
} LlColSlab;

typedef struct {
    uint32_t  cu, cv, n_occ;
    LlColSlab sl[LL_SLABS];
} LlColCache;

static void ll_col_cache_load(LlColCache *col, uint32_t cu, uint32_t cv) {
    const LlQueryFrame *fr = &G.qf;
    const uint32_t *cells = G.cells;
    const uint32_t base = (fr->fine_off + ((cv * fr->fine_u + cu) << 3)) * 8u;
    const uint32_t u4 = cu >> fr->lobe_shift, v4 = cv >> fr->lobe_shift;
    col->cu = cu; col->cv = cv; col->n_occ = 0u;
    for (uint32_t s = 0u; s < LL_SLABS; s++) {
        const uint32_t o = base + (s << 3);
        const uint32_t regime = (cells[o + 7u] >> 4) & 3u;
        if (regime == 0u) continue;
        LlColSlab *cs = &col->sl[col->n_occ++];
        const uint32_t m0 = cells[o] & 0x7FFFFFu, m1 = cells[o + 1u] & 0x7FFFFFu;
        const uint32_t m2 = cells[o + 2u] & 0x7FFFFFu, m3 = cells[o + 3u] & 0x7FFFFFu;
        const uint32_t m4 = cells[o + 4u] & 0x7FFFFFu, m5 = cells[o + 5u] & 0x7FFFFFu;
        const uint32_t m6 = cells[o + 6u] & 0x7FFFFFu;
        const uint32_t eta = m2 & 255u, sigma = (m2 >> 8) & 255u, lens = (m2 >> 16) & 15u;
        const uint32_t vlev = ((m1 >> 16) & 127u) >> 4;
        const int32_t nu = llq_sext8(m3), nv = llq_sext8(m3 >> 8);
        const uint32_t amp = (m0 >> 16) & 127u;
        cs->s = (uint8_t)s; cs->regime = (uint8_t)regime;
        cs->sigma = (uint8_t)sigma; cs->eta = (uint8_t)eta;
        cs->lens = (uint8_t)lens; cs->vlev = (uint8_t)vlev;
        cs->alpha0 = (uint8_t)(m0 & 255u);
        cs->cov2 = (uint8_t)(amp * 2u + (amp >> 6));
        cs->nu = (int8_t)nu; cs->nv = (int8_t)nv;
        cs->qa = (int8_t)llq_sext8(m4); cs->qb = (int8_t)llq_sext8(m4 >> 8);
        cs->qc = (int8_t)llq_sext8(m5); cs->qd = (int8_t)llq_sext8(m5 >> 8);
        cs->qe = (int8_t)llq_sext8(m6); cs->qf = (int8_t)llq_sext8(m6 >> 8);
        cs->le[0] = (uint8_t)((m3 >> 16) & 31u);
        cs->le[1] = (uint8_t)((m4 >> 16) & 31u);
        cs->le[2] = (uint8_t)((m5 >> 16) & 31u);
        cs->tau[0] = (uint8_t)((m0 >> 8) & 255u);
        cs->tau[1] = (uint8_t)(m1 & 255u);
        cs->tau[2] = (uint8_t)((m1 >> 8) & 255u);
        cs->dynamic = (regime == 2u && lens != 0u) ? 1u : 0u;
        if (!cs->dynamic) {
            const int32_t nz = (int32_t)LLQ_NZ[(uint32_t)(nu * nu + nv * nv) >> 7];
            const uint32_t fres = eta != 0u ? (10u + ((245u * LLQ_POW5[nz]) >> 8)) : 0u;
            const int32_t ndh = llq_clampi(llq_asr(nu * fr->halfv[0] + nv * fr->halfv[1] + nz * fr->halfv[2], 7u), 0, 127);
            const int32_t ndl = llq_clampi(llq_asr(nu * fr->light[0] + nv * fr->light[1] + nz * fr->light[2], 7u), 0, 127);
            const uint32_t lobe = (LLQ_SPEC[vlev * 128u + (uint32_t)ndh] * LLQ_GAIN[vlev]) >> 8;
            const uint32_t et = (uint32_t)llq_clampi(127 - nv, 0, 254);
            for (int c = 0; c < 3; c++) {
                uint32_t env = (fr->env_lo[c] * (254u - et) + fr->env_hi[c] * et) / 254u;
                uint32_t shv = (fres * (env + ((fr->key[c] * lobe) >> 8))) >> 8;
                shv += (sigma * (((fr->key[c] >> 2) * (uint32_t)ndl) >> 7)) >> 8;
                shv += (uint32_t)cs->le[c] * 2048u;
                cs->sh[c] = llq_minu(shv, 65535u);
                uint32_t tv = LLQ_EXP2[cs->tau[c]];
                if (regime == 2u) tv = (tv * (255u - fres)) / 255u;
                cs->t[c] = tv;
            }
            cs->eta_nu = (int32_t)eta * nu;
            cs->eta_nv = (int32_t)eta * nv;
        }
        if (sigma != 0u) {
            const uint32_t lo = (fr->lobe_shift == 0u
                ? (fr->lobe_off + (((v4 * fr->lobe_u + u4) << 3) | s))
                : (fr->lobe_off + (s * fr->lobe_v + v4) * fr->lobe_u + u4)) * 8u;
            const uint32_t c0 = cells[lo] & 0x7FFFFFu, c2 = cells[lo + 2u] & 0x7FFFFFu;
            const uint32_t calpha = c0 & 255u, csigma = (c2 >> 8) & 255u;
            for (int c = 0; c < 3; c++) {
                const uint32_t amb = (calpha * (((csigma * (fr->key[c] >> 4)) >> 8)
                    + ((cells[lo + 3u + (uint32_t)c] >> 16) & 31u) * 2048u)) >> 8;
                cs->lobe_amb[c] = llq_minu(amb, 65535u);
            }
            cs->lobe_dep = G.hil4[(s << 8) | (v4 << 4) | u4] & 0xFFFu;
        }
    }
}

static LlSample ll_observe_col(const LlQueryFrame *fr, const uint32_t *plate, const LlColCache *col,
                               uint32_t x, uint32_t y) {
    const uint32_t cs = fr->cell_shift;
    const uint32_t bcm = (1u << cs) - 1u;
    const int32_t xq = 2 * (int32_t)(x & bcm) - (int32_t)bcm;
    const int32_t yq = 2 * (int32_t)(y & bcm) - (int32_t)bcm;
    uint32_t tr = 65535u, tg = 65535u, tb = 65535u;
    uint32_t lr = 0u, lg = 0u, lb = 0u;
    int32_t du = 0, dv = 0;
    uint32_t steps = 8u, flags = 0u, matter = 0u;
    const LlColSlab *amb_sl = (const LlColSlab *)0;
    uint32_t wr = 0u, wg = 0u, wb = 0u;

    for (uint32_t k = 0u; k < col->n_occ; k++) {
        const LlColSlab *sl = &col->sl[k];
        uint32_t cov;
        if (sl->regime == 3u) {
            cov = 255u;
        } else if (sl->regime == 1u) {
            const int32_t c = (int32_t)sl->alpha0 + llq_asr((int32_t)sl->qd * xq + (int32_t)sl->qe * yq, cs - 1u);
            cov = (uint32_t)llq_clampi(c, 0, 255);
        } else {
            const int32_t bc = (int32_t)(bcm + 1u);
            const int32_t q = (int32_t)sl->qa * xq * xq + (int32_t)sl->qb * xq * yq + (int32_t)sl->qc * yq * yq
                            + bc * ((int32_t)sl->qd * xq + (int32_t)sl->qe * yq) + bc * bc * (int32_t)sl->qf;
            cov = q <= 0 ? (uint32_t)sl->cov2 : 0u;
        }
        if (cov == 0u) continue;
        matter = 1u;
        if (sl->regime == 2u) flags |= LLQ_SHARP;

        if (!sl->dynamic) {
            if (cov == 255u) {
                lr += (tr * sl->sh[0]) >> 16;
                lg += (tg * sl->sh[1]) >> 16;
                lb += (tb * sl->sh[2]) >> 16;
                if (sl->sigma != 0u && !amb_sl) {
                    const uint32_t csig = (255u * (uint32_t)sl->sigma) >> 8;
                    wr = (tr >> 8) * csig; wg = (tg >> 8) * csig; wb = (tb >> 8) * csig;
                    amb_sl = sl;
                }
                tr = (tr * sl->t[0]) >> 16;
                tg = (tg * sl->t[1]) >> 16;
                tb = (tb * sl->t[2]) >> 16;
            } else {
                const uint32_t inv_cov = (255u - cov) * 65535u;
                lr += (tr * ((cov * sl->sh[0]) / 255u)) >> 16;
                lg += (tg * ((cov * sl->sh[1]) / 255u)) >> 16;
                lb += (tb * ((cov * sl->sh[2]) / 255u)) >> 16;
                if (sl->sigma != 0u && !amb_sl) {
                    const uint32_t csig = (cov * (uint32_t)sl->sigma) >> 8;
                    wr = (tr >> 8) * csig; wg = (tg >> 8) * csig; wb = (tb >> 8) * csig;
                    amb_sl = sl;
                }
                tr = (tr * ((inv_cov + cov * sl->t[0]) / 255u)) >> 16;
                tg = (tg * ((inv_cov + cov * sl->t[1]) / 255u)) >> 16;
                tb = (tb * ((inv_cov + cov * sl->t[2]) / 255u)) >> 16;
            }
            if (sl->eta != 0u) {
                du += llq_asr((int32_t)cov * sl->eta_nu, 13u);
                dv += llq_asr((int32_t)cov * sl->eta_nv, 13u);
            }
        } else {
            const int32_t bc = (int32_t)(bcm + 1u);
            const int32_t gx = 2 * (int32_t)sl->qa * xq + (int32_t)sl->qb * yq + bc * (int32_t)sl->qd;
            const int32_t gy = (int32_t)sl->qb * xq + 2 * (int32_t)sl->qc * yq + bc * (int32_t)sl->qe;
            const uint32_t lens = sl->lens;
            const int32_t nu = llq_clampi((int32_t)sl->nu + (lens > 1u ? llq_asr(gx, lens - 1u) : gx), -127, 127);
            const int32_t nv = llq_clampi((int32_t)sl->nv + (lens > 1u ? llq_asr(gy, lens - 1u) : gy), -127, 127);
            const int32_t nz = (int32_t)LLQ_NZ[(uint32_t)(nu * nu + nv * nv) >> 7];
            const uint32_t fres = sl->eta != 0u ? (10u + ((245u * LLQ_POW5[nz]) >> 8)) : 0u;
            const int32_t ndh = llq_clampi(llq_asr(nu * fr->halfv[0] + nv * fr->halfv[1] + nz * fr->halfv[2], 7u), 0, 127);
            const int32_t ndl = llq_clampi(llq_asr(nu * fr->light[0] + nv * fr->light[1] + nz * fr->light[2], 7u), 0, 127);
            const uint32_t lobe = (LLQ_SPEC[(uint32_t)sl->vlev * 128u + (uint32_t)ndh] * LLQ_GAIN[sl->vlev]) >> 8;
            const uint32_t et = (uint32_t)llq_clampi(127 - nv, 0, 254);
            const uint32_t sigma = sl->sigma;
            const uint32_t inv_cov = (255u - cov) * 65535u;
            if (sigma != 0u && !amb_sl) {
                const uint32_t csig = (cov * sigma) >> 8;
                wr = (tr >> 8) * csig; wg = (tg >> 8) * csig; wb = (tb >> 8) * csig;
                amb_sl = sl;
            }
            {
                uint32_t env = (fr->env_lo[0] * (254u - et) + fr->env_hi[0] * et) / 254u;
                uint32_t sh = (fres * (env + ((fr->key[0] * lobe) >> 8))) >> 8;
                sh += (sigma * (((fr->key[0] >> 2) * (uint32_t)ndl) >> 7)) >> 8;
                sh += (uint32_t)sl->le[0] * 2048u;
                sh = llq_minu(sh, 65535u);
                lr += (tr * ((cov * sh) / 255u)) >> 16;
                uint32_t t = (LLQ_EXP2[sl->tau[0]] * (255u - fres)) / 255u;
                tr = (tr * ((inv_cov + cov * t) / 255u)) >> 16;
            }
            {
                uint32_t env = (fr->env_lo[1] * (254u - et) + fr->env_hi[1] * et) / 254u;
                uint32_t sh = (fres * (env + ((fr->key[1] * lobe) >> 8))) >> 8;
                sh += (sigma * (((fr->key[1] >> 2) * (uint32_t)ndl) >> 7)) >> 8;
                sh += (uint32_t)sl->le[1] * 2048u;
                sh = llq_minu(sh, 65535u);
                lg += (tg * ((cov * sh) / 255u)) >> 16;
                uint32_t t = (LLQ_EXP2[sl->tau[1]] * (255u - fres)) / 255u;
                tg = (tg * ((inv_cov + cov * t) / 255u)) >> 16;
            }
            {
                uint32_t env = (fr->env_lo[2] * (254u - et) + fr->env_hi[2] * et) / 254u;
                uint32_t sh = (fres * (env + ((fr->key[2] * lobe) >> 8))) >> 8;
                sh += (sigma * (((fr->key[2] >> 2) * (uint32_t)ndl) >> 7)) >> 8;
                sh += (uint32_t)sl->le[2] * 2048u;
                sh = llq_minu(sh, 65535u);
                lb += (tb * ((cov * sh) / 255u)) >> 16;
                uint32_t t = (LLQ_EXP2[sl->tau[2]] * (255u - fres)) / 255u;
                tb = (tb * ((inv_cov + cov * t) / 255u)) >> 16;
            }
            if (sl->eta != 0u) {
                du += llq_asr((int32_t)(cov * (uint32_t)sl->eta) * nu, 13u);
                dv += llq_asr((int32_t)(cov * (uint32_t)sl->eta) * nv, 13u);
            }
        }
        if ((tr | tg | tb) == 0u) { steps = (uint32_t)sl->s + 1u; break; }
    }

    uint32_t dep = 0u, has_dep = 0u;
    if (amb_sl) {
        steps++;
        lr += (wr * amb_sl->lobe_amb[0]) >> 16;
        lg += (wg * amb_sl->lobe_amb[1]) >> 16;
        lb += (wb * amb_sl->lobe_amb[2]) >> 16;
        dep = amb_sl->lobe_dep;
        has_dep = 1u;
    }

    uint32_t mask = 0u, khat = 0u;
    if ((tr | tg | tb) != 0u) {
        const int32_t dm = (int32_t)fr->defl_max;
        uint32_t er, eg, eb;
        uint32_t fx = x, fy = y;
        du = llq_clampi(du, -dm, dm);
        dv = llq_clampi(dv, -dm, dm);
        if (du == 0 && dv == 0) {
            const uint32_t t = llq_plate_index(fr, x, y) * 4u;
            er = (plate[t] & 0xFFFu) ^ fr->e0[0];
            eg = (plate[t + 1u] & 0xFFFu) ^ fr->e0[1];
            eb = (plate[t + 2u] & 0xFFFu) ^ fr->e0[2];
            steps += 1u;
        } else {
            const int32_t wmax = (int32_t)fr->width - 1, hmax = (int32_t)fr->height - 1;
            uint32_t px, py, t;
            px = (uint32_t)llq_clampi((int32_t)x + llq_asr(llq_asr(du * (int32_t)fr->disp[0], 8u), 4u), 0, wmax);
            py = (uint32_t)llq_clampi((int32_t)y + llq_asr(llq_asr(dv * (int32_t)fr->disp[0], 8u), 4u), 0, hmax);
            t = llq_plate_index(fr, px, py);
            er = (plate[t * 4u] & 0xFFFu) ^ fr->e0[0];
            mask |= 1u << llq_plate_sector(fr, t);
            px = (uint32_t)llq_clampi((int32_t)x + llq_asr(llq_asr(du * (int32_t)fr->disp[1], 8u), 4u), 0, wmax);
            py = (uint32_t)llq_clampi((int32_t)y + llq_asr(llq_asr(dv * (int32_t)fr->disp[1], 8u), 4u), 0, hmax);
            fx = px; fy = py;
            t = llq_plate_index(fr, px, py);
            eg = (plate[t * 4u + 1u] & 0xFFFu) ^ fr->e0[1];
            mask |= 1u << llq_plate_sector(fr, t);
            px = (uint32_t)llq_clampi((int32_t)x + llq_asr(llq_asr(du * (int32_t)fr->disp[2], 8u), 4u), 0, wmax);
            py = (uint32_t)llq_clampi((int32_t)y + llq_asr(llq_asr(dv * (int32_t)fr->disp[2], 8u), 4u), 0, hmax);
            t = llq_plate_index(fr, px, py);
            eb = (plate[t * 4u + 2u] & 0xFFFu) ^ fr->e0[2];
            mask |= 1u << llq_plate_sector(fr, t);
            steps += 3u;
            flags |= LLQ_MULTI;
        }
        {
            const uint32_t pm = (1u << fr->floor_period_shift) - 1u;
            const uint32_t line = ((fx & pm) < 2u || (fy & pm) < 2u) ? 1u : 0u;
            const uint32_t chk = ((fx >> fr->floor_period_shift) ^ (fy >> fr->floor_period_shift)) & 1u;
            const uint32_t ar = line != 0u ? fr->floor_line[0] : (chk != 0u ? fr->floor_a[0] : fr->floor_b[0]);
            const uint32_t ag = line != 0u ? fr->floor_line[1] : (chk != 0u ? fr->floor_a[1] : fr->floor_b[1]);
            const uint32_t ab = line != 0u ? fr->floor_line[2] : (chk != 0u ? fr->floor_a[2] : fr->floor_b[2]);
            const uint32_t kr = (tr * ar) / 255u, kg = (tg * ag) / 255u, kb = (tb * ab) / 255u;
            lr += (kr * er) >> 8;
            lg += (kg * eg) >> 8;
            lb += (kb * eb) >> 8;
            khat = ((kr * 15u + 65534u) / 65535u) | (((kg * 15u + 65534u) / 65535u) << 4)
                 | (((kb * 15u + 65534u) / 65535u) << 8);
        }
    }

    LlSample out;
    out.w0 = llq_minu(lr >> 6, 1023u) | (llq_minu(lg >> 6, 1023u) << 10) | (llq_minu(lb >> 6, 1023u) << 20) | flags;
    out.w1 = dep | (mask << 12) | (khat << 20);
    out.w2 = has_dep | (steps << 1) | (matter << 5) | ((tr >> 8) << 8) | ((tg >> 8) << 16) | ((tb >> 8) << 24);
    return out;
}

/* Commits one active observer. s3 == 0: the query runs here. Returns the Layer-2 records read. */
static uint32_t ll_commit_one(uint32_t addr, const uint32_t *s3, LlColCache *col) {
    const uint32_t cause = G.cause[addr];
    const uint32_t x = addr % G.W, y = addr / G.W;
    uint32_t *p = G.obs + (uint64_t)addr * 4u;
    uint64_t plo; uint32_t phi9, trit;
    ll_c16_fields(p, &plo, &phi9, &trit);
    const int vacuum = ll_obs_is_vacuum(p);
    const uint64_t aud_old = plo & LL_AUDITED_MASK;
    const uint32_t age = (phi9 >> 3) & 7u;
    const uint32_t etag = G.etag;   /* 1..7: an observed record never equals the vacuum record */
    uint32_t nw[4];
    G.st.woken++;

    if (cause == LL_C_PSMOOTH && !vacuum && ((aud_old >> 43) & 0xFFu) == 0u && age < LL_TRACK_REFRESH) {
        uint32_t ch[3] = { (uint32_t)aud_old & 1023u, (uint32_t)(aud_old >> 10) & 1023u, (uint32_t)(aud_old >> 20) & 1023u };
        if (ch[0] < 1023u && ch[1] < 1023u && ch[2] < 1023u) {
            /* PHASE_TRACK: register-level advance R += k * dE from the texel's own delta field */
            const uint32_t *tp = G.plate + (uint64_t)llq_plate_index(&G.qf, x, y) * 4u;
            for (int c = 0; c < 3; c++) {
                const int32_t de = llq_sext8(tp[c] >> 12);
                const uint32_t k4 = (uint32_t)(aud_old >> (51 + 4 * c)) & 15u;
                const uint32_t mag = (k4 * (uint32_t)(de < 0 ? -de : de) * 4u + 7u) / 15u;
                const int32_t v = (int32_t)ch[c] + (de < 0 ? -(int32_t)mag : (int32_t)mag);
                ch[c] = (uint32_t)ll_clamp32(v, 0, 1023);
            }
            const uint64_t aud = (aud_old & ~UINT64_C(0x3FFFFFFF)) | ch[0] | ((uint64_t)ch[1] << 10) | ((uint64_t)ch[2] << 20);
            ll_c16_pack(nw, aud | (UINT64_C(1) << 63), 0u | ((age + 1u) << 3) | (etag << 6), LL_N3A_PHASE_TRACK);
            ll_put_obs(addr, nw);
            ll_present_pixel(addr, x, y, aud);
            G.st.track_advances++;
            G.st.query_steps += 1u;
            return 1u;
        }
    }

    uint32_t s[3];
    if (s3) { s[0] = s3[0]; s[1] = s3[1]; s[2] = s3[2]; }
    else if (col) {
        const uint32_t cu = x >> G.cs, cv = y >> G.cs;
        if (cu != col->cu || cv != col->cv) ll_col_cache_load(col, cu, cv);
        const LlSample q = ll_observe_col(&G.qf, G.plate, col, x, y);
        s[0] = q.w0; s[1] = q.w1; s[2] = q.w2;
    } else {
        const LlSample q = llq_observe(&G.qf, G.cells, G.plate, G.hil4, x, y);
        s[0] = q.w0; s[1] = q.w1; s[2] = q.w2;
    }
    const uint64_t aud = ll_audited_from_sample(s);
    uint32_t dr = 0;
    for (int c = 0; c < 3; c++) {
        const int32_t a = (int32_t)((aud >> (10 * c)) & 1023u), b = (int32_t)((aud_old >> (10 * c)) & 1023u);
        const uint32_t d = (uint32_t)(a > b ? a - b : b - a);
        if (d > dr) dr = d;
    }
    const int disc = vacuum || (s[0] & (LLQ_SHARP | LLQ_MULTI)) || dr >= LL_SHOCK_DELTA;
    const uint32_t ent = disc ? 15u : (ll_bitlen32(dr) > 15u ? 15u : ll_bitlen32(dr));
    ll_c16_pack(nw, aud | ((uint64_t)(ent & 1u) << 63), (ent >> 1) | (etag << 6), disc ? LL_N3A_DISCONTINUITY : LL_N3A_DELTA_OBSERVE);
    if ((nw[0] ^ p[0]) | (nw[1] ^ p[1]) | (nw[2] ^ p[2]) | (nw[3] ^ p[3])) ll_put_obs(addr, nw);
    if (vacuum || aud != aud_old) { G.st.changed_queries++; ll_present_pixel(addr, x, y, aud); }
    const uint32_t steps = (s[2] >> 1) & 15u;
    G.st.query_steps += steps;
    G.st.query_count++;
    if (steps > G.st.max_steps) G.st.max_steps = steps;
    if (steps > G.hdr.max_steps) G.hdr.max_steps = (uint16_t)steps;
    if (s[0] & LLQ_SHARP) G.st.sharp_queries++;
    else if (s[2] & 32u) G.st.soft_queries++;
    return steps;
}

LL_API uint32_t ll_active_count(void) { return G.n_active; }
LL_API const uint32_t *ll_active_list(void) { return G.active; }

LL_API uint32_t ll_observe_batch(uint32_t first, uint32_t count) {
    if (!G.ready || !G.in_frame || first >= G.n_active) return 0u;
    if (count > G.n_active - first) count = G.n_active - first;
    LlColCache col;
    col.cu = 0xFFFFFFFFu; col.cv = 0xFFFFFFFFu; col.n_occ = 0u;
    uint32_t mx = 0;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t st = ll_commit_one(G.active[first + i], 0, &col);
        if (st > mx) mx = st;
    }
    return mx;
}

LL_API void ll_commit_batch(uint32_t first, uint32_t count, const uint32_t *samples) {
    if (!G.ready || !G.in_frame || first >= G.n_active || !samples) return;
    if (count > G.n_active - first) count = G.n_active - first;
    for (uint32_t i = 0; i < count; i++) ll_commit_one(G.active[first + i], samples + (uint64_t)i * 3u, 0);
}

LL_API void ll_query_pixel(uint32_t x, uint32_t y, uint32_t *out3) {
    if (!G.ready || LL_IS_SETTLED || x >= G.W || y >= G.H) { out3[0] = 0u; out3[1] = 0u; out3[2] = 0u; return; }
    const LlSample q = llq_observe(&G.qf, G.cells, G.plate, G.hil4, x, y);
    out3[0] = q.w0; out3[1] = q.w1; out3[2] = q.w2;
}

/* ── The settled lattice: observers of an external law ─────────────────────────────────────────── */

/* CRC-17 is linear over GF(2). A settled record carries three 10-bit radiances and that it has them, so its parity is the
 * XOR of four table words. */
static void ll_settled_tables(void) {
    for (uint32_t v = 0; v < 1024u; v++) {
        for (uint32_t c = 0; c < 3u; c++) g_settled_crc[c][v] = ll_crc17_c16((uint64_t)v << (10u * c), 0u, 0u) << 6;
        g_settled_crc[3][v] = ll_crc17_c16((uint64_t)(v & 1u) << 63, v >> 1, 0u) << 6;
    }
}

static void ll_settled_chain(void) {
    static const uint8_t chain_key[16] = { 'l', 'i', 'q', 'u', 'i', 'd', 'l', 'i', 'g', 'h', 't', '.', 'c', 'h', 'n', '0' };
    uint8_t msg[128], out[16];
    ll_copy(msg, &G.hdr, 128u);   /* bytes [120, 128) still hold the previous chain value */
    ll_siphash24_128(chain_key, msg, 128u, out);
    G.hdr.chain = ll_load64(out);
}

static void ll_settled_open(void) {
    G.in_frame = 1;
    G.hdr.frame_epoch++;
    G.hdr.flags = 0u; G.hdr.max_steps = 0u;
    G.hdr.woken = 0u; G.hdr.patch_observers = 0u; G.hdr.patch_cells = 0u; G.hdr.patch_plate = 0u;
    G.st.woken = 0u; G.st.query_count = 0u; G.st.changed_queries = 0u;
    G.prect[0] = G.W; G.prect[1] = G.H; G.prect[2] = 0u; G.prect[3] = 0u;
    ll_zero(G.row_span, (uint64_t)G.rows * 8u);
}

static void ll_settled_close(void) {
    G.hdr.woken = (uint32_t)G.st.woken;
    G.in_frame = 0;
}

LL_API int32_t ll_settled_row(uint32_t y) {
    if (!LL_IS_SETTLED || y >= G.H) return -1;
    const uint32_t s = y >> G.stl;
    if (s % G.lanes != G.lane) return -1;
    return (int32_t)(((s / G.lanes) << G.stl) | (y & ((1u << G.stl) - 1u)));
}

/* gives up rows y0 to y1: another instance holds them now, or their samples no longer stand. they have none until they are written again */
LL_API void ll_settled_forget(uint32_t y0, uint32_t y1) {
    for (uint32_t y = y0; y < y1; y++) {
        const int32_t row = ll_settled_row(y);
        if (row >= 0 && G.row_set[row]) { G.row_set[row] = 0u; G.row_count[row] = 0u; G.row_stale[row] = 1u; }
    }
}
/* the columns of row y that changed in the frame that last closed, or in the one that is open. 0 when none did */
LL_API int32_t ll_settled_span(uint32_t y, uint32_t *out2) {
    const int32_t row = ll_settled_row(y);
    if (row < 0 || !G.row_span[row][1]) return 0;
    out2[0] = G.row_span[row][0]; out2[1] = G.row_span[row][1];
    return 1;
}

/* a count goes with every change: the difference of the open word times an odd number that belongs to its column, modulo
 * 2^32. an odd number has an inverse, so no observer can change alone without the count of its row showing it. */
#define LL_COLUMN UINT32_C(0x3C6EF362)                          /* even, so a column's key x * LL_COLUMN + 1 is odd, and no change of one observer is lost on it */
static uint32_t ll_settled_recount(uint32_t r) {
    const uint32_t *p = G.obs + (uint64_t)r * G.W;
    uint32_t n = 0u;
    if (!G.row_set[r]) return 0u;
    for (uint32_t x = 0; x < G.W; x++) n += p[x] * (x * LL_COLUMN + 1u);
    return n;
}

LL_API uint32_t ll_settle_run(uint32_t x0, uint32_t y, uint32_t n, const uint32_t *rgb10) {
    const int32_t row = ll_settled_row(y);
    if (!G.in_frame || row < 0 || x0 >= G.W || !rgb10) return 0u;
    if (n > G.W - x0) n = G.W - x0;
    const uint64_t first = (uint64_t)(uint32_t)row * G.W + x0;
    uint32_t *p = G.obs + first;
    uint8_t *px = G.fb && !LL_IS_BYTES ? G.fb + first * 4u : (uint8_t *)0;                      /* or the open words are the pixels */
    const uint32_t held = LL_HELD, seen = LL_SEEN;
    uint32_t i = 0u, changed = 0u, count = 0u, lo = n, hi = 0u;
    if (!G.row_set[row]) {                                      /* the first samples of a row, or the first since it was given up */
        G.row_set[row] = 1u;
        ll_zero(G.obs + (uint64_t)(uint32_t)row * G.W, (uint64_t)G.W * 4u);
        if (px) ll_zero(G.fb + (uint64_t)(uint32_t)row * G.W * 4u, (uint64_t)G.W * 4u);
    }
#if defined(__clang__) || (defined(__GNUC__) && __GNUC__ >= 12)
    if (g_coded || !px) {                                       /* eight observers at a time */
        typedef uint32_t u4 __attribute__((vector_size(16)));
        typedef uint64_t l2 __attribute__((vector_size(16)));
        const u4 none = { 0u, 0u, 0u, 0u }, on = { 4u * LL_COLUMN, 4u * LL_COLUMN, 4u * LL_COLUMN, 4u * LL_COLUMN };
        u4 key = { x0 * LL_COLUMN + 1u, (x0 + 1u) * LL_COLUMN + 1u, (x0 + 2u) * LL_COLUMN + 1u, (x0 + 3u) * LL_COLUMN + 1u }, sum = none, same = none, from[2] = { none, none }, to[2] = { none, none };
        uint32_t woken = 0u;
        for (; i + 8u <= n; i += 8u, key += on + on) {
            u4 v, w, was, were;
            __builtin_memcpy(&v, rgb10 + i, 16); __builtin_memcpy(&w, rgb10 + i + 4u, 16); __builtin_memcpy(&was, p + i, 16); __builtin_memcpy(&were, p + i + 4u, 16);
            v = (v & held) | seen; w = (w & held) | seen;
            const u4 d = v - was, e = w - were; const l2 any = (l2)(d | e);
            if (!(any[0] | any[1])) continue;                  /* these observers already hold their samples: 0 writes */
            __builtin_memcpy(p + i, &v, 16); __builtin_memcpy(p + i + 4u, &w, 16);
            sum += d * key + e * (key + on); same -= (u4)(d == none) + (u4)(e == none);
            if (!woken) { lo = i; from[0] = d; from[1] = e; }
            woken += 8u; hi = i + 8u; to[0] = d; to[1] = e;
            if (px) for (int k = 0; k < 2; k++) { const u4 z = k ? w : v, o = ((z >> 2) & 255u) | ((z >> 4) & 0xFF00u) | ((z >> 6) & 0xFF0000u) | 0xFF000000u; __builtin_memcpy(px + 4u * (uint64_t)(i + 4u * (uint32_t)k), &o, 16); }
        }
        changed = woken - (same[0] + same[1] + same[2] + same[3]); count = sum[0] + sum[1] + sum[2] + sum[3];
        if (changed) { for (int k = 0; !from[k >> 2][k & 3]; k++) lo++; for (int k = 7; !to[k >> 2][k & 3]; k--) hi--; }
    }
#endif
    for (; i < n; i++) {
        const uint32_t v = (rgb10[i] & held) | seen, d = v - p[i];
        if (!d) continue;                                       /* this observer already holds its sample: 0 writes */
        p[i] = v; count += d * ((x0 + i) * LL_COLUMN + 1u);
        if (px) { uint8_t *q = px + (uint64_t)i * 4u; q[0] = ll_shown(v & 1023u); q[1] = ll_shown((v >> 10) & 1023u); q[2] = ll_shown((v >> 20) & 1023u); q[3] = 255u; }
        if (!changed++) lo = i;
        hi = i + 1u;
    }
    G.st.query_count += n; G.st.woken += changed; G.st.changed_queries += changed;
    G.hdr.patch_observers += changed;
    if (changed) {
        uint32_t *span = G.row_span[row];
        G.row_count[row] += count; G.row_stale[row] = 1u;
        if (!span[1] || x0 + lo < span[0]) span[0] = x0 + lo;
        if (x0 + hi > span[1]) span[1] = x0 + hi;
        if (x0 + lo < G.prect[0]) G.prect[0] = x0 + lo;
        if (x0 + hi > G.prect[2]) G.prect[2] = x0 + hi;
        if (y < G.prect[1]) G.prect[1] = y;
        if (y + 1u > G.prect[3]) G.prect[3] = y + 1u;
    }
    return changed;
}

/* the seal is taken when it is asked for: the rows that changed since the last one give their records, and the envelope
 * closes over the sums. a row whose count does not follow from its observers was written by something else, and the seal is refused. */
LL_API int32_t ll_settled_seal(void) {
    if (!G.ready || !LL_IS_SETTLED || G.in_frame) return 0;
    for (uint32_t r = 0; r < G.rows; r++) if (ll_settled_recount(r) != G.row_count[r]) return 0;
    for (uint32_t r = 0; r < G.rows; r++) {
        if (!G.row_stale[r]) continue;
        uint32_t is[4] = { 0u, 0u, 0u, 0u }, d[4];
        if (G.row_set[r]) ll_settled_row_sum(is, ll_surface_row(r), G.obs + (uint64_t)r * G.W);
        for (int k = 0; k < 4; k++) { d[k] = ll_mod31((int64_t)is[k] - (int64_t)G.row_sum[r][k]); G.row_sum[r][k] = is[k]; }
        ll_points_add(&G.sum_obs, d);
        G.row_stale[r] = 0u;
    }
    if (G.sealed_epoch == G.hdr.frame_epoch) return 1;          /* no frame has closed since */
    G.sealed_epoch = G.hdr.frame_epoch;
    G.hdr.sum_obs[0] = G.sum_obs.lo; G.hdr.sum_obs[1] = G.sum_obs.hi;
    ll_settled_chain();
    ll_seal_commit(1);
    return 1;
}

/* Rows held by this lane whose observers differ from the given samples (one word per pixel of the whole row). */
LL_API uint32_t ll_settled_audit_row(uint32_t y, const uint32_t *rgb10) {
    const int32_t row = ll_settled_row(y);
    if (row < 0 || !rgb10) return 0u;
    const uint32_t *p = G.obs + (uint64_t)(uint32_t)row * G.W;
    uint32_t bad = 0u;
    if (!G.row_set[row]) return G.W;
    for (uint32_t x = 0; x < G.W; x++) bad += p[x] != ((rgb10[x] & LL_HELD) | LL_SEEN);
    return bad;
}

/* the record of one observer of this lane as it stands in the seal: four words with parity */
LL_API int32_t ll_settled_words(uint32_t x, uint32_t y, uint32_t *out4) {
    const int32_t row = ll_settled_row(y);
    if (row < 0 || x >= G.W || !out4) return 0;
    ll_settled_record(G.row_set[row] ? G.obs[(uint64_t)(uint32_t)row * G.W + x] : 0u, out4);
    return ll_carrier16_check(out4);
}

/* ── Frame protocol ────────────────────────────────────────────────────────────────────────────── */

LL_API uint32_t ll_frame_begin(uint32_t world_ticks) {
    if (!G.ready || G.in_frame) return 0u;
    if (LL_IS_SETTLED) { ll_settled_open(); return 0u; }
    G.in_frame = 1;
    ll_n2_open(world_ticks);
    G.hdr.frame_epoch++;
    G.etag = (uint32_t)((uint64_t)G.hdr.frame_epoch % 7u) + 1u;
    G.hdr.flags = 0u;
    G.hdr.max_steps = 0u;
    G.hdr.woken = 0u; G.hdr.patch_observers = 0u; G.hdr.patch_cells = 0u; G.hdr.patch_plate = 0u;
    G.st.woken = 0u; G.st.query_steps = 0u; G.st.query_count = 0u; G.st.wake_candidates = 0u;
    G.st.cells_changed = 0u; G.st.plate_changed = 0u; G.st.sharp_queries = 0u; G.st.soft_queries = 0u;
    G.st.changed_queries = 0u; G.st.track_advances = 0u; G.st.deferred_tiles = 0u;
    G.st.deposit_updates = 0u; G.st.entities_moving = 0u;
    G.prect[0] = G.W; G.prect[1] = G.H; G.prect[2] = 0u; G.prect[3] = 0u;
    for (uint32_t t = 0; t < world_ticks; t++) ll_world_step();
    G.frame_ticks = world_ticks;
    ll_fold_all();
    ll_project_plate();
    ll_build_active();
    return G.n_active;
}

LL_API void ll_frame_end(void) {
    if (!G.ready || !G.in_frame) return;
    if (LL_IS_SETTLED) { ll_settled_close(); return; }
    for (uint32_t k = 0; k < G.n_active; k++) G.cause[G.active[k]] = 0u;
    for (uint32_t k = 0; k < G.n_scan; k++) G.col_flag[G.col_scan[k]] &= (uint8_t)(LL_COL_OCC | LL_COL_REFR);
    G.n_scan = 0u;
    for (uint32_t k = 0; k < G.n_tile_list; k++) G.tile_stamp[G.tile_list[k]] = 0u;
    G.n_tile_list = 0u;
    ll_zero(G.dep_dirty, sizeof G.dep_dirty);
    G.sector_dirty = 0u;
    G.nc_suppress_wake = 0u;
    { uint32_t *t = G.prev_active; G.prev_active = G.active; G.active = t; }
    G.n_prev = G.n_active; G.n_active = 0u;

    ll_n2_close();
    G.hdr.world_tick = G.world_tick;
    G.hdr.woken = (uint32_t)G.st.woken;
    G.hdr.sum_obs[0] = G.sum_obs.lo; G.hdr.sum_obs[1] = G.sum_obs.hi;
    G.hdr.sum_cell[0] = G.sum_cell.lo; G.hdr.sum_cell[1] = G.sum_cell.hi;
    G.hdr.sum_plate[0] = G.sum_plate.lo; G.hdr.sum_plate[1] = G.sum_plate.hi;
    {
        static const uint8_t chain_key[16] = { 'l', 'i', 'q', 'u', 'i', 'd', 'l', 'i', 'g', 'h', 't', '.', 'c', 'h', 'n', '0' };
        uint8_t msg[128], out[16];
        ll_copy(msg, &G.hdr, 128u);   /* bytes [120, 128) still hold the previous chain value */
        ll_siphash24_128(chain_key, msg, 128u, out);
        G.hdr.chain = ll_load64(out);
    }
    ll_seal_commit(1);
    for (int k = 0; k < 4; k++) G.st.n3a[k] = G.hdr.n3a_count[k];
    G.st.ring_frames = G.ring_frames;
    G.st.ring_bytes_used = G.ring_hi - G.ring_lo;
    G.st.xor_blocks_in_use = G.xb_in_use;
    G.st.freelist_fragments = G.fl_n;
    if ((uint64_t)G.xb_in_use * (LL_XB_CARRIERS * 16u) > G.st.bytes_xor_blocks_peak)
        G.st.bytes_xor_blocks_peak = (uint64_t)G.xb_in_use * (LL_XB_CARRIERS * 16u);
    G.in_frame = 0;
}

LL_API const LiquidLightFrameHeader *ll_frame_header(void) { return &G.hdr; }

LL_API void ll_set_visible_rect(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1) {
    if (!G.ready || LL_IS_SETTLED) return;
    if (x1 > G.W) x1 = G.W;
    if (y1 > G.H) y1 = G.H;
    if (x0 > x1) x0 = x1;
    if (y0 > y1) y0 = y1;
    G.vis[0] = x0; G.vis[1] = y0; G.vis[2] = x1; G.vis[3] = y1;
}

LL_API uint8_t *ll_framebuffer(void) { return G.fb; }
LL_API uint32_t ll_present_rect(uint32_t which) { return which < 4u ? G.prect[which] : 0u; }

/* ── Audit: full recompute against the persistent lattice ──────────────────────────────────────── */

static uint32_t ll_audit_one(uint32_t addr, const uint32_t s3[3]) {
    const uint32_t *p = G.obs + (uint64_t)addr * 4u;
    uint64_t plo; uint32_t phi9, trit;
    ll_c16_fields(p, &plo, &phi9, &trit);
    const uint64_t aud_old = plo & LL_AUDITED_MASK, aud_new = ll_audited_from_sample(s3);
    if (ll_obs_is_vacuum(p)) return 1u;
    if (trit == LL_N3A_PHASE_TRACK) {
        uint32_t res = 0;
        for (int c = 0; c < 3; c++) {
            const int32_t a = (int32_t)((aud_new >> (10 * c)) & 1023u), b = (int32_t)((aud_old >> (10 * c)) & 1023u);
            const uint32_t d = (uint32_t)(a > b ? a - b : b - a);
            if (d > res) res = d;
        }
        G.audit[0]++;
        if (res > G.audit[1]) G.audit[1] = res;
        if (res > LL_TRACK_EPSILON) G.audit[2]++;
        return ((aud_old ^ aud_new) >> 30) != 0u ? 1u : 0u;
    }
    return aud_old != aud_new ? 1u : 0u;
}

LL_API uint32_t ll_audit_rows(uint32_t y0, uint32_t y1) {
    if (!G.ready || LL_IS_SETTLED) return 0xFFFFFFFFu;
    if (y1 > G.H) y1 = G.H;
    uint32_t bad = 0;
    for (uint32_t y = y0; y < y1; y++) {
        for (uint32_t x = 0; x < G.W; x++) {
            if (G.col_stale[(y >> G.cs) * G.U + (x >> G.cs)]) { G.audit[3]++; continue; }
            const LlSample q = llq_observe(&G.qf, G.cells, G.plate, G.hil4, x, y);
            const uint32_t s[3] = { q.w0, q.w1, q.w2 };
            bad += ll_audit_one(y * G.W + x, s);
        }
    }
    return bad;
}

LL_API uint32_t ll_audit_rows_external(uint32_t y0, uint32_t y1, const uint32_t *samples) {
    if (!G.ready || !samples || LL_IS_SETTLED) return 0xFFFFFFFFu;
    if (y1 > G.H) y1 = G.H;
    uint32_t bad = 0;
    for (uint32_t y = y0; y < y1; y++) {
        for (uint32_t x = 0; x < G.W; x++) {
            if (G.col_stale[(y >> G.cs) * G.U + (x >> G.cs)]) { G.audit[3]++; continue; }
            bad += ll_audit_one(y * G.W + x, samples + ((uint64_t)(y - y0) * G.W + x) * 3u);
        }
    }
    return bad;
}

LL_API uint32_t ll_audit_info(uint32_t which) { return which < 4u ? G.audit[which] : 0u; }
LL_API void ll_audit_reset(void) { G.audit[0] = 0u; G.audit[1] = 0u; G.audit[2] = 0u; G.audit[3] = 0u; }

LL_API int32_t ll_observer_read(uint32_t address, uint32_t *out_rgb10, uint32_t *out_n3a) {
    *out_rgb10 = 0u; *out_n3a = 0u;
    if (!G.ready || (uint64_t)address >= (uint64_t)G.W * (LL_IS_SETTLED ? G.rows : G.H)) return 0;
    if (LL_IS_SETTLED) { *out_rgb10 = G.row_set[address / G.W] ? ll_settled_sample(G.obs[address]) : 0u; return 1; }
    const uint32_t *p = G.obs + (uint64_t)address * 4u;
    if (!ll_carrier16_check(p)) return 0;   /* fail closed: outputs stay zero */
    uint64_t plo; uint32_t phi9, trit;
    ll_c16_fields(p, &plo, &phi9, &trit);
    *out_rgb10 = (uint32_t)plo & 0x3FFFFFFFu;
    *out_n3a = trit;
    return 1;
}

LL_API uint32_t *ll_observer_words(void) { return G.obs; }
LL_API uint32_t *ll_cell_words(void) { return G.cells; }
LL_API uint32_t *ll_plate_words(void) { return G.plate; }

/* ── N2 involutory rewind ──────────────────────────────────────────────────────────────────────── */

static uint64_t g_folded_at_anchor;

static void ll_post_rewind(void) {
    ll_dirty_discard();
    G.sum_obs.lo = G.hdr.sum_obs[0]; G.sum_obs.hi = G.hdr.sum_obs[1];
    G.sum_cell.lo = G.hdr.sum_cell[0]; G.sum_cell.hi = G.hdr.sum_cell[1];
    G.sum_plate.lo = G.hdr.sum_plate[0]; G.sum_plate.hi = G.hdr.sum_plate[1];
    G.n_prev = 0u; G.n_active = 0u;
    const uint64_t px = (uint64_t)G.W * G.H;
    for (uint64_t a = 0; a < px; a++) {
        if ((G.obs[a * 4u + 3u] >> 4) & 3u) G.prev_active[G.n_prev++] = (uint32_t)a;
        else if (ll_obs_is_vacuum(G.obs + a * 4u)) {   /* returned to never-observed: its column is held again */
            const uint32_t col = (uint32_t)((a / G.W) >> G.cs) * G.U + (uint32_t)((a % G.W) >> G.cs);
            if (!G.col_stale[col]) { G.col_stale[col] = 1u; g_n_stale++; }
        }
    }
    for (uint32_t cv = 0; cv < G.V; cv++) for (uint32_t cu = 0; cu < G.U; cu++) ll_column_refresh(cu, cv);
    for (int k = 0; k < 4; k++) G.st.n3a[k] = G.hdr.n3a_count[k];
    G.st.ring_frames = G.ring_frames;
    G.st.ring_bytes_used = G.ring_hi - G.ring_lo;
    G.st.xor_blocks_in_use = G.xb_in_use;
    G.st.freelist_fragments = G.fl_n;
    G.st.entities = G.n_ent;
}

LL_API int32_t ll_anchor(void) {
    if (!G.ready || G.in_frame) return -1;
    if (G.hdr.n3a_count[1] | G.hdr.n3a_count[2] | G.hdr.n3a_count[3]) return -2;
    if (G.n_queue | G.n_pqueue) return -3;
    G.ring_lo = 0u; G.ring_hi = 0u; G.ring_head = 0u; G.ring_frames = 0u;
    ll_xb_release_all(0);
    G.n_ev = 0u;
    G.ev_mark_prev = 0u;
    G.hdr.flags |= LL_FRAME_ANCHOR;
    ll_seal_commit(0);
    G.anchor_hdr = G.hdr;
    G.anchor_seal = G.seal;
    G.anchor_tick = G.world_tick;
    g_folded_at_anchor = G.st.folded_frames;
    G.n_prev = 0u;
    G.st.ring_frames = 0u; G.st.ring_bytes_used = 0u;
    G.st.xor_blocks_in_use = G.xb_in_use;
    G.st.freelist_fragments = G.fl_n;
    return 0;
}

static int32_t ll_undo_frame_inner(void) {
    if (G.ring_frames == 0u) return 0;
    LlRingFrame f;
    const uint64_t off = G.ring_off[G.ring_head + G.ring_frames - 1u];
    ll_ring_read_frame(off, &f);
    ll_ring_apply(off, &f, 0);
    ll_world_rewind_to(f.tick_before, f.ev_mark);
    G.ev_mark_prev = f.ev_mark;
    G.hdr = f.prev_hdr;
    G.seal = f.prev_seal;
    G.ring_hi = off;
    G.ring_frames--;
    if (G.ring_frames == 0u) { G.ring_lo = 0u; G.ring_hi = 0u; G.ring_head = 0u; }
    return 1;   /* the caller runs ll_post_rewind */
}

/* After a rewind the present rectangle bounds the present-buffer pixels the rewind changed. */
LL_API int32_t ll_undo_frame(void) {
    if (!G.ready || G.in_frame) return -1;
    G.prect[0] = G.W; G.prect[1] = G.H; G.prect[2] = 0u; G.prect[3] = 0u;
    const int32_t rc = ll_undo_frame_inner();
    if (rc == 1) ll_post_rewind();
    return rc;
}

LL_API int32_t ll_unfold_to_anchor(void) {
    if (!G.ready || G.in_frame) return -1;
    int32_t n = 0;
    G.prect[0] = G.W; G.prect[1] = G.H; G.prect[2] = 0u; G.prect[3] = 0u;
    while (G.ring_frames > 0u) { if (ll_undo_frame_inner() != 1) return -1; n++; }
    int settled = n == 0;   /* one post-rewind pass serves the whole unfold */
    const uint64_t folded = G.st.folded_frames - g_folded_at_anchor;
    if (folded > 0u || G.xb_in_use > 0u) {
        ll_xb_release_all(1);
        ll_world_rewind_to(G.anchor_tick, 0u);
        G.ev_mark_prev = 0u;
        G.hdr = G.anchor_hdr;
        G.seal = G.anchor_seal;
        G.st.folded_frames = g_folded_at_anchor;
        ll_post_rewind();
        settled = 1;
        n += (int32_t)folded;
    } else if (G.n_ev > 0u || G.world_tick != G.anchor_tick) {
        /* boundary events that no frame has absorbed yet (a deposit, a launch, an added entity) */
        ll_world_rewind_to(G.anchor_tick, 0u);
        G.ev_mark_prev = 0u;
        ll_post_rewind();
        settled = 1;
    }
    if (!settled) ll_post_rewind();
    return n;
}

/* ── Verification of Layer 2 against Layer 1 ───────────────────────────────────────────────────── */

LL_API uint32_t ll_verify_layer2(void) {
    if (!G.ready) return 0xFFFFFFFFu;
    uint32_t bad = 0, tmp[8];
    LlCellFields f;
    for (uint32_t i = 0; i < G.n_fine; i++) {
        ll_fields_from_acc(&G.acc[i], &f);
        bad += (uint32_t)ll_cell_changed(G.lvl_off[G.Lu] + i, &f, tmp);
    }
    for (uint32_t level = G.Lu; level-- > 0u;) {
        for (uint32_t s = 0; s < G.lvl_s[level]; s++)
            for (uint32_t v = 0; v < G.lvl_v[level]; v++)
                for (uint32_t u = 0; u < G.lvl_u[level]; u++) {
                    ll_fields_from_children(level, u, v, s, &f);
                    bad += (uint32_t)ll_cell_changed(ll_cell_index(level, u, v, s), &f, tmp);
                }
    }
    for (uint32_t t = 0; t < G.T; t++) {
        const uint32_t *p = G.plate + (uint64_t)t * 4u;
        for (int c = 0; c < 3; c++) {
            const uint32_t ti = G.pacc[t].tl[c] >> 8;
            uint64_t e = ((uint64_t)G.qf.e0[c] * LLQ_EXP2[ti > 255u ? 255u : ti]) >> 16;
            e += ((uint64_t)G.qf.e0[c] * G.pacc[t].flux) >> 12;
            if (e > 4095u) e = 4095u;
            if ((uint32_t)e != ((p[c] & 0xFFFu) ^ G.qf.e0[c])) { bad++; break; }
        }
    }
    return bad;
}

LL_API void *ll_debug_ptr(uint32_t which) {
    return which == 0u ? (void *)G.acc : which == 1u ? (void *)G.pacc : which == 2u ? (void *)G.ent
         : which == 3u ? (void *)G.hil4 : which == 4u ? (void *)&G.qf : (void *)0;
}
LL_API uint64_t ll_debug_bytes(uint32_t which) {
    return which == 0u ? (uint64_t)G.n_fine * sizeof(LlAcc) : which == 1u ? (uint64_t)G.T * sizeof(LlPlateAcc)
         : which == 2u ? (uint64_t)G.n_ent * sizeof(LlEntity) : which == 3u ? 2048u * 4u
         : which == 4u ? (uint64_t)sizeof(LlQueryFrame) : 0u;
}
LL_API void ll_rebuild_accumulators(void) {
    if (!G.ready || G.in_frame) return;
    ll_zero(G.acc, (uint64_t)G.n_fine * sizeof(LlAcc));
    ll_zero(G.pacc, (uint64_t)G.T * sizeof(LlPlateAcc));
    for (uint32_t i = 0; i < G.n_ent; i++) ll_deposit_entity(&G.ent[i], +1);
    ll_dirty_discard();
}

LL_API void ll_naive_transmittance(uint32_t x, uint32_t y, uint32_t *out3) {
    uint32_t t[3] = { 65535u, 65535u, 65535u };
    if (G.ready && x < G.W && y < G.H) {
        const int64_t px = (int64_t)x * 16 + 8, py = (int64_t)y * 16 + 8;
        for (uint32_t i = 0; i < G.n_ent; i++) {
            const LlEntity *e = &G.ent[i];
            LlShape sh;
            ll_entity_shape(e, &sh);
            const int64_t dx = px - sh.cu, dy = py - sh.cv;
            const int64_t a1 = (int64_t)sh.p2[1] * dx - (int64_t)sh.p2[0] * dy;
            const int64_t a2 = -(int64_t)sh.p1[1] * dx + (int64_t)sh.p1[0] * dy;
            const int64_t det = (int64_t)sh.p1[0] * sh.p2[1] - (int64_t)sh.p1[1] * sh.p2[0];
            if (a1 * a1 + a2 * a2 > det * det) continue;
            const LlMaterial *m = &G.mat[e->material & 15u];
            int32_t nu = sh.nu, nv = sh.nv;
            if (sh.droplet && m->lens) {   /* sphere: the lateral normal is the offset over the radius */
                nu = ll_clamp32((int32_t)((dx * 127) / (int64_t)sh.r_eff), -127, 127);
                nv = ll_clamp32((int32_t)((dy * 127) / (int64_t)sh.r_eff), -127, 127);
            }
            const uint32_t nz = LLQ_NZ[(uint32_t)(nu * nu + nv * nv) >> 7];
            const uint32_t fres = m->eta ? (10u + ((245u * LLQ_POW5[nz]) >> 8)) : 0u;
            const uint32_t cov = sh.amp * 2u + (sh.amp >> 6);
            for (int c = 0; c < 3; c++) {
                const uint32_t tm = (LLQ_EXP2[m->tau[c]] * (255u - fres)) / 255u;
                t[c] = (t[c] * (((255u - cov) * 65535u + cov * tm) / 255u)) >> 16;
            }
        }
    }
    out3[0] = t[0]; out3[1] = t[1]; out3[2] = t[2];
}

LL_API void ll_bench_seal_commit(uint32_t reps) {
    if (!G.ready || G.in_frame) return;
    for (uint32_t i = 0; i < reps; i++) ll_seal_commit(0);
}

LL_API uint64_t ll_bench_carrier_tags(uint32_t reps) {
    LlU128 acc = { 0u, 0u };
    if (!G.ready) return 0u;
    const uint64_t px = (uint64_t)G.W * G.H;
    for (uint32_t i = 0; i < reps; i++) {
        const uint64_t a = ((uint64_t)i * UINT64_C(2654435761)) % px;
        ll_u128_add(&acc, ll_tag128(G.key_obs[0], G.key_obs[1], a, G.obs + a * 4u));
    }
    return acc.lo ^ acc.hi;
}

LL_API void ll_negative_control(uint32_t which) {
    if (which == LL_NC_SUPPRESS_WAKE) G.nc_suppress_wake = 1u;
    else if (which == LL_NC_LEAK_BLOCK) {
        /* move every ring frame into the XOR blocks first, so that a block exists to be kept */
        while (!G.in_frame && G.ring_frames > 0u) ll_ring_fold_oldest();
        G.nc_leak_block = 1u;
    }
    else if (which == LL_NC_SKIP_FOLD) G.nc_skip_fold = 1u;
}

/* ── Reference scene: a glass of water on the reference surface ────────────────────────────────── */

static uint32_t ll_atan2_phase(int64_t y, int64_t x) {
    if (x == 0 && y == 0) return 0u;
    uint32_t quad;
    int64_t ax, ay;
    if (x >= 0 && y >= 0) { quad = 0u; ax = x; ay = y; }
    else if (x < 0 && y >= 0) { quad = 1u; ax = y; ay = -x; }
    else if (x < 0 && y < 0) { quad = 2u; ax = -x; ay = -y; }
    else { quad = 3u; ax = -y; ay = x; }
    uint32_t lo = 0u, hi = 256u;
    while (hi - lo > 1u) {
        const uint32_t mid = (lo + hi) / 2u;
        if (ay * (int64_t)LL_SIN1024[(mid + 256u) & 1023u] - ax * (int64_t)LL_SIN1024[mid] >= 0) lo = mid; else hi = mid;
    }
    return (quad * 256u + lo) * (LL_PHASE_M / 1024u);
}

static void ll_scene_defaults(void) {
    static const LlMaterial glass = { { 2u, 1u, 2u }, 90u, 0u, 4u, 0u, { 0u, 0u, 0u }, { 6u, 5u, 6u }, 0u, { 0u, 0u } };
    static const LlMaterial water = { { 3u, 2u, 1u }, 120u, 24u, 30u, 1u, { 0u, 0u, 0u }, { 20u, 18u, 16u }, 8u, { 0u, 0u } };
    static const LlMaterial emit  = { { 8u, 8u, 8u }, 0u, 96u, 100u, 0u, { 12u, 12u, 12u }, { 0u, 0u, 0u }, 0u, { 0u, 0u } };
    const uint32_t mn = G.W < G.H ? G.W : G.H;
    uint32_t rg = (85u * mn) / 1000u;
    if (rg < 8u) rg = 8u;
    G.sc.cam_c = 12911; G.sc.cam_s = 10087;              /* camera pitch 38 degrees                   */
    G.sc.light_kx = 9216; G.sc.light_kz = 8192;           /* key light travels along (0.45, -0.80, 0.40) */
    G.sc.drop_ax[0][0] = 10879; G.sc.drop_ax[0][1] = 7537;
    G.sc.drop_ax[1][0] = 15352; G.sc.drop_ax[1][1] = -8389;
    G.sc.glass_r = (int32_t)(rg << 8);
    G.sc.glass_h = (int32_t)(((rg * 32u) / 10u) << 8);
    G.sc.glass_x = (int32_t)((G.W / 2u) << 8);
    G.sc.glass_z = 0;
    G.sc.v0_q8 = (int32_t)(((66u * G.H) / 100u) << 8);
    G.sc.slab_thick_q8 = (int32_t)((rg << 8) / 2u);
    G.sc.w_min_q8 = -3 * (int32_t)(rg << 8);
    G.sc.gravity_q8 = (int32_t)((rg << 8) / 160u);
    if (G.sc.gravity_q8 < 1) G.sc.gravity_q8 = 1;
    G.sc.ripple_amp_q8 = (int32_t)((rg << 8) / 40u);
    if (G.sc.ripple_amp_q8 < 64) G.sc.ripple_amp_q8 = 64;

    LlQueryFrame *q = &G.qf;
    q->width = G.W; q->height = G.H; q->cell_shift = G.cs;
    q->fine_u = G.U; q->fine_v = G.V; q->fine_off = G.lvl_off[G.Lu];
    q->lobe_u = G.lvl_u[LL_LOBE_LEVEL]; q->lobe_v = G.lvl_v[LL_LOBE_LEVEL]; q->lobe_off = G.lvl_off[LL_LOBE_LEVEL];
    q->lobe_shift = G.Lu - LL_LOBE_LEVEL;
    q->plate_bits = G.Lp;
    q->plate_su = (1u << (G.Lp + 16u)) / G.W;
    q->plate_sv = (1u << (G.Lp + 16u)) / G.H;
    q->e0[0] = 300u; q->e0[1] = 290u; q->e0[2] = 270u;
    q->light[0] = -57; q->light[1] = -49; q->light[2] = 103;
    q->halfv[0] = -30; q->halfv[1] = -26; q->halfv[2] = 121;
    q->key[0] = 200000u; q->key[1] = 190000u; q->key[2] = 170000u;
    q->env_lo[0] = 9000u; q->env_lo[1] = 9500u; q->env_lo[2] = 11000u;
    q->env_hi[0] = 30000u; q->env_hi[1] = 34000u; q->env_hi[2] = 42000u;
    q->floor_a[0] = 182u; q->floor_a[1] = 176u; q->floor_a[2] = 168u;
    q->floor_b[0] = 168u; q->floor_b[1] = 163u; q->floor_b[2] = 156u;
    q->floor_line[0] = 120u; q->floor_line[1] = 118u; q->floor_line[2] = 116u;
    q->floor_period_shift = ll_bitlen32(rg) < 4u ? 4u : ll_bitlen32(rg);
    q->disp[0] = 244u; q->disp[1] = 256u; q->disp[2] = 270u;
    q->defl_max = 512u;
    G.mat[0] = glass; G.mat[1] = water; G.mat[2] = emit;
}

static LlEntity *ll_entity_new(uint32_t kind, uint32_t material, int32_t x, int32_t y, int32_t z,
                               uint32_t radius_q4, uint32_t tilt, uint32_t azim) {
    LlEntity *e = &G.ent[G.n_ent++];
    ll_zero(e, sizeof *e);
    e->pos[0] = x; e->pos[1] = y; e->pos[2] = z;
    e->tilt = tilt % LL_PHASE_M; e->azim = azim % LL_PHASE_M;
    e->radius_q4 = (uint16_t)radius_q4;
    e->kind = (uint8_t)kind; e->material = (uint8_t)material;
    e->state = LL_ES_BONDED;
    return e;
}

LL_API int32_t ll_scene_glass_build(uint32_t n, uint64_t seed) {
    if (!G.ready || G.in_frame) return -1;
    if (n < 2u || n > G.cfg.max_entities - G.n_ent) return -2;
    if (!ll_event_room()) return -4;
    const int64_t c = G.sc.cam_c, s = G.sc.cam_s;
    const uint64_t rg = (uint64_t)G.sc.glass_r >> 8, hg = (uint64_t)G.sc.glass_h >> 8;
    uint32_t n_s = (n * 6u) / 10u;
    if (n_s < 1u) n_s = 1u;
    const uint32_t n_d = n - n_s;
    const uint64_t area = (804u * (2u * rg * hg + rg * rg)) >> 8;
    uint64_t rs = ll_isqrt64((area * 256u * 169u * 256u) / (100u * (uint64_t)n_s * 804u));
    if (rs < 2u) rs = 2u;
    if (rs > 16368u) rs = 16368u;
    const uint64_t vol = (804u * rg * rg * ((7u * hg) / 10u)) >> 8;
    uint64_t rd = n_d ? ll_icbrt64(((vol * 4096u * 600u) / 4189u) / n_d) : 2u;
    if (rd < 2u) rd = 2u;
    if (rd > 16368u) rd = 16368u;
    const uint32_t base_permille = (uint32_t)((1000u * rg) / (2u * hg + rg));
    const uint32_t first_id = G.n_ent;
    G.sc.seed = seed;
    G.sc.n_ripple = 0u;
    for (uint32_t i = 0; i < n_s; i++) {
        const uint64_t h = ll_splitmix64(seed ^ (UINT64_C(0x5348) << 40) ^ i), h2 = ll_splitmix64(h);
        const uint32_t phi = (uint32_t)((h >> 8) % LL_PHASE_M);
        const int64_t cph = ll_cos_phase(phi), sph = ll_sin_phase(phi);
        int64_t x, y, z, nx, ny, nz;
        if ((uint32_t)(((h & 1023u) * 1000u) >> 10) < base_permille) {
            const int64_t rho = ((int64_t)G.sc.glass_r * (int64_t)ll_isqrt64((h2 & 0xFFFFu) << 16)) >> 16;
            x = G.sc.glass_x + ((rho * cph) >> 14); y = (int64_t)(rs * 16u) / 8; z = G.sc.glass_z + ((rho * sph) >> 14);
            nx = 0; ny = 16384; nz = 0;
        } else {
            x = G.sc.glass_x + (((int64_t)G.sc.glass_r * cph) >> 14);
            y = ((int64_t)G.sc.glass_h * (int64_t)(h2 & 0xFFFFu)) >> 16;
            z = G.sc.glass_z + (((int64_t)G.sc.glass_r * sph) >> 14);
            nx = cph; ny = 0; nz = sph;
        }
        const int64_t n_u = nx, n_v = ll_fshr64(-(ny * c + nz * s), 14), n_zv = ll_fshr64(ny * s - nz * c, 14);
        const int64_t lat = (int64_t)ll_isqrt64((uint64_t)(n_u * n_u + n_v * n_v));
        LlEntity *e = ll_entity_new(LL_KIND_SHARD, 0u, (int32_t)x, (int32_t)y, (int32_t)z, (uint32_t)rs,
                                    ll_atan2_phase(lat, n_zv), ll_atan2_phase(n_v, n_u));
        ll_deposit_entity(e, +1);
    }
    for (uint32_t j = 0; j < n_d; j++) {
        const uint64_t h = ll_splitmix64(seed ^ (UINT64_C(0x4452) << 40) ^ j);
        const uint32_t u1 = (uint32_t)(h & 0xFFFFu), u2 = (uint32_t)((h >> 16) & 0xFFFFu);
        const uint32_t phi = (uint32_t)((h >> 32) % LL_PHASE_M);
        const int64_t rd_q8 = (int64_t)rd * 16;
        const int64_t rho_max = G.sc.glass_r > rd_q8 ? G.sc.glass_r - rd_q8 : 0;
        const int64_t rho = (rho_max * (int64_t)ll_isqrt64((uint64_t)u1 << 16)) >> 16;
        const int64_t fill = (7 * (int64_t)G.sc.glass_h) / 10;
        const int64_t span = fill > 2 * rd_q8 ? fill - 2 * rd_q8 : 0;
        const int64_t x = G.sc.glass_x + ((rho * ll_cos_phase(phi)) >> 14);
        const int64_t y = rd_q8 + ((span * u2) >> 16);
        const int64_t z = G.sc.glass_z + ((rho * ll_sin_phase(phi)) >> 14);
        LlEntity *e = ll_entity_new(LL_KIND_DROPLET, 1u, (int32_t)x, (int32_t)y, (int32_t)z, (uint32_t)rd, phi, 0u);
        if (u2 > 57672u) {
            e->flags |= LL_EF_RIPPLE;
            e->rest[0] = e->pos[0]; e->rest[1] = e->pos[1]; e->rest[2] = e->pos[2];
            G.sc.n_ripple++;
        }
        ll_deposit_entity(e, +1);
    }
    G.sc.n_shards = n_s; G.sc.n_drops = n_d;
    G.sc.glass_px = (uint32_t)(2u * rg * (uint64_t)(((int64_t)hg * c + 2 * (int64_t)rg * s) >> 14));
    {
        const int32_t a[2] = { (int32_t)first_id, (int32_t)n };
        ll_event_push(6u, a, 2);
    }
    G.st.entities = G.n_ent;
    return (int32_t)G.n_ent;
}

LL_API int32_t ll_scene_ripple(uint32_t on) {
    if (!G.ready || G.in_frame) return -1;
    on = on ? 1u : 0u;
    if (on == G.ripple_on) return 0;
    if (!ll_event_room()) return -4;
    const int32_t a[1] = { (int32_t)G.ripple_on };
    ll_event_push(1u, a, 1);
    G.ripple_on = on;
    return 0;
}

LL_API int32_t ll_scene_fracture(void) {
    if (!G.ready || G.in_frame) return -1;
    if (G.ripple_on || G.ripple_phase != 0u) return -2;
    if (!ll_event_room()) return -4;
    uint32_t n = 0;
    for (uint32_t i = 0; i < G.n_ent; i++) {
        LlEntity *e = &G.ent[i];
        if (e->state != LL_ES_BONDED) continue;
        int32_t imp[3]; uint32_t om;
        ll_fracture_impulse(i, e, imp, &om);
        e->vel[0] += imp[0]; e->vel[1] += imp[1]; e->vel[2] += imp[2];
        e->omega = om;
        e->state = LL_ES_BALLISTIC;
        e->flags |= LL_EF_FRACTURED;
        if (e->flags & LL_EF_RIPPLE) { e->rest[0] = 0; e->rest[1] = 0; e->rest[2] = 0; }
        n++;
    }
    ll_event_push(2u, 0, 0);
    return (int32_t)n;
}

LL_API int32_t ll_optics_set(uint32_t field, uint32_t index, int32_t value) {
    if (!G.ready || G.in_frame) return -1;
    if (G.hdr.frame_epoch != 0 || G.n_ent != 0u || G.n_queue != 0u || G.n_pqueue != 0u) return -2;   /* lattice is no longer vacuum */
    LlQueryFrame *q = &G.qf;
    const uint32_t uv = (uint32_t)value;
    switch (field) {
        case LL_OPT_E0:           if (index > 2u || uv > 4095u) return -3; q->e0[index] = uv; break;
        case LL_OPT_LIGHT:        if (index > 2u || value < -127 || value > 127) return -3; q->light[index] = value; break;
        case LL_OPT_HALF:         if (index > 2u || value < -127 || value > 127) return -3; q->halfv[index] = value; break;
        case LL_OPT_KEY:          if (index > 2u || uv > 1048575u) return -3; q->key[index] = uv; break;
        case LL_OPT_ENV_LO:       if (index > 2u || uv > 65535u) return -3; q->env_lo[index] = uv; break;
        case LL_OPT_ENV_HI:       if (index > 2u || uv > 65535u) return -3; q->env_hi[index] = uv; break;
        case LL_OPT_FLOOR_A:      if (index > 2u || uv > 255u) return -3; q->floor_a[index] = uv; break;
        case LL_OPT_FLOOR_B:      if (index > 2u || uv > 255u) return -3; q->floor_b[index] = uv; break;
        case LL_OPT_FLOOR_LINE:   if (index > 2u || uv > 255u) return -3; q->floor_line[index] = uv; break;
        case LL_OPT_FLOOR_PERIOD: if (uv < 2u || uv > 15u) return -3; q->floor_period_shift = uv; break;
        case LL_OPT_DISPERSION:   if (index > 2u || uv > 280u) return -3; q->disp[index] = uv; break;
        case LL_OPT_DEFL_MAX:     if (uv > 1024u) return -3; q->defl_max = uv; break;
        case LL_OPT_CAMERA:
            if (index == 0u) G.sc.cam_c = value; else if (index == 1u) G.sc.cam_s = value;
            else if (index == 2u) G.sc.v0_q8 = value; else if (index == 3u) G.sc.w_min_q8 = value;
            else if (index == 4u && value > 0) G.sc.slab_thick_q8 = value; else return -3;
            break;
        case LL_OPT_GRAVITY:      G.sc.gravity_q8 = value; break;
        case LL_OPT_SHADOW:       if (index == 0u) G.sc.light_kx = value; else if (index == 1u) G.sc.light_kz = value; else return -3; break;
        default: return -3;
    }
    return 0;
}

LL_API void ll_invalidate_rect(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1) {
    if (!G.ready || G.in_frame) return;
    if (x1 > G.W) x1 = G.W;
    if (y1 > G.H) y1 = G.H;
    if (x0 >= x1 || y0 >= y1) return;
    for (uint32_t cv = y0 >> G.cs; cv <= ((y1 - 1u) >> G.cs); cv++)
        for (uint32_t cu = x0 >> G.cs; cu <= ((x1 - 1u) >> G.cs); cu++) {
            const uint32_t i = cv * G.U + cu;
            if (!G.col_stale[i]) { G.col_stale[i] = 1u; g_n_stale++; }
        }
}

LL_API void ll_invalidate_all(void) { ll_invalidate_rect(0u, 0u, G.W, G.H); }

LL_API uint32_t ll_scene_info(uint32_t which) {
    return which == 0u ? G.sc.glass_px : which == 1u ? G.sc.n_shards : which == 2u ? G.sc.n_drops
         : which == 3u ? G.sc.n_ripple : which == 4u ? (uint32_t)G.world_tick : which == 5u ? G.ripple_phase : 0u;
}

/* ── Lifecycle ─────────────────────────────────────────────────────────────────────────────────── */

LL_API int32_t ll_init(void *arena, uint64_t arena_bytes, const LlConfig *cfg) {
    LlLayout L;
    if (!arena || !ll_layout(cfg, &L) || arena_bytes < L.total) return -1;
    ll_zero(&G, sizeof G);
    uint8_t *base = (uint8_t *)arena;
    G.cfg = *cfg;
    g_coded = 0u;
    if (LL_IS_SETTLED_CFG(cfg)) {
        G.settled = 1u;
        g_coded = (cfg->flags & LL_CFG_CODED) != 0u;
        G.lane = cfg->reserved & 255u;
        G.lanes = (cfg->reserved >> 8) & 255u ? (cfg->reserved >> 8) & 255u : 1u;
        G.stl = (cfg->reserved >> 16) & 15u ? (cfg->reserved >> 16) & 15u : 5u;
        G.rows = ll_stripe_rows(L.H, G.lane, G.lanes, G.stl);
        ll_settled_tables();
    }
    G.cfg.cell_shift = L.cs; G.cfg.plate_bits = L.Lp; G.cfg.max_entities = L.max_ent;
    G.W = L.W; G.H = L.H; G.cs = L.cs; G.bc = 1u << L.cs; G.U = L.U; G.V = L.V; G.Lu = L.Lu; G.Lp = L.Lp;
    G.T = L.T; G.n_cells = L.n_cells; G.n_fine = L.n_fine; G.n_tiles = L.n_tiles;
    for (uint32_t l = 0; l < LL_MAX_LEVELS; l++) {
        G.lvl_u[l] = L.lvl_u[l]; G.lvl_v[l] = L.lvl_v[l]; G.lvl_s[l] = L.lvl_s[l]; G.lvl_off[l] = L.lvl_off[l];
    }
    G.obs = (uint32_t *)(void *)(base + L.o_obs);
    if (!LL_IS_SETTLED) {
    G.cause = base + L.o_cause;
    G.active = (uint32_t *)(void *)(base + L.o_active_a);
    G.prev_active = (uint32_t *)(void *)(base + L.o_active_b);
    G.cells = (uint32_t *)(void *)(base + L.o_cells);
    G.cell_key = (uint64_t *)(void *)(base + L.o_cell_key);
    G.cell_flag = base + L.o_cell_flag;
    G.cell_queue = (uint32_t *)(void *)(base + L.o_cell_queue);
    G.acc = (LlAcc *)(void *)(base + L.o_acc);
    G.plate = (uint32_t *)(void *)(base + L.o_plate);
    G.pacc = (LlPlateAcc *)(void *)(base + L.o_pacc);
    G.plate_flag = base + L.o_plate_flag;
    G.plate_queue = (uint32_t *)(void *)(base + L.o_plate_queue);
    G.tile_stamp = base + L.o_tile_stamp;
    G.tile_list = (uint32_t *)(void *)(base + L.o_tile_list);
    G.col_flag = base + L.o_col_flag;
    G.col_stale = base + L.o_col_stale;
    G.col_scan = (uint32_t *)(void *)(base + L.o_col_scan);
    G.hil4 = (uint32_t *)(void *)(base + L.o_hil4);
    G.ent = (LlEntity *)(void *)(base + L.o_ent);
    G.ring = base + L.o_ring;
    G.ring_cap = L.ring_cap;
    G.xb_pool = base + L.o_xb_pool;
    G.xb_total = L.xb_total;
    for (int k = 0; k < 3; k++) { G.xb_tab[k] = (uint32_t *)(void *)(base + L.o_xb_tab[k]); G.xb_tab_n[k] = L.xb_n[k]; }
    G.fl = (LlFreeInterval *)(void *)(base + L.o_fl);
    G.fl_cap = L.fl_cap;
    }
    G.fb = (cfg->flags & (LL_CFG_FRAMEBUFFER | (LL_IS_SETTLED_CFG(cfg) ? LL_CFG_BYTES : 0u))) ? base + L.o_fb : (uint8_t *)0;

    const uint64_t px = (uint64_t)G.W * (LL_IS_SETTLED ? G.rows : G.H);
    if (LL_IS_SETTLED) {                                        /* no observer has a sample yet, and the seal of that is zero. a row is touched when it is first written */
        G.row_count = (uint32_t *)(void *)(base + L.o_count); G.row_sum = (uint32_t (*)[4])(void *)(base + L.o_sum); G.row_span = (uint32_t (*)[2])(void *)(base + L.o_span); G.row_stale = base + L.o_stale; G.row_set = base + L.o_set;
        ll_zero(G.row_count, (uint64_t)G.rows * 4u); ll_zero(G.row_sum, (uint64_t)G.rows * 16u); ll_zero(G.row_span, (uint64_t)G.rows * 8u); ll_zero(G.row_stale, G.rows); ll_zero(G.row_set, G.rows);
    } else for (uint64_t i = 0; i < px * 4u; i++) G.obs[i] = LL_VACUUM_WORD;
    if (!LL_IS_SETTLED) {
    ll_zero(G.cause, px);
    for (uint64_t i = 0; i < (uint64_t)G.n_cells * 8u; i++) G.cells[i] = LL_VACUUM_WORD;
    for (uint32_t l = 0; l <= G.Lu; l++) {
        for (uint32_t s = 0; s < G.lvl_s[l]; s++)
            for (uint32_t v = 0; v < G.lvl_v[l]; v++)
                for (uint32_t u = 0; u < G.lvl_u[l]; u++) {
                    const uint32_t idx = ll_cell_index(l, u, v, s);
                    const uint32_t w = l >= 3u ? (s << (l - 3u)) : s;
                    G.cell_key[idx] = ((uint64_t)l << 40) | ll_hilbert3_encode(u, v, w, l);
                    G.cell_flag[idx] = (uint8_t)(l << 4);
                }
    }
    ll_zero(G.acc, (uint64_t)G.n_fine * sizeof(LlAcc));
    for (uint64_t i = 0; i < (uint64_t)G.T * 4u; i++) G.plate[i] = LL_VACUUM_WORD;
    ll_zero(G.pacc, (uint64_t)G.T * sizeof(LlPlateAcc));
    ll_zero(G.plate_flag, G.T);
    ll_zero(G.tile_stamp, G.n_tiles);
    ll_zero(G.col_flag, (uint64_t)G.U * G.V);
    for (uint32_t i = 0; i < G.U * G.V; i++) G.col_stale[i] = 1u;
    g_n_stale = G.U * G.V;
    for (uint32_t s = 0; s < 8u; s++)
        for (uint32_t v = 0; v < 16u; v++)
            for (uint32_t u = 0; u < 16u; u++)
                G.hil4[(s << 8) | (v << 4) | u] = (uint32_t)ll_hilbert3_encode(u, v, s << 1, 4u);
    for (int k = 0; k < 3; k++) ll_zero(G.xb_tab[k], (uint64_t)G.xb_tab_n[k] * 4u);
    ll_fl_reset();
    } else g_n_stale = 0u;
    if (G.fb && !LL_IS_SETTLED) ll_zero(G.fb, px * 4u);

    uint64_t master[2] = { cfg->seal_key[0], cfg->seal_key[1] };
    if ((master[0] | master[1]) == 0u) { master[0] = UINT64_C(0x51A701239E3779B9); master[1] = UINT64_C(0x6C69716C69676874); }
    uint8_t sk[16];
    ll_subkey(master, UINT64_C(0x53424F4C4C), sk); G.key_obs[0] = ll_load64(sk); G.key_obs[1] = ll_load64(sk + 8);
    if (LL_IS_SETTLED) ll_settled_keys(base + L.o_kx, base + L.o_ky);
    ll_subkey(master, UINT64_C(0x4C45434C4C), sk); G.key_cell[0] = ll_load64(sk); G.key_cell[1] = ll_load64(sk + 8);
    ll_subkey(master, UINT64_C(0x54414C504C4C), sk); G.key_plate[0] = ll_load64(sk); G.key_plate[1] = ll_load64(sk + 8);
    ll_subkey(master, UINT64_C(0x5244484C4C), G.key_hdr);
    ll_subkey(master, UINT64_C(0x4D52464C4C), G.key_frame);

    G.vis[0] = 0u; G.vis[1] = 0u; G.vis[2] = G.W; G.vis[3] = G.H;
    if (!LL_IS_SETTLED) ll_scene_defaults();
    G.ready = 1;

    ll_sums_recompute(&G.sum_obs, &G.sum_cell, &G.sum_plate);
    G.hdr.magic = LL_FRAME_MAGIC; G.hdr.version = 0u; G.hdr.header_bytes = 128u;
    G.hdr.width = G.W; G.hdr.height = G.H;
    G.hdr.cell_shift = (uint8_t)G.cs; G.hdr.lattice_bits = (uint8_t)G.Lu; G.hdr.slab_bits = 3u;
    G.hdr.plate_bits = (uint8_t)G.Lp; G.hdr.step_budget = (uint8_t)LL_STEP_BUDGET;
    G.hdr.n3a_count[0] = (uint32_t)px;
    G.hdr.sum_obs[0] = G.sum_obs.lo; G.hdr.sum_obs[1] = G.sum_obs.hi;
    G.hdr.sum_cell[0] = G.sum_cell.lo; G.hdr.sum_cell[1] = G.sum_cell.hi;
    G.hdr.sum_plate[0] = G.sum_plate.lo; G.hdr.sum_plate[1] = G.sum_plate.hi;
    {
        uint8_t seedmsg[32];
        static const char dom[16] = "liquidlight.dk0";
        for (int i = 0; i < 16; i++) seedmsg[i] = (uint8_t)dom[i];
        ll_copy(seedmsg + 16, G.key_frame, 16u);
        ll_sha256(seedmsg, 32u, G.seal.frame.dk_chain);
        G.seal.frame.flags = 1234u | (5678u << 16);
    }
    G.hdr.flags = LL_FRAME_ANCHOR;
    ll_seal_commit(0);
    G.anchor_hdr = G.hdr; G.anchor_seal = G.seal; G.anchor_tick = 0u;
    g_folded_at_anchor = 0u;

    G.st.observers = px;
    G.st.n3a[0] = px;
    G.st.bytes_observers = px * (LL_IS_SETTLED ? 4u : 16u);
    G.st.bytes_cells = (uint64_t)G.n_cells * 32u;
    G.st.bytes_plate = (uint64_t)G.T * 16u;
    G.st.bytes_accumulators = (uint64_t)G.n_fine * sizeof(LlAcc) + (uint64_t)G.T * sizeof(LlPlateAcc);
    G.st.bytes_entities = (uint64_t)L.max_ent * sizeof(LlEntity);
    G.st.bytes_ring = L.ring_cap;
    if (!LL_IS_SETTLED) G.st.bytes_work = px + px * 8u + (uint64_t)G.n_cells * 13u + (uint64_t)G.T * 5u + (uint64_t)G.n_tiles * 5u
                    + (uint64_t)G.U * G.V * 6u + 8192u + (uint64_t)L.xb_total * 4u + (uint64_t)L.fl_cap * 8u;
    G.st.bytes_framebuffer = G.fb ? px * 4u : 0u;
    G.st.bytes_arena = L.total;
    G.st.freelist_fragments = G.fl_n;
    return 0;
}

LL_API const LlStats *ll_stats(void) { return &G.st; }

LL_API uint32_t ll_lattice_info(uint32_t which) {
    switch (which) {
        case 0u: return G.U;
        case 1u: return G.V;
        case 2u: return G.Lu;
        case 3u: return G.Lp;
        case 4u: return G.n_cells;
        case 5u: return G.T;
        case 6u: return G.cs;
        case 7u: return G.n_fine;
        case 8u: return (uint32_t)(G.st.folded_frames - g_folded_at_anchor);
        default: return 0u;
    }
}
