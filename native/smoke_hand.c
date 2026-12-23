/* smoke_hand.c: what the hands have made of the cigarette by a date.
 *
 * where it is held, how it leans, what it has burnt, which parcels the lungs hold, how they come back out and where the
 * ash lies. all of it is a function of the inputs and the date. nothing here is stored in the world, so nothing here has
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

static void ash(SmokePlan *p, uint64_t seed);

void smoke_plan(SmokePlan *p, uint64_t seed) {
    const CavityInput *l;
    const int32_t n = inputs_of(2, &l);
    p->age = inputs_age(); p->pulls = 0; p->rates = 0; p->falls = 0; p->flakes = 0;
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
    ash(p, seed);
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

/* ── the ash ───────────────────────────────────────────────────────────────────────────────────── */

#define FALLS_AT 430.f                                   /* places a date a date */
enum { TAPPED = 1, BROKEN = 2, PEELED = 3 };
FN float chance(uint32_t *h) { *h = *h * UINT32_C(1664525) + UINT32_C(1013904223); return (float)(*h >> 8) * (1.f / 16777216.f); }
FN float fade(float x) {                                 /* e^-x, x >= 0: (1 - x/64 + x^2/8192)^64 */
    if (x > 24.f) return 0.f;
    float q = 1.f - x * (1.f / 64.f) + x * x * (1.f / 8192.f);
    for (int k = 0; k < 6; k++) q *= q;
    return q;
}
FN int32_t length_burnt(const SmokePlan *p, int64_t t) { return (int32_t)((int64_t)(SMOKE_TIP - SMOKE_END) * smoke_burnt(p, t) / SMOKE_N); }
/* a flake thrown at v is slowed by the air over `drag` dates and falls at last at a steady pace: both in one closed form */
FN void flown(const SmokeFlake *f, float s, float at[3]) {
    const float q = f->drag * (1.f - fade(s / f->drag)), steady = -FALLS_AT * f->drag;
    at[0] = f->p[0] + f->v[0] * q; at[1] = f->p[1] + f->v[1] * q; at[2] = f->p[2] + steady * s + (f->v[2] - steady) * q;
}
/* where in its tumbling piece a flake is: the piece turns over about a level line across its way */
FN void tumbled(const SmokeFlake *f, float s, float o[3]) {
    const int32_t a = (int32_t)(f->turn * s);
    const float c = (float)COS(a) * (1.f / Q), n = (float)smoke_sin(a) * (1.f / Q), len = __builtin_sqrtf(f->v[0] * f->v[0] + f->v[1] * f->v[1]) + 1e-3f, hx = f->v[0] / len, hy = f->v[1] / len;
    const float along = f->off[0] * hx + f->off[1] * hy, side = f->off[1] * hx - f->off[0] * hy, x = along * c + f->off[2] * n, z = f->off[2] * c - along * n;
    o[0] = x * hx - side * hy; o[1] = x * hy + side * hx; o[2] = z;
}

