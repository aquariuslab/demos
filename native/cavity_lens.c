/* cavity_lens.c: the one lens every instrument is seen through, and the hands that move it.
 *
 * eight words hold it: a turn and a tilt in 1/65,536 of a turn, how close in 1/65,536 of an octave, and where it looks in
 * 1/65,536 of the instrument's width. they travel in the order and in a link like every other word. */
#include "cavity.h"
#include "cavity_vec.h"

static float dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
void cavity_sine(int32_t turn, float *s, float *c) {
    const uint32_t t = (uint32_t)turn & 65535u, o = (t + 4096u) >> 13;
    const float a = (float)((int32_t)t - (int32_t)(o << 13)) * (6.2831853f / 65536.f), q = a * a;
    const float sn = a * (1.f - q * (0.16666667f - q * (0.0083333310f - q * 0.00019840874f))), cs = 1.f - q * (0.5f - q * (0.041666638f - q * 0.0013888378f));
    static const float C[8] = { 1.f, 0.70710678f, 0.f, -0.70710678f, -1.f, -0.70710678f, 0.f, 0.70710678f };
    const float co = C[o & 7u], so = C[(o + 6u) & 7u];
    *s = sn * co + cs * so; *c = cs * co - sn * so;
}
static float octave(int32_t e) {                         /* 2^(e / 65,536) */
    int32_t whole = e >> 16;
    float v = 2.f * f4_exp2n(f4_set((float)(e - (whole << 16) - 65536) * (1.f / 65536.f)))[0];
    for (; whole > 0; whole--) v *= 2.f;
    for (; whole < 0; whole++) v *= 0.5f;
    return v;
}
void cavity_lens(CavityLens *o, int32_t w, int32_t h, const int32_t open[2], const int32_t view[CAVITY_VIEW]) {
    const CavityHome *m = &law_home;
    const int32_t top = open[1] > open[0] ? open[0] : 0, foot = open[1] > open[0] ? open[1] : h;
    const float tall = (float)(foot - top) / m->tall, wide = (float)w / m->wide, S = tall < wide ? tall : wide;
    float s, c, n, k;
    cavity_sine(m->turn + view[0], &s, &c); cavity_sine(m->tilt + view[1], &n, &k);
    o->dist = m->dist * octave(-view[2]); o->F = S * m->dist;
    o->cx = (float)w * 0.5f; o->cy = (float)foot - (m->at[2] - m->low) * S;
    if (tall > wide) o->cy -= 0.42f * ((float)(foot - top) - m->tall * S);                   /* a tall surface holds it a little above its middle */
    o->right[0] = c; o->right[1] = -s; o->right[2] = 0.f;
    o->ahead[0] = k * s; o->ahead[1] = k * c; o->ahead[2] = -n;
    o->up[0] = n * s; o->up[1] = n * c; o->up[2] = k;
    for (int i = 0; i < 3; i++) o->at[i] = m->at[i] + (float)view[3 + i] * (1.f / 65536.f) - o->dist * o->ahead[i];
    if (o->at[2] < m->least) o->at[2] = m->least;
    o->under = ((float)h - o->cy) / o->F;
}
int cavity_see(const CavityLens *l, const float p[3], float at[3]) {
    const float v[3] = { p[0] - l->at[0], p[1] - l->at[1], p[2] - l->at[2] }, z = dot(v, l->ahead);
    if (z < 0.04f) return 0;
    at[2] = 1.f / z; at[0] = l->cx + l->F * dot(v, l->right) * at[2]; at[1] = l->cy - l->F * dot(v, l->up) * at[2];
    return 1;
}

/* ── the points on it ──────────────────────────────────────────────────────────────────────────── */

