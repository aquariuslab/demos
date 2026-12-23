/* smoke_body.c: the cigarette on the glass. paper, leaf, filament and ash are laid as grains and lit as grains. */
#include "smoke_body.h"

#define FN static inline __attribute__((unused))
enum { SKIN, SHRED, TOW, RIM, PLUG, HELD = 60000 };
#define R_ ((float)SMOKE_RADIUS / 65536.f)
#define CELL ((float)SMOKE_TIP / 65536.f / ROLL_V)         /* a cell of the paper along it */
#define TURN (6.2831853f)
static const float KEY[3] = { -0.5300f, 0.5642f, 0.6331f }, LOW[3] = { 0.8353f, 0.4914f, 0.2457f };
static const float AIM[3] = { 0.5f, 0.5f, 0.80f };

FN float dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
FN void cross(const float a[3], const float b[3], float o[3]) { o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0]; }
FN void unit(float v[3]) { const float k = 1.f / __builtin_sqrtf(dot(v, v) + 1e-24f); v[0] *= k; v[1] *= k; v[2] *= k; }
FN float fmin_(float a, float b) { return a < b ? a : b; }
FN float fmax_(float a, float b) { return a > b ? a : b; }
FN float clamp01(float a) { return fmin_(fmax_(a, 0.f), 1.f); }
FN float smooth(float a, float b, float x) { const float t = clamp01((x - a) / (b - a)); return t * t * (3.f - 2.f * t); }
FN float cosf_(int32_t turn) { return (float)smoke_sin(turn + 16384) * (1.f / 16384.f); }
FN float sinf_(int32_t turn) { return (float)smoke_sin(turn) * (1.f / 16384.f); }
FN float gauss(float d2, float s) { return f4_exp2n(f4_set(fmax_(-0.7213475f * d2 / (s * s), -60.f)))[0]; }

typedef struct { float ex[3], ey[3], ax[3], at[3], bend[3]; } Frame;                         /* the cigarette as the lens has it */
FN void to_lens(const CavityLens *l, const float v[3], float o[3], float sign) {             /* sign -1: what the black gloss shows */
    const float w[3] = { v[0], v[1], v[2] * sign };
    o[0] = dot(w, l->right); o[1] = dot(w, l->up); o[2] = dot(w, l->ahead);
}
static void frame_of(const SmokeStick *k, const CavityLens *l, Frame *f, float sign) {
    const float w[3] = { k->foot[0] - l->at[0], k->foot[1] - l->at[1], k->foot[2] * sign - l->at[2] };
    f->at[0] = dot(w, l->right); f->at[1] = dot(w, l->up); f->at[2] = dot(w, l->ahead);
    to_lens(l, k->ex, f->ex, sign); to_lens(l, k->ey, f->ey, sign); to_lens(l, k->axis, f->ax, sign); to_lens(l, k->bend, f->bend, sign);
}
/* a ring of the rod about a place on its axis: whether any of it falls on this lane's rows, and on the columns that are asked */
FN int ring(const GrainGlass *G, const Frame *f, const float at[3], float tall) {
    if (at[2] < R_ + 0.03f) return at[2] > 0.f;
    const float k = G->F / (at[2] - R_), x = G->cx + G->F * at[0] / at[2], y = G->cy - G->F * at[1] / at[2], r = k * R_ * 1.25f + 2.f;
    if (x + r < (float)G->x0 || x - r > (float)G->x1) return 0;
    const float a = __builtin_sqrtf(f->ex[1] * f->ex[1] + f->ey[1] * f->ey[1]) + 0.25f * (__builtin_sqrtf(f->ex[2] * f->ex[2] + f->ey[2] * f->ey[2])), h = k * (1.25f * R_ * (a < 1.f ? a : 1.f) + tall * (f->ax[1] < 0.f ? -f->ax[1] : f->ax[1]) + 0.12f * R_) + 2.f;
    return grain_mine(G, y - h, y + h);
}
#define TAG(kind, x) ((uint32_t)(kind) << 28 | (uint32_t)(x))

/* the paper, whole: a node is eight cells by eight */
static void lay_paper(GrainGlass *G, const SmokeStick *k, const Frame *f, int by) {      /* by 2: as the gloss has it, four nodes in one */
    const float step = ROLL_STEP * CELL, wide = R_ * 0.039290f * 1.004f * (float)by;
    float c[ROLL_A], s[ROLL_A], high[ROLL_A], deep[ROLL_A];                                 /* and how high and how deep each stands about the axis */
    for (int i = 0; i < ROLL_A; i += by) { const int32_t a = (int32_t)(((float)i + 0.5f * (float)by) * (65536.f / ROLL_A)); c[i] = cosf_(a); s[i] = sinf_(a); high[i] = (f->ex[1] * c[i] + f->ey[1] * s[i]) * R_; deep[i] = (f->ex[2] * c[i] + f->ey[2] * s[i]) * R_; }
    const int end = (int)((k->front - 0.40f * R_) / step);
    for (int j = 0; j + by <= ROLL_B && j < end; j += by) {
        const float z = ((float)j + 0.5f * (float)by) * step, mid[3] = { f->at[0] + f->ax[0] * z, f->at[1] + f->ax[1] * z, f->at[2] + f->ax[2] * z };
        if (!ring(G, f, mid, step * (float)by)) continue;
        const float some = mid[0] * f->ex[0] + mid[1] * f->ex[1] + mid[2] * f->ex[2], other = mid[0] * f->ey[0] + mid[1] * f->ey[1] + mid[2] * f->ey[2];
        for (int i = 0; i < ROLL_A; i += by) {
            if (some * c[i] + other * s[i] + R_ >= 0.f) continue;                                 /* its face is turned away */
            const float iz = G->F / fmax_(mid[2] + deep[i], 0.03f), y = G->cy - (mid[1] + high[i]) * iz;
            if (!grain_mine(G, y - step * (float)by * iz - 2.f, y + step * (float)by * iz + 2.f)) continue;
            Grain g;
            for (int q = 0; q < 3; q++) { g.n[q] = f->ex[q] * c[i] + f->ey[q] * s[i]; g.a[q] = f->ey[q] * c[i] - f->ex[q] * s[i]; g.b[q] = f->ax[q]; g.p[q] = mid[q] + g.n[q] * R_; }
            g.u = ((float)i + 0.5f * (float)by) * ROLL_STEP; g.v = ((float)j + 0.5f * (float)by) * ROLL_STEP; g.s = (z - k->front) / R_; g.tag = TAG(SKIN, 0);
            grain_lay(G, &g, wide, step * 0.503f * (float)by);
        }
    }
}
/* a body of ash that has left the rod, as the lens has it: its middle, and a step about, along and out of it. where its three
 * grains are is where all of it is */