/* the flakes of one fall. what comes off whole tumbles whole and breaks where it lands; the rest is torn away by the air. */
static void crumble(SmokePlan *p, SmokeFall *e, uint64_t seed) {
    SmokePose o;
    smoke_pose(p, e->t, &o);
    uint32_t h = (uint32_t)mix64(seed ^ (uint64_t)(uint32_t)e->t * 40503u);
    const float R = (float)SMOKE_RADIUS, tall = (float)e->gone, ax[3] = { (float)o.axis[0] / Q, (float)o.axis[1] / Q, (float)o.axis[2] / Q };
    const float ex[3] = { (float)o.ex[0] / Q, (float)o.ex[1] / Q, (float)o.ex[2] / Q }, ey[3] = { (float)o.ey[0] / Q, (float)o.ey[1] / Q, (float)o.ey[2] / Q };
    const float low = (float)(length_burnt(p, e->t) - e->gone) * 0.f;
    const int32_t whole = e->kind == PEELED ? 0 : (int32_t)(e->flakes * 0.62f), sparks = e->kind == TAPPED ? 5 : 0;
    float mid[3]; for (int c = 0; c < 3; c++) mid[c] = (float)o.tip[c] + ax[c] * (0.5f * tall + low);
    const float yaw = chance(&h) * 6.f, spin = (chance(&h) - 0.5f) * 5200.f + (chance(&h) > 0.5f ? 1500.f : -1500.f);
    (void)yaw;
    for (int32_t i = 0; i < e->flakes; i++) {
        SmokeFlake *f = &p->flake[e->first + i];
        const float u = chance(&h), a = chance(&h) * 65536.f, r = __builtin_sqrtf(chance(&h)), k = chance(&h), g = chance(&h), b = chance(&h) * 65536.f;
        const float ca = (float)COS((int32_t)a) / Q, sa = (float)smoke_sin((int32_t)a) / Q, cb = (float)COS((int32_t)b) / Q, sb = (float)smoke_sin((int32_t)b) / Q;
        f->t = e->t; f->heat = 0.f; f->sway = 0.f; f->turn = 0.f;
        const float s = (u - 0.5f) * tall, rad = r * R * 0.62f;
        for (int c = 0; c < 3; c++) { f->off[c] = ax[c] * s + (ex[c] * ca + ey[c] * sa) * rad; f->v[c] = e->push[c]; f->p[c] = mid[c]; }
        if (i < whole) {
            f->size = R * (0.12f + 0.32f * k * k * k); f->drag = 70.f; f->turn = spin;
        } else {
            const int hot = i >= e->flakes - sparks;
            for (int c = 0; c < 3; c++) { f->p[c] = mid[c] + f->off[c] * (hot ? 0.3f : 1.f); f->off[c] = 0.f; }
            if (hot) for (int c = 0; c < 3; c++) f->p[c] = (float)o.tip[c] + ax[c] * R * 0.2f + (ex[c] * ca + ey[c] * sa) * R * 0.9f;
            f->size = R * (hot ? 0.035f + 0.03f * k : 0.035f + 0.12f * k * k * k);
            f->drag = hot ? 5.f + 9.f * k : 0.7f + 9.f * k * k * k; f->heat = hot ? 0.98f : 0.f;
            f->v[0] = f->v[0] * (0.5f + 0.9f * g) + ca * (hot ? 560.f : 190.f) * (0.3f + g); f->v[1] = f->v[1] * (0.5f + 0.9f * g) + sa * (hot ? 560.f : 190.f) * (0.3f + g); f->v[2] += (hot ? 520.f : 160.f) * g;
            f->sway = hot ? 0.f : 1500.f * (1.f - k * k * k);
        }
        /* when its middle meets the table: newton from the fall in no air */
        const float z0 = f->p[2] - (i < whole ? R * 0.9f : f->size), steady = -FALLS_AT * f->drag;
        float t = (f->v[2] + __builtin_sqrtf(f->v[2] * f->v[2] + 2.f * FALLS_AT * (z0 > 0.f ? z0 : 0.f))) / FALLS_AT;
        if (z0 / (FALLS_AT * f->drag) > t) t = z0 / (FALLS_AT * f->drag) + f->drag;
        for (int q = 0; q < 12; q++) { const float w = fade(t / f->drag), z = z0 + steady * t + (f->v[2] - steady) * f->drag * (1.f - w), v = steady + (f->v[2] - steady) * w; t -= z / (v < -1.f ? v : -1.f); if (t < 0.5f) t = 0.5f; }
        f->land = t;
        float at[3];
        flown(f, t, at);
        const float w = fade(t / f->drag), run = i < whole ? 3.2f : 1.5f, far_ = i < whole ? R * (0.35f + 2.1f * r * r) : R * 0.15f;
        f->rest[0] = at[0] + f->v[0] * w * run + cb * far_ + f->off[0] * 0.4f; f->rest[1] = at[1] + f->v[1] * w * run + sb * far_ + f->off[1] * 0.4f;
        f->rest[2] = f->size * 0.72f + (i < whole ? R * 0.30f * (1.f - r) * k : 0.f);
        /* nothing comes to rest inside the paper */
        if (o.foot[2] < SMOKE_RADIUS) { const float dx = f->rest[0] - (float)o.foot[0], dy = f->rest[1] - (float)o.foot[1], d = __builtin_sqrtf(dx * dx + dy * dy) + 1.f, least = R + f->size; if (d < least) { f->rest[0] += dx / d * (least - d); f->rest[1] += dy / d * (least - d); } }
    }
}