static struct { float turn[2], rest[3]; int32_t owed[6], home, held; } G;                        /* the speed it is turned at; what a word could not hold of the way it was carried; what a finger gave and is still to be shown */
static int32_t clampi(int32_t v, int32_t a, int32_t b) { return v < a ? a : v > b ? b : v; }
static void hold(int32_t view[CAVITY_VIEW]) {
    const CavityHome *m = &law_home;
    view[0] &= 65535; if (view[0] > 32767) view[0] -= 65536;
    view[1] = clampi(view[1], m->tilts[0] - m->tilt, m->tilts[1] - m->tilt);
    view[2] = clampi(view[2], m->zooms[0], m->zooms[1]);
    for (int i = 0; i < 2; i++) view[3 + i] = clampi(view[3 + i], -m->roam, m->roam);
    view[5] = clampi(view[5], -m->roam, m->roam);
}
/* how far two places are apart, in 1/65,536 of an octave: a potential like any other, so a pinch gives the difference of its ends */
static int32_t octaves(int64_t x, int64_t y) { const uint32_t r = sp_root((uint64_t)(x * x + y * y)) >> 2; return (int32_t)(dial_log2(r > 1u ? r : 1u) * 65536.); }
/* one point turns it, two bring it closer and carry it, and each gives exactly what it has gone. ms is the time since it was
 * last asked. returns whether it moves. */
int cavity_lens_hands(int32_t view[CAVITY_VIEW], int32_t w, int32_t h, const int32_t open[2], int32_t dpr16, const SpPlane *touch, const int32_t point[2], int32_t hands, float ms) {
    int moved = 0;
    const float keep = ms > 0.f ? f4_exp2n(f4_set(ms > 900.f ? -6.f : -ms / 150.f))[0] : 1.f, in = 1.f - keep > 0.20f ? 1.f - keep : 0.20f, part = ms > 0.f ? 1.f - f4_exp2n(f4_set(ms > 90.f ? -10.f : -ms / 9.f))[0] : 0.f;
    if (hands == 1) {
        for (int i = 0; i < 2; i++) G.owed[i] += (int32_t)sp_give(touch, (uint32_t)point[0], (uint32_t)i, 82 * 16, (int64_t)dpr16 * SP_PX);
        if (G.held != 1) G.turn[0] = G.turn[1] = 0.f;
        G.home = 0;
    } else if (hands >= 2) {
        int64_t q[8]; CavityLens l;
        sp_pair(touch, (uint32_t)point[0], (uint32_t)point[1], q);
        cavity_lens(&l, w, h, open, view);
        const float k = l.dist / l.F * (1.f / (2 * SP_PX)), mx = (float)(q[0] - q[4]) * k, my = (float)(q[1] - q[5]) * k;
        for (int i = 0; i < 3; i++) { const float go = (l.right[i] * mx - l.up[i] * my) * 65536.f + G.rest[i]; const int32_t whole = (int32_t)go; G.owed[3 + i] -= whole; G.rest[i] = go - (float)whole; }
        G.owed[2] += octaves(q[2], q[3]) - octaves(q[6], q[7]);
        G.turn[0] = G.turn[1] = 0.f; G.home = 0;
    } else if (G.home) {
        int32_t left = 0;
        for (int i = 0; i < 6; i++) { view[i] = (int32_t)((float)view[i] * keep * keep); left |= view[i]; }
        G.home = left != 0; moved = 1;
    } else if (G.turn[0] != 0.f || G.turn[1] != 0.f) {                                        /* let go, it turns on and comes to rest */
        view[0] += (int32_t)(G.turn[0] * ms); view[1] += (int32_t)(G.turn[1] * ms);
        G.turn[0] *= keep; G.turn[1] *= keep;
        if (G.turn[0] * G.turn[0] + G.turn[1] * G.turn[1] < 0.25f) G.turn[0] = G.turn[1] = 0.f;
        moved = 1;
    }
    /* a finger is told of sixty times a second and the screen may ask twice as often, so what it gave is shown over the next
     * hundredth of a second: all of it, and every frame its part. what is near the lens goes with the finger */
    for (int i = 0; i < 6; i++) {
        const int32_t o = G.owed[i], g = o < 24 && o > -24 ? o : (int32_t)((float)o * part);
        view[i] += g; G.owed[i] = o - g; moved |= g != 0;
        if (i < 2 && hands == 1 && ms > 0.f) G.turn[i] += ((float)g / ms - G.turn[i]) * in;
    }
    G.held = hands;
    hold(view);
    return moved;
}
void cavity_lens_home(void) { G.home = 1; G.turn[0] = G.turn[1] = 0.f; __builtin_memset(G.owed, 0, sizeof G.owed); }
void cavity_lens_near(int32_t view[CAVITY_VIEW], int32_t by) { view[2] += by; G.home = 0; hold(view); }
