/* smoke_ash.c: the ash once it leaves the rod.
 *
 * the skin tears into pieces and what it held breaks into lumps. each is three grains bound to one another, and grains fall,
 * strike, slide and lie on each other by one law: a push from where they are, then friction, then the step. every part of it
 * is undone by the same numbers in the other order. friction erases nothing. it is a gear: the digits it takes from a grain's
 * pace are handed to the grain's heat, and the way back takes them out again. so ash that has scattered over the table finds
 * its way back to the coal it broke from, and nothing was written down for it. */
#include "cavity.h"
#include "smoke.h"
#include "smoke_roll.h"

#define FN static inline __attribute__((unused))
enum { ONE = ASH_ONE, STEPS = 4, PULL_ = 190 * ONE / (STEPS * STEPS), CELLS = 64, CELL_LOG2 = 10 + 8 };       /* gravity, in 1/256 of a place a step a step */
static const int32_t AWAY[3][2] = { { 0, 1 }, { 1, 2 }, { 2, 0 } };

FN int32_t root(uint64_t v) { int64_t r = (int64_t)__builtin_sqrt((double)v); while ((uint64_t)(r * r) > v) r--; while ((uint64_t)((r + 1) * (r + 1)) <= v) r++; return (int32_t)r; }
FN uint32_t mix(uint32_t h) { h ^= h >> 15; h *= UINT32_C(0x2C1B3C6D); h ^= h >> 12; h *= UINT32_C(0x297A2D39); return h ^ h >> 15; }

/* ── what each body is made of ─────────────────────────────────────────────────────────────────── */

/* a grain of a body on the rod: how far about it, how far along it and how far out, before it falls */
static void grain_of(const SmokeSkin *s, int32_t b, int32_t i, int32_t o[3]) {
    if (b < ROLL_PIECES) {
        const RollPiece *p = &s->piece[b];
        const int32_t reach = root((uint64_t)(uint32_t)p->nodes << 20), a = (p->tone * 256 + i * 21845) & 65535;         /* 1/1,024 of a node */
        const int32_t r = reach * 38 / 64;
        o[0] = (int32_t)(p->u * 1024.f) + 512 + r * (smoke_sin(a + 16384) >> 4) / 1024; o[0] = o[0] * (65536 / ROLL_A) / 1024;
        o[1] = (int32_t)((int64_t)((int32_t)((p->v + (float)ROLL_FROM) * 1024.f) + 512 + r * (smoke_sin(a) >> 4) / 1024) * (SMOKE_TIP / 32 * ROLL_STEP) / (ROLL_V / 32) / 1024);
        o[2] = SMOKE_RADIUS * 95 / 100;
    } else {                                                                              /* a quarter of the rod, four fifths of a radius long */
        const int32_t k = b - ROLL_PIECES;
        o[0] = (k & 3) * 16384 + 8192 + (i - 1) * 7000; o[1] = SMOKE_LUMP_FROM + (k >> 2) * SMOKE_LUMP + SMOKE_LUMP / 2; o[2] = i == 1 ? SMOKE_RADIUS / 8 : SMOKE_RADIUS * 3 / 4;
    }
}
FN int32_t height_of(const SmokeSkin *s, int32_t b) {
    return b < ROLL_PIECES ? (int32_t)((s->piece[b].v + (float)ROLL_FROM + 0.5f) * (float)ROLL_STEP * ((float)SMOKE_TIP / (float)ROLL_V)) : SMOKE_LUMP_FROM + ((b - ROLL_PIECES) >> 2) * SMOKE_LUMP + SMOKE_LUMP / 2;
}
FN int32_t body_of(const SmokeSkin *s, int32_t i) { return i < s->pieces ? i : ROLL_PIECES + i - s->pieces; }
/* where it is while it is on the rod, in 1/256 of a place */
static void stood(const SmokeSkin *s, int32_t b, const SmokePose *o, const int32_t lean[3], int32_t front, int32_t top, int32_t x[3][3]) {
    for (int i = 0; i < 3; i++) {
        int32_t m[3];
        grain_of(s, b, i, m);
        const int64_t c = (int64_t)smoke_sin(m[0] + 16384) * m[2], n = (int64_t)smoke_sin(m[0]) * m[2];
        const int64_t e = top > front ? (int64_t)(m[1] - front) * 1024 / (top - front) : 0, e2 = e < 0 ? 0 : e > 1024 ? 1048576 : e * e;
        for (int q = 0; q < 3; q++) x[i][q] = o->foot[q] * ONE + (int32_t)(((int64_t)o->axis[q] * m[1] + ((o->ex[q] * c + o->ey[q] * n) >> 14)) >> 6) + (int32_t)((int64_t)lean[q] * e2 >> 12);
    }
}
/* how far the end of the ash leans: as it was laid, and as it is thrown */
void smoke_lean(const SmokePlan *p, const SmokeAsh *a, int64_t t, int32_t out[3]) {
    SmokePose o, u, v;
    smoke_pose(p, t, &o); smoke_pose(p, t - 2, &u); smoke_pose(p, t - 4, &v);
    const int32_t tall = a->top - (SMOKE_TIP - o.burnt), way = a->falls * 40503 + 9000;
    const int64_t droop = (int64_t)tall * tall / SMOKE_RADIUS * 17 / 1000;
    int64_t far_ = 0, l[3];
    for (int q = 0; q < 3; q++) {
        l[q] = (int64_t)(o.tip[q] - 2 * u.tip[q] + v.tip[q]) * -11 * tall / (100 * SMOKE_RADIUS) + (droop * (((int64_t)o.ex[q] * smoke_sin(way) + (int64_t)o.ey[q] * smoke_sin(way + 16384)) >> 14) >> 14);
        far_ += l[q] * l[q];
    }
    const int64_t most = (int64_t)tall * 16 / 100, r = root((uint64_t)far_);
    for (int q = 0; q < 3; q++) out[q] = (int32_t)(r > most && r ? l[q] * (most > 0 ? most : 0) / r : l[q]);
}

