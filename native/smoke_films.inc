#ifndef GLEAN_SAID
#define GLEAN_SAID
#include <stddef.h>
#include <stdint.h>
/* with GLEAN_TRUE every number the theorem asks for is looked at, and at the end it says how many were not so */
#ifdef GLEAN_TRUE
#include <stdio.h>
static int64_t glean_asked, glean_wrong;
#define glean_true(c) ((void)(glean_asked++, glean_wrong += !(c)))
static __attribute__((destructor)) void glean_says(void) { fprintf(stderr, "%lld numbers were asked for and %lld of them were wrong\n", (long long)glean_asked, (long long)glean_wrong); }
static inline __attribute__((unused)) uint64_t glean_sum(const void *p, size_t n) {
    const unsigned char *b = (const unsigned char *)p; uint64_t h = 1469598103934665603u;
    for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 1099511628211u;
    return h;
}
#else
#define glean_true(c) ((void)0)
#endif
/* v + e in the m numbers from lo on, for a v that is one of them */
static inline __attribute__((unused)) int32_t glean_round(int32_t v, int32_t e, int32_t lo, int32_t m) {
    v += e % m; v -= m & -(v >= lo + m); v += m & -(v < lo);
    return v;
}
static inline __attribute__((unused)) int64_t glean_rest(int64_t a, int64_t m) { const int64_t r = a % m; return r < 0 ? r + m : r; }
#define GLEAN_SWAP(T, a, b) do { const T s_ = (a); (a) = (b); (b) = s_; } while (0)
/* a mod m and b mod n change places */
#define GLEAN_TRADE(A, a, m, B, b, n) do { \
    const int64_t m_ = (m), n_ = (n), a_ = (a), b_ = (b); int64_t p_, q_; \
    glean_true(m_ > 0 && n_ > 0); \
    const int64_t r_ = glean_rest(a_, m_), s_ = glean_rest(b_, n_); \
    glean_true(!__builtin_mul_overflow((a_ - r_) / m_, n_, &p_) && !__builtin_add_overflow(p_, s_, &p_) && p_ == (A)p_); \
    glean_true(!__builtin_mul_overflow((b_ - s_) / n_, m_, &q_) && !__builtin_add_overflow(q_, r_, &q_) && q_ == (B)q_); \
    p_ = (a_ - r_) / m_ * n_ + s_; q_ = (b_ - s_) / n_ * m_ + r_; \
    (a) = (A)p_; (b) = (B)q_; } while (0)
