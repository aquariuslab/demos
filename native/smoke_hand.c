/* smoke_hand.c: what the hands have made of the cigarette by a date.
 *
 * where it is held, how it leans, what it has burnt, which parcels the lungs hold and how they come back out. all of it is a function of the inputs and the date. nothing here is stored in the world, so nothing here has
 * to be undone: a date earlier is the same function one date earlier. integers wherever the law reads it. */
#include "cavity.h"
#include "smoke.h"

#define FN static inline __attribute__((unused))
enum { TAKE = 1, CARRY = 2, LEAVE = 3, DIP = 8, STIR = 9, LIFT = 10, PULL = 16, LETGO = 17, TAP = 24 };   /* kinds; the channel is the kind over eight */
enum { STEP = 4, GLIDE = 48, Q = 16384, LIPS = 27525, HOP = 3000, TAPS = 56 };

FN int32_t clampi(int32_t v, int32_t a, int32_t b) { return v < a ? a : v > b ? b : v; }
FN int32_t root(int64_t v) {
    if (v <= 0) return 0;
    int64_t r = (int64_t)__builtin_sqrt((double)v);
    while (r * r > v) r--;
    while ((r + 1) * (r + 1) <= v) r++;
    return (int32_t)r;
}
int32_t smoke_sin(int32_t a) {
    static const int16_t quarter[33] = { 0, 804, 1606, 2404, 3196, 3981, 4756, 5520, 6270, 7005, 7723, 8423, 9102, 9760, 10394, 11003, 11585,
        12140, 12665, 13160, 13623, 14053, 14449, 14811, 15137, 15426, 15679, 15893, 16069, 16207, 16305, 16364, 16384 };
    const uint32_t p = (uint32_t)a & 65535u, q = p >> 14, u = q & 1u ? 16384u - (p & 16383u) : p & 16383u, k = u >> 9, f = u & 511u;
    const int32_t v = quarter[k] + (f ? (quarter[k + 1] - quarter[k]) * (int32_t)f / 512 : 0);
    return q & 2u ? -v : v;
}
#define COS(a) smoke_sin((a) + 16384)
FN int32_t ease(int32_t u) {                             /* 0 to 32,768 and still at both ends */
    if (u <= 0) return 0;
    if (u >= 32768) return 32768;
    const int64_t a = u, b = (a * a) >> 15, c = (b * a) >> 15;
    return (int32_t)((c * (10 * 32768 - 15 * a + 6 * b)) >> 15);
}
FN uint64_t mix64(uint64_t z) {
    z += UINT64_C(0x9E3779B97F4A7C15);
    z = (z ^ (z >> 30)) * UINT64_C(0xBF58476D1CE4E5B9); z = (z ^ (z >> 27)) * UINT64_C(0x94D049BB133111EB);
    return z ^ (z >> 31);
}

/* ── carried ───────────────────────────────────────────────────────────────────────────────────── */

static void place_of(uint64_t w, int32_t p[3]) { p[0] = (int32_t)(w & 16383u) << 2; p[1] = (int32_t)((w >> 14) & 16383u) << 2; p[2] = (int32_t)((w >> 28) & 4095u) << 5; }