/* what the looks make: whether it breaks, what leaves the rod and how, who is awake, and what pushes them */
static struct {
    int32_t broken; uint8_t leaves[ASH_BODIES]; int32_t stood[ASH_BODIES][3][3], thrown[ASH_BODIES][3][3];
    int32_t head[CELLS][CELLS], next[ASH_BODIES], awake[ASH_BODIES], n, push[ASH_BODIES][3][3]; uint8_t on[ASH_BODIES][3];
    int32_t rest[ASH_BODIES][3], stand[ASH_BODIES], air[ASH_BODIES], known;
} M;

/* ── when it breaks ────────────────────────────────────────────────────────────────────────────── */

/* the place along the rod above which it lets go at a date, or 0. a tap breaks it at the coal. its own weight does when it
 * has grown too long. and it breaks when the hand turns short and the ash would go on as it went. */
static int32_t breaks_above(const SmokePlan *p, const SmokeAsh *a, int64_t t) {
    if (t < 1 || a->falls == ASH_FALLS) return 0;
    const int32_t front = SMOKE_TIP - (int32_t)((int64_t)(SMOKE_TIP - SMOKE_END) * smoke_burnt(p, t) / SMOKE_N), tall = a->top - front;
    if (tall < 500) return 0;
    const uint32_t h = mix((uint32_t)a->falls * 977u + 5u);
    const CavityInput *l;
    const int32_t i = inputs_last(3, t, &l);
    if (i >= 0 && l[i].date == t) return front + 260;
    if (tall > 7200 + (int32_t)(h % 2600u)) return front + 420;
    SmokePose o, u, v;
    smoke_pose(p, t, &o); smoke_pose(p, t - 1, &u); smoke_pose(p, t - 2, &v);
    int64_t j = 0; for (int q = 0; q < 3; q++) { const int64_t d = o.tip[q] - 2 * u.tip[q] + v.tip[q]; j += d * d; }
    return (int64_t)root((uint64_t)j) * (tall + 900) > INT64_C(3600) * (900 + (int32_t)(h >> 20 & 511u)) ? front + 300 : 0;
}
static void breaks(const SmokePlan *p, const SmokeAsh *a, int64_t t) { M.broken = breaks_above(p, a, t); }
static void broke_at(const SmokeAsh *a, int64_t t) { M.broken = a->falls && a->fall[a->falls - 1].date == t ? a->top : 0; }       /* the same, once it has broken */
/* a look: which bodies leave the rod at a date when it breaks above a place, where each stands then and with what pace */
static void parts(const SmokeAsh *a, const SmokeSkin *s, const SmokePlan *p, int64_t t, int32_t from) {
    SmokePose o, u; int32_t l0[3], l1[3];
    smoke_pose(p, t, &o); smoke_pose(p, t - 1, &u); smoke_lean(p, a, t, l0); smoke_lean(p, a, t - 1, l1);
    const int32_t f0 = SMOKE_TIP - o.burnt, f1 = SMOKE_TIP - u.burnt;
    /* a tap throws it across its own shake; by its own weight it goes where it leans */
    const CavityInput *l; const int32_t i_ = inputs_last(3, t, &l), tap = i_ >= 0 && l[i_].date == t;
    const int32_t way = tap ? (int32_t)(l[i_].word & 65535u) + (a->falls & 1 ? 32768 : 0) : a->falls * 40503 + 9000 + 16384, hard = tap ? 420 : 150, kick[2] = { smoke_sin(way + 16384) * hard >> 14, smoke_sin(way) * hard >> 14 };
    for (int32_t i = 0; i < s->pieces + SMOKE_LUMPS; i++) {
        const int32_t b = body_of(s, i), h = height_of(s, b);
        M.leaves[b] = (a->fell[b] < 0 || a->fell[b] == (int32_t)t) && h >= from && h <= a->top + SMOKE_RADIUS;
        if (!M.leaves[b]) continue;
        int32_t w[3][3], (*x)[3] = M.stood[b];
        stood(s, b, &o, l0, f0, a->top, x); stood(s, b, &u, l1, f1, a->top, w);
        /* it comes apart as it goes: each a little by itself, and turning */
        const uint32_t e = mix((uint32_t)b * 31u + (uint32_t)t), e_ = mix(e + 77u);
        const int32_t go[3] = { (int32_t)(e & 127u) - 64 + kick[0], (int32_t)(e >> 7 & 127u) - 64 + kick[1], (int32_t)(e >> 14 & 127u) - 40 }, spin[3] = { (int32_t)(e_ & 127u) - 64, (int32_t)(e_ >> 7 & 127u) - 64, (int32_t)(e_ >> 14 & 127u) - 64 };
        for (int g = 0; g < 3; g++) for (int c = 0; c < 3; c++) {
            const int c1 = c == 2 ? 0 : c + 1, c2 = c ? c - 1 : 2;
            const int64_t r1 = x[g][c1] - (int64_t)(x[0][c1] + (int64_t)x[1][c1] + x[2][c1]) / 3, r2 = x[g][c2] - (int64_t)(x[0][c2] + (int64_t)x[1][c2] + x[2][c2]) / 3;
            M.thrown[b][g][c] = (x[g][c] - w[g][c]) / STEPS + go[c] * 64 + (int32_t)((spin[c1] * r2 - spin[c2] * r1) >> 12);
        }
    }
}