int32_t smoke_ash(const SmokePlan *p, int64_t t, int32_t *salt) {
    int32_t from = 0; *salt = 0;
    for (int32_t i = 0; i < p->falls && p->fall[i].t < t; i++) { from = p->fall[i].from; *salt += p->fall[i].kind != PEELED; }
    return from;
}
int32_t smoke_flakes(const SmokePlan *p, int64_t t, float (*out)[4], int32_t most) {
    int32_t n = 0;
    for (int32_t i = 0; i < p->flakes && n < most; i++) {
        const SmokeFlake *f = &p->flake[i];
        const float s = (float)(t - f->t);
        if (s <= 0.f) continue;
        float at[3], o[3];
        if (s < f->land) {
            flown(f, s, at); tumbled(f, s, o);
            const float sway = f->sway * (1.f - fade(s / 9.f)) * (at[2] < 6000.f ? at[2] / 6000.f : 1.f);
            const int32_t a = (int32_t)(s * 2600.f) + (i << 9);
            for (int c = 0; c < 3; c++) at[c] += o[c];
            at[0] += sway * (float)smoke_sin(a) / Q; at[1] += sway * (float)smoke_sin(a * 5 / 7 + 9000) / Q;
            if (at[2] < f->size) at[2] = f->size;
        } else {
            const float q = s - f->land, e = 1.f - fade(q / 3.4f);
            flown(f, f->land, at); tumbled(f, f->land, o);
            for (int c = 0; c < 2; c++) at[c] = at[c] + o[c] + (f->rest[c] - at[c] - o[c]) * e;
            const float z = at[2] + o[2] - 0.5f * FALLS_AT * q * q, hop = f->size > 300.f && q < 9.f ? 260.f * q * (9.f - q) / 20.f * (float)((i * 37) & 15) / 15.f : 0.f;
            at[2] = (z > f->rest[2] ? z : f->rest[2]) + hop;
        }
        const float hot = f->heat > 0.f ? f->heat * fade(s / 26.f) : 0.f;
        out[n][0] = at[0] * (1.f / 65536.f); out[n][1] = at[1] * (1.f / 65536.f); out[n][2] = at[2] * (1.f / 65536.f); out[n][3] = (float)(int32_t)f->size + (hot > 0.98f ? 0.98f : hot);
        n++;
    }
    return n;
}

static SmokeFall *fall_at(SmokePlan *p, int32_t t, int32_t kind, int32_t from, int32_t keep, float x, float y, float z) {
    if (p->falls == SMOKE_FALLS) return (SmokeFall *)0;
    SmokeFall *e = &p->fall[p->falls++];
    const int32_t b = length_burnt(p, t);
    e->t = t; e->kind = kind; e->from = b - keep > from ? b - keep : from; e->gone = e->from - from; e->push[0] = x; e->push[1] = y; e->push[2] = z; e->first = 0; e->flakes = 0;
    return e;
}
/* when ash leaves it: under its own weight when it has grown too long, when the hand turns short and the ash goes on as it
 * went, when the air tears at it, and when it is tapped */
