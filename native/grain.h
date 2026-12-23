/* grain.h: grains on the glass.
 *
 * a grain is a small flat piece of matter: a place, a frame and how far it reaches along it. there are no triangles and
 * nothing joins one grain to the next but contact. every observer asks at four places in itself which grain is nearest, so
 * an edge is as smooth as the light would leave it. a place is given as the lens has it: right, up and ahead. */
#ifndef GRAIN_H
#define GRAIN_H
#include "cavity_vec.h"

typedef struct { float p[3], n[3], a[3], b[3], u, v, s; uint32_t tag; } Grain;               /* 64 bytes: place, face, two ways along it, its address in its sheet, how far it has burnt, what it is */
typedef struct {
    float   F, cx, cy;                                    /* the lens: a length ahead of it, and its middle */
    int32_t w, x0, x1, y0, y1, row0, row1;                /* the length of its rows; the columns and rows that are asked; the rows that are kept */
    f4      *near_; i4 *who;                              /* one over the depth of the nearest at each of the four, and which grain it is */
    Grain   *grain; int32_t *held; int32_t grains, most;   /* and where each keeps the light that falls on it, 0 until it is asked */
} GrainGlass;

static const f4 GRAIN_X = { 0.375f, 0.875f, 0.125f, 0.625f }, GRAIN_Y = { 0.125f, 0.375f, 0.625f, 0.875f };