void smoke_carried(int64_t t, int32_t at[3]) {
    const CavityInput *l;
    const int32_t i = inputs_last(0, t, &l);
    int32_t q[3];
    at[0] = SMOKE_WX / 2; at[1] = SMOKE_WX / 2; at[2] = 0;
    if (i < 0) return;
    place_of(l[i].word, at);
    const int32_t s = (int32_t)(t - l[i].date < 4096 ? t - l[i].date : 4096) + 1;
    if (l[i].kind == CARRY && i > 0 && s < STEP) { place_of(l[i - 1].word, q); for (int k = 0; k < 3; k++) at[k] = q[k] + (at[k] - q[k]) * s / STEP; }
    if (l[i].kind == LEAVE) { const int32_t u = s < GLIDE ? s : GLIDE; at[2] -= (int32_t)((int64_t)at[2] * u * u * (3 * GLIDE - 2 * u) / ((int64_t)GLIDE * GLIDE * GLIDE)); }
}
int32_t smoke_stirred(int64_t t, int32_t out[5]) {
    const CavityInput *l;
    const int32_t i = inputs_last(1, t, &l);
    if (i < 1 || l[i].kind != STIR || t - l[i].date >= STEP) return 0;
    const int32_t s = (int32_t)(t - l[i].date) + 1;
    const int32_t r1 = ((int32_t)(l[i].word & 32767u) - 16384) * 4, z1 = (int32_t)((l[i].word >> 15) & 32767u) * 4;
    const int32_t r0 = ((int32_t)(l[i - 1].word & 32767u) - 16384) * 4, z0 = (int32_t)((l[i - 1].word >> 15) & 32767u) * 4;
    out[0] = r0 + (r1 - r0) * s / STEP; out[1] = z0 + (z1 - z0) * s / STEP;
    out[2] = clampi((r1 - r0) / STEP, -4095, 4095); out[3] = clampi((z1 - z0) / STEP, -4095, 4095);
    out[4] = (int32_t)(l[i].word >> 30) * 64;            /* 1/65,536 of a turn */
    return 1;
}

/* ── how it stands ─────────────────────────────────────────────────────────────────────────────── */

int32_t smoke_burnt(const SmokePlan *p, int64_t t) {
    if (t <= 0) return 0;
    int32_t lo = 0, hi = p->rates;
    while (lo < hi) { const int32_t m = (lo + hi) / 2; if (p->rate[m].t <= t) lo = m + 1; else hi = m; }
    const SmokeRate *r = &p->rate[lo - 1];
    const int64_t n = r->n + (t - r->t) * r->rate;
    return n > SMOKE_N ? SMOKE_N : (int32_t)n;
}
int32_t smoke_pulling(const SmokePlan *p, int64_t t) {
    int32_t lo = 0, hi = p->pulls;
    while (lo < hi) { const int32_t m = (lo + hi) / 2; if (p->pull[m].t0 <= t) lo = m + 1; else hi = m; }
    return lo && t < (int64_t)p->pull[lo - 1].t2 + SMOKE_RETURN ? lo - 1 : -1;
}
/* it goes to the lips from wherever it is, stays while it is drawn on, swings out of the way of the breath and hangs
 * there. only when it is not wanted again does it go back to its stand. */
int32_t smoke_near(const SmokePlan *p, int32_t k, int64_t t) {
    const SmokePull *u = &p->pull[k];
    const int32_t in = (int32_t)(t - u->t0), back = (int32_t)(t - u->t1), home = (int32_t)(t - u->t2);
    if (in < u->in) return u->g0 + (int32_t)(((int64_t)(32768 - u->g0) * ease(in * 32768 / u->in)) >> 15);
    if (back <= 0) return 32768;
    if (home <= 0) return 32768 - (int32_t)(((int64_t)(32768 - SMOKE_HOLD) * ease(back * 32768 / SMOKE_SWING)) >> 15);
    return SMOKE_HOLD - (int32_t)(((int64_t)SMOKE_HOLD * ease(home * 32768 / SMOKE_RETURN)) >> 15);
}
int32_t smoke_lungs(const SmokePlan *p, int64_t t) {
    int32_t n = 0;
    for (int32_t k = p->pulls - 1; k >= 0 && k >= p->pulls - 6; k--) {
        const SmokePull *u = &p->pull[k];
        if (t <= u->t0) continue;
        const int32_t in = smoke_burnt(p, t < u->t1 ? t : u->t1) - u->first, from = u->start - SMOKE_WAY;
        const int64_t out = t <= from ? 0 : t >= from + u->span ? u->count : (int64_t)u->count * (t - from) / u->span;
        if (in > out) n += in - (int32_t)out;
    }
    return n;
}
/* a pull lifts it from its stand to the lips and turns its coal away from them. a tap shakes it. both are one lean: an
 * angle about a level line, so the ring of the paper's edge is carried by one turn and never twists. */
