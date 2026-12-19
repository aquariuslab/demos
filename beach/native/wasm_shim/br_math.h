#ifndef SOFTSPACE_BEACH_BR_MATH_H
#define SOFTSPACE_BEACH_BR_MATH_H

#include <stdint.h>

static inline uint32_t br_m_f32_to_u32(float x) {
    union { float f; uint32_t u; } v;
    v.f = x;
    return v.u;
}

static inline float br_m_u32_to_f32(uint32_t u) {
    union { uint32_t u; float f; } v;
    v.u = u;
    return v.f;
}

static inline uint64_t br_m_f64_to_u64(double x) {
    union { double d; uint64_t u; } v;
    v.d = x;
    return v.u;
}

static inline double br_m_u64_to_f64(uint64_t u) {
    union { uint64_t u; double d; } v;
    v.u = u;
    return v.d;
}

static inline float br_m_fabsf(float x) {
    return __builtin_fabsf(x);
}

static inline double br_m_fabs(double x) {
    return __builtin_fabs(x);
}

static inline float br_m_floorf(float x) {
    return __builtin_floorf(x);
}

static inline double br_m_floor(double x) {
    return __builtin_floor(x);
}

static inline float br_m_sqrtf(float x) {
    return __builtin_sqrtf(x);
}

static inline int br_m_isfinite_f32(float x) {
    return (br_m_f32_to_u32(x) & 0x7f800000u) != 0x7f800000u;
}

static inline int br_m_isfinite_f64(double x) {
    return ((br_m_f64_to_u64(x) >> 52) & 0x7ffULL) != 0x7ffULL;
}

/*
 * Deterministic double-precision intermediate math (< 0.55 ULP in float32),
 * compiled with -ffp-contract=off so wasm32 and native host binaries match bit for bit.
 */
static inline double br_m_sin_poly(double r, double r2) {
    return r * (1.0 + r2 * (-1.66666666666666324348e-01
             + r2 * ( 8.33333333332248946124e-03
             + r2 * (-1.98412698298579493134e-04
             + r2 * ( 2.75573137070700676789e-06
             + r2 * (-2.50507602534068634195e-08))))));
}

static inline double br_m_cos_poly(double r2) {
    return 1.0 + r2 * (-0.5
               + r2 * ( 4.16666666666666019037e-02
               + r2 * (-1.38888888888741095749e-03
               + r2 * ( 2.48015872894767294178e-05
               + r2 * (-2.75573143513906633035e-07
               + r2 * ( 2.08757232129817482790e-09))))));
}

static inline float br_m_sinf(float x) {
    if (!br_m_isfinite_f32(x)) return x - x;
    const double xd = (double)x;
    const double inv_pio2 = 0.636619772367581343075535053490057448;
    const double pio2_hi  = 1.57079632673412561417;
    const double pio2_lo  = 6.07710050650619224932e-11;
    const double kf = br_m_floor(xd * inv_pio2 + 0.5);
    const int64_t k = (int64_t)kf;
    const double r = (xd - kf * pio2_hi) - kf * pio2_lo;
    const double r2 = r * r;
    const int q = (int)(k & 3);
    if (q == 0) return (float)br_m_sin_poly(r, r2);
    if (q == 1) return (float)br_m_cos_poly(r2);
    if (q == 2) return (float)(-br_m_sin_poly(r, r2));
    return (float)(-br_m_cos_poly(r2));
}

static inline float br_m_cosf(float x) {
    if (!br_m_isfinite_f32(x)) return x - x;
    const double xd = (double)x;
    const double inv_pio2 = 0.636619772367581343075535053490057448;
    const double pio2_hi  = 1.57079632673412561417;
    const double pio2_lo  = 6.07710050650619224932e-11;
    const double kf = br_m_floor(xd * inv_pio2 + 0.5);
    const int64_t k = (int64_t)kf;
    const double r = (xd - kf * pio2_hi) - kf * pio2_lo;
    const double r2 = r * r;
    const int q = (int)(k & 3);
    if (q == 0) return (float)br_m_cos_poly(r2);
    if (q == 1) return (float)(-br_m_sin_poly(r, r2));
    if (q == 2) return (float)(-br_m_cos_poly(r2));
    return (float)br_m_sin_poly(r, r2);
}