/* ── how it moves ──────────────────────────────────────────────────────────────────────────────── */

FN int32_t cell(int32_t v) { v >>= CELL_LOG2; return v < 0 ? 0 : v >= CELLS ? CELLS - 1 : v; }
static void enter(const SmokeAsh *a, int32_t b) {
    const AshBody *q = &a->body[b];
    int32_t *h = &M.head[cell((q->x[0][1] + q->x[1][1] + q->x[2][1]) / 3)][cell((q->x[0][0] + q->x[1][0] + q->x[2][0]) / 3)];
    M.next[b] = *h; *h = b;
}
static void known(const SmokeSkin *s) {
    if (M.known) return;
    static const SmokePose up = { { 0, 0, 0 }, { 0, 0, 16384 }, { 16384, 0, 0 }, { 0, 16384, 0 }, { 0, 0, 0 }, 0 }; const int32_t none[3] = { 0, 0, 0 };
    for (int32_t i = 0; i < s->pieces + SMOKE_LUMPS; i++) {
        const int32_t b = body_of(s, i); int32_t x[3][3];
        stood(s, b, &up, none, 0, 0, x);
        for (int e = 0; e < 3; e++) { uint64_t d = 0; for (int c = 0; c < 3; c++) { const int64_t v = x[AWAY[e][1]][c] - x[AWAY[e][0]][c]; d += (uint64_t)(v * v); } M.rest[b][e] = root(d); }
        const int32_t n = b < ROLL_PIECES ? s->piece[b].nodes : 999;
        M.stand[b] = (b < ROLL_PIECES ? 45 : SMOKE_LUMP * 2 / 5) * ONE; M.air[b] = n < 6 ? 12 : n < 20 ? 24 : 64;
    }
    M.known = 1;
}
/* what pushes each grain from where they all are: its weight, the table, its two bonds, the rod, and whatever it lies on */
static void pushes(const SmokeAsh *a, const SmokeSkin *s, const SmokePlan *p, int64_t t, int64_t step) {
    if (!M.n) return;
    SmokePose o_; const SmokePose *o = &o_; smoke_pose(p, t, &o_);
    __builtin_memset(M.head, 0xff, sizeof M.head);
    for (int32_t i = 0; i < s->pieces + SMOKE_LUMPS; i++) {
        const int32_t b = body_of(s, i);
        if (a->fell[b] < 0) continue;
        M.on[b][0] = 255; enter(a, b);                                                             /* one that lies still is only lain on */
    }
    for (int32_t k = 0; k < M.n; k++) {
        const int32_t b = M.awake[k]; const AshBody *q = &a->body[b];
        for (int g = 0; g < 3; g++) {
            const int32_t under = M.stand[b] - q->x[g][2];
            M.push[b][g][0] = M.push[b][g][1] = 0; M.push[b][g][2] = -PULL_ + (under > 0 ? under / 2 : 0); M.on[b][g] = under > -4 * ONE;
        }
        for (int e = 0; e < 3; e++) {
            const int32_t i = AWAY[e][0], j = AWAY[e][1]; int64_t d[3]; uint64_t l2 = 0;
            for (int c = 0; c < 3; c++) { d[c] = q->x[j][c] - q->x[i][c]; l2 += (uint64_t)(d[c] * d[c]); }
            const int64_t l = root(l2), f = (l - M.rest[b][e]) * 3 / 16;
            if (l) for (int c = 0; c < 3; c++) { const int32_t w = (int32_t)(d[c] * f / l); M.push[b][i][c] += w; M.push[b][j][c] -= w; }
        }
    }
    for (int32_t k = 0; k < M.n; k++) {
        const int32_t b = M.awake[k]; const AshBody *q = &a->body[b];
        for (int g = 0; g < 3; g++) {
            const int32_t *x = q->x[g];
            /* out of the rod */
            int64_t r[3], along = 0, d2 = 0;
            for (int c = 0; c < 3; c++) { r[c] = x[c] - (int64_t)o->foot[c] * ONE; along += r[c] * o->axis[c]; }
            along >>= 14;
            const int64_t over = (int64_t)(SMOKE_TIP - o->burnt + 200) * ONE - along;             /* how far under the end of the rod */
            if (along > -SMOKE_RADIUS * ONE && over > 0) {
                for (int c = 0; c < 3; c++) { r[c] -= along * o->axis[c] >> 14; d2 += r[c] * r[c]; }
                const int64_t l = root((uint64_t)d2), in = (SMOKE_RADIUS + 60) * ONE - l;
                if (in > 0 && l > ONE) {                                                         /* it is put out the shorter way: off its end, or off its side */
                    const int64_t f = (in < over ? in : over) < 160 * ONE ? (in < over ? in : over) : 160 * ONE;
                    for (int c = 0; c < 3; c++) M.push[b][g][c] += (int32_t)(in < over ? r[c] * f / l / 4 : o->axis[c] * f / 65536);
                    M.on[b][g] |= 2;
                }
            }
            /* and onto what is under it: the push is shared over the three grains it presses on, to the last unit */
            const int32_t cx = cell(x[0]), cy = cell(x[1]);
            for (int32_t v = cy - 1; v <= cy + 1; v++) for (int32_t u = cx - 1; u <= cx + 1; u++) {
                if (u < 0 || v < 0 || u >= CELLS || v >= CELLS) continue;
                for (int32_t m = M.head[v][u]; m >= 0; m = M.next[m]) {
                    if (m == b) continue;
                    const AshBody *y = &a->body[m];
                    if (M.on[m][0] != 255) { const int64_t now = step - (int64_t)a->fell[m] * STEPS; if (!((y->met[0] && y->met[0] < now) || (y->met[1] && y->met[1] < now) || (y->met[2] && y->met[2] < now))) continue; }     /* only onto what has come down */
                    const int64_t ax = y->x[1][0] - y->x[0][0], ay = y->x[1][1] - y->x[0][1], bx = y->x[2][0] - y->x[0][0], by = y->x[2][1] - y->x[0][1], px = x[0] - y->x[0][0], py = x[1] - y->x[0][1], det = ax * by - ay * bx;
                    if (det < (INT64_C(1) << 28) && det > -(INT64_C(1) << 28)) continue;                    /* it stands on edge */
                    const int64_t w1 = (px * by - py * bx) * 1024 / det, w2 = (ax * py - ay * px) * 1024 / det, w0 = 1024 - w1 - w2;
                    if (w0 < -300 || w1 < -300 || w2 < -300) continue;
                    const int64_t h = (w0 * y->x[0][2] + w1 * y->x[1][2] + w2 * y->x[2][2]) >> 10, in = h + M.stand[m] + M.stand[b] - x[2];
                    if (in <= 0 || in > (M.stand[m] + M.stand[b]) * 2 + 500 * ONE) continue;
                    const int32_t f = (int32_t)((in < 160 * ONE ? in : 160 * ONE) / 4);
                    M.push[b][g][2] += f; M.on[b][g] |= 1;
                    if (a->fell[m] >= 0 && M.on[m][0] != 255) { const int32_t f1 = (int32_t)(f * w1 >> 10), f2 = (int32_t)(f * w2 >> 10); M.push[m][0][2] -= f - f1 - f2; M.push[m][1][2] -= f1; M.push[m][2][2] -= f2; }
                }
            }
        }
    }
}
/* a look: who has fallen so lately that it still moves */
static void wakes(const SmokeAsh *a, const SmokeSkin *s, int64_t t) {
    M.n = 0;
    if (a->falls) for (int32_t i = 0; i < s->pieces + SMOKE_LUMPS; i++) { const int32_t b = body_of(s, i); if (a->fell[b] >= 0 && t - a->fell[b] < ASH_AWAKE) M.awake[M.n++] = b; }
}

/* the law itself is written in glean, once and forward: law/smoke_ash.lean. this is how it is said in c, out and back */
#include "smoke_ash.inc"

void smoke_ash_date(SmokeAsh *a, const SmokeSkin *s, const SmokePlan *p, int64_t t, int dir) {
    known(s);
    if (dir > 0) ash_date(a, s, p, t); else ash_date_back(a, s, p, t);
}
void smoke_ash_new(SmokeAsh *a) { __builtin_memset(a, 0, sizeof *a); a->top = SMOKE_TIP; for (int32_t b = 0; b < ASH_BODIES; b++) a->fell[b] = -1; }
uint32_t smoke_ash_held(const SmokeAsh *a) {
    uint32_t bad = 0;
    for (int32_t b = 0; b < ASH_BODIES; b++) if (a->fell[b] < 0) { const AshBody *q = &a->body[b]; for (int g = 0; g < 3; g++) { bad += q->met[g] != 0; for (int c = 0; c < 3; c++) bad += q->x[g][c] || q->v[g][c] || q->heat[g][c]; } }
    for (int32_t k = a->falls; k < ASH_FALLS; k++) bad += a->fall[k].date || a->fall[k].top;
    return bad;
}