/* whether any row that is asked lies between two heights of the glass. what is not shown is never worked out */
static __attribute__((unused)) int grain_mine(const GrainGlass *G, float y0, float y1) { return y1 >= (float)G->y0 && y0 < (float)G->y1; }
/* lays a grain that reaches half as far as wide along a and tall along b. its face is turned to the lens. */
static __attribute__((unused)) void grain_lay(GrainGlass *G, const Grain *g, float wide, float tall) {
    const float *p = g->p, *n = g->n, *a = g->a, *b = g->b, F = G->F, iF = 1.f / F;
    /* its corners on the glass, and the columns and rows that have a place between them */
    const f4 s = (f4){ -1.f, 1.f, -1.f, 1.f } * f4_set(wide), t = (f4){ -1.f, -1.f, 1.f, 1.f } * f4_set(tall), Z = f4_set(p[2]) + s * f4_set(a[2]) + t * f4_set(b[2]);
    if (f4_least(Z) < 0.03f) return;
    const f4 iz = f4_set(F) / Z, X = f4_set(G->cx) + (f4_set(p[0]) + s * f4_set(a[0]) + t * f4_set(b[0])) * iz, Y = f4_set(G->cy) - (f4_set(p[1]) + s * f4_set(a[1]) + t * f4_set(b[1])) * iz;
    const float x0 = f4_least(X) + 0.12f, x1 = f4_most(X) - 0.12f, y0 = f4_least(Y) + 0.12f, y1 = f4_most(Y) - 0.12f;
    if (!(x1 > (float)G->x0 && x0 < (float)G->x1 && y1 > (float)G->y0 && y0 < (float)G->y1)) return;
    /* it is laid over all of its columns, whatever part of them is asked, so that every place finds the same however it is asked */
    const int32_t xa = x0 > 0.f ? (int32_t)x0 : 0, xb = x1 < (float)G->w ? (int32_t)x1 + 1 : G->w, ya = y0 > (float)G->row0 ? (int32_t)y0 : G->row0, yb = y1 < (float)G->row1 ? (int32_t)y1 + 1 : G->row1;
    const float pn = p[0] * n[0] + p[1] * n[1] + p[2] * n[2];
    if (xa >= xb || ya >= yb || pn > -1e-7f || G->grains == G->most) return;
    /* one over its depth, and how far inside each of its four sides, are planes over the glass */
    const float in = 1.f / pn, pa = p[0] * a[0] + p[1] * a[1] + p[2] * a[2], pb = p[0] * b[0] + p[1] * b[1] + p[2] * b[2];
    const f4 k = (f4){ wide - pa, wide + pa, tall - pb, tall + pb } * f4_set(in), ex = ((f4){ a[0], -a[0], b[0], -b[0] } + f4_set(n[0]) * k) * f4_set(iF), ey = ((f4){ a[1], -a[1], b[1], -b[1] } + f4_set(n[1]) * k) * f4_set(-iF);
    const float zx = n[0] * in * iF, zy = -n[1] * in * iF, dx = (float)xa - G->cx, dy = (float)ya - G->cy;
    f4 e = (f4){ a[2], -a[2], b[2], -b[2] } + f4_set(n[2]) * k + ex * f4_set(dx) + ey * f4_set(dy);              /* at the corner of the first observer */
    const f4 z_ = f4_set(zx), e0_ = f4_set(ex[0]), e1_ = f4_set(ex[1]), e2_ = f4_set(ex[2]), e3_ = f4_set(ex[3]), zd = f4_set(zy), d0 = f4_set(ey[0]), d1 = f4_set(ey[1]), d2 = f4_set(ey[2]), d3 = f4_set(ey[3]);
    f4 z0 = f4_set(n[2] * in + zx * dx + zy * dy) + GRAIN_X * z_ + GRAIN_Y * zd, r0 = f4_set(e[0]) + GRAIN_X * e0_ + GRAIN_Y * d0, r1 = f4_set(e[1]) + GRAIN_X * e1_ + GRAIN_Y * d1, r2 = f4_set(e[2]) + GRAIN_X * e2_ + GRAIN_Y * d2, r3 = f4_set(e[3]) + GRAIN_X * e3_ + GRAIN_Y * d3;
    /* a wide one is asked only near its sides: between them all of it is there */
    const int spans = xb - xa > 6; const i4 rises = ~((i4)ex >> 31), sign = i4_set(INT32_MIN); const f4 none = f4_set(1e9f), least = f4_set(1e-12f);
    f4 over = none, half = none;
    if (spans) { const f4 ax = (f4)((i4)ex & ~sign), ay = (f4)((i4)ey & ~sign); over = f4_set(-1.f) / (f4)((i4)f4_max(ax, least) | ((i4)ex & sign)); half = f4_set(0.375f) * (ax + ay) * (f4)((i4)over & ~sign); e += f4_set(0.5f) * (ex + ey); }
    const i4 me = i4_set(G->grains); const int32_t wide_ = xb - xa; int any = 0;
    f4 *at = G->near_ + (int64_t)(ya - G->row0) * G->w + xa; i4 *who = G->who + (int64_t)(ya - G->row0) * G->w + xa;
#define ASK(from, to) do { \
        const f4 by = f4_set((float)(from)); f4 z = z0 + by * z_, u0 = r0 + by * e0_, u1 = r1 + by * e1_, u2 = r2 + by * e2_, u3 = r3 + by * e3_; \
        for (int32_t x = (from), x_ = (to); x < x_; x++) { \
            const i4 on = ~(((i4)u0 | (i4)u1 | (i4)u2 | (i4)u3) >> 31) & (i4)(z > at[x]); \
            if (i4_any(on)) { at[x] = f4_pick(on, z, at[x]); who[x] = i4_pick(on, me, who[x]); any = 1; } \
            z += z_; u0 += e0_; u1 += e1_; u2 += e2_; u3 += e3_; \
        } } while (0)
    for (int32_t y = ya; y < yb; y++, at += G->w, who += G->w, z0 += zd, r0 += d0, r1 += d1, r2 += d2, r3 += d3) {
        if (!spans) { ASK(0, wide_); continue; }
        const f4 c = e * over, nearer = c - half, farther = c + half;                             /* where each side crosses the row, and how far about it a place may still be on the other side */
        e += ey;
        const float lo = f4_most(f4_pick(rises, nearer, -none)), hi = f4_least(f4_pick(rises, none, farther)), li = f4_most(f4_pick(rises, farther, -none)), lh = f4_least(f4_pick(rises, none, nearer)), last = (float)wide_;
        if (!(lo <= hi && lo < last && hi >= 0.f)) continue;
        const int32_t i0 = lo > 0.f ? (int32_t)lo : 0, i3 = hi + 1.f < last ? (int32_t)hi + 1 : wide_; int32_t i1 = li > 0.f ? (li < last ? (int32_t)(li + 1.01f) : wide_) : 0, i2 = lh > 0.f ? (lh < last ? (int32_t)(lh + 0.99f) : wide_) : 0;
        if (i1 + 2 > i2) { ASK(i0, i3); continue; }
        ASK(i0, i1);
        f4 z = z0 + f4_set((float)i1) * z_;
        for (int32_t x = i1; x < i2; x++, z += z_) { const i4 on = (i4)(z > at[x]); if (i4_any(on)) { at[x] = f4_pick(on, z, at[x]); who[x] = i4_pick(on, me, who[x]); any = 1; } }
        ASK(i2, i3);
    }
#undef ASK
    if (any) { G->held[G->grains] = 0; G->grain[G->grains++] = *g; }
}
#endif
