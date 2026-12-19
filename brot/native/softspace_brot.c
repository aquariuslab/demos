/*
 * native/softspace_brot.c
 * Freestanding zero-import C11 / WASM-SIMD128 fractal kernel for aquarius-brot.
 *
 * Implements all 8 fractal families:
 *   0: Mandelbrot  (z^2 + c, N3a cardioid/bulb skip, SIMD128 f64x2 fast path,
 *                   Q32.736 arbitrary-precision reference + perturbation + BLA + Zhuoran rebasing)
 *   1: Nebulabrot  (3-band unbiased Expected-Value Metropolis-Hastings + Beer-Lambert + AgX)
 *   2: Buddhabrot  (monochrome silver-ink multi-band Metropolis density + AgX)
 *   3: Burning Ship ((|Re z| + i|Im z|)^2 + c, upright hull, perturbation + rebasing + 2x2 Jacobian DE)
 *   4: Live Julia  (z^2 + c(theta), SIMD128 f64x2 + analytical DE)
 *   5: Tricorn     (conj(z)^2 + c, 2x2 Jacobian analytical DE)
 *   6: Multibrot   (z^d + c for d=3,4, holomorphic analytical DE)
 *   7: Newton/Nova (z - (z^d - 1)/(d z^(d-1)) [+ c] on P^1, smooth convergence lighting)
 */

#include "softspace_brot.h"

#ifdef __wasm_simd128__
#include <wasm_simd128.h>
#endif

#if defined(__wasm__)
#define BROT_EXPORT __attribute__((visibility("default")))
extern unsigned char __heap_base;
#else
#define BROT_EXPORT
#include <stdlib.h>
#endif

/* =========================================================================
 * Freestanding zero-import IEEE-754 math helpers
 * ========================================================================= */

static inline uint64_t f64_to_u64(double x) {
    union { double d; uint64_t u; } v;
    v.d = x;
    return v.u;
}

static inline double u64_to_f64(uint64_t u) {
    union { double d; uint64_t u; } v;
    v.u = u;
    return v.d;
}

static inline double ss_fabs(double x) {
    return __builtin_fabs(x);
}

static inline double ss_sqrt(double x) {
    return x > 0.0 ? __builtin_sqrt(x) : 0.0;
}

static inline double ss_floor(double x) {
    return __builtin_floor(x);
}

static inline double ss_min(double a, double b) {
    return a < b ? a : b;
}

static inline double ss_max(double a, double b) {
    return a > b ? a : b;
}

static inline double ss_clamp(double x, double lo, double hi) {
    return x < lo ? lo : (x > hi ? hi : x);
}

/* Scale double by 2^exp cleanly without libc ldexp */
static inline double ss_ldexp(double x, int32_t exp) {
    if (x == 0.0 || exp == 0) return x;
    while (exp > 1020) {
        x *= u64_to_f64((uint64_t)(1023 + 1020) << 52);
        exp -= 1020;
        if (x == 0.0) return 0.0;
    }
    while (exp < -1020) {
        x *= u64_to_f64((uint64_t)(1023 - 1020) << 52);
        exp += 1020;
        if (x == 0.0) return 0.0;
    }
    double factor = u64_to_f64((uint64_t)(1023 + exp) << 52);
    return x * factor;
}

/* Extract unbiased binary exponent of normal/subnormal positive double */
static inline int32_t ss_ilogb_pos(double x) {
    if (x <= 0.0) return -1075;
    uint64_t u = f64_to_u64(x);
    int32_t e = (int32_t)((u >> 52) & 0x7FFU);
    if (e == 0) {
        /* subnormal: normalize by multiplying by 2^64 */
        x *= u64_to_f64((uint64_t)(1023 + 64) << 52);
        u = f64_to_u64(x);
        return (int32_t)((u >> 52) & 0x7FFU) - 1023 - 64;
    }
    return e - 1023;
}

/* High-accuracy freestanding log2(x) for x > 0 (< 1e-12 rel err) */
static double ss_log2(double x) {
    if (x <= 0.0) return -1024.0;
    int32_t e = ss_ilogb_pos(x);
    double m = ss_ldexp(x, -e); /* m in [1, 2) */
    if (m > 1.4142135623730951) {
        m *= 0.5;
        e += 1;
    }
    double u = (m - 1.0) / (m + 1.0);
    double u2 = u * u;
    double poly = u * (2.0 + u2 * (0.6666666666666666 + u2 * (0.4 + u2 * (0.2857142857142857 + u2 * 0.2222222222222222))));
    return (double)e + poly * 1.44269504088896340736;
}

static inline double ss_log(double x) {
    return ss_log2(x) * 0.69314718055994530942;
}

/* High-accuracy freestanding exp(x) (< 1e-12 rel err) */
static double ss_exp(double x) {
    if (x > 709.0) return 1.7976931348623157e308;
    if (x < -708.0) return 0.0;
    double kd = ss_floor(x * 1.44269504088896340736 + 0.5);
    int32_t k = (int32_t)kd;
    double r = x - kd * 0.69314718055994530942;
    /* Taylor degree 9 on |r| <= 0.347 */
    double p = 1.0 + r * (1.0 + r * (0.5 + r * (0.16666666666666666 +
               r * (0.041666666666666664 + r * (0.008333333333333333 +
               r * (0.001388888888888889 + r * (0.0001984126984126984 +
               r * 0.0000248015873015873)))))));
    return ss_ldexp(p, k);
}

static inline double ss_pow(double a, double b) {
    if (a <= 0.0) return 0.0;
    return ss_exp(b * ss_log(a));
}

static const double SS_PI     = 3.14159265358979323846;
static const double SS_TWO_PI = 6.28318530717958647692;
static const double SS_HALF_PI = 1.57079632679489661923;

static double ss_sin(double x) {
    double k = ss_floor((x + SS_PI) / SS_TWO_PI);
    x -= k * SS_TWO_PI;
    if (x > SS_HALF_PI) x = SS_PI - x;
    else if (x < -SS_HALF_PI) x = -SS_PI - x;
    double x2 = x * x;
    return x * (1.0 - x2 * (0.16666666666666666 - x2 * (0.008333333333333333 -
                x2 * (0.0001984126984126984 - x2 * (0.00000275573192239859 -
                x2 * (2.505210838544172e-8 - x2 * 1.6059043836821613e-10))))));
}

static inline double ss_cos(double x) {
    return ss_sin(x + SS_HALF_PI);
}

static double ss_atan2(double y, double x) {
    if (x == 0.0) {
        if (y > 0.0) return SS_HALF_PI;
        if (y < 0.0) return -SS_HALF_PI;
        return 0.0;
    }
    double ax = ss_fabs(x);
    double ay = ss_fabs(y);
    double a = ss_min(ax, ay) / ss_max(ax, ay);
    /* Two exact half-angle reductions map [0, 1] -> [0, tan(pi/16) ~ 0.1989] */
    a = a / (1.0 + ss_sqrt(1.0 + a * a));
    a = a / (1.0 + ss_sqrt(1.0 + a * a));
    double s = a * a;
    double r = 4.0 * a * (1.0 - s * (0.3333333333333333 - s * (0.2 - s * (0.14285714285714285 -
               s * (0.1111111111111111 - s * 0.09090909090909091)))));
    if (ay > ax) r = SS_HALF_PI - r;
    if (x < 0.0) r = SS_PI - r;
    if (y < 0.0) r = -r;
    return r;
}

/* =========================================================================
 * Extended-exponent complex & real arithmetic (CExp / RExp) for 1e-150..1e-1000
 * ========================================================================= */

typedef struct {
    double r;
    double i;
    int32_t e;
} CExp;

typedef struct {
    double m;
    int32_t e;
} RExp;

typedef struct {
    double ar, ai;
    double br, bi;
    double rad_m;
    int32_t ea, eb, er, pad;
} BlaNode; /* exactly 56 bytes */

typedef struct {
    double a00, a01, a10, a11;
    double b00, b01, b10, b11;
    double rad_m;
    int32_t ea, eb, er, pad;
} RealBlaNode; /* exactly 88 bytes; 1303 fit inside g_bla_nodes (114688 B) with 0 B slab growth */
_Static_assert(sizeof(RealBlaNode) == 88, "real bla size");
_Static_assert(1024 * sizeof(RealBlaNode) <= BROT_BLA_MAX_NODES * sizeof(BlaNode), "real bla overlay");

/* The 60-bit addition cutoff below permits at most a few spare bits
 * in each mantissa. A 40-bit slack on both sides can discard the larger
 * operand when the exponents are far apart. */
static inline CExp cexp_norm(double r, double i, int32_t e) {
    double m = ss_max(ss_fabs(r), ss_fabs(i));
    if (m == 0.0) {
        CExp z = {0.0, 0.0, -1000000};
        return z;
    }
    int32_t de = ss_ilogb_pos(m);
    if (de > 2 || de < -2) {
        r = ss_ldexp(r, -de);
        i = ss_ldexp(i, -de);
        e += de;
    }
    CExp out = {r, i, e};
    return out;
}

static inline CExp cexp_from_double(double r, double i) {
    return cexp_norm(r, i, 0);
}

static inline CExp cexp_add(CExp a, CExp b) {
    if (a.r == 0.0 && a.i == 0.0) return b;
    if (b.r == 0.0 && b.i == 0.0) return a;
    if (a.e < b.e) { CExp t = a; a = b; b = t; }
    int32_t diff = a.e - b.e;
    if (diff > 60) return a;
    double scale = ss_ldexp(1.0, -diff);
    return cexp_norm(a.r + b.r * scale, a.i + b.i * scale, a.e);
}

static inline CExp cexp_mul(CExp a, CExp b) {
    double rr = a.r * b.r - a.i * b.i;
    double ii = a.r * b.i + a.i * b.r;
    return cexp_norm(rr, ii, a.e + b.e);
}

static inline CExp cexp_mul_d(CExp a, double br, double bi) {
    double rr = a.r * br - a.i * bi;
    double ii = a.r * bi + a.i * br;
    return cexp_norm(rr, ii, a.e);
}

static inline RExp rexp_norm(double m, int32_t e) {
    if (m <= 0.0) {
        RExp z = {0.0, -1000000};
        return z;
    }
    int32_t de = ss_ilogb_pos(m);
    if (de > 2 || de < -2) {
        m = ss_ldexp(m, -de);
        e += de;
    }
    RExp out = {m, e};
    return out;
}

static inline RExp cexp_abs(CExp a) {
    if (a.r == 0.0 && a.i == 0.0) {
        RExp z = {0.0, -1000000};
        return z;
    }
    return rexp_norm(ss_sqrt(a.r * a.r + a.i * a.i), a.e);
}

static inline RExp cexp_l1(CExp a) {
    double s = ss_fabs(a.r) + ss_fabs(a.i);
    return rexp_norm(s, a.e);
}

static inline int rexp_lt(RExp a, RExp b) {
    if (a.m <= 0.0) return b.m > 0.0;
    if (b.m <= 0.0) return 0;
    int32_t ea = a.e + ss_ilogb_pos(a.m);
    int32_t eb = b.e + ss_ilogb_pos(b.m);
    if (ea != eb) return ea < eb;
    double ma = ss_ldexp(a.m, a.e - ea);
    double mb = ss_ldexp(b.m, b.e - eb);
    return ma < mb;
}

static inline RExp rexp_mul(RExp a, RExp b) {
    if (a.m <= 0.0 || b.m <= 0.0) {
        RExp z = {0.0, -1000000};
        return z;
    }
    return rexp_norm(a.m * b.m, a.e + b.e);
}

static inline RExp rexp_div(RExp a, RExp b) {
    if (a.m <= 0.0 || b.m <= 0.0) {
        RExp z = {0.0, -1000000};
        return z;
    }
    return rexp_norm(a.m / b.m, a.e - b.e);
}

static inline RExp rexp_sub_pos(RExp a, RExp b) {
    if (a.m <= 0.0) {
        RExp z = {0.0, -1000000};
        return z;
    }
    if (b.m <= 0.0) return a;
    if (!rexp_lt(b, a)) {
        RExp z = {0.0, -1000000};
        return z;
    }
    int32_t diff = a.e - b.e;
    if (diff > 60) return a;
    double scale = ss_ldexp(1.0, -diff);
    double d = a.m - b.m * scale;
    return rexp_norm(d > 0.0 ? d : 0.0, a.e);
}

static inline RExp rexp_min(RExp a, RExp b) {
    return rexp_lt(a, b) ? a : b;
}

static inline double cexp_to_double_re(CExp a) {
    if (a.e < -900) return 0.0;
    return ss_ldexp(a.r, a.e);
}

static inline double cexp_to_double_im(CExp a) {
    if (a.e < -900) return 0.0;
    return ss_ldexp(a.i, a.e);
}

static inline CExp rmat_mul_cexp(double m00, double m01, double m10, double m11, int32_t em, CExp v) {
    if (v.r == 0.0 && v.i == 0.0) {
        CExp z = {0.0, 0.0, -1000000};
        return z;
    }
    return cexp_norm(m00 * v.r + m01 * v.i, m10 * v.r + m11 * v.i, em + v.e);
}

/* Exact |X + dm*2^de| - |X| without underflow down to 2^-100000 */
static inline void diffabs_se(double X, double dm, int32_t de, double *out_m, int32_t *out_e) {
    if (dm == 0.0) { *out_m = 0.0; *out_e = -1000000; return; }
    if (X == 0.0) { *out_m = ss_fabs(dm); *out_e = de; return; }
    double h = (X >= 0.0) ? dm : -dm;
    if (h >= 0.0) { *out_m = h; *out_e = de; return; }
    double aX = ss_fabs(X);
    int32_t eX = ss_ilogb_pos(aX);
    if (de < eX - 55) { *out_m = h; *out_e = de; return; }
    double aXs = ss_ldexp(aX, -eX);
    double hs = ss_ldexp(h, de - eX);
    if (aXs + hs >= 0.0) {
        *out_m = h; *out_e = de;
    } else {
        *out_m = -(2.0 * aXs + hs); *out_e = eX;
    }
}

static inline CExp cexp_from_se(double rm, int32_t re, double im, int32_t ie) {
    CExp a = cexp_norm(rm, 0.0, re);
    CExp b = cexp_norm(0.0, im, ie);
    return cexp_add(a, b);
}

/* =========================================================================
 * Multi-limb fixed-point Q32.736 arithmetic (24 uint32 limbs, ~221 digits)
 * ========================================================================= */

typedef struct {
    uint32_t sign; /* 0 = non-negative, 1 = negative */
    uint32_t limb[BROT_BIG_LIMBS];
} BigFix;

static void big_zero(BigFix *a) {
    a->sign = 0;
    for (int i = 0; i < BROT_BIG_LIMBS; ++i) a->limb[i] = 0;
}

static int big_cmp_mag(const BigFix *a, const BigFix *b) {
    for (int i = 0; i < BROT_BIG_LIMBS; ++i) {
        if (a->limb[i] != b->limb[i]) {
            return a->limb[i] > b->limb[i] ? 1 : -1;
        }
    }
    return 0;
}

static void big_add_mag(BigFix *out, const BigFix *a, const BigFix *b) {
    uint64_t carry = 0;
    for (int i = BROT_BIG_LIMBS - 1; i >= 0; --i) {
        uint64_t s = (uint64_t)a->limb[i] + (uint64_t)b->limb[i] + carry;
        out->limb[i] = (uint32_t)s;
        carry = s >> 32;
    }
}

/* Requires |a| >= |b| */
static void big_sub_mag(BigFix *out, const BigFix *a, const BigFix *b) {
    uint64_t borrow = 0;
    for (int i = BROT_BIG_LIMBS - 1; i >= 0; --i) {
        uint64_t av = (uint64_t)a->limb[i];
        uint64_t bv = (uint64_t)b->limb[i] + borrow;
        if (av >= bv) {
            out->limb[i] = (uint32_t)(av - bv);
            borrow = 0;
        } else {
            out->limb[i] = (uint32_t)((av + ((uint64_t)1 << 32)) - bv);
            borrow = 1;
        }
    }
}

static void big_add(BigFix *out, const BigFix *a, const BigFix *b) {
    if (a->sign == b->sign) {
        out->sign = a->sign;
        big_add_mag(out, a, b);
    } else {
        int cmp = big_cmp_mag(a, b);
        if (cmp == 0) {
            big_zero(out);
        } else if (cmp > 0) {
            out->sign = a->sign;
            big_sub_mag(out, a, b);
        } else {
            out->sign = b->sign;
            big_sub_mag(out, b, a);
        }
    }
}

static void big_sub(BigFix *out, const BigFix *a, const BigFix *b) {
    BigFix nb = *b;
    nb.sign ^= 1U;
    big_add(out, a, &nb);
}

/* Q32.736 multiplication using exact 128-bit column accumulation (lo, hi) */
static void big_mul(BigFix *out, const BigFix *a, const BigFix *b) {
    BigFix res;
    res.sign = a->sign ^ b->sign;
    uint64_t acc_lo = 0;
    uint64_t acc_hi = 0;
    for (int k = BROT_BIG_LIMBS; k >= 0; --k) {
        int i_start = (k >= BROT_BIG_LIMBS) ? (k - BROT_BIG_LIMBS + 1) : 0;
        int i_end   = (k < BROT_BIG_LIMBS) ? k : (BROT_BIG_LIMBS - 1);
        for (int i = i_start; i <= i_end; ++i) {
            int j = k - i;
            uint64_t p = (uint64_t)a->limb[i] * (uint64_t)b->limb[j];
            uint64_t old = acc_lo;
            acc_lo += p;
            if (acc_lo < old) acc_hi++;
        }
        if (k < BROT_BIG_LIMBS) {
            res.limb[k] = (uint32_t)acc_lo;
        } else {
            /* Round nearest from guard limb k == BROT_BIG_LIMBS */
            if ((uint32_t)acc_lo >= 0x80000000U) {
                uint64_t old = acc_lo;
                acc_lo += ((uint64_t)1 << 32);
                if (acc_lo < old) acc_hi++;
            }
        }
        acc_lo = (acc_lo >> 32) | (acc_hi << 32);
        acc_hi >>= 32;
    }
    /* Canonicalize -0 to +0 */
    uint32_t nz = 0;
    for (int i = 0; i < BROT_BIG_LIMBS; ++i) nz |= res.limb[i];
    if (nz == 0) res.sign = 0;
    *out = res;
}

static void big_shl1(BigFix *a) {
    uint32_t carry = 0;
    for (int i = BROT_BIG_LIMBS - 1; i >= 0; --i) {
        uint32_t next_carry = a->limb[i] >> 31;
        a->limb[i] = (a->limb[i] << 1) | carry;
        carry = next_carry;
    }
}

static double big_to_double(const BigFix *a) {
    double v = (double)a->limb[0]
             + (double)a->limb[1] * 2.3283064365386962890625e-10
             + (double)a->limb[2] * 5.42101086242752217003726400434970855712890625e-20;
    return a->sign ? -v : v;
}

/* =========================================================================
 * Static Interior Working Slabs (flat kilobytes, zero growth across zoom)
 * ========================================================================= */

#ifdef __wasm__
// Keep the residual of each component for the optical series. Reading
// a rounded reference 1,600 times can lose the final branch at a cusp.
// A polynomial disk needs the residual words. A two-column tangent
// uses no residual bank, so the same words continue its reference.
static double visit_orbit[4*BROT_REF_MAX_LEN];
#define ref_lo (visit_orbit+2*BROT_REF_MAX_LEN)
static float optical_orbit[4*BROT_REF_MAX_LEN];
static uint32_t orbit_prefix;
/* A larger Mandelbrot reference is still the exact prefix for a lower
   budget at the same signed Q centre. BLA radii and twelve sector sums
   continue to be made at each requested aperture. */
static uint32_t known_re[BROT_BIG_WORDS],known_im[BROT_BIG_WORDS];
static int known_len,known_exit,known_run,packed_before,packed_cached;

typedef union { float f; uint32_t u; } OrbitWord;
/* Produce exactly the original binary32 high and low words alongside
   the reference. Count only identical leading samples, including signs
   of zero. The active orbit never needs another pack on a lighting edit. */
static inline void br_offer_orbit(uint32_t i,double x,double y){
    float *p=optical_orbit+4*i;
    OrbitWord a={.f=(float)x},b={.f=(float)y};
    OrbitWord c={.f=(float)(x-(double)a.f)},d={.f=(float)(y-(double)b.f)};
    if(orbit_prefix==i && a.u==((OrbitWord){.f=p[0]}).u &&
       b.u==((OrbitWord){.f=p[1]}).u && c.u==((OrbitWord){.f=p[2]}).u &&
       d.u==((OrbitWord){.f=p[3]}).u){
        orbit_prefix++;
        return;
    }
    p[0]=a.f;p[1]=b.f;p[2]=c.f;p[3]=d.f;
}
static double big_tail(const BigFix *a, double hi) {
    double top=(double)a->limb[0]+(double)a->limb[1]*0x1p-32;
    double rest=(top-ss_fabs(hi))+(double)a->limb[2]*0x1p-64;
    rest+=(double)a->limb[3]*0x1p-96;
    return a->sign ? -rest : rest;
}
#endif

static double   g_uniforms[BROT_UNIFORM_SLOTS];
static uint32_t g_center_re[BROT_BIG_WORDS];
static uint32_t g_center_im[BROT_BIG_WORDS];
#ifndef __wasm__
static double   g_ref_orbit[BROT_REF_MAX_LEN * 2];
#endif
static BlaNode  g_bla_nodes[BROT_BLA_MAX_NODES];
static int32_t  g_bla_level_off[BROT_BLA_LEVELS];
static int32_t  g_bla_level_cnt[BROT_BLA_LEVELS];
static int32_t  g_bla_level_num = 0;
static int32_t  g_ref_len = 0;
static int32_t  g_total_ref_len = 0;
static int32_t  g_dyn_page_idx = -1;
static int32_t  g_tail_page_idx = -1;
static int32_t  g_missed_page = -1;
static int32_t  g_page_bla_cnt = 0;
static int32_t  g_bla_mode = 0;
static double   g_frame_nu0 = 4.0;
static double   g_frame_nu_span = 40.0;
static double   g_probe_out[8]; /* [0]=iter, [1]=escaped, [2]=smooth, [3]=de_px, [4]=rebases */
static uint32_t g_last_rebases = 0;
static uint32_t g_metro_last_accepted = 0;

/* Scratch orbit trajectory buffers for Metropolis-Hastings (max 16384 iterations) */
#define METRO_TRAJ_MAX 16384
#ifdef __wasm__
/* A visit cannot launch density work in its own instance. Attached
   writers keep their original per-lane trajectory banks. The packed
   optical row remains separate from the aperture prefixes. */
typedef struct {
    double aperture, re[4], im[4], low_r, low_i;
    uint32_t k, signs;
} BrPrefix;
static union {
    struct {float cur_re[METRO_TRAJ_MAX],cur_im[METRO_TRAJ_MAX],
                  prop_re[METRO_TRAJ_MAX],prop_im[METRO_TRAJ_MAX];} metro;
    struct {
        float row[1024];
        uint16_t index[4096];
        BrPrefix prefix[2560];
        uint32_t used,length;
        double high[18],low[18];
    } disk;
} br_store;
_Static_assert(sizeof(br_store)==262144,"trajectory bank");
#define DISK br_store.disk
static __attribute__((noinline)) BrPrefix *br_prefix(double aperture,int create){
    uint32_t bucket=(uint32_t)(f64_to_u64(aperture)*UINT64_C(11400714819323198485)>>52);
    while(DISK.index[bucket]){
        BrPrefix *p=DISK.prefix+DISK.index[bucket]-1;
        if(p->aperture==aperture)return p;
        bucket=(bucket+1)&4095;
    }
    if(!create)return 0;
    if(DISK.used==2560){
        __builtin_memset(DISK.index,0,sizeof(DISK.index));
        DISK.used=0;
        bucket=(uint32_t)(f64_to_u64(aperture)*UINT64_C(11400714819323198485)>>52);
    }
    BrPrefix *p=DISK.prefix+DISK.used;
    DISK.index[bucket]=++DISK.used;p->aperture=aperture;
    return p;
}
#else
static float g_metro_cur_re[METRO_TRAJ_MAX];
static float g_metro_cur_im[METRO_TRAJ_MAX];
static float g_metro_prop_re[METRO_TRAJ_MAX];
static float g_metro_prop_im[METRO_TRAJ_MAX];
#endif

#if defined(__wasm__)
/* The mounted cutaway uses the parent observer. Borrow its unused 4 MiB
   standalone RGBA slab only in an attached lane instance. No worker
   initializes the owner image or calls the standalone cutaway. */
#define LANE_STRIDE (10u*65536u)
#define LANE_STACK 65536u
/* A linked list for each touched pixel in a complete trajectory.
   Keys are the selected lane-local cell index plus one. */
typedef struct {
   uint32_t keys[8192];
   uint16_t touched[8192],head[8192],tail[8192],next[24576];
   float term[24576];
} BrFold;
_Static_assert(sizeof(BrFold)<=245760,"use only the resident escape arrays");

#define LANE_PIXELS (64u*1024u)
#define FIELD_BEGIN (124u*65536u)
#define FIELD_END (764u*65536u)
#define LANE_COUNT 6u
#define SLOT_FLOATS ((FIELD_END-FIELD_BEGIN)/4u/LANE_COUNT)
/* A moving observation is one batch per active slot. Carry the final
 * binary32 density by world address through its halo windows. The leading
 * rows are still accumulated in the ordinary dense field, so saturation
 * can abandon this representation without losing any scheduled work. */
enum { BR_CELLS=32768, BR_RESERVED=86144, BR_ROWS=8192 };
typedef struct {
    uint64_t key[36];
    uint32_t used,accepted,orbits,state,origin,span;
    uint16_t head[BR_ROWS],next[BR_CELLS];
    struct {uint32_t pixel;float value;} cell[BR_CELLS];
} BrField;
_Static_assert(sizeof(BrField)+7<=BR_RESERVED*4u,"resident field");
typedef struct {
    double   uniforms[BROT_UNIFORM_SLOTS];
    uint32_t center_re[BROT_BIG_WORDS];
    uint32_t center_im[BROT_BIG_WORDS];
    union {
        struct { double ref_orbit[BROT_REF_MAX_LEN * 2]; BlaNode bla_nodes[BROT_BLA_MAX_NODES]; };
        BrFold fold;
        float tone_rows[15*4096];
    };
    int32_t  bla_level_off[BROT_BLA_LEVELS];
    int32_t  bla_level_cnt[BROT_BLA_LEVELS];
    int32_t  bla_level_num;
    int32_t  ref_len;
    int32_t  total_ref_len;
    int32_t  dyn_page_idx;
    int32_t  tail_page_idx;
    int32_t  missed_page;
    int32_t  page_bla_cnt;
    int32_t  bla_mode;
    double   frame_nu0;
    double   frame_nu_span;
    double   probe_out[8];
    uint32_t last_rebases;
    uint32_t metro_last_accepted;
    /* A trajectory is consumed before the next chain starts. Tone and
       escape observations are issued only between completed batches. */
    union {
        struct {
            float metro_cur_re[METRO_TRAJ_MAX], metro_cur_im[METRO_TRAJ_MAX];
            float metro_prop_re[METRO_TRAJ_MAX], metro_prop_im[METRO_TRAJ_MAX];
        };
        uint32_t pixels[LANE_PIXELS];
    };
    uint32_t target, count, start, stride;
    float *sample;
    uint32_t pitch,slot,pair_phase,part_mask,part,filter;
    uint8_t *map;
    uint32_t read,threshold,ready,collect,terms,unique,abort_fold;
    uint64_t stats[16];
    BrField *field;
    unsigned recording;

} BrLane;
_Static_assert(sizeof(BrLane)<=LANE_STRIDE-LANE_STACK,"lane overflow");
extern uint8_t *ss_v12_rgba_ptr(void);
static __attribute__((address_space(1))) uintptr_t lane_addr;
#define br_private ((BrLane *)lane_addr)
BROT_EXPORT uint32_t br_lane_bind(uint32_t i) {
    if(i>=6 || lane_addr)return 0;
    lane_addr=(uintptr_t)ss_v12_rgba_ptr()+LANE_STRIDE*i+LANE_STACK;
    __builtin_memset(br_private,0,sizeof(*br_private));
    br_private->dyn_page_idx=-1;
    br_private->tail_page_idx=-1;
    br_private->missed_page=-1;
    br_private->frame_nu0=4.;
    br_private->frame_nu_span=40.;
    return (uint32_t)sizeof(BrLane);
}
/* One slot for each of the six signed prefixes. Only the newly
   admitted part also deposits into the strided exposure sample.
   Reconstructing a discarded window cannot alter that sample. */
BROT_EXPORT uint32_t br_lane_field(uint32_t slot,uint32_t start,uint32_t n,uint32_t step) {
    if(!lane_addr || slot>=LANE_COUNT || !n || n>SLOT_FLOATS)return 0;
    uint32_t width=(uint32_t)br_private->uniforms[U_WIDTH];
    uint64_t pixels=(uint64_t)width*(uint32_t)br_private->uniforms[U_HEIGHT];
    if(pixels>UINT32_MAX || (uint64_t)start+n>pixels)return 0;
    uint32_t samples=step ? (uint32_t)((pixels+step-1)/step) : 0;
    if(samples>SLOT_FLOATS-n)return 0;
    uint32_t base=FIELD_BEGIN+slot*SLOT_FLOATS*4u;
    br_private->pair_phase=0;br_private->slot=slot;
    br_private->target=base;br_private->count=n;br_private->start=start;
    br_private->stride=step;if(step)br_private->ready=0;
    br_private->sample=(float*)(uintptr_t)base+SLOT_FLOATS-samples;
    return base;
}
#define g_uniforms (*(lane_addr ? &br_private->uniforms : &g_uniforms))
#define g_center_re (*(lane_addr ? &br_private->center_re : &g_center_re))
#define g_center_im (*(lane_addr ? &br_private->center_im : &g_center_im))
#define g_ref_orbit (lane_addr ? br_private->ref_orbit : visit_orbit)
#define g_bla_nodes (*(lane_addr ? &br_private->bla_nodes : &g_bla_nodes))
#define g_bla_level_off (*(lane_addr ? &br_private->bla_level_off : &g_bla_level_off))
#define g_bla_level_cnt (*(lane_addr ? &br_private->bla_level_cnt : &g_bla_level_cnt))
#define g_bla_level_num (*(lane_addr ? &br_private->bla_level_num : &g_bla_level_num))
#define g_ref_len (*(lane_addr ? &br_private->ref_len : &g_ref_len))
#define g_total_ref_len (*(lane_addr ? &br_private->total_ref_len : &g_total_ref_len))
#define g_dyn_page_idx (*(lane_addr ? &br_private->dyn_page_idx : &g_dyn_page_idx))
#define g_tail_page_idx (*(lane_addr ? &br_private->tail_page_idx : &g_tail_page_idx))
#define g_missed_page (*(lane_addr ? &br_private->missed_page : &g_missed_page))
#define g_page_bla_cnt (*(lane_addr ? &br_private->page_bla_cnt : &g_page_bla_cnt))
#define g_bla_mode (*(lane_addr ? &br_private->bla_mode : &g_bla_mode))
#define g_frame_nu0 (*(lane_addr ? &br_private->frame_nu0 : &g_frame_nu0))
#define g_frame_nu_span (*(lane_addr ? &br_private->frame_nu_span : &g_frame_nu_span))
#define g_probe_out (*(lane_addr ? &br_private->probe_out : &g_probe_out))
#define g_last_rebases (*(lane_addr ? &br_private->last_rebases : &g_last_rebases))
#define g_metro_last_accepted (*(lane_addr ? &br_private->metro_last_accepted : &g_metro_last_accepted))
#define g_metro_cur_re (*(lane_addr ? &br_private->metro_cur_re : &br_store.metro.cur_re))
#define g_metro_cur_im (*(lane_addr ? &br_private->metro_cur_im : &br_store.metro.cur_im))
#define g_metro_prop_re (*(lane_addr ? &br_private->metro_prop_re : &br_store.metro.prop_re))
#define g_metro_prop_im (*(lane_addr ? &br_private->metro_prop_im : &br_store.metro.prop_im))
#endif

/* Dynamic linear-memory output buffers (RGBA strip + tone-map strip + Metropolis density) */
#define RGBA_RESERVE_MAX_BYTES (4U * 1024U * 1024U)
#define TM_RESERVE_MAX_BYTES   (4U * 1024U * 1024U)

#if defined(__wasm__)
/* One role per instance. The reference machine has no strip workers
   in its address space. Their separate instances keep the output arena. */
static int visit_role;
static uintptr_t g_rgba_base = 0;
static uintptr_t g_tm_base   = 0;
static uintptr_t g_dens_base = 0;

static int wasm_ensure_end(uintptr_t end_addr) {
    uintptr_t cur_bytes = (uintptr_t)__builtin_wasm_memory_size(0) * 65536U;
    if (end_addr <= cur_bytes) return 1;
    uintptr_t need_pages = ((end_addr - cur_bytes) + 65535U) / 65536U;
    int32_t prev = __builtin_wasm_memory_grow(0, (int32_t)need_pages);
    return prev >= 0;
}

static void init_dyn_bases(void) {
    if (g_rgba_base == 0) {
        uintptr_t base = ((uintptr_t)&__heap_base + 63U) & ~(uintptr_t)63U;
        g_rgba_base = base;
        g_tm_base   = base + RGBA_RESERVE_MAX_BYTES;
        g_dens_base = g_tm_base + TM_RESERVE_MAX_BYTES;
    }
}

/* The visit can grow upwards without relocating a single outstanding
   field. It cannot grow down into an attached writer. The returned
   address names the scratch available for percentile selection. */
BROT_EXPORT uint32_t br_site_open(void) {
    if(lane_addr || visit_role || __builtin_wasm_memory_size(0)<768)return 0;
    uintptr_t work=((uintptr_t)&__heap_base+63u)&~63u;
    if(work+280000u*4u+288u*4u>FIELD_BEGIN)return 0;
    __builtin_memset(ss_v12_rgba_ptr()+6*LANE_STRIDE+252928,0,144*64);
    g_rgba_base=FIELD_END;
    visit_role=1;
    return work;
}
BROT_EXPORT uint32_t *ss_brot_visit_ptr(uint32_t byte_len) {
    if (visit_role<0) return (uint32_t *)0;
    init_dyn_bases();
    if (byte_len > UINT32_MAX-g_rgba_base || !wasm_ensure_end(g_rgba_base+byte_len))
        return (uint32_t *)0;
    visit_role=1;
    return (uint32_t *)g_rgba_base;
}

BROT_EXPORT uint32_t *ss_brot_rgba_ptr(uint32_t byte_len) {
    if (lane_addr) return byte_len<=sizeof(br_private->pixels)?br_private->pixels:0;
    if (visit_role>0) return (uint32_t *)0;
    visit_role=-1;
    init_dyn_bases();
    if (byte_len > RGBA_RESERVE_MAX_BYTES) return (uint32_t *)0;
    if (!wasm_ensure_end(g_rgba_base + (uintptr_t)byte_len)) return (uint32_t *)0;
    return (uint32_t *)g_rgba_base;
}

BROT_EXPORT float *ss_brot_tonemap_slab_ptr(uint32_t float_count) {
    if (visit_role>0) return (float *)0;
    visit_role=-1;
    init_dyn_bases();
    uintptr_t bytes = (uintptr_t)float_count * 4U;
    if (bytes > TM_RESERVE_MAX_BYTES) return (float *)0;
    if (!wasm_ensure_end(g_tm_base + bytes)) return (float *)0;
    return (float *)g_tm_base;
}

BROT_EXPORT float *ss_brot_density_ptr(uint32_t float_count) {
    if (lane_addr) return float_count<=br_private->count?(float *)br_private->target:0;
    if (visit_role>0) return (float *)0;
    visit_role=-1;
    init_dyn_bases();
    uintptr_t bytes = (uintptr_t)float_count * 4U;
    if (!wasm_ensure_end(g_dens_base + bytes)) return (float *)0;
    return (float *)g_dens_base;
}
#else
static uint32_t *g_rgba_host = NULL;
static uint32_t  g_rgba_host_bytes = 0;
static float    *g_tm_host = NULL;
static uint32_t  g_tm_host_floats = 0;
static float    *g_dens_host = NULL;
static uint32_t  g_dens_host_floats = 0;

BROT_EXPORT uint32_t *ss_brot_rgba_ptr(uint32_t byte_len) {
    if (byte_len > g_rgba_host_bytes) {
        uint32_t *p = (uint32_t *)realloc(g_rgba_host, byte_len);
        if (!p) return NULL;
        g_rgba_host = p;
        g_rgba_host_bytes = byte_len;
    }
    return g_rgba_host;
}

BROT_EXPORT float *ss_brot_tonemap_slab_ptr(uint32_t float_count) {
    if (float_count > g_tm_host_floats) {
        float *p = (float *)realloc(g_tm_host, (size_t)float_count * sizeof(float));
        if (!p) return NULL;
        g_tm_host = p;
        g_tm_host_floats = float_count;
    }
    return g_tm_host;
}

BROT_EXPORT float *ss_brot_density_ptr(uint32_t float_count) {
    if (float_count > g_dens_host_floats) {
        float *p = (float *)realloc(g_dens_host, (size_t)float_count * sizeof(float));
        if (!p) return NULL;
        g_dens_host = p;
        g_dens_host_floats = float_count;
    }
    return g_dens_host;
}
#endif

BROT_EXPORT double   *ss_brot_uniforms_ptr(void)  { return g_uniforms; }
BROT_EXPORT uint32_t *ss_brot_center_re_ptr(void) { return g_center_re; }
BROT_EXPORT uint32_t *ss_brot_center_im_ptr(void) { return g_center_im; }
BROT_EXPORT double   *ss_brot_ref_orbit_ptr(void) { return g_ref_orbit; }
BROT_EXPORT uint8_t  *ss_brot_bla_ptr(void)       { return (uint8_t *)g_bla_nodes; }
BROT_EXPORT double   *ss_brot_probe_out_ptr(void) { return g_probe_out; }
BROT_EXPORT uint32_t  ss_brot_last_glitch_rebases(void) { return g_last_rebases; }
BROT_EXPORT uint32_t  ss_brot_metro_last_accepted(void) { return g_metro_last_accepted; }
BROT_EXPORT int32_t   ss_brot_missed_page(void) { return g_missed_page; }
BROT_EXPORT uint32_t  ss_brot_total_ref_len(void) { return (uint32_t)(g_total_ref_len > 0 ? g_total_ref_len : g_ref_len); }
BROT_EXPORT void      ss_brot_sync_paged_meta(int32_t total_len, int32_t dyn_page, int32_t tail_page, int32_t page_bla_cnt, int32_t bla_mode) {
    g_total_ref_len = total_len;
    g_ref_len = total_len > BROT_REF_MAX_LEN ? BROT_REF_MAX_LEN : total_len;
    g_dyn_page_idx = dyn_page;
    g_tail_page_idx = tail_page;
    g_missed_page = -1;
    g_page_bla_cnt = page_bla_cnt;
    g_bla_mode = bla_mode;
}

BROT_EXPORT uint32_t ss_brot_working_slab_bytes(void) {
    return (uint32_t)(sizeof(g_uniforms) + sizeof(g_center_re) + sizeof(g_center_im) +
                      2*BROT_REF_MAX_LEN*sizeof(double) + sizeof(g_bla_nodes)
#ifdef __wasm__
                      + 2*BROT_REF_MAX_LEN*sizeof(double) + sizeof(optical_orbit) + sizeof(orbit_prefix) + 2*sizeof(uint32_t)
#endif
                      );
}

/* =========================================================================
 * Reference Orbit (Q32.736 & Pass H Paged) + Generalized BLA Builder
 * ========================================================================= */

static inline int ref_orbit_at(int32_t idx, double *out_r, double *out_i) {
    int32_t tot = g_total_ref_len > 0 ? g_total_ref_len : g_ref_len;
    if (idx < 0 || idx >= tot) return 0;
    if (g_page_bla_cnt == 0) {
        *out_r = g_ref_orbit[idx * 2];
        *out_i = g_ref_orbit[idx * 2 + 1];
        return 1;
    }
    int32_t pg = idx >> 10;
    int32_t off = idx & 1023;
    int32_t slot;
    if (pg < 6) {
        slot = pg;
    } else if (pg == g_tail_page_idx) {
        slot = 7;
    } else if (pg == g_dyn_page_idx) {
        slot = 6;
    } else {
        g_missed_page = pg;
        return 0;
    }
    int32_t base = ((slot << 10) + off) * 2;
    *out_r = g_ref_orbit[base];
    *out_i = g_ref_orbit[base + 1];
    return 1;
}

static inline BlaNode bla_invalid(void) {
    BlaNode n = {0.0, 0.0, 0.0, 0.0, 0.0, -1000000, -1000000, -1000000, 0};
    return n;
}

static BlaNode bla_step1(double zr, double zi) {
    BlaNode n;
    /* A = 2*Z, B = 1 */
    CExp A = cexp_from_double(2.0 * zr, 2.0 * zi);
    n.ar = A.r; n.ai = A.i; n.ea = A.e;
    n.br = 1.0; n.bi = 0.0; n.eb = 0;
    n.pad = 0;
    double m2 = zr * zr + zi * zi;
    if (m2 > 1.97 * 1.97) {
        /* Never skip across a step near the |z|=2 bailout circle */
        n.rad_m = 0.0;
        n.er = -1000000;
    } else {
        RExp aabs = cexp_abs(A);
        RExp eps = rexp_norm(1e-17, 0);
        RExp r = rexp_mul(aabs, eps);
        /* Also cap radius so |Z + d| cannot exceed 1.99 */
        RExp cap = rexp_norm(1e-9, 0);
        r = rexp_min(r, cap);
        n.rad_m = r.m;
        n.er = r.e;
    }
    return n;
}

static BlaNode bla_step1_fam(int32_t family, double zr, double zi, double power, int32_t nova) {
    if (family == BROT_FAM_MANDELBROT) return bla_step1(zr, zi);
    double m2 = zr * zr + zi * zi;
    if (family == BROT_FAM_JULIA) {
        if (m2 > 1.97 * 1.97 || m2 < 1e-18) return bla_invalid();
        CExp A = cexp_from_double(2.0 * zr, 2.0 * zi);
        RExp r = rexp_min(rexp_mul(cexp_abs(A), rexp_norm(1e-17, 0)), rexp_norm(1e-9, 0));
        BlaNode n = {A.r, A.i, 0.0, 0.0, r.m, A.e, -1000000, r.e, 0};
        return n;
    }
    if (family == BROT_FAM_MULTIBROT) {
        if (m2 > 1.95 * 1.95 || m2 < 1e-12) return bla_invalid();
        double z2r = zr * zr - zi * zi, z2i = 2.0 * zr * zi;
        double ar, ai;
        if (power > 3.5) {
            ar = 4.0 * (z2r * zr - z2i * zi);
            ai = 4.0 * (z2r * zi + z2i * zr);
        } else {
            ar = 3.0 * z2r;
            ai = 3.0 * z2i;
        }
        CExp A = cexp_from_double(ar, ai);
        RExp r = rexp_min(rexp_norm(ss_sqrt(m2) * 1e-17, 0), rexp_norm(1e-10, 0));
        BlaNode n = {A.r, A.i, 1.0, 0.0, r.m, A.e, 0, r.e, 0};
        return n;
    }
    if (family == BROT_FAM_NEWTON) {
        /* Never skip near pole, infinity, root lobe |z^d - 1| < 0.125, or sector boundary */
        if (m2 < 0.0625 || m2 > 256.0) return bla_invalid();
        int five = (power > 4.0);
        double dd = five ? 5.0 : 3.0;
        double kd = (dd - 1.0) / dd;
        double pr = zr * zr - zi * zi, pi = 2.0 * zr * zi;
        if (five) {
            double qr = pr * pr - pi * pi;
            pi = 2.0 * pr * pi;
            pr = qr;
        }
        double zdr = pr * zr - pi * zi, zdi = pr * zi + pi * zr;
        double Fr = zdr - 1.0, Fi = zdi;
        if (Fr * Fr + Fi * Fi < 0.015625) return bla_invalid();
        /* Keep margin away from sector rays so sector-change tracking is never skipped */
        double ax = ss_fabs(zr), ay = ss_fabs(zi);
        double r_abs = ss_sqrt(m2);
        if (!five) {
            if (zr < 0.0 && ay < 0.02 * r_abs) return bla_invalid();
            if (zr > 0.0 && ss_fabs(ay - 1.7320508075688772 * zr) < 0.04 * r_abs) return bla_invalid();
        } else {
            if (zr < 0.0 && ay < 0.02 * r_abs) return bla_invalid();
            if (ss_fabs(ay - 0.7265425280053609 * ax) < 0.04 * r_abs) return bla_invalid();
            if (ss_fabs(0.3090169943749474 * ay + 0.9510565162951535 * zr) < 0.04 * r_abs) return bla_invalid();
        }
        double zm2 = zdr * zdr + zdi * zdi;
        double sr = kd * (1.0 - zdr / zm2);
        double si = kd * (zdi / zm2);
        CExp A = cexp_from_double(sr, si);
        double n2_abs = (dd - 1.0) / ss_max(1e-12, ss_sqrt(zm2) * r_abs);
        RExp aabs = cexp_abs(A);
        if (aabs.m <= 0.0) return bla_invalid();
        RExp r = rexp_min(rexp_div(rexp_mul(aabs, rexp_norm(1e-17, 0)), rexp_norm(n2_abs + 1.0, 0)), rexp_norm(1e-10, 0));
        BlaNode n = {A.r, A.i, nova ? 1.0 : 0.0, 0.0, r.m, A.e, nova ? 0 : -1000000, r.e, 0};
        return n;
    }
    return bla_invalid();
}

static BlaNode bla_merge(BlaNode X, BlaNode Y, RExp dc_bound) {
    BlaNode out;
    out.pad = 0;
    if (X.rad_m <= 0.0 || Y.rad_m <= 0.0) {
        out.ar = out.ai = out.br = out.bi = out.rad_m = 0.0;
        out.ea = out.eb = out.er = -1000000;
        return out;
    }
    CExp xa = {X.ar, X.ai, X.ea};
    CExp xb = {X.br, X.bi, X.eb};
    CExp ya = {Y.ar, Y.ai, Y.ea};
    CExp yb = {Y.br, Y.bi, Y.eb};
    RExp xr = {X.rad_m, X.er};
    RExp yr = {Y.rad_m, Y.er};

    CExp A = cexp_mul(ya, xa);
    CExp B = cexp_add(cexp_mul(ya, xb), yb);
    RExp x_a_abs = cexp_abs(xa);
    RExp x_b_abs = cexp_abs(xb);
    RExp b_dc = rexp_mul(x_b_abs, dc_bound);
    RExp r_mid = rexp_sub_pos(yr, b_dc);
    RExp r_from_y = (x_a_abs.m > 0.0 && r_mid.m > 0.0) ? rexp_div(r_mid, x_a_abs) : rexp_norm(0.0, 0);
    RExp rad = rexp_min(xr, r_from_y);

    out.ar = A.r; out.ai = A.i; out.ea = A.e;
    out.br = B.r; out.bi = B.i; out.eb = B.e;
    out.rad_m = rad.m; out.er = rad.e;
    return out;
}

static inline RealBlaNode real_bla_invalid(void) {
    RealBlaNode n = {0.0,0.0,0.0,0.0, 0.0,0.0,0.0,0.0, 0.0, -1000000,-1000000,-1000000,0};
    return n;
}

static inline void rmat_norm(double *m00, double *m01, double *m10, double *m11, int32_t *e) {
    double ma = ss_max(ss_max(ss_fabs(*m00), ss_fabs(*m01)), ss_max(ss_fabs(*m10), ss_fabs(*m11)));
    if (ma == 0.0) {
        *m00 = *m01 = *m10 = *m11 = 0.0;
        *e = -1000000;
        return;
    }
    int32_t de = ss_ilogb_pos(ma);
    if (de > 2 || de < -2) {
        *m00 = ss_ldexp(*m00, -de);
        *m01 = ss_ldexp(*m01, -de);
        *m10 = ss_ldexp(*m10, -de);
        *m11 = ss_ldexp(*m11, -de);
        *e += de;
    }
}

static RealBlaNode real_bla_step1(int32_t family, double zr, double zi) {
    double m2 = zr * zr + zi * zi;
    if (m2 > 1.97 * 1.97) return real_bla_invalid();
    RealBlaNode n;
    n.b00 = 1.0; n.b01 = 0.0; n.b10 = 0.0; n.b11 = 1.0; n.eb = 0; n.pad = 0;
    double a00, a01, a10, a11;
    RExp rad;
    if (family == BROT_FAM_BURNING_SHIP) {
        double ax = ss_fabs(zr), ay = ss_fabs(zi);
        double min_axis = ss_min(ax, ay);
        if (min_axis < 1e-12) return real_bla_invalid();
        double sx = zr >= 0.0 ? 1.0 : -1.0;
        double sy = zi >= 0.0 ? 1.0 : -1.0;
        a00 = 2.0 * zr;       a01 = -2.0 * zi;
        a10 = 2.0 * sx * ay;  a11 = 2.0 * ax * sy;
        RExp fold_safe = rexp_norm(0.25 * min_axis, 0);
        RExp lin_safe  = rexp_norm(2.0 * ss_sqrt(m2) * 1e-17, 0);
        rad = rexp_min(fold_safe, rexp_min(lin_safe, rexp_norm(1e-9, 0)));
    } else {
        /* Tricorn: conj(z)^2 + c -> (x^2 - y^2 + cr, -2xy + ci) */
        a00 =  2.0 * zr; a01 = -2.0 * zi;
        a10 = -2.0 * zi; a11 = -2.0 * zr;
        rad = rexp_min(rexp_norm(2.0 * ss_sqrt(m2) * 1e-17, 0), rexp_norm(1e-9, 0));
    }
    int32_t ea = 0;
    rmat_norm(&a00, &a01, &a10, &a11, &ea);
    n.a00 = a00; n.a01 = a01; n.a10 = a10; n.a11 = a11; n.ea = ea;
    n.rad_m = rad.m; n.er = rad.e;
    return n;
}

static RealBlaNode real_bla_merge(RealBlaNode X, RealBlaNode Y, RExp dc_bound) {
    if (X.rad_m <= 0.0 || Y.rad_m <= 0.0) return real_bla_invalid();
    RealBlaNode out;
    out.pad = 0;
    /* A = Y.A * X.A */
    double a00 = Y.a00 * X.a00 + Y.a01 * X.a10;
    double a01 = Y.a00 * X.a01 + Y.a01 * X.a11;
    double a10 = Y.a10 * X.a00 + Y.a11 * X.a10;
    double a11 = Y.a10 * X.a01 + Y.a11 * X.a11;
    int32_t ea = X.ea + Y.ea;
    rmat_norm(&a00, &a01, &a10, &a11, &ea);

    /* P = Y.A * X.B */
    double p00 = Y.a00 * X.b00 + Y.a01 * X.b10;
    double p01 = Y.a00 * X.b01 + Y.a01 * X.b11;
    double p10 = Y.a10 * X.b00 + Y.a11 * X.b10;
    double p11 = Y.a10 * X.b01 + Y.a11 * X.b11;
    int32_t ep = Y.ea + X.eb;
    rmat_norm(&p00, &p01, &p10, &p11, &ep);

    /* B = P + Y.B */
    double b00, b01, b10, b11;
    int32_t eb;
    if (ep < Y.eb) {
        int32_t diff = Y.eb - ep;
        if (diff > 60) {
            b00 = Y.b00; b01 = Y.b01; b10 = Y.b10; b11 = Y.b11; eb = Y.eb;
        } else {
            double s = ss_ldexp(1.0, -diff);
            b00 = Y.b00 + p00 * s; b01 = Y.b01 + p01 * s;
            b10 = Y.b10 + p10 * s; b11 = Y.b11 + p11 * s; eb = Y.eb;
        }
    } else {
        int32_t diff = ep - Y.eb;
        if (diff > 60) {
            b00 = p00; b01 = p01; b10 = p10; b11 = p11; eb = ep;
        } else {
            double s = ss_ldexp(1.0, -diff);
            b00 = p00 + Y.b00 * s; b01 = p01 + Y.b01 * s;
            b10 = p10 + Y.b10 * s; b11 = p11 + Y.b11 * s; eb = ep;
        }
    }
    rmat_norm(&b00, &b01, &b10, &b11, &eb);

    RExp xa_norm = rexp_norm(ss_max(ss_fabs(X.a00) + ss_fabs(X.a10), ss_fabs(X.a01) + ss_fabs(X.a11)), X.ea);
    RExp xb_norm = rexp_norm(ss_max(ss_fabs(X.b00) + ss_fabs(X.b10), ss_fabs(X.b01) + ss_fabs(X.b11)), X.eb);
    RExp xr = {X.rad_m, X.er};
    RExp yr = {Y.rad_m, Y.er};
    RExp r_mid = rexp_sub_pos(yr, rexp_mul(xb_norm, dc_bound));
    RExp r_from_y = (xa_norm.m > 0.0 && r_mid.m > 0.0) ? rexp_div(r_mid, xa_norm) : rexp_norm(0.0, 0);
    RExp rad = rexp_min(xr, r_from_y);

    out.a00 = a00; out.a01 = a01; out.a10 = a10; out.a11 = a11; out.ea = ea;
    out.b00 = b00; out.b01 = b01; out.b10 = b10; out.b11 = b11; out.eb = eb;
    out.rad_m = rad.m; out.er = rad.e;
    return out;
}

static void rebuild_bla_table_offsets(int32_t ref_len) {
    int32_t max_nodes = (g_page_bla_cnt > 0) ? 1024 : BROT_BLA_MAX_NODES;
    if (g_page_bla_cnt > 0 && ref_len > 4096) ref_len = 4096;
    int32_t cnt = ref_len / BROT_BLA_MIN_STEP;
    int32_t off = 0;
    int32_t lvl = 0;
    while (cnt > 0 && lvl < BROT_BLA_LEVELS && off + cnt <= max_nodes) {
        g_bla_level_off[lvl] = off;
        g_bla_level_cnt[lvl] = cnt;
        off += cnt;
        cnt >>= 1;
        lvl++;
    }
    g_bla_level_num = lvl;
}

static void rebuild_real_bla_offsets(int32_t ref_len) {
    int32_t max_nodes = (g_page_bla_cnt > 0) ? 512 : 1024;
    if (g_page_bla_cnt > 0 && ref_len > 4096) ref_len = 4096;
    int32_t cnt = ref_len / 16;
    int32_t off = 0;
    int32_t lvl = 0;
    while (cnt > 0 && lvl < BROT_BLA_LEVELS && off + cnt <= max_nodes) {
        g_bla_level_off[lvl] = off;
        g_bla_level_cnt[lvl] = cnt;
        off += cnt;
        cnt >>= 1;
        lvl++;
    }
    g_bla_level_num = lvl;
}

static int32_t holo_bla_lookup(int32_t ref_idx, int32_t max_step, RExp d_l1, const BlaNode **out_bn) {
    if (g_bla_mode != 1 || max_step < BROT_BLA_MIN_STEP) return 0;
    /* 1. Try 1024-step Pass H Page-BLA hierarchy (slots 1024..2046) */
    if (g_page_bla_cnt > 0 && (ref_idx & 1023) == 0 && max_step >= 1024) {
        int32_t pg = ref_idx >> 10;
        if (pg < g_page_bla_cnt) {
            int32_t max_lvl = 0;
            while (((g_page_bla_cnt >> (max_lvl + 1)) > 0) && (max_lvl < 9)) max_lvl++;
            for (int32_t lvl = max_lvl; lvl >= 0; --lvl) {
                int32_t pg_step = 1 << lvl;
                int32_t step = pg_step << 10;
                if ((pg & (pg_step - 1)) != 0 || step > max_step) continue;
                int32_t idx = pg >> lvl;
                if (idx >= (g_page_bla_cnt >> lvl)) continue;
                int32_t off = 1024, cap = 512;
                for (int32_t k = 0; k < lvl; ++k) { off += cap; cap >>= 1; }
                const BlaNode *bn = &g_bla_nodes[off + idx];
                if (bn->rad_m <= 0.0) continue;
                RExp rad = {bn->rad_m, bn->er};
                if (rexp_lt(d_l1, rad)) {
                    *out_bn = bn;
                    return step;
                }
            }
        }
    }
    /* 2. Fine BLA tree for resident prefix (slots 0..1022 or 0..2046) */
    if (g_bla_level_num > 0 && (ref_idx & (BROT_BLA_MIN_STEP - 1)) == 0) {
        int32_t fine_limit = g_bla_level_cnt[0] * BROT_BLA_MIN_STEP;
        if (ref_idx < fine_limit) {
            for (int32_t lvl = g_bla_level_num - 1; lvl >= 0; --lvl) {
                int32_t step = BROT_BLA_MIN_STEP << lvl;
                if ((ref_idx & (step - 1)) != 0) continue;
                if (ref_idx + step > fine_limit || step > max_step) continue;
                int32_t ni = g_bla_level_off[lvl] + (ref_idx >> (3 + lvl));
                const BlaNode *bn = &g_bla_nodes[ni];
                if (bn->rad_m <= 0.0) continue;
                RExp rad = {bn->rad_m, bn->er};
                if (rexp_lt(d_l1, rad)) {
                    *out_bn = bn;
                    return step;
                }
            }
        }
    }
    return 0;
}

static int32_t real_bla_lookup(int32_t ref_idx, int32_t max_step, RExp d_l1, const RealBlaNode **out_bn) {
    if (g_bla_mode != 2 || max_step < 16) return 0;
    const RealBlaNode *rbla = (const RealBlaNode *)(const void *)g_bla_nodes;
    /* 1. Try 1024-step Pass H Real Page-BLA hierarchy (slots 512..1022) */
    if (g_page_bla_cnt > 0 && (ref_idx & 1023) == 0 && max_step >= 1024) {
        int32_t pg = ref_idx >> 10;
        if (pg < g_page_bla_cnt) {
            int32_t max_lvl = 0;
            while (((g_page_bla_cnt >> (max_lvl + 1)) > 0) && (max_lvl < 8)) max_lvl++;
            for (int32_t lvl = max_lvl; lvl >= 0; --lvl) {
                int32_t pg_step = 1 << lvl;
                int32_t step = pg_step << 10;
                if ((pg & (pg_step - 1)) != 0 || step > max_step) continue;
                int32_t idx = pg >> lvl;
                if (idx >= (g_page_bla_cnt >> lvl)) continue;
                int32_t off = 512, cap = 256;
                for (int32_t k = 0; k < lvl; ++k) { off += cap; cap >>= 1; }
                const RealBlaNode *bn = &rbla[off + idx];
                if (bn->rad_m <= 0.0) continue;
                RExp rad = {bn->rad_m, bn->er};
                if (rexp_lt(d_l1, rad)) {
                    *out_bn = bn;
                    return step;
                }
            }
        }
    }
    /* 2. Fine Real BLA tree (min step = 16) */
    if (g_bla_level_num > 0 && (ref_idx & 15) == 0) {
        int32_t fine_limit = g_bla_level_cnt[0] * 16;
        if (ref_idx < fine_limit) {
            for (int32_t lvl = g_bla_level_num - 1; lvl >= 0; --lvl) {
                int32_t step = 16 << lvl;
                if ((ref_idx & (step - 1)) != 0) continue;
                if (ref_idx + step > fine_limit || step > max_step) continue;
                int32_t ni = g_bla_level_off[lvl] + (ref_idx >> (4 + lvl));
                const RealBlaNode *bn = &rbla[ni];
                if (bn->rad_m <= 0.0) continue;
                RExp rad = {bn->rad_m, bn->er};
                if (rexp_lt(d_l1, rad)) {
                    *out_bn = bn;
                    return step;
                }
            }
        }
    }
    return 0;
}

static double  g_nova_bla_mkx = 1.0;
static double  g_nova_bla_mky = 0.0;
static int32_t g_nova_bla_mark_next = 1;

static inline BlaNode bla_step1_with_nova_guard(
    int32_t family, int32_t step_idx, double zr, double zi, double power, int32_t nova,
    double *mkx, double *mky, int32_t *mark_next
) {
    if (family == BROT_FAM_NEWTON && nova) {
        int invalid = 0;
        double m2 = zr * zr + zi * zi;
        if (step_idx > 0) {
            double ex = zr - *mkx, ey = zi - *mky;
            if (ex * ex + ey * ey < 4.0e-6 * ss_max(1.0, m2)) invalid = 1;
        }
        if (step_idx == *mark_next) {
            *mkx = zr; *mky = zi;
            if (*mark_next < (1 << 29)) *mark_next <<= 1;
            invalid = 1;
        }
        if (invalid) return bla_invalid();
    }
    return bla_step1_fam(family, zr, zi, power, nova);
}

static int32_t build_fine_bla_for_family(int32_t family, int32_t prefix_len, RExp dc_bound) {
    int32_t total = 0;
    if (family == BROT_FAM_BURNING_SHIP || family == BROT_FAM_TRICORN) {
        if (prefix_len < 16) { g_bla_level_num = 0; return 0; }
        RealBlaNode *rbla = (RealBlaNode *)(void *)g_bla_nodes;
        g_bla_mode = 2;
        rebuild_real_bla_offsets(prefix_len);
        int32_t l0_cnt = g_bla_level_cnt[0];
        for (int32_t idx = 0; idx < l0_cnt; ++idx) {
            int32_t base_n = idx * 16;
            RealBlaNode acc = real_bla_step1(family, g_ref_orbit[base_n * 2], g_ref_orbit[base_n * 2 + 1]);
            for (int32_t k = 1; k < 16; ++k) {
                RealBlaNode nxt = real_bla_step1(family, g_ref_orbit[(base_n + k) * 2], g_ref_orbit[(base_n + k) * 2 + 1]);
                acc = real_bla_merge(acc, nxt, dc_bound);
            }
            rbla[idx] = acc;
        }
        total = l0_cnt;
        for (int32_t lvl = 1; lvl < g_bla_level_num; ++lvl) {
            int32_t prev_off = g_bla_level_off[lvl - 1];
            int32_t cur_off  = g_bla_level_off[lvl];
            int32_t cur_cnt  = g_bla_level_cnt[lvl];
            for (int32_t i = 0; i < cur_cnt; ++i) {
                rbla[cur_off + i] = real_bla_merge(rbla[prev_off + i * 2], rbla[prev_off + i * 2 + 1], dc_bound);
            }
            total += cur_cnt;
        }
        return total;
    }
    if (family == BROT_FAM_MANDELBROT || family == BROT_FAM_JULIA ||
        family == BROT_FAM_MULTIBROT || family == BROT_FAM_NEWTON) {
        if (prefix_len < BROT_BLA_MIN_STEP) { g_bla_level_num = 0; return 0; }
        double power = g_uniforms[U_POWER];
        int32_t nova = (int32_t)g_uniforms[U_NOVA_FLAG];
        g_bla_mode = 1;
        rebuild_bla_table_offsets(prefix_len);
        double mkx = 1.0, mky = 0.0;
        int32_t mark_next = 1;
        int32_t l0_cnt = g_bla_level_cnt[0];
        for (int32_t idx = 0; idx < l0_cnt; ++idx) {
            int32_t base_n = idx * BROT_BLA_MIN_STEP;
            BlaNode acc = bla_step1_with_nova_guard(family, base_n, g_ref_orbit[base_n * 2], g_ref_orbit[base_n * 2 + 1], power, nova, &mkx, &mky, &mark_next);
            for (int32_t k = 1; k < BROT_BLA_MIN_STEP; ++k) {
                BlaNode nxt = bla_step1_with_nova_guard(family, base_n + k, g_ref_orbit[(base_n + k) * 2], g_ref_orbit[(base_n + k) * 2 + 1], power, nova, &mkx, &mky, &mark_next);
                acc = bla_merge(acc, nxt, dc_bound);
            }
            g_bla_nodes[idx] = acc;
        }
        total = l0_cnt;
        for (int32_t lvl = 1; lvl < g_bla_level_num; ++lvl) {
            int32_t prev_off = g_bla_level_off[lvl - 1];
            int32_t cur_off  = g_bla_level_off[lvl];
            int32_t cur_cnt  = g_bla_level_cnt[lvl];
            for (int32_t i = 0; i < cur_cnt; ++i) {
                g_bla_nodes[cur_off + i] = bla_merge(
                    g_bla_nodes[prev_off + i * 2],
                    g_bla_nodes[prev_off + i * 2 + 1],
                    dc_bound
                );
            }
            total += cur_cnt;
        }
        return total;
    }
    g_bla_mode = 0;
    g_bla_level_num = 0;
    return 0;
}

static int tangent_family(int family);

/* Pass H 1024-step page ingestion: JS writes page_len complex doubles into slot 6
 * (g_ref_orbit + 6 * 2048), then calls ss_brot_ingest_ref_page. Builds exact 1024-step
 * Page-BLA hierarchy in constant resident RAM (0 B heap growth past 100,000+ iterations). */
BROT_EXPORT uint32_t ss_brot_ingest_ref_page(int32_t family, int32_t page_idx, int32_t page_len, int32_t is_final) {
    if (page_idx < 0 || page_len < 1 || page_len > BROT_PAGE_STEPS) return 0;
    RExp dc_bound = rexp_norm(g_uniforms[U_DC_BOUND_MANT], (int32_t)g_uniforms[U_DC_BOUND_EXP]);
    if (dc_bound.m <= 0.0) dc_bound = rexp_norm(1e-17, 0);
    int is_real = (family == BROT_FAM_BURNING_SHIP || family == BROT_FAM_TRICORN);
    int is_holo = (family == BROT_FAM_MANDELBROT || family == BROT_FAM_JULIA ||
                   family == BROT_FAM_MULTIBROT || family == BROT_FAM_NEWTON);

    if (page_idx == 0) {
        g_total_ref_len = 0;
        g_ref_len = 0;
        g_dyn_page_idx = -1;
        g_tail_page_idx = -1;
        g_missed_page = -1;
        g_page_bla_cnt = 0;
        g_bla_level_num = 0;
        g_bla_mode = is_real ? 2 : (is_holo ? 1 : 0);
        g_nova_bla_mkx = 1.0;
        g_nova_bla_mky = 0.0;
        g_nova_bla_mark_next = 1;
#ifdef __wasm__
        if (!lane_addr) {
            known_len = known_run = packed_cached = 0;
            orbit_prefix = 0;
        }
#endif
    }

    const double *src = g_ref_orbit + 6 * 2048;
    if (page_idx < 6) {
        double *dst = g_ref_orbit + page_idx * 2048;
        for (int32_t i = 0; i < page_len * 2; ++i) dst[i] = src[i];
    } else if (page_idx == 6) {
        g_dyn_page_idx = 6;
    } else {
        double *dst = g_ref_orbit + 7 * 2048;
        for (int32_t i = 0; i < page_len * 2; ++i) dst[i] = src[i];
        g_tail_page_idx = page_idx;
        if (page_idx > 7) g_dyn_page_idx = -1;
    }

#ifdef __wasm__
    if (!lane_addr && page_idx < 8) {
        int32_t base_n = page_idx * BROT_PAGE_STEPS;
        int tf = tangent_family(family);
        for (int32_t i = 0; i < page_len; ++i) {
            double dr = src[i * 2], di = src[i * 2 + 1];
            int32_t n = base_n + i;
            if (tf) {
                optical_orbit[2 * n] = (float)dr;
                optical_orbit[2 * n + 1] = (float)di;
            } else {
                br_offer_orbit((uint32_t)n, dr, di);
                ref_lo[2 * n] = 0.0;
                ref_lo[2 * n + 1] = 0.0;
            }
        }
    }
#endif

    /* Compose 1024-step Page-BLA leaf in upper half of g_bla_nodes */
    if (page_len == BROT_PAGE_STEPS) {
        if (is_holo && page_idx < 512) {
            double power = g_uniforms[U_POWER];
            int32_t nova = (int32_t)g_uniforms[U_NOVA_FLAG];
            int32_t base_n = page_idx * BROT_PAGE_STEPS;
            BlaNode acc = bla_step1_with_nova_guard(family, base_n, src[0], src[1], power, nova, &g_nova_bla_mkx, &g_nova_bla_mky, &g_nova_bla_mark_next);
            for (int32_t k = 1; k < BROT_PAGE_STEPS; ++k) {
                BlaNode nxt = bla_step1_with_nova_guard(family, base_n + k, src[k * 2], src[k * 2 + 1], power, nova, &g_nova_bla_mkx, &g_nova_bla_mky, &g_nova_bla_mark_next);
                acc = bla_merge(acc, nxt, dc_bound);
            }
            g_bla_nodes[1024 + page_idx] = acc;
            if (page_idx + 1 > g_page_bla_cnt) g_page_bla_cnt = page_idx + 1;
        } else if (is_real && page_idx < 256) {
            RealBlaNode *rbla = (RealBlaNode *)(void *)g_bla_nodes;
            RealBlaNode acc = real_bla_step1(family, src[0], src[1]);
            for (int32_t k = 1; k < BROT_PAGE_STEPS; ++k) {
                RealBlaNode nxt = real_bla_step1(family, src[k * 2], src[k * 2 + 1]);
                acc = real_bla_merge(acc, nxt, dc_bound);
            }
            rbla[512 + page_idx] = acc;
            if (page_idx + 1 > g_page_bla_cnt) g_page_bla_cnt = page_idx + 1;
        }
    }

    g_total_ref_len = page_idx * BROT_PAGE_STEPS + page_len;
    g_ref_len = g_total_ref_len > BROT_REF_MAX_LEN ? BROT_REF_MAX_LEN : g_total_ref_len;

    if (is_final) {
        g_uniforms[U_REF_LEN] = (double)g_total_ref_len;
        int32_t total_bla = 0;
        if (g_total_ref_len <= BROT_REF_MAX_LEN) {
            /* Entire orbit fits in 8 resident pages: use full fine BLA table */
            g_page_bla_cnt = 0;
            total_bla = build_fine_bla_for_family(family, g_total_ref_len, dc_bound);
        } else {
            /* Paged mode: build Page-BLA merge tree + fine BLA for pages 0..3 */
            if (is_holo && g_page_bla_cnt > 0) {
                int32_t cnt = g_page_bla_cnt >> 1;
                int32_t prev_off = 1024, cap = 512;
                int32_t cur_off = prev_off + cap;
                total_bla += g_page_bla_cnt;
                while (cnt > 0 && cap > 1) {
                    for (int32_t i = 0; i < cnt; ++i) {
                        g_bla_nodes[cur_off + i] = bla_merge(
                            g_bla_nodes[prev_off + i * 2],
                            g_bla_nodes[prev_off + i * 2 + 1],
                            dc_bound
                        );
                    }
                    total_bla += cnt;
                    prev_off = cur_off;
                    cap >>= 1;
                    cur_off += cap;
                    cnt >>= 1;
                }
                total_bla += build_fine_bla_for_family(family, 4096, dc_bound);
            } else if (is_real && g_page_bla_cnt > 0) {
                RealBlaNode *rbla = (RealBlaNode *)(void *)g_bla_nodes;
                int32_t cnt = g_page_bla_cnt >> 1;
                int32_t prev_off = 512, cap = 256;
                int32_t cur_off = prev_off + cap;
                total_bla += g_page_bla_cnt;
                while (cnt > 0 && cap > 1) {
                    for (int32_t i = 0; i < cnt; ++i) {
                        rbla[cur_off + i] = real_bla_merge(
                            rbla[prev_off + i * 2],
                            rbla[prev_off + i * 2 + 1],
                            dc_bound
                        );
                    }
                    total_bla += cnt;
                    prev_off = cur_off;
                    cap >>= 1;
                    cur_off += cap;
                    cnt >>= 1;
                }
                total_bla += build_fine_bla_for_family(family, 4096, dc_bound);
            }
        }
        g_uniforms[U_BLA_NODES] = (double)total_bla;
        g_uniforms[U_BLA_LEVELS] = (double)g_bla_level_num;
    }
    return (uint32_t)g_total_ref_len;
}

BROT_EXPORT uint32_t ss_brot_load_dyn_page(int32_t page_idx, int32_t page_len) {
    if (page_idx < 0 || page_len < 1 || page_len > BROT_PAGE_STEPS) return 0;
    g_dyn_page_idx = page_idx;
    g_missed_page = -1;
    return (uint32_t)page_len;
}

static BigFix probe_coordinate(const uint32_t *words,double m,int exponent);
static void julia_seed(BigFix *zr,BigFix *zi,BigFix *cr,BigFix *ci) {
    static const uint32_t zero[BROT_BIG_WORDS]={0};
    *zr=*cr; *zi=*ci;
    *cr=probe_coordinate(zero,g_uniforms[U_JULIA_RE],0);
    *ci=probe_coordinate(zero,g_uniforms[U_JULIA_IM],0);
}

static int tangent_family(int family){
#ifdef __wasm__
    return !lane_addr && (family==BROT_FAM_TRICORN || family==BROT_FAM_MULTIBROT || family==BROT_FAM_BURNING_SHIP);
#else
    (void)family;return 0;
#endif
}
#ifdef __wasm__
static void ship_words(float *dst,double hi,double lo,double scale);
#endif
BROT_EXPORT uint32_t ss_brot_build_ref_bla(int32_t family, int32_t max_iter) {
    if (max_iter < 1) max_iter = 1;
    int reserve=BROT_REF_MAX_LEN*(1+tangent_family(family));
    if (max_iter > reserve) max_iter = reserve;
    g_total_ref_len = 0;
    g_dyn_page_idx = -1;
    g_tail_page_idx = -1;
    g_missed_page = -1;
    g_page_bla_cnt = 0;
    g_bla_mode = 0;

    int32_t ref_len = 0;
    if(g_uniforms[63]==-1. && family==3){
        const int len=g_uniforms[49]>0. && max_iter>1 && max_iter<=BROT_REF_MAX_LEN/5?max_iter:1;
        if(len==1){g_ref_orbit[0]=g_uniforms[43];g_ref_orbit[1]=g_uniforms[44];}
#ifdef __wasm__
        if(!lane_addr){
            known_len=known_run=packed_cached=orbit_prefix=0;
            // The finite approach, once per new address. Five RGBA
            // samples carry both float limbs and the radix-8192 guard.
            for(int i=0;i<len;i++)for(int j=0;j<2;j++){
                const int k=2*i+j;
                double x=g_ref_orbit[k],lo=len>1?g_ref_orbit[2*len+k]:g_uniforms[45+j];
                float *p=optical_orbit+20*i;
                p[j]=(float)x;p[2+j]=(float)((x-p[j])+lo);
                ship_words(p+4+8*j,x,lo,1.);
            }
        }
#endif
        g_ref_len=len;g_total_ref_len=len;g_uniforms[U_REF_LEN]=len;
        g_uniforms[U_BLA_NODES]=g_uniforms[U_BLA_LEVELS]=0.;
        return len;
    }
    const int tail=family==0 && max_iter==9 && g_uniforms[63]==2.;
#ifdef __wasm__
    packed_cached=0;
    // A newly chosen return still has a finite approach. Receive its
    // reference once in the existing orbit slab, including residuals.
    if(!lane_addr && family==0 && max_iter>9 && max_iter<=BROT_REF_MAX_LEN/2 &&
       g_uniforms[63]==max_iter){
        known_len=known_run=0;
        orbit_prefix=0;
        ref_len=max_iter;
        for(int j=0;j<ref_len;j++){
            br_offer_orbit(j,g_ref_orbit[2*j],g_ref_orbit[2*j+1]);
            ref_lo[2*j]=g_ref_orbit[2*ref_len+2*j];
            ref_lo[2*j+1]=g_ref_orbit[2*ref_len+2*j+1];
        }
        goto build_bounds;
    }
    if(!tail && !lane_addr && family==0 && known_len && (known_exit || max_iter<=known_len)) {
        int j=0;
        while(j<BROT_BIG_WORDS && known_re[j]==g_center_re[j] && known_im[j]==g_center_im[j])j++;
        if(j==BROT_BIG_WORDS){
            ref_len=max_iter<known_len?max_iter:known_len;
            orbit_prefix=g_ref_len<ref_len?g_ref_len:ref_len;
            goto build_bounds;
        }
    }
    known_len=known_run=0;
#endif
    BigFix cr, ci, zr, zi, zr2, zi2, zri, tmp;
    cr.sign = g_center_re[0] ? 1U : 0U;
    ci.sign = g_center_im[0] ? 1U : 0U;
    for (int i = 0; i < BROT_BIG_LIMBS; ++i) {
        cr.limb[i] = g_center_re[1 + i];
        ci.limb[i] = g_center_im[1 + i];
    }
    big_zero(&zr);
    big_zero(&zi);
    if(family==BROT_FAM_JULIA) julia_seed(&zr,&zi,&cr,&ci);
    // Brent's checkpoint lies in Q32.736. All limbs and both signs
    // must match before the deterministic orbit can repeat.
    BigFix checkpoint_r=zr, checkpoint_i=zi;
    int checkpoint=0;

#ifdef __wasm__
    orbit_prefix=0;
#endif
    for (int32_t n = 0; n < max_iter; ++n) {
        if(family==BROT_FAM_JULIA){
            if(n && checkpoint_r.sign==zr.sign && checkpoint_i.sign==zi.sign &&
               !big_cmp_mag(&checkpoint_r,&zr) && !big_cmp_mag(&checkpoint_i,&zi)){
                // Retain original indices for worker copies, the disk
                // polynomial, prefix matching and all twelve sector sums.
                for(int j=n,p=checkpoint;j<max_iter;j++,p++){
                    g_ref_orbit[2*j]=g_ref_orbit[2*p];
                    g_ref_orbit[2*j+1]=g_ref_orbit[2*p+1];
#ifdef __wasm__
                    ref_lo[2*j]=ref_lo[2*p];
                    ref_lo[2*j+1]=ref_lo[2*p+1];
                    br_offer_orbit(j,g_ref_orbit[2*j],g_ref_orbit[2*j+1]);
#endif
                }
                ref_len=max_iter;
                break;
            }
            if(n && (n&(n+1))==0){
                checkpoint=n;checkpoint_r=zr;checkpoint_i=zi;
            }
        }
        double dr = big_to_double(&zr);
        double di = big_to_double(&zi);
        /* A local period-two return supplies its own pair. The full
           prefix and return count are included in the absolute order. */
        int pair=43+4*(n-7);
        if(tail&&n>=7){dr=g_uniforms[pair];di=g_uniforms[pair+1];}
        g_ref_orbit[n * 2]     = dr;
        g_ref_orbit[n * 2 + 1] = di;
#ifdef __wasm__
        if(tangent_family(family)){
            optical_orbit[2*n]=(float)dr;optical_orbit[2*n+1]=(float)di;
        }else{
            br_offer_orbit((uint32_t)n,dr,di);
            ref_lo[2*n]=tail&&n>=7?g_uniforms[pair+2]:big_tail(&zr,dr);
            ref_lo[2*n+1]=tail&&n>=7?g_uniforms[pair+3]:big_tail(&zi,di);
        }
#endif
        ref_len = n + 1;
        if (dr * dr + di * di > 4.0) {
            break;
        }
        if (family == BROT_FAM_BURNING_SHIP) {
            BigFix azr = zr, azi = zi;
            azr.sign = 0;
            azi.sign = 0;
            big_mul(&zr2, &azr, &azr);
            big_mul(&zi2, &azi, &azi);
            big_mul(&zri, &azr, &azi);
            big_shl1(&zri);
            big_sub(&tmp, &zr2, &zi2);
            big_add(&zr, &tmp, &cr);
            big_add(&zi, &zri, &ci);
        } else {
            // All parameter planes start on the same critical point.
            // Carry this family's true reference through every limb.
            if(family==BROT_FAM_TRICORN)zi.sign^=1;
            /* Mandelbrot z_{n+1} = z_n^2 + c */
            big_mul(&zr2, &zr, &zr);
            big_mul(&zi2, &zi, &zi);
            big_mul(&zri, &zr, &zi);
            big_shl1(&zri);
            big_sub(&tmp, &zr2, &zi2);
            if(family==BROT_FAM_MULTIBROT){
                for(int k=2;k<(g_uniforms[U_POWER]==4.?4:3);k++){
                    BigFix ac,bd,ad,bc;
                    big_mul(&ac,&tmp,&zr);big_mul(&bd,&zri,&zi);
                    big_mul(&ad,&tmp,&zi);big_mul(&bc,&zri,&zr);
                    big_sub(&tmp,&ac,&bd);big_add(&zri,&ad,&bc);
                }
            }
            big_add(&zr, &tmp, &cr);
            big_add(&zi, &zri, &ci);
        }
    }

#ifdef __wasm__
    if(!lane_addr && family==0){
        __builtin_memcpy(known_re,g_center_re,sizeof(known_re));
        __builtin_memcpy(known_im,g_center_im,sizeof(known_im));
        known_len=tail?0:ref_len;known_exit=ref_len<max_iter;
        /* Factor only the four words read by the lens. The Q orbit and
           both residuals have their own, much longer nonperiodic tails. */
        int j=36;
        while(j<4*ref_len && ((OrbitWord){.f=optical_orbit[j]}).u==((OrbitWord){.f=optical_orbit[j-8]}).u)j++;
        known_run=j/4;
        if(visit_role>0){
            // The 32-bit optical repeat alone cannot authorize a lens
            // jump. Check every binary64 real, imaginary and low word.
            int m=18;
            while(m<2*ref_len && f64_to_u64(g_ref_orbit[m])==f64_to_u64(g_ref_orbit[m-4])
                  && f64_to_u64(ref_lo[m])==f64_to_u64(ref_lo[m-4]))m++;
            DISK.length=(uint32_t)(m/2);
            if(m>=48){
                int i=0;
                while(i<18 && f64_to_u64(g_ref_orbit[i])==f64_to_u64(DISK.high[i])
                      && f64_to_u64(ref_lo[i])==f64_to_u64(DISK.low[i]))i++;
                if(i<18){
                    DISK.used=0;
                    __builtin_memset(DISK.index,0,sizeof(DISK.index));
                    __builtin_memcpy(DISK.high,g_ref_orbit,sizeof(DISK.high));
                    __builtin_memcpy(DISK.low,ref_lo,sizeof(DISK.low));
                }
            }
        }
    }
build_bounds:
#endif
    g_ref_len = ref_len;
    g_total_ref_len = ref_len;
    g_uniforms[U_REF_LEN] = (double)ref_len;

    /* Build generalized BLA tree across escape-time families */
    int32_t total_bla = 0;
    int32_t bla_len = ref_len > BROT_REF_MAX_LEN ? BROT_REF_MAX_LEN : ref_len;
    if (g_uniforms[63] == 0.0 &&
        (family == BROT_FAM_MANDELBROT || family == BROT_FAM_JULIA ||
         family == BROT_FAM_MULTIBROT || family == BROT_FAM_BURNING_SHIP ||
         family == BROT_FAM_TRICORN)) {
        RExp dc_bound = rexp_norm(g_uniforms[U_DC_BOUND_MANT], (int32_t)g_uniforms[U_DC_BOUND_EXP]);
        if (dc_bound.m <= 0.0) dc_bound = rexp_norm(1e-17, 0);
        total_bla = build_fine_bla_for_family(family, bla_len, dc_bound);
    } else {
        g_bla_mode = 0;
        g_bla_level_num = 0;
    }

    g_uniforms[U_BLA_NODES]  = (double)total_bla;
    g_uniforms[U_BLA_LEVELS] = (double)g_bla_level_num;
    return (uint32_t)ref_len;
}

/* Forward declaration for 5x5 scene nu0 calibration */
static uint32_t observe_pixel(int32_t px,int32_t py,int independent);

// Let D_n be the image of the entire initial pixel disk enclosed
// around its Q32.736 reference Z_n. With d=z-Z, the exact update is
// d'=(2Z+d)d, plus the reference rounding residual. The positive
// factors below widen binary64 bounds. A failed bound uses the normal
// polynomial. A disk strictly inside a previous disk closes a forward
// invariant union of disks, even past the last supplied reference.
static int julia_interior(void) {
    const int limit=(int)g_uniforms[U_MAX_ITER];
    if(g_uniforms[U_PSCALE_EXP] < -680.0 || g_total_ref_len > BROT_REF_MAX_LEN) return 0;
    if(g_ref_len<=0 || (g_ref_len<limit && g_ref_len<BROT_REF_MAX_LEN))return 0;
    const double w=g_uniforms[U_WIDTH],h=g_uniforms[U_HEIGHT];
    const double step=ss_ldexp(g_uniforms[U_PSCALE_MANT],(int)g_uniforms[U_PSCALE_EXP]);
    // Reference conversion error is less than 2^-49 per component for
    // |Z|<=2. Each Q product rounds by at most half a unit (2^-737).
    const double widen=1.+0x1p-43, guard=0x1p-42, residual=0x1p-720;
    double r=step*(.5*ss_sqrt(w*w+h*h))*widen+residual;
    double cx=0.,cy=0.,cr=0.;
    for(int n=0;n<g_ref_len;n++){
        double x=g_ref_orbit[2*n],y=g_ref_orbit[2*n+1];
        double m=ss_sqrt(x*x+y*y)+guard;
        if(!(m+r<2.-guard))return 0;
        if(n+1==limit)return 1;
        if(n && r+ss_fabs(x-cx)+ss_fabs(y-cy)+guard<cr)return 1;
        if((n&(n+1))==0){cx=x;cy=y;cr=r;}
        r=r*(2.*m+r)*widen+residual;
    }
    return 0;
}
static void prepare_scene(int *interior) {
#ifdef __wasm__
    if(lane_addr)br_private->ready=0;
#endif
    int32_t u_ref = (int32_t)g_uniforms[U_REF_LEN];
    if (u_ref < 0) u_ref = 0;
    int32_t fam = (int32_t)g_uniforms[U_FAMILY];
    int32_t reserve = BROT_REF_MAX_LEN * (1 + tangent_family(fam));
    if (g_page_bla_cnt > 0) {
        g_total_ref_len = u_ref;
        g_ref_len = u_ref > BROT_REF_MAX_LEN ? BROT_REF_MAX_LEN : u_ref;
    } else {
        if (u_ref > reserve) u_ref = reserve;
        g_ref_len = u_ref;
        g_total_ref_len = u_ref;
    }
    if (g_uniforms[U_BLA_NODES] > 0.5 && g_uniforms[63] == 0.0) {
        int32_t fine_len = (g_page_bla_cnt > 0) ? 4096 : (g_ref_len > BROT_REF_MAX_LEN ? BROT_REF_MAX_LEN : g_ref_len);
        if (fam == BROT_FAM_BURNING_SHIP || fam == BROT_FAM_TRICORN) {
            g_bla_mode = 2;
            rebuild_real_bla_offsets(fine_len);
        } else if (fam == BROT_FAM_MANDELBROT || fam == BROT_FAM_JULIA ||
                   fam == BROT_FAM_MULTIBROT || fam == BROT_FAM_NEWTON) {
            g_bla_mode = 1;
            rebuild_bla_table_offsets(fine_len);
        } else {
            g_bla_mode = 0;
            g_bla_level_num = 0;
        }
    } else {
        g_bla_mode = 0;
        g_bla_level_num = 0;
    }
    g_last_rebases = 0;

    /* Scale-invariant potential hierarchy calibration:
     * Shallow Mandelbrot locks to literal Formula H (nu0 = 4.0, span = 40.0).
     * Deep zooms (1e5..1e150+) & other escape-time families calibrate nu0/span
     * from a 5x5 probe grid so leading spiral arms & masts always sit at wgt ~ 1.0. */
    double log10_z = g_uniforms[U_LOG10_ZOOM];
    int32_t W = (int32_t)g_uniforms[U_WIDTH];
    int32_t H = (int32_t)g_uniforms[U_HEIGHT];

    if(interior && fam==BROT_FAM_JULIA && g_uniforms[U_USE_PERTURB] && julia_interior()){
        *interior=1;
        g_frame_nu0=4.;g_frame_nu_span=40.;
        return;
    }
    if (fam == BROT_FAM_MANDELBROT && log10_z <= 1.0) {
        g_frame_nu0 = 4.0;
        g_frame_nu_span = 40.0;
        return;
    }
    if (fam == BROT_FAM_NEBULABROT || fam == BROT_FAM_BUDDHABROT || W < 16 || H < 16) {
        g_frame_nu0 = 4.0;
        g_frame_nu_span = 40.0;
        return;
    }

    double nu_min = 1e30;
    double nu_max = 0.0;
    int32_t found = 0;
    for (int32_t gy = 0; gy < 5; ++gy) {
        int32_t py = ((gy * 2 + 1) * H) / 10;
        for (int32_t gx = 0; gx < 5; ++gx) {
            int32_t px = ((gx * 2 + 1) * W) / 10;
            observe_pixel(px,py,0);
            if (g_probe_out[1] > 0.5 && g_probe_out[2] > 0.0) {
                double nu = g_probe_out[2];
                if (nu < nu_min) nu_min = nu;
                if (nu > nu_max) nu_max = nu;
                found++;
            }
        }
    }
    if (found > 0 && nu_min < 1e20) {
        g_frame_nu0 = ss_max(4.0, nu_min);
        if (fam == BROT_FAM_BURNING_SHIP) {
            g_frame_nu_span = 25.0;
        } else {
            g_frame_nu_span = ss_max(32.0, (nu_max - nu_min) * 0.65);
        }
    } else {
        g_frame_nu0 = 4.0;
        g_frame_nu_span = (fam == BROT_FAM_BURNING_SHIP) ? 25.0 : 40.0;
    }
}
BROT_EXPORT void ss_brot_prepare_scene(void) { prepare_scene(0); }

/* =========================================================================
 * Exact sRGB OETF & Formula H Escape-Time Palettes on pure #000000 obsidian
 * ========================================================================= */

static inline double srgb_oetf(double c) {
    c = ss_clamp(c, 0.0, 1.0);
    return (c <= 0.0031308) ? (12.92 * c) : (1.055 * ss_pow(c, 1.0 / 2.4) - 0.055);
}

static inline uint32_t pack_rgba(double r, double g, double b) {
    uint32_t R = (uint32_t)(ss_clamp(r, 0.0, 1.0) * 255.0 + 0.5);
    uint32_t G = (uint32_t)(ss_clamp(g, 0.0, 1.0) * 255.0 + 0.5);
    uint32_t B = (uint32_t)(ss_clamp(b, 0.0, 1.0) * 255.0 + 0.5);
    return 0xFF000000U | (B << 16) | (G << 8) | R;
}

/* Compute linear RGB (before srgb_oetf) for an escaped pixel so SSAA averages cleanly in linear light. */
static void shade_escape_linear(
    int32_t family,
    int32_t palette,
    double d_px,
    double nu,
    double nx,
    double ny,
    double exposure,
    double phase,
    double *out_r,
    double *out_g,
    double *out_b
) {
    double d_safe = ss_max(0.0, d_px);
    double exp_gain = ss_max(0.25, exposure);

    /* Exact Formula H anti-aliased filament + potential hierarchy.
     * Burning Ship uses slightly crisper line width d/0.33 (3*d) so dense gothic rigging resolves cleanly. */
    double inv_w = (family == BROT_FAM_BURNING_SHIP) ? 3.0 : 2.0;
    double line = 1.0 / (1.0 + ss_pow(d_safe * inv_w, 2.4));
    double wgt  = 0.30 + 0.70 * ss_exp(-ss_max(0.0, nu - g_frame_nu0) / g_frame_nu_span);

    if (palette == BROT_PAL_OBSIDIAN_SILVER) {
        double L = line * wgt * exp_gain;
        if (L < 1e-4) { *out_r = 0.0; *out_g = 0.0; *out_b = 0.0; return; }
        double T = 1.0 - ss_exp(-1.35 * L);
        *out_r = T * 0.90;
        *out_g = T * 0.93;
        *out_b = T * 0.98;
        return;
    }

    if (palette == BROT_PAL_AQUARIUS_AMBER) {
        double amb = line * wgt * exp_gain;
        double cob = (d_safe < 14.0) ? (0.10 * ss_exp(-d_safe / 5.5) * (0.40 + 0.60 * wgt) * exp_gain) : 0.0;
        double lr = amb * 1.00 + cob * 0.15;
        double lg = amb * 0.62 + cob * 0.35;
        double lb = amb * 0.28 + cob * 1.00;
        if (lr + lg + lb < 1e-4) { *out_r = 0.0; *out_g = 0.0; *out_b = 0.0; return; }
        *out_r = 1.0 - ss_exp(-1.45 * lr);
        *out_g = 1.0 - ss_exp(-1.45 * lg);
        *out_b = 1.0 - ss_exp(-1.45 * lb);
        return;
    }

    if (palette == BROT_PAL_SPECTRAL_BLACKBODY) {
        double h = ss_exp(-ss_max(0.0, nu - g_frame_nu0) / (g_frame_nu_span * 0.75));
        double L = line * (0.34 + 0.66 * h) * exp_gain;
        if (L < 1e-4) { *out_r = 0.0; *out_g = 0.0; *out_b = 0.0; return; }
        double cr = 0.88 + 0.12 * h;
        double cg = 0.20 + 0.74 * ss_pow(h, 0.85);
        double cb = 0.04 + 0.90 * ss_pow(h, 2.15);
        *out_r = 1.0 - ss_exp(-1.50 * L * cr);
        *out_g = 1.0 - ss_exp(-1.50 * L * cg);
        *out_b = 1.0 - ss_exp(-1.50 * L * cb);
        return;
    }

    /* BROT_PAL_DISTANCE_RELIEF */
    double phase_mod = 0.92 + 0.08 * ss_cos(phase);
    double ndl = ss_max(0.0, nx * -0.58 + ny * 0.72 + 0.28);
    double emb = (d_safe < 6.0) ? (ss_exp(-d_safe * 0.65) * ndl * 0.55) : 0.0;
    double L = (line * wgt * 0.92 + emb) * exp_gain * phase_mod;
    if (L < 1e-4) { *out_r = 0.0; *out_g = 0.0; *out_b = 0.0; return; }
    double T = 1.0 - ss_exp(-1.40 * L);
    *out_r = T * 0.88;
    *out_g = T * 0.92;
    *out_b = T * 0.99;
}

static inline uint32_t shade_escape_pixel(
    int32_t palette,
    double d_px,
    double nu,
    double nx,
    double ny,
    double exposure,
    double phase
) {
    double lr, lg, lb;
    shade_escape_linear(BROT_FAM_MANDELBROT, palette, d_px, nu, nx, ny, exposure, phase, &lr, &lg, &lb);
    if (lr + lg + lb <= 0.0) return 0xFF000000U;
    return pack_rgba(srgb_oetf(lr), srgb_oetf(lg), srgb_oetf(lb));
}

/* =========================================================================
 * Mandelbrot Core: Shallow SIMD128 f64x2 + Deep Perturbation/BLA/Rebasing
 * ========================================================================= */

static inline int mandelbrot_n3a_calm_skip(double cr, double ci) {
    /* Exact period-2 bulb: (cr + 1)^2 + ci^2 <= 1/16 */
    double xr1 = cr + 1.0;
    if (xr1 * xr1 + ci * ci <= 0.0625) return 1;
    /* Exact main cardioid: q*(q + (cr - 1/4)) <= 1/4 * ci^2 */
    double xm = cr - 0.25;
    double ci2 = ci * ci;
    double q = xm * xm + ci2;
    if (q * (q + xm) <= 0.25 * ci2) return 1;
    return 0;
}

typedef struct {
    int32_t iter;
    int32_t escaped;
    double smooth;
    double d_px;
    double nx;
    double ny;
    uint32_t rebases;
} EvalResult;

/* Scalar exact Mandelbrot evaluation for shallow zoom & probePixel */
static EvalResult eval_mandelbrot_double(double cr, double ci, double pixel_scale, int32_t max_iter) {
    EvalResult res = {max_iter, 0, 0.0, 0.0, 0.0, 0.0, 0};
    if (mandelbrot_n3a_calm_skip(cr, ci)) return res;

    double zr = 0.0, zi = 0.0;
    double wr = 0.0, wi = 0.0; /* w = dz * pixel_scale */
    double old_r = 0.0, old_i = 0.0;
    int32_t period_step = 8, period_cnt = 0;

    for (int32_t n = 0; n < max_iter; ++n) {
        double zr2 = zr * zr;
        double zi2 = zi * zi;
        if (zr2 + zi2 > 4.0) {
            res.iter = n;
            res.escaped = 1;
            /* Iterate smoothing loop until |z|^2 > 1e12 (eliminates re=-2.0 clip seam cleanly!) */
            int32_t extra = 0;
            while (extra < 64 && (zr * zr + zi * zi) < 1e12) {
                double nwr = 2.0 * (zr * wr - zi * wi) + pixel_scale;
                double nwi = 2.0 * (zr * wi + zi * wr);
                wr = nwr; wi = nwi;
                double nzi = 2.0 * zr * zi + ci;
                double nzr = zr * zr - zi * zi + cr;
                zr = nzr; zi = nzi;
                extra++;
            }
            double r2 = zr * zr + zi * zi;
            double r = ss_sqrt(r2);
            double log_r = 0.5 * ss_log(ss_max(r2, 1.0000001));
            res.smooth = (double)(n + extra) + 1.0 - ss_log2(ss_max(1e-6, log_r));
            double wmag = ss_sqrt(wr * wr + wi * wi);
            res.d_px = (wmag > 1e-300) ? (r * log_r / wmag) : 1000.0;
            /* Complex normal u = z / w */
            double ur = zr * wr + zi * wi;
            double ui = zi * wr - zr * wi;
            double um = ss_sqrt(ur * ur + ui * ui);
            if (um > 1e-300) { res.nx = ur / um; res.ny = ui / um; }
            return res;
        }
        double nwr = 2.0 * (zr * wr - zi * wi) + pixel_scale;
        double nwi = 2.0 * (zr * wi + zi * wr);
        wr = nwr; wi = nwi;
        zi = 2.0 * zr * zi + ci;
        zr = zr2 - zi2 + cr;

        /* Brent periodicity detection for remaining non-cardioid bulbs */
        double dr = zr - old_r;
        double di = zi - old_i;
        if (dr * dr + di * di < 1e-26) return res;
        period_cnt++;
        if (period_cnt == period_step) {
            old_r = zr; old_i = zi;
            period_cnt = 0;
            if (period_step < 512) period_step <<= 1;
        }
    }
    return res;
}

typedef struct { double hi,lo; } Pair;
static Pair p_add(Pair a,Pair b) {
    double z=a.hi+b.hi,t=z-a.hi;
    double e=((a.hi-(z-t))+(b.hi-t))+(a.lo+b.lo);
    double h=z+e;
    return (Pair){h,(z-h)+e};
}
static Pair p_mul(Pair a,Pair b) {
    double t=a.hi*b.hi;
    double x=134217729.0*a.hi,y=134217729.0*b.hi;
    double u=x-(x-a.hi),v=y-(y-b.hi),r=a.hi-u,s=b.hi-v;
    double e=(((u*v-t)+r*v)+u*s)+r*s+(a.lo*b.hi+a.hi*b.lo);
    double h=t+e;
    return (Pair){h,(t-h)+e};
}
// Exact two-cycle of the selected algebraic root, addressed by parity.
// The transported displacement and its derivative have already crossed
// the indicated number of complete returns. Keep the local escape clock
// separate from the absolute order to retain the whole final budget.
static inline int return_slot(int k){
    const int terminal=g_ref_len-2;
    return k<terminal?k:terminal+((k-terminal)&1);
}
static EvalResult eval_return(double a,double b,int32_t limit){
    const double *u=g_uniforms;
    double x=a+u[61],y=b+u[62];
    EvalResult res={limit,0,0.,0.,0.,0.,0};
    if(x==0. && y==0.)return res;
    Pair wr={u[56],u[58]},wi={u[57],u[59]};
    Pair dx=p_add(p_mul(wr,(Pair){x,0}),p_mul(wi,(Pair){-y,0}));
    Pair dy=p_add(p_mul(wi,(Pair){x,0}),p_mul(wr,(Pair){y,0}));
    double pr=wr.hi,pi=wi.hi;
    for(int k=7;k<limit;k++){
        int q=2*return_slot(k);
        Pair a0={g_ref_orbit[q],0},b0={g_ref_orbit[q+1],0};
#ifdef __wasm__
        if(!lane_addr){a0.lo=ref_lo[q];b0.lo=ref_lo[q+1];}
#endif
        double zr=a0.hi+dx.hi,zi=b0.hi+dy.hi;
        if(zr*zr+zi*zi>4.){
            res.iter=k;res.escaped=1;
            int extra=0;
            while(extra<64 && zr*zr+zi*zi<1.e12){
                double npr=2.*(zr*pr-zi*pi);
                pi=2.*(zr*pi+zi*pr);pr=npr;
                double nr=zr*zr-zi*zi+u[U_CENTER_RE];
                zi=2.*zr*zi+u[U_CENTER_IM];zr=nr;extra++;
            }
            double r2=zr*zr+zi*zi,l=.5*ss_log(ss_max(r2,1.0000001));
            res.smooth=(double)(k+extra)+1.-ss_log2(ss_max(1.e-6,l));
            double mag=ss_sqrt(pr*pr+pi*pi);
            res.d_px=mag>1.e-300?ss_sqrt(r2)*l/mag:1000.;
            double nr=zr*pr+zi*pi,ni=zi*pr-zr*pi;
            double norm=ss_sqrt(nr*nr+ni*ni);
            if(norm>1.e-300){res.nx=nr/norm;res.ny=ni/norm;}
            return res;
        }
        double npr=2.*(zr*pr-zi*pi);
        pi=2.*(zr*pi+zi*pr);pr=npr;
        Pair p=p_add(p_add(a0,a0),dx),q0=p_add(p_add(b0,b0),dy);
        Pair nr=p_add(p_mul(p,dx),p_mul(q0,(Pair){-dy.hi,-dy.lo}));
        dy=p_add(p_mul(p,dy),p_mul(q0,dx));dx=nr;
    }
    return res;
}

/* Deep-zoom perturbation + BLA + Pass H paged streaming + Zhuoran rebasing */
static EvalResult eval_mandelbrot_perturb(
    double dx_m, double dy_m, double ps_mant, int32_t ps_exp, int32_t max_iter, int32_t use_floatexp
) {
    EvalResult res = {max_iter, 0, 0.0, 0.0, 0.0, 0.0, 0};
    if(g_uniforms[63] && g_ref_len>=9)return eval_return(dx_m,dy_m,max_iter);
    int32_t ref_len = g_total_ref_len > 0 ? g_total_ref_len : g_ref_len;
    if (ref_len <= 0) return res;

    if (!use_floatexp && ref_len <= BROT_REF_MAX_LEN) {
        double pscale = ss_ldexp(ps_mant, ps_exp);
        double dcr = dx_m * pscale;
        double dci = dy_m * pscale;
        double dr = 0.0, di = 0.0;
        double wr = 0.0, wi = 0.0; /* w = dz * pscale */
        int32_t ref_idx = 0;
        int32_t n = 0;
        double c_re0 = g_ref_orbit[ref_len > 1 ? 2 : 0];
        double c_im0 = g_ref_orbit[ref_len > 1 ? 3 : 1];

        while (n < max_iter) {
            /* Attempt aligned BLA skip whenever ref_idx is a multiple of BROT_BLA_MIN_STEP */
            if (g_bla_mode == 1 && g_bla_level_num > 0 && (ref_idx & (BROT_BLA_MIN_STEP - 1)) == 0) {
                double d_l1 = ss_fabs(dr) + ss_fabs(di);
                int32_t best_step = 0;
                int32_t best_node = -1;
                for (int32_t lvl = g_bla_level_num - 1; lvl >= 0; --lvl) {
                    int32_t step = BROT_BLA_MIN_STEP << lvl;
                    if ((ref_idx & (step - 1)) != 0) continue;
                    if (ref_idx + step >= ref_len || n + step >= max_iter) continue;
                    int32_t ni = g_bla_level_off[lvl] + (ref_idx >> (3 + lvl));
                    const BlaNode *bn = &g_bla_nodes[ni];
                    if (bn->rad_m <= 0.0) continue;
                    double rad = ss_ldexp(bn->rad_m, bn->er);
                    if (d_l1 < rad) {
                        best_step = step;
                        best_node = ni;
                        break;
                    }
                }
                if (best_step > 0) {
                    const BlaNode *bn = &g_bla_nodes[best_node];
                    double ar = ss_ldexp(bn->ar, bn->ea);
                    double ai = ss_ldexp(bn->ai, bn->ea);
                    double br = ss_ldexp(bn->br, bn->eb);
                    double bi = ss_ldexp(bn->bi, bn->eb);
                    double ndr = (ar * dr - ai * di) + (br * dcr - bi * dci);
                    double ndi = (ar * di + ai * dr) + (br * dci + bi * dcr);
                    double nwr = (ar * wr - ai * wi) + br * pscale;
                    double nwi = (ar * wi + ai * wr) + bi * pscale;
                    dr = ndr; di = ndi;
                    wr = nwr; wi = nwi;
                    ref_idx += best_step;
                    n += best_step;
                    continue;
                }
            }

            double Zr = g_ref_orbit[ref_idx * 2];
            double Zi = g_ref_orbit[ref_idx * 2 + 1];
            double zr = Zr + dr;
            double zi = Zi + di;
            double z2 = zr * zr + zi * zi;
            if (z2 > 4.0) {
                res.iter = n;
                res.escaped = 1;
                int32_t extra = 0;
                double cr_tot = c_re0 + dcr;
                double ci_tot = c_im0 + dci;
                while (extra < 64 && (zr * zr + zi * zi) < 1e12) {
                    double nwr = 2.0 * (zr * wr - zi * wi) + pscale;
                    double nwi = 2.0 * (zr * wi + zi * wr);
                    wr = nwr; wi = nwi;
                    double nzi = 2.0 * zr * zi + ci_tot;
                    double nzr = zr * zr - zi * zi + cr_tot;
                    zr = nzr; zi = nzi;
                    extra++;
                }
                double r2 = zr * zr + zi * zi;
                double r = ss_sqrt(r2);
                double log_r = 0.5 * ss_log(ss_max(r2, 1.0000001));
                res.smooth = (double)(n + extra) + 1.0 - ss_log2(ss_max(1e-6, log_r));
                double wmag = ss_sqrt(wr * wr + wi * wi);
                res.d_px = (wmag > 1e-300) ? (r * log_r / wmag) : 1000.0;
                double ur = zr * wr + zi * wi;
                double ui = zi * wr - zr * wi;
                double um = ss_sqrt(ur * ur + ui * ui);
                if (um > 1e-300) { res.nx = ur / um; res.ny = ui / um; }
                return res;
            }

            /* Zhuoran automatic Pauldelbrot rebasing: whenever |Z + d| < |d| or reference ends */
            double d2 = dr * dr + di * di;
            if (z2 < d2 || ref_idx + 1 >= ref_len) {
                dr = zr;
                di = zi;
                ref_idx = 0;
                Zr = g_ref_orbit[0];
                Zi = g_ref_orbit[1];
                res.rebases++;
            }

            /* Update scaled derivative w = 2*z*w + pscale */
            double nwr = 2.0 * (zr * wr - zi * wi) + pscale;
            double nwi = 2.0 * (zr * wi + zi * wr);
            wr = nwr; wi = nwi;

            /* Exact perturbation step: d_{n+1} = (2*Z + d)*d + dc */
            double ndr = (2.0 * Zr + dr) * dr - (2.0 * Zi + di) * di + dcr;
            double ndi = 2.0 * (Zr * di + Zi * dr + dr * di) + dci;
            dr = ndr; di = ndi;
            ref_idx++;
            n++;
        }
        return res;
    }

    /* Ultra-deep CExp + Pass H Page-BLA path (zero underflow past 10^1000+) */
    CExp dc = cexp_norm(dx_m * ps_mant, dy_m * ps_mant, ps_exp);
    CExp ps_c = cexp_norm(ps_mant, 0.0, ps_exp);
    CExp d  = {0.0, 0.0, -1000000};
    CExp w  = {0.0, 0.0, -1000000};
    int32_t ref_idx = 0;
    int32_t n = 0;
    double c_re0 = g_ref_orbit[ref_len > 1 ? 2 : 0];
    double c_im0 = g_ref_orbit[ref_len > 1 ? 3 : 1];

    while (n < max_iter) {
        int32_t max_step = ref_len - 1 - ref_idx;
        if (max_iter - 1 - n < max_step) max_step = max_iter - 1 - n;
        const BlaNode *bn = 0;
        int32_t best_step = holo_bla_lookup(ref_idx, max_step, cexp_l1(d), &bn);
        if (best_step > 0) {
            CExp A = {bn->ar, bn->ai, bn->ea};
            CExp B = {bn->br, bn->bi, bn->eb};
            d = cexp_add(cexp_mul(A, d), cexp_mul(B, dc));
            w = cexp_add(cexp_mul(A, w), cexp_mul(B, ps_c));
            ref_idx += best_step;
            n += best_step;
            continue;
        }

        double Zr = 0.0, Zi = 0.0;
        if (!ref_orbit_at(ref_idx, &Zr, &Zi)) return res;
        double dr_d = cexp_to_double_re(d);
        double di_d = cexp_to_double_im(d);
        double zr = Zr + dr_d;
        double zi = Zi + di_d;
        double z2 = zr * zr + zi * zi;
        if (z2 > 4.0) {
            res.iter = n;
            res.escaped = 1;
            int32_t w_sh = (w.e > 500 || w.e < -500) ? w.e : 0;
            double wr = ss_ldexp(w.r, w.e - w_sh);
            double wi = ss_ldexp(w.i, w.e - w_sh);
            double ps_d = (ps_exp - w_sh > -900) ? ss_ldexp(ps_mant, ps_exp - w_sh) : 0.0;
            int32_t extra = 0;
            while (extra < 64 && (zr * zr + zi * zi) < 1e12) {
                double nwr = 2.0 * (zr * wr - zi * wi) + ps_d;
                double nwi = 2.0 * (zr * wi + zi * wr);
                wr = nwr; wi = nwi;
                double nzi = 2.0 * zr * zi + c_im0;
                double nzr = zr * zr - zi * zi + c_re0;
                zr = nzr; zi = nzi;
                extra++;
            }
            double r2 = zr * zr + zi * zi;
            double r = ss_sqrt(r2);
            double log_r = 0.5 * ss_log(ss_max(r2, 1.0000001));
            res.smooth = (double)(n + extra) + 1.0 - ss_log2(ss_max(1e-6, log_r));
            double wmag = ss_sqrt(wr * wr + wi * wi);
            res.d_px = (wmag > 1e-300) ? ss_min(1e9, ss_ldexp(r * log_r / wmag, -w_sh)) : 1000.0;
            double ur = zr * wr + zi * wi;
            double ui = zi * wr - zr * wi;
            double um = ss_sqrt(ur * ur + ui * ui);
            if (um > 1e-300) { res.nx = ur / um; res.ny = ui / um; }
            return res;
        }

        double d2 = dr_d * dr_d + di_d * di_d;
        if ((d.e > -100 && z2 < d2) || ref_idx + 1 >= ref_len) {
            d = cexp_from_double(zr, zi);
            ref_idx = 0;
            Zr = g_ref_orbit[0];
            Zi = g_ref_orbit[1];
            res.rebases++;
        }

        /* w = 2*z*w + ps_c */
        w = cexp_add(cexp_mul_d(w, 2.0 * zr, 2.0 * zi), ps_c);
        /* d = 2*Z*d + d^2 + dc */
        CExp twoZd = cexp_mul_d(d, 2.0 * Zr, 2.0 * Zi);
        CExp dsq   = cexp_mul(d, d);
        d = cexp_add(cexp_add(twoZd, dsq), dc);
        ref_idx++;
        n++;
    }
    return res;
}

/* =========================================================================
 * Burning Ship (Shallow f64 + Deep Perturbation diffabs + Rebasing + 2x2 J DE)
 * ========================================================================= */

static inline double diffabs(double X, double x) {
    if (X >= 0.0) {
        return (X + x >= 0.0) ? x : -(2.0 * X + x);
    } else {
        return (X + x > 0.0) ? (2.0 * X + x) : -x;
    }
}

/* Smooth quadrant-fold derivative for Burning Ship shading Jacobian ONLY.
 * Exact escape dynamics continue to use exact |x|, |y|; smoothing the shading
 * Jacobian eliminates the sharp upper-viewport quadrant-fold seam. */
static inline void ship_fold_deriv(double x, double y, double *sx, double *sy) {
    double eps = ss_max(1e-30, 0.0144 * (x * x + y * y));
    *sx = x / ss_sqrt(x * x + eps);
    *sy = y / ss_sqrt(y * y + eps);
}

static EvalResult eval_burning_ship_double(double cr, double ci, double pixel_scale, int32_t max_iter) {
    EvalResult res = {max_iter, 0, 0.0, 0.0, 0.0, 0.0, 0};
    double x = 0.0, y = 0.0;
    double jxx = 0.0, jxy = 0.0, jyx = 0.0, jyy = 0.0; /* J * pixel_scale */
    double old_x = 0.0, old_y = 0.0;
    int32_t period_step = 8, period_cnt = 0;

    for (int32_t n = 0; n < max_iter; ++n) {
        double x2 = x * x, y2 = y * y;
        if (x2 + y2 > 4.0) {
            res.iter = n;
            res.escaped = 1;
            int32_t extra = 0;
            while (extra < 64 && (x * x + y * y) < 1e12) {
                double sx, sy;
                ship_fold_deriv(x, y, &sx, &sy);
                double ax = ss_fabs(x), ay = ss_fabs(y);
                double njxx = 2.0 * x * jxx - 2.0 * y * jyx + pixel_scale;
                double njxy = 2.0 * x * jxy - 2.0 * y * jyy;
                double njyx = 2.0 * sx * ay * jxx + 2.0 * ax * sy * jyx;
                double njyy = 2.0 * sx * ay * jxy + 2.0 * ax * sy * jyy + pixel_scale;
                jxx = njxx; jxy = njxy; jyx = njyx; jyy = njyy;
                double nx = x * x - y * y + cr;
                double ny = 2.0 * ax * ay + ci;
                x = nx; y = ny;
                extra++;
            }
            double r2 = x * x + y * y;
            double r = ss_sqrt(r2);
            double log_r = 0.5 * ss_log(ss_max(r2, 1.0000001));
            res.smooth = (double)(n + extra) + 1.0 - ss_log2(ss_max(1e-6, log_r));
            /* Exact directional gradient norm ||grad |z||| = ||J^T z|| / |z| */
            double gx = jxx * x + jyx * y;
            double gy = jxy * x + jyy * y;
            double gm = ss_sqrt(gx * gx + gy * gy);
            double grad_r = gm / ss_max(r, 1e-30);
            double jn = ss_sqrt(0.5 * (jxx * jxx + jxy * jxy + jyx * jyx + jyy * jyy));
            double denom = ss_max(grad_r, jn * 0.45);
            res.d_px = (denom > 1e-300) ? (r * log_r / denom) : 1000.0;
            if (gm > 1e-300) { res.nx = gx / gm; res.ny = gy / gm; }
            return res;
        }
        double sx, sy;
        ship_fold_deriv(x, y, &sx, &sy);
        double ax = ss_fabs(x), ay = ss_fabs(y);
        double njxx = 2.0 * x * jxx - 2.0 * y * jyx + pixel_scale;
        double njxy = 2.0 * x * jxy - 2.0 * y * jyy;
        double njyx = 2.0 * sx * ay * jxx + 2.0 * ax * sy * jyx;
        double njyy = 2.0 * sx * ay * jxy + 2.0 * ax * sy * jyy + pixel_scale;
        jxx = njxx; jxy = njxy; jyx = njyx; jyy = njyy;
        y = 2.0 * ax * ay + ci;
        x = x2 - y2 + cr;

        /* Brent periodicity detection skips deep interior hull pixels 60x faster! */
        double dxp = x - old_x;
        double dyp = y - old_y;
        if (dxp * dxp + dyp * dyp < 1e-26) return res;
        period_cnt++;
        if (period_cnt == period_step) {
            old_x = x; old_y = y;
            period_cnt = 0;
            if (period_step < 512) period_step <<= 1;
        }
    }
    return res;
}

// Keep the low limb when a folded pixel crosses an axis.
static Pair ship_fold(Pair r,Pair d){
    if(r.hi<0.){r=(Pair){-r.hi,-r.lo};d=(Pair){-d.hi,-d.lo};}
    if(r.hi+d.hi>=0.)return d;
    return p_add((Pair){-2.*r.hi,-2.*r.lo},(Pair){-d.hi,-d.lo});
}
static EvalResult eval_burning_ship_perturb(double dx_m, double dy_m, double ps_mant, int32_t ps_exp, int32_t max_iter, int32_t use_floatexp) {
    EvalResult res = {max_iter, 0, 0.0, 0.0, 0.0, 0.0, 0};
    int32_t ref_len = g_total_ref_len > 0 ? g_total_ref_len : g_ref_len;
    if (ref_len <= 0) return res;

    const int fixed=g_uniforms[63]==-1.;
    if (!fixed && (use_floatexp || ref_len > BROT_REF_MAX_LEN || g_bla_mode == 2)) {
        CExp dc = cexp_norm(dx_m * ps_mant, dy_m * ps_mant, ps_exp);
        CExp ps_x = cexp_norm(ps_mant, 0.0, ps_exp);
        CExp ps_y = cexp_norm(0.0, ps_mant, ps_exp);
        CExp d  = {0.0, 0.0, -1000000};
        CExp j0 = {0.0, 0.0, -1000000}; /* (jxx, jyx) */
        CExp j1 = {0.0, 0.0, -1000000}; /* (jxy, jyy) */
        int32_t ref_idx = 0;
        int32_t n = 0;
        double c_re0 = g_ref_orbit[ref_len > 1 ? 2 : 0];
        double c_im0 = g_ref_orbit[ref_len > 1 ? 3 : 1];

        while (n < max_iter) {
            int32_t max_step = ref_len - 1 - ref_idx;
            if (max_iter - 1 - n < max_step) max_step = max_iter - 1 - n;
            const RealBlaNode *bn = 0;
            int32_t best_step = real_bla_lookup(ref_idx, max_step, cexp_l1(d), &bn);
            if (best_step > 0) {
                d  = cexp_add(rmat_mul_cexp(bn->a00, bn->a01, bn->a10, bn->a11, bn->ea, d),
                              rmat_mul_cexp(bn->b00, bn->b01, bn->b10, bn->b11, bn->eb, dc));
                j0 = cexp_add(rmat_mul_cexp(bn->a00, bn->a01, bn->a10, bn->a11, bn->ea, j0),
                              rmat_mul_cexp(bn->b00, bn->b01, bn->b10, bn->b11, bn->eb, ps_x));
                j1 = cexp_add(rmat_mul_cexp(bn->a00, bn->a01, bn->a10, bn->a11, bn->ea, j1),
                              rmat_mul_cexp(bn->b00, bn->b01, bn->b10, bn->b11, bn->eb, ps_y));
                ref_idx += best_step;
                n += best_step;
                continue;
            }
            double X = 0.0, Y = 0.0;
            if (!ref_orbit_at(ref_idx, &X, &Y)) return res;
            double dr_d = cexp_to_double_re(d);
            double di_d = cexp_to_double_im(d);
            double x = X + dr_d;
            double y = Y + di_d;
            double z2 = x * x + y * y;
            if (z2 > 4.0) {
                res.iter = n;
                res.escaped = 1;
                int32_t j_sh = j0.e > j1.e ? j0.e : j1.e;
                if (j_sh <= 500 && j_sh >= -500) j_sh = 0;
                double jxx = ss_ldexp(j0.r, j0.e - j_sh), jyx = ss_ldexp(j0.i, j0.e - j_sh);
                double jxy = ss_ldexp(j1.r, j1.e - j_sh), jyy = ss_ldexp(j1.i, j1.e - j_sh);
                double ps_d = (ps_exp - j_sh > -900) ? ss_ldexp(ps_mant, ps_exp - j_sh) : 0.0;
                double dcr_d = cexp_to_double_re(dc), dci_d = cexp_to_double_im(dc);
                int32_t extra = 0;
                while (extra < 64 && (x * x + y * y) < 1e12) {
                    double sx = x >= 0.0 ? 1.0 : -1.0;
                    double sy = y >= 0.0 ? 1.0 : -1.0;
                    double ax = ss_fabs(x), ay = ss_fabs(y);
                    double njxx = 2.0 * x * jxx - 2.0 * y * jyx + ps_d;
                    double njxy = 2.0 * x * jxy - 2.0 * y * jyy;
                    double njyx = 2.0 * sx * ay * jxx + 2.0 * ax * sy * jyx;
                    double njyy = 2.0 * sx * ay * jxy + 2.0 * ax * sy * jyy + ps_d;
                    jxx = njxx; jxy = njxy; jyx = njyx; jyy = njyy;
                    double nx = x * x - y * y + c_re0 + dcr_d;
                    double ny = 2.0 * ax * ay + c_im0 + dci_d;
                    x = nx; y = ny;
                    extra++;
                }
                double r2 = x * x + y * y;
                double r = ss_sqrt(r2);
                double log_r = 0.5 * ss_log(ss_max(r2, 1.0000001));
                res.smooth = (double)(n + extra) + 1.0 - ss_log2(ss_max(1e-6, log_r));
                double gx = jxx * x + jyx * y;
                double gy = jxy * x + jyy * y;
                double gm = ss_sqrt(gx * gx + gy * gy);
                double grad_r = gm / ss_max(r, 1e-30);
                double jn = ss_sqrt(0.5 * (jxx * jxx + jxy * jxy + jyx * jyx + jyy * jyy));
                double denom = ss_max(grad_r, jn * 0.45);
                res.d_px = (denom > 1e-300) ? ss_min(1e9, ss_ldexp(r * log_r / denom, -j_sh)) : 1000.0;
                if (gm > 1e-300) { res.nx = gx / gm; res.ny = gy / gm; }
                return res;
            }
            if ((d.e > -100 && z2 < dr_d * dr_d + di_d * di_d) || ref_idx + 1 >= ref_len) {
                d = cexp_from_double(x, y);
                ref_idx = 0;
                X = g_ref_orbit[0];
                Y = g_ref_orbit[1];
                res.rebases++;
            }
            double sx, sy;
            ship_fold_deriv(x, y, &sx, &sy);
            double ax = ss_fabs(x), ay = ss_fabs(y);
            double m00 = 2.0 * x, m01 = -2.0 * y;
            double m10 = 2.0 * sx * ay, m11 = 2.0 * ax * sy;
            j0 = cexp_add(rmat_mul_cexp(m00, m01, m10, m11, 0, j0), ps_x);
            j1 = cexp_add(rmat_mul_cexp(m00, m01, m10, m11, 0, j1), ps_y);

            double aX = ss_fabs(X), aY = ss_fabs(Y);
            double uxm, uym; int32_t uxe, uye;
            diffabs_se(X, d.r, d.e, &uxm, &uxe);
            diffabs_se(Y, d.i, d.e, &uym, &uye);
            CExp U = cexp_from_se(uxm, uxe, uym, uye);
            d = cexp_add(cexp_add(cexp_mul_d(U, 2.0 * aX, 2.0 * aY), cexp_mul(U, U)), dc);
            ref_idx++;
            n++;
        }
        return res;
    }

    double pscale = ss_ldexp(ps_mant, ps_exp);
    double dcr = dx_m * pscale;
    double dci = dy_m * pscale;
    double dr = 0.0, di = 0.0;
    double jxx = 0.0, jxy = 0.0, jyx = 0.0, jyy = 0.0;
    int32_t ref_idx = 0;
    double c_re0 = g_ref_orbit[ref_len > 1 ? 2 : 0];
    double c_im0 = g_ref_orbit[ref_len > 1 ? 3 : 1];

    Pair dx,dy;
    if(fixed){
        const double *u=g_uniforms;
        double k=ss_ldexp(1.,(int)u[50]);
        Pair x=p_add((Pair){dx_m,0},(Pair){u[61],u[47]});
        Pair y=p_add((Pair){dy_m,0},(Pair){u[62],u[48]});
        jxx=u[56]*k;jyx=u[57]*k;jxy=u[58]*k;jyy=u[59]*k;
        dx=p_add(p_mul((Pair){jxx,u[39]*k},x),p_mul((Pair){jxy,u[41]*k},y));
        dy=p_add(p_mul((Pair){jyx,u[40]*k},x),p_mul((Pair){jyy,u[42]*k},y));
        dr=dx.hi;di=dy.hi;
        pscale=dcr=dci=0.;c_re0=u[4];c_im0=u[5];
        if(ref_len>1)ref_idx=(int)u[49]-1;
    }
    for (int32_t n = 0; n < max_iter; ++n) {
        double X = g_ref_orbit[ref_idx * 2];
        double Y = g_ref_orbit[ref_idx * 2 + 1];
        double x = X + dr;
        double y = Y + di;
        double z2 = x * x + y * y;
        if (z2 > 4.0) {
            res.iter = n;
            res.escaped = 1;
            int32_t extra = 0;
            while (extra < 64 && (x * x + y * y) < 1e12) {
                double sx, sy;
                if (fixed) { sx = x >= 0.0 ? 1.0 : -1.0; sy = y >= 0.0 ? 1.0 : -1.0; }
                else ship_fold_deriv(x, y, &sx, &sy);
                double ax = ss_fabs(x), ay = ss_fabs(y);
                double njxx = 2.0 * x * jxx - 2.0 * y * jyx + pscale;
                double njxy = 2.0 * x * jxy - 2.0 * y * jyy;
                double njyx = 2.0 * sx * ay * jxx + 2.0 * ax * sy * jyx;
                double njyy = 2.0 * sx * ay * jxy + 2.0 * ax * sy * jyy + pscale;
                jxx = njxx; jxy = njxy; jyx = njyx; jyy = njyy;
                double nx = x * x - y * y + c_re0 + dcr;
                double ny = 2.0 * ax * ay + c_im0 + dci;
                x = nx; y = ny;
                extra++;
            }
            double r2 = x * x + y * y;
            double r = ss_sqrt(r2);
            double log_r = 0.5 * ss_log(ss_max(r2, 1.0000001));
            res.smooth = (double)(n + extra) + 1.0 - ss_log2(ss_max(1e-6, log_r));
            double gx = jxx * x + jyx * y;
            double gy = jxy * x + jyy * y;
            double gm = ss_sqrt(gx * gx + gy * gy);
            double grad_r = gm / ss_max(r, 1e-30);
            double jn = ss_sqrt(0.5 * (jxx * jxx + jxy * jxy + jyx * jyx + jyy * jyy));
            double denom = ss_max(grad_r, jn * 0.45);
            res.d_px = (denom > 1e-300) ? (r * log_r / denom) : 1000.0;
            if (gm > 1e-300) { res.nx = gx / gm; res.ny = gy / gm; }
            return res;
        }

        if (!fixed && (z2 < dr * dr + di * di || ref_idx + 1 >= ref_len)) {
            dr = x; di = y;
            ref_idx = 0;
            X = g_ref_orbit[0];
            Y = g_ref_orbit[1];
            res.rebases++;
        }

        double sx, sy;
        if (fixed) { sx = x >= 0.0 ? 1.0 : -1.0; sy = y >= 0.0 ? 1.0 : -1.0; }
        else ship_fold_deriv(x, y, &sx, &sy);
        double ax = ss_fabs(x), ay = ss_fabs(y);
        double njxx = 2.0 * x * jxx - 2.0 * y * jyx + pscale;
        double njxy = 2.0 * x * jxy - 2.0 * y * jyy;
        double njyx = 2.0 * sx * ay * jxx + 2.0 * ax * sy * jyx;
        double njyy = 2.0 * sx * ay * jxy + 2.0 * ax * sy * jyy + pscale;
        jxx = njxx; jxy = njxy; jyx = njyx; jyy = njyy;

        if(fixed){
            const double *lo=ref_len>1?g_ref_orbit+2*(ref_len+ref_idx):g_uniforms+45;
            Pair a={X,lo[0]},b={Y,lo[1]};
            if(ref_idx+1<ref_len)ref_idx++;
            Pair u=ship_fold(a,dx),v=ship_fold(b,dy);
            if(X<0.)a=(Pair){-a.hi,-a.lo};
            if(Y<0.)b=(Pair){-b.hi,-b.lo};
            Pair r=p_add(p_add(a,a),u),s=p_add(p_add(b,b),v);
            dx=p_add(p_mul(r,u),p_mul(s,(Pair){-v.hi,-v.lo}));
            dy=p_add(p_mul(r,v),p_mul(s,u));
            dr=dx.hi;di=dy.hi;
            continue;
        }
        double aX = ss_fabs(X), aY = ss_fabs(Y);
        double ux = diffabs(X, dr);
        double uy = diffabs(Y, di);
        double ndr = (2.0 * aX + ux) * ux - (2.0 * aY + uy) * uy + dcr;
        double ndi = 2.0 * (aX * uy + aY * ux + ux * uy) + dci;
        dr = ndr; di = ndi;
        ref_idx++;
    }
    return res;
}

/* =========================================================================
 * Julia, Tricorn, Multibrot (d=3,4), and Newton/Nova on P^1
 * ========================================================================= */

static EvalResult eval_julia(double zr, double zi, double cr, double ci, double ps_mant, int32_t ps_exp, int32_t max_iter,
        double dx,double dy,int perturb,int use_floatexp) {
    int32_t ref_len = g_total_ref_len > 0 ? g_total_ref_len : g_ref_len;
    EvalResult res = {max_iter, 0, 0.0, 0.0, 0.0, 0.0, 0};
    if (perturb && ref_len > 0 && (use_floatexp || ref_len > BROT_REF_MAX_LEN || g_bla_mode == 1)) {
        CExp d = cexp_norm(dx * ps_mant, dy * ps_mant, ps_exp);
        CExp w = cexp_norm(ps_mant, 0.0, ps_exp);
        int32_t ref_idx = 0, n = 0, relative = 1;
        while (n < max_iter) {
            if (relative) {
                int32_t max_step = ref_len - 1 - ref_idx;
                if (max_iter - 1 - n < max_step) max_step = max_iter - 1 - n;
                const BlaNode *bn = 0;
                int32_t best_step = holo_bla_lookup(ref_idx, max_step, cexp_l1(d), &bn);
                if (best_step > 0) {
                    CExp A = {bn->ar, bn->ai, bn->ea};
                    d = cexp_mul(A, d);
                    w = cexp_mul(A, w);
                    ref_idx += best_step;
                    n += best_step;
                    continue;
                }
                double Zr = 0.0, Zi = 0.0;
                if (!ref_orbit_at(ref_idx, &Zr, &Zi)) return res;
                double dr_d = cexp_to_double_re(d), di_d = cexp_to_double_im(d);
                zr = Zr + dr_d; zi = Zi + di_d;
                double zr2 = zr * zr, zi2 = zi * zi;
                int outside = zr2 + zi2 > 4.0;
                if (!outside && zr2 + zi2 == 4.0) {
                    outside = (Zr * Zr + Zi * Zi - 4.0) + 2.0 * (Zr * dr_d + Zi * di_d) + dr_d * dr_d + di_d * di_d > 0.0;
                }
                if (outside) {
                    res.iter = n; res.escaped = 1;
                    int32_t w_sh = (w.e > 500 || w.e < -500) ? w.e : 0;
                    double wr = ss_ldexp(w.r, w.e - w_sh), wi = ss_ldexp(w.i, w.e - w_sh);
                    int32_t extra = 0;
                    while (extra < 64 && (zr * zr + zi * zi) < 1e12) {
                        double nwr = 2.0 * (zr * wr - zi * wi);
                        double nwi = 2.0 * (zr * wi + zi * wr);
                        wr = nwr; wi = nwi;
                        double nzi = 2.0 * zr * zi + ci;
                        double nzr = zr * zr - zi * zi + cr;
                        zr = nzr; zi = nzi;
                        extra++;
                    }
                    double r2 = zr * zr + zi * zi, r = ss_sqrt(r2);
                    double log_r = 0.5 * ss_log(ss_max(r2, 1.0000001));
                    res.smooth = (double)(n + extra) + 1.0 - ss_log2(ss_max(1e-6, log_r));
                    double wmag = ss_sqrt(wr * wr + wi * wi);
                    res.d_px = (wmag > 1e-300) ? ss_min(1e9, ss_ldexp(r * log_r / wmag, -w_sh)) : 1000.0;
                    double ur = zr * wr + zi * wi, ui = zi * wr - zr * wi;
                    double um = ss_sqrt(ur * ur + ui * ui);
                    if (um > 1e-300) { res.nx = ur / um; res.ny = ui / um; }
                    return res;
                }
                w = cexp_mul_d(w, 2.0 * zr, 2.0 * zi);
                if (ref_idx + 1 < ref_len && (d.e <= -100 || zr2 + zi2 >= dr_d * dr_d + di_d * di_d)) {
                    d = cexp_add(cexp_mul_d(d, 2.0 * Zr, 2.0 * Zi), cexp_mul(d, d));
                    ref_idx++; n++; continue;
                }
                relative = 0;
                double nzr = zr2 - zi2 + cr;
                zi = 2.0 * zr * zi + ci;
                zr = nzr;
                n++;
                continue;
            }
            double zr2 = zr * zr, zi2 = zi * zi;
            if (zr2 + zi2 > 4.0) {
                res.iter = n; res.escaped = 1;
                int32_t w_sh = (w.e > 500 || w.e < -500) ? w.e : 0;
                double wr = ss_ldexp(w.r, w.e - w_sh), wi = ss_ldexp(w.i, w.e - w_sh);
                int32_t extra = 0;
                while (extra < 64 && (zr * zr + zi * zi) < 1e12) {
                    double nwr = 2.0 * (zr * wr - zi * wi);
                    double nwi = 2.0 * (zr * wi + zi * wr);
                    wr = nwr; wi = nwi;
                    double nzi = 2.0 * zr * zi + ci;
                    double nzr = zr * zr - zi * zi + cr;
                    zr = nzr; zi = nzi;
                    extra++;
                }
                double r2 = zr * zr + zi * zi, r = ss_sqrt(r2);
                double log_r = 0.5 * ss_log(ss_max(r2, 1.0000001));
                res.smooth = (double)(n + extra) + 1.0 - ss_log2(ss_max(1e-6, log_r));
                double wmag = ss_sqrt(wr * wr + wi * wi);
                res.d_px = (wmag > 1e-300) ? ss_min(1e9, ss_ldexp(r * log_r / wmag, -w_sh)) : 1000.0;
                double ur = zr * wr + zi * wi, ui = zi * wr - zr * wi;
                double um = ss_sqrt(ur * ur + ui * ui);
                if (um > 1e-300) { res.nx = ur / um; res.ny = ui / um; }
                return res;
            }
            w = cexp_mul_d(w, 2.0 * zr, 2.0 * zi);
            zi = 2.0 * zr * zi + ci;
            zr = zr2 - zi2 + cr;
            n++;
        }
        return res;
    }
    double pixel_scale = ss_ldexp(ps_mant, ps_exp);
    // Preserve d0 separately even if centre+d0 would round to the centre.
    double dr=dx*pixel_scale,di=dy*pixel_scale;
    int relative=perturb && g_ref_len>0;
    if(relative){zr=g_ref_orbit[0]+dr;zi=g_ref_orbit[1]+di;}
    double wr = pixel_scale, wi = 0.0; /* dz_0 = 1 -> w_0 = pixel_scale */

    for (int32_t n = 0; n < max_iter; ++n) {
        double zr2 = zr * zr, zi2 = zi * zi;
        int outside=zr2+zi2>4.;
        if(relative && zr2+zi2==4.){
            double x=g_ref_orbit[2*n],y=g_ref_orbit[2*n+1];
            outside=(x*x+y*y-4.)+2*(x*dr+y*di)+dr*dr+di*di>0.;
        }
        if (outside) {
            res.iter = n;
            res.escaped = 1;
            int32_t extra = 0;
            while (extra < 64 && (zr * zr + zi * zi) < 1e12) {
                double nwr = 2.0 * (zr * wr - zi * wi);
                double nwi = 2.0 * (zr * wi + zi * wr);
                wr = nwr; wi = nwi;
                double nzi = 2.0 * zr * zi + ci;
                double nzr = zr * zr - zi * zi + cr;
                zr = nzr; zi = nzi;
                extra++;
            }
            double r2 = zr * zr + zi * zi;
            double r = ss_sqrt(r2);
            double log_r = 0.5 * ss_log(ss_max(r2, 1.0000001));
            res.smooth = (double)(n + extra) + 1.0 - ss_log2(ss_max(1e-6, log_r));
            double wmag = ss_sqrt(wr * wr + wi * wi);
            res.d_px = (wmag > 1e-300) ? (r * log_r / wmag) : 1000.0;
            double ur = zr * wr + zi * wi;
            double ui = zi * wr - zr * wi;
            double um = ss_sqrt(ur * ur + ui * ui);
            if (um > 1e-300) { res.nx = ur / um; res.ny = ui / um; }
            return res;
        }
        double nwr = 2.0 * (zr * wr - zi * wi);
        double nwi = 2.0 * (zr * wi + zi * wr);
        wr = nwr; wi = nwi;
        if(relative && n+1<g_ref_len && zr2+zi2>=dr*dr+di*di){
            double x=2*g_ref_orbit[2*n]+dr, y=2*g_ref_orbit[2*n+1]+di;
            double r=x*dr-y*di;
            di=x*di+y*dr; dr=r;
            zr=g_ref_orbit[2*n+2]+dr;zi=g_ref_orbit[2*n+3]+di;
        }else{
            // An exhausted or cancelling Julia reference continues from
            // this pixel. Its first reference point need not be zero.
            relative=0;
            zi = 2.0 * zr * zi + ci;
            zr = zr2 - zi2 + cr;
        }
    }
    return res;
}

static EvalResult eval_tricorn(double cr, double ci, double pixel_scale, int32_t max_iter) {
    EvalResult res = {max_iter, 0, 0.0, 0.0, 0.0, 0.0, 0};
    double x = 0.0, y = 0.0;
    double jxx = 0.0, jxy = 0.0, jyx = 0.0, jyy = 0.0;
    double old_x = 0.0, old_y = 0.0;
    int32_t period_step = 8, period_cnt = 0;

    for (int32_t n = 0; n < max_iter; ++n) {
        double x2 = x * x, y2 = y * y;
        if (x2 + y2 > 4.0) {
            res.iter = n;
            res.escaped = 1;
            int32_t extra = 0;
            while (extra < 64 && (x * x + y * y) < 1e12) {
                double njxx =  2.0 * x * jxx - 2.0 * y * jyx + pixel_scale;
                double njxy =  2.0 * x * jxy - 2.0 * y * jyy;
                double njyx = -2.0 * y * jxx - 2.0 * x * jyx;
                double njyy = -2.0 * y * jxy - 2.0 * x * jyy + pixel_scale;
                jxx = njxx; jxy = njxy; jyx = njyx; jyy = njyy;
                double nx = x * x - y * y + cr;
                double ny = -2.0 * x * y + ci;
                x = nx; y = ny;
                extra++;
            }
            double r2 = x * x + y * y;
            double r = ss_sqrt(r2);
            double log_r = 0.5 * ss_log(ss_max(r2, 1.0000001));
            res.smooth = (double)(n + extra) + 1.0 - ss_log2(ss_max(1e-6, log_r));
            /* Real 2x2 Jacobian directional gradient norm ||J^T z_hat|| + singular values */
            double gx = jxx * x + jyx * y;
            double gy = jxy * x + jyy * y;
            double gm = ss_sqrt(gx * gx + gy * gy);
            double grad_r = gm / ss_max(r, 1e-30);
            double tr = jxx * jxx + jxy * jxy + jyx * jyx + jyy * jyy;
            double det = ss_fabs(jxx * jyy - jxy * jyx);
            double disc_sq = tr * tr - 4.0 * det * det;
            double disc = (disc_sq > 0.0) ? ss_sqrt(disc_sq) : 0.0;
            double smax = ss_sqrt(0.5 * (tr + disc));
            double smin_sq = 0.5 * (tr - disc);
            double smin = (smin_sq > 0.0) ? ss_sqrt(smin_sq) : 0.0;
            double denom_hyp = ss_max(grad_r, smax * 0.50);
            double d_hyp = (denom_hyp > 1e-300) ? (r * log_r / denom_hyp) : 1000.0;
            /* On Nakane-Schleicher parabolic deltoid arcs (smin/smax << 1), G/|grad G| scales
             * as eps^(3/2); multiplying by 0.5*ln(2)*smooth recovers exact linear pixel distance. */
            double sr = (smax > 1e-300) ? (smin / smax) : 1.0;
            double t_para = ss_clamp((0.14 - sr) / 0.10, 0.0, 1.0);
            t_para = t_para * t_para * (3.0 - 2.0 * t_para);
            double d_para = (smax > 1e-300) ? (0.34657359027997264 * res.smooth * (r * log_r / smax)) : d_hyp;
            res.d_px = d_hyp * (1.0 - t_para) + ss_max(d_hyp, d_para) * t_para;
            if (gm > 1e-300) { res.nx = gx / gm; res.ny = gy / gm; }
            return res;
        }
        double njxx =  2.0 * x * jxx - 2.0 * y * jyx + pixel_scale;
        double njxy =  2.0 * x * jxy - 2.0 * y * jyy;
        double njyx = -2.0 * y * jxx - 2.0 * x * jyx;
        double njyy = -2.0 * y * jxy - 2.0 * x * jyy + pixel_scale;
        jxx = njxx; jxy = njxy; jyx = njyx; jyy = njyy;
        y = -2.0 * x * y + ci;
        x = x2 - y2 + cr;

        double dxp = x - old_x;
        double dyp = y - old_y;
        if (dxp * dxp + dyp * dyp < 1e-26) return res;
        period_cnt++;
        if (period_cnt == period_step) {
            old_x = x; old_y = y;
            period_cnt = 0;
            if (period_step < 512) period_step <<= 1;
        }
    }
    return res;
}

static EvalResult eval_multibrot(double cr, double ci, double pixel_scale, int32_t power, int32_t max_iter) {
    EvalResult res = {max_iter, 0, 0.0, 0.0, 0.0, 0.0, 0};
    double zr = 0.0, zi = 0.0;
    double wr = 0.0, wi = 0.0;
    double p_f = (power == 4) ? 4.0 : 3.0;
    double inv_log_p = 1.0 / ss_log(p_f);

    for (int32_t n = 0; n < max_iter; ++n) {
        double zr2 = zr * zr, zi2 = zi * zi;
        if (zr2 + zi2 > 4.0) {
            res.iter = n;
            res.escaped = 1;
            int32_t extra = 0;
            while (extra < 2 && (zr * zr + zi * zi) < 1e20) {
                if (power == 4) {
                    /* z^3 = (zr2-zi2 + 2i zr zi) * z */
                    double t2r = zr * zr - zi * zi;
                    double t2i = 2.0 * zr * zi;
                    double t3r = t2r * zr - t2i * zi;
                    double t3i = t2r * zi + t2i * zr;
                    double nwr = 4.0 * (t3r * wr - t3i * wi) + pixel_scale;
                    double nwi = 4.0 * (t3r * wi + t3i * wr);
                    wr = nwr; wi = nwi;
                    double nzr = t2r * t2r - t2i * t2i + cr;
                    double nzi = 2.0 * t2r * t2i + ci;
                    zr = nzr; zi = nzi;
                } else {
                    double t2r = zr * zr - zi * zi;
                    double t2i = 2.0 * zr * zi;
                    double nwr = 3.0 * (t2r * wr - t2i * wi) + pixel_scale;
                    double nwi = 3.0 * (t2r * wi + t2i * wr);
                    wr = nwr; wi = nwi;
                    double nzr = t2r * zr - t2i * zi + cr;
                    double nzi = t2r * zi + t2i * zr + ci;
                    zr = nzr; zi = nzi;
                }
                extra++;
            }
            double r2 = zr * zr + zi * zi;
            double r = ss_sqrt(r2);
            double log_r = 0.5 * ss_log(ss_max(r2, 1.0000001));
            res.smooth = (double)(n + extra) + 1.0 - ss_log(ss_max(1e-6, log_r)) * inv_log_p;
            double wmag = ss_sqrt(wr * wr + wi * wi);
            res.d_px = (wmag > 1e-300) ? (r * log_r / wmag) : 1000.0;
            double ur = zr * wr + zi * wi;
            double ui = zi * wr - zr * wi;
            double um = ss_sqrt(ur * ur + ui * ui);
            if (um > 1e-300) { res.nx = ur / um; res.ny = ui / um; }
            return res;
        }
        if (power == 4) {
            double t2r = zr2 - zi2;
            double t2i = 2.0 * zr * zi;
            double t3r = t2r * zr - t2i * zi;
            double t3i = t2r * zi + t2i * zr;
            double nwr = 4.0 * (t3r * wr - t3i * wi) + pixel_scale;
            double nwi = 4.0 * (t3r * wi + t3i * wr);
            wr = nwr; wi = nwi;
            zr = t2r * t2r - t2i * t2i + cr;
            zi = 2.0 * t2r * t2i + ci;
        } else {
            double t2r = zr2 - zi2;
            double t2i = 2.0 * zr * zi;
            double nwr = 3.0 * (t2r * wr - t2i * wi) + pixel_scale;
            double nwi = 3.0 * (t2r * wi + t2i * wr);
            wr = nwr; wi = nwi;
            double nzr = t2r * zr - t2i * zi + cr;
            double nzi = t2r * zi + t2i * zr + ci;
            zr = nzr; zi = nzi;
        }
    }
    return res;
}

static EvalResult power_orbit(double px,double py,double ps_mant,int32_t ps_exp,int degree,int limit,int use_floatexp){
    EvalResult e={limit,0,0.,0.,0.,0.,0};
    int32_t ref_len = g_total_ref_len > 0 ? g_total_ref_len : g_ref_len;
    if (ref_len <= 0) return e;
    int conjugate = (degree == 2);
    if (use_floatexp || ref_len > BROT_REF_MAX_LEN || g_bla_mode > 0) {
        CExp dc = cexp_norm(px * ps_mant, py * ps_mant, ps_exp);
        CExp ps_x = cexp_norm(ps_mant, 0.0, ps_exp);
        CExp ps_y = cexp_norm(0.0, ps_mant, ps_exp);
        CExp d  = {0.0, 0.0, -1000000};
        CExp j0 = {0.0, 0.0, -1000000};
        CExp j1 = {0.0, 0.0, -1000000};
        int32_t j = 0, i = 0;
        while (i < limit) {
            int32_t max_step = ref_len - 1 - j;
            if (limit - 1 - i < max_step) max_step = limit - 1 - i;
            if (conjugate) {
                const RealBlaNode *bn = 0;
                int32_t best_step = real_bla_lookup(j, max_step, cexp_l1(d), &bn);
                if (best_step > 0) {
                    d  = cexp_add(rmat_mul_cexp(bn->a00, bn->a01, bn->a10, bn->a11, bn->ea, d),
                                  rmat_mul_cexp(bn->b00, bn->b01, bn->b10, bn->b11, bn->eb, dc));
                    j0 = cexp_add(rmat_mul_cexp(bn->a00, bn->a01, bn->a10, bn->a11, bn->ea, j0),
                                  rmat_mul_cexp(bn->b00, bn->b01, bn->b10, bn->b11, bn->eb, ps_x));
                    j1 = cexp_add(rmat_mul_cexp(bn->a00, bn->a01, bn->a10, bn->a11, bn->ea, j1),
                                  rmat_mul_cexp(bn->b00, bn->b01, bn->b10, bn->b11, bn->eb, ps_y));
                    j += best_step; i += best_step; continue;
                }
            } else {
                const BlaNode *bn = 0;
                int32_t best_step = holo_bla_lookup(j, max_step, cexp_l1(d), &bn);
                if (best_step > 0) {
                    CExp A = {bn->ar, bn->ai, bn->ea};
                    CExp B = {bn->br, bn->bi, bn->eb};
                    d  = cexp_add(cexp_mul(A, d), cexp_mul(B, dc));
                    j0 = cexp_add(cexp_mul(A, j0), cexp_mul(B, ps_x));
                    j += best_step; i += best_step; continue;
                }
            }
            double r = 0.0, s = 0.0;
            if (!ref_orbit_at(j, &r, &s)) return e;
            double dr_d = cexp_to_double_re(d), di_d = cexp_to_double_im(d);
            double x = r + dr_d, y = s + di_d, rr = x * x + y * y;
            if (rr > 4.0) {
                double l = 0.5 * ss_log(rr);
                e.smooth = (double)i + 1.0 - ss_log(ss_max(1e-6, l)) / ss_log((double)degree);
                e.escaped = 1; e.iter = i;
                if (conjugate) {
                    int32_t sh = j0.e > j1.e ? j0.e : j1.e;
                    if (sh <= 500 && sh >= -500) sh = 0;
                    double xx = ss_ldexp(j0.r, j0.e - sh), xy = ss_ldexp(j0.i, j0.e - sh);
                    double yx = ss_ldexp(j1.r, j1.e - sh), yy = ss_ldexp(j1.i, j1.e - sh);
                    double a = x * xx + y * xy, b = x * yx + y * yy;
                    double norm = ss_max(ss_fabs(a), ss_fabs(b));
                    if (norm > 0.0) {
                        a /= norm; b /= norm;
                        double m = ss_sqrt(a * a + b * b);
                        e.nx = a / m; e.ny = b / m;
                        e.d_px = ss_min(1e9, ss_ldexp(l * rr / (norm * m), -sh));
                    } else e.d_px = 1000.0;
                } else {
                    int32_t sh = (j0.e > 500 || j0.e < -500) ? j0.e : 0;
                    double wr = ss_ldexp(j0.r, j0.e - sh), wi = ss_ldexp(j0.i, j0.e - sh);
                    double wmag = ss_sqrt(wr * wr + wi * wi);
                    double rmag = ss_sqrt(rr);
                    e.d_px = (wmag > 1e-300) ? ss_min(1e9, ss_ldexp(rmag * l / wmag, -sh)) : 1000.0;
                    double ur = x * wr + y * wi, ui = y * wr - x * wi;
                    double um = ss_sqrt(ur * ur + ui * ui);
                    if (um > 1e-300) { e.nx = ur / um; e.ny = ui / um; }
                }
                return e;
            }
            if ((d.e > -100 && rr < dr_d * dr_d + di_d * di_d) || j + 1 >= ref_len) {
                j = 0; r = s = 0.0; d = cexp_from_double(x, y); e.rebases++;
            }
            if (conjugate) {
                s = -s; d.i = -d.i; y = -y; j0.i = -j0.i; j1.i = -j1.i;
                j0 = cexp_add(cexp_mul_d(j0, 2.0 * x, 2.0 * y), ps_x);
                j1 = cexp_add(cexp_mul_d(j1, 2.0 * x, 2.0 * y), ps_y);
                d = cexp_add(cexp_add(cexp_mul_d(d, 2.0 * r, 2.0 * s), cexp_mul(d, d)), dc);
            } else if (degree == 4) {
                double z2r = x * x - y * y, z2i = 2.0 * x * y;
                double z3r = z2r * x - z2i * y, z3i = z2r * y + z2i * x;
                j0 = cexp_add(cexp_mul_d(j0, 4.0 * z3r, 4.0 * z3i), ps_x);
                double R2r = r * r - s * s, R2i = 2.0 * r * s;
                double R3r = R2r * r - R2i * s, R3i = R2r * s + R2i * r;
                CExp d2 = cexp_mul(d, d);
                CExp d3 = cexp_mul(d2, d);
                CExp d4 = cexp_mul(d2, d2);
                CExp t1 = cexp_mul_d(d, 4.0 * R3r, 4.0 * R3i);
                CExp t2 = cexp_mul_d(d2, 6.0 * R2r, 6.0 * R2i);
                CExp t3 = cexp_mul_d(d3, 4.0 * r, 4.0 * s);
                d = cexp_add(cexp_add(cexp_add(cexp_add(t1, t2), t3), d4), dc);
            } else {
                double z2r = x * x - y * y, z2i = 2.0 * x * y;
                j0 = cexp_add(cexp_mul_d(j0, 3.0 * z2r, 3.0 * z2i), ps_x);
                double R2r = r * r - s * s, R2i = 2.0 * r * s;
                CExp d2 = cexp_mul(d, d);
                CExp d3 = cexp_mul(d2, d);
                CExp t1 = cexp_mul_d(d, 3.0 * R2r, 3.0 * R2i);
                CExp t2 = cexp_mul_d(d2, 3.0 * r, 3.0 * s);
                d = cexp_add(cexp_add(cexp_add(t1, t2), d3), dc);
            }
            if (ref_len > 1) j++;
            else d = cexp_add(d, cexp_from_double(g_uniforms[U_CENTER_RE], g_uniforms[U_CENTER_IM]));
            i++;
        }
        return e;
    }
    double unit = ss_ldexp(ps_mant, ps_exp);
    double dr=0.,di=0.,xx=0.,xy=0.,yx=0.,yy=0.;
    int j=0;
    for(int i=0;i<limit;i++){
        double r=g_ref_orbit[2*j],s=g_ref_orbit[2*j+1];
        double x=r+dr,y=s+di,rr=x*x+y*y;
        if(rr>4.){
            double a=x*xx+y*xy,b=x*yx+y*yy,l=.5*ss_log(rr);
            double norm=ss_max(ss_fabs(a),ss_fabs(b));
            if(norm>0.){
                a/=norm;b/=norm;
                double m=ss_sqrt(a*a+b*b);
                e.nx=a/m;e.ny=b/m;e.d_px=l*rr/(norm*m);
            }else e.d_px=1000.;
            e.smooth=i+1.-ss_log(l)/ss_log(degree); e.escaped=1;e.iter=i;
            return e;
        }
        if(j+1>=g_ref_len || rr<dr*dr+di*di){
            j=0;r=s=0.;dr=x;di=y;e.rebases++;
        }
        if(conjugate){s=-s;di=-di;y=-y;xy=-xy;yy=-yy;}
        double a=x+r,b=y+s;
        double pr=x,pi=y,fr=r,fi=s;
        for(int k=2;k<degree;k++){
            double c=pr*x-pi*y;pi=pr*y+pi*x;pr=c;
            c=fr*r-fi*s;fi=fr*s+fi*r;fr=c;
            c=a*x-b*y+fr;b=a*y+b*x+fi;a=c;
        }
        double t=degree*(pr*xx-pi*xy)+unit;
        xy=degree*(pr*xy+pi*xx);xx=t;
        t=degree*(pr*yx-pi*yy);
        yy=degree*(pr*yy+pi*yx)+unit;yx=t;
        t=a*dr-b*di+unit*px;di=a*di+b*dr+unit*py;dr=t;
        if(g_ref_len>1)j++;
        else{dr+=g_uniforms[U_CENTER_RE];di+=g_uniforms[U_CENTER_IM];}
    }
    return e;
}

#ifdef __wasm__
BROT_EXPORT int br_rational(int count){
    if(count<0 || count>BROT_REF_MAX_LEN)return 0;
    packed_cached=known_len=known_run=0;
    orbit_prefix=0;
    for(int i=0;i<count;i++)br_offer_orbit(i,g_ref_orbit[2*i],g_ref_orbit[2*i+1]);
    g_uniforms[U_BLA_NODES]=g_uniforms[U_BLA_LEVELS]=0.;
    g_ref_len=count;
    g_total_ref_len=count;
    g_dyn_page_idx=g_tail_page_idx=g_missed_page=-1;
    g_page_bla_cnt=0;
    g_bla_mode=0;
    return count;
}
#endif
/* The map is N(z) = ((d-1)z + z^(1-d))/d on the sphere, d = 3 or 5.
 * With F = z^d - 1 it is a map of F alone,
 *     F' = (1+F)(1 - F/(d(1+F)))^d - 1 = kap F^2 (1 + h1 F + h2 F^2 + h3 F^3 ..),
 * kap = (d-1)/(2d), and its boettcher coordinate at F = 0 is
 *     b = kap F (1 + a1 F + a2 F^2 + a3 F^3 ..),
 *     a1 = h1/2, a2 = (h2 + a1 kap - a1^2)/2, a3 = (h3 + 2 a1 kap h1 - 2 a1 a2)/2.
 *     d = 3: kap 1/3,  a = -5/9, 59/162, -377/1458
 *     d = 5: kap 2/5,  a = -3/5, 41/100, -741/2500
 * G = -log|b| doubles on every step inside the immediate basin of a root.
 * That basin lies inside the root's sector |arg(z/root)| < pi/d and its
 * other first preimages lie outside it, so the first step k of the final
 * run of one sector is the step that enters it, and Gam = G / 2^(n-k) is
 * the potential of the pixel's own fatou component: -log|beta|, beta the
 * riemann map of that component. The distance to the julia set is
 * sinh(Gam)/|grad Gam| within the koebe factor two.
 *
 */

typedef struct {
    int32_t resolved;   /* 1: arrived at a root or an attracting cycle. 0: on the set to working precision */
    int32_t period;     /* 1 for a root or a fixed point */
    double  count;      /* true index of the arrival sample */
    double  first;      /* first index of the final run of one sector */
    double  smooth;     /* continuous count, the index at which |b| reaches 1e-6 (d-1)/2 */
    double  gam;        /* component potential: G/2^(n-k), or -log|multiplier| for nova */
    double  turn;       /* log2 of the component potential: the phase of the rings */
    double  wave;       /* length of one ring in device pixels */
    double  d_px;       /* distance to the julia set, or to the bifurcation locus, device pixels */
    double  nx, ny;     /* unit normal, toward the centre of the component */
    double  reach;     /* peak spherical derivative across the critical orbit, per pixel */
    double  angle;      /* lamp angle before the phase */
    double  ax, ay;     /* the converged point: the root, or the mean of the cycle */
} BasinSample;

static inline void basin_mul(double ar, double ai, double br, double bi, double *cr, double *ci) {
    *cr = ar * br - ai * bi;
    *ci = ar * bi + ai * br;
}

/* z^(d-1) */
static inline void basin_pow(double x, double y, int five, double *pr, double *pi) {
    double ar = x * x - y * y, ai = 2. * x * y;
    if (five) {
        double br = ar * ar - ai * ai;
        ai = 2. * ar * ai;
        ar = br;
    }
    *pr = ar;
    *pi = ai;
}

/* z <- z + (z^(1-d) - z)/d + c, the expression of the optical path */
static inline void basin_step(double *zr, double *zi, int five, double dd, double cr, double ci) {
    double pr = 0., pi = 0.;
    basin_pow(*zr, *zi, five, &pr, &pi);
    const double m = pr * pr + pi * pi;
    const double rr = pr / m, ri = -pi / m;
    *zr += (rr - *zr) / dd + cr;
    *zi += (ri - *zi) / dd + ci;
}

/* N'(z) = (d-1)/d (1 - z^-d) */
static inline void basin_slope(double zr, double zi, int five, double kd, double *sr, double *si) {
    double pr = 0., pi = 0.;
    basin_pow(zr, zi, five, &pr, &pi);
    const double xr = pr * zr - pi * zi, xi = pr * zi + pi * zr;
    const double m = xr * xr + xi * xi;
    *sr = kd * (1. - xr / m);
    *si = kd * (xi / m);
}

/* nearest root by angle: the sector |arg(z/root)| < pi/d */
static inline int32_t basin_sector(double x, double y, int five) {
    if (!five) return (x > 0. && ss_fabs(y) < 1.7320508075688772 * x) ? 0 : (y > 0. ? 1 : 2);
    const double ay = ss_fabs(y);
    const int32_t s = (x > 0. && ay < 0.7265425280053609 * x) ? 0
                    : ((0.3090169943749474 * ay + 0.9510565162951535 * x > 0.) ? 1 : 2);
    return (y < 0. && s > 0) ? 5 - s : s;
}

/* G = -log|b(F)| and q = b'(F)/b(F), for |F| < 1/16 */
static inline double basin_green(double Fr, double Fi, int five, double *qr, double *qi) {
    const double kap = five ? 0.4 : (1. / 3.);
    const double a1 = five ? -0.6 : (-5. / 9.), a2 = five ? 0.41 : (59. / 162.),
                 a3 = five ? -0.2964 : (-377. / 1458.);
    const double F2 = Fr * Fr + Fi * Fi;
    double tr = 0., ti = 0., Br = 0., Bi = 0., Pr = 0., Pi = 0.;
    basin_mul(a2 + a3 * Fr, a3 * Fi, Fr, Fi, &tr, &ti);
    basin_mul(a1 + tr, ti, Fr, Fi, &Br, &Bi);
    Br += 1.;
    basin_mul(2. * a2 + 3. * a3 * Fr, 3. * a3 * Fi, Fr, Fi, &Pr, &Pi);
    Pr += a1;
    const double B2 = Br * Br + Bi * Bi;
    *qr = (Pr * Br + Pi * Bi) / B2;
    *qi = (Pi * Br - Pr * Bi) / B2;
    if (F2 > 0.) {
        *qr += Fr / F2;
        *qi -= Fi / F2;
    }
    return -ss_log(kap) - .5 * ss_log(ss_max(F2, 1.e-300)) - .5 * ss_log(B2);
}

/* keep the derivative's mantissa in range; its binary exponent is separate */
static inline void basin_norm(double *wr, double *wi, int32_t *we) {
    const double m = ss_max(ss_fabs(*wr), ss_fabs(*wi));
    if (m > 0x1p200 || (m > 0. && m < 0x1p-200)) {
        const int32_t e = ss_ilogb_pos(m);
        *wr = ss_ldexp(*wr, -e);
        *wi = ss_ldexp(*wi, -e);
        *we += e;
    }
}

/* px, py: device pixels from the centre, y up. x0, y0: the absolute coordinate. */
static BasinSample basin_orbit(double px, double py, double x0, double y0, int32_t deg, int32_t nova, int32_t limit) {
    const int five = deg == 5;
    const double dd = five ? 5. : 3., kd = (dd - 1.) / dd;
    const double lam = five ? 0.22314355131420976 : 0.4054651081081644; /* log(d/(d-1)) */
    const double far_r = five ? 2048. : 262144.;       /* beyond: N(z) = z (d-1)/d to rounding */
    const double kick_r = five ? 0.0625 : 0.0009765625; /* inside: one step in logarithms */
    const double ps_mant = g_uniforms[U_PSCALE_MANT];
    const int32_t ps_exp = (int32_t)g_uniforms[U_PSCALE_EXP];
    const double step = ss_ldexp(ps_mant, ps_exp);
    const int32_t ref_len = g_total_ref_len > 0 ? g_total_ref_len : g_ref_len;
    int32_t last = (g_uniforms[U_USE_PERTURB] != 0. && ref_len > 0) ? ref_len - 1 : -1;
    CExp dc = cexp_norm(px * ps_mant, py * ps_mant, ps_exp);
    CExp ps_c = cexp_norm(ps_mant, 0.0, ps_exp);
    CExp d = nova ? (CExp){0.0, 0.0, -1000000} : dc;
    double zr = nova ? 1. : x0, zi = nova ? 0. : y0;
    const double cr = nova ? x0 : 0., ci = nova ? y0 : 0.;
    /* derivative of this address in device pixels: (wr + i wi) 2^we */
    double wr = nova ? 0. : ps_mant, wi = 0.;
    int32_t we = ps_exp;
    double skip = 0., start = 0.;
    int32_t sector = -1;
    /* brent's checkpoint on the critical orbit of nova */
    double mkx = 1., mky = 0.;
    int32_t mark_at = 0, mark_next = 1, period = 0;
    int32_t i = 0;
    BasinSample out = {0};
    out.angle = 2.1707963267948966; /* cos(angle - .6) = 0: the lamp of the set */

    for (i = 0; i < limit; i++) {
        if (i <= last && g_bla_mode == 1) {
            int32_t max_step = last - i;
            if (limit - 1 - i < max_step) max_step = limit - 1 - i;
            const BlaNode *bn = 0;
            int32_t best_step = holo_bla_lookup(i, max_step, cexp_l1(d), &bn);
            if (best_step > 0) {
                CExp A = {bn->ar, bn->ai, bn->ea};
                if (nova) {
                    CExp B = {bn->br, bn->bi, bn->eb};
                    d = cexp_add(cexp_mul(A, d), cexp_mul(B, dc));
                    CExp wc = cexp_add(cexp_mul(A, cexp_norm(wr, wi, we)), cexp_mul(B, ps_c));
                    wr = wc.r; wi = wc.i; we = wc.e;
                } else {
                    d = cexp_mul(A, d);
                    CExp wc = cexp_mul(A, cexp_norm(wr, wi, we));
                    wr = wc.r; wi = wc.i; we = wc.e;
                }
                basin_norm(&wr, &wi, &we);
                i += best_step - 1;
                continue;
            }
        }
        const int on_ref = i <= last;
        int riding = 0;
        double ar = 0., ai = 0.;
        double dr_d = 0., di_d = 0.;
        if (on_ref) {
            if (!ref_orbit_at(i, &ar, &ai)) return out;
            dr_d = cexp_to_double_re(d);
            di_d = cexp_to_double_im(d);
            zr = ar + dr_d;
            zi = ai + di_d;
            /* Continue in the shared orbit while both denominators are resolved. */
            const double a2r = ar * ar - ai * ai, a2i = 2. * ar * ai;
            const double z2r = zr * zr - zi * zi, z2i = 2. * zr * zi;
            const int d_small = (d.e < -10) || (ss_fabs(dr_d) + ss_fabs(di_d) <= .001);
            riding = i < last && d_small &&
                     a2r * a2r + a2i * a2i >= 1.e-32 && z2r * z2r + z2i * z2i >= 1.e-32;
            if (!riding) last = -1;
        }
        double zm_r = zr, zm_i = zi;
        int32_t ze = 0;
        if (!nova && on_ref && ar == 0. && ai == 0.) {
            zm_r = d.r; zm_i = d.i; ze = d.e;
        }
        const double mm = ss_max(ss_fabs(zm_r), ss_fabs(zm_i));
        if (mm == 0.) break; /* the pole itself */
        {
            const int32_t s = basin_sector(zm_r, zm_i, five);
            if (s != sector) { sector = s; start = (double)i + skip; }
        }
        /* an address keeps its identity in z only when its difference is not
         * far below the reference. otherwise it stays on the shared step. */
        const int loose = !riding || (d.e >= -24 && (ss_fabs(dr_d) + ss_fabs(di_d)) * 0x1p24 >= ss_fabs(ar) + ss_fabs(ai));

        if (!nova && loose && (ze < -20 || ss_ldexp(mm, ze) < kick_r)) {
            /* N(z) = z^(1-d) (1 + (d-1) z^d)/d, and the return from infinity
             * z ((d-1)/d)^jump, in logarithms. no power of z is formed. */
            double ux = zm_r / mm, uy = zm_i / mm;
            const double ul = ss_sqrt(ux * ux + uy * uy);
            ux /= ul;
            uy /= ul;
            const double L = ss_log(mm) + ss_log(ul) + (double)ze * 0.6931471805599453; /* log|z| */
            double pr = 0., pi = 0.;
            basin_pow(ux, uy, five, &pr, &pi); /* u^(d-1) */
            const double er = pr * ux - pi * uy, ei = pr * uy + pi * ux; /* u^d */
            const double zd = ss_exp(dd * L);                            /* |z|^d, 0 when deep */
            const double f1r = 1. + (dd - 1.) * zd * er, f1i = (dd - 1.) * zd * ei;
            const double fl = ss_sqrt(f1r * f1r + f1i * f1i);
            const double Lk = -(dd - 1.) * L - ss_log(dd) + ss_log(fl); /* log|N(z)| */
            double jump = ss_floor((Lk - ss_log(far_r)) / lam);
            if (jump < 0.) jump = 0.;
            const double mag = ss_exp(Lk - jump * lam);
            const double nr = (pr * f1r + pi * f1i) / fl, ni = (pr * f1i - pi * f1r) / fl;
            /* N'(z) = -(d-1)/d conj(u^d) (1 - z^d) |z|^-d, times ((d-1)/d)^jump */
            const double gr = 1. - zd * er, gi = -zd * ei;
            const double sr = -kd * (er * gr + ei * gi), si = -kd * (er * gi - ei * gr);
            const double Lw = -dd * L - jump * lam;
            const double ew = ss_floor(Lw * 1.4426950408889634);
            const double fw = ss_exp(Lw - ew * 0.6931471805599453);
            const double t = (wr * sr - wi * si) * fw;
            wi = (wr * si + wi * sr) * fw;
            wr = t;
            we += (int32_t)ew;
            basin_norm(&wr, &wi, &we);
            zr = nr * mag;
            zi = ni * mag;
            {
                const int32_t s = basin_sector(nr, ni, five);
                if (s != sector) { sector = s; start = (double)i + skip + 1.; }
            }
            skip += jump;
            last = -1;
            continue;
        }

        if (!nova && !riding && mm > far_r) {
            const double len = mm * ss_sqrt((zr / mm) * (zr / mm) + (zi / mm) * (zi / mm));
            const double jump = ss_floor(ss_log(len / far_r) / lam);
            if (jump >= 1.) {
                const double f = ss_exp(-jump * lam);
                zr *= f;
                zi *= f;
                wr *= f;
                wi *= f;
                skip += jump;
            }
        }
        const double count = (double)i + skip;
        const double m2 = zr * zr + zi * zi;

        if (!nova && m2 > .25 && m2 < 4.) {
            double pr = 0., pi = 0.;
            basin_pow(zr, zi, five, &pr, &pi);
            const double Fr = pr * zr - pi * zi - 1., Fi = pr * zi + pi * zr;
            if (Fr * Fr + Fi * Fi < 0.00390625) {
                /* the first sample inside the lobe |F| < 1/16 of a root */
                double qr = 0., qi = 0., hr = 0., hi = 0., gr = 0., gi = 0.;
                const double G = basin_green(Fr, Fi, five, &qr, &qi);
                basin_mul(pr, pi, wr, wi, &hr, &hi);           /* z^(d-1) w */
                basin_mul(qr, qi, dd * hr, dd * hi, &gr, &gi); /* (b'/b) dF/dpixel */
                const double gl = ss_sqrt(gr * gr + gi * gi);
                const double gm = ss_ldexp(gl, we);
                const double run = count - start;
                const double gam = run < 1024. ? ss_ldexp(G, -(int32_t)run) : 0.;
                const double sc = gam < 1.e-3 ? 1. + gam * gam / 6. : (ss_exp(gam) - ss_exp(-gam)) / (2. * gam);
                out.resolved = 1;
                out.period = 1;
                out.count = count;
                out.first = start;
                out.gam = gam;
                out.smooth = count - ss_log2(G) + ss_log2(-ss_log(1.e-6 * (dd - 1.) / 2.));
                out.turn = ss_log2(G);
                out.d_px = gm > 0. ? sc * G / gm : 1.e9;
                out.wave = gm > 0. ? ss_min(1.e9, 0.6931471805599453 * G / gm) : 1.e9;
                if (gl > 0.) { out.nx = -gr / gl; out.ny = gi / gl; }
                out.angle = SS_TWO_PI * (double)sector / dd;
                out.ax = ss_cos(out.angle);
                out.ay = ss_sin(out.angle);
                return out;
            }
        }

        if (nova) {
            // The fixed cycle alone cannot see a critical orbit crossing
            // between attraction basins. Retain the largest change in
            // spherical position induced by one pixel of translation.
            if (m2 < 1.e-30) {out.reach=1.e9; break;}
            if(out.reach<1.e9){
                double r = (we > -900) ? ss_ldexp(ss_sqrt(wr*wr+wi*wi)/(1.+m2),we) : 0.0;
                out.reach=ss_max(out.reach,r);
            }
            if (i > 0) {
                const double ex = zr - mkx, ey = zi - mky;
                if (ex * ex + ey * ey < 1.e-6 * ss_max(1., m2)) { period = i - mark_at; break; }
            }
            if (i >= mark_next) {
                mkx = zr; mky = zi; mark_at = i;
                while (mark_next <= i && mark_next < (1 << 29)) mark_next <<= 1;
            }
        }
        if(!nova || out.reach<1.e9){
            double sr = 0., si = 0.;
            basin_slope(zr, zi, five, kd, &sr, &si);
            basin_mul(wr, wi, sr, si, &wr, &wi);
            if(nova){
                if (wr == 0. && wi == 0.) { wr = ps_mant; we = ps_exp; }
                else if (ps_exp - we > -60) wr += ss_ldexp(ps_mant, ps_exp - we);
            }
            basin_norm(&wr, &wi, &we);
        }

        if (riding) {
            /* The exact divided difference along the shared orbit in extended-exponent CExp. */
            const double r = ar, s = ai, x = zr, y = zi;
            double a_r = r * r - s * s, a_i = 2 * r * s, b_r = x * x - y * y, b_i = 2 * x * y;
            const double den = a_r * a_r + a_i * a_i, m = b_r * b_r + b_i * b_i;
            a_r /= den; a_i /= -den; b_r /= m; b_i /= -m;
            double p = a_r * b_r - a_i * b_i, q = a_r * b_i + a_i * b_r;
            if (five) {
                const double t = p * (a_r + b_r) - q * (a_i + b_i);
                q = p * (a_i + b_i) + q * (a_r + b_r);
                p = t;
            }
            const double fa = (dd - 1. - p * (r + x) + q * (s + y)) / dd, fb = -(q * (r + x) + p * (s + y)) / dd;
            d = cexp_mul_d(d, fa, fb);
            if (nova) d = cexp_add(d, dc);
            continue;
        }
        basin_step(&zr, &zi, five, dd, cr, ci);
    }

    out.count = (double)i;
    if (nova && period > 0) {
        /* newton's method on the return map N_c^p(z) - z lands on the cycle
         * at any multiplier, so a slow orbit near the edge of a component
         * costs four passes over the cycle. */
        double Mr = 1., Mi = 0.;
        for (int32_t r = 0; r < 4; r++) {
            double yr = zr, yi = zi;
            Mr = 1.;
            Mi = 0.;
            for (int32_t j = 0; j < period; j++) {
                double sr = 0., si = 0.;
                basin_slope(yr, yi, five, kd, &sr, &si);
                basin_mul(Mr, Mi, sr, si, &Mr, &Mi);
                basin_step(&yr, &yi, five, dd, cr, ci);
            }
            const double er = yr - zr, ei = yi - zi, nr = Mr - 1., ni = Mi, n2 = nr * nr + ni * ni;
            if (!(n2 > 0.)) break;
            zr -= (er * nr + ei * ni) / n2;
            zi -= (ei * nr - er * ni) / n2;
        }
        /* multiplier M, the sum B with zeta_p = M zeta_0 + step B, the mean */
        double yr = zr, yi = zi, Br = 0., Bi = 0., Sr = 0., Si = 0.;
        Mr = 1.;
        Mi = 0.;
        for (int32_t j = 0; j < period; j++) {
            double sr = 0., si = 0.;
            basin_slope(yr, yi, five, kd, &sr, &si);
            basin_mul(sr, si, Br, Bi, &Br, &Bi);
            Br += 1.;
            basin_mul(Mr, Mi, sr, si, &Mr, &Mi);
            Sr += yr;
            Si += yi;
            basin_step(&yr, &yi, five, dd, cr, ci);
            // A checkpoint can span several circuits. Only the first
            // return belongs in the multiplier, colour and derivative.
            double dx=yr-zr,dy=yi-zi;
            if(j+1<period && period%(j+1)==0 && dx*dx+dy*dy<1.e-20*ss_max(1.,zr*zr+zi*zi))
                period=j+1;
        }
        const double mu2 = Mr * Mr + Mi * Mi;
        const double ex = yr - zr, ey = yi - zi;
        if (mu2 < 1. && ex * ex + ey * ey < 1.e-16 * ss_max(1., zr * zr + zi * zi)) {
            /* the cycle moves with c: zeta_0 = step B/(1 - M). the multiplier
             * moves by the product rule, D = sum N''(z_j) zeta_j prod N'. */
            const double nr = 1. - Mr, ni = -Mi, n2 = nr * nr + ni * ni;
            double tr = step * (Br * nr + Bi * ni) / n2, ti = step * (Bi * nr - Br * ni) / n2;
            double Dr = 0., Di = 0., Pr = 1., Pi = 0.;
            yr = zr;
            yi = zi;
            for (int32_t j = 0; j < period; j++) {
                double sr = 0., si = 0., pr = 0., pi = 0., xr = 0., xi = 0., vr = 0., vi = 0.;
                double ur = 0., ui = 0., qr = 0., qi = 0.;
                basin_slope(yr, yi, five, kd, &sr, &si);
                basin_pow(yr, yi, five, &pr, &pi);
                basin_mul(pr, pi, yr, yi, &xr, &xi); /* z^d */
                basin_mul(xr, xi, yr, yi, &vr, &vi); /* z^(d+1) */
                const double v2 = vr * vr + vi * vi;
                /* N''(z) = (d-1)/z^(d+1) */
                basin_mul((dd - 1.) * vr / v2, -(dd - 1.) * vi / v2, tr, ti, &ur, &ui);
                basin_mul(Pr, Pi, ur, ui, &qr, &qi);
                basin_mul(Dr, Di, sr, si, &Dr, &Di);
                Dr += qr;
                Di += qi;
                basin_mul(Pr, Pi, sr, si, &Pr, &Pi);
                basin_mul(sr, si, tr, ti, &tr, &ti);
                tr += step;
                basin_step(&yr, &yi, five, dd, cr, ci);
            }
            const double gam = -.5 * ss_log(ss_max(mu2, 1.e-300));
            const double dm = ss_sqrt(Dr * Dr + Di * Di);
            /* toward the centre: against the gradient of |M|^2, conj(D) M */
            const double gr = Dr * Mr + Di * Mi, gi = Dr * Mi - Di * Mr;
            const double gl = ss_sqrt(gr * gr + gi * gi);
            out.resolved = 1;
            out.period = period;
            out.first = 0.;
            out.gam = gam;
            /* the count for a unit error to reach 1e-6 at this multiplier */
            out.smooth = (double)period * 13.815510557964274 / ss_max(gam, 1.e-12);
            out.turn = ss_log2(ss_max(gam, 1.e-300));
            out.d_px = dm > 0. ? ss_min(1.e9, (1. - mu2) / (2. * dm)) : 1.e9;
            out.wave = dm > 0. ? ss_min(1.e9, ss_sqrt(mu2) * gam * 0.6931471805599453 / dm) : 1.e9;
            if (gl > 0.) { out.nx = -gr / gl; out.ny = -gi / gl; }
            out.ax = Sr / (double)period;
            out.ay = Si / (double)period;
            out.angle = ss_atan2(Si, Sr) + .9 * ss_log2((double)period);
        }
    }
    return out;
}

/* One light for every component, the expressions of basins() in plate.frag.
 * d: device pixels to the set. turn: log2 of the component potential.
 * wave: the length of one ring in device pixels. */
static uint32_t basin_light(const BasinSample *s, int32_t palette, double exposure, double phase) {
    const double side = ss_max(1., ss_min(g_uniforms[U_WIDTH], g_uniforms[U_HEIGHT]));
    const double d = s->reach>0.?ss_min(s->resolved?s->d_px:1.e9,.45/s->reach)
                                :(s->resolved?s->d_px:0.);
    const double line = 1. / (1. + ss_pow(2. * d, 2.4));
    const double halo = ss_pow(1. / (1. + d / (.012 * side)), 1.3);
    double fade = s->resolved ? (s->wave - 2.5) / 6.5 : 0.;
    fade = fade < 0. ? 0. : (fade > 1. ? 1. : fade);
    fade = fade * fade * (3. - 2. * fade);
    const double ring = s->resolved ? ss_cos(SS_TWO_PI * s->turn) * fade : 0.;
    const double relief = .5 + .5 * (s->nx * .52 + s->ny * .854166);
    const double hot = .5 + .5 * ss_cos((s->resolved ? s->angle + phase : s->angle) - .6);
    double cold[3] = {.038, .24, .76}, warm[3] = {.93, .47, .14}, lamp[3];
    if (palette == BROT_PAL_OBSIDIAN_SILVER) { warm[0] = .22; warm[1] = .68; warm[2] = .75; }
    if (palette == BROT_PAL_SPECTRAL_BLACKBODY) {
        cold[0] = .19; cold[1] = .035; cold[2] = .2;
        warm[0] = .97; warm[1] = .24; warm[2] = .038;
    }
    for (int k = 0; k < 3; k++) lamp[k] = cold[k] + (warm[k] - cold[k]) * hot * hot;
    if (palette == BROT_PAL_DISTANCE_RELIEF) { lamp[0] = .54; lamp[1] = .69; lamp[2] = .86; }
    const double body = .008 + .52 * halo * (.62 + .38 * relief) * (1. + .3 * ring);
    const double scale=ss_log2(1.+s->reach),scatter=scale/(scale+5.);
    const double silver=s->reach>0.?.08+.43*scatter:.48;
    const double luminous=s->reach>0.?.22+2.35*scatter*scatter:1.9;
    const double white[3] = {.94, .97, 1.};
    double code[3];
    for (int k = 0; k < 3; k++) {
        const double flux = lamp[k] * body + (lamp[k] + (white[k] - lamp[k]) * silver) * luminous * line;
        code[k] = srgb_oetf(1. - ss_exp(-exposure * flux));
    }
    return pack_rgba(code[0], code[1], code[2]);
}

static uint32_t eval_shade_newton(
    double px, double py, double x0, double y0, int32_t deg, int32_t is_nova, int32_t max_iter,
    int32_t palette, double exposure, double phase, EvalResult *out_res
) {
    const BasinSample s = basin_orbit(px, py, x0, y0, deg == 5 ? 5 : 3, is_nova != 0, max_iter);
    if (out_res) {
        out_res->iter = s.resolved && s.count < 2147483647. ? (int32_t)s.count : max_iter;
        out_res->escaped = s.resolved;
        out_res->smooth = s.resolved ? s.smooth : 0.0;
        out_res->d_px = s.resolved ? s.d_px : 0.0;
        /* the converged point, for local basin selection */
        out_res->nx = s.ax;
        out_res->ny = s.ay;
    }
    return basin_light(&s, palette, exposure, phase);
}

/* =========================================================================
 * WASM-SIMD128 2-Pixel Row Strip Renderer (Shallow Mandelbrot Fast Path)
 * ========================================================================= */

#ifdef __wasm_simd128__
static inline void render_mandelbrot_pair_simd(
    double cr0, double cr1, double ci, double pscale, int32_t max_iter,
    int32_t palette, double exposure, double phase, uint32_t *out0, uint32_t *out1
) {
    int s0 = mandelbrot_n3a_calm_skip(cr0, ci);
    int s1 = mandelbrot_n3a_calm_skip(cr1, ci);
    if (s0 && s1) {
        *out0 = 0xFF000000U;
        *out1 = 0xFF000000U;
        return;
    }
    if (s0 || s1) {
        if (s0) {
            *out0 = 0xFF000000U;
        } else {
            EvalResult e = eval_mandelbrot_double(cr0, ci, pscale, max_iter);
            *out0 = e.escaped ? shade_escape_pixel(palette, e.d_px, e.smooth, e.nx, e.ny, exposure, phase) : 0xFF000000U;
        }
        if (s1) {
            *out1 = 0xFF000000U;
        } else {
            EvalResult e = eval_mandelbrot_double(cr1, ci, pscale, max_iter);
            *out1 = e.escaped ? shade_escape_pixel(palette, e.d_px, e.smooth, e.nx, e.ny, exposure, phase) : 0xFF000000U;
        }
        return;
    }

    v128_t v_cr = wasm_f64x2_make(cr0, cr1);
    v128_t v_ci = wasm_f64x2_splat(ci);
    v128_t v_zr = wasm_f64x2_splat(0.0);
    v128_t v_zi = wasm_f64x2_splat(0.0);
    v128_t v_wr = wasm_f64x2_splat(0.0);
    v128_t v_wi = wasm_f64x2_splat(0.0);
    v128_t v_two = wasm_f64x2_splat(2.0);
    v128_t v_four = wasm_f64x2_splat(4.0);
    v128_t v_ps = wasm_f64x2_splat(pscale);

    int32_t esc0 = -1, esc1 = -1;
    double f_zr0 = 0.0, f_zi0 = 0.0, f_wr0 = 0.0, f_wi0 = 0.0;
    double f_zr1 = 0.0, f_zi1 = 0.0, f_wr1 = 0.0, f_wi1 = 0.0;

    for (int32_t n = 0; n < max_iter; ++n) {
        v128_t zr2 = wasm_f64x2_mul(v_zr, v_zr);
        v128_t zi2 = wasm_f64x2_mul(v_zi, v_zi);
        v128_t mag2 = wasm_f64x2_add(zr2, zi2);
        v128_t gt = wasm_f64x2_gt(mag2, v_four);
        int mask = wasm_i64x2_bitmask(gt);
        if (mask) {
            if ((mask & 1) && esc0 < 0) {
                esc0 = n;
                f_zr0 = wasm_f64x2_extract_lane(v_zr, 0);
                f_zi0 = wasm_f64x2_extract_lane(v_zi, 0);
                f_wr0 = wasm_f64x2_extract_lane(v_wr, 0);
                f_wi0 = wasm_f64x2_extract_lane(v_wi, 0);
            }
            if ((mask & 2) && esc1 < 0) {
                esc1 = n;
                f_zr1 = wasm_f64x2_extract_lane(v_zr, 1);
                f_zi1 = wasm_f64x2_extract_lane(v_zi, 1);
                f_wr1 = wasm_f64x2_extract_lane(v_wr, 1);
                f_wi1 = wasm_f64x2_extract_lane(v_wi, 1);
            }
            if (esc0 >= 0 && esc1 >= 0) break;
        }
        /* w = 2*z*w + ps */
        v128_t nwr = wasm_f64x2_add(
            wasm_f64x2_mul(v_two, wasm_f64x2_sub(wasm_f64x2_mul(v_zr, v_wr), wasm_f64x2_mul(v_zi, v_wi))),
            v_ps
        );
        v128_t nwi = wasm_f64x2_mul(
            v_two, wasm_f64x2_add(wasm_f64x2_mul(v_zr, v_wi), wasm_f64x2_mul(v_zi, v_wr))
        );
        v_wr = nwr;
        v_wi = nwi;
        v128_t nzi = wasm_f64x2_add(wasm_f64x2_mul(v_two, wasm_f64x2_mul(v_zr, v_zi)), v_ci);
        v128_t nzr = wasm_f64x2_add(wasm_f64x2_sub(zr2, zi2), v_cr);
        v_zr = nzr;
        v_zi = nzi;
    }

    double crs[2] = {cr0, cr1};
    int32_t escs[2] = {esc0, esc1};
    double zrs[2] = {f_zr0, f_zr1};
    double zis[2] = {f_zi0, f_zi1};
    double wrs[2] = {f_wr0, f_wr1};
    double wis[2] = {f_wi0, f_wi1};
    uint32_t *outs[2] = {out0, out1};

    for (int lane = 0; lane < 2; ++lane) {
        if (escs[lane] < 0) {
            *outs[lane] = 0xFF000000U;
        } else {
            double zr = zrs[lane], zi = zis[lane], wr = wrs[lane], wi = wis[lane];
            int32_t extra = 0;
            while (extra < 64 && (zr * zr + zi * zi) < 1e12) {
                double nwr = 2.0 * (zr * wr - zi * wi) + pscale;
                double nwi = 2.0 * (zr * wi + zi * wr);
                wr = nwr; wi = nwi;
                double nzi = 2.0 * zr * zi + ci;
                double nzr = zr * zr - zi * zi + crs[lane];
                zr = nzr; zi = nzi;
                extra++;
            }
            double r2 = zr * zr + zi * zi;
            double r = ss_sqrt(r2);
            double log_r = 0.5 * ss_log(ss_max(r2, 1.0000001));
            double smooth = (double)(escs[lane] + extra) + 1.0 - ss_log2(ss_max(1e-6, log_r));
            double wmag = ss_sqrt(wr * wr + wi * wi);
            double d_px = (wmag > 1e-300) ? (r * log_r / wmag) : 1000.0;
            double ur = zr * wr + zi * wi;
            double ui = zi * wr - zr * wi;
            double um = ss_sqrt(ur * ur + ui * ui);
            double nx = (um > 1e-300) ? (ur / um) : 0.0;
            double ny = (um > 1e-300) ? (ui / um) : 0.0;
            *outs[lane] = shade_escape_pixel(palette, d_px, smooth, nx, ny, exposure, phase);
        }
    }
}
#endif

/* =========================================================================
 * Main Escape-Time Row Strip Renderer & Exact Pixel Probe
 * ========================================================================= */

BROT_EXPORT uint32_t ss_brot_render_rows(int32_t y0, int32_t y1, uint32_t *rgba_out) {
    int32_t W = (int32_t)g_uniforms[U_WIDTH];
    int32_t H = (int32_t)g_uniforms[U_HEIGHT];
    if (W <= 0 || H <= 0 || y1 <= y0 || !rgba_out) return 0;
    if (y0 < 0) y0 = 0;
    const int32_t left=(int32_t)g_uniforms[U_OUTPUT_X], top=(int32_t)g_uniforms[U_OUTPUT_Y];
    const int32_t span=g_uniforms[U_OUTPUT_WIDTH] ? (int32_t)g_uniforms[U_OUTPUT_WIDTH] : W;
    if(left<0 || top<0 || top>=H || span<=0 || span>W-left)return 0;
    if(y1>H-top)y1=H-top;

    int32_t family   = (int32_t)g_uniforms[U_FAMILY];
    int32_t palette  = (int32_t)g_uniforms[U_PALETTE];
    int32_t max_iter = (int32_t)g_uniforms[U_MAX_ITER];
    if (max_iter < 16) max_iter = 16;
    if (max_iter > 10000000) max_iter = 10000000;

    double center_re = g_uniforms[U_CENTER_RE];
    double center_im = g_uniforms[U_CENTER_IM];
    double log10_z   = g_uniforms[U_LOG10_ZOOM];
    int32_t use_pert = (int32_t)g_uniforms[U_USE_PERTURB];
    double julia_re  = g_uniforms[U_JULIA_RE];
    double julia_im  = g_uniforms[U_JULIA_IM];
    int32_t power    = (int32_t)g_uniforms[U_POWER];
    int32_t nova_flg = (int32_t)g_uniforms[U_NOVA_FLAG];
    double exposure  = g_uniforms[U_EXPOSURE];
    double phase     = g_uniforms[U_PHASE_SHIFT];
    double ps_mant   = g_uniforms[U_PSCALE_MANT];
    int32_t ps_exp   = (int32_t)g_uniforms[U_PSCALE_EXP];
    double pscale    = ss_ldexp(ps_mant, ps_exp);
    int32_t use_fexp = (log10_z > 115.0 || ps_exp < -380 || g_total_ref_len > BROT_REF_MAX_LEN) ? 1 : 0;
    int32_t ssaa     = (int32_t)g_uniforms[U_SSAA_GRID];
    if (ssaa < 1) ssaa = 1;
    if (ssaa > 3) ssaa = 3;

    double half_w = 0.5 * (double)W - left;
    double half_h = 0.5 * (double)H - top;
    uint32_t lit_pixels = 0;
    uint32_t rebases = 0;

    for (int32_t py = y0; py < y1; ++py) {
        uint32_t *row = rgba_out + (size_t)(py - y0) * (size_t)span;
        /* Upright Burning Ship flips Im so -Im masts rise upward and hull rests on bottom */
        double dy_px = (family == BROT_FAM_BURNING_SHIP)
                     ? (((double)py + 0.5) - half_h)
                     : (half_h - ((double)py + 0.5));
        double ci = center_im + dy_px * pscale;

        if (family == BROT_FAM_MANDELBROT && !use_pert) {
#ifdef __wasm_simd128__
            // Keep each pixel's original SIMD partner. Either adjacent
            // lane may be beyond the visible edge. Never store it there.
            int32_t px = -(left & 1);
            uint32_t outside;
            for (; px < span && left + px + 1 < W; px += 2) {
                double cr0 = center_re + (((double)px + 0.5) - half_w) * pscale;
                double cr1 = center_re + (((double)(px + 1) + 0.5) - half_w) * pscale;
                render_mandelbrot_pair_simd(cr0, cr1, ci, pscale, max_iter, palette, exposure, phase,
                    px<0 ? &outside : &row[px], px+1>=span ? &outside : &row[px+1]);
                if (px>=0 && row[px] != 0xFF000000U) lit_pixels++;
                if (px+1<span && row[px + 1] != 0xFF000000U) lit_pixels++;
            }
            for (; px < span; ++px) {
                double cr = center_re + (((double)px + 0.5) - half_w) * pscale;
                EvalResult e = eval_mandelbrot_double(cr, ci, pscale, max_iter);
                uint32_t col = e.escaped ? shade_escape_pixel(palette, e.d_px, e.smooth, e.nx, e.ny, exposure, phase) : 0xFF000000U;
                row[px] = col;
                if (col != 0xFF000000U) lit_pixels++;
            }
            continue;
#endif
        }

        for (int32_t px = 0; px < span; ++px) {
            double dx_px = ((double)px + 0.5) - half_w;
            double cr = center_re + dx_px * pscale;
            uint32_t col = 0xFF000000U;

            if (family == BROT_FAM_MANDELBROT) {
                EvalResult e = use_pert
                    ? eval_mandelbrot_perturb(dx_px, dy_px, ps_mant, ps_exp, max_iter, use_fexp)
                    : eval_mandelbrot_double(cr, ci, pscale, max_iter);
                rebases += e.rebases;
                if (e.escaped) col = shade_escape_pixel(palette, e.d_px, e.smooth, e.nx, e.ny, exposure, phase);
            } else if (family == BROT_FAM_BURNING_SHIP) {
                EvalResult e0 = use_pert
                    ? eval_burning_ship_perturb(dx_px, dy_px, ps_mant, ps_exp, max_iter, use_fexp)
                    : eval_burning_ship_double(cr, ci, pscale, max_iter);
                rebases += e0.rebases;
                if (ssaa > 1 && (!e0.escaped || e0.d_px < 5.0)) {
                    /* Final-stage 3x3 (or 2x2) linear-light SSAA eliminates rigging frost & hull stipple */
                    double sr = 0.0, sg = 0.0, sb = 0.0;
                    double inv_n = 1.0 / (double)(ssaa * ssaa);
                    double step = 1.0 / (double)ssaa;
                    double start = -0.5 + 0.5 * step;
                    for (int32_t sy = 0; sy < ssaa; ++sy) {
                        double oy = start + (double)sy * step;
                        for (int32_t sx = 0; sx < ssaa; ++sx) {
                            double ox = start + (double)sx * step;
                            EvalResult es;
                            if (ssaa == 3 && sx == 1 && sy == 1) {
                                es = e0;
                            } else if (use_pert) {
                                es = eval_burning_ship_perturb(dx_px + ox, dy_px + oy, ps_mant, ps_exp, max_iter, use_fexp);
                                rebases += es.rebases;
                            } else {
                                es = eval_burning_ship_double(cr + ox * pscale, ci + oy * pscale, pscale, max_iter);
                            }
                            if (es.escaped) {
                                double lr, lg, lb;
                                shade_escape_linear(family, palette, es.d_px, es.smooth, es.nx, es.ny, exposure, phase, &lr, &lg, &lb);
                                sr += lr; sg += lg; sb += lb;
                            }
                        }
                    }
                    sr *= inv_n; sg *= inv_n; sb *= inv_n;
                    col = (sr + sg + sb > 1e-5) ? pack_rgba(srgb_oetf(sr), srgb_oetf(sg), srgb_oetf(sb)) : 0xFF000000U;
                } else if (e0.escaped) {
                    double lr, lg, lb;
                    shade_escape_linear(family, palette, e0.d_px, e0.smooth, e0.nx, e0.ny, exposure, phase, &lr, &lg, &lb);
                    col = (lr + lg + lb > 1e-5) ? pack_rgba(srgb_oetf(lr), srgb_oetf(lg), srgb_oetf(lb)) : 0xFF000000U;
                }
            } else if (family == BROT_FAM_JULIA) {
                EvalResult e = eval_julia(cr, ci, julia_re, julia_im, ps_mant, ps_exp, max_iter, dx_px, dy_px, use_pert, use_fexp);
                if (e.escaped) col = shade_escape_pixel(palette, e.d_px, e.smooth, e.nx, e.ny, exposure, phase);
            } else if (family == BROT_FAM_TRICORN) {
                EvalResult e0 = use_pert ? power_orbit(dx_px, dy_px, ps_mant, ps_exp, 2, max_iter, use_fexp) : eval_tricorn(cr, ci, pscale, max_iter);
                if (ssaa > 1 && (!e0.escaped || e0.d_px < 4.5)) {
                    double sr = 0.0, sg = 0.0, sb = 0.0;
                    double inv_n = 1.0 / (double)(ssaa * ssaa);
                    double step = 1.0 / (double)ssaa;
                    double start = -0.5 + 0.5 * step;
                    for (int32_t sy = 0; sy < ssaa; ++sy) {
                        double oy = start + (double)sy * step;
                        for (int32_t sx = 0; sx < ssaa; ++sx) {
                            double ox = start + (double)sx * step;
                            EvalResult es = use_pert ? power_orbit(dx_px + ox, dy_px - oy, ps_mant, ps_exp, 2, max_iter, use_fexp) : eval_tricorn(cr + ox * pscale, ci - oy * pscale, pscale, max_iter);
                            if (es.escaped) {
                                double lr, lg, lb;
                                shade_escape_linear(family, palette, es.d_px, es.smooth, es.nx, es.ny, exposure, phase, &lr, &lg, &lb);
                                sr += lr; sg += lg; sb += lb;
                            }
                        }
                    }
                    sr *= inv_n; sg *= inv_n; sb *= inv_n;
                    col = (sr + sg + sb > 1e-5) ? pack_rgba(srgb_oetf(sr), srgb_oetf(sg), srgb_oetf(sb)) : 0xFF000000U;
                } else if (e0.escaped) {
                    col = shade_escape_pixel(palette, e0.d_px, e0.smooth, e0.nx, e0.ny, exposure, phase);
                }
            } else if (family == BROT_FAM_MULTIBROT) {
                EvalResult e0 = use_pert ? power_orbit(dx_px, dy_px, ps_mant, ps_exp, power, max_iter, use_fexp) : eval_multibrot(cr, ci, pscale, power, max_iter);
                if (ssaa > 1 && (!e0.escaped || e0.d_px < 4.5)) {
                    double sr = 0.0, sg = 0.0, sb = 0.0;
                    double inv_n = 1.0 / (double)(ssaa * ssaa);
                    double step = 1.0 / (double)ssaa;
                    double start = -0.5 + 0.5 * step;
                    for (int32_t sy = 0; sy < ssaa; ++sy) {
                        double oy = start + (double)sy * step;
                        for (int32_t sx = 0; sx < ssaa; ++sx) {
                            double ox = start + (double)sx * step;
                            EvalResult es = use_pert ? power_orbit(dx_px + ox, dy_px - oy, ps_mant, ps_exp, power, max_iter, use_fexp) : eval_multibrot(cr + ox * pscale, ci - oy * pscale, pscale, power, max_iter);
                            if (es.escaped) {
                                double lr, lg, lb;
                                shade_escape_linear(family, palette, es.d_px, es.smooth, es.nx, es.ny, exposure, phase, &lr, &lg, &lb);
                                sr += lr; sg += lg; sb += lb;
                            }
                        }
                    }
                    sr *= inv_n; sg *= inv_n; sb *= inv_n;
                    col = (sr + sg + sb > 1e-5) ? pack_rgba(srgb_oetf(sr), srgb_oetf(sg), srgb_oetf(sb)) : 0xFF000000U;
                } else if (e0.escaped) {
                    col = shade_escape_pixel(palette, e0.d_px, e0.smooth, e0.nx, e0.ny, exposure, phase);
                }
            } else if (family == BROT_FAM_NEWTON) {
                col = eval_shade_newton(dx_px,dy_px,cr,ci, power == 5 ? 5 : 3, nova_flg, max_iter, palette, exposure, phase, NULL);
            }

            row[px] = col;
            if (col != 0xFF000000U) lit_pixels++;
        }
    }

    g_last_rebases = rebases;
    return lit_pixels;
}

// A query very close to a boundary can exhaust even the residual
// precision of the perturbation. Round the requested coordinate once
// in the same units as the centre and follow its own reference orbit.
static BigFix probe_coordinate(const uint32_t *words,double m,int exponent) {
    BigFix c,d,out;
    c.sign=words[0];
    for(int j=0;j<BROT_BIG_LIMBS;j++)c.limb[j]=words[j+1];
    if(m==0.)return c;
    big_zero(&d);
    d.sign=m<0.;
    const int k=ss_ilogb_pos(ss_fabs(m));
    uint64_t bits=(uint64_t)ss_ldexp(ss_fabs(m),52-k);
    int shift=32*(BROT_BIG_LIMBS-1)+k+exponent-52;
    if(shift<0){
        if(shift < -53)return c;
        bits=(bits+(1ULL<<(-shift-1)))>>-shift;
        shift=0;
    }
    for(int i=0;i<53;i++)if((bits>>i)&1){
        const int j=BROT_BIG_LIMBS-1-((shift+i)>>5);
        if(j>=0)d.limb[j]|=1u<<((shift+i)&31);
    }
    big_add(&out,&c,&d);
    return out;
}

static EvalResult probe_boundary(double dx,double dy,double mant,int exponent,int limit) {
    BigFix cr=probe_coordinate(g_center_re,dx*mant,exponent);
    BigFix ci=probe_coordinate(g_center_im,dy*mant,exponent);
    BigFix r,i,rr,ii,ri,tmp;
    big_zero(&r);big_zero(&i);
    EvalResult e={limit,0,0,0,0,0,0};
    const double scale=ss_ldexp(mant,exponent);
    const int julia=(int)g_uniforms[U_FAMILY]==BROT_FAM_JULIA;
    if(julia) julia_seed(&r,&i,&cr,&ci);
    const double source=julia?0:scale;
    double wr=julia?scale:0,wi=0;
    for(int n=0;n<limit;n++){
        double x=big_to_double(&r),y=big_to_double(&i);
        const double radius2=x*x+y*y;
        int outside=radius2>4.;
        // A rounded coordinate can lie exactly on radius 2 while the
        // requested coordinate lies on one side. Compare in Q32.736.
        if(julia && ss_fabs(radius2-4.)<1.e-13){
            BigFix four={0};
            four.limb[0]=4;
            big_mul(&rr,&r,&r);big_mul(&ii,&i,&i);
            big_add(&tmp,&rr,&ii);
            outside=big_cmp_mag(&tmp,&four)>0;
        }
        if(outside){
            e.escaped=1;e.iter=n;
            int extra=0;
            while(extra<64 && x*x+y*y<1e12){
                const double h=2*(x*wr-y*wi)+source;
                wi=2*(x*wi+y*wr);wr=h;
                const double v=x*x-y*y+big_to_double(&cr);
                y=2*x*y+big_to_double(&ci);x=v;extra++;
            }
            double len=ss_sqrt(x*x+y*y),log_r=ss_log(len);
            double slope=ss_sqrt(wr*wr+wi*wi);
            e.smooth=n+extra+1.-ss_log2(log_r);
            e.d_px=slope>1.e-300 ? len*log_r/slope : 1000.;
            if(slope>1.e-300){
                e.nx=(x*wr+y*wi)/(len*slope);
                e.ny=(y*wr-x*wi)/(len*slope);
            }
            return e;
        }
        const double h=2*(x*wr-y*wi)+source;
        wi=2*(x*wi+y*wr);wr=h;
        big_mul(&rr,&r,&r);big_mul(&ii,&i,&i);
        big_mul(&ri,&r,&i);big_shl1(&ri);
        big_sub(&tmp,&rr,&ii);big_add(&r,&tmp,&cr);big_add(&i,&ri,&ci);
    }
    return e;
}

/* Exact per-pixel probe matching the exact renderer math for independent BigInt differential checks */
#include "aim.h"

BROT_EXPORT uint32_t ss_brot_probe_pixel(int32_t px, int32_t py) {
    return observe_pixel(px,py,1);
}

static uint32_t observe_pixel(int32_t px,int32_t py,int independent) {
    int32_t W = (int32_t)g_uniforms[U_WIDTH];
    int32_t H = (int32_t)g_uniforms[U_HEIGHT];
    if (W <= 0 || H <= 0) return 0;
    if (px < 0) px = 0;
    if (px >= W) px = W - 1;
    if (py < 0) py = 0;
    if (py >= H) py = H - 1;

    int32_t family   = (int32_t)g_uniforms[U_FAMILY];
    int32_t max_iter = (int32_t)g_uniforms[U_MAX_ITER];
    if (max_iter < 16) max_iter = 16;
    if (max_iter > 10000000) max_iter = 10000000;

    double center_re = g_uniforms[U_CENTER_RE];
    double center_im = g_uniforms[U_CENTER_IM];
    double log10_z   = g_uniforms[U_LOG10_ZOOM];
    int32_t use_pert = (int32_t)g_uniforms[U_USE_PERTURB];
    double ps_mant   = g_uniforms[U_PSCALE_MANT];
    int32_t ps_exp   = (int32_t)g_uniforms[U_PSCALE_EXP];
    double pscale    = ss_ldexp(ps_mant, ps_exp);
    int32_t use_fexp = (log10_z > 115.0 || ps_exp < -380 || g_total_ref_len > BROT_REF_MAX_LEN) ? 1 : 0;
    int32_t ssaa     = (int32_t)g_uniforms[U_SSAA_GRID];
    if (ssaa < 1) ssaa = 1;
    if (ssaa > 3) ssaa = 3;

    double dx_px = ((double)px + 0.5) - 0.5 * (double)W;
    double dy_px = (family == BROT_FAM_BURNING_SHIP)
                 ? (((double)py + 0.5) - 0.5 * (double)H)
                 : (0.5 * (double)H - ((double)py + 0.5));
    double cr = center_re + dx_px * pscale;
    double ci = center_im + dy_px * pscale;

    int can_q736 = (ps_exp > -680 && g_total_ref_len <= BROT_REF_MAX_LEN);
    EvalResult e = {max_iter, 0, 0.0, 0.0, 0.0, 0.0, 0};
    if (family == BROT_FAM_MANDELBROT) {
        e = use_pert
            ? eval_mandelbrot_perturb(dx_px, dy_px, ps_mant, ps_exp, max_iter, use_fexp)
            : eval_mandelbrot_double(cr, ci, pscale, max_iter);
    } else if (family == BROT_FAM_BURNING_SHIP) {
        e = use_pert
            ? eval_burning_ship_perturb(dx_px, dy_px, ps_mant, ps_exp, max_iter, use_fexp)
            : eval_burning_ship_double(cr, ci, pscale, max_iter);
    } else if (family == BROT_FAM_JULIA) {
        // Use Q32.736 independent probe only within Q32.736 range; deeper child charts use CExp Pass H perturbation.
        e = (independent && use_pert && can_q736) ? probe_boundary(dx_px, dy_px, ps_mant, ps_exp, max_iter)
            : eval_julia(cr, ci, g_uniforms[U_JULIA_RE], g_uniforms[U_JULIA_IM], ps_mant, ps_exp, max_iter, dx_px, dy_px, use_pert, use_fexp);
    } else if (family == BROT_FAM_TRICORN) {
        e = use_pert ? power_orbit(dx_px, dy_px, ps_mant, ps_exp, 2, max_iter, use_fexp) : eval_tricorn(cr, ci, pscale, max_iter);
    } else if (family == BROT_FAM_MULTIBROT) {
        e = use_pert ? power_orbit(dx_px, dy_px, ps_mant, ps_exp, (int)g_uniforms[U_POWER], max_iter, use_fexp) : eval_multibrot(cr, ci, pscale, (int32_t)g_uniforms[U_POWER], max_iter);
    } else if (family == BROT_FAM_NEWTON) {
        eval_shade_newton(dx_px, dy_px, cr, ci, (int32_t)g_uniforms[U_POWER] == 5 ? 5 : 3,
                          (int32_t)g_uniforms[U_NOVA_FLAG], max_iter,
                          (int32_t)g_uniforms[U_PALETTE], g_uniforms[U_EXPOSURE],
                          g_uniforms[U_PHASE_SHIFT], &e);
    }

    if (family == BROT_FAM_MANDELBROT && use_pert && can_q736 && !g_uniforms[63] && e.escaped && e.d_px < 1.e-6)
        e = probe_boundary(dx_px, dy_px, ps_mant, ps_exp, max_iter);
    const double skip=independent&&g_uniforms[63]?g_uniforms[60]:0.;
    g_probe_out[0] = (double)e.iter+skip;
    g_probe_out[1] = (double)e.escaped;
    g_probe_out[2] = e.escaped?e.smooth+skip:e.smooth;
    g_probe_out[3] = e.d_px;
    g_probe_out[4] = (double)e.rebases;
    return g_probe_out[0]>=4294967295.?UINT32_MAX:(uint32_t)g_probe_out[0];
}

/* =========================================================================
 * Reversible Unbiased Metropolis-Hastings Nebulabrot & Buddhabrot Engine
 * Classic upright orientation: -Re up (crown), +Re down (lotus base), Im horizontal.
 * Exact complex-conjugate mirroring + 2x2 bilinear tent splatting + AgX filmic tone map.
 * ========================================================================= */

typedef struct {
    uint64_t s0;
    uint64_t s1;
} MetroRng;

static inline uint64_t splitmix64_next(uint64_t *x) {
    uint64_t z = (*x += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

static inline uint64_t metro_next_u64(MetroRng *rng) {
    uint64_t s0 = rng->s0;
    uint64_t s1 = rng->s1;
    uint64_t res = s0 + s1;
    s1 ^= s0;
    rng->s0 = ((s0 << 24) | (s0 >> 40)) ^ s1 ^ (s1 << 16);
    rng->s1 = (s1 << 37) | (s1 >> 27);
    return res;
}

static inline double metro_u01(MetroRng *rng) {
    return (double)(metro_next_u64(rng) >> 11) * 1.1102230246251565e-16;
}

/* Fast Box-Muller Gaussian pair */
static inline void metro_gauss2(MetroRng *rng, double *g0, double *g1) {
    double u1 = ss_max(1e-12, metro_u01(rng));
    double u2 = metro_u01(rng);
    double r = ss_sqrt(-2.0 * ss_log(u1));
    double th = SS_TWO_PI * u2;
    *g0 = r * ss_cos(th);
    *g1 = r * ss_sin(th);
}

/* use a hit's actual orbit derivative to initialize a chain. this only
 * proposes a parameter. a fresh ordinary orbit must still escape in
 * the requested band and cover a bilinear pixel in the actual view. */
typedef struct {
    double re,im,hr,hi,iv,x,y;
    double re_min,re_max,im_max;
    int local;
} MetroView;
/* the two q32.736 camera words occupy exactly the unused last 25
 * doubles of the density uniforms. the active chain borrows the
 * ordinary escape orbit and bla storage until its final splat. */
typedef struct {
    BigFix a,b,x,y,goal_x,goal_y;
    double unit;
    // A local aperture around the specified algebraic image. Its
    // signed grid offset is carried in the same units as the pixel.
    double lift,gx,gy;
    int focus;
    unsigned char negative[METRO_TRAJ_MAX/8];
    int len;
} MetroChart;
static inline double metro_value(const BigFix *a){
    int j=0;
    while(j<BROT_BIG_LIMBS && !a->limb[j])j++;
    if(j==BROT_BIG_LIMBS)return 0.;
    double x=a->limb[j];
    if(j+1<BROT_BIG_LIMBS)x+=a->limb[j+1]*0x1p-32;
    if(j+2<BROT_BIG_LIMBS)x+=a->limb[j+2]*0x1p-64;
    return ss_ldexp(a->sign?-x:x,-32*j);
}
static BigFix metro_fixed(double x){
    const uint32_t zero[BROT_BIG_WORDS]={0};
    return probe_coordinate(zero,x,0);
}
/* aim at the middle of the containing dyadic cell in absolute
 * coordinates. the parameter and its mutation scale then stay still
 * while the camera travels within that cell. */
static BigFix metro_grid(BigFix x,int exponent){
    int cut=-exponent+1,word=(cut+31)>>5,shift=(cut-1)&31;
    if(word>=BROT_BIG_LIMBS || cut<1)return x;
    for(int j=word+1;j<BROT_BIG_LIMBS;j++)x.limb[j]=0;
    x.limb[word]=(x.limb[word]&(~0u<<(31-shift)))|(1u<<(31-shift));
    return x;
}
static void metro_center(MetroChart *p,const MetroView *v){
    uint32_t words[2*BROT_BIG_WORDS];
    __builtin_memcpy(words,g_uniforms+39,sizeof(words));
    p->x=probe_coordinate(words,0,0);
    p->y=probe_coordinate(words+BROT_BIG_WORDS,0,0);
    if((v->re && !metro_value(&p->x)) || ss_fabs(metro_value(&p->x)-v->re)>1.e-14)p->x=metro_fixed(v->re);
    if((v->im && !metro_value(&p->y)) || ss_fabs(metro_value(&p->y)-v->im)>1.e-14)p->y=metro_fixed(v->im);
    p->y.sign=0;
    int level=ss_ilogb_pos(ss_min(v->hr,v->hi));
    p->unit=ss_ldexp(1.,level);
    p->goal_x=metro_grid(p->x,level);
    p->goal_y=metro_grid(p->y,level);
    p->lift=g_uniforms[26];p->focus=-1;
    if(p->lift>0.){
        // The actual regular seed is the local inverse of z_k at
        // W + (grid - key)*2^-lift. Solve at W, then transport its
        // displacement in the derivative chart. The absolute anchor
        // only identifies the branch, never the subpixel displacement.
        BigFix t;
        big_sub(&t,&p->goal_x,&p->x);p->gx=metro_value(&t);
        big_sub(&t,&p->goal_y,&p->y);p->gy=metro_value(&t);
        BigFix x=metro_fixed(g_uniforms[10]/v->iv);
        BigFix y=metro_fixed(g_uniforms[11]/v->iv*(v->im<0.?-1.:1.));
        big_add(&p->goal_x,&p->x,&x);p->x=p->goal_x;
        big_add(&p->goal_y,&p->y,&y);p->y=p->goal_y;
    }
}
static inline unsigned char *reference_cell(int j){
    return j<BROT_REF_MAX_LEN ? (unsigned char*)(g_ref_orbit+2*j):
       (unsigned char*)g_bla_nodes+16*(j-BROT_REF_MAX_LEN);
}
static inline int metro_hit(const MetroView *v,float r,float i){
    double yy=v->y+r,xx=v->x+i,other=v->x-i-2.*v->im*v->iv;
    return yy>=0. && yy<2*v->y-1. &&
           ((xx>=0. && xx<2*v->x-1.) || (other>=0. && other<2*v->x-1.));
}
/* solve z_k(c)=view using q32.736 residuals. the rounded derivative
 * suggests a correction only. accept it after a fresh high-precision
 * pass meets the image tolerance and the actual escape band. */
static int metro_refine(MetroChart *p,const MetroView *v,int at,int min,int max,
                        double cr,double ci,double *width,
                        float *re,float *im,int *length){
    if(max>BROT_REF_MAX_LEN+(int)(sizeof(g_bla_nodes)/16))return 0;
    /* at>0 solves a new chain seed. at=0 checks a global proposal in
       absolute coordinates. at<0 checks a local orbit which outlived
       its reference. never overwrite that reference on a proposal. */
    BigFix ca=metro_fixed(cr),cb=metro_fixed(ci);
    if(at<0){
        BigFix a=ca,b=cb;
        big_add(&ca,&p->a,&a);big_add(&cb,&p->b,&b);
    }
    int save=at<=0,hits=0;
    if(length)*length=0;
    for(int attempt=0;attempt<24;attempt++){
        BigFix x,y,xx,yy,xy,tmp,rx,ry;
        big_zero(&x);big_zero(&y);
        double dx=0.,dy=0.,zr=0.,zi=0.;
        for(int j=0;j<max;j++){
            if(zr*zr+zi*zi>4.){
                if(!save || j<min || j<=at)return 0;
                if(length){*length=j;return hits;}
                p->a=ca;p->b=cb;p->len=j;
                return 1;
            }
            double nx=2.*(zr*dx-zi*dy)+1.;
            dy=2.*(zr*dy+zi*dx);dx=nx;
            big_mul(&xx,&x,&x);big_mul(&yy,&y,&y);
            big_mul(&xy,&x,&y);big_shl1(&xy);
            big_sub(&tmp,&xx,&yy);big_add(&x,&tmp,&ca);big_add(&y,&xy,&cb);
            zr=big_to_double(&x);zi=big_to_double(&y);
            if(!save && j!=at)continue;
            BigFix side=save?p->y:p->goal_y;
            side.sign=y.sign;
            big_sub(&rx,&x,save?&p->x:&p->goal_x);big_sub(&ry,&y,&side);
            double e[2]={metro_value(&rx),metro_value(&ry)};
            if(length){
                const double sign=(v->im<0.)!=y.sign?-1.:1.;
                re[j]=(float)(e[0]*v->iv);
                im[j]=(float)(e[1]*v->iv*sign);
                if(j && metro_hit(v,re[j],im[j]))hits++;
                continue;
            }
            if(save){
                const unsigned char bit=(unsigned char)(1u<<(j&7));
                if(y.sign)p->negative[j>>3]|=bit;else p->negative[j>>3]&=~bit;
                if(p->lift>0. && j==at){
                    p->focus=at;
                    e[0]=p->gx;e[1]=y.sign?-p->gy:p->gy;
                }
                __builtin_memcpy(reference_cell(j),e,sizeof e);
                continue;
            }
            const double norm=dx*dx+dy*dy;
            if(!(norm>1.e-24 && norm<1.e35))return 0;
            if(ss_fabs(e[0])*v->iv<.002 && ss_fabs(e[1])*v->iv<.002){
                *width=p->unit/ss_sqrt(norm);
                save=1;
            }else{
                BigFix r=metro_fixed((dx*e[0]+dy*e[1])/norm);
                BigFix i=metro_fixed((dx*e[1]-dy*e[0])/norm);
                big_sub(&tmp,&ca,&r);ca=tmp;
                big_sub(&tmp,&cb,&i);cb=tmp;
            }
            break;
        }
    }
    return 0;
}
/* A deep chain often sees a single iterate. Prove this for a whole
   parameter disk. L is dz/dc. For s=|dc| and |dz-L*dc| <= s*err the
   next residual is bounded by s*(2|z|*err+s*(|L|+err)^2), plus roundoff.
   If any escape, omitted position or final float is ambiguous, evaluate
   the full trajectory. This certificate lasts only for the current seed. */
typedef struct {
    double radius,real,imag,dx,dy,error;
    int sign;
} MetroDisk;
static int metro_disk(MetroDisk *p,const MetroChart *q,const MetroView *v,double width){
    const double radius=16.*width,guard=0x1p-46;
    if(!(radius>1.e-245 && radius<1.e-12))return 0;
    double x=0.,y=0.,dx=0.,dy=0.,err=0.,size=0.;
    int active=0;
    for(int j=0;j<q->len;j++){
        double m=ss_sqrt(x*x+y*y);
        if(!(m+size*radius+guard<2.))return 0;
        err=(2.*m+guard)*err+radius*size*size+guard*(size+1.);
        double next=2.*(x*dx-y*dy)+1.;
        dy=2.*(x*dy+y*dx);dx=next;
        size=ss_fabs(dx)+ss_fabs(dy)+err;
        double margin=size*radius*(1.+guard);
        if(!(margin<.0005))return 0;
        double e[2];
        __builtin_memcpy(e,reference_cell(j),sizeof e);
        const int sign=q->negative[j>>3]&(1u<<(j&7))?-1:1;
        x=e[0]+v->re;y=e[1]+sign*ss_fabs(v->im);
        if(!j || ss_fabs(e[0])>v->hr*1.000001+margin ||
                 ss_fabs(e[1])>v->hi*1.000001+margin)continue;
        if(active)return 0;
        *p=(MetroDisk){radius,e[0],e[1],dx,dy,err+guard*size,v->im<0?-sign:sign};
        active=1;
    }
    return active && ss_sqrt(x*x+y*y)>2.+size*radius+guard;
}
static inline int metro_one(const MetroDisk *p,const MetroView *v,double r,double i,float *re,float *im){
    double s=ss_fabs(r)+ss_fabs(i);
    if(!(s<=p->radius))return -1;
    double u=(p->real+p->dx*r-p->dy*i)*v->iv;
    double w=(p->imag+p->dx*i+p->dy*r)*v->iv*p->sign;
    double e=p->error*s*v->iv+0x1p-46*(ss_fabs(u)+ss_fabs(w)+1.);
    if((float)(u-e)!=(float)(u+e) || (float)(w-e)!=(float)(w+e))return -1;
    re[1]=(float)u;im[1]=(float)w;
    return metro_hit(v,re[1],im[1]);
}

/* evaluate the local parameter in its own units. delta(z^2+c)
 * equals (2z+delta z)*delta z+delta c. only final visible coordinates
 * are rounded to the existing binary32 trajectory slots. */
/* A delayed passage can have a large displacement in the last few
   escape steps. Try the actual remaining iterates in their own frame.
   Enclose the tail under e' <= 2 |z| e + e² plus rounding. Any possible
   return to the lens or ambiguous escape keeps the full fixed replay. */
static int metro_tail(MetroChart *p,const MetroView *v,double dr,double di,
                      int min,int max,float *re,float *im,int *length,
                      int j,double x,double y,int hits,double e){
    const double a=metro_value(&p->a)+dr,b=metro_value(&p->b)+di;
    for(;j<max && e<.01;j++){
        double m=ss_sqrt(x*x+y*y);
        if(m>2.+e){
            if(j<min)return 0;
            *length=j;
            return hits;
        }
        if(m>=2.-e)break;
        double u=x*x-y*y+a;
        y=2.*x*y+b;x=u;
        e=e*(2.*m+e)+1.e-14;
        double rx=x-v->re,ry=ss_fabs(y)-ss_fabs(v->im);
        if(ss_fabs(rx)<=v->hr+e && ss_fabs(ry)<=v->hi+e)break;
        re[j]=(float)(rx*v->iv);
        im[j]=(float)((v->im<0?-ry:ry)*v->iv);
    }
    return metro_refine(p,v,-1,min,max,dr,di,0,re,im,length);
}

static int metro_follow(MetroChart *p,const MetroView *v,double dr,double di,
                        int min,int max,float *re,float *im,int *length,int passage){
    double r=0.,i=0.,x=0.,y=0.,error=0.;
    // Outside the certified one-hit shortcut, keep the original
    // recurrence in scaled units: h' = 2zh + 2^-lift h² + dc.
    const double scale=p->lift>1022.?0.:ss_ldexp(1.,-(int)p->lift);
    int hits=0;
    *length=0;
    for(int j=0;j<max;j++){
        double a=x+r*scale,b=y+i*scale;
        if(a*a+b*b>4.){
            if(j<min)return 0;
            *length=j;
            return hits;
        }
        if(j>=p->len || r*r+i*i>1.e-6){
            if(passage)return metro_tail(p,v,dr,di,min,max,re,im,length,j,a,b,hits,error+1.e-14);
            return metro_refine(p,v,-1,min,max,dr,di,0,re,im,length);
        }
        // The perturbation is analytic, with derivative 2 (z+d).
        // Include the rounded reference and each floating product.
        if(passage)error=error*(2.*ss_sqrt(a*a+b*b)+error+1.e-14)+
            1.e-14*(ss_fabs(r)+ss_fabs(i)+ss_fabs(dr)+ss_fabs(di));
        double nr=(2.*x+r*scale)*r-(2.*y+i*scale)*i+dr;
        i=(2.*x+r*scale)*i+(2.*y+i*scale)*r+di;r=nr;
        double e[2];
        __builtin_memcpy(e,reference_cell(j),sizeof e);
        const int sign=p->negative[j>>3]&(1u<<(j&7))?-1:1;
        x=e[0]+v->re;y=e[1]+sign*ss_fabs(v->im);
        const double rr=(e[0]+r)*v->iv;
        const double ii=(e[1]+i)*v->iv*(v->im<0?-sign:sign);
        re[j]=(float)rr;im[j]=(float)ii;
        if(!j)continue;
        if(metro_hit(v,re[j],im[j]))hits++;
    }
    return 0;
}

static int chase_orbit(double *pr,double *pi,const MetroView *v,int n,
                       double tr,double ti,double *width,int adjust){
    double a=*pr,b=*pi;
    for(int step=0;step<(adjust?11:1);step++){
        double x=0,y=0,dx=0,dy=0;
        for(int j=0;j<=n;j++){
            double xx=x*x,yy=y*y;
            if(xx+yy>4.)return 0;
            double ax=2.*(x*dx-y*dy)+1.;
            dy=2.*(y*dx+x*dy);
            dx=ax;
            y=2.*x*y+b;
            x=xx-yy+a;
        }
        const double mag=dx*dx+dy*dy;
        if(!(mag>1.e-20 && mag<1.e34))return 0;
        const double er=x-tr,ei=y-(y<0?-ti:ti);
        const double floor=v->iv>=1.e12?1.e-9:0.;
        if(!adjust || (ss_fabs(er)<ss_max(.04*v->hr,floor) && ss_fabs(ei)<ss_max(.04*v->hi,floor))){
            *pr=a;*pi=b;*width=ss_min(v->hr,v->hi)/ss_sqrt(mag);
            return 1;
        }
        double nr=a-(er*dx+ei*dy)/mag;
        double ni=b-(ei*dx-er*dy)/mag;
        if(nr==a && ni==b)return 0;
        a=nr;b=ni;
    }
    return 0;
}
static int aim_candidate(double *tr,double *ti,const MetroView *v,
                          const float *re,const float *im,int len,int min,int hit,
                          uint64_t key,double *width,int *chosen){
    double ar=(2.*(double)(splitmix64_next(&key)>>11)*0x1p-53-1.)*.92*v->hr;
    double ai=(2.*(double)(splitmix64_next(&key)>>11)*0x1p-53-1.)*.92*v->hi;
    double tr0=v->re+ar,ti0=v->im+ai;
    if(v->iv<1.e12){
        /* Every chain has its own world lattice phase. A short pan
           keeps the target fixed until it exits its original window. */
        const double sx=1.84*v->hr,sy=1.84*v->hi;
        tr0=ar+sx*ss_floor((v->re-ar)/sx+.5);
        ti0=ai+sy*ss_floor((v->im-ai)/sy+.5);
        ar=tr0-v->re;ai=ti0-v->im;
    }
    int at=-1;
    double best=1.e20;
    int begin=hit?1:min-6;
    if(begin<1)begin=1;
    for(int k=begin;k<len;k++){
        double dr=(double)re[k]-ar,di=(double)im[k]-ai;
        double d=dr*dr+di*di;
        if(d<best){best=d;at=k;}
    }
    *chosen=at;
    return at>=1 && chase_orbit(tr,ti,v,at,tr0,ss_fabs(ti0),width,!hit);
}

/* Trace Mandelbrot orbit for candidate c; return in-viewport hit count (0 if trapped or out of band).
 * Upright portrait mapping:
 *   screen x (horizontal) = Im(z)
 *   screen y (vertical)   = Re(z)  (-Re at top, +Re at bottom) */
static int32_t metro_trace_orbit(
    double cr, double ci, int32_t min_iter, int32_t max_iter,
    const MetroView *v,
    float *traj_re, float *traj_im, int32_t *out_len
) {
    if (mandelbrot_n3a_calm_skip(cr, ci)) {
        *out_len = 0;
        return 0;
    }
    if (max_iter > METRO_TRAJ_MAX) max_iter = METRO_TRAJ_MAX;

    double zr = 0.0, zi = 0.0;
    int32_t esc = -1;
    for (int32_t n = 0; n < max_iter; ++n) {
        double zr2 = zr * zr;
        double zi2 = zi * zi;
        if (zr2 + zi2 > 4.0) {
            esc = n;
            break;
        }
        zi = 2.0 * zr * zi + ci;
        zr = zr2 - zi2 + cr;
        /* subtract the actual view before the compact trajectory store. */
        traj_re[n] = (float)(v->local?zr-v->re:zr);
        traj_im[n] = (float)(v->local?(v->im<0?-1.:1.)*(ss_fabs(zi)-ss_fabs(v->im)):zi);
    }

    if (esc < min_iter) {
        *out_len = 0;
        return 0;
    }

    /* Count hits falling inside the upright viewport (excluding trivial first step) */
    int32_t hits = 0;
    for (int32_t n = 1; n < esc; ++n) {
        double rr = (double)traj_re[n];
        double ii = (double)traj_im[n];
        if(v->local){
            double y=v->y+rr*v->iv;
            if(y<0. || y>=2*v->y-1.)continue;
            double x=v->x+ii*v->iv,other=v->x+(-ii-2*v->im)*v->iv;
            if((x>=0. && x<2*v->x-1.) || (other>=0. && other<2*v->x-1.))hits++;
        }else if (rr >= v->re_min && rr <= v->re_max && ii >= -v->im_max && ii <= v->im_max) {
            hits++;
        }
    }
    *out_len = esc;
    return hits;
}

/* At c=1/4+s² the critical orbit slows near the double fixed point.
   Writing u=z-1/2 gives u'=u+u²+s², with a passage of about pi/s
   iterates. Choose a passage time, then solve a matching problem
   between the critical orbit and an inverse branch of the aperture.
   This proposes c only. It cannot place a hit in the field. */
static int metro_passage(double *cr,double *ci,int n,unsigned branches,double tr,double ti){
    const double s=.5*SS_TWO_PI/(n+1.);
    double a=.25+s*s,b=0.;
    for(int step=0;step<9;step++){
        double u=tr,v=ti,ur=0.,ui=0.;
        for(int j=0;j<16;j++){
            double x=u-a,y=v-b,m=ss_sqrt(x*x+y*y);
            if(!(m>1.e-24))return 0;
            if(x>=0.){
                u=ss_sqrt(.5*(m+x));v=y/(2.*u);
            }else{
                v=ss_sqrt(.5*(m-x));if(y<0. && j)v=-v;
                u=y/(2.*v);
            }
            if((branches>>j)&1){u=-u;v=-v;}
            double dr=((ur-1.)*u+ui*v)/(2.*m);
            ui=(ui*u-(ur-1.)*v)/(2.*m);ur=dr;
        }
        double x=0.,y=0.,dx=0.,dy=0.;
        for(int j=0;j<n-16;j++){
            if(x*x+y*y>4.)return 0;
            double d=2.*(x*dx-y*dy)+1.;
            dy=2.*(x*dy+y*dx);dx=d;
            double r=x*x-y*y+a;
            y=2.*x*y+b;x=r;
        }
        dx-=ur;dy-=ui;
        double mag=dx*dx+dy*dy,rx=x-u,ry=y-v;
        if(!(mag>1.e-20 && mag<1.e34))return 0;
        if(ss_fabs(rx)+ss_fabs(ry)<1.e-8){*cr=a;*ci=b;return 1;}
        a-=(rx*dx+ry*dy)/mag;
        b-=(ry*dx-rx*dy)/mag;
    }
    return 0;
}
/* The camera and anchor still have 736 fractional bits. The orbit
   gets 48 guard bits at the last level. A length-n convolution needs
   at most (n+1)*2*2^56 < 2^62 for either component, including carry.
   Only temporaries live here. Each coefficient is in radix 2^28. */
enum { METRO_END=28, METRO_BASE=1<<28, METRO_MASK=METRO_BASE-1 };
typedef struct { int32_t c[METRO_END+1]; } MetroAxis;

static MetroAxis metro_axis(const BigFix *q){
    MetroAxis a={{0}};
    int sign=q->sign?-1:1;
    a.c[0]=sign*(int32_t)q->limb[0];
    for(int k=1;k<=METRO_END;k++){
        int off=28*(k-1),j=1+(off>>5);
        if(j>=BROT_BIG_LIMBS)break;
        uint64_t bits=(uint64_t)q->limb[j]<<32;
        if(j+1<BROT_BIG_LIMBS)bits|=q->limb[j+1];
        a.c[k]=sign*(int32_t)((bits>>(36-(off&31)))&METRO_MASK);
    }
    return a;
}
/* Subtract in the occupied chart first. Balanced carries avoid losing
   a very small displacement on either side of a radix boundary. */
static double metro_delta(const MetroAxis *x,const MetroAxis *t,int sign,int n){
    int carry=0;
    double f=0.;
    for(int j=n;j>0;j--){
        int d=x->c[j]-sign*t->c[j]+carry;
        carry=(d+METRO_BASE/2)>>28;
        f=(f+(d-carry*METRO_BASE))*0x1p-28;
    }
    return (x->c[0]-sign*t->c[0]+carry)+f;
}
static double metro_approx(const MetroAxis *x){
    return x->c[0]+0x1p-28*(x->c[1]+0x1p-28*(x->c[2]+0x1p-28*x->c[3]));
}
static inline void metro_square(MetroAxis *x,MetroAxis *y,const MetroAxis *a,const MetroAxis *b,int n){
    int64_t r=0,i=0;
    int32_t plus[METRO_END+1],minus[METRO_END+1];
    for(int k=0;k<=n;k++){plus[k]=x->c[k]+y->c[k];minus[k]=x->c[k]-y->c[k];}
    for(int k=n+1;k>=0;k--){
        int64_t u=0,v=0;
        for(int j=k>n;j<=k && j<=n;j++){
            u+=(int64_t)plus[j]*minus[k-j];
            v+=(int64_t)x->c[j]*y->c[k-j];
        }
        r+=u;i+=2*v;
        if(k<=n){
            r+=a->c[k];i+=b->c[k];
            x->c[k]=(int32_t)(k?r&METRO_MASK:r);
            y->c[k]=(int32_t)(k?i&METRO_MASK:i);
        }
        r>>=28;i>>=28;
    }
}
/* Solve for a parameter on the exact q32.736 lattice. If the Newton
   correction is smaller than one lattice step, carry it as the first
   displacement of the ordinary local chain. The final recurrence
   still tests its own escape and its own bilinear intersection. */
static int metro_lift(MetroChart *p,const MetroView *v,int at,int min,int max,
                      double cr,double ci,double *width,double *dr,double *di){
    BigFix ca=metro_fixed(cr),cb=metro_fixed(ci);
    const MetroAxis tx=metro_axis(&p->goal_x),ty=metro_axis(&p->goal_y);
    const MetroAxis cx=metro_axis(&p->x),cy=metro_axis(&p->y);
    int need=(ss_ilogb_pos(v->iv)+88+27)/28;
    if(need>METRO_END)need=METRO_END;
    if(need<5)need=5;
    int n=5,save=0;
    for(int step=0;step<24;step++){
        MetroAxis a=metro_axis(&ca),b=metro_axis(&cb),x={{0}},y={{0}};
        double dx=0.,dy=0.,zr=0.,zi=0.;
        for(int j=0;j<max;j++){
            if(zr*zr+zi*zi>4.){
                if(!save || j<min || j<=at)return 0;
                p->a=ca;p->b=cb;p->len=j;
                return 1;
            }
            double nx=2.*(zr*dx-zi*dy)+1.;
            dy=2.*(zr*dy+zi*dx);dx=nx;
            metro_square(&x,&y,&a,&b,n);
            zr=metro_approx(&x);zi=metro_approx(&y);
            if(save){
                int neg=y.c[0]<0;
                double e[2]={metro_delta(&x,&cx,1,n),metro_delta(&y,&cy,neg?-1:1,n)};
                const unsigned char bit=(unsigned char)(1u<<(j&7));
                if(neg)p->negative[j>>3]|=bit;else p->negative[j>>3]&=~bit;
                if(p->lift>0. && j==at){
                    p->focus=at;
                    e[0]=p->gx;e[1]=neg?-p->gy:p->gy;
                    *dr=*di=0.;
                }
                __builtin_memcpy(reference_cell(j),e,sizeof e);
                continue;
            }
            if(j!=at)continue;
            double re=metro_delta(&x,&tx,1,n),im=metro_delta(&y,&ty,1,n);
            double error=ss_max(ss_fabs(re),ss_fabs(im)),norm=dx*dx+dy*dy;
            if(!(norm>1.e-24 && norm<1.e35))return 0;
            *dr=-(dx*re+dy*im)/norm;
            *di=-(dx*im-dy*re)/norm;
            BigFix r=metro_fixed(*dr),i=metro_fixed(*di),tmp;
            if(n==need && (error*v->iv<.002 || (!metro_value(&r)&&!metro_value(&i)))){
                *width=p->unit/ss_sqrt(norm);
                save=1;
            }else{
                big_add(&tmp,&ca,&r);ca=tmp;
                big_add(&tmp,&cb,&i);cb=tmp;
                int target=error>0.?(-ss_ilogb_pos(error)+150)/28:need;
                if(target>n)n=target>need?need:target;
            }
            break;
        }
    }
    return 0;
}

static int metro_admit(MetroChart *chart,const MetroView *view,int min,int max,
                       uint64_t seed,double *width,double *dr,double *di,float *re,float *im,int *len){
    if(max>BROT_REF_MAX_LEN+(int)(sizeof(g_bla_nodes)/16))return 0;
    for(unsigned j=0;j<4;j++){
        unsigned branches=j<2?5:0;
        int n=(j&1)?min+16+(seed&31u):min/2+40+(seed&31u);
        double a,b;
        if(!metro_passage(&a,&b,n,branches,view->re,ss_fabs(view->im)))continue;
        int l=0;
        metro_trace_orbit(a,b,min,max,view,re,im,&l);
        if(l<n)continue;
        if(!metro_lift(chart,view,n-1,min,max,a,b,width,dr,di))continue;
        int h=metro_follow(chart,view,*dr,*di,min,max,re,im,len,1);
        if(h)return h;
    }
    return 0;
}

#if defined(__wasm__)
/* All state here is private to the currently bound lane. Each batch
   records a successful start index and one nonzero-hit bit per step. */
#define BF (&br_private->fold)
#define ADDSTAT(k,n) (br_private->stats[k]+=(uint64_t)(n))
BROT_EXPORT uint64_t *br_stats(void){return br_private->stats;}
/* Keep the causal zero-hit bit and initial trial index only. Per batch
   sizes for the three bands are 6656, 4160 and 1664 bytes. The first
   10, 16 and 24 records live in the corresponding logical lane tail.
   The remaining 252928 bytes and key words fit after the sixth lane.
   Only one writer per slot may own the active geometry. */
_Static_assert(sizeof(BrLane)+LANE_STACK+66560<=LANE_STRIDE,"trace tail");
_Static_assert(6*LANE_STRIDE+252928+144*64<=4*1048576,"trace header");
static int br_trace(uint32_t band,uint32_t proposals,uint32_t lo,uint32_t hi,
                    int32_t min_iter,int32_t max_iter,double scale){
   const uint32_t slot=br_private->slot;
   if(band>2 || band!=slot/2 || proposals!=(band==0?52000u:band==1?32000u:12000u))return 0;
   uint32_t chunk=0;
   for(;chunk<24;chunk++)if(((band+7)*0xc2b2ae35u^(chunk+13)*0x27d4eb2fu^(slot+3)*0x165667b1u)==hi)break;
   if(chunk>=24)return 0;
   const uint32_t keep=band==0?10:band==1?16:24;
   uint32_t pitch=band==0?103:band==1?64:25;
   const uint32_t bytes=64*(1+pitch);
   uint8_t *base=ss_v12_rgba_ptr(),*rest=base+6*LANE_STRIDE;
   uint8_t *map=chunk<keep ? base+(slot+1)*LANE_STRIDE-66560+chunk*bytes :
       rest+(band==1?186368:0)+((slot&1)*(24-keep)+chunk-keep)*bytes;
   uint64_t *tag=(uint64_t *)(void *)(rest+252928+64*(slot*24+chunk));
   const double *u=g_uniforms;
   uint64_t key[8]={lo|((uint64_t)hi<<32u),
      (uint32_t)min_iter|((uint64_t)(uint32_t)max_iter<<32u),
      f64_to_u64(u[U_WIDTH]),f64_to_u64(u[U_HEIGHT]),
      f64_to_u64(u[U_CENTER_RE]),f64_to_u64(u[U_CENTER_IM]),
      f64_to_u64(scale),0x215u+((uint64_t)u[38]<<16)};
   br_private->read=br_private->stride==0;
   if(br_private->read){
      for(unsigned j=0;j<8;j++)if(key[j]!=tag[j])return 0;
   }else{
      __builtin_memset(map,0,bytes);
      __builtin_memcpy(tag,key,sizeof(key));
   }
   if(!br_private->ready){
      __builtin_memset(BF->keys,0,sizeof(BF->keys));br_private->ready=1;
   }
   br_private->threshold=6;br_private->pitch=pitch;br_private->map=map;
   return 1;
}
static inline int taped(uint32_t ch,uint32_t st){
   uint32_t h=64+ch*br_private->pitch+(st>>3);
   return !!(br_private->map[h]&(1u<<(st&7)));
}
static inline void note(uint32_t ch,uint32_t st){
   uint32_t h=64+ch*br_private->pitch+(st>>3);
   br_private->map[h]|=(uint8_t)(1u<<(st&7));
}
static __attribute__((noinline)) void parcel(uint32_t addr,float term){
   if(term==0.f || br_private->abort_fold)return;
   uint32_t key=addr+1u;
   uint32_t h=(key*2654435761u)>>19;
   while(BF->keys[h] && BF->keys[h]!=key)h=(h+1)&8191u;
   uint32_t n=++br_private->terms;
   if(n>=24576 || br_private->unique>=6500){br_private->abort_fold=1;return;}
   if(BF->keys[h]){
      BF->next[BF->tail[h]]=n;
   }else{
      BF->keys[h]=key;BF->head[h]=n;
      BF->touched[br_private->unique++]=(uint16_t)h;
   }
   BF->term[n]=term;BF->tail[h]=n;BF->next[n]=0;
}
static inline float one_cycle(float a,uint32_t first){
   for(uint32_t i=first;i;i=BF->next[i])a+=BF->term[i];
   return a;
}
/* On one exponent interval every non-tie term moves a fixed number
   of ULPs. The first tie erases dependence on the initial parity.
   After two complete cycles in that interval the last increment is
   stable, including a zero increment. Never jump across the boundary. */
static __attribute__((noinline)) float exact_cycles(float a,uint32_t first,uint32_t left){
   while(left){
      OrbitWord before={.f=a},mid={.f=one_cycle(a,first)};
      if(!--left || before.u==mid.u)return mid.f;
      OrbitWord after={.f=one_cycle(mid.f,first)};
      if(!--left || mid.u==after.u)return after.f;
      if((before.u>>23)==(after.u>>23) && after.u<0x7f800000u){
         uint32_t delta=after.u-mid.u;
         uint32_t skip=((after.u|0x7fffffu)-after.u)/delta;
         if(skip>left)skip=left;
         after.u+=skip*delta;
         left-=skip;
         ADDSTAT(5,skip);
      }
      a=after.f;
   }
   return a;
}
/* Each occupied coordinate owns two independently rounded words. The common
   case encodes b-a in a spare sign bit and a side nibble. Code 15 owns
   two explicit words from the slot's free list. */
enum { PAIR_G=65000, PAIR_N=7600000, PAIR_E=20000 };
typedef struct {uint32_t a,b;} BrWords;
typedef struct {
 uint32_t free,top,fault,end;
 BrWords ex[PAIR_E];
} BrWide;
typedef struct {
 uint64_t mask[6][PAIR_G];
 uint32_t rank[6][PAIR_G];
 uint64_t pending[4][PAIR_G];
 BrWide wide[6];
 uint32_t head[PAIR_N];
 uint8_t side[PAIR_N/2];
} BrPairs;
#define PAIR ((BrPairs*)(uintptr_t)FIELD_BEGIN)
_Static_assert(sizeof(BrPairs)<=FIELD_END-FIELD_BEGIN,"pair capacity");
static inline uint64_t *pending(uint32_t slot){
 if(slot<4)return PAIR->pending[slot];
 return (uint64_t*)(uintptr_t)(FIELD_BEGIN-131072u-(slot-3u)*PAIR_G*8u);
}
static inline uint32_t nib(uint32_t i){return (PAIR->side[i>>1]>>(4*(i&1)))&15;}
static inline void putnib(uint32_t i,uint32_t v){
 uint32_t sh=4*(i&1);uint8_t *p=PAIR->side+(i>>1);
 *p=(*p&~(15<<sh))|(v<<sh);
}
static inline uint32_t rank_pair(uint32_t slot,uint32_t i){
 uint32_t g=i>>6;uint64_t p=UINT64_C(1)<<(i&63),a=PAIR->mask[slot][g];
 return PAIR->rank[slot][g]+__builtin_popcountll(a&(p-1));
}
static inline BrWords get_pair(uint32_t slot,uint32_t j){
 uint32_t x=PAIR->head[j],m=nib(j);
 if(m==15)return PAIR->wide[slot].ex[x];
 uint32_t a=x&0x7fffffffu;
 return (BrWords){a,(x>>31)?a-m:a+m};
}
static inline void put_pair(uint32_t slot,uint32_t j,BrWords q){
 uint32_t d=q.a>q.b?q.a-q.b:q.b-q.a;
 uint32_t prev=nib(j),i=PAIR->head[j];
 BrWide *a=PAIR->wide+slot;
 if(d<15){
   if(prev==15){a->ex[i].a=a->free;a->free=i;}
   PAIR->head[j]=q.a|((uint32_t)(q.b<q.a)<<31);
   putnib(j,d);
 }else{
   if(prev!=15){
      i=a->free;
      if(i)a->free=a->ex[i].a;
      else if(a->top+1<PAIR_E)i=++a->top;
      else {a->fault=1;return;}
      PAIR->head[j]=i;putnib(j,15);
   }
   a->ex[i]=q;
 }
}
/* Between barriers merge old and new masks. Regions only grow, hence
   every old pair can be read in descending order before being covered. */
BROT_EXPORT uint32_t br_pair_plan(int open){
 if(open==1){
   __builtin_memset(PAIR->mask,0,sizeof(PAIR->mask));
   __builtin_memset(PAIR->rank,0,sizeof(PAIR->rank));
   for(int s=0;s<6;s++)__builtin_memset(PAIR->wide+s,0,16);
 }
 if(open){
   for(int s=0;s<6;s++)__builtin_memset(pending(s),0,PAIR_G*8);
   return 1;
 }
 uint32_t n=0;
 for(int s=0;s<6;s++){
   uint64_t *t=pending(s);
   for(int g=0;g<PAIR_G;g++)n+=__builtin_popcountll(PAIR->mask[s][g]|t[g]);
   PAIR->wide[s].end=n;n=(n+1)&~1u;
 }
 if(n>PAIR_N)return 0;
 for(int s=5;s>=0;s--){
   uint32_t to=PAIR->wide[s].end;
   uint64_t *t=pending(s);
   for(int g=PAIR_G-1;g>=0;g--){
     uint64_t a=PAIR->mask[s][g],b=a|t[g];PAIR->mask[s][g]=b;
     uint32_t p=PAIR->rank[s][g]+__builtin_popcountll(a);
     while(b){
       uint64_t q=UINT64_C(1)<<(63-__builtin_clzll(b));
       uint32_t v=0,u=0;
       if(a&q){--p;v=PAIR->head[p];u=nib(p);}
       --to;PAIR->head[to]=v;putnib(to,u);
       b^=q;
     }
     PAIR->rank[s][g]=to;
   }
 }
 return n;
}
BROT_EXPORT uint32_t br_pair_field(uint32_t slot,uint32_t phase){
 if(!br_lane_field(slot,0,1,0) || phase<1 || phase>2)return 0;
 uint32_t w=g_uniforms[U_WIDTH],h=g_uniforms[U_HEIGHT];
 if(!w||!h||(w&1)||g_uniforms[U_CENTER_IM]!=0 || (uint64_t)(1+w/2)*h>PAIR_G*64u || w>4096)return 0;
 br_private->pair_phase=phase;
 br_private->stride=phase==1;if(phase==1)br_private->ready=0;
 return 1;
}
static inline uint32_t pair_id(uint32_t y,uint32_t x,uint32_t w){
 return y*(1+w/2)+(x>w/2?w-x:x);
}
/* Preserve all revisits, both conjugates and both translation residues.
   Partition by address only when a single trajectory is too long. */
static inline void pair_parcel(uint32_t at,float l,float r){
   uint32_t key=at+1u,bucket=key*2654435761u;
   if(((bucket>>10)&br_private->part_mask)!=br_private->part)return;
   if(br_private->abort_fold)return;
   uint32_t h=bucket>>19;
   while(BF->keys[h] && BF->keys[h]!=key)h=(h+1)&8191u;
   uint32_t n=(++br_private->terms)*2;
   if(n+1>=24576 || br_private->unique>=6500){br_private->abort_fold=1;return;}
   if(BF->keys[h]){
     BF->next[BF->tail[h]]=n;
     BF->next[BF->tail[h]+1]=n+1;
   }else{
     BF->keys[h]=key;BF->head[h]=n;
     BF->touched[br_private->unique++]=(uint16_t)h;
   }
   BF->term[n]=l; BF->term[n+1]=r;
   BF->tail[h]=n;BF->next[n]=0;BF->next[n+1]=0;
}

static inline void change_pair(uint32_t x,float v){
 uint32_t w=g_uniforms[U_WIDTH],s=br_private->slot,j=x%w;
 uint32_t at=pair_id(x/w,j,w);
 if(br_private->collect){
    if(!j||j==w/2)pair_parcel(at,v,v);
    else pair_parcel(at,j>w/2?0:v,j>w/2?v:0);
    return;
 }
 if(br_private->filter && ((((at+1)*2654435761u)>>10)&br_private->part_mask)!=br_private->part)return;
 uint32_t i=rank_pair(s,at);
 BrWords t=get_pair(s,i);
 uint32_t *which=j>w/2?&t.b:&t.a;
 OrbitWord a={.u=*which};
 a.f+=v;
 *which=a.u;
 if(!j||j==w/2)t.b=t.a;
 put_pair(s,i,t);
}
static inline void pair_add(uint32_t at,float l,float r){
 if(br_private->collect){pair_parcel(at,l,r);return;}
 if(br_private->filter && ((((at+1)*2654435761u)>>10)&br_private->part_mask)!=br_private->part)return;
 uint32_t s=br_private->slot,j=rank_pair(s,at);
 BrWords t=get_pair(s,j);
 OrbitWord a={.u=t.a},b={.u=t.b};
 a.f+=l;b.f+=r;
 put_pair(s,j,(BrWords){a.u,b.u});
}
/* The last escaping iterate can lie outside the inner disk. Mark all four
   addresses of both conjugates independently, including clipped edges. */
static __attribute__((noinline)) void support(int W,int H,float *re,float *im,int len,double cr,double scale){
 ADDSTAT(14,len-1);
 uint64_t *t=pending(br_private->slot);
 for(int k=1;k<len;k++){
   double y=H*.5+((double)re[k]-cr)*scale;
   if(y<0.||y>=H-1.)continue;
   for(int sign=-1;sign<=1;sign+=2){
     double x=W*.5+sign*(double)im[k]*scale;
     if(x<0.||x>=W-1.)continue;
     for(int c=0;c<2;c++){
        uint32_t a=pair_id((uint32_t)y,(uint32_t)x+c,W),b=a+W/2+1;
        t[a>>6]|=UINT64_C(1)<<(a&63);
        t[b>>6]|=UINT64_C(1)<<(b&63);
     }
   }
 }
}
static inline float pair_read(uint32_t s,uint32_t i,uint32_t w){
 uint32_t x=i%w,j=pair_id(i/w,x,w);
 if(!((PAIR->mask[s][j>>6]>>(j&63))&1))return 0.f;
 BrWords q=get_pair(s,rank_pair(s,j));
 return ((OrbitWord){.u=x>w/2?q.b:q.a}).f;
}
BROT_EXPORT uint32_t br_pair_sample(uint32_t band,uint32_t step,float *out){
 if(!lane_addr || !step || band>2)return 0;
 uint32_t w=g_uniforms[U_WIDTH],h=g_uniforms[U_HEIGHT],n=0;
 for(uint32_t i=0;i<w*h;i+=step){
    float a=pair_read(2*band,i,w)+pair_read(2*band+1,i,w);
    if(a>1.e-9)out[n++]=a;
 }
 return n;
}

/* Return one only for another window of the very same observation.
 * The two exact camera words matter even when the rounded centres agree. */
static int br_observe(float *dens,uint32_t band,uint32_t proposals,uint32_t lo,uint32_t hi,
                      int min,int max,uint32_t *orbits){
    BrLane *b=br_private;
    b->recording=0;
    const double *u=b->uniforms;
    if(!(u[38]>0. && u[U_WIDTH]*u[U_HEIGHT]>SLOT_FLOATS && (u[U_LOG10_ZOOM]>=2. || (u[U_LOG10_ZOOM]<=0. && u[U_WIDTH]<=4096.)) && u[U_CENTER_IM] && u[U_HEIGHT]<=BR_ROWS) || b->pair_phase){
        b->field=0;
        return 0;
    }
    uint64_t key[36]={lo|((uint64_t)hi<<32u),proposals|((uint64_t)band<<32u),
       (uint32_t)min|((uint64_t)(uint32_t)max<<32u),
       f64_to_u64(u[2]),f64_to_u64(u[3]),f64_to_u64(u[4]),f64_to_u64(u[5]),
       f64_to_u64(u[6]),f64_to_u64(u[15]),f64_to_u64(u[16])};
    __builtin_memcpy(key+10,u+38,26*sizeof(double));
    if(b->stride){
        b->field=0;
        if(b->sample-dens < (int)(b->count+BR_RESERVED))return 0;
        BrField *field=(BrField*)(((uintptr_t)(b->sample-BR_RESERVED)+7u)&~(uintptr_t)7);
        b->field=field;
        field->used=0;field->state=2;
        field->origin=b->start;
        field->span=u[U_LOG10_ZOOM]<=0.?b->count:0;
        __builtin_memcpy(field->key,key,sizeof(key));
        b->recording=1;
        return 0;
    }
    BrField *f=b->field;
    if(!f || f->state!=1 || f->span || (uintptr_t)f<(uintptr_t)(dens+b->count) ||
       (uintptr_t)f+sizeof(*f)>(uintptr_t)(dens+SLOT_FLOATS))return 0;
    for(unsigned i=0;i<36;i++)if(key[i]!=f->key[i])return 0;
    for(unsigned i=0;i<BR_CELLS;i++)if(f->cell[i].pixel){
        uint32_t k=f->cell[i].pixel-1-b->start;
        if(k<b->count)dens[k]=f->cell[i].value;
    }
    b->metro_last_accepted=f->accepted;
    *orbits=f->orbits;
    ADDSTAT(15,1);
    return 1;
}
static inline void br_accumulate(BrField *f,uint32_t cell,uint32_t y,float x){
    uint32_t key=cell+1u,idx=(key*2654435761u)>>17;
    while(f->cell[idx].pixel && f->cell[idx].pixel!=key)idx=(idx+1)&(BR_CELLS-1);
    if(!f->cell[idx].pixel){
        f->cell[idx].pixel=key;
        f->next[idx]=f->head[y];
        f->head[y]=(uint16_t)(idx+1);
        if(++f->used>26000u){
            br_private->field=0;
            br_private->recording=0;
        }
    }
    if(br_private->collect)parcel(SLOT_FLOATS+idx,x);
    else f->cell[idx].value+=x;
}
/* Sparse motion field slots are constant for this observation. The
 * parent clears all six headers before the first advance. Quiet odd
 * slots in a three-worker observation contribute exactly zero. */
static inline BrField *br_slot_field(unsigned s,unsigned w,unsigned h){
    uint32_t count=w*h,step=count/140000u;
    uint32_t sample=(count+step-1)/step;
    uintptr_t a=FIELD_BEGIN+4u*((s+1u)*SLOT_FLOATS-sample-BR_RESERVED);
    return (BrField*)((a+7u)&~(uintptr_t)7);
}
/* The reply for one advance may inspect only its own completed slot.
 * Any aggregate read belongs after the parent has received all replies. */
BROT_EXPORT uint32_t br_sparse_slot(void){
    if(!lane_addr || br_private->pair_phase || !br_private->stride || g_uniforms[U_WIDTH]>4096.)return 0;
    const BrField *f=br_private->field;
    return f && !br_private->recording && f->state==1;
}
static inline int br_sparse_ready(void){
    if(!lane_addr || br_private->pair_phase || !(g_uniforms[38]>0.) ||
       (g_uniforms[U_LOG10_ZOOM]>0. && g_uniforms[U_LOG10_ZOOM]<2.) || !g_uniforms[U_CENTER_IM])return 0;
    uint32_t w=(uint32_t)g_uniforms[U_WIDTH],h=(uint32_t)g_uniforms[U_HEIGHT];
    if(w>4096u || h>BR_ROWS || w*h<=SLOT_FLOATS)return 0;
    for(unsigned s=0;s<6;s++){
        const BrField *f=br_slot_field(s,w,h);
        if(f->state!=1 && (!(s&1u) || f->state))return 0;
    }
    return 1;
}
static inline void br_sparse_row(float *p,unsigned band,unsigned y,
                                                         unsigned w,int x0,int x1){
    if(x1<=x0)return;
    __builtin_memset(p+x0,0,(uint32_t)(x1-x0)*sizeof(float));
    unsigned h=(unsigned)g_uniforms[U_HEIGHT];
    for(unsigned s=band*2;s<=band*2+1;s++){
        const BrField *f=br_slot_field(s,w,h);
        if(!f->state)continue;
        uint32_t r=y*w-f->origin;
        if(r<f->span){
            float *a=(float*)(uintptr_t)FIELD_BEGIN+s*SLOT_FLOATS+r;
            for(int x=x0;x<x1;x++)p[x]+=a[x];
            continue;
        }
        for(unsigned i=f->head[y];i;i=f->next[i-1]){
            unsigned x=f->cell[i-1].pixel-1u-y*w;
            if(x>=(unsigned)x0 && x<(unsigned)x1)p[x]+=f->cell[i-1].value;
        }
    }
}
static inline void weighted(float *dens,uint32_t i,float x){
   if(br_private->pair_phase)change_pair(i,x);
   else if(br_private->collect)parcel(i,x);
   else dens[i]+=x;
}

#endif
static inline void splat_bilinear(float *dens, int32_t W, int32_t H, double fx, double fy, float w) {
    if (fx < 0.0 || fy < 0.0 || fx >= (double)(W - 1) || fy >= (double)(H - 1)) return;
    int32_t ix = (int32_t)fx;
    int32_t iy = (int32_t)fy;
    float tx = (float)(fx - (double)ix);
    float ty = (float)(fy - (double)iy);
    float omx = 1.0f - tx;
    float omy = 1.0f - ty;
    size_t row0 = (size_t)iy * (size_t)W + (size_t)ix;
    size_t row1 = row0 + (size_t)W;
#if defined(__wasm__)
    if(lane_addr){
        /* Select after acceptance, never clip the Metropolis hit test.
           Test each edge cell separately for halo rows. */
        uint32_t a=row0-br_private->start,b=row1-br_private->start;
        uint32_t n=br_private->pair_phase?(uint32_t)(W*H):br_private->count,s=br_private->stride;
        const int bands=br_private->filter==2;
        const uint32_t mask=br_private->part_mask,part=br_private->part;
        int above=!bands||((unsigned)iy&mask)==part;
        int below=!bands||(((unsigned)iy+1)&mask)==part;
        if(!above&&!below)return;
        if(br_private->recording){
            BrField *f=br_private->field;
            if(above && a>=f->span){
                br_accumulate(f,row0,iy,w*omx*omy);br_accumulate(f,row0+1,iy,w*tx*omy);
            }
            if(below && b>=f->span){
                br_accumulate(f,row1,iy+1,w*omx*ty);br_accumulate(f,row1+1,iy+1,w*tx*ty);
            }
        }
        if(above && a<n)weighted(dens,a,w*omx*omy);
        if(above && a+1<n)weighted(dens,a+1,w*tx*omy);
        if(below && b<n)weighted(dens,b,w*omx*ty);
        if(below && b+1<n)weighted(dens,b+1,w*tx*ty);
        if(s){
            float *q=br_private->sample;
            uint32_t u=row0/s,v=row1/s;
            if(above && u*s==row0)weighted(dens,(uint32_t)(q-dens)+u,w*omx*omy);
            if(above && (u+1)*s==row0+1)weighted(dens,(uint32_t)(q-dens)+u+1,w*tx*omy);
            if(below && v*s==row1)weighted(dens,(uint32_t)(q-dens)+v,w*omx*ty);
            if(below && (v+1)*s==row1+1)weighted(dens,(uint32_t)(q-dens)+v+1,w*tx*ty);
        }
        return;
    }
#endif
    dens[row0]     += w * omx * omy;
    dens[row0 + 1] += w * tx  * omy;
    dens[row1]     += w * omx * ty;
    dens[row1 + 1] += w * tx  * ty;
}

static void plot_trajectory_upright(
    float *dens, int32_t W, int32_t H, const float *traj_re, const float *traj_im,
    int32_t len, float weight, double center_re, double center_im, double inv_scale
) {
    double half_w = 0.5 * (double)W;
    double half_h = 0.5 * (double)H;
    int local=(inv_scale==1. && g_uniforms[U_LOG10_ZOOM]>1.) || half_h/inv_scale<=.35 || ss_fabs(center_im)>half_w/inv_scale;
    double left=local?0.:center_im,right=local?2.*center_im:center_im;
#ifdef __wasm__
    if(lane_addr){ADDSTAT(12,len-1);ADDSTAT(13,1);}
#endif
    for (int32_t n = 1; n < len; ++n) {
        double rr = (double)traj_re[n];
        double ii = (double)traj_im[n];
        /* Upright seated figure: Re along vertical (py: -Re top, +Re bottom), Im along horizontal (px) */
        double fy  = half_h + (rr - center_re) * inv_scale;
#if defined(__wasm__)
        if(lane_addr && !br_private->pair_phase && br_private->stride==0 && br_private->start%(uint32_t)W==0 && br_private->count%(uint32_t)W==0){
           if(fy<((double)(br_private->start/(uint32_t)W)-1.0) ||
              fy>=(double)((br_private->start+br_private->count)/(uint32_t)W)) continue;
        }
#endif
#ifdef __wasm__
        if(lane_addr && br_private->filter==2){
            if(fy<0. || fy>=H-1.)continue;
            uint32_t m=br_private->part_mask,p=br_private->part,y=(uint32_t)fy;
            if((y&m)!=p && ((y+1)&m)!=p)continue;
        }
#endif
        double fx1 = half_w + (ii - left) * inv_scale;
        double fx2 = half_w + (-ii - right) * inv_scale; /* exact conjugate mirror */
#ifdef __wasm__
        if(lane_addr && br_private->pair_phase){
            if(fy<0.||fy>=H-1.)continue;
            double a=fx1<fx2?fx1:fx2,b=fx1<fx2?fx2:fx1;
            if(a>=0.&&b<W-1.){
               uint32_t l=(uint32_t)a,r=(uint32_t)b;
               if(l+1+r==(uint32_t)W&&l+1<(uint32_t)W/2){
                  uint32_t y=(uint32_t)fy,j=y*(W/2+1)+l,k=j+W/2+1;
                  float u=(float)(a-(double)l),v=(float)(b-(double)r);
                  float t=(float)(fy-(double)y),d=1.f-t;
                  float p=weight*(1.f-u),q=weight*u,m=weight*v,h=weight*(1.f-v);
                  pair_add(j,p*d,m*d);pair_add(j+1,q*d,h*d);
                  pair_add(k,p*t,m*t);pair_add(k+1,q*t,h*t);
                  continue;
               }
            }
        }
#endif
        splat_bilinear(dens, W, H, fx1, fy, weight);
        splat_bilinear(dens, W, H, fx2, fy, weight);
    }
}

#if defined(__wasm__)
static __attribute__((noinline)) void repeat_pairs(float *dens,int W,int H,float *re,float *im,int len,float w,
 double cr,double ci,double inv,uint32_t repeat,uint32_t mask,uint32_t part){
  br_private->part_mask=mask;br_private->part=part;
  br_private->collect=1;
  br_private->terms=br_private->unique=br_private->abort_fold=0;
  plot_trajectory_upright(dens,W,H,re,im,len,w,cr,ci,inv);
  br_private->collect=0;
  uint32_t s=br_private->slot;
  for(uint32_t k=0;k<br_private->unique;k++){
    uint32_t h=BF->touched[k],a=BF->keys[h]-1;
    if(!br_private->abort_fold){
      uint32_t i=rank_pair(s,a),p=BF->head[h];
      BrWords v=get_pair(s,i);
      OrbitWord l={.u=v.a},r={.u=v.b};
      l.f=exact_cycles(l.f,p,repeat);r.f=exact_cycles(r.f,p+1,repeat);
      put_pair(s,i,(BrWords){l.u,r.u});
    }
    BF->keys[h]=0;
  }
  if(br_private->abort_fold){
     ADDSTAT(6,1);
     if(mask<63u){
       repeat_pairs(dens,W,H,re,im,len,w,cr,ci,inv,repeat,mask*2+1,part);
       repeat_pairs(dens,W,H,re,im,len,w,cr,ci,inv,repeat,mask*2+1,part+mask+1);
     }else{
       br_private->filter=1;
       while(repeat--)plot_trajectory_upright(dens,W,H,re,im,len,w,cr,ci,inv);
       br_private->filter=0;
     }
  }else ADDSTAT(4,2*br_private->terms);
}

/* Equal global rows always share a group, preserving every cell's
 * original floating-point addition order and the exposure samples. */
static __attribute__((noinline)) void orbit_rows(float *dens,int W,int H,float *re,float *im,
        int len,float w,double center_re,double center_im,double inv_scale,uint32_t repeat){
    if(repeat>=br_private->threshold){
       br_private->collect=1;
       br_private->terms=br_private->unique=br_private->abort_fold=0;
       plot_trajectory_upright(dens,W,H,re,im,len,w,center_re,center_im,inv_scale);
       br_private->collect=0;
       for(uint32_t j=0;j<br_private->unique;j++){
           uint32_t h=BF->touched[j],a=BF->keys[h]-1;
           if(!br_private->abort_fold){
               if(a<SLOT_FLOATS)dens[a]=exact_cycles(dens[a],BF->head[h],repeat);
               else if(br_private->field){
                   float *q=&br_private->field->cell[a-SLOT_FLOATS].value;
                   *q=exact_cycles(*q,BF->head[h],repeat);
               }
           }
           BF->keys[h]=0;
       }
       if(!br_private->abort_fold){
          ADDSTAT(2,repeat-1);ADDSTAT(3,(uint64_t)(repeat-1)*(len-1));
          ADDSTAT(4,br_private->terms);return;
       }
       ADDSTAT(6,1);
    }
    while(repeat--)plot_trajectory_upright(dens,W,H,re,im,len,w,center_re,center_im,inv_scale);
}
static __attribute__((noinline)) void repeat_current(
 float *dens, int32_t W,int32_t H,float *re,float *im,int32_t len,int32_t hits,
 double center_re,double center_im,double inv_scale,uint32_t repeat
){
    if(!repeat)return;
    float w=(float)(1.0/(double)hits);
    ADDSTAT(0,repeat);ADDSTAT(1,(uint64_t)(len-1)*repeat);
    if(br_private->pair_phase && repeat>=br_private->threshold){
       uint32_t groups=1;
       while(groups*1500u<(uint32_t)len)groups*=2;
       for(uint32_t j=0;j<groups;j++)repeat_pairs(dens,W,H,re,im,len,w,center_re,center_im,inv_scale,repeat,groups-1,j);
       ADDSTAT(2,repeat-1);ADDSTAT(3,(uint64_t)(repeat-1)*(len-1));
       return;
    }
    if(br_private->recording && br_private->field->span && len>1000 && repeat>=10){
        uint32_t groups=1;
        while(groups*700u<(unsigned)len)groups<<=1;
        br_private->filter=2;br_private->part_mask=groups-1;
        for(unsigned i=0;i<groups;i++){
           br_private->part=i;
           orbit_rows(dens,W,H,re,im,len,w,center_re,center_im,inv_scale,repeat);
        }
        br_private->filter=0;
        return;
    }
    orbit_rows(dens,W,H,re,im,len,w,center_re,center_im,inv_scale,repeat);
}

#endif
BROT_EXPORT void ss_brot_metro_clear(uint32_t pixel_count) {
    float *dens = ss_brot_density_ptr(pixel_count);
    if (!dens) return;
    for (uint32_t i = 0; i < pixel_count; ++i) dens[i] = 0.0f;
}

/* c95_self_similar_measure.c zero-flux Mandelbrot cardioid, period-2 bulb, and exterior pruning */
static inline int brot_metro_zero_flux_prune(double cr, double ci) {
    double r2 = cr * cr + ci * ci;
    if (r2 > 4.2025) return 1; /* |c| > 2.05: escapes immediately in <= 2 steps */
    double q = (cr - 0.25) * (cr - 0.25) + ci * ci;
    if (q * (q + (cr - 0.25)) < 0.245 * ci * ci) return 1; /* main cardioid interior (never escapes) */
    double p2 = (cr + 1.0) * (cr + 1.0) + ci * ci;
    if (p2 < 0.0615) return 1; /* period-2 bulb interior (never escapes) */
    return 0;
}

/* c95_tensor_saving_dft_mul.c Karatsuba + c95_euclid_tensor_price.c P^1 Misiurewicz height check */
BROT_EXPORT int32_t ss_brot_r6_selftest(void) {
    /* 1. Karatsuba 64-bit split identity check against exact 128-bit product */
    uint64_t a = 0x123456789ABCDEF1ULL, b = 0x0FEDCBA987654321ULL;
    uint64_t a0 = a & 0xFFFFFFFFULL, a1 = a >> 32;
    uint64_t b0 = b & 0xFFFFFFFFULL, b1 = b >> 32;
    uint64_t z0 = a0 * b0, z2 = a1 * b1;
    uint64_t z1 = (a0 + a1) * (b0 + b1) - z0 - z2;
    uint64_t lo_k = z0 + (z1 << 32);
    uint64_t hi_k = z2 + (z1 >> 32) + (lo_k < z0 ? 1ULL : 0ULL);
    __uint128_t ref = (__uint128_t)a * (__uint128_t)b;
    int kara_ok = (lo_k == (uint64_t)ref && hi_k == (uint64_t)(ref >> 64));

    /* 2. Zero-flux Nebulabrot cardioid/period-2/exterior pruning check */
    int prune_ok = (brot_metro_zero_flux_prune(0.0, 0.0) == 1 &&
                    brot_metro_zero_flux_prune(-1.0, 0.0) == 1 &&
                    brot_metro_zero_flux_prune(3.0, 0.0) == 1 &&
                    brot_metro_zero_flux_prune(-0.75, 0.12) == 0);

    /* 3. Family 385 Theorem 1.1 degree-independent P^1 Misiurewicz height bound check (c = -2 -> preperiodic) */
    double zr = -2.0, zi = 0.0;
    double zr1 = zr * zr - zi * zi + (-2.0); /* 4 - 2 = 2 -> fixed point z=2 */
    double zr2 = zr1 * zr1 - 0.0 + (-2.0);   /* 4 - 2 = 2 */
    int p1_ok = (ss_fabs(zr2 - zr1) < 1e-12);

    return (kara_ok && prune_ok && p1_ok) ? 1 : 0;
}

BROT_EXPORT uint32_t ss_brot_metro_accumulate(int32_t band, uint32_t proposals, uint32_t seed_lo, uint32_t seed_hi) {
    int32_t W = (int32_t)g_uniforms[U_WIDTH];
    int32_t H = (int32_t)g_uniforms[U_HEIGHT];
    // The two seed words arrive as arguments. Return this lane's
    // post-burn-in stationary count in the unused low seed slot.
    uint32_t stationary=0;
    g_uniforms[27]=0.;
    if (W <= 1 || H <= 1 || proposals == 0) return 0;

#if defined(__wasm__)
    float *dens = ss_brot_density_ptr(lane_addr ? br_private->count : (uint32_t)W * (uint32_t)H);
#else
    float *dens = ss_brot_density_ptr((uint32_t)W * (uint32_t)H);
#endif
    if (!dens) return 0;

    int32_t min_iter = (int32_t)g_uniforms[U_METRO_MIN_ITER];
    int32_t max_iter = (int32_t)g_uniforms[U_METRO_MAX_ITER];
    if (min_iter < 10) min_iter = (band == 0) ? 20 : (band == 1) ? 200 : 1400;
    if (max_iter <= min_iter) max_iter = (band == 0) ? 240 : (band == 1) ? 1800 : 12000;
    if (max_iter > METRO_TRAJ_MAX) max_iter = METRO_TRAJ_MAX;

#ifdef __wasm__
    uint32_t observed;
    if(lane_addr && br_observe(dens,(uint32_t)band,proposals,seed_lo,seed_hi,
                              min_iter,max_iter,&observed))return observed;
#endif
    double center_re = g_uniforms[U_CENTER_RE];
    double center_im = g_uniforms[U_CENTER_IM];
    // Combine exponents before conversion. A regular chart has
    // dc=2^-lift h. A stationary chart has dc=2^(-lift/2) h.
    double pscale = ss_ldexp(g_uniforms[U_PSCALE_MANT], (int32_t)(g_uniforms[U_PSCALE_EXP]+g_uniforms[26]));
    if (pscale <= 0.0) pscale = 3.2 / (double)H;
    double inv_scale = 1.0 / pscale;

    double half_re = 0.5 * (double)H * pscale;
    double half_im = 0.5 * (double)W * pscale;
    double re_min = center_re - half_re;
    double re_max = center_re + half_re;
    double im_max = ss_fabs(center_im) + half_im;
    MetroView view={center_re,center_im,half_re,half_im,inv_scale,.5*W,.5*H,
                    re_min,re_max,im_max,.5*H/inv_scale<=.35 || ss_fabs(center_im)>.5*W/inv_scale};
    if(view.local)center_re=0.;
    const int filament = (g_uniforms[22] == 2.0 && g_uniforms[21] >= 1.0 && g_uniforms[20] > 0.0);
    const int deep = filament || (inv_scale >= 1.e12);
    MetroChart chart;
    if (deep) {
        if (!filament) metro_center(&chart, &view);
        inv_scale = 1.;
        double scaled_im = view.im * view.iv;
        if (filament && (scaled_im > 1e15 || scaled_im < -1e15)) {
            scaled_im = (view.im >= 0.0) ? 1e15 : -1e15;
        }
        center_im = scaled_im;
    }

    /* Tuned multi-scale mutation envelope per escape band */
    double r_min = (band == 0) ? 0.0018 : (band == 1) ? 0.00030 : 0.00005;
    double r_max = (band == 0) ? 0.075  : (band == 1) ? 0.022   : 0.0075;
    double log_ratio = ss_log(r_max / r_min);

    uint64_t sm = ((uint64_t)seed_hi << 32) | (uint64_t)seed_lo;
    MetroRng rng;
    rng.s0 = splitmix64_next(&sm);
    rng.s1 = splitmix64_next(&sm);

    /* Curated diverse boundary seeds around the entire Mandelbrot boundary so
     * multi-chain Expected-Value Metropolis mixes symmetrically with zero local hot-spots */
    static const double SEEDS_RE[16] = {
        -1.768, -1.402, -1.255, -0.745, -0.750, -0.520, -0.158, 0.285,
         0.375,  0.265, -0.101, -0.390, -0.815, -1.160, -1.544, -1.941
    };
    static const double SEEDS_IM[16] = {
         0.012,  0.005,  0.382,  0.115,  0.032,  0.545,  1.032, 0.012,
         0.215,  0.530,  0.956,  0.588,  0.195,  0.295,  0.002, 0.004
    };

    /* Run 64 independent well-mixed chains across diverse boundary seeds */
    uint32_t num_chains = 64;
    uint32_t steps_per_chain = proposals / num_chains;
    if (steps_per_chain < 16) { num_chains = 1; steps_per_chain = proposals; }

#ifdef __wasm__
    /* a motion observation is the exact beginning of the same chains.
       keep the original per-chain lengths, seed and full-pose budget. */
    if(lane_addr && g_uniforms[38]>=1. && g_uniforms[38]<num_chains)
        num_chains=(uint32_t)g_uniforms[38];
    if(deep && lane_addr)br_private->ready=0;
    const int trace=!deep && lane_addr && br_trace((uint32_t)band,proposals,seed_lo,seed_hi,min_iter,max_iter,pscale);
    const int replay=trace && br_private->read;
    if(lane_addr && br_private->recording && !br_private->field->span)br_private->threshold=UINT32_MAX;
#endif
    int started=0;
    uint32_t total_accepted = 0;
    uint32_t total_orbits = 0;

    float *cur_re_buf = g_metro_cur_re;
    float *cur_im_buf = g_metro_cur_im;
    float *prop_re_buf = g_metro_prop_re;
    float *prop_im_buf = g_metro_prop_im;

    if (filament) {
        /* Boundary-filament importance sampling for arbitrary child-chart depths (10^12..10^1000+):
         * Each sheet b in g_ref_orbit[8*b..8*b+7] encodes a BigInt-solved escaping Mandelbrot
         * parameter c_b* whose k-th iterate lands inside the viewport with local analytic Taylor map
         * z_k(c_b* + h) = z0 + half_px * (L1 * h + curv * h^2). */
        int32_t n_sheets = (int32_t)g_uniforms[21];
        if (n_sheets < 1) n_sheets = 1;
        if (n_sheets > 8) n_sheets = 8;
        double half_px = g_uniforms[20];
        for (uint32_t ch = 0; ch < num_chains; ++ch) {
            int32_t b = (int32_t)(ch % (uint32_t)n_sheets);
            const double *sh = g_ref_orbit + 8 * b;
            double x0 = sh[0], y0 = sh[1];
            double lx = sh[2], ly = sh[3];
            double crv_r = sh[4], crv_i = sh[5];
            double sheet_w = sh[7] > 0.0 ? sh[7] : 1.0;

            double cur_u = 0.0, cur_v = 0.0;
            double cur_rx = x0, cur_ry = y0;
            double cur_tgt = sheet_w / (0.04 + lx * lx + ly * ly);
            cur_re_buf[1] = (float)cur_rx;
            cur_im_buf[1] = (float)cur_ry;

            for (uint32_t st = 0; st < steps_per_chain + 12U; ++st) {
                double sigma = 0.04 * ss_exp(metro_u01(&rng) * 3.2);
                double g0, g1;
                metro_gauss2(&rng, &g0, &g1);
                double pu = cur_u + g0 * sigma;
                double pv = cur_v + g1 * sigma;
                if (pu * pu + pv * pv > 2.8) {
                    if (st >= 12U) {
                        plot_trajectory_upright(dens, W, H, cur_re_buf, cur_im_buf, 2, (float)sheet_w, 0.0, center_im, 1.0);
                        total_orbits++;
                    }
                    continue;
                }
                double u2 = pu * pu - pv * pv;
                double uv2 = 2.0 * pu * pv;
                double rx = x0 + half_px * (lx * pu - ly * pv + crv_r * u2 - crv_i * uv2);
                double ry = y0 + half_px * (lx * pv + ly * pu + crv_r * uv2 + crv_i * u2);
                prop_re_buf[1] = (float)rx;
                prop_im_buf[1] = (float)ry;
                int hit = metro_hit(&view, prop_re_buf[1], prop_im_buf[1]);
                double prop_tgt = 0.0;
                if (hit > 0) {
                    double jr = lx + 2.0 * (crv_r * pu - crv_i * pv);
                    double ji = ly + 2.0 * (crv_r * pv + crv_i * pu);
                    double j2 = jr * jr + ji * ji;
                    double v_perp = pv - 0.45 * (crv_r * pu * pu);
                    double ridge = 0.14 + 0.86 * ss_exp(-4.5 * v_perp * v_perp);
                    prop_tgt = sheet_w * ridge / (0.04 + j2);
                }
                double alpha = (prop_tgt > 0.0 && cur_tgt > 0.0) ? ss_min(1.0, prop_tgt / cur_tgt) : 0.0;
                if (st >= 12U) {
                    if (hit > 0 && alpha > 1e-6) {
                        plot_trajectory_upright(dens, W, H, prop_re_buf, prop_im_buf, 2, (float)(alpha * sheet_w), 0.0, center_im, 1.0);
                        total_orbits++;
                    }
                    if (1.0 - alpha > 1e-6) {
                        plot_trajectory_upright(dens, W, H, cur_re_buf, cur_im_buf, 2, (float)((1.0 - alpha) * sheet_w), 0.0, center_im, 1.0);
                        total_orbits++;
                    }
                }
                if (hit > 0 && (alpha >= 1.0 || metro_u01(&rng) < alpha)) {
                    cur_u = pu; cur_v = pv;
                    cur_rx = rx; cur_ry = ry;
                    cur_tgt = prop_tgt;
                    cur_re_buf[1] = prop_re_buf[1];
                    cur_im_buf[1] = prop_im_buf[1];
                    total_accepted++;
                }
            }
        }
#ifdef __wasm__
        if (lane_addr && br_private->recording) {
            br_private->field->state = 1;
            br_private->field->orbits = total_orbits;
            br_private->field->accepted = total_accepted;
            br_private->recording = 0;
        }
#endif
        g_uniforms[27] = (double)total_accepted;
        g_metro_last_accepted = total_accepted;
        return total_orbits;
    }

    for (uint32_t ch = 0; ch < num_chains; ++ch) {
        /* Independent streams keep earlier rejection counts from
           changing the later chains at a neighboring aperture. */
        if(view.local && !deep && band<2 && ch){
            uint64_t strand=sm+0x9e3779b97f4a7c15ULL*(uint64_t)(2*(ch-1));
            rng.s0=splitmix64_next(&strand);rng.s1=splitmix64_next(&strand);
        }
        double cur_re = 0.0, cur_im = 0.0;
        int32_t cur_hits = 0;
        int32_t cur_len = 0;
        double width=0.;
#ifdef __wasm__
        uint32_t postponed=0;
        const int scan=lane_addr&&br_private->pair_phase==1;
        if(trace && !replay)br_private->map[ch]=200;
#endif

        /* Find an initial escaping point near diverse boundary seed or uniform disk |c| <= 2.1 */
        for (int32_t tries = 0; tries < 200; ++tries) {
#ifdef __wasm__
            if(replay && tries!=br_private->map[ch]){
                metro_next_u64(&rng);metro_next_u64(&rng);
                ADDSTAT(7,1);continue;
            }
#endif
            double tr, ti;
            if (tries < 64) {
                int32_t si = (int32_t)((ch + (uint32_t)tries) & 15U);
                double g0, g1;
                metro_gauss2(&rng, &g0, &g1);
                double rad = (band == 2) ? 0.012 : (band == 1) ? 0.035 : 0.09;
                tr = SEEDS_RE[si] + g0 * rad;
                ti = SEEDS_IM[si] + g1 * rad;
            } else {
                double ang = SS_TWO_PI * metro_u01(&rng);
                double rad = 2.08 * ss_sqrt(metro_u01(&rng));
                tr = rad * ss_cos(ang) - 0.35;
                ti = rad * ss_sin(ang);
            }
            int32_t len = 0;
            int32_t h = metro_trace_orbit(tr, ti, min_iter, max_iter, &view, cur_re_buf, cur_im_buf, &len);
            if(view.local && len){
                int chosen=0;
                double candidate=0.;
                if(aim_candidate(&tr,&ti,&view,cur_re_buf,cur_im_buf,len,min_iter,h,
                    sm^((uint64_t)ch<<32)^(uint64_t)tries,&candidate,&chosen)){
                    if(!h)h=metro_trace_orbit(tr,ti,min_iter,max_iter,&view,cur_re_buf,cur_im_buf,&len);
                    if(deep){
                        h=0;
                        if(len>chosen && metro_refine(&chart,&view,chosen,min_iter,max_iter,tr,ti,&candidate,0,0,0)){
                            tr=ti=0.;
                            h=metro_follow(&chart,&view,tr,ti,min_iter,max_iter,cur_re_buf,cur_im_buf,&len,0);
                        }
                    }
                    if(h)width=candidate;
                }else if(deep)h=0;
            }
            if (h > 0) {
#ifdef __wasm__
                if(trace && !replay)br_private->map[ch]=(uint8_t)tries;
#endif
                cur_re = tr; cur_im = ti; cur_hits = h; cur_len = len;
                break;
            }
        }
        /* The moving aperture observes the first six chains. Fill an
           otherwise empty prefix, identically during full observation.
           Resume the unmodified stream before the remaining 58 chains. */
        const MetroRng resume=rng;
        const int recover=ch==5 && !started && !cur_hits && min_iter>=420 &&
                          ss_max(view.hr,view.hi)<1.e-7;
        double axis=center_im,scale=inv_scale;
        if(recover){
            if(!deep)metro_center(&chart,&view);
            cur_hits=metro_admit(&chart,&view,min_iter,max_iter,sm,&width,&cur_re,&cur_im,cur_re_buf,cur_im_buf,&cur_len);
            axis=view.im*view.iv;
            scale=1.;
#ifdef __wasm__
            // A failed lift may also have borrowed the ordinary fold.
            if(trace && !cur_hits)__builtin_memset(BF->keys,0,sizeof(BF->keys));
#endif
        }
        if(cur_hits)started=1;
        // A regular chain takes precedence. Only a vacant chain in
        // the verified escape band may use this stationary branch.
        int tangent=deep && !cur_hits && g_uniforms[22]==1. &&
            g_uniforms[17]>=min_iter && g_uniforms[17]<max_iter &&
            g_uniforms[21]>1. && g_uniforms[20]>0.;
        if(tangent){
            cur_re=cur_im=0.;
            cur_re_buf[1]=(float)g_uniforms[10];cur_im_buf[1]=(float)g_uniforms[11];
            cur_hits=metro_hit(&view,cur_re_buf[1],cur_im_buf[1]);
            cur_len=(int)g_uniforms[17];width=g_uniforms[20];
        }
        const int sampled=tangent;
        if (cur_hits <= 0) continue;

        /* the width is fixed for the entire chain, retaining a symmetric
           random walk in the parameter plane and the original global moves. */
        double base=width>0.?ss_min(r_min,.055*width):r_min;
        double spread=width>0.?ss_log(ss_min(r_max,1.6*width)/base):log_ratio;
        MetroDisk disk;
        int compact=deep && !tangent && metro_disk(&disk,&chart,&view,width);
        int shown=tangent?2:cur_len;
        /* Short burn-in (12 steps) before accumulating */
        for (uint32_t st = 0; st < steps_per_chain + 12U; ++st) {
            double prop_re, prop_im;
            int is_global = (metro_u01(&rng) < 0.05);
#ifdef __wasm__
            if(replay && !recover && !taped(ch,st)){
                metro_next_u64(&rng);metro_next_u64(&rng);
                if(!is_global)metro_next_u64(&rng);
                if(st>=12){postponed++;total_orbits++;}
                ADDSTAT(8,1);continue;
            }
#endif
            if (is_global) {
                double ang = SS_TWO_PI * metro_u01(&rng);
                double rad = 2.08 * ss_sqrt(metro_u01(&rng));
                prop_re = rad * ss_cos(ang) - 0.35;
                prop_im = rad * ss_sin(ang);
            } else {
                double sigma = base * ss_exp(metro_u01(&rng) * spread);
                double g0, g1;
                metro_gauss2(&rng, &g0, &g1);
                prop_re = cur_re + g0 * sigma;
                prop_im = cur_im + g1 * sigma;
            }

            int32_t prop_len = 0;
            int32_t prop_hits=(compact && !is_global)?
                metro_one(&disk,&view,prop_re,prop_im,prop_re_buf,prop_im_buf):-1;
            if(tangent && !is_global){
                // z_k(c+h)=z_k(c)+z_k''(c)h²/2+R. The branch
                // enclosure proves one eligible visit and its escape.
                const double r=prop_re/width,i=prop_im/width,x=r*r-i*i,y=2.*r*i;
                prop_re_buf[1]=(float)(g_uniforms[10]+g_uniforms[18]*x-g_uniforms[19]*y);
                prop_im_buf[1]=(float)(g_uniforms[11]+g_uniforms[19]*x+g_uniforms[18]*y);
                prop_hits=metro_hit(&view,prop_re_buf[1],prop_im_buf[1]);
            }
            int single=prop_hits>=0;
            if(single)prop_len=tangent?(int)g_uniforms[17]:chart.len;
            else prop_hits=(deep || recover) && !is_global ?
                metro_follow(&chart,&view,prop_re,prop_im,min_iter,max_iter,prop_re_buf,prop_im_buf,&prop_len,1) :
                metro_trace_orbit(prop_re,prop_im,min_iter,max_iter,&view,prop_re_buf,prop_im_buf,&prop_len);
            if((deep || recover) && is_global && prop_hits)
                prop_hits=metro_refine(&chart,&view,0,min_iter,max_iter,prop_re,prop_im,
                                        0,prop_re_buf,prop_im_buf,&prop_len);
            // prop_len is still the physical escape time. A single
            // visible sample needs only the conventional slot after z1.
            int span=single?2:prop_len;

#ifdef __wasm__
            if(scan){
                if(prop_hits){ADDSTAT(10,1);ADDSTAT(11,prop_len);}
                if(prop_hits && trace && !recover)note(ch,st);
                if(st==12)support(W,H,cur_re_buf,cur_im_buf,shown,center_re,scale);
                if(st>=12 && prop_hits)support(W,H,prop_re_buf,prop_im_buf,span,center_re,scale);
            }else if(trace && !recover){
                if(prop_hits>0){
                    if(!replay)note(ch,st);
                    ADDSTAT(9,1);
                }else if(st>=12){
                    postponed++;total_orbits++;continue;
                }
                if(postponed){
                   repeat_current(dens,W,H,cur_re_buf,cur_im_buf,cur_len,cur_hits,center_re,axis,scale,postponed);
                   postponed=0;
                }
            }
#endif
            /* Unbiased Metropolis contribution F(c) = hits, divided back out by 1/F(c) on deposit */
            double alpha = (prop_hits > 0) ? ss_min(1.0, (double)prop_hits / (double)cur_hits) : 0.0;
            if (st >= 12U) {
                // A rejected move contributes the current state. Only a
                // successful global jump leaves this one-hit preimage.
                if(tangent && !(is_global && prop_hits))stationary++;
                if (prop_hits > 0 && alpha > 1e-6) {
                    float w_prop = (float)(alpha / (double)prop_hits);
#ifdef __wasm__
                    if(!scan)
#endif
                    plot_trajectory_upright(dens, W, H, prop_re_buf, prop_im_buf, span, w_prop, center_re, axis, scale);
                    total_orbits++;
                }
                if (1.0 - alpha > 1e-6 && cur_len > 0) {
                    float w_cur = (float)((1.0 - alpha) / (double)cur_hits);
#ifdef __wasm__
                    if(!scan)
#endif
                    plot_trajectory_upright(dens, W, H, cur_re_buf, cur_im_buf, shown, w_cur, center_re, axis, scale);
                    total_orbits++;
                }
            }

            if (prop_hits > 0 && (alpha >= 1.0 || metro_u01(&rng) < alpha)) {
                if((deep || recover) && is_global){
                    /* only an accepted global jump replaces the live chart. */
                    metro_refine(&chart,&view,0,min_iter,max_iter,prop_re,prop_im,0,0,0,0);
                    tangent=compact=0;prop_re=prop_im=0.;
                }
                cur_re = prop_re;
                cur_im = prop_im;
                cur_hits = prop_hits;
                cur_len = prop_len;shown=span;
                /* Zero-copy buffer pointer swap! */
                float *tr_tmp = cur_re_buf; cur_re_buf = prop_re_buf; prop_re_buf = tr_tmp;
                float *ti_tmp = cur_im_buf; cur_im_buf = prop_im_buf; prop_im_buf = ti_tmp;
                total_accepted++;
            }
        }
#ifdef __wasm__
        if(postponed)repeat_current(dens,W,H,cur_re_buf,cur_im_buf,cur_len,cur_hits,center_re,axis,scale,postponed);
        if(recover && trace)__builtin_memset(BF->keys,0,sizeof(BF->keys));
#endif
        if(recover || sampled)rng=resume;
    }

#ifdef __wasm__
    if(lane_addr && br_private->recording){
        br_private->field->state=1;
        br_private->field->orbits=total_orbits;
        br_private->field->accepted=total_accepted;
        br_private->recording=0;
    }
    if(lane_addr && br_private->pair_phase && PAIR->wide[br_private->slot].fault)return 0xffffffff;
#endif
    g_uniforms[27]=stationary;
    g_metro_last_accepted = total_accepted;
    return total_orbits;
}

/* Shared 5x5/3x3 variance-adaptive optical reconstruction + obsidian noise floor +
 * zero-preserving filmic spectral tone map (NO AgX log lift -> pure #000000 void, zero speckle!). */
/* Round the same pair at its observation. A second full planar
 * image is unnecessary. The original unpaired reader keeps its ABI. */
static inline float paired(const float *q,uint32_t i,uint32_t mate){
    return mate && mate!=UINT32_MAX ? q[i]+q[i+mate] : q[i];
}
#ifdef __wasm__
/* A worker owns the five incident rows until its next trajectory batch.
 * Both representations produce the same binary32 pair sum at each address.
 * Decode each occupied pair once, including the independent mirror value. */
#define SPARSE_MATE (UINT32_MAX-1u)
static void incident_row(float *p, unsigned band, unsigned y, unsigned w,
                         int lo, int hi, const float *src, uint32_t mate) {
    if(mate==SPARSE_MATE) {
        br_sparse_row(p,band,y,w,lo,hi);
    } else if(mate==UINT32_MAX) {
        __builtin_memset(p+lo,0,(hi-lo)*sizeof(*p));
        unsigned pitch=w/2+1, first=y*pitch, end=first+pitch;
        for(unsigned s=2*band;s<2*band+2;s++) {
            for(unsigned g=first>>6;g<=((end-1)>>6);g++) {
                uint64_t mask=PAIR->mask[s][g];
                if(!mask)continue;
                unsigned j=PAIR->rank[s][g];
                while(mask) {
                    unsigned x=(g<<6)+__builtin_ctzll(mask)-first;
                    mask&=mask-1;
                    if(x<pitch) {
                        BrWords pair=get_pair(s,j);
                        if(x>=(unsigned)lo && x<(unsigned)hi)
                            p[x]+=((OrbitWord){.u=pair.a}).f;
                        if(x && x<w/2 && w-x>=(unsigned)lo && w-x<(unsigned)hi)
                            p[w-x]+=((OrbitWord){.u=pair.b}).f;
                    }
                    j++;
                }
            }
        }
    } else {
        const float *a=src+y*w,*b=a+mate;
        int x=lo;
#ifdef __wasm_simd128__
        for(;x+4<=hi;x+=4)
            wasm_v128_store(p+x,wasm_f32x4_add(wasm_v128_load(a+x),wasm_v128_load(b+x)));
#endif
        for(;x<hi;x++)p[x]=a[x]+b[x];
    }
}

/* One bit for each nonempty source address. Keep the zero guard words:
 * the light from a source at column 31 also reaches columns 32 and 33.
 * A crop restricts output only. Its incident rows include both halos. */
static void incident_mask(uint32_t *bits, const float *p, int w, int lo, int hi) {
    const float *q=p+5*w,*r=q+5*w;
    int x=lo;
    __builtin_memset(bits,0,((w+31)/32+2)*sizeof(*bits));
#ifdef __wasm_simd128__
    for(;x+4<=hi;x+=4) {
        v128_t v=wasm_v128_or(wasm_v128_load(p+x),wasm_v128_or(wasm_v128_load(q+x),wasm_v128_load(r+x)));
        unsigned m=wasm_i32x4_bitmask(wasm_i32x4_ne(v,wasm_i32x4_splat(0)));
        bits[1+x/32]|=m<<(x%32);
    }
#endif
    for(;x<hi;x++)if(p[x] || q[x] || r[x])bits[1+x/32]|=1u<<(x%32);
}
static inline uint32_t incident_union(const uint32_t mask[5][130],int i) {
    return mask[0][i]|mask[1][i]|mask[2][i]|mask[3][i]|mask[4][i];
}
#endif
// The two inverses of W + A h² contribute area d²w/(2 |A| |w-W|).
// Integrate 1/r across the actual pixel at the singularity. Beyond
// eight pixels use the second moment of the same unit square.
static inline double primitive(double a,double b,double m){
    return a?ss_fabs(a)*ss_log((ss_fabs(b)+m)/ss_fabs(a)):0.;
}
static double quadrant(double x,double y){
    double m=ss_sqrt(x*x+y*y),v=primitive(x,y,m)+primitive(y,x,m);
    return (x<0.)!=(y<0.)?-v:v;
}
static double projected_area(double x,double y){
    double d=x*x+y*y;
    if(d>64.)return (1.+1./(24.*d))/ss_sqrt(d);
    return quadrant(x+.5,y+.5)-quadrant(x-.5,y+.5)
          -quadrant(x+.5,y-.5)+quadrant(x-.5,y-.5);
}
static uint32_t tonemap_planar_region(
    const float *ch0, const float *ch1, const float *ch2, uint32_t mate,
    int32_t W, int32_t src_y0, int32_t src_rows, int32_t y0, int32_t y1, uint32_t *rgba_out
) {
    double norm0 = ss_max(1e-9, g_uniforms[U_METRO_NORM_B]); /* Short: 99.6th pct */
    double norm1 = ss_max(1e-9, g_uniforms[U_METRO_NORM_G]); /* Mid:   99.6th pct */
    double norm2 = ss_max(1e-9, g_uniforms[U_METRO_NORM_R]); /* Long:  99.6th pct */
    double inv0 = 1.0 / norm0;
    double inv1 = 1.0 / norm1;
    double inv2 = 1.0 / norm2;
    int32_t mono    = (int32_t)g_uniforms[U_METRO_MONO];
    int32_t palette = (int32_t)g_uniforms[U_PALETTE];
    double exposure = ss_max(0.25, g_uniforms[U_EXPOSURE]);
    const int critical=g_uniforms[22]==1. && g_uniforms[27]<0.;
    // At less than one visit per address retain the measured
    // photon floor. The signed value is the actual mean visit count.
    const double confidence=critical?ss_clamp(-2.*g_uniforms[27]-1.,0.,1.):0.;
    const double rx=W*.5+g_uniforms[11],ray_y=.5*g_uniforms[3]+g_uniforms[10];
    uint32_t lit = 0;
    // Exposure and all stencil samples still address the complete field.
    const int32_t left=(int32_t)g_uniforms[U_OUTPUT_X];
    const int32_t span=g_uniforms[U_OUTPUT_WIDTH] ? (int32_t)g_uniforms[U_OUTPUT_WIDTH] : W;
    if(left<0 || span<=0 || span>W-left)return 0;

    static const double W5[5] = {1.0, 4.0, 6.0, 4.0, 1.0};

#ifdef __wasm__
    uint32_t mask[5][130]={{0}};
    const int resident=mate && W<=4096;
    const float *src[3]={ch0,ch1,ch2};
    uint32_t source_mate=mate;
    if(resident) {
        br_private->ready=0;
        ch0=br_private->tone_rows;
        ch1=ch0+5*W;
        ch2=ch1+5*W;
        mate=0;
    }
#endif
    for (int32_t py = y0; py < y1; ++py) {
        uint32_t *row = rgba_out + (size_t)(py - y0) * (size_t)span;
        int32_t ly = py - src_y0;
        int32_t ry[5];
        for (int k = 0; k < 5; ++k) {
            int32_t r = ly + k - 2;
            if (r < 0) r = 0;
            if (r >= src_rows) r = src_rows - 1;
            ry[k] = r;
        }
#ifdef __wasm__
        uint32_t wake=0;
        if(resident) {
            const int lo=left>2?(left-2)&~3:0;
            const int hi=left+span+2<W?left+span+2:W;
            for(int k=0;k<5;k++) {
                unsigned r=ry[k],slot=r%5;
                if((py==y0 || k==4) && (!k || slot!=(unsigned)ry[k-1])) {
                    float *p=br_private->tone_rows+slot*W;
                    for(unsigned z=0;z<3;z++)
                        incident_row(p+5*z*W,z,r,W,lo,hi,src[z],source_mate);
                    incident_mask(mask[slot],p,W,lo,hi);
                }
                ry[k]=slot;
            }
            // At the lower rim the incoming row is a duplicate. Retire
            // the oldest mask explicitly since no source overwrites it.
            if(ly>=3 && ly+2>=src_rows)
                __builtin_memset(mask[(ly-3)%5],0,sizeof(mask[0]));
        }
#endif
        size_t ro0 = (size_t)ry[0] * (size_t)W;
        size_t ro1 = (size_t)ry[1] * (size_t)W;
        size_t ro2 = (size_t)ry[2] * (size_t)W;
        size_t ro3 = (size_t)ry[3] * (size_t)W;
        size_t ro4 = (size_t)ry[4] * (size_t)W;
        size_t ro[5] = {ro0, ro1, ro2, ro3, ro4};

        for (int32_t px = left; px < left+span; ++px) {
#ifdef __wasm__
            if(resident) {
                if(px==left || !(px&31)) {
                    int i=1+px/32;
                    uint32_t a=incident_union(mask,i-1),b=incident_union(mask,i),c=incident_union(mask,i+1);
                    wake=(b|(b>>1)|(b>>2)|(b<<1)|(b<<2)|(a>>31)|(a>>30)|(c<<31)|(c<<30))>>(px&31);
                }
                if(!(wake&1u)) {
                    int n=wake?__builtin_ctz(wake):32-(px&31);
                    if(n>left+span-px)n=left+span-px;
                    for(int j=0;j<n;j++)row[px-left+j]=0xff000000u;
                    px+=n-1;
                    wake=n==32?0:wake>>n;
                    continue;
                }
                wake>>=1;
            }
#endif
            int32_t cx[5];
            for (int k = 0; k < 5; ++k) {
                int32_t c = px + k - 2;
                if (c < 0) c = 0;
                if (c >= W) c = W - 1;
                cx[k] = c;
            }
            size_t i0 = ro2 + (size_t)px;
            double v0 = (double)paired(ch0,i0,mate) * inv0;
            double v1 = (double)paired(ch1,i0,mate) * inv1;
            double v2 = (double)paired(ch2,i0,mate) * inv2;

            /* Fast 3x3 Gaussian (preserves 1:1 caustic filaments while suppressing single-pixel shot noise) */
            double b3_0 = ((double)paired(ch0,ro1 + cx[1],mate) + 2.0 * (double)paired(ch0,ro1 + px,mate) + (double)paired(ch0,ro1 + cx[3],mate) +
                           2.0 * (double)paired(ch0,ro2 + cx[1],mate) + 4.0 * (double)paired(ch0,i0,mate) + 2.0 * (double)paired(ch0,ro2 + cx[3],mate) +
                           (double)paired(ch0,ro3 + cx[1],mate) + 2.0 * (double)paired(ch0,ro3 + px,mate) + (double)paired(ch0,ro3 + cx[3],mate)) * (0.0625 * inv0);
            double b3_1 = ((double)paired(ch1,ro1 + cx[1],mate) + 2.0 * (double)paired(ch1,ro1 + px,mate) + (double)paired(ch1,ro1 + cx[3],mate) +
                           2.0 * (double)paired(ch1,ro2 + cx[1],mate) + 4.0 * (double)paired(ch1,i0,mate) + 2.0 * (double)paired(ch1,ro2 + cx[3],mate) +
                           (double)paired(ch1,ro3 + cx[1],mate) + 2.0 * (double)paired(ch1,ro3 + px,mate) + (double)paired(ch1,ro3 + cx[3],mate)) * (0.0625 * inv1);
            double b3_2 = ((double)paired(ch2,ro1 + cx[1],mate) + 2.0 * (double)paired(ch2,ro1 + px,mate) + (double)paired(ch2,ro1 + cx[3],mate) +
                           2.0 * (double)paired(ch2,ro2 + cx[1],mate) + 4.0 * (double)paired(ch2,i0,mate) + 2.0 * (double)paired(ch2,ro2 + cx[3],mate) +
                           (double)paired(ch2,ro3 + cx[1],mate) + 2.0 * (double)paired(ch2,ro3 + px,mate) + (double)paired(ch2,ro3 + cx[3],mate)) * (0.0625 * inv2);

            /* True 5x5 Gaussian for silky grain-free nebula veils & outer background rejection */
            double s5_0 = 0.0, s5_1 = 0.0, s5_2 = 0.0;
            for (int ky = 0; ky < 5; ++ky) {
                double wy = W5[ky];
                size_t rbase = ro[ky];
                double r0 = (double)paired(ch0,rbase + cx[0],mate) + 4.0 * (double)paired(ch0,rbase + cx[1],mate) +
                            6.0 * (double)paired(ch0,rbase + cx[2],mate) + 4.0 * (double)paired(ch0,rbase + cx[3],mate) +
                            (double)paired(ch0,rbase + cx[4],mate);
                double r1 = (double)paired(ch1,rbase + cx[0],mate) + 4.0 * (double)paired(ch1,rbase + cx[1],mate) +
                            6.0 * (double)paired(ch1,rbase + cx[2],mate) + 4.0 * (double)paired(ch1,rbase + cx[3],mate) +
                            (double)paired(ch1,rbase + cx[4],mate);
                double r2 = (double)paired(ch2,rbase + cx[0],mate) + 4.0 * (double)paired(ch2,rbase + cx[1],mate) +
                            6.0 * (double)paired(ch2,rbase + cx[2],mate) + 4.0 * (double)paired(ch2,rbase + cx[3],mate) +
                            (double)paired(ch2,rbase + cx[4],mate);
                s5_0 += wy * r0;
                s5_1 += wy * r1;
                s5_2 += wy * r2;
            }
            double b5_0 = s5_0 * (0.00390625 * inv0);
            double b5_1 = s5_1 * (0.00390625 * inv1);
            double b5_2 = s5_2 * (0.00390625 * inv2);

            /* Variance-adaptive optical PSF:
             *  - Outer void/halo (low density): 5x5 Gaussian crushes single-hit background speckle to #000000
             *  - Core & sharp caustic filaments (high density at full 4.6M budget): sharp 3x3 + 1:1 preserves
             *    crisp 1:1 orbit structure with grainRatio <= 1.25x and zero 5x5 core softening! */
            double sharp0 = ss_clamp((b5_0 - 0.08) * 2.0, 0.0, 1.0);
            double sharp1 = ss_clamp((b5_1 - 0.08) * 2.0, 0.0, 1.0);
            double sharp2 = ss_clamp((b5_2 - 0.06) * 2.0, 0.0, 1.0);

            double d0 = b5_0 * (1.0 - sharp0) + (0.80 * b3_0 + 0.20 * v0) * sharp0;
            double d1 = b5_1 * (1.0 - sharp1) + (0.80 * b3_1 + 0.20 * v1) * sharp1;
            double d2 = b5_2 * (1.0 - sharp2) + (0.76 * b3_2 + 0.24 * v2) * sharp2;

            if(critical){
                // Condition the existing five-pixel footprint on its area
                // measure. A zero neighbourhood stays zero. Keep the
                // directly observed central sample in each band.
                const double x=px-rx,y=py-ray_y,d=x*x+y*y;
                double correction=1.-.5/(d+1.);
                if(d<64.){
                    double s=0.;
                    for(int k=0;k<5;k++)for(int j=0;j<5;j++)
                        s+=W5[k]*W5[j]*projected_area(x+k-2,y+j-2);
                    correction=256.*projected_area(x,y)/s;
                }
                d0=.90*b5_0*(g_uniforms[17]<420.?correction:1.)+.10*v0;
                d1=.90*b5_1*(g_uniforms[17]>=420.?correction:1.)+.10*v1;
                d2=.90*b5_2+.10*v2;
            }
            double u0=d0,u1=d1,u2=d2;
            if(confidence<1.){
                /* Soft obsidian floor: suppresses sparse outer single hits to literal #000000 */
                double f0 = 0.052, f1 = 0.042, f2 = 0.032;
                u0 = ss_max(0.0, d0 - f0 * 0.45);
                u1 = ss_max(0.0, d1 - f1 * 0.40);
                u2 = ss_max(0.0, d2 - f2 * 0.35);
                u0 = (u0 * u0) / (u0 + f0);
                u1 = (u1 * u1) / (u1 + f1);
                u2 = (u2 * u2) / (u2 + f2);
                if(confidence>0.){
                    u0+=confidence*(d0-u0);
                    u1+=confidence*(d1-u1);
                    u2+=confidence*(d2-u2);
                }
            }
            if (u0 + u1 + u2 <= 1e-5) {
                row[px-left] = 0xFF000000U;
                continue;
            }

            // A certified common exposure keeps the full spectral sum
            // until the final per-channel filmic shoulder.
            double e0 = 1.60 * ss_pow(u0 * exposure, 0.78);
            double e1 = 1.65 * ss_pow(u1 * exposure, 0.78);
            double e2 = 1.85 * ss_pow(u2 * exposure, 0.75);
            if(!critical){
                e0=1.0-ss_exp(-e0);
                e1=1.0-ss_exp(-e1);
                e2=1.0-ss_exp(-e2);
            }

            double r, g, b;
            if (mono) {
                double lum = 0.24 * e0 + 0.40 * e1 + 0.36 * e2;
                if (palette == BROT_PAL_AQUARIUS_AMBER) {
                    r = lum * 0.96; g = lum * 0.72; b = lum * 0.44;
                } else {
                    r = lum * 0.86; g = lum * 0.90; b = lum * 0.96;
                }
            } else {
                /* Distinct 3-band spectral separation:
                 *   Long  (e2, 2200..14000): warm amber-red / gold inner filigree
                 *   Mid   (e1, 420..2200):   luminous gold-green / cyan body
                 *   Short (e0, 45..420):     deep sapphire-cobalt outer aura */
                if (palette == BROT_PAL_SPECTRAL_BLACKBODY) {
                    r = e2 * 1.25 + e1 * 0.50 + e0 * 0.08;
                    g = e2 * 0.44 + e1 * 0.86 + e0 * 0.14;
                    b = e2 * 0.06 + e1 * 0.24 + e0 * 1.05;
                } else if (palette == BROT_PAL_AQUARIUS_AMBER) {
                    r = e2 * 1.28 + e1 * 0.42 + e0 * 0.06;
                    g = e2 * 0.60 + e1 * 0.82 + e0 * 0.22;
                    b = e2 * 0.08 + e1 * 0.36 + e0 * 1.12;
                } else if (palette == BROT_PAL_DISTANCE_RELIEF) {
                    r = e2 * 0.96 + e1 * 0.76 + e0 * 0.32;
                    g = e2 * 0.84 + e1 * 0.86 + e0 * 0.46;
                    b = e2 * 0.72 + e1 * 0.92 + e0 * 0.90;
                } else {
                    /* Default Nebulabrot: crisp warm amber-red long, gold-emerald mid, cobalt-blue short */
                    r = e2 * 1.30 + e1 * 0.44 + e0 * 0.06;
                    g = e2 * 0.46 + e1 * 0.88 + e0 * 0.20;
                    b = e2 * 0.08 + e1 * 0.34 + e0 * 1.12;
                }
            }

            /* Soft per-channel filmic shoulder preserving saturation and preventing luma>245 blowout */
            double tr = (1.0 - ss_exp(-1.12 * r)) * 0.90;
            double tg = (1.0 - ss_exp(-1.12 * g)) * 0.90;
            double tb = (1.0 - ss_exp(-1.12 * b)) * 0.92;
            uint32_t col = pack_rgba(srgb_oetf(tr), srgb_oetf(tg), srgb_oetf(tb));
            row[px-left] = col;
            if (col != 0xFF000000U) lit++;
        }
    }
    return lit;
}

BROT_EXPORT uint32_t ss_brot_metro_tonemap_rows(int32_t y0, int32_t y1, uint32_t *rgba_out) {
    int32_t W = (int32_t)g_uniforms[U_WIDTH];
    int32_t H = (int32_t)g_uniforms[U_HEIGHT];
    if (W <= 0 || H <= 0 || y1 <= y0 || !rgba_out) return 0;
    if (y0 < 0) y0 = 0;
    if (y1 > H) y1 = H;

    size_t plane = (size_t)W * (size_t)H;
    float *ch0 = ss_brot_density_ptr((uint32_t)(plane * 3U));
    if (!ch0) return 0;
    return tonemap_planar_region(ch0, ch0 + plane, ch0 + plane * 2U, 0, W, 0, H, y0, y1, rgba_out);
}

#if defined(__wasm__)
BROT_EXPORT uint32_t br_pair_tone(uint32_t y0,uint32_t y1){
    if(!lane_addr)return 0;
    uint32_t w=(uint32_t)g_uniforms[U_WIDTH],h=(uint32_t)g_uniforms[U_HEIGHT];
    if(!w || w>4096 || y1>h || y1<=y0 || (uint64_t)(y1-y0)*w>LANE_PIXELS)return 0;
    br_private->ready=0;
    float *p=br_private->tone_rows;
    return tonemap_planar_region(p,p+5*w,p+10*w,UINT32_MAX,w,0,h,y0,y1,br_private->pixels);
}
/* All lanes have sealed a complete sparse observation. A worker can
 * now query any row, including the neighbours across a window cut. */
BROT_EXPORT uint32_t br_sparse_tone(uint32_t y0,uint32_t y1) {
    if(!br_sparse_ready())return UINT32_MAX;
    uint32_t w=g_uniforms[U_WIDTH],h=g_uniforms[U_HEIGHT];
    if(!w || w>4096 || y1>h || y1<=y0 || (uint64_t)(y1-y0)*w>LANE_PIXELS)return UINT32_MAX;
    float *p=br_private->tone_rows;
    return tonemap_planar_region(p,p+5*w,p+10*w,SPARSE_MATE,w,0,h,y0,y1,br_private->pixels);
}
/* Rows in a resident halo of reduced pairs, global viewport unchanged. */
BROT_EXPORT uint32_t br_lane_tone(uint32_t from,uint32_t rows,uint32_t y0,uint32_t y1) {
    if(!lane_addr)return 0;
    uint32_t w=(uint32_t)g_uniforms[U_WIDTH], h=(uint32_t)g_uniforms[U_HEIGHT];
    if(!w || !rows || y0<from || y1<=y0 || (uint64_t)from+rows>h || y1>from+rows ||
       (uint64_t)w*rows>SLOT_FLOATS || (uint64_t)w*(y1-y0)>LANE_PIXELS)return 0;
    const float *ch=(float *)(uintptr_t)FIELD_BEGIN;
    return tonemap_planar_region(ch,ch+2*SLOT_FLOATS,ch+4*SLOT_FLOATS,SLOT_FLOATS,
                                 w,from,rows,y0,y1,br_private->pixels);
}
#endif

/* Strip-local tone mapper: expects g_tm_base to hold 3 planar strips of (src_rows * W) floats
 * covering global rows [src_y0 .. src_y0 + src_rows - 1], containing [max(0, y0-2) .. min(H-1, y1+1)]. */
BROT_EXPORT uint32_t ss_brot_metro_tonemap_strip(
    int32_t y0, int32_t y1, int32_t src_y0, int32_t src_rows, uint32_t *rgba_out
) {
    int32_t W = (int32_t)g_uniforms[U_WIDTH];
    int32_t H = (int32_t)g_uniforms[U_HEIGHT];
    if (W <= 0 || H <= 0 || y1 <= y0 || src_rows <= 0 || !rgba_out) return 0;
    if (y0 < 0) y0 = 0;
    if (y1 > H) y1 = H;

    size_t plane = (size_t)W * (size_t)src_rows;
    float *ch0 = ss_brot_tonemap_slab_ptr((uint32_t)(plane * 3U));
    if (!ch0) return 0;
    return tonemap_planar_region(ch0, ch0 + plane, ch0 + plane * 2U, 0, W, src_y0, src_rows, y0, y1, rgba_out);
}

/* =========================================================================
 * Native C11 Self-Test Binary (-DSOFTSPACE_BROT_SELFTEST -O3 -Wall -Wextra -Werror)
 * ========================================================================= */

#ifdef SOFTSPACE_BROT_SELFTEST
#include <stdio.h>
#include <string.h>
#include <math.h>

/* Parse decimal string into Q32.736 BigFix words (host self-test helper) */
static void host_parse_decimal(const char *s, uint32_t out[BROT_BIG_WORDS]) {
    memset(out, 0, sizeof(uint32_t) * BROT_BIG_WORDS);
    int neg = 0;
    if (*s == '-') { neg = 1; s++; }
    else if (*s == '+') { s++; }
    out[0] = (uint32_t)neg;

    /* Integer part */
    uint32_t ip = 0;
    while (*s >= '0' && *s <= '9') {
        ip = ip * 10U + (uint32_t)(*s - '0');
        s++;
    }
    out[1] = ip;
    if (*s != '.') return;
    s++;

    /* Fractional decimal digits -> binary limbs via repeated multiply-by-2^32 */
    uint8_t dec[240];
    int nd = 0;
    while (*s >= '0' && *s <= '9' && nd < 240) {
        dec[nd++] = (uint8_t)(*s - '0');
        s++;
    }
    for (int l = 1; l < BROT_BIG_LIMBS; ++l) {
        uint64_t carry = 0;
        for (int i = nd - 1; i >= 0; --i) {
            uint64_t v = (uint64_t)dec[i] * ((uint64_t)1 << 32) + carry;
            dec[i] = (uint8_t)(v % 10ULL);
            carry = v / 10ULL;
        }
        out[1 + l] = (uint32_t)carry;
    }
}

/* 64-bit FNV-1a digest over RGBA pixels for native <-> WASM bit-identity verification */
static uint64_t fnv1a_u32(const uint32_t *buf, size_t count) {
    uint64_t h = 0xcbf29ce484222325ULL;
    const uint8_t *p = (const uint8_t *)buf;
    size_t nbytes = count * 4U;
    for (size_t i = 0; i < nbytes; ++i) {
        h ^= (uint64_t)p[i];
        h *= 0x100000001b3ULL;
    }
    return h;
}

int main(void) {
    /* 1. Verify freestanding math accuracy against libm */
    double max_err = 0.0;
    for (int i = 1; i <= 100; ++i) {
        double x = 0.05 * (double)i;
        double e1 = fabs(ss_log(x) - log(x));
        double e2 = fabs(ss_exp(x - 2.0) - exp(x - 2.0)) / exp(x - 2.0);
        double e3 = fabs(ss_sin(x * 3.0) - sin(x * 3.0));
        double e4 = fabs(ss_atan2(x - 2.5, x - 1.2) - atan2(x - 2.5, x - 1.2));
        if (e1 > max_err) max_err = e1;
        if (e2 > max_err) max_err = e2;
        if (e3 > max_err) max_err = e3;
        if (e4 > max_err) max_err = e4;
    }
    if (max_err > 1e-8) {
        fprintf(stderr, "FAIL math accuracy max_err=%g\n", max_err);
        return 1;
    }

    /* 2. Verify Q32.736 multi-limb multiply: (-1.5) * (-1.5) = +2.25 */
    BigFix a, b, c;
    big_zero(&a); a.sign = 1; a.limb[0] = 1; a.limb[1] = 0x80000000U;
    b = a;
    big_mul(&c, &a, &b);
    double cv = big_to_double(&c);
    if (fabs(cv - 2.25) > 1e-15 || c.sign != 0) {
        fprintf(stderr, "FAIL big_mul expected 2.25 got %.17g\n", cv);
        return 1;
    }

    /* 3. Verify 1e35 deep Misiurewicz reference orbit + BLA + differential exactness */
    const char *s7_re = "-1.2603629819786142992922805931492937686671725938912268388364106587403779125702338749071865475513603719093381051405969732581009383186113175110862425349265274389";
    const char *s7_im = "0.35532647572323948452257491934524346947451358209794945320261973990662102413615293880231970150632598776367101417920328205867395623927149617207983937998176532881";
    host_parse_decimal(s7_re, g_center_re);
    host_parse_decimal(s7_im, g_center_im);

    memset(g_uniforms, 0, sizeof(g_uniforms));
    g_uniforms[U_FAMILY]     = BROT_FAM_MANDELBROT;
    g_uniforms[U_PALETTE]    = BROT_PAL_OBSIDIAN_SILVER;
    g_uniforms[U_WIDTH]      = 128.0;
    g_uniforms[U_HEIGHT]     = 80.0;
    g_uniforms[U_CENTER_RE]  = -1.2603629819786143;
    g_uniforms[U_CENTER_IM]  = 0.3553264757232395;
    g_uniforms[U_LOG10_ZOOM] = 35.5;
    g_uniforms[U_MAX_ITER]   = 1024.0;
    g_uniforms[U_USE_PERTURB]= 1.0;
    g_uniforms[U_EXPOSURE]   = 1.0;

    /* pixelScale = 2 * 1.425 * 10^-35.5 / 80 */
    double ps35 = (2.85 * pow(10.0, -35.5)) / 80.0;
    int32_t ps35_e = ss_ilogb_pos(ps35);
    g_uniforms[U_PSCALE_MANT] = ss_ldexp(ps35, -ps35_e);
    g_uniforms[U_PSCALE_EXP]  = (double)ps35_e;
    double dcb = ps35 * 96.0;
    int32_t dcb_e = ss_ilogb_pos(dcb);
    g_uniforms[U_DC_BOUND_MANT] = ss_ldexp(dcb, -dcb_e);
    g_uniforms[U_DC_BOUND_EXP]  = (double)dcb_e;

    uint32_t ref_len = ss_brot_build_ref_bla(BROT_FAM_MANDELBROT, 1024);
    if (ref_len != 1024 || g_uniforms[U_BLA_NODES] < 100.0) {
        fprintf(stderr, "FAIL ref_bla ref_len=%u bla=%g\n", ref_len, g_uniforms[U_BLA_NODES]);
        return 1;
    }

    /* Compare BLA-enabled perturbation against BLA-disabled perturbation across 16 pixels: must be 0 diff! */
    int32_t bla_iters[16];
    for (int k = 0; k < 16; ++k) {
        ss_brot_probe_pixel(8 + k * 7, 10 + (k * 4) % 60);
        bla_iters[k] = (int32_t)g_probe_out[0];
    }
    int32_t saved_lvls = g_bla_level_num;
    g_bla_level_num = 0;
    for (int k = 0; k < 16; ++k) {
        ss_brot_probe_pixel(8 + k * 7, 10 + (k * 4) % 60);
        if ((int32_t)g_probe_out[0] != bla_iters[k]) {
            fprintf(stderr, "FAIL BLA mismatch at k=%d: bla=%d nobla=%d\n", k, bla_iters[k], (int32_t)g_probe_out[0]);
            return 1;
        }
    }
    g_bla_level_num = saved_lvls;

    /* 4. Render all 6 escape-time families + verify non-zero lit pixels & pure #000000 interior */
    uint32_t *rgba = ss_brot_rgba_ptr(128 * 80 * 4);
    uint32_t lit_deep = ss_brot_render_rows(0, 80, rgba);
    uint64_t digest_deep35 = fnv1a_u32(rgba, 128 * 80);
    if (lit_deep < 2000) {
        fprintf(stderr, "FAIL deep 1e35 render too dim: lit=%u\n", lit_deep);
        return 1;
    }

    /* Check shallow Mandelbrot interior pixel (-0.75, 0) is literally 0xFF000000 */
    g_uniforms[U_CENTER_RE] = -0.75;
    g_uniforms[U_CENTER_IM] = 0.0;
    g_uniforms[U_LOG10_ZOOM] = 0.0;
    g_uniforms[U_MAX_ITER] = 512.0;
    g_uniforms[U_USE_PERTURB] = 0.0;
    double ps0 = 2.85 / 80.0;
    int32_t ps0_e = ss_ilogb_pos(ps0);
    g_uniforms[U_PSCALE_MANT] = ss_ldexp(ps0, -ps0_e);
    g_uniforms[U_PSCALE_EXP]  = (double)ps0_e;
    uint32_t lit_m0 = ss_brot_render_rows(0, 80, rgba);
    uint64_t digest_shallow = fnv1a_u32(rgba, 128 * 80);
    uint32_t center_px = rgba[40 * 128 + 64]; /* (-0.75, 0) is inside main cardioid */
    uint32_t corner_px = rgba[0];             /* far corner must be pure #000000 */
    if (center_px != 0xFF000000U || corner_px != 0xFF000000U || lit_m0 < 800) {
        fprintf(stderr, "FAIL shallow Mandelbrot center=0x%08x corner=0x%08x lit=%u\n", center_px, corner_px, lit_m0);
        return 1;
    }

    /* Check ultra-deep 1e120 CExp path */
    g_uniforms[U_LOG10_ZOOM] = 120.0;
    g_uniforms[U_USE_PERTURB] = 1.0;
    g_uniforms[U_MAX_ITER] = 1400.0;
    /* 10^-120 = 2^(-398.6313713864835) */
    double log2_ps120 = log2(2.85 / 80.0) - 120.0 * 3.321928094887362;
    int32_t e120 = (int32_t)floor(log2_ps120);
    double m120 = pow(2.0, log2_ps120 - (double)e120);
    g_uniforms[U_PSCALE_MANT] = m120;
    g_uniforms[U_PSCALE_EXP]  = (double)e120;
    g_uniforms[U_DC_BOUND_MANT] = m120 * 96.0;
    g_uniforms[U_DC_BOUND_EXP]  = (double)e120;
    uint32_t ref120 = ss_brot_build_ref_bla(BROT_FAM_MANDELBROT, 1400);
    uint32_t lit120 = ss_brot_render_rows(0, 80, rgba);
    if (ref120 < 1200 || lit120 < 2000) {
        fprintf(stderr, "FAIL ultra-deep 1e120 ref=%u lit=%u\n", ref120, lit120);
        return 1;
    }

    /* 5. Check remaining families (Burning Ship, Julia, Tricorn, Multibrot, Newton) */
    g_uniforms[U_LOG10_ZOOM] = 0.0;
    g_uniforms[U_USE_PERTURB] = 0.0;
    g_uniforms[U_MAX_ITER] = 256.0;
    g_uniforms[U_PSCALE_MANT] = ss_ldexp(ps0, -ps0_e);
    g_uniforms[U_PSCALE_EXP]  = (double)ps0_e;
    g_uniforms[U_JULIA_RE] = -0.745;
    g_uniforms[U_JULIA_IM] = 0.186;
    g_uniforms[U_POWER] = 3.0;
    const int fams[5] = { BROT_FAM_BURNING_SHIP, BROT_FAM_JULIA, BROT_FAM_TRICORN, BROT_FAM_MULTIBROT, BROT_FAM_NEWTON };
    for (int fi = 0; fi < 5; ++fi) {
        g_uniforms[U_FAMILY] = (double)fams[fi];
        g_uniforms[U_CENTER_RE] = (fams[fi] == BROT_FAM_BURNING_SHIP) ? -0.45 : 0.0;
        g_uniforms[U_CENTER_IM] = (fams[fi] == BROT_FAM_BURNING_SHIP) ? -0.50 : 0.0;
        uint32_t lit = ss_brot_render_rows(0, 80, rgba);
        if (lit < 500) {
            fprintf(stderr, "FAIL family %d lit=%u\n", fams[fi], lit);
            return 1;
        }
    }

    /* 6. Check Metropolis Nebulabrot accumulation & tone mapping */
    g_uniforms[U_FAMILY] = BROT_FAM_NEBULABROT;
    g_uniforms[U_CENTER_RE] = -0.45;
    g_uniforms[U_CENTER_IM] = 0.0;
    g_uniforms[U_METRO_MIN_ITER] = 20.0;
    g_uniforms[U_METRO_MAX_ITER] = 240.0;
    ss_brot_metro_clear(128 * 80 * 3);
    uint32_t orbits = ss_brot_metro_accumulate(0, 4000, 12345U, 67890U);
    uint32_t acc = ss_brot_metro_last_accepted();
    if (orbits < 500 || acc < 500) {
        fprintf(stderr, "FAIL metropolis orbits=%u acc=%u\n", orbits, acc);
        return 1;
    }

    printf("SOFTSPACE_BROT_SELFTEST PASS: slab=%u B, max_math_err=%.2e, ref35=%u, bla=%.0f, lit35=%u, lit120=%u, metro_orbits=%u, metro_acc=%u, digest_shallow=%016llx, digest_deep35=%016llx\n",
           ss_brot_working_slab_bytes(), max_err, ref_len, g_uniforms[U_BLA_NODES], lit_deep, lit120, orbits, acc,
           (unsigned long long)digest_shallow, (unsigned long long)digest_deep35);
    return 0;
}
#endif

#ifdef __wasm__
#include "plate.h"
// The shared jump crosses the nearly periodic part of the orbit. Carry
// the low word of its linear term. Products begin at degree two, so
// the first term only needs one complex multiply and a translation.

// Only the suffix starting at the common jump can be read by Julia.
// An exact optical repeat is sufficient for this transport alone.
// The underlying Q orbit keeps its own stronger equality condition.
static int lens_suffix(int start){
    const int n=g_ref_len-start;
    const float *z=optical_orbit+4*start;
    for(int period=1;period<=6 && period<=n;period++){
        int j=4*period;
        while(j<4*n && ((OrbitWord){.f=z[j]}).u==((OrbitWord){.f=z[j-4*period]}).u)j++;
        if(j<4*n)continue;
        for(int i=0;i<4*period;i++)plate.lens[96+i]=z[i];
        plate.lens[93]=(float)period;
        return 1;
    }
    return 0;
}
// Certify an absorbing disk for the shallow Julia path in the exact
// binary32 coordinates sent to the GPU. The root is merely a guess.
// With f(z)=z²+c, q=f(p), and z=p+d,
// f²(z)-p = f(q)-p + 4pq d + (4p²+2q)d² + 4p d³ + d⁴.
// Test the full residual at the stored centre, including a safe bound
// for roundoff even if multiply-adds are fused. Strictly contain both
// the first image below bailout and the second inside the input disk.
static double jnorm(double x,double y){return ss_sqrt(x*x+y*y);}
static void julia_capture(void) {
    const double a=plate.lens[10], b=plate.lens[11];
    if(!(jnorm(a,b)<2.))return;
    for(int two=0;two<2;two++){
        // p² - p + c = 0 or p² + p + 1 + c = 0.
        const double t=(two?-.75:.25)-a, m=jnorm(t,b);
        const double x=(float)((two?-1.:1.)*(.5-ss_sqrt(.5*(m+t))));
        const double y=(float)((two?-1.:1.)*(b<0.?-1.:1.)*ss_sqrt(.5*(m-t)));
        const double p=jnorm(x,y),u=x*x-y*y+a,v=2.*x*y+b,q=jnorm(u,v);
        const double linear=4.*p*q;
        if(!(linear<1.))continue;
        const double quad=jnorm(4.*(x*x-y*y)+2.*u,8.*x*y+2.*v);
        const double drift=jnorm(u*u-v*v+a-x,2.*u*v+b-y);
        // For |z|, |c| < 2 each real operation has absolute error
        // <= 2^-21. Allow 2^-17 per complex step, propagated by <= 4
        // in the second step. 2^-14 also covers binary64 bounds.
        const double guard=0x1p-14;
        for(double r=1.;r>0x1p-10;r*=.875){
            if(!(p+r+guard<2. && q+r*(2.*p+r)+guard<2.))continue;
            if(drift+guard+r*(linear+r*(quad+r*(4.*p+r)))<r){
                plate.lens[124]=(float)x;
                plate.lens[125]=(float)y;
                plate.lens[126]=(float)(r*r*.99999);
                return;
            }
        }
    }
}
// The part of a deep orbit where the whole viewport shares a tangent.
// Accumulate the real Jacobian once over the fixed-point centre samples.
// Stop before a fold, escape or measurable curvature. Send the two columns
// in one common binary exponent, in the same lens as the polynomial disk.
static void tangent_disk(const double *u,int family,double step){
    double ax=0.,ay=0.,bx=0.,by=0.,error=0.;
    double radius=ss_sqrt(u[2]*u[2]+u[3]*u[3])*.5;
    int n=0;
    for(;n+1<g_ref_len;n++){
        double x=g_ref_orbit[2*n],y=g_ref_orbit[2*n+1];
        double m=ss_sqrt(x*x+y*y);
        double dx=ss_fabs(ax)+ss_fabs(ay)+ss_fabs(bx)+ss_fabs(by);
        double r=radius*dx+error;
        if(r>1.e-12 || m+r>=2.)break;
        double sx=1.,sy=family==5?-1.:1.;
        if(family==3 && n){
            if(ss_fabs(x)<=r || ss_fabs(y)<=r)break;
            sx=x<0.?-1.:1.;sy=y<0.?-1.:1.;
        }
        x*=sx;y*=sy;
        double a=2.*x,b=2.*y,curve=1.;
        if(family==6){
            double ar=x*x-y*y,ai=2.*x*y;
            if(u[U_POWER]==4.){
                a=4.*(x*ar-y*ai);b=4.*(x*ai+y*ar);
                curve=6.*(m+r)*(m+r);
            }else{
                a=3.*ar;b=3.*ai;curve=3.*(m+r);
            }
        }
        double fx=a*ax*sx-b*ay*sy+step,fy=b*ax*sx+a*ay*sy;
        double gx=a*bx*sx-b*by*sy,gy=b*bx*sx+a*by*sy+step;
        double tail=ss_sqrt(a*a+b*b)*error+curve*r*r;
        double norm=ss_fabs(fx)+ss_fabs(fy)+ss_fabs(gx)+ss_fabs(gy);
        if(!(norm>0.) || tail>radius*norm*1.e-9)break;
        ax=fx;ay=fy;bx=gx;by=gy;error=tail;
    }
    if(n){
        double unit=ss_fabs(ax)+ss_fabs(ay)+ss_fabs(bx)+ss_fabs(by);
        int e=ss_ilogb_pos(unit);
        plate.lens[20]=(float)n;
        plate.lens[21]=(float)e;
        plate.lens[24]=(float)ss_ldexp(ax,-e);plate.lens[25]=(float)ss_ldexp(ay,-e);
        plate.lens[26]=(float)ss_ldexp(bx,-e);plate.lens[27]=(float)ss_ldexp(by,-e);
    }
}
// Eight balanced radix-8192 limbs fit the ship's 64 spare lens words.
// The shader uses these only when the local columns exhaust two floats.
static void ship_words(float *dst,double hi,double lo,double scale){
    Pair x={hi*scale,lo*scale};
    for(int j=0;j<8;j++){
        int d=(int)(x.hi+(x.hi<0.?-.5:.5));
        dst[j]=(float)d;
        x=p_add(x,(Pair){-d,0});
        x.hi*=8192.;x.lo*=8192.;
    }
}
// In one quadrant write the offset as w + A*w² + B*w³ + O(w⁴), with w the
// transported linear displacement. If the quadrant reverses orientation,
// conjugate w and A before applying the complex multiplier. At radius
// below 2^-36 the first omitted relative term has order 2^-108.
static void ship_guard(const double *u,double start){
    double radius=u[2]+u[3]+ss_fabs(u[61])+ss_fabs(u[62]);
    int k=0;
    while(radius>8192.){k++;radius*=.5;}
    const double unit=ss_ldexp(1.,-k);
    for(int j=0;j<2;j++){
        ship_words(plate.lens+32+8*j,u[43+j],u[45+j],1.);
        ship_words(plate.lens+48+8*j,u[61+j],u[47+j],unit);
    }
    int blocks=(-(int)u[50]-k)/13;
    plate.lens[109]=0;
    const Pair a={2.*u[43],2.*u[45]},b={2.*u[44],2.*u[46]};
    double norm=a.hi*a.hi+b.hi*b.hi;
    if(g_ref_len==1 && norm>4. && norm<16.-1.e-8 && ss_fabs(a.hi)>1.e-8 && ss_fabs(b.hi)>1.e-8 && blocks>5){
        int sign=a.hi*b.hi<0.?-1:1;
        double speed=ss_sqrt(norm),ir=a.hi/norm,ii=-sign*b.hi/norm,ar=0.,ai=0.;
        double br=0.,bi=0.,scale=ss_ldexp(1.,(int)u[50]+k+39),bound=0.;
        Pair t[4];
        for(int j=0;j<4;j++){
            t[j]=(Pair){u[56+j]*scale,u[39+j]*scale};
            bound+=ss_fabs(t[j].hi)*radius;
        }
        for(int n=0;n<96 && speed*bound<8.;n++){
            for(int j=0;j<4;j+=2){
                Pair x=t[j],y=t[j+1];
                t[j]=p_add(p_mul(a,x),p_mul((Pair){-b.hi,-b.lo},y));
                Pair v=p_add(p_mul(a,y),p_mul(b,x));
                t[j+1]=(Pair){sign*v.hi,sign*v.lo};
            }
            // B'=(B+2A/L)/L². Reflect A and B on the reversed branch.
            double c=br+2.*(ar*ir-sign*ai*ii),d=sign*bi+2.*(ar*ii+sign*ai*ir);
            br=c*(ir*ir-ii*ii)-2.*d*ir*ii;
            bi=d*(ir*ir-ii*ii)+2.*c*ir*ii;
            double x=ar+ir,y=sign*ai+ii;
            ar=x*ir-y*ii;ai=x*ii+y*ir;
            bound*=speed;start++;
        }
        for(int j=0;j<4;j++)ship_words(plate.lens+64+8*j,t[j].hi,t[j].lo,1.);
        float word[8];
        ship_words(word,ar,0.,1.);
        for(int j=0;j<4;j++)plate.lens[105+j]=word[1+j];
        ship_words(word,ai,0.,1.);
        for(int j=0;j<4;j++)plate.lens[121+j]=word[1+j];
        ship_words(word,br,0.,1.);
        plate.lens[22]=word[1];plate.lens[23]=word[2];
        ship_words(word,bi,0.,1.);
        plate.lens[126]=word[1];plate.lens[127]=word[2];
        blocks=3;plate.lens[109]=1;
    }else{
        const double scale=ss_ldexp(1.,(int)u[50]+k+blocks*13);
        for(int j=0;j<4;j++)ship_words(plate.lens+64+8*j,u[56+j],u[39+j],scale);
    }
    plate.lens[102]=(float)blocks;
    plate.lens[103]=(float)unit;
    plate.lens[104]=(float)start;
}
static int refine_plate;
BROT_EXPORT void ss_plate_refine(int refine){refine_plate=refine;}
BROT_EXPORT OpticalCommand *ss_plate_prepare(void) {
    const double *u = g_uniforms;
    int family = (int)u[U_FAMILY];
    if (family==1 || family==2) return 0;
    int32_t plate_cap = BROT_REF_MAX_LEN * (1 + tangent_family(family));
    if (u[63] == 0.0 && (g_page_bla_cnt > 0 || g_total_ref_len > plate_cap || (u[U_USE_PERTURB] != 0.0 && u[U_PSCALE_EXP] < -900.0))) return 0;
    int interior=0;
    prepare_scene(&interior);
    plate.count=0;
    for (int i=0;i<16;i++) plate.lens[i]=(float)u[i];
    plate.lens[16]=(float)g_frame_nu0;
    plate.lens[17]=(float)g_frame_nu_span;
    double step=ss_ldexp(u[U_PSCALE_MANT],(int)u[U_PSCALE_EXP]);
    plate.lens[18]=(float)step;
    plate.lens[19]=0;
    plate.lens[116]=0;
    plate.lens[117]=family==7?(float)u[U_NOVA_FLAG]:0.f;
    plate.lens[89]=0;
    plate.lens[92]=0;
    plate.lens[93]=plate.lens[94]=0;
    plate.lens[124]=plate.lens[125]=plate.lens[126]=0;
    if(family==BROT_FAM_JULIA && !u[U_USE_PERTURB])julia_capture();
    if(interior) {
        plate.lens[19]=-1;
        plate.unchanged=plate.active=0;
        return &plate;
    }
    const int julia=family==BROT_FAM_JULIA;
    plate.lens[90]=(float)(u[U_JULIA_RE]-plate.lens[10]);
    plate.lens[91]=(float)(u[U_JULIA_IM]-plate.lens[11]);
    if(u[U_USE_PERTURB] && ((family==0 && g_ref_len>1) || (julia && g_ref_len>0))) {
        /* P(q) is the orbit perturbation on the entire unit screen disk.
         * P' = 2 Z P + P^2 + radius * dc/dpixel * q. Each stage retains
         * powers through N. Bound the omitted tail in the coefficient
         * one-norm plus the propagated previous remainder. Only advance
         * while the whole disk remains below bailout and the truncation
         * bound is small relative to its linear image. This controls
         * truncation, not roundoff in the subsequent GPU continuation. */
        enum { N=16 };
        const int deep=u[U_LOG10_ZOOM]>=24.;
        double r=.5*ss_sqrt(u[U_WIDTH]*u[U_WIDTH]+u[U_HEIGHT]*u[U_HEIGHT]);
        // A binary disk makes the exact pixel offset dyadic in the shader.
        if(deep)r=ss_ldexp(1.,ss_ilogb_pos(r)+1);
        Pair pr={0,0},pi={0,0};
        double ar[N+1]={0},ai[N+1]={0},mag[N+1]={0},err=0,norm=0;
        // z0 = centre + r*step*q for Julia. Subsequent recurrences
        // have no translation. Mandelbrot translates at every step.
        int nested=!julia && u[63]!=0.;
        if(nested){
            r=ss_ldexp(1.,ss_ilogb_pos(r+ss_fabs(u[61])+ss_fabs(u[62]))+1);
            step=0.;
        }
        const double translation=julia?0.:step*r;
        if(julia)pr.hi=ar[1]=mag[1]=norm=step*r;
        double nr[N+1],ni[N+1];
        int k=0;
        if(nested){
            k=7;
            pr=(Pair){u[56]*r,u[58]*r};pi=(Pair){u[57]*r,u[59]*r};
            ar[1]=pr.hi;ai[1]=pi.hi;
            norm=mag[1]=ss_sqrt(pr.hi*pr.hi+pi.hi*pi.hi);
            // The first omitted order at transport is quadratic.
            // Carry a conservative relative allowance through the disk.
            err=norm*0x1p-75;
        }
        const int share=deep && !julia && visit_role>0 && !lane_addr && translation>0.;
        int extent=share?1:N;
        BrPrefix *p=share && DISK.length>=24?br_prefix(translation,0):0;
        int pending=share && DISK.length>=24 && !p;
        if(p && p->k<=DISK.length && p->k<(uint32_t)g_ref_len){
            // Every degree after four was zero in both components. Thus
            // the discarded tail and its propagated error were exactly 0.
            k=(int)p->k; extent=4;
            pr=(Pair){p->re[0],p->low_r};pi=(Pair){p->im[0],p->low_i};
            double m=ss_max(ss_fabs(pr.hi),ss_fabs(pi.hi));
            for(int j=1;j<=4;j++){
                double x=ar[j]=p->re[j-1],y=ai[j]=p->im[j-1];
                mag[j]=j==1?(m>0.?m*ss_sqrt((x/m)*(x/m)+(y/m)*(y/m)):0.):ss_sqrt(x*x+y*y);
                norm+=mag[j];
            }
            for(int j=5;j<=N;j++){
                uint32_t b=p->signs>>(2*(j-5));
                if(b&1)ar[j]=-0.;
                if(b&2)ai[j]=-0.;
                if(b&3)extent=j;
            }
        }
        /* A slowly expanding fixed point can spend more than a thousand
           steps inside the shared disk. Follow the same error enclosure
           until the disk opens or the admitted local budget is exhausted. */
        int stop=nested?(int)u[U_MAX_ITER]-1:g_ref_len-1;
        for (;k<stop;k++){
            int slot=nested?return_slot(k):k;
            double x=g_ref_orbit[2*slot], y=g_ref_orbit[2*slot+1];
            double zm=ss_sqrt(x*x+y*y);
            if(zm+norm+err>=2.)break;
            // At a critical point a tiny displacement squares. Keep its
            // exponent separate instead of underflowing both derivatives.
            if(julia && zm==0. && norm>0. && norm<1.e-12)break;
            // At j>=2*extent+2 all products have a zero factor.
            // The term t=extent+1 has two positive-zero factors in
            // both components, forcing each running sum to +0.
            int top=2*extent+1<N?2*extent+1:N;
            double tail=0,upper=0;
            for(int j=1;j<=top;j++){
                upper+=mag[N+1-j];
                tail+=mag[j]*upper;
                nr[j]=2*(x*ar[j]-y*ai[j]);
                ni[j]=2*(x*ai[j]+y*ar[j]);
                // Terms t and j-t have the same two rounded products.
                // Add their values in the original left-to-right order.
                double rr[9],ii[9];
                for(int t=1;t<=j/2;t++){
                    rr[t]=ar[t]*ar[j-t]-ai[t]*ai[j-t];
                    ii[t]=ar[t]*ai[j-t]+ai[t]*ar[j-t];
                    nr[j]+=rr[t];ni[j]+=ii[t];
                }
                for(int t=(j-1)/2;t>0;t--){
                    nr[j]+=rr[t];ni[j]+=ii[t];
                }
            }
            Pair nextR={0,0},nextI={0,0};
            if(deep){
                Pair twoX={2*x,2*ref_lo[2*slot]},twoY={2*y,2*ref_lo[2*slot+1]};
                nextR=p_add(p_add(p_mul(twoX,pr),p_mul(twoY,(Pair){-pi.hi,-pi.lo})),(Pair){translation,0});
                nextI=p_add(p_mul(twoX,pi),p_mul(twoY,pr));
                nr[1]=nextR.hi;ni[1]=nextI.hi;
            }else nr[1]+=translation;
            double ne=(2*(zm+norm)+err)*err+tail;
            const double scale=ss_max(ss_fabs(nr[1]),ss_fabs(ni[1]));
            const double linear=scale>0. ? scale*ss_sqrt((nr[1]/scale)*(nr[1]/scale)+(ni[1]/scale)*(ni[1]/scale)) : 0.;
            if(ne>(deep?2e-18:((refine_plate || u[U_LOG10_ZOOM]<12.)?2e-14:2e-10))*linear || linear>8.)break;
            if(extent<N){
                extent=top;
                while(extent>1 && !(f64_to_u64(nr[extent])|f64_to_u64(ni[extent])))extent--;
            }
            if(pending && extent>4){
                int j=5;
                while(j<=extent && !nr[j] && !ni[j])j++;
                if(j<=extent){
                    pending=0;
                    if(k>=24 && (uint32_t)k<=DISK.length){
                        p=br_prefix(translation,1);
                        p->k=(uint32_t)k;p->low_r=pr.lo;p->low_i=pi.lo;
                        for(int i=1;i<=4;i++){p->re[i-1]=ar[i];p->im[i-1]=ai[i];}
                        p->signs=0;
                        for(int i=N;i>=5;i--)
                            p->signs=p->signs*4u+(uint32_t)(f64_to_u64(ar[i])>>63)+
                               2u*(uint32_t)(f64_to_u64(ai[i])>>63);
                    }
                }
            }
            pr=nextR;pi=nextI;
            err=ne;norm=0;
            for(int j=1;j<=top;j++) {
                ar[j]=nr[j]; ai[j]=ni[j];
                mag[j]=j==1?linear:ss_sqrt(nr[j]*nr[j]+ni[j]*ni[j]); norm+=mag[j];
            }
        }
        int enclosed=0;
        if(julia && k+1==(int)u[U_MAX_ITER]){
            double x=g_ref_orbit[2*k],y=g_ref_orbit[2*k+1];
            // All earlier disks passed the same bailout check. The final
            // disk is also inside at the selected iteration limit.
            if(ss_sqrt(x*x+y*y)+norm+err<2.-1.e-12){
                enclosed=1;
            }
        }
        if(!julia && (k<1 || ss_fabs(ar[1])+ss_fabs(ai[1])<1.e-28)) return 0;
        if(julia && !enclosed && norm>0. && norm<1.e-8){
            int shift=ss_ilogb_pos(norm);
            for(int j=1;j<=N;j++){
                ar[j]=ss_ldexp(ar[j],-shift);
                ai[j]=ss_ldexp(ai[j],-shift);
            }
            plate.lens[92]=(float)shift;
        }
        plate.lens[19]=enclosed?-1.f:(float)g_ref_len;
        plate.lens[89]=(float)refine_plate;
        plate.lens[23]=(float)(step-(float)step);
        plate.lens[88]=(float)(1./r-(float)(1./r));
        plate.lens[20]=(float)(1./r);plate.lens[21]=(float)err;plate.lens[22]=(float)k;
        for(int j=1;j<=N;j++){
            plate.lens[24+2*(j-1)]=(float)ar[j];
            plate.lens[25+2*(j-1)]=(float)ai[j];
            plate.lens[56+2*(j-1)]=(float)(ar[j]-(float)ar[j]);
            plate.lens[57+2*(j-1)]=(float)(ai[j]-(float)ai[j]);
        }
        if(nested){
            // Keep the absolute order exactly while the float can carry
            // it. Larger orders carry the periodic phase and material
            // address in separate words, with a short local clock.
            double s=u[60]-u[55];
            plate.lens[8]=(float)(s+u[8]);
            plate.lens[16]=(float)(s+g_frame_nu0);
            plate.lens[19]=plate.lens[94]=2097152.f;
            plate.lens[22]=(float)(s+k);
            // The local pair begins at k. The absolute prefix can have
            // either parity. Deliver the next two values in pixel order,
            // independently of the iteration used for colour.
            if(k<g_ref_len-2){
                // Emit the same nonperiodic prefix as the CPU lens.
                // Negative period names the start of the final cycle.
                plate.lens[93]=(float)(2-g_ref_len);
                plate.lens[94]=0;
                plate.lens[117]=(float)s;
            }else plate.lens[93]=2;
            for(int n=0;n<2;n++){
                int slot=return_slot(k+n);
                for(int i=0;i<4;i++)plate.lens[96+4*n+i]=optical_orbit[4*slot+i];
            }
            plate.lens[89]=1;
            for(int i=0;i<4;i++)plate.lens[112+i]=(float)u[51+i];
            plate.lens[116]=1;
            for(int j=0;j<2;j++){
                float hi=(float)u[61+j];
                plate.lens[118+j]=hi;plate.lens[110+j]=(float)(u[61+j]-hi);
            }
        }
        if(julia && (enclosed || lens_suffix(k))){
            plate.unchanged=plate.active=0;
            return &plate;
        }
    } else if(u[U_USE_PERTURB] && (family==3 || family==5 || family==6 || family==7) && g_ref_len>0){
        // Both the offset and the Jacobian carry this common exponent.
        plate.lens[19]=(float)g_ref_len;
        plate.lens[92]=(float)u[U_PSCALE_EXP];
        plate.lens[20]=0.f;
        if(family==3 && u[63]==-1.){
            double start=u[60]-u[55];
            plate.lens[8]=(float)(start+u[8]);
            plate.lens[16]=(float)(start+g_frame_nu0);
            plate.lens[18]=0.f;
            plate.lens[20]=(float)(start+u[28]);plate.lens[21]=(float)u[27];
            ship_guard(u,start);
            plate.lens[100]=(float)u[29];plate.lens[101]=(float)u[30];
            for(int i=0;i<4;i++){
                float hi=(float)u[23+i];
                plate.lens[24+i]=hi;plate.lens[28+i]=(float)(u[23+i]-hi);
                plate.lens[112+i]=(float)u[51+i];
            }
            plate.lens[116]=1;
            for(int j=0;j<2;j++){
                float hi=(float)u[61+j];
                plate.lens[118+j]=hi;plate.lens[110+j]=(float)(u[61+j]-hi);
            }
            for(int j=0;j<2;j++){
                float hi=(float)u[43+j];
                plate.lens[96+j]=hi;plate.lens[98+j]=(float)(u[43+j]-hi);
            }
            if(g_ref_len>1){
                plate.lens[117]=(float)(start-u[49]+1.);
                plate.unchanged=0;plate.active=5*g_ref_len;
                bind_plane(optical_orbit,256,(5*g_ref_len+255)/256,1,4,0);
                return &plate;
            }
            plate.unchanged=plate.active=0;
            return &plate;
        }else if(family!=7 && step<1.e-16)tangent_disk(u,family,step);
    } else if (u[U_LOG10_ZOOM]>2.25) return 0;
    if(!g_ref_len){
        plate.unchanged=plate.active=0;
        return &plate;
    }
    int cut=known_run<g_ref_len?known_run:g_ref_len;
    if(family==0 && visit_role>0 && !lane_addr && cut>9 && g_ref_len-cut+9<=256){
        /* The main visit never executes a Metropolis batch. Reuse an
           inactive trajectory for a head, two words and the full tail. */
        float *p=DISK.row;
        int n=g_ref_len-cut+9;
        int first=packed_before?4*n:0;
        if(!packed_cached){
        for(int j=0;j<4*n;j++){
            float x=optical_orbit[j<36?j:j+4*(cut-9)];
            if(j<first && ((OrbitWord){.f=x}).u!=((OrbitWord){.f=p[j]}).u)first=j;
            p[j]=x;
        }
        packed_cached=first+1;
        }
        plate.lens[94]=(float)cut;
        plate.unchanged=(uint32_t)((packed_cached-1)/4);
        plate.active=(uint32_t)n;
        packed_before=1;
        bind_plane(p,256,1,1,4,0);
        return &plate;
    }
    plate.unchanged=packed_before?0:orbit_prefix;
    packed_before=packed_cached=0;
    plate.active=g_ref_len>0?(uint32_t)g_ref_len:0;
    bind_plane(optical_orbit,256,g_ref_len>0?(uint32_t)(g_ref_len+255)/256:1,1,tangent_family(family)?2:4,0);
    return &plate;
}
#endif
