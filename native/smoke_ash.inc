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
static void ash_date(SmokeAsh *a, const SmokeSkin *s, const SmokePlan *p, int64_t t) {
    {
        int32_t cut[1] = { 0 };
        {
            breaks(p, a, t);
            cut[0] = (int32_t)((uint32_t)cut[0] + (uint32_t)(M.broken));
        }
        if (cut[0]) {
            {
                parts(a, s, p, t, cut[0]);
#ifdef GLEAN_TRUE
                const uint64_t saw0 = glean_sum(&M.leaves, sizeof(M.leaves));
#endif
                for (int32_t j = 0, end1 = (int32_t)((s->pieces + SMOKE_LUMPS)); j < end1; j++) {
                    {
                        const __auto_type b = body_of(s, j);
                        {
                            const int64_t now2 = t;
                            glean_true(now2 != -1 && (int32_t)now2 == now2 && a->fell[b] != now2);
                            if (a->fell[b] == -1 && M.leaves[b]) {
                                a->fell[b] = (int32_t)now2;
                                for (int32_t g = 0, end3 = (int32_t)(3); g < end3; g++) {
                                    for (int32_t c = 0, end4 = (int32_t)(3); c < end4; c++) {
                                        a->body[b].x[g][c] = (int32_t)((uint32_t)a->body[b].x[g][c] + (uint32_t)(M.stood[b][g][c]));
                                        a->body[b].v[g][c] = (int32_t)((uint32_t)a->body[b].v[g][c] + (uint32_t)(M.thrown[b][g][c]));
                                    }
                                }
                            }
                        }
                    }
                }
#ifdef GLEAN_TRUE
                parts(a, s, p, t, cut[0]);
                glean_true(saw0 == glean_sum(&M.leaves, sizeof(M.leaves)));
#endif
            }
            a->fall[a->falls].top = (int32_t)((uint32_t)a->fall[a->falls].top + (uint32_t)(a->top));
            a->fall[a->falls].date = (int64_t)((uint64_t)a->fall[a->falls].date + (uint64_t)(t));
            a->top = (int32_t)((uint32_t)a->top + (uint32_t)((cut[0] - a->fall[a->falls].top)));
            a->falls = (int32_t)((uint32_t)a->falls + (uint32_t)(1));
        }
        {
            broke_at(a, t);
            cut[0] = (int32_t)((uint32_t)cut[0] - (uint32_t)(M.broken));
        }
        glean_true(cut[0] == 0);
    }
    {
        wakes(a, s, t);
        for (int32_t e = 0, end1 = (int32_t)(4); e < end1; e++) {
            {
                pushes(a, s, p, t, ((t * 4) + e) + 1);
#ifdef GLEAN_TRUE
                const uint64_t saw2 = glean_sum(&M.push, sizeof(M.push)) + glean_sum(&M.on, sizeof(M.on));
#endif
                for (int32_t k = 0, end3 = (int32_t)(M.n); k < end3; k++) {
                    {
                        const __auto_type b = M.awake[k];
                        for (int32_t g = 0, end4 = (int32_t)(3); g < end4; g++) {
                            for (int32_t c = 0, end5 = (int32_t)(3); c < end5; c++) {
                                a->body[b].v[g][c] = (int32_t)((uint32_t)a->body[b].v[g][c] + (uint32_t)(M.push[b][g][c]));
                            }
                            {
                                const int64_t now5 = ((((t - a->fell[b]) * 4) + e) + 1);
                                glean_true(now5 != 0 && (uint16_t)now5 == now5 && a->body[b].met[g] != now5);
                                if (a->body[b].met[g] == 0 && (M.on[b][g] & 1)) {
                                    a->body[b].met[g] = (uint16_t)now5;
                                    GLEAN_TRADE(int32_t, a->body[b].v[g][0], 2, int64_t, a->body[b].heat[g][0], 1);
                                    GLEAN_TRADE(int32_t, a->body[b].v[g][1], 2, int64_t, a->body[b].heat[g][1], 1);
                                    GLEAN_TRADE(int32_t, a->body[b].v[g][2], 2, int64_t, a->body[b].heat[g][2], 1);
                                    GLEAN_TRADE(int32_t, a->body[b].v[g][2], 2, int64_t, a->body[b].heat[g][2], 1);
                                    a->body[b].v[g][2] = (int32_t)(0u - (uint32_t)a->body[b].v[g][2]);
                                }
                            }
                            {
                                const __auto_type slow = (M.on[b][g] ? 4 : M.air[b]);
                                if (e == 3) {
                                    for (int32_t c = 0, end5 = (int32_t)(3); c < end5; c++) {
                                        GLEAN_TRADE(int32_t, a->body[b].v[g][c], slow, int64_t, a->body[b].heat[g][c], (slow - 1));
                                    }
                                }
                            }
                        }
                    }
                }
#ifdef GLEAN_TRUE
                pushes(a, s, p, t, ((t * 4) + e) + 1);
                glean_true(saw2 == glean_sum(&M.push, sizeof(M.push)) + glean_sum(&M.on, sizeof(M.on)));
#endif
            }
            for (int32_t k = 0, end2 = (int32_t)(M.n); k < end2; k++) {
                {
                    const __auto_type b = M.awake[k];
                    for (int32_t g = 0, end3 = (int32_t)(3); g < end3; g++) {
                        for (int32_t c = 0, end4 = (int32_t)(3); c < end4; c++) {
                            a->body[b].x[g][c] = (int32_t)((uint32_t)a->body[b].x[g][c] + (uint32_t)(a->body[b].v[g][c]));
                        }
                    }
                }
            }
        }
    }
}
static void ash_date_back(SmokeAsh *a, const SmokeSkin *s, const SmokePlan *p, int64_t t) {
    {
        wakes(a, s, t);
        for (int32_t e = (int32_t)(4); e-- > 0;) {
            for (int32_t k = (int32_t)(M.n); k-- > 0;) {
                {
                    const __auto_type b = M.awake[k];
                    for (int32_t g = (int32_t)(3); g-- > 0;) {
                        for (int32_t c = (int32_t)(3); c-- > 0;) {
                            a->body[b].x[g][c] = (int32_t)((uint32_t)a->body[b].x[g][c] - (uint32_t)(a->body[b].v[g][c]));
                        }
                    }
                }
            }
            {
                pushes(a, s, p, t, ((t * 4) + e) + 1);
#ifdef GLEAN_TRUE
                const uint64_t saw2 = glean_sum(&M.push, sizeof(M.push)) + glean_sum(&M.on, sizeof(M.on));
#endif
                for (int32_t k = (int32_t)(M.n); k-- > 0;) {
                    {
                        const __auto_type b = M.awake[k];
                        for (int32_t g = (int32_t)(3); g-- > 0;) {
                            {
                                const __auto_type slow = (M.on[b][g] ? 4 : M.air[b]);
                                if (e == 3) {
                                    for (int32_t c = (int32_t)(3); c-- > 0;) {
                                        GLEAN_TRADE(int32_t, a->body[b].v[g][c], (slow - 1), int64_t, a->body[b].heat[g][c], slow);
                                    }
                                }
                            }
                            if (a->body[b].met[g] == (uint16_t)(((((t - a->fell[b]) * 4) + e) + 1))) {
                                a->body[b].v[g][2] = (int32_t)(0u - (uint32_t)a->body[b].v[g][2]);
                                GLEAN_TRADE(int32_t, a->body[b].v[g][2], 1, int64_t, a->body[b].heat[g][2], 2);
                                GLEAN_TRADE(int32_t, a->body[b].v[g][2], 1, int64_t, a->body[b].heat[g][2], 2);
                                GLEAN_TRADE(int32_t, a->body[b].v[g][1], 1, int64_t, a->body[b].heat[g][1], 2);
                                GLEAN_TRADE(int32_t, a->body[b].v[g][0], 1, int64_t, a->body[b].heat[g][0], 2);
                                a->body[b].met[g] = 0;
                                glean_true((M.on[b][g] & 1));
                            } else glean_true(!(a->body[b].met[g] == 0 && (M.on[b][g] & 1)));
                            for (int32_t c = (int32_t)(3); c-- > 0;) {
                                a->body[b].v[g][c] = (int32_t)((uint32_t)a->body[b].v[g][c] - (uint32_t)(M.push[b][g][c]));
                            }
                        }
                    }
                }
#ifdef GLEAN_TRUE
                pushes(a, s, p, t, ((t * 4) + e) + 1);
                glean_true(saw2 == glean_sum(&M.push, sizeof(M.push)) + glean_sum(&M.on, sizeof(M.on)));
#endif
            }
        }
    }
    {
        int32_t cut[1] = { 0 };
        {
            broke_at(a, t);
            cut[0] = (int32_t)((uint32_t)cut[0] + (uint32_t)(M.broken));
        }
        if (cut[0]) {
            a->falls = (int32_t)((uint32_t)a->falls - (uint32_t)(1));
            a->top = (int32_t)((uint32_t)a->top - (uint32_t)((cut[0] - a->fall[a->falls].top)));
            a->fall[a->falls].date = (int64_t)((uint64_t)a->fall[a->falls].date - (uint64_t)(t));
            a->fall[a->falls].top = (int32_t)((uint32_t)a->fall[a->falls].top - (uint32_t)(a->top));
            {
                parts(a, s, p, t, cut[0]);
#ifdef GLEAN_TRUE
                const uint64_t saw0 = glean_sum(&M.leaves, sizeof(M.leaves));
#endif
                for (int32_t j = (int32_t)((s->pieces + SMOKE_LUMPS)); j-- > 0;) {
                    {
                        const __auto_type b = body_of(s, j);
                        if (a->fell[b] == (int32_t)(t)) {
                            for (int32_t g = (int32_t)(3); g-- > 0;) {
                                for (int32_t c = (int32_t)(3); c-- > 0;) {
                                    a->body[b].v[g][c] = (int32_t)((uint32_t)a->body[b].v[g][c] - (uint32_t)(M.thrown[b][g][c]));
                                    a->body[b].x[g][c] = (int32_t)((uint32_t)a->body[b].x[g][c] - (uint32_t)(M.stood[b][g][c]));
                                }
                            }
                            a->fell[b] = -1;
                            glean_true(M.leaves[b]);
                        } else glean_true(!(a->fell[b] == -1 && M.leaves[b]));
                    }
                }
#ifdef GLEAN_TRUE
                parts(a, s, p, t, cut[0]);
                glean_true(saw0 == glean_sum(&M.leaves, sizeof(M.leaves)));
#endif
            }
        }
        {
            breaks(p, a, t);
            cut[0] = (int32_t)((uint32_t)cut[0] - (uint32_t)(M.broken));
        }
        glean_true(cut[0] == 0);
    }
}