static inline float br_m_exp_d_to_f32(double xd) {
    if (!br_m_isfinite_f64(xd)) {
        return (xd > 0.0) ? br_m_u32_to_f32(0x7f800000u) : 0.0f;
    }
    if (xd > 88.7228391116729996) return br_m_u32_to_f32(0x7f800000u);
    if (xd < -104.0) return 0.0f;
    const double log2e  = 1.442695040888963407359924681001892137;
    const double ln2_hi = 0.693147180369123816490;
    const double ln2_lo = 1.90821492927058770002e-10;
    const double kf = br_m_floor(xd * log2e + 0.5);
    const int64_t k = (int64_t)kf;
    const double r = (xd - kf * ln2_hi) - kf * ln2_lo;
    const double p = 1.0 + r * (1.0 + r * (0.5
                   + r * (1.66666666666666657415e-01
                   + r * (4.16666666666666643537e-02
                   + r * (8.33333333333333321769e-03
                   + r * (1.38888888888888894190e-03
                   + r * (1.98412698412698412529e-04
                   + r * (2.48015873015873015661e-05
                   + r * (2.75573192239858925113e-06)))))))));
    const uint64_t scale_u = (uint64_t)(k + 1023) << 52;
    return (float)(p * br_m_u64_to_f64(scale_u));
}

static inline float br_m_expf(float x) {
    return br_m_exp_d_to_f32((double)x);
}

static inline double br_m_log_d(double x) {
    if (x <= 0.0) {
        if (x == 0.0) return br_m_u64_to_f64(0xfff0000000000000ULL);
        return br_m_u64_to_f64(0x7ff8000000000000ULL);
    }
    if (!br_m_isfinite_f64(x)) return x;
    uint64_t bits = br_m_f64_to_u64(x);
    int e = (int)((bits >> 52) & 0x7ffULL) - 1023;
    if (e == -1023) {
        x *= 18014398509481984.0; /* 2^54 */
        bits = br_m_f64_to_u64(x);
        e = (int)((bits >> 52) & 0x7ffULL) - 1023 - 54;
    }
    double m = br_m_u64_to_f64((bits & 0x000fffffffffffffULL) | 0x3ff0000000000000ULL);
    if (m > 1.41421356237309504880) {
        m *= 0.5;
        e += 1;
    }
    const double u = (m - 1.0) / (m + 1.0);
    const double u2 = u * u;
    const double ln_m = 2.0 * u * (1.0 + u2 * (3.33333333333333314830e-01
                      + u2 * (2.00000000000000011102e-01
                      + u2 * (1.42857142857142849213e-01
                      + u2 * (1.11111111111111104943e-01
                      + u2 * (9.09090909090909116141e-02
                      + u2 * (7.69230769230769273470e-02)))))));
    return (double)e * 0.693147180559945309417232121458176568 + ln_m;
}

static inline float br_m_logf(float x) {
    return (float)br_m_log_d((double)x);
}

static inline float br_m_log2f(float x) {
    return (float)(br_m_log_d((double)x) * 1.442695040888963407359924681001892137);
}

static inline float br_m_powf(float a, float b) {
    if (b == 0.0f || a == 1.0f) return 1.0f;
    if (a <= 0.0f) return 0.0f;
    return br_m_exp_d_to_f32((double)b * br_m_log_d((double)a));
}

static inline float br_m_cbrtf(float x) {
    if (x == 0.0f || !br_m_isfinite_f32(x)) return x;
    const double sgn = (x < 0.0f) ? -1.0 : 1.0;
    const double ax = br_m_fabs((double)x);
    const uint32_t bx = br_m_f32_to_u32((float)ax);
    const uint32_t by = bx / 3u + 0x2a517d47u;
    double y = (double)br_m_u32_to_f32(by);
    y = (2.0 * y + ax / (y * y)) * (1.0 / 3.0);
    y = (2.0 * y + ax / (y * y)) * (1.0 / 3.0);
    y = (2.0 * y + ax / (y * y)) * (1.0 / 3.0);
    y = (2.0 * y + ax / (y * y)) * (1.0 / 3.0);
    return (float)(sgn * y);
}

#endif