void smoke_pose(const SmokePlan *p, int64_t t, SmokePose *o) {
    int64_t tx = 0, ty = 0;
    smoke_carried(t, o->foot);
    const int32_t k = smoke_pulling(p, t);
    if (k >= 0) {
        const SmokePull *u = &p->pull[k];
        const int32_t e = smoke_near(p, k, t), lean = e + (int32_t)((((int64_t)e * (32768 - e)) >> 15) * 5 / 8);
        int32_t foot[3] = { u->foot[0], u->foot[1], u->foot[2] };
        int64_t hx = (int64_t)u->tilt * u->h[0] / Q, hy = (int64_t)u->tilt * u->h[1] / Q;
        if (u->after >= 0 && t < (int64_t)u->t0 + u->in) {                                     /* the lens may have moved since the last one */
            const SmokePull *v = &p->pull[u->after];
            const int32_t s = ease((int32_t)(t - u->t0) * 32768 / u->in);
            for (int c = 0; c < 3; c++) foot[c] = v->foot[c] + (int32_t)(((int64_t)(u->foot[c] - v->foot[c]) * s) >> 15);
            const int64_t wx = (int64_t)v->tilt * v->h[0] / Q, wy = (int64_t)v->tilt * v->h[1] / Q;
            hx = wx + (((hx - wx) * s) >> 15); hy = wy + (((hy - wy) * s) >> 15);
        }
        for (int c = 0; c < 3; c++) o->foot[c] += (int32_t)(((int64_t)(foot[c] - o->foot[c]) * e) >> 15);
        o->foot[2] += (int32_t)(((((int64_t)e * (32768 - e)) >> 13) * HOP) >> 15);
        tx = (hx * lean) >> 15; ty = (hy * lean) >> 15;
    }
    const CavityInput *l;
    const int32_t i = inputs_last(3, t, &l);
    if (i >= 0 && t - l[i].date < TAPS) {
        const int32_t s = (int32_t)(t - l[i].date) + 1, yaw = (int32_t)(l[i].word & 65535u);
        const int64_t a = (int64_t)(560 >> (s / 8)) * (16 - (s & 7)) / 16 * smoke_sin(s * 65536 / 11) / Q;
        tx += a * COS(yaw) / Q; ty -= a * smoke_sin(yaw) / Q;
    }
    const int32_t a = root(tx * tx + ty * ty);
    o->axis[0] = 0; o->axis[1] = 0; o->axis[2] = Q; o->ex[0] = Q; o->ex[1] = 0; o->ex[2] = 0; o->ey[0] = 0; o->ey[1] = Q; o->ey[2] = 0;
    if (a > 0) {
        const int64_t hx = tx * Q / a, hy = ty * Q / a, s = smoke_sin(a), c = COS(a);
        o->axis[0] = (int32_t)(s * hx / Q); o->axis[1] = (int32_t)(s * hy / Q); o->axis[2] = (int32_t)c;
        o->ex[0] = (int32_t)((hx * hx / Q * c + hy * hy) / Q); o->ex[1] = (int32_t)((hx * hy / Q * c - hx * hy) / Q); o->ex[2] = (int32_t)(-s * hx / Q);
        o->ey[0] = o->ex[1]; o->ey[1] = (int32_t)((hy * hy / Q * c + hx * hx) / Q); o->ey[2] = (int32_t)(-s * hy / Q);
    }
    o->burnt = (int32_t)((int64_t)(SMOKE_TIP - SMOKE_END) * smoke_burnt(p, t) / SMOKE_N);
    for (int c = 0; c < 3; c++) o->tip[c] = o->foot[c] + (int32_t)((int64_t)o->axis[c] * (SMOKE_TIP - o->burnt) / Q);
}

/* ── the pulls and what they hold ──────────────────────────────────────────────────────────────── */