typedef struct { float p[3], a[3], b[3], n[3], y, h, age; int on, mine; } Body;            /* and where it is on the glass, how far it reaches there, and the dates since it left */
static void body_of(const SmokeRoll *r, const SmokeStick *k, const CavityLens *l, int32_t b, float sign, Body *o) {
    const SmokeFallen *f = &k->fallen[b]; float x[3][3];
    o->on = f->age >= 0.f; o->age = f->age;
    if (!o->on) return;
    for (int g = 0; g < 3; g++) { const float w[3] = { f->x[g][0] - l->at[0], f->x[g][1] - l->at[1], f->x[g][2] * sign - l->at[2] }; x[g][0] = dot(w, l->right); x[g][1] = dot(w, l->up); x[g][2] = dot(w, l->ahead); }
    if (b < ROLL_PIECES) {
        const RollPiece *p = &r->skin.piece[b]; const float m = 2.f / (3.f * 0.594f * __builtin_sqrtf((float)p->nodes));
        for (int c = 0; c < 3; c++) { o->p[c] = (x[0][c] + x[1][c] + x[2][c]) * (1.f / 3.f); o->a[c] = 0.f; o->b[c] = 0.f; for (int g = 0; g < 3; g++) { const int32_t t = p->tone * 256 + g * 21845; o->a[c] += x[g][c] * cosf_(t) * m; o->b[c] += x[g][c] * sinf_(t) * m; } }
        cross(o->a, o->b, o->n); unit(o->n);
    } else {
        for (int c = 0; c < 3; c++) { o->a[c] = 0.5f * (x[0][c] + x[2][c]) - x[1][c]; o->b[c] = x[2][c] - x[0][c]; }
        unit(o->a); unit(o->b); cross(o->a, o->b, o->n); unit(o->n); cross(o->n, o->a, o->b);
        for (int c = 0; c < 3; c++) o->p[c] = x[1][c] - o->a[c] * R_ * 0.125f;
    }
    const float reach = b < ROLL_PIECES ? R_ * (0.12f + 0.11f * __builtin_sqrtf((float)r->skin.piece[b].nodes)) : 1.2f * R_, i = 1.f / fmax_(o->p[2], 0.04f);
    o->y = l->cy - l->F * o->p[1] * i; o->h = o->p[2] < reach + 0.04f ? 1e6f : l->F * reach * i + 2.f;
}
static struct { SmokeStick k; Frame f; Body body[ASH_BODIES]; int any; } stands[2];       /* as the lens has it, and as the black gloss does */
static int16_t tow_y[ROLL_TOW][2]; static float tow_wide;                                    /* the rows each filament of the filter may be on, and how wide it stands when it stands for others too */
static const Body *bodies;
static int32_t holds;                                       /* the grains that hold their light */
/* where it burns, and the ash over it: grains of two cells by two. each goes with its piece, which shrinks about its middle and curls */
static void lay_ash(GrainGlass *G, const SmokeRoll *r, const SmokeStick *k, const Frame *f, int any) {
    static float c[ROLL_ROUND], s[ROLL_ROUND];
    if (c[0] == 0.f) for (int i = 0; i < ROLL_ROUND; i++) { const int32_t a = (int32_t)(((float)i + 0.5f) * (65536.f / ROLL_ROUND)); c[i] = cosf_(a); s[i] = sinf_(a); }
    const float fine = 2.f * CELL, z_ = f->at[2] + f->ax[2] * k->front, node = TURN / ROLL_A;
    const float cell = fine * G->F / fmax_(z_, 0.03f), lie = f->ax[2] * f->ax[2] < 0.96f ? __builtin_sqrtf(1.f - f->ax[2] * f->ax[2]) : 0.2f;
    const int by = cell * cell * lie < 2.4f ? 2 : 1, far_ = cell < 2.6f ? 2 : 1;                   /* where one has not two observers to itself four go together, and what lies about sooner than what stands */
    const float half = 0.5f * (float)by * TURN / ROLL_ROUND * R_ * 1.22f, tall = 0.5f * (float)by * fine * 1.22f, ash = fmax_(k->top - k->front, 0.05f * R_);
    int y0 = ((int)((k->front - 0.40f * R_) / (ROLL_STEP * CELL)) - ROLL_FROM) * ROLL_FINE, y1 = (int)((k->top + 0.45f * R_) / fine) - ROLL_FROM * ROLL_FINE;    /* from where the last whole row ends */
    if (y0 < 0) y0 = 0;
    if (y1 > ROLL_SKIN) y1 = ROLL_SKIN;
    for (int y = y0; y < y1; y += by) {
        const float zr = ((float)(ROLL_FROM * ROLL_FINE + y) + 0.5f * (float)by) * fine, er = clamp01((zr - k->front) / ash), e2r = er * er, mid[3] = { f->at[0] + f->ax[0] * zr + f->bend[0] * e2r, f->at[1] + f->ax[1] * zr + f->bend[1] * e2r, f->at[2] + f->ax[2] * zr + f->bend[2] * e2r };
        const int here = zr < k->top + 0.9f * R_ && ring(G, f, mid, 0.55f * R_);              /* a piece shrinks about its middle, so a grain may stand a little off its row */
        if (!here) continue;
        for (int x = 0; x < ROLL_ROUND; x += by) {
        { const float iz = G->F / fmax_(mid[2] + (f->ex[2] * c[x] + f->ey[2] * s[x]) * R_, 0.03f), y_ = G->cy - (mid[1] + (f->ex[1] * c[x] + f->ey[1] * s[x]) * R_) * iz, h_ = 0.32f * R_ * iz + 2.f; if (!grain_mine(G, y_ - h_, y_ + h_)) continue; }
        const uint16_t of = r->skin.of[y][x];
        const Body *off = &bodies[of];
        if (off->on) continue;
        const RollPiece *p = &r->skin.piece[of];
        if ((p->v + ROLL_FROM + 0.5f) * ROLL_STEP * CELL > k->top + 0.5f * R_) continue;
        const float fx = ((float)x + 0.5f * (float)by) / ROLL_FINE - 0.5f, fy = ((float)y + 0.5f * (float)by) / ROLL_FINE - 0.5f;
        float du = fx - p->u; if (du > ROLL_A * 0.5f) du -= ROLL_A; if (du < -ROLL_A * 0.5f) du += ROLL_A;
        const float dv = fy - p->v;
        const float z0 = (float)(ROLL_FROM * ROLL_FINE + y) * fine + 0.5f * (float)by * fine, sg = (z0 - k->front) / R_, a = smooth(-0.02f, 0.75f, sg);
        const float shrink = 0.13f * a, turn = -du * shrink * node, z = z0 - dv * shrink * ROLL_STEP * CELL;
        const float q = 0.0042f * p->lift * a, tu = ((float)(p->tone & 15) - 7.5f) * 0.0011f * a, tv = ((float)(p->tone >> 4 & 15) - 7.5f) * 0.0011f * a;
        const float d2 = du * du + dv * dv, w = 1.f / (1.f + d2 * 0.045f), lift = 1.f - 0.055f * a + q * d2 * w + tu * du + tv * dv;      /* it curls away from its middle, and less where it is wide */
        const float lu = (2.f * q * w * w * du + tu) / node, lv = (2.f * q * w * w * dv + tv) / node;
        const int xi = x + (by >> 1); const float c0 = by == 2 ? 0.5f * (c[xi - 1] + c[xi]) : c[x], s0 = by == 2 ? 0.5f * (s[xi - 1] + s[xi]) : s[x], c1 = c0 - s0 * turn, s1 = s0 + c0 * turn;
        const float e = clamp01((z - k->front) / ash), e2 = e * e;
        Grain g;
        for (int i = 0; i < 3; i++) { g.n[i] = f->ex[i] * c1 + f->ey[i] * s1; g.a[i] = f->ey[i] * c1 - f->ex[i] * s1; g.b[i] = f->ax[i]; g.p[i] = f->at[i] + f->ax[i] * z + g.n[i] * R_ * lift + f->bend[i] * e2; }
        for (int i = 0; i < 3; i++) { const float n = g.n[i]; g.n[i] -= lu * g.a[i] + lv * g.b[i]; g.a[i] += lu * n; g.b[i] += lv * n; }
        unit(g.n); unit(g.a); cross(g.n, g.a, g.b);
        uint32_t back = 0;
        if (dot(g.n, g.p) >= 0.f) { if (sg < 0.05f) continue; back = 1u << 27; for (int i = 0; i < 3; i++) { g.n[i] = -g.n[i]; g.a[i] = -g.a[i]; } }
        g.u = (float)(2 * x + by); g.v = (float)(ROLL_FROM * ROLL_STEP + 2 * y + by); g.s = sg; g.tag = TAG(SKIN, (uint32_t)of | back | 1u << 26);
        grain_lay(G, &g, half * (1.f - shrink), tall * (1.f - shrink));
        }
    }
    /* and the pieces that have left the rod, each in its own rows and columns. they keep their curl */
    for (int32_t of = 0; any && of < r->skin.pieces; of++) {
        const Body *off = &bodies[of]; const RollPiece *p = &r->skin.piece[of];
        if (!off->mine) continue;
        const int xm = (int)(p->u * ROLL_FINE), go = far_ > by ? far_ : by;
        for (int y = p->y0; y < p->y1; y += go) for (int e = p->x0 & -2; e < p->x0 + p->wide; e += go) {
            int x = (xm & -2) + e; x = x < 0 ? x + ROLL_ROUND : x >= ROLL_ROUND ? x - ROLL_ROUND : x;
            if (r->skin.of[y][x] != of) continue;
            const float fx = ((float)x + 0.5f * (float)by) / ROLL_FINE - 0.5f, fy = ((float)y + 0.5f * (float)by) / ROLL_FINE - 0.5f;
            float du = fx - p->u; if (du > ROLL_A * 0.5f) du -= ROLL_A; if (du < -ROLL_A * 0.5f) du += ROLL_A;
            const float dv = fy - p->v;
            const float d2 = du * du + dv * dv, w = 1.f / (1.f + d2 * 0.045f), q = 0.0042f * p->lift, sh = 0.87f;
            const float more = (float)(far_ > by ? 2 : 1);
            Grain g;
            for (int i = 0; i < 3; i++) { g.p[i] = off->p[i] + (off->a[i] * du + off->b[i] * dv) * sh + off->n[i] * (q * d2 * w - 0.02f) * R_; g.n[i] = off->n[i]; g.a[i] = off->a[i]; g.b[i] = off->b[i]; }
            const float lu = 2.f * q * w * w * du / node, lv = 2.f * q * w * w * dv / node;
            unit(g.a); unit(g.b);
            for (int i = 0; i < 3; i++) g.n[i] -= lu * g.a[i] + lv * g.b[i];
            unit(g.n); cross(g.n, g.a, g.b); unit(g.b);
            uint32_t back = 0;
            if (dot(g.n, g.p) >= 0.f) { back = 1u << 27; for (int i = 0; i < 3; i++) { g.n[i] = -g.n[i]; g.a[i] = -g.a[i]; } }
            g.u = (float)(2 * x + by); g.v = (float)(ROLL_FROM * ROLL_STEP + 2 * y + by); g.s = 0.55f + 0.02f * off->age; if (g.s > 1.3f) g.s = 1.3f;
            g.tag = TAG(SKIN, (uint32_t)of | back | 3u << 25);
            grain_lay(G, &g, half * sh * more, tall * sh * more);
        }
    }
}
/* the links of the leaf that can be seen, and the rows each may be on: listed once when it moves, and then a band passes over
 * those that are not its own */
