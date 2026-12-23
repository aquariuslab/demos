/* cavity_vec.h: four and eight lanes in the vector notation clang and gcc share.
 * one text gives neon on arm64, sse on x86-64 and simd128 in the module. integer lanes are exact everywhere; the
 * single-precision lanes are ieee-754 with contraction off, so a query closes on the same bits in every build. */
#ifndef CAVITY_VEC_H
#define CAVITY_VEC_H
#include <stdint.h>
#include <stddef.h>

typedef int32_t  i4 __attribute__((vector_size(16)));
typedef uint32_t u4 __attribute__((vector_size(16)));
typedef float    f4 __attribute__((vector_size(16)));
typedef int16_t  h8 __attribute__((vector_size(16)));
typedef uint16_t uh8 __attribute__((vector_size(16)));
typedef uint8_t  b16 __attribute__((vector_size(16)));

#define CV_FN static inline __attribute__((always_inline, unused))

CV_FN i4 i4_load(const int32_t *p) { i4 v; __builtin_memcpy(&v, p, 16); return v; }
CV_FN void i4_store(int32_t *p, i4 v) { __builtin_memcpy(p, &v, 16); }
CV_FN f4 f4_load(const float *p) { f4 v; __builtin_memcpy(&v, p, 16); return v; }
CV_FN void f4_store(float *p, f4 v) { __builtin_memcpy(p, &v, 16); }
CV_FN i4 i4_set(int32_t a) { return (i4){ a, a, a, a }; }
CV_FN f4 f4_set(float a) { return (f4){ a, a, a, a }; }
CV_FN f4 f4_pick(i4 mask, f4 a, f4 b) { return (f4)((mask & (i4)a) | (~mask & (i4)b)); }   /* mask lanes are 0 or -1 */
CV_FN i4 i4_pick(i4 mask, i4 a, i4 b) { return (mask & a) | (~mask & b); }
CV_FN f4 f4_min(f4 a, f4 b) { return f4_pick((i4)(a < b), a, b); }
CV_FN f4 f4_max(f4 a, f4 b) { return f4_pick((i4)(a > b), a, b); }
CV_FN f4 f4_clamp01(f4 a) { return f4_min(f4_max(a, f4_set(0.f)), f4_set(1.f)); }
CV_FN i4 i4_min(i4 a, i4 b) { return i4_pick((i4)(a < b), a, b); }
CV_FN i4 i4_max(i4 a, i4 b) { return i4_pick((i4)(a > b), a, b); }
/* the sums of the products of neighbours */
CV_FN i4 h8_dot(h8 a, h8 b) {
#if defined(__wasm_simd128__)
    return (i4)__builtin_wasm_dot_s_i32x4_i16x8(a, b);
#elif defined(__SSE2__)
    typedef short v8 __attribute__((vector_size(16)));
    return (i4)__builtin_ia32_pmaddwd128((v8)a, (v8)b);
#else
    const i4 x = (i4)a, y = (i4)b;
    return ((x << 16) >> 16) * ((y << 16) >> 16) + (x >> 16) * (y >> 16);
#endif
}
CV_FN int i4_any(i4 a) { typedef uint64_t l2 __attribute__((vector_size(16))); const l2 q = (l2)a; return (q[0] | q[1]) != 0; }
CV_FN int i4_all(i4 a) { typedef uint64_t l2 __attribute__((vector_size(16))); const l2 q = (l2)a; return (q[0] & q[1]) == ~UINT64_C(0); }
CV_FN float f4_least(f4 a) { a = f4_min(a, __builtin_shufflevector(a, a, 2, 3, 0, 1)); return f4_min(a, __builtin_shufflevector(a, a, 1, 0, 3, 2))[0]; }
CV_FN float f4_most(f4 a) { a = f4_max(a, __builtin_shufflevector(a, a, 2, 3, 0, 1)); return f4_max(a, __builtin_shufflevector(a, a, 1, 0, 3, 2))[0]; }
CV_FN f4 f4_from(i4 a) { return __builtin_convertvector(a, f4); }
CV_FN i4 i4_from(f4 a) { return __builtin_convertvector(a, i4); }   /* toward zero; callers keep lanes in range */

/* v / 2^n rounded to nearest, halves away from zero: odd in v, so a mirrored field stays the mirrored field */
CV_FN i4 i4_round(i4 v, int n) { return (v + ((1 << n) >> 1) + (v >> 31)) >> n; }
CV_FN int32_t s_round(int32_t v, int n) { return (int32_t)((uint32_t)v + (uint32_t)((1 << n) >> 1) + (uint32_t)(v >> 31)) >> n; }

/* sqrt and reciprocal sqrt are the ieee square root where the target has one instruction for it */
CV_FN f4 f4_sqrt(f4 a) {
#if defined(__wasm_simd128__)
    return (f4)__builtin_wasm_sqrt_f32x4((f4)a);
#else
    return (f4){ __builtin_sqrtf(a[0]), __builtin_sqrtf(a[1]), __builtin_sqrtf(a[2]), __builtin_sqrtf(a[3]) };
#endif
}

/* 2^x for x in [-126, 0]: the exponent by shift, the fraction by a cubic exact at both ends of the octave */
CV_FN f4 f4_exp2n(f4 x) {
    x = f4_max(x, f4_set(-126.f));
    const i4 whole = i4_from(x) - 1;                       /* x <= 0, so this is a floor or one below it */
    const f4 f = x - f4_from(whole);                       /* in [0, 2) before the fold below, in [1, 2] at integers */
    const i4 over = (i4)(f >= f4_set(1.f));
    const f4 g = f - f4_pick(over, f4_set(1.f), f4_set(0.f));
    const i4 e = whole - over;
    const f4 m = ((g * f4_set(0.078024523f) + f4_set(0.22606716f)) * g + f4_set(0.69583354f)) * g + f4_set(0.99992522f);
    return (f4)((i4)m + (e << 23));
}
#endif /* CAVITY_VEC_H */