static void burn_from(SmokePlan *p, int32_t t, int32_t rate, int32_t pull) {
    SmokeRate *r = &p->rate[p->rates];
    r->t = t; r->rate = rate; r->pull = pull; r->n = 0;
    if (p->rates) { const int64_t n = r[-1].n + (int64_t)(t - r[-1].t) * r[-1].rate; r->n = n > SMOKE_N ? SMOKE_N : (int32_t)n; }
    p->rates++;
}
static int inside(const SmokePlan *p, int32_t t) {
    SmokePose o;
    smoke_pose(p, t, &o);
    return o.tip[0] > 3000 && o.tip[0] < SMOKE_WX - 3000 && o.tip[1] > 3000 && o.tip[1] < SMOKE_WX - 3000 && o.tip[2] > 0 && o.tip[2] < SMOKE_WZ;
}
static void unit(int64_t x, int64_t y, int64_t z, int32_t o[3]) {
    const int64_t n = root(x * x + y * y + z * z);
    o[0] = (int32_t)(x * Q / (n ? n : 1)); o[1] = (int32_t)(y * Q / (n ? n : 1)); o[2] = (int32_t)(z * Q / (n ? n : 1));
}
/* where the lips are: just under the lens that watched when it was pulled. the word is the lens: three lengths of twelve
 * bits, 1/256 of the chamber's width from the middle of its floor, and how far below its middle the glass ends. */
static void lips(SmokePull *u, uint64_t word) {
    enum { MID = 56000, AIM = 53000, RAISED = 1638 };
    int32_t c[3], f[3];
    for (int k = 0; k < 3; k++) c[k] = ((int32_t)((word >> (12 * k)) & 4095u) - 2048) * 256;
    const int32_t drop = 5200 + (int32_t)((word >> 36) & 15u) * 800;
    unit(-(int64_t)c[0], -(int64_t)c[1], MID - (int64_t)c[2], f);
    const int32_t level = root((int64_t)f[0] * f[0] + (int64_t)f[1] * f[1]);
    if (level < 1600) { u->h[0] = 0; u->h[1] = Q; } else { u->h[0] = (int32_t)((int64_t)f[0] * Q / level); u->h[1] = (int32_t)((int64_t)f[1] * Q / level); }
    const int32_t up[3] = { (int32_t)(-(int64_t)u->h[0] * f[2] / Q), (int32_t)(-(int64_t)u->h[1] * f[2] / Q), level };
    for (int k = 0; k < 3; k++) {
        const int32_t o = c[k] + (k < 2 ? SMOKE_WX / 2 : 0);
        u->foot[k] = o + (int32_t)(((int64_t)f[k] * LIPS - (int64_t)up[k] * drop) / Q);
        u->lips[k] = o + (int32_t)(((int64_t)f[k] * (LIPS * 5 / 8) - (int64_t)up[k] * (drop * 7 / 8)) / Q);
    }
    /* it points where the lens looks, raised by nine degrees */
    const int32_t z = (int32_t)(((int64_t)f[2] * COS(RAISED) + (int64_t)up[2] * smoke_sin(RAISED)) / Q);
    int32_t lo = 0, hi = 32768;
    while (hi - lo > 1) { const int32_t m = (lo + hi) / 2; if (COS(m) > z) lo = m; else hi = m; }
    u->tilt = lo;
    /* and the puff goes from the lips to the column over the coal, into the chamber through its near wall */
    const int64_t x = SMOKE_WX / 2 - u->lips[0], y = SMOKE_WX / 2 - u->lips[1], v = AIM - u->lips[2], far_ = root(x * x + y * y);
    unit(x, y, v, u->d);
    const int64_t in = far_ * 4 / 5 < 29000 ? far_ * 4 / 5 : 29000, part = far_ ? (far_ - in) * Q / far_ : 0;
    u->wall[0] = u->lips[0] + (int32_t)(x * part / Q); u->wall[1] = u->lips[1] + (int32_t)(y * part / Q); u->wall[2] = u->lips[2] + (int32_t)(v * part / Q);
    unit(-(int64_t)u->d[1], u->d[0], 0, u->e1);
    if (!u->e1[0] && !u->e1[1]) u->e1[0] = Q;
    u->e2[0] = (int32_t)(((int64_t)u->d[1] * u->e1[2] - (int64_t)u->d[2] * u->e1[1]) / Q);
    u->e2[1] = (int32_t)(((int64_t)u->d[2] * u->e1[0] - (int64_t)u->d[0] * u->e1[2]) / Q);
    u->e2[2] = (int32_t)(((int64_t)u->d[0] * u->e1[1] - (int64_t)u->d[1] * u->e1[0]) / Q);
}