typedef struct { int16_t y, h, shred; int8_t m, link; } Leaf;
static Leaf leaves[8 * ROLL_SHREDS * ROLL_LINKS]; static int32_t leaves_n;
static void list_leaf(const SmokeRoll *r, const SmokeStick *k, const Frame *f, const CavityLens *l, int any) {
    const float P = ROLL_PERIOD * R_; const int32_t m0 = (int32_t)((k->front - 0.7f * R_) / P) - 1, m1 = (int32_t)((any ? (float)SMOKE_TIP / 65536.f : k->top) / P) + 1;
    const float lean = f->bend[0] != 0.f || f->bend[1] != 0.f || f->bend[2] != 0.f ? 0.80f * R_ : 0.30f * R_;
    leaves_n = 0;
    for (int32_t m = m0 < 0 ? 0 : m0; m <= m1 && m < 8; m++) {
        const int32_t a = (int32_t)((uint32_t)m * 25032u); const float c = cosf_(a), s = sinf_(a);
        for (int32_t i = 0; i < ROLL_SHREDS; i++) for (int32_t j = 0; j < r->shred[i].links; j++) {
            const RollLink *o = &r->shred[i].link[j]; const float z = ((float)m * ROLL_PERIOD + o->p[2]) * R_;
            if (z < k->front - 0.6f * R_ || z > (float)SMOKE_TIP / 65536.f || (!any && z > k->top + 0.5f * R_)) continue;
            const float X = (o->p[0] * c - o->p[1] * s) * R_, Y = (o->p[0] * s + o->p[1] * c) * R_; float y = 0.f, h = 0.f;
            if (any) {
                const int32_t part = (int32_t)((z * 65536.f - (float)SMOKE_LUMP_FROM) * (1.f / SMOKE_LUMP)), lump = ROLL_PIECES + part * 4 + (Y >= 0.f ? (X >= 0.f ? 0 : 1) : (X < 0.f ? 2 : 3));
                if (part >= 0 && lump < ASH_BODIES && bodies[lump].on) { y = bodies[lump].y; h = bodies[lump].h; } else if (z > k->top + 0.5f * R_) continue;
            }
            if (h == 0.f) { const float iz = l->F / fmax_(f->at[2] + f->ax[2] * z + f->ex[2] * X + f->ey[2] * Y, 0.04f); y = l->cy - (f->at[1] + f->ax[1] * z + f->ex[1] * X + f->ey[1] * Y) * iz; h = lean * iz + 2.f; }
            leaves[leaves_n++] = (Leaf){ (int16_t)fmin_(fmax_(y, -16000.f), 16000.f), (int16_t)fmin_(h + 1.f, 16000.f), (int16_t)i, (int8_t)m, (int8_t)j };
        }
    }
}
/* the leaf where it burns and under the ash. the packing comes again after a length of the rod, turned by the golden angle */
static void lay_leaf(GrainGlass *G, const SmokeRoll *r, const SmokeStick *k, const Frame *f) {
    const float ash = fmax_(k->top - k->front, 0.05f * R_);
    float c = 1.f, s = 0.f; int32_t turned = 0;
    for (int32_t at_ = 0; at_ < leaves_n; at_++) {
        const Leaf *e_ = &leaves[at_];
        if (e_->y + e_->h < G->y0 || e_->y - e_->h >= G->y1) continue;
        if (e_->m != turned) { turned = e_->m; const int32_t a = (int32_t)((uint32_t)turned * 25032u); c = cosf_(a); s = sinf_(a); }
        const int32_t i = e_->shred, j = e_->link; const RollShred *q = &r->shred[i]; const RollLink *o = &q->link[j];
        const float z = ((float)turned * ROLL_PERIOD + o->p[2]) * R_, sg = (z - k->front) / R_, X = o->p[0] * c - o->p[1] * s, Y = o->p[0] * s + o->p[1] * c;
        const int32_t part = (int32_t)((z * 65536.f - (float)SMOKE_LUMP_FROM) * (1.f / SMOKE_LUMP)), quarter = Y >= 0.f ? (X >= 0.f ? 0 : 1) : (X < 0.f ? 2 : 3), lump = ROLL_PIECES + part * 4 + quarter;
        const Body *off = part >= 0 && lump < ASH_BODIES && bodies[lump].on ? &bodies[lump] : (const Body *)0;
        if (off && !off->mine) continue;
        const RollLink *n = &q->link[j + 1 < q->links ? j + 1 : j], *w = &q->link[j ? j - 1 : 0];
        const float gone = smooth(0.1f, 1.1f, sg), shrink = 1.f - 0.16f * gone, e = clamp01((z - k->front) / ash), e2 = e * e;
        float t[3] = { n->p[0] - w->p[0], n->p[1] - w->p[1], n->p[2] - w->p[2] }; unit(t);
        float d[3]; cross(t, o->w, d); unit(d);
        Grain g;
#define TO(v, u, k_) for (int b = 0; b < 3; b++) (u)[b] = (f->ex[b] * ((v)[0] * c - (v)[1] * s) + f->ey[b] * ((v)[0] * s + (v)[1] * c) + f->ax[b] * (v)[2]) * (k_)
        float p[3] = { o->p[0] * (1.f - 0.09f * gone), o->p[1] * (1.f - 0.09f * gone), 0.f }, at[3];
        if (off) {                                                                        /* its quarter has left the rod: the same place in it, about its own middle */
            const float cq = quarter == 0 || quarter == 3 ? 0.70710678f : -0.70710678f, sq = quarter < 2 ? 0.70710678f : -0.70710678f, zc = ((float)(SMOKE_LUMP_FROM + part * SMOKE_LUMP + SMOKE_LUMP / 2)) / 65536.f;
#define OFF_(v, u, k_) do { const float x_ = (v)[0] * c - (v)[1] * s, y_ = (v)[0] * s + (v)[1] * c, r_ = x_ * cq + y_ * sq, t_ = y_ * cq - x_ * sq; for (int b = 0; b < 3; b++) (u)[b] = (off->a[b] * r_ + off->b[b] * t_ + off->n[b] * (v)[2]) * (k_); } while (0)
            OFF_(p, at, R_); OFF_(t, g.a, 1.f); OFF_(o->w, g.b, 1.f); OFF_(d, g.n, 1.f);
            for (int b = 0; b < 3; b++) g.p[b] = off->p[b] + at[b] + off->n[b] * (z - zc);
        } else {
            TO(p, at, R_); TO(t, g.a, 1.f); TO(o->w, g.b, 1.f); TO(d, g.n, 1.f);
            for (int b = 0; b < 3; b++) g.p[b] = f->at[b] + f->ax[b] * z + at[b] + f->bend[b] * e2;
        }
        if (dot(g.n, g.p) >= 0.f) for (int b = 0; b < 3; b++) { g.n[b] = -g.n[b]; g.b[b] = -g.b[b]; }
        g.u = (float)q->leaf[0] + (float)j * 12.5f; g.v = (float)q->leaf[1]; g.s = off ? fmin_(0.6f + 0.02f * off->age, 1.4f) : sg;
        const float hub = __builtin_sqrtf(o->p[0] * o->p[0] + o->p[1] * o->p[1]);
        g.tag = TAG(SHRED, (uint32_t)(clamp01(hub) * 255.f) | (uint32_t)(i & 255) << 8 | (off ? 1u << 25 : 0u));
        grain_lay(G, &g, 0.072f * R_ * shrink, 0.095f * R_ * shrink);
    }
}
/* the filter as it was cut: the ends of its filaments, and as much of them as can be seen between the others */
static void lay_filter(GrainGlass *G, const SmokeRoll *r, const Frame *f) {
    if (dot(f->ax, f->at) <= 0.f) return;                                                      /* its end is turned away */
    const float deep = 0.055f * R_, thin = 0.0046f * R_, px = f->at[2] / G->F, least = fmax_(thin, 0.42f * px) * tow_wide;
    Grain g;
    for (int i = 0; i < 3; i++) { g.n[i] = -f->ax[i]; g.a[i] = f->ex[i]; g.b[i] = -f->ey[i]; }
    g.u = 0.f; g.v = 0.f; g.s = 0.30f; g.tag = TAG(PLUG, 0);
    for (int y = 0; y < 8; y++) for (int x = 0; x < 3 + 6 * y; x++) {                          /* what lies too deep to be told apart */
        const int32_t a = x * 65536 / (3 + 6 * y); const float c = cosf_(a), s = sinf_(a), q = ((float)y + 0.5f) * 0.121f;
        for (int i = 0; i < 3; i++) { g.a[i] = f->ey[i] * c - f->ex[i] * s; g.b[i] = f->ex[i] * c + f->ey[i] * s; g.p[i] = f->at[i] + (f->ax[i] * 0.22f + g.b[i] * q) * R_; }
        grain_lay(G, &g, (y ? 0.075f : 0.10f) * R_, 0.0635f * R_);
    }
    for (int32_t i = 0; i < r->filaments; i++) {
        float q[ROLL_DEPTH][3];
        if (tow_y[i][1] < G->y0 || tow_y[i][0] >= G->y1) continue;
        const float cut = (float)((uint32_t)i * 40503u >> 8 & 255u) * (0.10f / 255.f);          /* the blade leaves some longer */
        for (int d = 0; d < ROLL_DEPTH; d++) { const float x = (float)r->tow[d][i][0] * (R_ / 16384.f), y = (float)r->tow[d][i][1] * (R_ / 16384.f), z = ((float)d - (d ? 0.f : cut)) * deep; for (int b = 0; b < 3; b++) q[d][b] = f->at[b] + f->ex[b] * x + f->ey[b] * y + f->ax[b] * z; }
        const int seen = thin > 1.5f * px ? 4 : thin > 0.75f * px ? 3 : 2;
        for (int d = 0; d < seen; d++) {
            float len = 0.f;
            for (int b = 0; b < 3; b++) { g.p[b] = 0.5f * (q[d][b] + q[d + 1][b]); g.a[b] = q[d + 1][b] - q[d][b]; len += g.a[b] * g.a[b]; }
            len = __builtin_sqrtf(len); for (int b = 0; b < 3; b++) g.a[b] /= len;
            cross(g.p, g.a, g.b); unit(g.b); cross(g.a, g.b, g.n);
            if (dot(g.n, g.p) >= 0.f) for (int b = 0; b < 3; b++) { g.n[b] = -g.n[b]; g.b[b] = -g.b[b]; }
            g.s = ((float)d + 0.5f) * 0.055f; g.u = 0.5f * len; g.v = 0.f; g.tag = TAG(TOW, (uint32_t)i);
            grain_lay(G, &g, 0.5f * len, least);
        }
    }
    for (int i = 0; i < ROLL_A * 2; i++) {                                                       /* the wrap and the tipping paper, on edge */
        const int32_t a = (int32_t)(((float)i + 0.5f) * (65536.f / (ROLL_A * 2))); const float c = cosf_(a), s = sinf_(a);
        for (int b = 0; b < 3; b++) { g.b[b] = f->ex[b] * c + f->ey[b] * s; g.a[b] = f->ey[b] * c - f->ex[b] * s; g.n[b] = -f->ax[b]; g.p[b] = f->at[b] + g.b[b] * 0.979f * R_; }
        g.u = (float)i; g.v = 0.f; g.s = 0.f; g.tag = TAG(RIM, (uint32_t)i);
        grain_lay(G, &g, R_ * 0.0200f, R_ * 0.0212f);
    }
}
/* each body off the rod keeps the light from the table under it, the more the nearer it lies. what they keep multiplies */
typedef struct { float x, y, soft, dark; } Shade;
static Shade shades[ASH_BODIES]; static int32_t shaded;
float smoke_body_shade(const SmokeRoll *r, int32_t b, float h) { return h > 2.5f * R_ ? 0.f : (b < ROLL_PIECES ? 0.0624f * R_ * __builtin_sqrtf((float)r->skin.piece[b].nodes) : 0.84f * R_) + 0.9f * fmax_(h, 0.f) + 0.05f * R_; }
static void shade_of(const SmokeRoll *r, const SmokeStick *k) {
    shaded = 0;
    for (int32_t b = 0; b < ASH_BODIES; b++) if (bodies[b].on) {
        const SmokeFallen *f = &k->fallen[b]; const float h = fmax_(f->x[1][2], 0.f), soft = smoke_body_shade(r, b, h), wide = (soft - 0.9f * h - 0.05f * R_) * (1.f / 1.2f);
        if (soft == 0.f) continue;
        Shade *o = &shades[shaded++];
        o->x = f->x[1][0] - KEY[0] / KEY[2] * h * 0.5f; o->y = f->x[1][1] - KEY[1] / KEY[2] * h * 0.5f;
        o->soft = soft; o->dark = fmin_(1.15f * wide * wide / (soft * soft), 0.85f);
    }
}
/* along a row the table goes by in even steps, so each shade is a short run of it */
static void shade_row(const GrainGlass *G, const CavityLens *l, int32_t y, int32_t x0, int32_t x1, float *keep) {
    const float e = (G->cy - (float)y - 0.5f) / G->F, dz = l->ahead[2] + e * l->up[2];
    for (int32_t x = x0; x < x1; x++) keep[x - x0] = 1.f;
    if (dz > -1e-3f) return;
    const float t = -l->at[2] / dz, ax = l->at[0] + t * (l->ahead[0] + e * l->up[0] - G->cx / G->F * l->right[0]), ay = l->at[1] + t * (l->ahead[1] + e * l->up[1] - G->cx / G->F * l->right[1]), bx = t * l->right[0] / G->F, by = t * l->right[1] / G->F, b2 = 1.f / (bx * bx + by * by);
    for (int32_t i = 0; i < shaded; i++) {
        const Shade *s = &shades[i]; const float px = ax - s->x, py = ay - s->y, mid = -(px * bx + py * by) * b2, d2 = px * px + py * py - mid * mid / b2, left = s->soft * s->soft - d2;
        if (left <= 0.f) continue;
        const float w = __builtin_sqrtf(left * b2), k = 1.f / (s->soft * s->soft); int32_t a = (int32_t)fmax_(mid - w, (float)x0), b = (int32_t)fmin_(mid + w + 1.f, (float)x1);
        for (int32_t x = a; x < b; x++) { const float u = (float)x + 0.5f - mid, q = 1.f - (d2 + u * u / b2) * k; if (q > 0.f) keep[x - x0] *= 1.f - s->dark * q * q * (3.f - 2.f * q); }
    }
}
void smoke_body_set(const SmokeRoll *r, const SmokeStick *k, const CavityLens *l, int which) {
    const float sign = which ? -1.f : 1.f;
    stands[which].k = *k; stands[which].any = 0;
    frame_of(k, l, &stands[which].f, sign);
    for (int32_t b = 0; b < ASH_BODIES; b++) { Body *o = &stands[which].body[b]; o->on = 0; if (k->fallen) { body_of(r, k, l, b, sign, o); stands[which].any |= o->on; } }
    bodies = stands[which].body;
    if (which) return;
    shade_of(r, k);
    const Frame *f = &stands[0].f;
    list_leaf(r, k, f, l, stands[0].any);
    if (dot(f->ax, f->at) <= 0.f) return;
    /* no more of the filaments than there are observers to tell them apart. each has its turn, so they come one by one as it nears */
    const float across = R_ * l->F / fmax_(f->at[2], 0.04f), told = fmin_(fmax_(across * across * 2.8f * fmax_(f->ax[2], 0.1f) / (float)r->filaments, 0.30f), 1.f);
    tow_wide = 1.f / __builtin_sqrtf(told);
    for (int32_t i = 0; i < r->filaments; i++) {
        float lo = 1e6f, hi = -1e6f;
        if ((float)((uint32_t)i * UINT32_C(0xC13FA9A9) >> 8) > told * 16777216.f) { tow_y[i][0] = INT16_MAX; tow_y[i][1] = INT16_MIN; continue; }
        for (int d = 0; d < ROLL_DEPTH; d++) { const float x = (float)r->tow[d][i][0] * (R_ / 16384.f), y = (float)r->tow[d][i][1] * (R_ / 16384.f), v = l->cy - l->F * (f->at[1] + f->ex[1] * x + f->ey[1] * y + f->ax[1] * 0.055f * R_ * (float)d) / fmax_(f->at[2] + f->ex[2] * x + f->ey[2] * y, 0.04f); lo = fmin_(lo, v); hi = fmax_(hi, v); }
        tow_y[i][0] = (int16_t)(fmin_(fmax_(lo, -16000.f), 16000.f) - 5.f); tow_y[i][1] = (int16_t)(fmin_(fmax_(hi, -16000.f), 16000.f) + 5.f);
    }
}
void smoke_body_lay(GrainGlass *G, const SmokeRoll *r, int which) {
    const SmokeStick *k = &stands[which].k; const Frame *f = &stands[which].f; const int any = stands[which].any;
    holds = 0; bodies = stands[which].body;
    for (int32_t b = 0; any && b < ASH_BODIES; b++) { Body *o = &stands[which].body[b]; o->mine = o->on && grain_mine(G, o->y - o->h, o->y + o->h); }
    lay_ash(G, r, k, f, any); lay_paper(G, k, f, which ? 2 : 1);
    if (!which) { lay_leaf(G, r, k, f); lay_filter(G, r, f); }                               /* the gloss has it from below, where neither is seen */
}