#endif
static void films_date(const SmokeWorld *w, Scratch *s, int64_t t) {
    {
        births(w, s, t);
        for (int32_t j = 0, end1 = (int32_t)(s->coming); j < end1; j++) {
            {
                const __auto_type i = s->comer[j];
                s->x[0][i] = (int32_t)(((uint32_t)s->x[0][i] + (uint32_t)(s->birth[j].at[0])) & 131071u);
                s->y[0][i] = (int32_t)(((uint32_t)s->y[0][i] + (uint32_t)(s->birth[j].at[1])) & 131071u);
                s->z[0][i] = (int32_t)(((uint32_t)s->z[0][i] + (uint32_t)(s->birth[j].at[2])) & 262143u);
                glean_true((int64_t)(s->birth[j].spin[0]) == (int32_t)(s->birth[j].spin[0])); s->cx[0][i] = (int32_t)glean_round(s->cx[0][i], (s->birth[j].spin[0]), -3936, 7873);
                glean_true((int64_t)(s->birth[j].spin[1]) == (int32_t)(s->birth[j].spin[1])); s->cy[0][i] = (int32_t)glean_round(s->cy[0][i], (s->birth[j].spin[1]), -3936, 7873);
                glean_true((int64_t)(s->birth[j].spin[2]) == (int32_t)(s->birth[j].spin[2])); s->cz[0][i] = (int32_t)glean_round(s->cz[0][i], (s->birth[j].spin[2]), -3936, 7873);
                s->x[1][i] = (int32_t)(((uint32_t)s->x[1][i] + (uint32_t)(s->birth[j].at[0])) & 131071u);
                s->y[1][i] = (int32_t)(((uint32_t)s->y[1][i] + (uint32_t)(s->birth[j].at[1])) & 131071u);
                s->z[1][i] = (int32_t)(((uint32_t)s->z[1][i] + (uint32_t)(s->birth[j].at[2])) & 262143u);
                glean_true((int64_t)(s->birth[j].spin[0]) == (int32_t)(s->birth[j].spin[0])); s->cx[1][i] = (int32_t)glean_round(s->cx[1][i], (s->birth[j].spin[0]), -3936, 7873);
                glean_true((int64_t)(s->birth[j].spin[1]) == (int32_t)(s->birth[j].spin[1])); s->cy[1][i] = (int32_t)glean_round(s->cy[1][i], (s->birth[j].spin[1]), -3936, 7873);
                glean_true((int64_t)(s->birth[j].spin[2]) == (int32_t)(s->birth[j].spin[2])); s->cz[1][i] = (int32_t)glean_round(s->cz[1][i], (s->birth[j].spin[2]), -3936, 7873);
            }
        }
    }
    if (!(t & 1)) {
        {
            wind_of(s, 0, t);
#ifdef GLEAN_TRUE
            const uint64_t saw0 = glean_sum(&s->dx, sizeof(s->dx)) + glean_sum(&s->dy, sizeof(s->dy)) + glean_sum(&s->dz, sizeof(s->dz)) + glean_sum(&s->kx, sizeof(s->kx)) + glean_sum(&s->ky, sizeof(s->ky));
#endif
            for (int32_t q = 0, end1 = (int32_t)(s->walked); q < end1; q++) {
                {
                    const __auto_type i = s->walk[q];
                    s->x[1][i] = (int32_t)(((uint32_t)s->x[1][i] + (uint32_t)(s->dx[i])) & 131071u);
                    s->y[1][i] = (int32_t)(((uint32_t)s->y[1][i] + (uint32_t)(s->dy[i])) & 131071u);
                    s->z[1][i] = (int32_t)(((uint32_t)s->z[1][i] + (uint32_t)(s->dz[i])) & 262143u);
                    glean_true((int64_t)(s->kx[i]) == (int32_t)(s->kx[i])); s->cx[1][i] = (int32_t)glean_round(s->cx[1][i], (s->kx[i]), -3936, 7873);
                    glean_true((int64_t)(s->ky[i]) == (int32_t)(s->ky[i])); s->cy[1][i] = (int32_t)glean_round(s->cy[1][i], (s->ky[i]), -3936, 7873);
                }
            }
#ifdef GLEAN_TRUE
            wind_of(s, 0, t);
            glean_true(saw0 == glean_sum(&s->dx, sizeof(s->dx)) + glean_sum(&s->dy, sizeof(s->dy)) + glean_sum(&s->dz, sizeof(s->dz)) + glean_sum(&s->kx, sizeof(s->kx)) + glean_sum(&s->ky, sizeof(s->ky)));
#endif
        }
    }
    if (t & 1) {
        {
            wind_of(s, 1, t);
#ifdef GLEAN_TRUE
            const uint64_t saw0 = glean_sum(&s->dx, sizeof(s->dx)) + glean_sum(&s->dy, sizeof(s->dy)) + glean_sum(&s->dz, sizeof(s->dz)) + glean_sum(&s->kx, sizeof(s->kx)) + glean_sum(&s->ky, sizeof(s->ky));
#endif
            for (int32_t q = 0, end1 = (int32_t)(s->walked); q < end1; q++) {
                {
                    const __auto_type i = s->walk[q];
                    s->x[0][i] = (int32_t)(((uint32_t)s->x[0][i] + (uint32_t)(s->dx[i])) & 131071u);
                    s->y[0][i] = (int32_t)(((uint32_t)s->y[0][i] + (uint32_t)(s->dy[i])) & 131071u);
                    s->z[0][i] = (int32_t)(((uint32_t)s->z[0][i] + (uint32_t)(s->dz[i])) & 262143u);
                    glean_true((int64_t)(s->kx[i]) == (int32_t)(s->kx[i])); s->cx[0][i] = (int32_t)glean_round(s->cx[0][i], (s->kx[i]), -3936, 7873);
                    glean_true((int64_t)(s->ky[i]) == (int32_t)(s->ky[i])); s->cy[0][i] = (int32_t)glean_round(s->cy[0][i], (s->ky[i]), -3936, 7873);
                }
            }
#ifdef GLEAN_TRUE
            wind_of(s, 1, t);
            glean_true(saw0 == glean_sum(&s->dx, sizeof(s->dx)) + glean_sum(&s->dy, sizeof(s->dy)) + glean_sum(&s->dz, sizeof(s->dz)) + glean_sum(&s->kx, sizeof(s->kx)) + glean_sum(&s->ky, sizeof(s->ky)));
#endif
        }
        {
            turned(s, t);
#ifdef GLEAN_TRUE
            const uint64_t saw0 = glean_sum(&s->turn, sizeof(s->turn));
#endif
            for (int32_t q = 0, end1 = (int32_t)(s->walked); q < end1; q++) {
                {
                    const __auto_type i = s->walk[q];
                    {
                        int32_t d[3] = { 0 };
                        d[0] = (int32_t)((uint32_t)d[0] + (uint32_t)(apart(s->x[0][i], s->x[1][i], 131072)));
                        s->x[0][i] = (int32_t)(((uint32_t)s->x[0][i] - (uint32_t)((s->x[1][i] + d[0]))) & 131071u);
                        s->x[1][i] = (int32_t)(((uint32_t)s->x[1][i] + (uint32_t)(halve(d[0]))) & 131071u);
                        d[1] = (int32_t)((uint32_t)d[1] + (uint32_t)(apart(s->y[0][i], s->y[1][i], 131072)));
                        s->y[0][i] = (int32_t)(((uint32_t)s->y[0][i] - (uint32_t)((s->y[1][i] + d[1]))) & 131071u);
                        s->y[1][i] = (int32_t)(((uint32_t)s->y[1][i] + (uint32_t)(halve(d[1]))) & 131071u);
                        d[2] = (int32_t)((uint32_t)d[2] + (uint32_t)(apart(s->z[0][i], s->z[1][i], 262144)));
                        s->z[0][i] = (int32_t)(((uint32_t)s->z[0][i] - (uint32_t)((s->z[1][i] + d[2]))) & 262143u);
                        s->z[1][i] = (int32_t)(((uint32_t)s->z[1][i] + (uint32_t)(halve(d[2]))) & 262143u);
                        GLEAN_SWAP(int32_t, d[0], d[s->turn.place[0]]);
                        GLEAN_SWAP(int32_t, d[1], d[s->turn.place[1]]);
                        for (int32_t k = 0, end2 = (int32_t)(3); k < end2; k++) {
                            if (s->turn.sign[k]) {
                                d[k] = (int32_t)(0u - (uint32_t)d[k]);
                            }
                        }
                        d[0] = (int32_t)((uint32_t)d[0] - (uint32_t)(s_round((d[1] * s->turn.lean[0]), 10)));
                        d[1] = (int32_t)((uint32_t)d[1] + (uint32_t)(s_round((d[0] * s->turn.rise[0]), 10)));
                        d[0] = (int32_t)((uint32_t)d[0] - (uint32_t)(s_round((d[1] * s->turn.lean[0]), 10)));
                        d[1] = (int32_t)((uint32_t)d[1] - (uint32_t)(s_round((d[2] * s->turn.lean[1]), 10)));
                        d[2] = (int32_t)((uint32_t)d[2] + (uint32_t)(s_round((d[1] * s->turn.rise[1]), 10)));
                        d[1] = (int32_t)((uint32_t)d[1] - (uint32_t)(s_round((d[2] * s->turn.lean[1]), 10)));
                        s->x[1][i] = (int32_t)(((uint32_t)s->x[1][i] - (uint32_t)(halve(d[0]))) & 131071u);
                        s->x[0][i] = (int32_t)(((uint32_t)s->x[0][i] + (uint32_t)((s->x[1][i] + d[0]))) & 131071u);
                        d[0] = (int32_t)((uint32_t)d[0] - (uint32_t)(apart(s->x[0][i], s->x[1][i], 131072)));
                        s->y[1][i] = (int32_t)(((uint32_t)s->y[1][i] - (uint32_t)(halve(d[1]))) & 131071u);
                        s->y[0][i] = (int32_t)(((uint32_t)s->y[0][i] + (uint32_t)((s->y[1][i] + d[1]))) & 131071u);
                        d[1] = (int32_t)((uint32_t)d[1] - (uint32_t)(apart(s->y[0][i], s->y[1][i], 131072)));
                        s->z[1][i] = (int32_t)(((uint32_t)s->z[1][i] - (uint32_t)(halve(d[2]))) & 262143u);
                        s->z[0][i] = (int32_t)(((uint32_t)s->z[0][i] + (uint32_t)((s->z[1][i] + d[2]))) & 262143u);
                        d[2] = (int32_t)((uint32_t)d[2] - (uint32_t)(apart(s->z[0][i], s->z[1][i], 262144)));
                        glean_true(d[0] == 0);
                        glean_true(d[1] == 0);
                        glean_true(d[2] == 0);
                    }
                }
            }
#ifdef GLEAN_TRUE
            turned(s, t);
            glean_true(saw0 == glean_sum(&s->turn, sizeof(s->turn)));
#endif
        }
    }
}
static void films_date_back(const SmokeWorld *w, Scratch *s, int64_t t) {
    if (t & 1) {
        {
            turned(s, t);
#ifdef GLEAN_TRUE
            const uint64_t saw0 = glean_sum(&s->turn, sizeof(s->turn));
#endif
            for (int32_t q = (int32_t)(s->walked); q-- > 0;) {
                {
                    const __auto_type i = s->walk[q];
                    {
                        int32_t d[3] = { 0 };
                        d[2] = (int32_t)((uint32_t)d[2] + (uint32_t)(apart(s->z[0][i], s->z[1][i], 262144)));
                        s->z[0][i] = (int32_t)(((uint32_t)s->z[0][i] - (uint32_t)((s->z[1][i] + d[2]))) & 262143u);
                        s->z[1][i] = (int32_t)(((uint32_t)s->z[1][i] + (uint32_t)(halve(d[2]))) & 262143u);
                        d[1] = (int32_t)((uint32_t)d[1] + (uint32_t)(apart(s->y[0][i], s->y[1][i], 131072)));
                        s->y[0][i] = (int32_t)(((uint32_t)s->y[0][i] - (uint32_t)((s->y[1][i] + d[1]))) & 131071u);
                        s->y[1][i] = (int32_t)(((uint32_t)s->y[1][i] + (uint32_t)(halve(d[1]))) & 131071u);
                        d[0] = (int32_t)((uint32_t)d[0] + (uint32_t)(apart(s->x[0][i], s->x[1][i], 131072)));
                        s->x[0][i] = (int32_t)(((uint32_t)s->x[0][i] - (uint32_t)((s->x[1][i] + d[0]))) & 131071u);
                        s->x[1][i] = (int32_t)(((uint32_t)s->x[1][i] + (uint32_t)(halve(d[0]))) & 131071u);
                        d[1] = (int32_t)((uint32_t)d[1] + (uint32_t)(s_round((d[2] * s->turn.lean[1]), 10)));
                        d[2] = (int32_t)((uint32_t)d[2] - (uint32_t)(s_round((d[1] * s->turn.rise[1]), 10)));
                        d[1] = (int32_t)((uint32_t)d[1] + (uint32_t)(s_round((d[2] * s->turn.lean[1]), 10)));
                        d[0] = (int32_t)((uint32_t)d[0] + (uint32_t)(s_round((d[1] * s->turn.lean[0]), 10)));
                        d[1] = (int32_t)((uint32_t)d[1] - (uint32_t)(s_round((d[0] * s->turn.rise[0]), 10)));
                        d[0] = (int32_t)((uint32_t)d[0] + (uint32_t)(s_round((d[1] * s->turn.lean[0]), 10)));
                        for (int32_t k = (int32_t)(3); k-- > 0;) {
                            if (s->turn.sign[k]) {
                                d[k] = (int32_t)(0u - (uint32_t)d[k]);
                            }
                        }
                        GLEAN_SWAP(int32_t, d[1], d[s->turn.place[1]]);
                        GLEAN_SWAP(int32_t, d[0], d[s->turn.place[0]]);
                        s->z[1][i] = (int32_t)(((uint32_t)s->z[1][i] - (uint32_t)(halve(d[2]))) & 262143u);
                        s->z[0][i] = (int32_t)(((uint32_t)s->z[0][i] + (uint32_t)((s->z[1][i] + d[2]))) & 262143u);
                        d[2] = (int32_t)((uint32_t)d[2] - (uint32_t)(apart(s->z[0][i], s->z[1][i], 262144)));
                        s->y[1][i] = (int32_t)(((uint32_t)s->y[1][i] - (uint32_t)(halve(d[1]))) & 131071u);
                        s->y[0][i] = (int32_t)(((uint32_t)s->y[0][i] + (uint32_t)((s->y[1][i] + d[1]))) & 131071u);
                        d[1] = (int32_t)((uint32_t)d[1] - (uint32_t)(apart(s->y[0][i], s->y[1][i], 131072)));
                        s->x[1][i] = (int32_t)(((uint32_t)s->x[1][i] - (uint32_t)(halve(d[0]))) & 131071u);
                        s->x[0][i] = (int32_t)(((uint32_t)s->x[0][i] + (uint32_t)((s->x[1][i] + d[0]))) & 131071u);
                        d[0] = (int32_t)((uint32_t)d[0] - (uint32_t)(apart(s->x[0][i], s->x[1][i], 131072)));
                        glean_true(d[0] == 0);
                        glean_true(d[1] == 0);
                        glean_true(d[2] == 0);
                    }
                }
            }
#ifdef GLEAN_TRUE
            turned(s, t);
            glean_true(saw0 == glean_sum(&s->turn, sizeof(s->turn)));
#endif
        }
        {
            wind_of(s, 1, t);
#ifdef GLEAN_TRUE
            const uint64_t saw0 = glean_sum(&s->dx, sizeof(s->dx)) + glean_sum(&s->dy, sizeof(s->dy)) + glean_sum(&s->dz, sizeof(s->dz)) + glean_sum(&s->kx, sizeof(s->kx)) + glean_sum(&s->ky, sizeof(s->ky));
#endif
            for (int32_t q = (int32_t)(s->walked); q-- > 0;) {
                {
                    const __auto_type i = s->walk[q];
                    glean_true((int64_t)(s->ky[i]) == (int32_t)(s->ky[i])); s->cy[0][i] = (int32_t)glean_round(s->cy[0][i], -(s->ky[i]), -3936, 7873);
                    glean_true((int64_t)(s->kx[i]) == (int32_t)(s->kx[i])); s->cx[0][i] = (int32_t)glean_round(s->cx[0][i], -(s->kx[i]), -3936, 7873);
                    s->z[0][i] = (int32_t)(((uint32_t)s->z[0][i] - (uint32_t)(s->dz[i])) & 262143u);
                    s->y[0][i] = (int32_t)(((uint32_t)s->y[0][i] - (uint32_t)(s->dy[i])) & 131071u);
                    s->x[0][i] = (int32_t)(((uint32_t)s->x[0][i] - (uint32_t)(s->dx[i])) & 131071u);
                }
            }
#ifdef GLEAN_TRUE
            wind_of(s, 1, t);
            glean_true(saw0 == glean_sum(&s->dx, sizeof(s->dx)) + glean_sum(&s->dy, sizeof(s->dy)) + glean_sum(&s->dz, sizeof(s->dz)) + glean_sum(&s->kx, sizeof(s->kx)) + glean_sum(&s->ky, sizeof(s->ky)));
#endif
        }
    }
    if (!(t & 1)) {
        {
            wind_of(s, 0, t);
#ifdef GLEAN_TRUE
            const uint64_t saw0 = glean_sum(&s->dx, sizeof(s->dx)) + glean_sum(&s->dy, sizeof(s->dy)) + glean_sum(&s->dz, sizeof(s->dz)) + glean_sum(&s->kx, sizeof(s->kx)) + glean_sum(&s->ky, sizeof(s->ky));
#endif
            for (int32_t q = (int32_t)(s->walked); q-- > 0;) {
                {
                    const __auto_type i = s->walk[q];
                    glean_true((int64_t)(s->ky[i]) == (int32_t)(s->ky[i])); s->cy[1][i] = (int32_t)glean_round(s->cy[1][i], -(s->ky[i]), -3936, 7873);
                    glean_true((int64_t)(s->kx[i]) == (int32_t)(s->kx[i])); s->cx[1][i] = (int32_t)glean_round(s->cx[1][i], -(s->kx[i]), -3936, 7873);
                    s->z[1][i] = (int32_t)(((uint32_t)s->z[1][i] - (uint32_t)(s->dz[i])) & 262143u);
                    s->y[1][i] = (int32_t)(((uint32_t)s->y[1][i] - (uint32_t)(s->dy[i])) & 131071u);
                    s->x[1][i] = (int32_t)(((uint32_t)s->x[1][i] - (uint32_t)(s->dx[i])) & 131071u);
                }
            }
#ifdef GLEAN_TRUE
            wind_of(s, 0, t);
            glean_true(saw0 == glean_sum(&s->dx, sizeof(s->dx)) + glean_sum(&s->dy, sizeof(s->dy)) + glean_sum(&s->dz, sizeof(s->dz)) + glean_sum(&s->kx, sizeof(s->kx)) + glean_sum(&s->ky, sizeof(s->ky)));
#endif
        }
    }
    {
        births(w, s, t);
        for (int32_t j = (int32_t)(s->coming); j-- > 0;) {
            {
                const __auto_type i = s->comer[j];
                glean_true((int64_t)(s->birth[j].spin[2]) == (int32_t)(s->birth[j].spin[2])); s->cz[1][i] = (int32_t)glean_round(s->cz[1][i], -(s->birth[j].spin[2]), -3936, 7873);
                glean_true((int64_t)(s->birth[j].spin[1]) == (int32_t)(s->birth[j].spin[1])); s->cy[1][i] = (int32_t)glean_round(s->cy[1][i], -(s->birth[j].spin[1]), -3936, 7873);
                glean_true((int64_t)(s->birth[j].spin[0]) == (int32_t)(s->birth[j].spin[0])); s->cx[1][i] = (int32_t)glean_round(s->cx[1][i], -(s->birth[j].spin[0]), -3936, 7873);
                s->z[1][i] = (int32_t)(((uint32_t)s->z[1][i] - (uint32_t)(s->birth[j].at[2])) & 262143u);
                s->y[1][i] = (int32_t)(((uint32_t)s->y[1][i] - (uint32_t)(s->birth[j].at[1])) & 131071u);
                s->x[1][i] = (int32_t)(((uint32_t)s->x[1][i] - (uint32_t)(s->birth[j].at[0])) & 131071u);
                glean_true((int64_t)(s->birth[j].spin[2]) == (int32_t)(s->birth[j].spin[2])); s->cz[0][i] = (int32_t)glean_round(s->cz[0][i], -(s->birth[j].spin[2]), -3936, 7873);
                glean_true((int64_t)(s->birth[j].spin[1]) == (int32_t)(s->birth[j].spin[1])); s->cy[0][i] = (int32_t)glean_round(s->cy[0][i], -(s->birth[j].spin[1]), -3936, 7873);
                glean_true((int64_t)(s->birth[j].spin[0]) == (int32_t)(s->birth[j].spin[0])); s->cx[0][i] = (int32_t)glean_round(s->cx[0][i], -(s->birth[j].spin[0]), -3936, 7873);
                s->z[0][i] = (int32_t)(((uint32_t)s->z[0][i] - (uint32_t)(s->birth[j].at[2])) & 262143u);
                s->y[0][i] = (int32_t)(((uint32_t)s->y[0][i] - (uint32_t)(s->birth[j].at[1])) & 131071u);
                s->x[0][i] = (int32_t)(((uint32_t)s->x[0][i] - (uint32_t)(s->birth[j].at[0])) & 131071u);
            }
        }
    }
}