void smoke_plan(SmokePlan *p, uint64_t seed) {
    const CavityInput *l;
    const int32_t n = inputs_of(2, &l);
    p->age = inputs_age(); p->pulls = 0; p->rates = 0;
    burn_from(p, 0, SMOKE_PER_DATE, -1);
    for (int32_t i = 0; i < n && p->pulls < SMOKE_PULLS; i++) {
        if (l[i].kind != PULL || l[i].date < 0 || l[i].date > SMOKE_BURN) continue;
        const int32_t k = p->pulls;
        SmokePull *const last = k ? &p->pull[k - 1] : (SmokePull *)0;
        const int32_t t0 = last && l[i].date <= last->t1 ? last->t1 + 1 : (int32_t)l[i].date, held = last && t0 < last->t2 + SMOKE_RETURN;
        int64_t t1 = INT64_C(1) << 40;
        for (int32_t j = i + 1; j < n; j++) { if (l[j].kind == LETGO) { t1 = l[j].date; break; } if (l[j].kind == PULL) break; }
        SmokePull *u = &p->pull[k];
        const int away = held && t0 <= last->land;                                              /* its coal has not been back in the chamber */
        u->t0 = t0; u->after = held ? k - 1 : -1; u->g0 = held ? smoke_near(p, k - 1, t0) : 0;
        u->in = (int32_t)((int64_t)SMOKE_PIVOT * (32768 - u->g0) / 32768);
        if (u->in < 9) u->in = 9;
        const int32_t full = t0 + u->in;
        u->t1 = t1 < full + SMOKE_DRAW_LEAST ? full + SMOKE_DRAW_LEAST : t1 > full + SMOKE_DRAW_MOST ? full + SMOKE_DRAW_MOST : (int32_t)t1;
        u->span = 20 + (u->t1 - full) * 2 / 5;
        u->start = u->t1 + 9 + SMOKE_WAY;
        if (last && u->start < last->start + last->span + 4) u->start = last->start + last->span + 4;      /* one breath at a time */
        u->t2 = u->t1 + SMOKE_LINGER > u->start - SMOKE_WAY + u->span + 6 ? u->t1 + SMOKE_LINGER : u->start - SMOKE_WAY + u->span + 6;
        lips(u, l[i].word);
        p->pulls++;
        if (away) p->rates--;                                                                    /* so it did not burn there again */
        u->lift = t0;
        while (!away && u->lift < full && inside(p, u->lift + 1)) u->lift++;
        u->land = u->t1 + 1;
        while (u->land < u->t2 + SMOKE_RETURN && !inside(p, u->land)) u->land++;
        burn_from(p, u->lift, away ? 0 : SMOKE_PER_DATE, k);
        u->first = p->rate[p->rates - 1].n;
        burn_from(p, full, SMOKE_DRAW, k);
        burn_from(p, u->t1, 0, k);
        u->count = p->rate[p->rates - 1].n - u->first;
        burn_from(p, u->land, SMOKE_PER_DATE, -1);
    }
    (void)seed;
}
void smoke_dates(const SmokePlan *p, int32_t *born, int32_t *out) {
    for (int32_t k = 0; k < p->rates; k++) {
        const SmokeRate *r = &p->rate[k];
        const int32_t to = k + 1 < p->rates ? r[1].n : SMOKE_N;
        const SmokePull *u = r->pull < 0 ? (const SmokePull *)0 : &p->pull[r->pull];
        for (int32_t i = r->n; i < to; i++) {
            born[i] = r->t + (i - r->n) / r->rate;
            out[i] = u ? u->start + (int32_t)((int64_t)(i - u->first) * u->span / u->count) : born[i];
        }
    }
}