/* ── its light ─────────────────────────────────────────────────────────────────────────────────── */

/* between four cells: the sums of their four bytes, in 1/16,384. the weights are whole numbers, so they are the same everywhere */
FN i4 between(const u4 q, float fx, float fy) {
    const int32_t x = (int32_t)(fx * 128.f), y = (int32_t)(fy * 128.f), a = (128 - x) * (128 - y), b = x * (128 - y), c = (128 - x) * y, d = x * y; const b16 none = (b16)i4_set(0);
    const h8 lo = (h8)__builtin_shufflevector((b16)q, none, 0, 16, 4, 16, 1, 16, 5, 16, 2, 16, 6, 16, 3, 16, 7, 16), hi = (h8)__builtin_shufflevector((b16)q, none, 8, 16, 12, 16, 9, 16, 13, 16, 10, 16, 14, 16, 11, 16, 15, 16);
    return h8_dot(lo, (h8)i4_set(a | b << 16)) + h8_dot(hi, (h8)i4_set(c | d << 16));
}
/* what a sheet has at a place, over as much of it as the observer covers: its slopes, its tone and its ink */
FN void fetch(const uint32_t *c, int32_t w, int32_t h, int32_t n, float u, float v, float foot, float o[4]) {
    while (foot > 1.5f && n > 1) { foot *= 0.5f; u *= 0.5f; v *= 0.5f; c += (int64_t)w * h; w >>= 1; h >>= 1; n--; }
    u -= 0.5f; v -= 0.5f;
    int32_t x = (int32_t)(u + 65536.f) - 65536, y = (int32_t)(v + 65536.f) - 65536;
    const float fx = u - (float)x, fy = v - (float)y;
    if ((uint32_t)x >= (uint32_t)w) { x = x < 0 ? x + w : x - w; if ((uint32_t)x >= (uint32_t)w) { x %= w; if (x < 0) x += w; } }
    if ((uint32_t)y >= (uint32_t)h) { y = y < 0 ? y + h : y - h; if ((uint32_t)y >= (uint32_t)h) { y %= h; if (y < 0) y += h; } }
    const int32_t x1 = x + 1 == w ? 0 : x + 1; const uint32_t *p = c + (int64_t)y * w, *q = c + (int64_t)(y + 1 == h ? 0 : y + 1) * w;
    const f4 s = f4_from(between((u4){ p[x], p[x1], q[x], q[x1] } ^ 0x8080u, fx, fy) - (i4){ 128 << 14, 128 << 14, 0, 0 }) * (f4){ 1.f / (32.f * 16384.f), 1.f / (32.f * 16384.f), 1.f / (255.f * 16384.f), 1.f / (255.f * 16384.f) };
    f4_store(o, s);
}
FN void broad(const uint32_t *c, float u, float v, float o[4]) {
    enum { W = ROLL_U / 4, H = ROLL_V / 4 };
    u -= 0.5f; v -= 0.5f;
    int32_t x = (int32_t)(u + 4096.f) - 4096, y = (int32_t)(v + 4096.f) - 4096;
    const float fx = u - (float)x, fy = v - (float)y;
    x = x < 0 ? x + W : x >= W ? x - W : x; y = y < 0 ? 0 : y >= H - 1 ? H - 2 : y;
    const int32_t x1 = x + 1 == W ? 0 : x + 1; const uint32_t *p = c + y * W;
    f4_store(o, f4_from(between((u4){ p[x], p[x1], p[W + x], p[W + x1] }, fx, fy)) * f4_set(1.f / (255.f * 16384.f)));
}
typedef struct { float key[3], low[3], up[3], aim[3], cells; } Lamps;                              /* the lights as the lens has them */

