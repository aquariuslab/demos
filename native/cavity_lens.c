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

/* ── the hands on it ───────────────────────────────────────────────────────────────────────────── */

static struct { float last[3], turn[2]; int32_t hands, home; } G;                             /* where the hands were, the speed it is turned at */
static int32_t clampi(int32_t v, int32_t a, int32_t b) { return v < a ? a : v > b ? b : v; }
static void hold(int32_t view[CAVITY_VIEW]) {
    const CavityHome *m = &law_home;
    view[0] &= 65535; if (view[0] > 32767) view[0] -= 65536;
    view[1] = clampi(view[1], m->tilts[0] - m->tilt, m->tilts[1] - m->tilt);
    view[2] = clampi(view[2], m->zooms[0], m->zooms[1]);
    for (int i = 0; i < 2; i++) view[3 + i] = clampi(view[3 + i], -m->roam, m->roam);
    view[5] = clampi(view[5], -m->roam, m->roam);
}
/* one finger turns it, two bring it closer and carry it. ms is the time since it was last asked. returns whether it moves. */
int cavity_lens_hands(int32_t view[CAVITY_VIEW], int32_t w, int32_t h, const int32_t open[2], int32_t dpr16, const float (*at)[2], int32_t hands, float ms) {
    const float css = 16.f / (float)dpr16;
    float x = 0.f, y = 0.f, apart = 0.f;
    int moved = 0;
    for (int32_t i = 0; i < hands && i < 2; i++) { x += at[i][0]; y += at[i][1]; }
    if (hands >= 2) { const float dx = at[1][0] - at[0][0], dy = at[1][1] - at[0][1]; x *= 0.5f; y *= 0.5f; apart = __builtin_sqrtf(dx * dx + dy * dy); }
    const float keep = ms > 0.f ? f4_exp2n(f4_set(ms > 900.f ? -6.f : -ms / 150.f))[0] : 1.f;
    if (hands && G.hands == (hands >= 2 ? 2 : 1)) {
        const float dx = (x - G.last[0]) * css, dy = (y - G.last[1]) * css;
        G.home = 0;
        if (hands == 1) {
            const float a = dx * 82.f, b = dy * 82.f;
            view[0] += (int32_t)a; view[1] += (int32_t)b;                                             /* what it is turned by goes with the finger */
            G.last[0] += (float)(int32_t)a / 82.f / css; G.last[1] += (float)(int32_t)b / 82.f / css;   /* what a word cannot hold waits for the next */
            if (ms > 0.f) { const float in = 1.f - keep; G.turn[0] += (a / ms - G.turn[0]) * (in > 0.35f ? in : 0.35f); G.turn[1] += (b / ms - G.turn[1]) * (in > 0.35f ? in : 0.35f); }
            moved = dx != 0.f || dy != 0.f;
        } else {
            CavityLens l;
            cavity_lens(&l, w, h, open, view);
            const float k = l.dist / l.F, mx = (x - G.last[0]) * k, my = (y - G.last[1]) * k;
            for (int i = 0; i < 3; i++) view[3 + i] -= (int32_t)((l.right[i] * mx - l.up[i] * my) * 65536.f);
            if (apart > 8.f && G.last[2] > 8.f) { float r = apart / G.last[2]; int32_t e = 0; while (r > 1.0007f && e < 65536) { r *= 0.99932329f; e += 64; } while (r < 0.9993f && e > -65536) { r *= 1.00067717f; e -= 64; } view[2] += e; }
            G.last[0] = x; G.last[1] = y; G.last[2] = apart; G.turn[0] = G.turn[1] = 0.f;
            moved = 1;
        }
    } else if (hands) { G.last[0] = x; G.last[1] = y; G.last[2] = apart; if (hands == 1 && G.hands == 0) G.turn[0] = G.turn[1] = 0.f; }
    else if (G.home) {
        int32_t left = 0;
        for (int i = 0; i < 6; i++) { view[i] = (int32_t)((float)view[i] * keep * keep); left |= view[i]; }
        G.home = left != 0; moved = 1;
    } else if (G.turn[0] != 0.f || G.turn[1] != 0.f) {                                        /* let go, it turns on and comes to rest */
        view[0] += (int32_t)(G.turn[0] * ms); view[1] += (int32_t)(G.turn[1] * ms);
        G.turn[0] *= keep; G.turn[1] *= keep;
        if (G.turn[0] * G.turn[0] + G.turn[1] * G.turn[1] < 0.25f) G.turn[0] = G.turn[1] = 0.f;
        moved = 1;
    }
    G.hands = hands >= 2 ? 2 : hands;
    hold(view);
    return moved;
}
void cavity_lens_home(void) { G.home = 1; G.turn[0] = G.turn[1] = 0.f; }
void cavity_lens_near(int32_t view[CAVITY_VIEW], int32_t by) { view[2] += by; G.home = 0; hold(view); }