/* ── how a parcel begins ───────────────────────────────────────────────────────────────────────── */

FN int32_t s_quot(int64_t v, int64_t d) { return (int32_t)(v / d); }
/* the edge of the paper, walked in golden steps: the parcels of a column are a lattice on its skin, so the skin stays whole */
FN void golden(int32_t i, int32_t r, int32_t *c, int32_t *s) {
    const int32_t a = (int32_t)((uint32_t)i * UINT32_C(0x9E3779B1) >> 16);
    *c = s_quot((int64_t)COS(a) * r, Q); *s = s_quot((int64_t)smoke_sin(a) * r, Q);
}
/* the air is never quite still: a slow wander of the coal, three incommensurate turns drawn from the seed */
FN void air(uint64_t seed, int64_t t, int32_t *ox, int32_t *oy) {
    const uint64_t h = mix64(seed);
    const uint32_t u = (uint32_t)t;
#define TURN(rate, shift) smoke_sin((int32_t)(u * (rate) + (uint32_t)(h >> (shift))))
    *ox = (TURN(342u, 0) * 28 + TURN(874u, 10) * 16 + TURN(142u, 20) * 48) / Q;
    *oy = (TURN(386u, 30) * 28 + TURN(802u, 40) * 16 + TURN(166u, 44) * 48) / Q;
#undef TURN
}
/* a smooth field over a lattice of 256 steps, from -16,384 to 16,384 */
FN int32_t torn(uint32_t salt, int32_t x, int32_t y, int32_t z) {
    const uint32_t c[3] = { (uint32_t)(x + (1 << 20)), (uint32_t)(y + (1 << 20)), (uint32_t)(z + (1 << 20)) };
    int32_t v = 0, w[3];
    for (int q = 0; q < 3; q++) { const int32_t f = (int32_t)(c[q] & 255u); w[q] = (f * f * (768 - 2 * f)) >> 16; }
    for (uint32_t k = 0; k < 8u; k++) {
        uint32_t h = salt * UINT32_C(0x27D4EB2F) ^ ((c[0] >> 8) + (k & 1u)) * UINT32_C(0x9E3779B1) ^ ((c[1] >> 8) + ((k >> 1) & 1u)) * UINT32_C(0x85EBCA77) ^ ((c[2] >> 8) + (k >> 2)) * UINT32_C(0xC2B2AE3D);
        h ^= h >> 15; h *= UINT32_C(0x2C1B3C6D); h ^= h >> 12; h *= UINT32_C(0x297A2D39); h ^= h >> 15;
        const int32_t a = k & 1u ? w[0] : 256 - w[0], b = k & 2u ? w[1] : 256 - w[1], d = k & 4u ? w[2] : 256 - w[2];
        v += ((int32_t)(h & 32767u) - 16384) * ((a * b * d) >> 14) / 1024;
    }
    return v;
}
/* where parcel i enters the chamber at its date, and how it turns the air there. one from the paper is still. one from the
 * lips stands on the skin of the breath, and the skin of a breath is what turns: it carries the shear between the moving
 * air and the still, so the breath drives itself on and rolls up into a ring. */