/* ── each grain holds its light ─────────────────────────────────────────────────────────────────
 *
 * the lamps are far and wide, so over one grain their light is even: what falls on its face, and how that changes as the
 * face leans one way or the other. a grain works it out once, when the first observer sees it, and every observer after that
 * only adds the small slopes it sees itself. */
typedef struct { f4 on, lean_a, lean_b, shine; float pa, pb, pad[2]; } Held;             /* and how far along its two ways its place is from the lens */
static Held held[HELD];
static const f4 KEY_C = { 1.00f, 0.985f, 0.96f, 0.f }, LOW_C = { 1.00f, 0.60f, 0.30f, 0.f }, SKY_C = { 0.052f, 0.060f, 0.082f, 0.f }, FIRE_C = { 1.f, 0.34f, 0.065f, 0.f };

static void hold(const SmokeStick *k, const Lamps *m, const Grain *g, Held *h) {
    const uint32_t kind = g->tag >> 28;
    const float inv = 1.f / __builtin_sqrtf(dot(g->p, g->p)), view[3] = { -g->p[0] * inv, -g->p[1] * inv, -g->p[2] * inv };
    const float w[3] = { g->p[0] - m->aim[0], g->p[1] - m->aim[1], g->p[2] - m->aim[2] }, along = dot(w, m->key), beam = gauss(dot(w, w) - along * along, 0.36f);
    float open_ = 1.f, soft = 0.30f, warm = 0.f;
    h->pa = dot(g->p, g->a); h->pb = dot(g->p, g->b);
    if (kind == SKIN) {
        const int off = g->tag >> 25 & 1u;
        if (g->tag >> 27 & 1u) open_ = 0.42f;
        soft += 0.15f * smooth(0.f, 0.3f, g->s);
        if (!off) warm = (g->s < 0.1f ? 0.13f / (1.f + 3.6f * g->s * g->s) : 0.045f / (1.f + g->s * g->s)) * k->fire * smooth(-2.4f, -1.0f, g->s);      /* and none of it further down than the coal is looked at */
    } else if (kind == SHRED) {
        const float hub = (float)(g->tag & 255u) * (1.f / 255.f), over = g->tag >> 25 & 1u ? 0.2f : clamp01((k->top - k->front) / R_ - g->s);
        open_ = 1.f / (1.f + 3.2f * (clamp01(1.f - hub) * 0.9f + 0.35f * over));
    } else if (kind == TOW) { const float t = clamp01(1.f - g->s * 2.6f); open_ = 0.42f + 0.80f * t * t; soft = 0.90f; }
    else if (kind == PLUG) { open_ = 0.30f; soft = 0.90f; }
    /* how its face and its two ways stand to the two lamps, to the sky and to the lens; and then the face leaning a little each way */
    const f4 X = { m->key[0], m->low[0], m->up[0], view[0] }, Y = { m->key[1], m->low[1], m->up[1], view[1] }, Z = { m->key[2], m->low[2], m->up[2], view[2] };
    const f4 n = X * f4_set(g->n[0]) + Y * f4_set(g->n[1]) + Z * f4_set(g->n[2]), a = X * f4_set(g->a[0]) + Y * f4_set(g->a[1]) + Z * f4_set(g->a[2]), b = X * f4_set(g->b[0]) + Y * f4_set(g->b[1]) + Z * f4_set(g->b[2]);
    const f4 one = f4_set(1.f), zero = f4_set(0.f), lean = { 0.28734789f, -0.28734789f, 0.28734789f, -0.28734789f }, stay = f4_set(0.95782629f), s = f4_set(soft), over = f4_set(1.f / (1.f + soft)), part = f4_set(0.35f + 0.65f * open_);
    f4 key[2], low[2], sky[2];
    for (int e = 0; e < 2; e++) {                                                              /* itself, and the four ways it may lean */
#define FACE(i) (e ? f4_set(n[i]) * stay + __builtin_shufflevector(a, b, i, i, 4 + i, 4 + i) * lean : f4_set(n[i]))
        const f4 u = f4_min(f4_max((FACE(0) + s) * over, zero), one), v = f4_min(f4_max((FACE(1) + s) * over, zero), one);
        key[e] = u * u * f4_set(beam * 2.75f) * part; low[e] = v * v * f4_set(0.62f) * part;
        sky[e] = f4_set(open_) * (f4_set(0.775f) + f4_set(0.225f) * FACE(2) + f4_set(0.35f) * f4_min(f4_max(FACE(3), zero), one));
#undef FACE
    }
    const f4 half = f4_set(1.f / 0.6f);
    h->lean_a = (KEY_C * f4_set(key[1][0] - key[1][1]) + LOW_C * f4_set(low[1][0] - low[1][1]) + SKY_C * f4_set(sky[1][0] - sky[1][1])) * half;
    h->lean_b = (KEY_C * f4_set(key[1][2] - key[1][3]) + LOW_C * f4_set(low[1][2] - low[1][3]) + SKY_C * f4_set(sky[1][2] - sky[1][3])) * half;
    const float kv = dot(m->key, view), lv = dot(m->low, view);
    float sk = clamp01((n[0] + n[3]) / __builtin_sqrtf(2.0001f + 2.f * kv)), sl = clamp01((n[1] + n[3]) / __builtin_sqrtf(2.0001f + 2.f * lv)), e = 1.f - clamp01(n[3]);
    sk *= sk; sk *= sk; sk *= sk; sk *= sk; sl *= sl; sl *= sl; sl *= sl; sl *= sl; e = e * e * e * 0.045f * open_;
    h->shine = KEY_C * f4_set(sk * beam * 2.2f * open_) + LOW_C * f4_set(sl * 0.55f * open_);
    h->on = KEY_C * f4_set(key[0][0] + e * beam * clamp01(n[0] + 0.6f)) + LOW_C * f4_set(low[0][0] + e * 0.5f * clamp01(n[1] + 0.6f)) + SKY_C * f4_set(sky[0][0]) + FIRE_C * f4_set(warm);
}
static const Held *held_by(const GrainGlass *G, const SmokeStick *k, const Lamps *m, int32_t who) {      /* as many as there are grains on a band */
    int32_t *at = &G->held[who];
    if (!*at) { *at = ++holds; hold(k, m, &G->grain[who], &held[*at - 1]); }
    return &held[*at - 1];
}
FN f4 blaze(float glow) { const float q = 2.5f * glow, y = 0.50f + 0.60f * fmin_(glow, 1.7f); return FIRE_C * (f4){ q, q * y, q * y, 0.f }; }