static void ash(SmokePlan *p, uint64_t seed) {
    const CavityInput *tap, *way;
    const int32_t taps = inputs_of(3, &tap), ways = inputs_of(0, &way);
    int32_t i = 0, j = 0, from = 0, now_ = 0, peeled = -100;
    p->falls = 0; p->flakes = 0;
    while (p->falls < SMOKE_FALLS) {
        const uint64_t h = mix64(seed ^ (uint64_t)(uint32_t)p->falls * 977u);
        const int32_t most = 7200 + (int32_t)(h % 2600u);
        /* the date its own weight takes it */
        int32_t own = INT32_MAX;
        if (length_burnt(p, 2 * SMOKE_BURN) - from > most) { int32_t lo = now_, hi = 2 * SMOKE_BURN; while (hi - lo > 1) { const int32_t m = lo + (hi - lo) / 2; if (length_burnt(p, m) - from > most) hi = m; else lo = m; } own = hi; }
        while (i < taps && (tap[i].kind != TAP || tap[i].date < 0)) i++;
        while (j < ways && way[j].kind != CARRY) j++;
        const int64_t ti = i < taps ? tap[i].date : INT64_MAX, tj = j < ways ? way[j].date : INT64_MAX;
        if (own == INT32_MAX && i >= taps && j >= ways) break;
        if (own <= ti && own <= tj) {
            const int32_t a = (int32_t)(h >> 20 & 65535u);
            fall_at(p, own, BROKEN, from, 420, (float)COS(a) * (290.f / Q), (float)smoke_sin(a) * (290.f / Q), 0.f);
            from = p->fall[p->falls - 1].from; now_ = own;
        } else if (ti <= tj) {
            const int32_t t = (int32_t)ti, yaw = (int32_t)(tap[i].word & 65535u), side = h & 1u ? 1 : -1;
            i++;
            if (t < now_ || t > 2 * SMOKE_BURN) continue;
            const float v = 430.f + (float)(h >> 8 & 127u);
            fall_at(p, t, TAPPED, from, 260, (float)(side * COS(yaw)) * (v / Q) + (float)smoke_sin(yaw) * (-120.f / Q), (float)(-side * smoke_sin(yaw)) * (v / Q) + (float)COS(yaw) * (-120.f / Q), 90.f);
            from = p->fall[p->falls - 1].from; now_ = t;
        } else {
            const int32_t t = (int32_t)tj, k = j++;
            if (t < now_ || t < 0 || k < 1 || t > 2 * SMOKE_BURN) continue;
            int32_t a[3], b[3], c[3];
            place_of(way[k].word, a); place_of(way[k - 1].word, b);
            const int32_t d1 = (int32_t)(way[k].date - way[k - 1].date);
            int32_t d0 = 1; c[0] = b[0]; c[1] = b[1]; c[2] = b[2];
            if (way[k - 1].kind == CARRY && k > 1) { place_of(way[k - 2].word, c); d0 = (int32_t)(way[k - 1].date - way[k - 2].date); }
            if (d1 < 1 || d1 > 12 || d0 < 1) continue;
            float was[3], is[3], turn = 0.f, fast = 0.f;
            for (int q = 0; q < 3; q++) { is[q] = (float)(a[q] - b[q]) / (float)d1; was[q] = (float)(b[q] - c[q]) / (float)d0; turn += (is[q] - was[q]) * (is[q] - was[q]); fast += is[q] * is[q]; }
            turn = __builtin_sqrtf(turn); fast = __builtin_sqrtf(fast);
            const float tall = (float)(length_burnt(p, t) - from);
            if (tall > 700.f && turn * (tall + 900.f) > 4.6e6f * (0.8f + 0.4f * (float)(h >> 40 & 255u) / 255.f)) { fall_at(p, t, BROKEN, from, 300, was[0], was[1], was[2] * 0.6f); from = p->fall[p->falls - 1].from; now_ = t; }
            else if (tall > 500.f && fast > 900.f && t - peeled > 11) { fall_at(p, t, PEELED, from, (int32_t)tall - 90, is[0] * 0.5f, is[1] * 0.5f, is[2] * 0.4f); from = p->fall[p->falls - 1].from; now_ = t; peeled = t; }
        }
    }
    /* the newest falls keep their flakes */
    int32_t n = 0, e = p->falls;
    while (e > 0) {
        SmokeFall *f = &p->fall[e - 1];
        const int32_t many = f->kind == PEELED ? 3 : clampi(16 + f->gone / 62, 16, 120) + (f->kind == TAPPED ? 5 : 0);
        if (n + many > SMOKE_FLAKES) break;
        n += many; f->flakes = many; e--;
    }
    n = 0;
    for (; e < p->falls; e++) { p->fall[e].first = n; crumble(p, &p->fall[e], seed); n += p->fall[e].flakes; }
    p->flakes = n;
}