void smoke_birth(const SmokePlan *p, uint64_t seed, int32_t i, int32_t k, const SmokePose *o, int64_t t, int32_t at[3], int32_t spin[3]) {
    int32_t c, s;
    spin[0] = spin[1] = spin[2] = 0;
    if (k < 0) {
        int32_t ax, ay;
        golden(i, SMOKE_RING, &c, &s);
        air(seed, t, &ax, &ay);
        for (int q = 0; q < 3; q++) at[q] = o->tip[q] + s_quot((int64_t)o->ex[q] * c + (int64_t)o->ey[q] * s, Q);
        at[0] += ax; at[1] += ay;
        return;
    }
    const SmokePull *u = &p->pull[k];
    const int32_t j = i - u->first, date = (int32_t)t - u->start;
    /* it passes the wall between two dates, so at its date it stands a part of a step before it */
    const int32_t early = u->count > 0 ? (int32_t)((((int64_t)j * u->span) % u->count) * 256 / u->count) : 0, when = date * 256 + early;
    const uint32_t salt = (uint32_t)mix64((uint64_t)(uint32_t)u->t0 ^ seed);
    const int32_t a = (int32_t)((uint32_t)j * UINT32_C(0x9E3779B1) >> 16), ca = COS(a), sa = smoke_sin(a);
    /* a sip leaves the lips as a ring. a long pull leaves them as a cloud: wide, torn and in gusts */
    const int32_t big = clampi((u->span - 24) * 32768 / 44, 0, 32768), R = 3500 + (int32_t)(((int64_t)big * 6500) >> 15);
    const int32_t nose = date < 6 ? (date + 1) * 32768 / 7 : 32768, open_ = root((int64_t)32768 * 32768 - (int64_t)(32768 - nose) * (32768 - nose));
    const int32_t left = u->span - date, tail = left < u->span / 4 ? left * 32768 / (u->span / 4 + 1) : 32768;
    const int64_t reach = (int64_t)R * open_ >> 15, tear = (int64_t)R * (1600 + ((int64_t)big * 26000 >> 15)) >> 15;
    int32_t go[3];
    for (int q = 0; q < 3; q++) go[q] = (int32_t)(((int64_t)torn(salt + 7u * (uint32_t)q, ca / 58, sa / 58, when * 38 / 256) * 2 + torn(salt + 7u * (uint32_t)q + 3u, ca / 27, sa / 27, when * 84 / 256)) / 3);
    const int32_t gust = 24000 + torn(salt + 40u, 0, 0, when * 62 / 256) / 2 + torn(salt + 41u, ca / 90, sa / 90, when * 50 / 256) / 3;
    const int32_t flow = (int32_t)((int64_t)gust * (tail < 9000 ? 9000 : tail) >> 15);
    const int32_t turn = s_quot((int64_t)flow * (R * 5) * u->span / (u->count > 0 ? u->count : 1), 32768);        /* of a step of circulation */
    for (int q = 0; q < 3; q++) {
        const int64_t out_ = ((int64_t)u->e1[q] * ca + (int64_t)u->e2[q] * sa) / Q, along = ((int64_t)u->e2[q] * ca - (int64_t)u->e1[q] * sa) / Q;
        at[q] = u->wall[q] - (int32_t)((int64_t)(u->wall[q] - u->lips[q]) * SMOKE_SLOWS / 100 / SMOKE_WAY * early / 256) + (int32_t)((out_ * reach + (((int64_t)u->e1[q] * go[0] + (int64_t)u->e2[q] * go[1] + (int64_t)u->d[q] * go[2]) / Q) * tear) / Q);
        spin[q] = clampi(s_quot(along * turn, Q), -SMOKE_SPIN, SMOKE_SPIN);
    }
}

/* a breath is thick and thin: a ring is even, a cloud is torn */
float smoke_lump(const SmokePlan *p, uint64_t seed, int32_t i, int32_t born) {
    const int32_t k = smoke_pulling(p, born);
    if (k < 0) return 0.44f;
    const SmokePull *u = &p->pull[k];
    const uint32_t salt = (uint32_t)mix64((uint64_t)(uint32_t)u->t0 ^ seed) + 60u;
    const int32_t j = i - u->first, a = (int32_t)((uint32_t)j * UINT32_C(0x9E3779B1) >> 16), when = u->count > 0 ? (int32_t)((int64_t)j * u->span * 256 / u->count) : 0;
    const int32_t v = (torn(salt, COS(a) / 50, smoke_sin(a) / 50, when * 60 / 256) * 3 + torn(salt + 1u, COS(a) / 22, smoke_sin(a) / 22, when * 130 / 256) * 2) / 5;
    const float big = (float)clampi((u->span - 24) * 32768 / 44, 0, 32768) * (1.f / 32768.f), f = 0.44f + big * (float)v * (1.35f / 16384.f);
    return f < 0.f ? 0.f : f > 0.98f ? 0.98f : f;
}