static f4 lit(const SmokeRoll *r, const SmokeStick *k, const Lamps *m, const Grain *g, const Held *h, float dx, float dy, float z) {
    float o[4], relief = 0.f, gloss = 0.05f, sa = 0.f, sb = 0.f, glow = 0.f; f4 skin;
    const float lu = z * (dx * g->a[0] + dy * g->a[1] + g->a[2]) - h->pa, lv = z * (dx * g->b[0] + dy * g->b[1] + g->b[2]) - h->pb;
    const uint32_t kind = g->tag >> 28;
    if (kind == SKIN) {
        const float u = g->u + lu * (ROLL_U / (TURN * R_)), v = g->v + lv * (1.f / CELL), s = g->s + lv * (1.f / R_), foot = z * m->cells * (g->tag >> 26 & 1u ? 1.4f : 1.15f);
        fetch(r->paper, ROLL_U, ROLL_V, ROLL_LEVELS, u, v, foot, o);
        if (!(g->tag >> 26 & 1u)) sa = lu * (1.f / R_);                                             /* the paper is round between its nodes */
        const float tone = 0.93f + 0.07f * o[2];
        relief = 0.125f;
        if (o[3] > 0.02f) {                                                                         /* the print of cork */
            const float d1 = clamp01((0.62f - o[3]) * 2.f), p1 = clamp01((o[3] - 0.62f) * 5.f), gold = o[3] > 0.9f ? smooth(0.90f, 0.97f, o[3]) : 0.f;
            skin = ((f4){ 0.60f, 0.345f, 0.140f, 0.f } - (f4){ 0.29f, 0.195f, 0.090f, 0.f } * f4_set(d1) + (f4){ 0.08f, 0.08f, 0.05f, 0.f } * f4_set(p1)) * f4_set(tone);
            skin += ((f4){ 0.80f, 0.56f, 0.23f, 0.f } - skin) * f4_set(gold);
            gloss = 0.17f + 0.9f * gloss * gold * 9.f; relief = 0.13f;
        } else {
            skin = (f4){ 0.87f, 0.855f, 0.82f, 0.f } * f4_set(tone);
            if (s > -1.35f) {
                const float fire = g->tag >> 25 & 1u ? clamp01(1.f - (g->s - 0.55f) * 1.6f) * 0.8f : k->fire; float e[4];          /* off the rod it only cools */
                broad(r->broad, u * 0.25f, v * 0.25f, e);
                o[2] += 0.6f * e[2];                                                               /* its fibre alone, without what shows through it */
                const float x = s + 0.34f * (e[0] - 0.5f) + 0.16f * (e[1] - 0.5f) + 0.09f * (e[3] - 0.5f) + 0.25f * (o[2] - 0.88f);        /* it burns faster where there is less of it */
                const float toast = smooth(-0.90f, -0.08f, x), black = 1.f - 0.96f * smooth(-0.26f, -0.02f, x), ash = smooth(0.02f, 0.34f, x), t2 = toast * toast;
                skin *= (f4){ 1.f - 0.28f * t2, 1.f - 0.56f * t2, 1.f - 0.80f * t2, 0.f } * f4_set(black);
                if (x > -0.12f) {
                    const float pt = (float)(r->skin.piece[g->tag & 0xffffu].tone & 255) * (1.f / 255.f), f = 0.5f * e[1] + 0.5f * e[3];
                    const float white = clamp01(0.20f + 0.50f * smooth(0.15f, 1.3f, x) + 0.45f * (pt - 0.5f) + 0.55f * (f - 0.5f)), grey = (0.055f + 0.60f * white) * (0.72f + 0.28f * smooth(0.76f, 0.92f, o[2]));
                    skin += ((f4){ grey, grey * 0.985f, grey * 0.955f, 0.f } - skin) * f4_set(ash);
                    relief += 0.14f * ash;
                    const float w = 0.035f + 0.030f * fire * e[1], t = (x - 0.03f) / w, under = clamp01(1.f - x / (0.42f + 0.16f * fire));
                    glow = fire * (1.15f / (1.f + t * t * t * t) * (0.25f + 1.2f * e[3]) + (x > 0.f ? under * under * smooth(0.45f, 0.85f, e[1]) * 0.42f : 0.f));
                }
            }
        }
        if (g->tag >> 27 & 1u) skin *= f4_set(0.45f);
        sa -= relief * o[0]; sb -= relief * o[1];
    } else if (kind == TOW) {
        const float w = fmax_(-1.f, fmin_(1.f, lv * (1.f / (0.0046f * R_)))), hue = 0.93f + 0.07f * (float)((g->tag * 2654435761u) >> 24) * (1.f / 255.f), cut = g->s < 0.05f ? clamp01(1.f - (lu + g->u) * (1.f / (0.012f * R_))) : 0.f;      /* its cut end is bright */
        skin = (f4){ 0.93f, 0.915f, 0.87f, 0.f } * f4_set(hue * (0.94f + 0.22f * cut)); sb = 0.75f * w; gloss = 0.06f;
    } else if (kind == SHRED) {
        const float fire = g->tag >> 25 & 1u ? clamp01(1.f - (g->s - 0.55f) * 1.6f) * 0.8f : k->fire;
        fetch(r->leaf, ROLL_LEAF, ROLL_LEAF, 4, g->u + lu * (100.f / R_), g->v + lv * (100.f / R_), z * m->cells * (100.f * CELL / R_), o);
        const float x = g->s + 0.25f * (o[2] - 0.6f), ash = smooth(0.15f, 0.9f, x), black = smooth(-0.35f, 0.0f, x), grey = 0.16f + 0.36f * ash * o[2];
        skin = ((f4){ 0.36f, 0.20f, 0.085f, 0.f } * f4_set(1.f - black) + (f4){ 0.03f, 0.026f, 0.022f, 0.f } * f4_set(black)) * f4_set(o[2] * 1.5f);
        skin += ((f4){ grey, grey * 0.98f, grey * 0.95f, 0.f } - skin) * f4_set(ash);
        sa = -0.8f * o[0]; sb = -0.8f * o[1];
        const uint32_t e = (g->tag >> 8 & 255u) * 2654435761u + (uint32_t)(int32_t)(g->u * 7.f) * 40503u; const float luck = (float)(e >> 24) * (1.f / 255.f), luck2 = (float)(e >> 16 & 255u) * (1.f / 255.f);
        const float heat = clamp01(1.f - (x < 0.f ? -x * 2.2f : x / (0.55f + 0.45f * luck2 + 0.15f * fire))), film = smooth(0.60f, 0.35f, o[2] + 0.5f * (luck - 0.5f));      /* some of it is under its own ash */
        glow = fire * heat * heat * (0.12f + 1.35f * luck * luck) * (0.45f + 0.9f * o[2]) * (1.f - 0.7f * film);
    } else if (kind == RIM) skin = lv < -0.002f * R_ ? (f4){ 0.80f, 0.78f, 0.72f, 0.f } : (f4){ 0.62f, 0.45f, 0.27f, 0.f };
    else skin = (f4){ 0.42f, 0.395f, 0.35f, 0.f };
    f4 out = skin * f4_max(h->on + h->lean_a * f4_set(sa) + h->lean_b * f4_set(sb), f4_set(0.f)) + h->shine * f4_set(gloss);
    if (glow > 0.001f) out += blaze(glow);
    out[3] = 1.f;
    return out;
}

