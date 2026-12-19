#ifndef SOFTSPACE_BEACH_SHIM_MATH_H
#define SOFTSPACE_BEACH_SHIM_MATH_H

#include "br_math.h"

static inline float sqrtf(float x) { return br_m_sqrtf(x); }
static inline float floorf(float x) { return br_m_floorf(x); }
static inline float fabsf(float x) { return br_m_fabsf(x); }
static inline double fabs(double x) { return br_m_fabs(x); }
static inline float sinf(float x) { return br_m_sinf(x); }
static inline float cosf(float x) { return br_m_cosf(x); }
static inline float expf(float x) { return br_m_expf(x); }
static inline float logf(float x) { return br_m_logf(x); }
static inline float log2f(float x) { return br_m_log2f(x); }
static inline float powf(float a, float b) { return br_m_powf(a, b); }
static inline float cbrtf(float x) { return br_m_cbrtf(x); }

#ifdef __cplusplus
static inline int isfinite(float x) { return br_m_isfinite_f32(x); }
static inline int isfinite(double x) { return br_m_isfinite_f64(x); }
#else
#define isfinite(x) (sizeof(x) == sizeof(float) ? br_m_isfinite_f32((float)(x)) : br_m_isfinite_f64((double)(x)))
#endif

#endif