void smoke_body_row(const GrainGlass *G, const SmokeRoll *r, const CavityLens *l, int which, int32_t y, int32_t x0, int32_t x1, f4 *out) {
    const SmokeStick *k = &stands[which].k;
    Lamps m;
    for (int i = 0; i < 3; i++) { const float *e = i == 0 ? l->right : i == 1 ? l->up : l->ahead; m.key[i] = dot(KEY, e); m.low[i] = dot(LOW, e); m.up[i] = e[2]; const float w[3] = { AIM[0] - l->at[0], AIM[1] - l->at[1], AIM[2] - l->at[2] }; m.aim[i] = dot(w, e); }
    m.cells = 1.f / (l->F * CELL);
    const int64_t row = (int64_t)(y - G->row0) * G->w;
    static float keep[8192];
    const int dim = shaded && !which;
    if (dim) shade_row(G, l, y, x0, x1, keep);
    const float iF = 1.f / l->F, down = (G->cy - (float)y) * iF; const f4 zero = f4_set(0.f);
    for (int32_t x = x0; x < x1; x++) {
        const f4 near_ = G->near_[row + x]; const i4 who = G->who[row + x], on = (i4)(near_ > zero), first = i4_set(who[0]);
        f4 v = zero;
        if (i4_all(on & (i4)(who == first))) {                                                  /* one grain is all of it */
            const f4 q = near_ + __builtin_shufflevector(near_, near_, 2, 3, 0, 1); const Held *h = held_by(G, k, &m, who[0]);
            v = lit(r, k, &m, &G->grain[who[0]], h, ((float)x + 0.5f - G->cx) * iF, down - 0.5f * iF, 4.f / (q[0] + q[1]));
        } else if (i4_any(on)) {
            for (i4 left = on; i4_any(left);) {
                const int i = left[0] ? 0 : left[1] ? 1 : left[2] ? 2 : 3; const i4 its = left & (i4)(who == i4_set(who[i])); const f4 one = f4_pick(its, f4_set(1.f), zero), z = one * near_, sx = one * GRAIN_X, sy = one * GRAIN_Y;
                const float n = one[0] + one[1] + one[2] + one[3], in = 1.f / n; const Held *h = held_by(G, k, &m, who[i]);
                left &= ~its;
                v += lit(r, k, &m, &G->grain[who[i]], h, ((float)x + (sx[0] + sx[1] + sx[2] + sx[3]) * in - G->cx) * iF, down - (sy[0] + sy[1] + sy[2] + sy[3]) * in * iF, n / (z[0] + z[1] + z[2] + z[3])) * f4_set(0.25f * n);
            }
        }
        if (dim) v[3] = 1.f - (1.f - v[3]) * keep[x - x0];                                  /* what is not covered is in its shade */
        out[x - x0] = v;
    }
}
