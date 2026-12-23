/* smoke_light.c: what the lens sees.
 *
 * one query answers one observer. the smoke reaches it as four sums over the parcels on its line of sight: how much, and
 * how much red, green and blue light they turn toward the lens. each parcel is laid once on the lattice whose cell it
 * spans, with the same quadratic spline the law uses, and the lattices are gathered from the coarsest down. a narrow beam
 * comes from behind on the left, a low warm light from behind on the right, and the smoke shades itself from both. the
 * table, the paper, the ash and the coal are met by the ray itself.
 *
 * single precision with contraction off: the same bits on every build. nothing it computes enters the law. */
#include "cavity.h"
#include "smoke.h"
#include "smoke_light.h"
#include "cavity_vec.h"
#include "liquidlight_core.h"

#define FN static inline __attribute__((unused))
enum { GRAINS = 60000, LEVELS = 8, RIM = 4, MIRROR = 3, SHX = 32, SHY = 32, SHZ = 64, BAND = CAVITY_BAND, BANDS = 8192 / BAND, TURNS = 5 };

/* ── the dials of the light ────────────────────────────────────────────────────────────────────── */

#define MASS     1.10f                                    /* optical depth of a parcel over a cell of one 256th of the chamber's width */
#define THICK    0.0100f                                  /* cells a sheet thickens by, a root of a date */
#define SPREAD   1.65f                                    /* a parcel's sigma as haze, in gaps to its neighbours */
#define SHEET    5.0f                                     /* cells a cell of the skin may span and still be a sheet */
#define SHADOW   0.036f                                   /* optical depth along a light, a parcel a cell */
#define APERTURE 0.0045f
#define AMPLE    0.36f                                    /* the beam's sigma */
static const float KEY[3] = { -0.5300f, 0.5642f, 0.6331f }, LOW[3] = { 0.8353f, 0.4914f, 0.2457f };   /* toward the lights */
static const float KEY_RGB[3] = { 1.00f, 0.985f, 0.96f }, LOW_RGB[3] = { 1.00f, 0.60f, 0.30f }, FIRE[3] = { 1.f, 0.34f, 0.065f };
static const float AIM[3] = { 0.5f, 0.5f, 0.80f };        /* the beam passes here */

typedef struct { float x, y, iz; } Spot;
typedef struct { float at[3], axis[3], tip[3], r, burn, ash, fire; } Stick;
/* a lattice, and the rows of it a band is read on. two rows on either side are written and never read, so a parcel is laid without asking */
typedef struct { int32_t w, h, stride, base, rows; f4 *c; int32_t *lo, *hi, *from, *to; float fw, inv, area, off; } Plane;      /* the columns of each row that are written, and of those the ones where there is enough to be seen */
typedef struct { int32_t i, l, ymin, ymax; float m, haze, e1, e2, a, b, hx, hy, wide; int32_t behind; } Cell;     /* a cell of the skin, or the haze about a parcel */

/* what a band holds from one frame to the next: the solid part of its picture, and what it was made from */
typedef struct { int32_t slot, cols[2], shine[2]; uint32_t body, part, gloss, seen, lens; } Kept;
typedef struct {
    int32_t w, h, bands, slots, step, log;                  /* the room's nodes stand `step` observers apart: eight on a fine screen, four on a coarse one */
    CavityLens lens; int32_t seen;                         /* the lens of the still room, and whether it stands */
    int32_t still, laid, stirred, lamps_at;
    uint32_t lens_n, room_n, body_n, part_n, frame_n;      /* these step when the lens moves, when the room, the body or a part of the body is asked anew, and with every frame */
    Plane   lv[LEVELS], mir;
    f4     *room, *warm; int16_t *shown; int32_t rw, rh, lit_box[4]; uint32_t *room_at, *lens_at, *glow_at; int32_t (*lit_was)[2]; uint64_t (*turned)[TURNS];     /* the still room at its nodes; with the coal's light on the lens; as it is shown, in 1/128 of a step of the screen; and which nodes have turned */
    float   light_of[4 * 255 + 1];                         /* the light that is shown as each quarter of a step */
    int16_t *stone; uint32_t *stone_at; uint8_t *stony;     /* what the crystals of the table make of it at every second observer: what each adds to red, green and blue, and how much darker or lighter it is; and the rows that have any */
    SmokeRoll *roll; GrainGlass glass;                     /* the cigarette, and the grains of a band on the glass */
    f4     *body, *gloss; int32_t *holder; uint32_t *used_at; Kept band[BANDS];       /* what is solid, a slot for each band that has any; the same in the black gloss, at half the size */
    int32_t whole[BANDS][4], part[BANDS][4], gloss_box[4], *was_lo, *was_hi, *soft_lo, *soft_hi; float was[ASH_BODIES][3];      /* where the solid part of each band is, and what of it changed in the last step */
    Cell   *cell; int32_t *in, first[BANDS + 1], cells;    /* the cells of the skin, and those each band is read on */
    Spot    coal, foot, tip; Stick stick, stood; float focus, sharp, reach, R, bare; int32_t smoky;       /* the cigarette now, and as the still room has it */
    int16_t *soft; f4 *veil; int32_t from_[BAND / 2 + 4], to_[BAND / 2 + 4], air0[BAND / 2 + 4], air1[BAND / 2 + 4];      /* a band at every second observer: as it is shown, and how much smoke lets through and adds; where each row holds, and where smoke is */
    f4      row_[8192 / 2 + 24];
    float   beam[SHZ][SHY][SHX];
    f4      lamp[(SHZ + 2) * (SHY + 2) * (SHX + 2)];
    uint32_t line[8192 + 32];
    int16_t node[(8192 / 4 + 8) * 4];                      /* a row of the room as it is shown, in 1/128 of a step of the screen */
    int16_t still_grain[64][64 * 4]; float grain[64][64];  /* a still grain below one step, so what falls between two steps is carried and never banded */
    f4      lit[SMOKE_N];
    float   qx[SMOKE_N], qy[SMOKE_N], qz[SMOKE_N], px[SMOKE_N], py[SMOKE_N], iz[SMOKE_N], age[SMOKE_N], gap[SMOKE_N];
} Light;

FN uint64_t up16(uint64_t v) { return (v + 15u) & ~UINT64_C(15); }
FN float fmin_(float a, float b) { return a < b ? a : b; }
FN float fmax_(float a, float b) { return a > b ? a : b; }
FN float clamp01(float a) { return fmin_(fmax_(a, 0.f), 1.f); }
FN float smooth(float a, float b, float x) { const float t = clamp01((x - a) / (b - a)); return t * t * (3.f - 2.f * t); }
FN float dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
FN float half_(float x) { return f4_exp2n(f4_set(x))[0]; }                                   /* 2^x, x <= 0 */
FN float gauss(float d2, float s) { return half_(fmax_(-0.7213475f * d2 / (s * s), -60.f)); }
FN f4 rgb_(const float c[3], float k) { return (f4){ c[0] * k, c[1] * k, c[2] * k, 0.f }; }
FN void norm3(float v[3]) { const float k = 1.f / __builtin_sqrtf(fmax_(dot(v, v), 1e-20f)); v[0] *= k; v[1] *= k; v[2] *= k; }

/* ── the lens ──────────────────────────────────────────────────────────────────────────────────── */

FN Spot spot(const CavityLens *l, const float p[3]) {
    const float v[3] = { p[0] - l->at[0], p[1] - l->at[1], p[2] - l->at[2] }, z = dot(v, l->ahead), i = 1.f / fmax_(z, 0.04f);
    return (Spot){ l->cx + l->F * dot(v, l->right) * i, l->cy - l->F * dot(v, l->up) * i, z > 0.04f ? i : 0.f };
}
FN void ray(const CavityLens *l, float x, float y, float d[3]) {
    const float a = (x - l->cx) / l->F, b = (l->cy - y) / l->F;
    for (int k = 0; k < 3; k++) d[k] = l->ahead[k] + a * l->right[k] + b * l->up[k];
}

/* ── the slab ──────────────────────────────────────────────────────────────────────────────────── */

/* the rows of each lattice that a band is read on: its own at the finest, and above it what the one below reads */
static void band_rows(Light *L, int32_t y0, int32_t y1) {
    int32_t a = y0 + RIM, b = y1 + RIM;
    for (int v = 0; v < LEVELS; v++) {
        Plane *p = &L->lv[v];
        if (v) { a = ((a - RIM) >> 1) + RIM - 1; b = ((b - 1 - RIM) >> 1) + RIM + 2; }
        if (a < 0) a = 0;
        if (b > p->h) b = p->h;
        p->base = a; p->rows = b - a; p->off = (float)(RIM - a + 2);
    }
}
static uint64_t lay_out(Light *L, uint8_t *at) {
    uint8_t *const from = at;
    const int real = at != (uint8_t *)0;
#define TAKE(p, bytes) do { if (real) (p) = (void *)at; at += up16(bytes); } while (0)
    const uint64_t w = (uint64_t)L->w, h = (uint64_t)L->h;
    TAKE(L->roll, sizeof(SmokeRoll) + 16u); TAKE(L->glass.grain, (uint64_t)GRAINS * sizeof(Grain)); TAKE(L->glass.held, (uint64_t)GRAINS * 4u); TAKE(L->cell, (uint64_t)SMOKE_N * 2u * sizeof(Cell)); TAKE(L->in, (uint64_t)SMOKE_N * 4u * 4u);         /* these stay where they are when the surface changes */
    int32_t most = BAND;
    for (int v = 0; v < LEVELS; v++) {
        Plane *p = &L->lv[v];
        if (v) most = (most >> 1) + 3;
        if (!v) { *p = (Plane){ .w = L->w + 2 * RIM + 1, .h = L->h + 2 * RIM + 1 }; continue; }           /* every second observer is the finest there is */
        p->w = (L->w >> v) + 2 * RIM + 1; p->h = (L->h >> v) + 2 * RIM + 1; p->stride = p->w + 3;
        TAKE(p->lo, (uint64_t)(most + 4) * 4u); TAKE(p->hi, (uint64_t)(most + 4) * 4u); TAKE(p->from, (uint64_t)(most + 4) * 4u); TAKE(p->to, (uint64_t)(most + 4) * 4u); TAKE(p->c, (uint64_t)(most + 4) * (uint64_t)p->stride * 16u);
        if (real) {
            for (int32_t r = 0; r < most + 4; r++) { p->lo[r] = p->w; p->hi[r] = 0; }
            __builtin_memset(p->c, 0, (size_t)(most + 4) * (size_t)p->stride * 16u);
            p->inv = 1.f / (float)(1 << v); p->area = p->inv * p->inv; p->fw = (float)(p->w - 2);
        }
    }
    Plane *m = &L->mir;
    *m = L->lv[MIRROR]; m->base = 0; m->rows = m->h; m->off = (float)(RIM + 2);
    TAKE(m->lo, (uint64_t)(m->h + 4) * 4u); TAKE(m->hi, (uint64_t)(m->h + 4) * 4u); TAKE(m->c, (uint64_t)(m->h + 4) * (uint64_t)m->stride * 16u);
    if (real) { for (int32_t r = 0; r < m->h + 4; r++) { m->lo[r] = m->w; m->hi[r] = 0; } __builtin_memset(m->c, 0, (size_t)(m->h + 4) * (size_t)m->stride * 16u); }
    L->log = L->w > 2300 || L->h > 2300 ? 3 : 2; L->step = 1 << L->log; L->rw = (L->w >> L->log) + 4; L->rh = (L->h >> L->log) + 4;
    const uint64_t nodes = (uint64_t)L->rw * (uint64_t)L->rh * 16u;
    TAKE(L->room, nodes); TAKE(L->warm, nodes); TAKE(L->shown, nodes / 2u); TAKE(L->room_at, (uint64_t)L->rh * 4u); TAKE(L->lens_at, (uint64_t)L->rh * 4u); TAKE(L->glow_at, (uint64_t)L->rh * 4u); TAKE(L->lit_was, (uint64_t)L->rh * 8u); TAKE(L->turned, (uint64_t)L->rh * TURNS * 8u);
    TAKE(L->glass.near_, (uint64_t)BAND * w * 16u); TAKE(L->glass.who, (uint64_t)BAND * w * 16u);
    /* any lane may be dealt any band, and holds the solid part of as many as half again its share */
    TAKE(L->holder, (uint64_t)L->slots * 4u); TAKE(L->used_at, (uint64_t)L->slots * 4u);
    TAKE(L->body, (uint64_t)L->slots * BAND * w * 16u); TAKE(L->gloss, (uint64_t)L->slots * (BAND / 2 + 3) * (w / 2u + 2u) * 16u);
    TAKE(L->soft, (uint64_t)(BAND / 2 + 4) * (w / 2u + 16u) * 8u); TAKE(L->veil, (uint64_t)(BAND / 2 + 4) * (w / 2u + 16u) * 16u);
    TAKE(L->stone, (h / 2u + 4u) * (w / 2u + 16u) * 8u); TAKE(L->stone_at, (h / 2u + 4u) * 4u); TAKE(L->stony, h / 2u + 4u);
    TAKE(L->was_lo, h * 4u); TAKE(L->was_hi, h * 4u); TAKE(L->soft_lo, h * 4u); TAKE(L->soft_hi, h * 4u);
    if (real) {
        __builtin_memset(L->stone_at, 0, (size_t)(h / 2u + 4u) * 4u);
        __builtin_memset(L->room_at, 0, (size_t)L->rh * 4u); __builtin_memset(L->lens_at, 0, (size_t)L->rh * 4u); __builtin_memset(L->lit_was, 0, (size_t)L->rh * 8u); __builtin_memset(L->glow_at, 0, (size_t)L->rh * 4u);
        for (int32_t i = 0; i < L->slots; i++) { L->holder[i] = -1; L->used_at[i] = 0; }
        for (int32_t b = 0; b < BANDS; b++) L->band[b] = (Kept){ .slot = -1 };
    }
#undef TAKE
    return (uint64_t)(at - from);
}
static void shape(Light *L, int32_t w, int32_t h, int32_t lanes) { L->w = w; L->h = h; L->bands = (h + BAND - 1) / BAND; L->slots = (L->bands * 3 / 2 + lanes) / lanes; if (L->slots > L->bands) L->slots = L->bands; }
uint64_t smoke_light_bytes(int32_t w, int32_t h, int32_t lanes) {
    static Light t;
    shape(&t, w, h, lanes);
    return w > 8192 || h > 8192 ? UINT64_C(1) << 40 : up16(sizeof(Light)) + lay_out(&t, (uint8_t *)0);
}
static void light_make(Light *L);
static void stone_make(void);
int32_t smoke_light_mount(void *mem, int32_t w, int32_t h, int32_t lanes) {
    Light *L = (Light *)mem;
    if (w > 8192 || h > 8192) return -1;
    __builtin_memset(L, 0, sizeof *L);
    shape(L, w, h, lanes); L->still = INT32_MIN; L->lamps_at = 0; L->lens_n = L->room_n = L->body_n = L->part_n = L->frame_n = 1;
    lay_out(L, (uint8_t *)mem + up16(sizeof(Light)));
    light_make(L); stone_make();
    for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) {
        float g = (float)x * 0.06711056f + (float)y * 0.00583715f; g -= (float)(int32_t)g; g *= 52.9829189f; g -= (float)(int32_t)g; L->grain[y][x] = g;
        for (int c = 0; c < 4; c++) L->still_grain[y][4 * x + c] = (int16_t)(g * 128.f);
    }
    uint64_t *rolled = (uint64_t *)(void *)(L->roll + 1);
    if (*rolled != law_seed[0]) { smoke_roll(L->roll, law_seed[0]); *rolled = law_seed[0]; }                /* it is rolled once */
    /* the beam never moves: a round light with no edge, along its own axis */
    for (int k = 0; k < SHZ; k++) for (int j = 0; j < SHY; j++) for (int i = 0; i < SHX; i++) {
        const float v[3] = { ((float)i + 0.5f) / SHX - AIM[0], ((float)j + 0.5f) / SHY - AIM[1], ((float)k + 0.5f) / SHX - AIM[2] }, a = dot(v, KEY);
        L->beam[k][j][i] = gauss(dot(v, v) - a * a, AMPLE);
    }
    return 0;
}

/* ── the cigarette ─────────────────────────────────────────────────────────────────────────────── */

FN float beam_at(const float p[3]) {
    const float v[3] = { p[0] - AIM[0], p[1] - AIM[1], p[2] - AIM[2] }, a = dot(v, KEY);
    return gauss(dot(v, v) - a * a, AMPLE);
}
/* ── the still room ────────────────────────────────────────────────────────────────────────────── */

/* exposure 1.35, a shoulder x(1 + 0.18x)/(1 + 0.62x) and the code of the display are one rational of the root, within 0.17
 * of a step of the three in turn */
CV_FN f4 code_of(f4 v) {
    const f4 s = f4_sqrt(f4_max(v, f4_set(0.f)));
    return s * (f4_set(69.169281f) + s * (f4_set(-4580.4032f) + s * (f4_set(287073.84f) + s * f4_set(-10847.325f)))) / (f4_set(1.f) + s * (f4_set(-8.3520246f) + s * (f4_set(754.8739f) + s * f4_set(360.88431f))));
}
/* four rays at a time */
typedef struct { f4 x, y, z; } V4;
CV_FN f4 dot4(V4 a, const float b[3]) { return a.x * f4_set(b[0]) + a.y * f4_set(b[1]) + a.z * f4_set(b[2]); }
CV_FN f4 dotv(V4 a, V4 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
CV_FN V4 from4(V4 a, const float b[3]) { return (V4){ a.x - f4_set(b[0]), a.y - f4_set(b[1]), a.z - f4_set(b[2]) }; }
CV_FN f4 gauss4(f4 d2, float s) { return f4_exp2n(f4_max(d2 * f4_set(-0.7213475f / (s * s)), f4_set(-60.f))); }
FN void sky4(V4 d, f4 di, f4 o[3]) {
    static const float A[3] = { -0.5420f, 0.8280f, 0.1440f }, B[3] = { 0.8200f, 0.5700f, 0.0400f }, Q[3][3] = { { 0.0011f, 0.0062f, 0.0120f }, { 0.0015f, 0.0106f, 0.0060f }, { 0.0024f, 0.0180f, 0.0030f } };
    const f4 one = f4_set(1.f), up = d.z * di, ka = one + (one - dot4(d, A) * di) * f4_set(3.4f), kb = one + (one - dot4(d, B) * di) * f4_set(7.5f);
    const f4 ga = one / (ka * ka), gb = one / (kb * kb * (one + up * up * f4_set(9.f)));
    for (int c = 0; c < 3; c++) o[c] = f4_set(Q[c][0]) + f4_set(Q[c][1]) * ga + f4_set(Q[c][2]) * gb;
}
/* the dust in the beam: the line of sight through a round light with no edge has a closed form */
FN f4 shaft(const float O[3], V4 d, f4 dd, f4 stop) {
    const float w[3] = { O[0] - AIM[0], O[1] - AIM[1], O[2] - AIM[2] };
    const f4 dk = dot4(d, KEY), den = f4_max(dd - dk * dk, f4_set(1e-4f)), t = (dk * f4_set(dot(w, KEY)) - dot4(d, w)) / den;
    const V4 p = { f4_set(w[0]) + t * d.x, f4_set(w[1]) + t * d.y, f4_set(w[2]) + t * d.z };
    const f4 a = dot4(p, KEY), near2 = f4_max(dotv(p, p) - a * a, f4_set(0.f));
    return gauss4(near2, AMPLE * 0.72f) * f4_sqrt(dd / den) * f4_clamp01((stop - t) * f4_set(2.2f) + f4_set(0.5f)) * f4_clamp01(f4_set(1.25f) - f4_set(0.32f) * a);
}
/* how much of a light the cigarette keeps from places on the table */
FN f4 shade_of(const Stick *k, V4 w, const float l[3]) {
    const float *a = k->axis, la = dot(l, a);
    const f4 wl = dot4(w, l), wa = dot4(w, a), zero = f4_set(0.f), s = f4_min(f4_max((wa - f4_set(la) * wl) * f4_set(1.f / fmax_(1.f - la * la, 1e-4f)), zero), f4_set(k->burn + k->ash)), t = f4_max(s * f4_set(la) - wl, zero);
    const V4 g = { w.x + t * f4_set(l[0]) - s * f4_set(a[0]), w.y + t * f4_set(l[1]) - s * f4_set(a[1]), w.z + t * f4_set(l[2]) - s * f4_set(a[2]) };
    const f4 soft = f4_set(0.006f) + f4_set(0.085f) * t, u = f4_clamp01((f4_sqrt(dotv(g, g)) - f4_set(k->r) + soft) / (soft + soft));
    return u * u * (f4_set(3.f) - u - u);
}
static int room_row(Light *L, const Stick *k, int32_t j) {                                    /* whether any of the table is on it */
    const CavityLens *l = &L->lens;
    const float lift = fmax_(k->at[2], 0.f) / k->r, fire = k->fire * 0.0010f * k->tip[2], round = 1.f / (float)(L->w + L->h);
    const f4 one = f4_set(1.f), zero = f4_set(0.f); int low = 0;
    static const float DUST[3] = { 0.0052f * 0.80f, 0.0052f * 0.985f * 0.95f, 0.0052f * 0.96f * 1.15f };
    {
        const float N = (float)L->step, v0 = N * (float)j, e = (l->cy - v0) / l->F, vy = (v0 - (float)L->h * 0.5f) * round;
        for (int32_t i = 0; i < L->rw; i += 4) {
            const f4 px = { N * (float)i, N * (float)(i + 1), N * (float)(i + 2), N * (float)(i + 3) }, s = (px - f4_set(l->cx)) * f4_set(1.f / l->F);
            const V4 d = { f4_set(l->ahead[0] + e * l->up[0]) + s * f4_set(l->right[0]), f4_set(l->ahead[1] + e * l->up[1]) + s * f4_set(l->right[1]), f4_set(l->ahead[2] + e * l->up[2]) + s * f4_set(l->right[2]) };
            const f4 dd = dotv(d, d), di = one / f4_sqrt(dd);
            f4 v[3], stop = f4_set(1e6f), mirror = zero;
            sky4(d, di, v);
            const i4 on = (i4)(d.z < f4_set(-1e-5f));
            if (i4_any(on)) {
                low = 1;
                const V4 m = { d.x, d.y, f4_pick(on, -d.z, one) };
                const f4 t = f4_set(l->at[2]) / m.z;
                const V4 P = { f4_set(l->at[0]) + t * d.x, f4_set(l->at[1]) + t * d.y, zero }, w = from4(P, k->at);
                const f4 x = P.x - f4_set(0.5f), y = P.y - f4_set(0.5f), r2 = x * x + y * y, up = m.z * di, f = one - up, fres = f4_set(0.045f) + f4_set(0.75f) * f * f * f * f * f;
                const V4 h = { f4_set(KEY[0]) - d.x * di, f4_set(KEY[1]) - d.y * di, f4_set(KEY[2]) + up }, q = { f4_set(LOW[0]) - d.x * di, f4_set(LOW[1]) - d.y * di, f4_set(LOW[2]) + up };
                f4 a = h.z * h.z / dotv(h, h), b = q.z * q.z / dotv(q, q); a *= a; a *= a; a *= a; b *= b; b *= b; b *= b;
                const V4 g = from4(P, AIM);
                const f4 ga = dot4(g, KEY), lit = gauss4(dotv(g, g) - ga * ga, AMPLE) * shade_of(k, w, KEY), warm = shade_of(k, w, LOW) / (one + f4_set(1.6f) * r2);
                const f4 foot = f4_sqrt(w.x * w.x + w.y * w.y) * f4_set(1.f / k->r), close = one - f4_set(0.72f) / (f4_set(1.f + lift) + f4_max(foot - one, zero) * f4_set(1.1f));
                const f4 slate = f4_set(0.98f);
                const f4 cs = slate * close, k0 = lit * (f4_set(0.020f) + f4_set(0.30f) * a * (f4_set(0.25f) + fres)) * cs, k1 = warm * (f4_set(0.0014f) + f4_set(0.050f) * b * (f4_set(0.2f) + fres)) * cs;
                const V4 n = from4(P, k->tip);
                const f4 e2 = dotv(n, n), k2 = f4_set(fire) / (f4_set(0.05f) + e2 * f4_sqrt(e2)) * slate;
                /* the black gloss: the room again */
                f4 gloss[3];
                sky4(m, di, gloss);
                for (int c = 0; c < 3; c++) gloss[c] *= f4_set(1.1f);
                const f4 fade = one / (one + f4_set(0.42f) * r2 * r2), gl = fres * close, keep = f4_pick(on, fade, zero);
                for (int c = 0; c < 3; c++) v[c] = v[c] * (one - keep) + (f4_set(KEY_RGB[c]) * k0 + f4_set(LOW_RGB[c]) * k1 + f4_set(FIRE[c]) * k2 + gloss[c] * gl) * keep;
                stop = f4_pick(on, t, stop); mirror = gl * keep / (one + f4_set(0.10f) * t * t);
            }
            /* the dust in the beam, and the glass darkens toward its corners */
            const f4 dust = shaft(l->at, d, dd, stop), vx = (px - f4_set(l->cx)) * f4_set(round), dim = one - f4_set(1.5f) * f4_clamp01(vx * vx + f4_set(vy * vy * 0.7f));
            f4 z[4];
            for (int c = 0; c < 3; c++) z[c] = (v[c] + f4_set(DUST[c]) * dust) * dim;
            z[3] = mirror;
            const f4 t0 = __builtin_shufflevector(z[0], z[1], 0, 4, 1, 5), t1 = __builtin_shufflevector(z[2], z[3], 0, 4, 1, 5), t2 = __builtin_shufflevector(z[0], z[1], 2, 6, 3, 7), t3 = __builtin_shufflevector(z[2], z[3], 2, 6, 3, 7);
            const f4 o[4] = { __builtin_shufflevector(t0, t1, 0, 1, 4, 5), __builtin_shufflevector(t0, t1, 2, 3, 6, 7), __builtin_shufflevector(t2, t3, 0, 1, 4, 5), __builtin_shufflevector(t2, t3, 2, 3, 6, 7) };
            __builtin_memcpy(L->room + (int64_t)j * L->rw + i, o, (size_t)(L->rw - i < 4 ? L->rw - i : 4) * 16u);
        }
    }
    return low;
}

/* ── the stone ─────────────────────────────────────────────────────────────────────────────────────
 *
 * the table is black feldspar, polished. its crystals grew from their seeds, each faster along one of its ways, until each
 * had met its neighbours, so every place belongs to the crystal that came to it first and there is nothing between them.
 * inside, each is cleft in planes of its own lean. where those planes turn a lamp to the lens the whole crystal lights up. */
enum { STONE = 128 };                                     /* seeds on a side before they come again, 88 to a width of the chamber */
#define SEEDS 88.f
typedef struct { float x, y, xx, xy, yy, n[3], tone; } Crystal;
static Crystal crystal[STONE][STONE];
static void stone_make(void) {
    if (crystal[0][0].xx > 0.f) return;
    for (int32_t j = 0; j < STONE; j++) for (int32_t i = 0; i < STONE; i++) {
        float r[8]; uint32_t h = (uint32_t)i * UINT32_C(0x9E3779B1) ^ (uint32_t)j * UINT32_C(0x85EBCA77);
        for (int32_t k = 0; k < 8; k++) { h ^= h >> 15; h *= UINT32_C(0x2C1B3C6D); h ^= h >> 13; h *= UINT32_C(0x297A2D39); h ^= h >> 16; r[k] = (float)(h & 0xffffu) * (1.f / 65535.f); }
        const float long_ = 0.80f + 0.55f * r[2], fast = 0.72f + 0.70f * r[3], c = 2.f * r[4] - 1.f, q = __builtin_sqrtf(fmax_(1.f - c * c, 0.f)), a = 1.f / (long_ * long_), b = long_ * long_, lean = 0.80f * __builtin_sqrtf(r[5]), turn = 2.f * r[6] - 1.f, side = (r[7] > 0.5f ? 1.f : -1.f) * __builtin_sqrtf(fmax_(1.f - turn * turn, 0.f));
        crystal[j][i] = (Crystal){ 0.12f + 0.76f * r[0], 0.12f + 0.76f * r[1], fast * (a * c * c + b * q * q), fast * 2.f * (a - b) * c * q, fast * (a * q * q + b * c * c), { lean * turn, lean * side, __builtin_sqrtf(1.f - lean * lean) }, -24.f + 26.f * r[1] + (r[3] * r[6] > 0.62f ? 22.f * r[0] : 0.f) };
    }
}
/* a row of it under the lens, at every second observer */
static void stone_row(Light *L, int32_t k) {
    const CavityLens *l = &L->lens; const int32_t n = L->w / 2 + 2; int16_t *o = L->stone + (int64_t)k * (L->w / 2 + 16) * 4;
    const float e = (l->cy - (float)(2 * k + 1)) / l->F, dz = l->ahead[2] + e * l->up[2], t = dz < -1e-4f ? -l->at[2] / dz : 0.f, size = t > 0.f ? l->F / (t * SEEDS) * fmin_(-1.4f * dz, 1.f) : 0.f, seen = clamp01((size - 1.6f) * 0.25f);
    L->stone_at[k] = L->lens_n; L->stony[k] = seen > 0.f;
    if (seen <= 0.f) return;
    const float bx = l->at[0] + t * (l->ahead[0] + e * l->up[0]), by = l->at[1] + t * (l->ahead[1] + e * l->up[1]), dx = t * l->right[0] / l->F, dy = t * l->right[1] / l->F;
    const f4 step = f4_set(SEEDS) * (f4){ -3.f, -1.f, 1.f, 3.f }, du = step * f4_set(dx), dv = step * f4_set(dy);
    const Crystal *near_[9] = { 0 }; int16_t shows[9][4]; uint32_t made = 0; int32_t cu = INT32_MIN, cv = INT32_MIN; float h[3] = { 0.f }, w[3] = { 0.f }, lamp = 0.f, low = 0.f;
    for (int32_t i = 0; i < n; i += 4) {
        const float a = (float)(2 * i + 4) - l->cx, um = (bx + a * dx) * SEEDS + 4096.f, vm = (by + a * dy) * SEEDS + 4096.f; const int32_t u0 = (int32_t)um, v0 = (int32_t)vm;
        if (!(i & 15)) {                                                                      /* halfway between each lamp and the lens, and how much of the lamp comes here */
            const float P[3] = { bx + (a + 12.f) * dx, by + (a + 12.f) * dy, 0.f }, r2 = (P[0] - 0.5f) * (P[0] - 0.5f) + (P[1] - 0.5f) * (P[1] - 0.5f); float d[3]; ray(l, (float)(2 * i + 16), (float)(2 * k + 1), d); norm3(d);
            for (int c = 0; c < 3; c++) { h[c] = KEY[c] - d[c]; w[c] = LOW[c] - d[c]; }
            norm3(h); norm3(w); made = 0;
            lamp = 7600.f * seen * (0.10f + beam_at(P)); low = 2300.f * seen / (1.f + 1.6f * r2);
        }
        if (u0 != cu || v0 != cv) { cu = u0; cv = v0; made = 0; for (int32_t q = 0; q < 9; q++) near_[q] = &crystal[(v0 + q / 3 - 1) & (STONE - 1)][(u0 + q % 3 - 1) & (STONE - 1)]; }
        const f4 U = f4_set(um - (float)u0 + 1.f) + du, V = f4_set(vm - (float)v0 + 1.f) + dv; f4 best = f4_set(1e9f); i4 who = i4_set(0);
        for (int32_t q = 0; q < 9; q++) {                                                      /* which came here first */
            const Crystal *c = near_[q]; const f4 x = U - f4_set(c->x + (float)(q % 3)), y = V - f4_set(c->y + (float)(q / 3)), when = x * (x * f4_set(c->xx) + y * f4_set(c->xy)) + y * y * f4_set(c->yy); const i4 first = (i4)(when < best);
            best = f4_pick(first, when, best); who = i4_pick(first, i4_set(q), who);
        }
        for (int32_t q = 0; q < 4; q++) {
            const int32_t e_ = who[q]; int16_t *s_ = shows[e_];
            if (!(made >> e_ & 1u)) {                                                          /* what one of them shows is asked once */
                const Crystal *c = near_[e_]; float f = clamp01((dot(h, c->n) - 0.968f) * 34.f), g = clamp01((dot(w, c->n) - 0.968f) * 34.f); f *= f * lamp; g *= g * low; made |= 1u << e_;
                s_[0] = (int16_t)(0.42f * f + g); s_[1] = (int16_t)(0.68f * f + 0.60f * g); s_[2] = (int16_t)(f + 0.30f * g); s_[3] = (int16_t)(c->tone * seen);
            }
            __builtin_memcpy(o + 4 * (i + q), s_, 8);
        }
    }
}
/* what the stone makes of what is shown over it */
CV_FN h8 polish(h8 v, h8 s) { return v + (v >> 7) * __builtin_shufflevector(s, s, 3, 3, 3, 3, 7, 7, 7, 7) + s; }

/* the part of the glass where the cigarette is, from a place along it to the end of its ash */
static void box_of(const Light *L, const SmokeSight *s, float from, float sign, int32_t box[4]) {
    const CavityLens *l = &L->lens;
    const float r_ = (float)SMOKE_RADIUS / SMOKE_WX, to = s->coal.length + fmax_(s->coal.ash, 0.f) + 0.4f * r_;
    box[0] = L->w; box[1] = L->h; box[2] = 0; box[3] = 0;
    for (int e = 0; e < 3; e++) {
        float p[3]; for (int c = 0; c < 3; c++) p[c] = s->foot[c] + s->axis[c] * (e ? to : from) + (e == 2 ? s->coal.bend[c] : 0.f);
        p[2] *= sign;
        const Spot q = spot(l, p);
        if (q.iz <= 0.f || q.iz > 12.f) { box[0] = 0; box[1] = 0; box[2] = L->w; box[3] = L->h; return; }
        const float r = r_ * l->F * q.iz * 1.22f + 3.f;
        if (q.x - r < (float)box[0]) box[0] = q.x - r < 0.f ? 0 : (int32_t)(q.x - r);
        if (q.y - r < (float)box[1]) box[1] = q.y - r < 0.f ? 0 : (int32_t)(q.y - r);
        if (q.x + r > (float)box[2]) box[2] = q.x + r > (float)L->w ? L->w : (int32_t)(q.x + r) + 1;
        if (q.y + r > (float)box[3]) box[3] = q.y + r > (float)L->h ? L->h : (int32_t)(q.y + r) + 1;
    }
}
static void stick_of(const SmokeSight *s, SmokeStick *k) {
    for (int c = 0; c < 3; c++) { k->foot[c] = s->foot[c]; k->axis[c] = s->axis[c]; k->ex[c] = s->ex[c]; k->bend[c] = s->coal.bend[c]; }
    k->ey[0] = k->axis[1] * k->ex[2] - k->axis[2] * k->ex[1]; k->ey[1] = k->axis[2] * k->ex[0] - k->axis[0] * k->ex[2]; k->ey[2] = k->axis[0] * k->ex[1] - k->axis[1] * k->ex[0];
    k->front = s->coal.length; k->top = s->coal.length + fmax_(s->coal.ash, 0.f); k->fire = s->coal.fire; k->fallen = s->ash_;
}
/* a place for the solid part of a band's picture. the one that has waited longest gives way */
static int32_t slot_for(Light *L, int32_t b) {
    Kept *h = &L->band[b];
    if (h->slot < 0) {
        int32_t s = 0;
        for (int32_t i = 0; i < L->slots; i++) { if (L->holder[i] < 0) { s = i; break; } if (L->used_at[i] < L->used_at[s]) s = i; }
        if (L->holder[s] >= 0) { Kept *o = &L->band[L->holder[s]]; o->slot = -1; o->body = o->gloss = 0; }
        L->holder[s] = b; h->slot = s; h->body = h->gloss = 0;
    }
    L->used_at[h->slot] = L->frame_n;
    return h->slot;
}
#define GLOSS_ROWS (BAND / 2 + 3)
FN f4 *gloss_of(const Light *L, int32_t slot) { return L->gloss + (int64_t)slot * GLOSS_ROWS * (L->w / 2 + 2); }
FN f4 *body_at(const Light *L, int32_t slot) { return L->body + (int64_t)slot * BAND * L->w; }
static void glass_over(GrainGlass *G, const CavityLens *l, int32_t w, int32_t x0, int32_t x1, int32_t y0, int32_t y1, int32_t row0, int32_t row1) {
    G->F = l->F; G->cx = l->cx; G->cy = l->cy; G->w = w; G->x0 = x0; G->x1 = x1; G->y0 = y0; G->y1 = y1; G->row0 = row0; G->row1 = row1; G->grains = 0; G->most = GRAINS;
    for (int32_t y = y0; y < y1; y++) __builtin_memset(G->near_ + (int64_t)(y - row0) * w + x0, 0, (size_t)(x1 - x0) * 16u);
}
/* what the black gloss shows of it in a band: the same grains from under the table, at half the size */
static void below(Light *L, int32_t b, int32_t y0, int32_t y1) {
    const int32_t *box = L->gloss_box, w = L->w / 2 + 2, top = (y0 >> 1) - 1;
    int32_t a = top < box[1] ? box[1] : top, e = ((y1 - 1) >> 1) + 2 > box[3] ? box[3] : ((y1 - 1) >> 1) + 2;
    if (a >= e || box[0] >= box[2]) return;
    f4 *o = gloss_of(L, slot_for(L, b));
    if (L->band[b].gloss == L->room_n) return;
    L->band[b].gloss = L->room_n;
    CavityLens l = L->lens; l.F *= 0.5f; l.cx *= 0.5f; l.cy *= 0.5f;
    glass_over(&L->glass, &l, w, box[0], box[2], a, e, a, e);
    smoke_body_lay(&L->glass, L->roll, 1);
    for (int32_t y = a; y < e; y++) smoke_body_row(&L->glass, L->roll, &l, 1, y, box[0], box[2], o + (int64_t)(y - top) * w + box[0]);
}
/* what is solid in a band is laid grain by grain, and each observer is asked which of them it sees. returns the rows that were asked */
static void body(Light *L, int32_t b, int32_t y0, int32_t asked[2]) {
    Kept *h = &L->band[b]; const int32_t *all = L->whole[b];
    asked[0] = asked[1] = 0;
    if (all[0] >= all[2]) { h->part = L->part_n; h->body = 0; return; }
    f4 *o = body_at(L, slot_for(L, b));
    if (h->body == L->body_n && h->part == L->part_n) return;
    const int32_t *q = h->body == L->body_n && h->part + 1u == L->part_n ? L->part[b] : all;                  /* what changed since, or all of it */
    if (q == all) for (int32_t y = 0; y < BAND; y++) __builtin_memset(o + (int64_t)y * L->w + all[0], 0, (size_t)(all[2] - all[0]) * 16u);
    h->body = L->body_n; h->part = L->part_n;
    if (q[0] >= q[2]) return;
    glass_over(&L->glass, &L->lens, L->w, q[0], q[2], q[1], q[3], y0, y0 + BAND < L->h ? y0 + BAND : L->h);
    smoke_body_lay(&L->glass, L->roll, 0);
    for (int32_t y = q[1]; y < q[3]; y++) smoke_body_row(&L->glass, L->roll, &L->lens, 0, y, q[0], q[2], o + (int64_t)(y - y0) * L->w + q[0]);
    asked[0] = q[1]; asked[1] = q[3];
}
FN void box_add(int32_t a[4], const int32_t b[4]) { if (b[0] >= b[2] || b[1] >= b[3]) return; if (a[0] >= a[2]) { for (int e = 0; e < 4; e++) a[e] = b[e]; return; } for (int e = 0; e < 2; e++) { if (b[e] < a[e]) a[e] = b[e]; if (b[e + 2] > a[e + 2]) a[e + 2] = b[e + 2]; } }
/* a box laid over the bands it touches */
static void spread(int32_t (*to)[4], const int32_t e[4]) {
    if (e[0] >= e[2]) return;
    for (int32_t b = e[1] / BAND; b * BAND < e[3]; b++) { const int32_t c[4] = { e[0], e[1] > b * BAND ? e[1] : b * BAND, e[2], e[3] < (b + 1) * BAND ? e[3] : (b + 1) * BAND }; box_add(to[b], c); }
}
/* how far about its middle a ball of radius s is seen at most: what of it is nearer is seen larger, and the more so toward the edge of the glass */
FN float seen_by(const CavityLens *l, Spot q, float s) { const float k = s * q.iz, x = (q.x - l->cx) / l->F, y = (q.y - l->cy) / l->F; return k < 0.9f ? l->F * k / (1.f - k) * __builtin_sqrtf(1.f + x * x + y * y) + 1.f : 1e5f; }
/* where a body of ash that has left the rod is on the glass, and its shade on the table */
static int fallen_box(const Light *L, int32_t b, const float at[3], int32_t e[4]) {
    const float R = (float)SMOKE_RADIUS / SMOKE_WX, soft = smoke_body_shade(L->roll, b, at[2]), h = fmax_(at[2], 0.f) * 0.5f / KEY[2], on[3] = { at[0] - KEY[0] * h, at[1] - KEY[1] * h, 0.f };
    float o[4] = { 1e6f, 1e6f, -1e6f, -1e6f };
    for (int k = 0; k < 2; k++) {
        const Spot q = spot(&L->lens, k ? on : at); const float r = seen_by(&L->lens, q, k ? soft : 1.5f * R);
        if (q.iz <= 0.f || (k && soft == 0.f)) continue;
        o[0] = fmin_(o[0], q.x - r); o[1] = fmin_(o[1], q.y - r); o[2] = fmax_(o[2], q.x + r); o[3] = fmax_(o[3], q.y + r);
    }
    if (!(o[2] >= 0.f && o[0] <= (float)L->w && o[3] >= 0.f && o[1] <= (float)L->h)) return 0;
    e[0] = (int32_t)fmax_(o[0], 0.f); e[1] = (int32_t)fmax_(o[1], 0.f); e[2] = (int32_t)fmin_(o[2] + 1.f, (float)L->w); e[3] = (int32_t)fmin_(o[3] + 1.f, (float)L->h);
    return 1;
}
/* what of the body has to be asked again since the last frame: all of it when the lens or the cigarette moved, the coal when it
 * has burnt on, and wherever a piece of ash has been and is */
static void changed(Light *L, const SmokeSight *s, int fresh) {
    const float r_ = (float)SMOKE_RADIUS / SMOKE_WX;
    if (!fresh && L->stirred == s->stirred && L->laid == s->laid) return;
    L->stirred = s->stirred; L->laid = s->laid;
    int32_t e[4];
    __builtin_memset(L->part, 0, sizeof L->part);
    if (fresh) { __builtin_memset(L->whole, 0, sizeof L->whole); box_of(L, s, 0.f, 1.f, e); spread(L->whole, e); }
    box_of(L, s, s->coal.length - 2.6f * r_, 1.f, e);                                             /* the coal's own part, and what it was before: the ash may be gone */
    { const int32_t tall = (int32_t)(6.f * r_ * L->lens.F / L->lens.dist); e[1] = e[1] - tall < 0 ? 0 : e[1] - tall; }
    spread(L->part, e); spread(L->whole, e);
    for (int32_t b = 0; b < ASH_BODIES; b++) {
        const float *x = s->ash_[b].x[1], age = s->ash_[b].age; float *w = L->was[b];
        const int there = age >= 0.f, had = w[2] > -9.f, moved = there != had || (there && (age < 48.f || w[0] != x[0] || w[1] != x[1] || w[2] != x[2]));
        if (!there && !had) continue;
        if (moved && had && fallen_box(L, b, w, e)) spread(L->part, e);
        if (there && fallen_box(L, b, x, e)) { if (moved) spread(L->part, e); if (fresh || moved) spread(L->whole, e); }
        if (there) for (int c = 0; c < 3; c++) w[c] = x[c]; else w[2] = -10.f;
    }
    if (fresh) L->body_n++;
    L->part_n++;
    SmokeStick k; stick_of(s, &k);
    smoke_body_set(L->roll, &k, &L->lens, 0);
    if (!fresh) return;
    __builtin_memset(L->gloss_box, 0, sizeof L->gloss_box);
    if (L->lens.ahead[2] > 0.15f) return;
    box_of(L, s, 0.f, -1.f, e);
    const int32_t foot = (int32_t)(L->lens.cy + L->lens.F * 0.02f);
    if (e[1] < foot) e[1] = foot < 0 ? 0 : foot;
    if (e[0] >= e[2] || e[1] >= e[3]) return;
    for (int c = 0; c < 4; c++) L->gloss_box[c] = e[c] / 2 + (c > 1);
    CavityLens l = L->lens; l.F *= 0.5f; l.cx *= 0.5f; l.cy *= 0.5f;
    smoke_body_set(L->roll, &k, &l, 1);
}

/* ── the light in the chamber ──────────────────────────────────────────────────────────────────── */

#define SH(i, j, k) (((k) + 1) * (SHY + 2) * (SHX + 2) + ((j) + 1) * (SHX + 2) + (i) + 1)
/* each layer takes its light through the one above it, from where that light comes */
static void fall_of(float *shade, const uint16_t (*thick)[SHY][SHX], const float l[3], float weight) {
    const float ddx = -l[0] / l[2], ddy = -l[1] / l[2], path = 1.f / l[2] * SHADOW * weight * (1.f / 1024.f);
    for (int32_t i = 0; i < (SHZ + 2) * (SHY + 2) * (SHX + 2); i++) shade[i] = 1.f;
    for (int k = SHZ - 1; k >= 0; k--) for (int j = 0; j < SHY; j++) {
        const float y = (float)j - ddy;
        const int32_t b = (int32_t)(y + 64.f) - 64;
        if (b < -1 || b > SHY - 1) { for (int i = 0; i < SHX; i++) { const float d = (float)thick[k][j][i] * path; shade[SH(i, j, k)] = 1.f / (1.f + d + 0.5f * d * d); } continue; }
        const float v = y - (float)b;
        for (int i = 0; i < SHX; i++) {
            const float x = (float)i - ddx, d = (float)thick[k][j][i] * path;
            const int32_t a = (int32_t)(x + 64.f) - 64;
            float t = 1.f;
            if (a >= -1 && a <= SHX - 1) { const float u = x - (float)a, *p = shade + SH(a, b, k + 1); t = (p[0] * (1.f - u) + p[1] * u) * (1.f - v) + (p[SHX + 2] * (1.f - u) + p[SHX + 3] * u) * v; }
            shade[SH(i, j, k)] = t / (1.f + d + 0.5f * d * d);
        }
    }
}
void smoke_shade(const uint16_t (*thick)[SHY][SHX], SmokeSight *o) {
    static float key[(SHZ + 2) * (SHY + 2) * (SHX + 2)], warm[(SHZ + 2) * (SHY + 2) * (SHX + 2)];
    const float low[3] = { LOW[0], LOW[1], 0.62f };                                          /* its shade is thrown as if from a little higher */
    fall_of(key, thick, KEY, 1.f);
    fall_of(warm, thick, low, 0.7f);
    for (int k = 0; k < SHZ; k++) for (int j = 0; j < SHY; j++) for (int i = 0; i < SHX; i++) { const int32_t a = SH(i, j, k); o->shade[k][j][i][0] = (uint8_t)(key[a] * 255.f + 0.5f); o->shade[k][j][i][1] = (uint8_t)(warm[a] * 255.f + 0.5f); }
}
static void lamps(Light *L, const SmokeSight *s) {
    const CavityLens *l = &L->lens;
    /* smoke turns most of the light on: it is brightest against the lamp */
    const float ck = 0.5f - 0.5f * dot(KEY, l->ahead) * -1.f, cl = 0.5f - 0.5f * dot(LOW, l->ahead) * -1.f;
    const float pk = 0.34f + 1.30f * ck * ck * ck, pl = 0.30f + 1.20f * cl * cl * cl;
    const f4 key = rgb_(KEY_RGB, 1.95f * pk) * (f4){ 0.93f, 0.98f, 1.05f, 0.f }, warm = rgb_(LOW_RGB, 0.36f * pl), amb = { 0.030f, 0.041f, 0.062f, 0.f }, one = { 0.f, 0.f, 0.f, 1.f };
    for (int k = -1; k <= SHZ; k++) for (int j = -1; j <= SHY; j++) for (int i = -1; i <= SHX; i++) {
        const int32_t x = i < 0 ? 0 : i > SHX - 1 ? SHX - 1 : i, y = j < 0 ? 0 : j > SHY - 1 ? SHY - 1 : j, c = k < 0 ? 0 : k > SHZ - 1 ? SHZ - 1 : k;
        const float b = L->beam[c][y][x], on = (float)s->shade[c][y][x][0] * (1.f / 255.f), side = (float)s->shade[c][y][x][1] * (1.f / 255.f);
        const float z = ((float)k + 0.5f) / SHX, low_z = 1.f / (1.f + 0.9f * z * z);
        L->lamp[SH(i, j, k)] = key * f4_set(on * (0.045f + b)) + warm * f4_set(side * low_z) + amb * f4_set(0.5f + 0.5f * on) + one;
    }
}

/* where each parcel is on the glass and what light it turns to it */
static void parcels(Light *L, const SmokeSight *a, const SmokeSight *b, float between, int32_t from, int32_t n) {
    const CavityLens *l = &L->lens;
    const f4 M0 = { l->right[0], -l->up[0], l->ahead[0], 0.f }, M1 = { l->right[1], -l->up[1], l->ahead[1], 0.f }, M2 = { l->right[2], -l->up[2], l->ahead[2], 0.f };
    const f4 at = { l->at[0], l->at[1], l->at[2], 0.f }, bw = f4_set(between);
    const float *e = b->tip, fire = 0.9f + b->fire * 1.5f;
    static const float NONE[4] = { 0.f, 0.f, 0.f, -1.f };
    for (int32_t i = from; i < n; i++) {
        const f4 A = f4_load(i >= a->from && i < a->n ? a->parcel[i - a->from] : NONE), B = f4_load(i >= b->from && i < b->n ? b->parcel[i - b->from] : NONE);
        const f4 p = B[3] < 0.f ? A : A[3] < 0.f ? B : A + (B - A) * bw;
        const float w = B[3] < 0.f ? A[3] : B[3];
        if (w < 0.f) { L->age[i] = -1.f; L->iz[i] = 0.f; continue; }
        const float whole = (float)(int32_t)w;
        L->age[i] = whole; L->gap[i] = (w - whole) * 8.f;
        float lump = 1.f;
        if (whole >= (float)SMOKE_BREATH) { const float f = (w - whole) * 32.f, g = (float)(int32_t)f; L->gap[i] = g * 0.25f; lump = 0.12f + 2.0f * (f - g); }
        L->qx[i] = p[0]; L->qy[i] = p[1]; L->qz[i] = p[2];
        const f4 v = p - at, c = f4_set(v[0]) * M0 + f4_set(v[1]) * M1 + f4_set(v[2]) * M2;
        if (c[2] < 0.10f) { L->iz[i] = 0.f; L->px[i] = -1e6f; L->py[i] = -1e6f; continue; }
        const float iz = 1.f / c[2];
        L->iz[i] = iz; L->px[i] = l->cx + l->F * c[0] * iz; L->py[i] = l->cy + l->F * c[1] * iz;
        /* its light, between the eight nearest */
        const float gx = fmin_(fmax_(p[0], 0.f), 0.9999f) * (float)SHX + 0.5f, gy = fmin_(fmax_(p[1], 0.f), 0.9999f) * (float)SHY + 0.5f, gz = fmin_(fmax_(p[2], 0.f), 1.9999f) * (float)SHX + 0.5f;
        const int32_t x = (int32_t)gx, y = (int32_t)gy, z = (int32_t)gz;
        const f4 u = f4_set(gx - (float)x), t = f4_set(gy - (float)y), r = f4_set(gz - (float)z);
        const f4 *q = L->lamp + z * (SHY + 2) * (SHX + 2) + y * (SHX + 2) + x, *o = q + (SHY + 2) * (SHX + 2);
        const f4 q0 = q[0] + (q[1] - q[0]) * u, q1 = q[SHX + 2] + (q[SHX + 3] - q[SHX + 2]) * u, o0 = o[0] + (o[1] - o[0]) * u, o1 = o[SHX + 2] + (o[SHX + 3] - o[SHX + 2]) * u;
        const f4 h0 = q0 + (q1 - q0) * t, h1 = o0 + (o1 - o0) * t;
        f4 v4 = h0 + (h1 - h0) * r;
        const float ex = p[0] - e[0], ey = p[1] - e[1], ez = p[2] - e[2], ed = ex * ex + ey * ey + ez * ez, e2 = 1.f + 170.f * ed, ew = 1.f + 62.f * ed;
        v4 += rgb_(FIRE, fire / (ew * ew));
        const int breath = whole >= (float)SMOKE_BREATH;
        if (!breath) v4 *= (f4){ 0.90f, 0.97f, 1.09f, 1.f };                                  /* smoke from the coal is finer, and bluer */
        /* it is lost into the dark before it meets an end of the chamber, and it thins as it ages */
        const float wx = fmin_(p[0], 1.f - p[0]), wy = fmin_(p[1], 1.f - p[1]), side = breath && whole < (float)(SMOKE_BREATH + 90) ? 1.f : smooth(-0.02f, 0.20f, fmin_(wx, wy)), old = (whole - (breath ? (float)SMOKE_BREATH : 0.f)) * (1.f / 1300.f);
        /* hot vapour is not yet smoke */
        const float hot = breath ? 1.f : smooth(1.f, 5.f, e2);
        const float time = whole - (breath ? (float)(SMOKE_BREATH + SMOKE_WAY) : 0.f), gone = clamp01(((float)SMOKE_LIFE - time) * (1.f / 620.f));   /* it is gone from sight before it comes to rest */
        const float keep = gone * gone * (3.f - 2.f * gone) * hot * side * smooth(2.02f, 1.70f, p[2]) / (1.f + old * old) * smooth(-0.05f, 0.10f, p[2]);
        L->lit[i] = (f4){ 1.f, v4[0], v4[1], v4[2] } * f4_set(keep * lump);
    }
}

/* ── the parcels on the lattices ───────────────────────────────────────────────────────────────── */

CV_FN void lay_at(Plane *p, float fx, float fy, f4 o) {
    if (!(fx > 1.f && fx < p->fw && fy >= 1.f && fy < (float)(p->rows + 3))) return;
    const int32_t i = (int32_t)fx, j = (int32_t)fy;
    const float a = fx - (float)i - 0.5f, b = fy - (float)j - 0.5f;
    const float w0 = 0.5f * (0.5f - a) * (0.5f - a), w2 = 0.5f * (0.5f + a) * (0.5f + a), v0 = 0.5f * (0.5f - b) * (0.5f - b), v2 = 0.5f * (0.5f + b) * (0.5f + b);
    const float wy[3] = { v0 * p->area, (1.f - v0 - v2) * p->area, v2 * p->area };
    const f4 W0 = f4_set(w0), W1 = f4_set(1.f - w0 - w2), W2 = f4_set(w2);
    f4 *q = p->c + (int64_t)(j - 1) * p->stride + i - 1;
    for (int k = 0; k < 3; k++, q += p->stride) {
        const f4 g = o * f4_set(wy[k]); const int32_t r = j - 1 + k;
        q[0] += g * W0; q[1] += g * W1; q[2] += g * W2;
        if (i - 1 < p->lo[r]) p->lo[r] = i - 1;
        if (i + 2 > p->hi[r]) p->hi[r] = i + 2;
    }
}
CV_FN void lay(Plane *p, float x, float y, f4 o) { lay_at(p, x * p->inv + (float)RIM, y * p->inv + p->off, o); }      /* two rows above the band is row 0 of what is kept */
static void wipe(Plane *p) {
    for (int32_t r = 0; r < p->rows + 4; r++) {
        if (p->lo[r] >= p->hi[r]) continue;
        __builtin_memset(p->c + (int64_t)r * p->stride + p->lo[r], 0, (size_t)(p->hi[r] - p->lo[r]) * 16u);
        p->lo[r] = p->w; p->hi[r] = 0;
    }
}
/* one row of a finer lattice through a linear weave of the coarser: adds to o, returns the columns it reached */
#define FAINT 0.0016f                                                                         /* as deep as smoke may be and not be seen */
static void trim(Plane *p) {
    for (int32_t r = 0; r < p->rows + 4; r++) {
        const f4 *c = p->c + (int64_t)r * p->stride; int32_t a = p->lo[r], b = p->hi[r];
        while (a < b && c[a][0] <= FAINT * 0.25f) a++;
        while (b > a && c[b - 1][0] <= FAINT * 0.25f) b--;
        p->from[r] = a; p->to[r] = b;
    }
}
static void weave(const Plane *q, int32_t r, f4 *o, int32_t width, int32_t *lo, int32_t *hi) {
    const int32_t y = r - RIM, j = (y >> 1) + RIM, k = y & 1 ? j + 1 : j - 1;
    int32_t cl = q->w, ch = 0;
    const f4 *a = 0, *b = 0;
    const int32_t ja = j - q->base + 2, jb = k - q->base + 2;
    if (ja >= 2 && ja < q->rows + 2 && q->from[ja] < q->to[ja]) { a = q->c + (int64_t)ja * q->stride; cl = q->from[ja]; ch = q->to[ja]; }
    if (jb >= 2 && jb < q->rows + 2 && q->from[jb] < q->to[jb]) { b = q->c + (int64_t)jb * q->stride; if (q->from[jb] < cl) cl = q->from[jb]; if (q->to[jb] > ch) ch = q->to[jb]; }
    if (cl >= ch) return;
    const f4 none = f4_set(0.f), q3 = f4_set(0.75f), q1 = f4_set(0.25f);
#define AT(i) ((a && (i) >= 0 && (i) < q->w ? a[i] * q3 : none) + (b && (i) >= 0 && (i) < q->w ? b[i] * q1 : none))
    f4 prev = AT(cl - 2), here = AT(cl - 1);
    int32_t from = 2 * (cl - 1 - RIM) + RIM, to = 2 * (ch - RIM) + RIM + 2;
    for (int32_t i = cl - 1, x = from; i <= ch; i++, x += 2) {
        const f4 next = AT(i + 1);
        if (x >= 0 && x < width) o[x] += here * q3 + prev * q1;
        if (x + 1 >= 0 && x + 1 < width) o[x + 1] += here * q3 + next * q1;
        prev = here; here = next;
    }
#undef AT
    if (from < 0) from = 0;
    if (to > width) to = width;
    if (from < *lo) *lo = from;
    if (to > *hi) *hi = to;
}
static void gather(Light *L) {
    trim(&L->lv[LEVELS - 1]);
    for (int v = LEVELS - 2; v >= 1; v--) {
        Plane *p = &L->lv[v];
        for (int32_t r = 2; r < p->rows + 2; r++) weave(&L->lv[v + 1], r - 2 + p->base, p->c + (int64_t)r * p->stride, p->w, &p->lo[r], &p->hi[r]);
        trim(p);
    }
}

typedef struct { int l; float a, b; } Width;
FN Width width_of(float sigma) {                                                              /* the lattice whose cell it spans, and the next, by how far it lies between */
    Width w = { 0, 1.f, 0.f };
    float f = fmax_(sigma * 1.55f, 1.f);
    while ((f >= 2.f || !w.l) && w.l < LEVELS - 1) { f = fmax_(f * 0.5f, 1.f); w.l++; }              /* its finest is two observers wide: smoke is soft at that size, and is never sharper than the eye */
    if (w.l < LEVELS - 1) { w.b = f - 1.f; if (w.b < 0.04f) w.b = 0.f; if (w.b > 0.96f) w.b = 1.f; w.a = 1.f - w.b; }
    return w;
}
FN int reads(const Plane *p, float a, float b) { return b * p->inv + p->off >= 1.f && a * p->inv + p->off < (float)(p->rows + 3); }      /* whether the band reads any row between two heights */

/* whether a place on the glass lies on the cigarette, whose coal end is cut straight */
typedef struct { float x, y, sx, sy, sl, ra, rb; } Hide;
FN Hide hide_of(const Light *L) {
    const Spot *A = &L->foot, *B = &L->tip; const float sx = B->x - A->x, sy = B->y - A->y, f = L->stick.r * L->lens.F;
    return (Hide){ A->x, A->y, sx, sy, 1.f / fmax_(sx * sx + sy * sy, 1.f), f * A->iz, f * B->iz };
}
FN int hidden(const Hide *h, float X, float Y) {
    const float x = X - h->x, y = Y - h->y, on = (x * h->sx + y * h->sy) * h->sl, off = x * h->sy - y * h->sx, r = h->ra + (h->rb - h->ra) * on;
    return on > 0.f && on < 1.f && off * off * h->sl < r * r;
}
/* every cell of the skin and every haze that can be seen, once a frame, and the bands each is read on */
static void cells(Light *L, int32_t from, int32_t n) {
    const CavityLens *l = &L->lens; const Stick *k = &L->stick; const float focus = L->focus;
    const float mass = MASS * l->F * l->F / 65536.f, cell = l->F * (1.f / 64.f), sheet2 = SHEET / 64.f, least = L->sharp;
    float top[3]; for (int c = 0; c < 3; c++) top[c] = k->at[c] + k->axis[c] * (k->burn + fmax_(k->ash - 0.45f * k->r, 0.f));
    L->foot = spot(l, k->at); L->tip = spot(l, top);
    const Hide hide = hide_of(L);
    int32_t count = 0, *first = L->first;
    for (int32_t b = 0; b <= L->bands; b++) first[b] = 0;
    for (int32_t i = from; i < n; i++) {
        if (L->age[i] < 0.f || L->iz[i] <= 0.f) continue;
        const int breath = L->age[i] >= (float)SMOKE_BREATH;
        const float age = breath ? L->age[i] - (float)SMOKE_BREATH : L->age[i], iz = L->iz[i];
        const float m = mass * iz * iz * (breath ? 0.70f * smooth(0.f, 5.f, age) : smooth(0.f, 40.f, age));
        if (m <= 0.f) continue;
        /* what stands behind the paper is not seen */
        const float along = clamp01(((L->px[i] - hide.x) * hide.sx + (L->py[i] - hide.y) * hide.sy) * hide.sl), offx = L->px[i] - hide.x - along * hide.sx, offy = L->py[i] - hide.y - along * hide.sy, girth = hide.ra + (hide.rb - hide.ra) * along + 24.f;
        const int behind = offx * offx + offy * offy < girth * girth && iz < L->foot.iz + (L->tip.iz - L->foot.iz) * along;
        const float blur = APERTURE * l->F * fmax_(iz - focus, focus - iz), thick = fmax_(THICK * __builtin_sqrtf(age) * cell * iz, blur);
        float haze = 1.f, apart = 0.f;                                                        /* how far the breath about it lies apart */
        if (i + 34 < n && L->age[i + 13] >= 0.f && L->age[i + 21] >= 0.f && L->age[i + 34] >= 0.f && L->iz[i + 13] > 0.f && L->iz[i + 21] > 0.f && L->iz[i + 34] > 0.f) {
            const int32_t a = i + 13, b = i + 21, c = i + 34;
#define SPAN(p, q) ((L->qx[p] - L->qx[q]) * (L->qx[p] - L->qx[q]) + (L->qy[p] - L->qy[q]) * (L->qy[p] - L->qy[q]) + (L->qz[p] - L->qz[q]) * (L->qz[p] - L->qz[q]))
            const float far_ = __builtin_sqrtf(fmax_(fmax_(SPAN(a, i), SPAN(b, i)), fmax_(SPAN(c, a), SPAN(c, b))));
#undef SPAN
            if (breath) apart = far_;
            haze = breath && age < (float)(SMOKE_WAY + 20) ? smooth(3.f * sheet2, 5.f * sheet2, far_) : smooth(sheet2, sheet2 * 1.8f, far_);
            if (breath) { const float least_ = 0.90f - 0.62f * smooth((float)SMOKE_WAY - 8.f, (float)SMOKE_WAY + 40.f, age); if (haze < least_) haze = least_; }
            if (haze < 0.999f) {
                const float x0 = L->px[i], y0 = L->py[i], ux = L->px[a] - x0, uy = L->py[a] - y0, vx = L->px[b] - x0, vy = L->py[b] - y0, wx = L->px[c] - L->px[a] - vx, wy = L->py[c] - L->py[a] - vy;
                Cell *o = &L->cell[count++];
                o->i = i; o->m = m * (1.f - haze); o->behind = behind; o->haze = 0.f;
                o->e1 = __builtin_sqrtf(fmax_(ux * ux + uy * uy, (ux + wx) * (ux + wx) + (uy + wy) * (uy + wy))); o->e2 = __builtin_sqrtf(fmax_(vx * vx + vy * vy, (vx + wx) * (vx + wx) + (vy + wy) * (vy + wy)));
                const Width w = width_of(fmax_(fmax_(thick, 0.6f * least), fmax_(o->e1, o->e2) * (0.62f / 8.f)));
                o->l = w.l; o->a = w.a; o->b = w.b;
                const float lo = fmin_(fmin_(y0, L->py[a]), fmin_(L->py[b], L->py[c])), hi = fmax_(fmax_(y0, L->py[a]), fmax_(L->py[b], L->py[c])), reach = (float)(5 << (w.l + (w.b > 0.f)));
                if (hi + reach < 0.f || lo - reach >= (float)L->h) count--; else { o->ymin = lo - reach < 0.f ? 0 : (int32_t)(lo - reach) / BAND; o->ymax = hi + reach >= (float)L->h ? L->bands - 1 : (int32_t)(hi + reach) / BAND; }
            }
        }
        if (haze > 0.001f) {
            float hx = L->px[i], hy = L->py[i], wide = fmin_(fmax_(SPREAD * L->gap[i], 0.45f), 4.5f) * cell * iz;
            if (breath) {
                if (apart == 0.f && i >= from + 21 && L->age[i - 13] >= (float)SMOKE_BREATH && L->age[i - 21] >= (float)SMOKE_BREATH) { const float x = L->qx[i] - L->qx[i - 21], y = L->qy[i] - L->qy[i - 21], z = L->qz[i] - L->qz[i - 21]; apart = __builtin_sqrtf(x * x + y * y + z * z); }
                wide = fmax_(wide, 0.34f * fmin_(apart, 0.30f) * l->F * iz);                          /* it is one breath, however fast it leaves */
            }
            if (behind && hidden(&hide, hx, hy)) continue;
            if (breath && i + 17 < n && L->age[i + 17] >= (float)SMOKE_BREATH && L->iz[i + 17] > 0.f) {      /* i + 17 stands across the ring: the breath between them */
                const float qx = L->px[i + 17] - hx, qy = L->py[i + 17] - hy, d2 = qx * qx + qy * qy, most = 0.26f * l->F * iz;
                if (d2 < most * most) { const uint32_t h = (uint32_t)i * UINT32_C(2654435761); const float at = 0.5f + (h & 1u << 14 ? 0.46f : -0.46f) * __builtin_sqrtf((float)(h >> 16 & 1023u) * (1.f / 1023.f)); hx += at * qx; hy += at * qy; wide = fmax_(wide, (0.150f - 0.07f * smooth((float)SMOKE_WAY - 8.f, (float)SMOKE_WAY + 40.f, age)) * (0.36f + 0.90f * (float)(h >> 4 & 255u) * (1.f / 255.f)) * __builtin_sqrtf(d2)); }
            }
            const Width w = width_of(fmax_(2.2f * thick, wide)); const float reach = (float)(5 << (w.l + (w.b > 0.f)));
            if (hy + reach < 0.f || hy - reach >= (float)L->h) continue;
            Cell *o = &L->cell[count++];
            *o = (Cell){ .i = i, .l = w.l, .ymin = hy - reach < 0.f ? 0 : (int32_t)(hy - reach) / BAND, .ymax = hy + reach >= (float)L->h ? L->bands - 1 : (int32_t)(hy + reach) / BAND, .m = m * haze, .haze = 1.f, .a = w.a, .b = w.b, .hx = hx, .hy = hy };
        }
    }
    /* dealt to the bands, in their order */
    L->cells = count;
    for (int32_t c = 0; c < count; c++) for (int32_t b = L->cell[c].ymin; b <= L->cell[c].ymax; b++) first[b + 1]++;
    for (int32_t b = 0; b < L->bands; b++) first[b + 1] += first[b];
    if (first[L->bands] > 4 * SMOKE_N) { for (int32_t b = 0; b <= L->bands; b++) first[b] = 0; return; }
    for (int32_t c = 0; c < count; c++) for (int32_t b = L->cell[c].ymin; b <= L->cell[c].ymax; b++) L->in[first[b]++] = c;
    for (int32_t b = L->bands; b > 0; b--) first[b] = first[b - 1];
    first[0] = 0;
}
/* a triangle of the skin with so much smoke on it, spread evenly. how much of a node lies inside a side goes from none to all
 * of it over the width of the node, so of two cells that share a side the one has what the other has not. one that stands
 * edge on is a line, as thick at each place as the triangle is wide there. */
static void fill(Plane *p, float ax, float ay, float bx, float by, float cx, float cy, f4 mass) {
    const float in = p->inv, r = (float)RIM; ax = ax * in + r; bx = bx * in + r; cx = cx * in + r; ay = ay * in + p->off; by = by * in + p->off; cy = cy * in + p->off;
    const float top = fmin_(fmin_(ay, by), cy), low = fmax_(fmax_(ay, by), cy), last = (float)(p->rows + 3);
    if (low < 0.5f || top > last) return;
    float area = (bx - ax) * (cy - ay) - (cx - ax) * (by - ay);
    const float ab = (bx - ax) * (bx - ax) + (by - ay) * (by - ay), bc = (cx - bx) * (cx - bx) + (cy - by) * (cy - by), ca = (ax - cx) * (ax - cx) + (ay - cy) * (ay - cy), most = fmax_(fmax_(ab, bc), ca);
    if (area * area < 1.4f * most) {
        /* the longest side from P to Q, and the third corner over it */
        float P[2] = { ax, ay }, Q[2] = { bx, by }, R[2] = { cx, cy };
        if (most == bc) { P[0] = bx; P[1] = by; Q[0] = cx; Q[1] = cy; R[0] = ax; R[1] = ay; } else if (most == ca) { P[0] = cx; P[1] = cy; Q[0] = ax; Q[1] = ay; R[0] = bx; R[1] = by; }
        const float dx = Q[0] - P[0], dy = Q[1] - P[1], at = fmin_(fmax_(((R[0] - P[0]) * dx + (R[1] - P[1]) * dy) / fmax_(most, 1e-6f), 0.02f), 0.98f), hx = 0.5f * (R[0] - P[0] - at * dx), hy = 0.5f * (R[1] - P[1] - at * dy);
        int32_t n = (int32_t)(__builtin_sqrtf(most) * 0.87f) + 1;
        if (n > 64) n = 64;
        const float f = 1.f / (float)n; const f4 g = mass * f4_set(2.f * f);
        for (int32_t k = 0; k < n; k++) { const float t = ((float)k + 0.5f) * f, w = t < at ? t / at : (1.f - t) / (1.f - at); lay_at(p, P[0] + t * dx + w * hx, P[1] + t * dy + w * hy, g * f4_set(n == 1 ? 0.5f : w)); }
        return;
    }
    if (area < 0.f) { float t = bx; bx = cx; cx = t; t = by; by = cy; cy = t; area = -area; }
    const f4 g = mass * f4_set(2.f * p->area / area), one = f4_set(1.f), zero = f4_set(0.f), none = f4_set(1e9f); const i4 sign = i4_set(INT32_MIN);
    /* the part of a node inside each side: it grows by u along a row and by v from row to row */
    f4 u = { ay - by, by - cy, cy - ay, 0.f }, v = { bx - ax, cx - bx, ax - cx, 1.f };
    const f4 wide = one / ((f4)((i4)u & ~sign) + (f4)((i4)v & ~sign)); u *= wide; v *= wide;
    const f4 over = f4_set(-1.f) / (f4)((i4)f4_max((f4)((i4)u & ~sign), f4_set(1e-12f)) | ((i4)u & sign)), steps = { 0.f, 1.f, 2.f, 3.f }; const i4 rises = ~((i4)u >> 31);
    const f4 u0 = f4_set(u[0]), u1 = f4_set(u[1]), u2 = f4_set(u[2]), four = f4_set(4.f);
    int32_t j = top < 0.f ? 0 : (int32_t)top; const int32_t end = low >= last ? p->rows + 4 : (int32_t)low + 1; const float right = (float)(p->w - 1);
    f4 c = f4_set(0.5f) - u * (f4){ ax - 0.5f, bx - 0.5f, cx - 0.5f, 0.f } - v * (f4){ ay - 0.5f, by - 0.5f, cy - 0.5f, 0.f } + v * f4_set((float)j); c[3] = 1.f;
    v[3] = 0.f;
    for (f4 *row = p->c + (int64_t)j * p->stride; j < end; j++, row += p->stride, c += v) {
        const f4 x = c * over; const float lo = f4_most(f4_pick(rises, x, -none)), hi = f4_least(f4_pick(rises, none, x));      /* from where to where any of a node is inside */
        if (!(lo < hi && lo < right && hi > 1.f)) continue;
        const int32_t a = lo > 1.f ? (int32_t)lo : 1, b = hi < right - 1.f ? (int32_t)hi + 1 : p->w - 1;
        const f4 at = f4_set((float)a) + steps; f4 c0 = f4_set(c[0]) + u0 * at, c1 = f4_set(c[1]) + u1 * at, c2 = f4_set(c[2]) + u2 * at;
        for (int32_t i = a; i < b; i += 4, c0 += u0 * four, c1 += u1 * four, c2 += u2 * four) {
            const f4 in_ = f4_max(f4_min(f4_min(c0, c1), f4_min(c2, one)), zero); f4 *q = row + i;
            q[0] += g * __builtin_shufflevector(in_, in_, 0, 0, 0, 0); q[1] += g * __builtin_shufflevector(in_, in_, 1, 1, 1, 1); q[2] += g * __builtin_shufflevector(in_, in_, 2, 2, 2, 2); q[3] += g * __builtin_shufflevector(in_, in_, 3, 3, 3, 3);
        }
        if (a < p->lo[j]) p->lo[j] = a;
        if (b > p->hi[j]) p->hi[j] = b;
    }
}
/* parcels leave the coal and the lips in golden steps about a ring, so on its skin parcel i has i + 13 and i + 21 for
 * neighbours and the four i, i + 13, i + 21, i + 34 bound one cell of it. the cells tile the skin and keep tiling it
 * wherever the wind takes it, so the smoke is drawn as what it is, a sheet of constant mass: thin where it is stretched,
 * bright where it folds. a cell drawn out past a few cells of the chamber is no longer a sheet to the eye and is haze. */
static void smoke(Light *L, int32_t band) {
    const Hide hide = hide_of(L); const float least = L->sharp;
    for (int32_t e = L->first[band]; e < L->first[band + 1]; e++) {
        const Cell *o = &L->cell[L->in[e]]; const int32_t i = o->i;
        if (o->haze > 0.f) {
            const f4 g = L->lit[i] * f4_set(o->m);
            if (o->a > 0.f) lay(&L->lv[o->l], o->hx, o->hy, g * f4_set(o->a));
            if (o->b > 0.f) lay(&L->lv[o->l + 1], o->hx, o->hy, g * f4_set(o->b));
            continue;
        }
        const int32_t a = i + 13, b = i + 21, c = i + 34;
        const float x0 = L->px[i], y0 = L->py[i], ux = L->px[a] - x0, uy = L->py[a] - y0, vx = L->px[b] - x0, vy = L->py[b] - y0, wx = L->px[c] - L->px[a] - vx, wy = L->py[c] - L->py[a] - vy;
        const f4 lit = (L->lit[i] + L->lit[a] + L->lit[b] + L->lit[c]) * f4_set(0.25f * o->m);
        for (int pass = 0; pass < 2; pass++) {
            const float part = pass ? o->b : o->a;
            if (part <= 0.f) continue;
            Plane *p = &L->lv[o->l + pass];
            if (!o->behind) {                                                                 /* two triangles, half of it each */
                const f4 g = lit * f4_set(0.5f * part);
                fill(p, x0, y0, x0 + ux, y0 + uy, L->px[c], L->py[c], g); fill(p, x0, y0, L->px[c], L->py[c], x0 + vx, y0 + vy, g);
                continue;
            }
            const float inv = 1.f / (1.45f * fmax_(least, 1.f / p->inv));
            int32_t k1 = (int32_t)(o->e1 * inv) + 1, k2 = (int32_t)(o->e2 * inv) + 1;
            if (k1 > 32) k1 = 32;
            if (k2 > 32) k2 = 32;
            const float f1 = 1.f / (float)k1, f2 = 1.f / (float)k2;
            const f4 g = lit * f4_set(part * f1 * f2);
            for (int32_t q = 0; q < k2; q++) {
                const float v = ((float)q + 0.5f) * f2, ax = x0 + v * vx, ay = y0 + v * vy, tx = ux + v * wx, ty = uy + v * wy;
                if (!reads(p, fmin_(ay, ay + ty), fmax_(ay, ay + ty))) continue;
                for (int32_t r = 0; r < k1; r++) { const float u = ((float)r + 0.5f) * f1, X = ax + u * tx, Y = ay + u * ty; if (!o->behind || !hidden(&hide, X, Y)) lay(p, X, Y, g); }
            }
        }
    }
}
/* the smoke in the black gloss: a third of the parcels, three times each, on one coarse lattice */
static void smoke_below(Light *L, int32_t from, int32_t n) {
    const CavityLens *l = &L->lens;
    const float mass = 3.f * MASS * l->F * l->F / 65536.f, at = l->cy + l->F * 0.02f;
    for (int32_t i = from + 2 - (from + 2) % 3; i < n; i += 3) {
        if (L->age[i] < 0.f || L->iz[i] <= 0.f) continue;
        const float p[3] = { L->qx[i], L->qy[i], -L->qz[i] };
        const Spot q = spot(l, p);
        if (q.iz <= 0.f || q.y < at) continue;
        lay(&L->mir, q.x, q.y, L->lit[i] * f4_set(mass * q.iz * q.iz * smooth(1.f, 46.f, L->age[i])));
    }
}

uint32_t smoke_touching(const void *mem, const SmokeSight *s) {
    const Light *L = (const Light *)mem; int32_t row = (int32_t)(s->length * (65536.f / SMOKE_TIP * ROLL_B)); uint32_t n = 0;
    row = row < 0 ? 0 : row > ROLL_B ? ROLL_B : row;
    for (int32_t b = 0; b < ASH_BODIES; b++) n += s->ash_[b].age >= 0.f ? 3u : 0u;
    return n + L->roll->touch[row] + 3u * 4u * STONE * STONE;                                /* four times over the seeds come again on the table, and where three crystals meet at every corner each has six neighbours on the mean */
}

/* ── the frame ─────────────────────────────────────────────────────────────────────────────────── */

/* the coal's own light in the lens. it is smooth, so the room's nodes carry it. a node is shown in quarters of a step of the
 * screen, and has turned when that quarter is another one: only then are the observers about it asked. so most of a room that
 * is slowly lit rests, and each part of it goes at its own rate. */
enum { FOUR = 4 };                                                                            /* nodes that turn together */
static void light_make(Light *L) {
    for (int32_t q = 0; q <= 4 * 255; q++) { float a = 0.f, b = 64.f; for (int k = 0; k < 40; k++) { const float m = 0.5f * (a + b); if (code_of(f4_set(m))[0] < 0.25f * (float)q) a = m; else b = m; } L->light_of[q] = q ? 0.5f * (a + b) : 0.f; }
}
static void glow_row(Light *L, int32_t j) {
    const int32_t rw = L->rw, first = !L->room_at[j], anew = L->room_at[j] != L->room_n, *box = L->lit_box; int32_t *was = L->lit_was[j]; uint64_t *turned = L->turned[j];
    if (!anew && L->glow_at[j] == L->frame_n) return;
    if (anew) { if (first || L->lens_at[j] != L->lens_n) L->lens_at[j] = room_row(L, &L->stood, j) ? 0 : L->lens_n; L->room_at[j] = L->room_n; }        /* what is over the table waits for the lens alone */
    L->glow_at[j] = L->frame_n;
    const f4 *room = L->room + (int64_t)j * rw; f4 *warm = L->warm + (int64_t)j * rw; int16_t *shown = L->shown + (int64_t)j * rw * 4;
    for (int k = 0; k < TURNS; k++) turned[k] = first ? ~UINT64_C(0) : 0u;
    const int lit = j >= box[1] && j < box[3] && box[0] < box[2]; const int32_t b0 = lit ? box[0] : rw, b1 = lit ? box[2] : 0;
    int32_t a = b0, b = b1;
    if (anew) { a = 0; b = rw; } else if (was[0] < was[1]) { if (was[0] < a) a = was[0]; if (was[1] > b) b = was[1]; }
    was[0] = lit ? b0 : 0; was[1] = lit ? b1 : 0;
    const float g0 = 1.f / fmax_(L->R * L->R * 0.55f, 0.5f), far2 = 1.f / (L->reach * L->reach), N = (float)L->step, dy = N * (float)j - L->coal.y, bare = L->bare, fire = L->stick.fire;
    for (int32_t i = a; i < b; i++) {
        f4 v = room[i];
        if (i >= b0 && i < b1) {
            const float dx = N * (float)i - L->coal.x, d2 = dx * dx + dy * dy, edge = fmax_(1.f - d2 * far2, 0.f), q = 1.f / (1.f + d2 * g0), g = (q * q * 0.17f * bare + 0.012f / (1.f + d2 * g0 * 0.05f)) * edge * edge * fire;
            v += (f4){ FIRE[0] * g, FIRE[1] * g, FIRE[2] * 1.2f * g, 0.f };
        }
        const i4 q = i4_from(f4_min(code_of(v), f4_set(255.f)) * f4_set(4.f) + f4_set(0.5f));
        const int16_t is[4] = { (int16_t)(q[0] * 32), (int16_t)(q[1] * 32), (int16_t)(q[2] * 32), 0 }; uint64_t new_, old; __builtin_memcpy(&new_, is, 8); __builtin_memcpy(&old, shown + 4 * i, 8);
        if (new_ == old && !anew) continue;
        warm[i] = (f4){ L->light_of[q[0]], L->light_of[q[1]], L->light_of[q[2]], v[3] };
        if (new_ == old) continue;
        __builtin_memcpy(shown + 4 * i, is, 8); turned[i / FOUR >> 6] |= UINT64_C(1) << (i / FOUR & 63);
        if (i && i % FOUR == 0) turned[(i / FOUR - 1) >> 6] |= UINT64_C(1) << ((i / FOUR - 1) & 63);
    }
}

FN int same_lens(const CavityLens *a, const CavityLens *b) {
    const float *p = &a->F, *q = &b->F;
    for (size_t i = 0; i < sizeof(CavityLens) / 4u; i++) if (p[i] != q[i]) return 0;
    return 1;
}

#if defined(SMOKE_TIMES)
double smoke_times[8]; double smoke_clock(void);
#define TIME(k) do { const double n_ = smoke_clock(); smoke_times[k] += n_ - t_; t_ = n_; } while (0)
#define TIME_FROM double t_ = smoke_clock()
#else
#define TIME(k) (void)0
#define TIME_FROM (void)0
#endif
void smoke_light_open(void *mem, const SmokeSight *a, const SmokeSight *b, float between, const CavityLens *lens) {
    Light *L = (Light *)mem;
    const int turns = !L->seen || !same_lens(&L->lens, lens), fresh = turns || L->still != b->still;
    TIME_FROM;
    L->lens = *lens; L->seen = 1; L->still = b->still; L->frame_n++;
    const CavityLens *l = &L->lens; Stick *k = &L->stick;
    k->r = (float)SMOKE_RADIUS / SMOKE_WX; k->burn = b->length; k->ash = b->ash; k->fire = b->fire;
    for (int c = 0; c < 3; c++) { k->at[c] = b->foot[c]; k->axis[c] = b->axis[c]; k->tip[c] = b->tip[c]; }
    if (turns) L->lens_n++;
    if (fresh) { Stick *o = &L->stood; *o = *k; for (int c = 0; c < 3; c++) o->tip[c] = b->room.tip[c]; o->burn = b->room.length; o->ash = b->room.ash; o->fire = b->room.fire; L->room_n++; }
    changed(L, b, fresh);
    TIME(1);
    const int32_t from = a->from < b->from ? a->from : b->from, n = a->n > b->n ? a->n : b->n;
    L->coal = spot(l, b->tip);
    L->focus = 1.f / l->dist + (L->coal.iz - 1.f / l->dist) * b->pull;                        /* a pull draws the focus to the coal */
    L->sharp = fmax_((float)L->w * (1.f / 1600.f), 1.f);
    L->smoky = n > from;
    wipe(&L->mir);
    if (n > from) { if (turns || L->lamps_at != b->seen) { lamps(L, b); L->lamps_at = b->seen; } TIME(3); parcels(L, a, b, between, from, n); TIME(4); cells(L, from, n); if (l->ahead[2] < 0.2f) smoke_below(L, from, n); TIME(5); }
    L->R = k->r * l->F * L->coal.iz; L->reach = L->R * (9.f + 5.f * b->fire); L->bare = clamp01(0.75f - 0.9f * dot(b->axis, l->ahead));       /* as much of it as faces the lens */
    const Spot *c = &L->coal; const float r = L->reach;
    const float o = 1.f / (float)L->step; const int32_t box[4] = { (int32_t)fmax_((c->x - r) * o, 0.f), (int32_t)fmax_((c->y - r) * o, 0.f), (int32_t)fmax_(fmin_((c->x + r) * o + 2.f, (float)L->rw), 0.f), (int32_t)fmax_(fmin_((c->y + r) * o + 2.f, (float)L->rh), 0.f) };
    for (int e = 0; e < 4; e++) L->lit_box[e] = box[e];
}
/* a row of the band at every second observer: the room there, what the gloss holds, and the smoke before it. what is solid is
 * not in it: that is asked of every observer. */
static void soft_row(Light *L, int32_t k, int32_t at, const f4 *gloss, int32_t gtop, const int32_t *all) {
    if (k >= 0 && L->stone_at[k] != L->lens_n) stone_row(L, k);
    const f4 one = f4_set(1.f), kd = f4_set(-1.4426950f), tiny = f4_set(1e-4f);
    const Plane *p = &L->lv[1], *mi = &L->mir; const int32_t r = k + RIM - p->base + 2, most = L->w / 2 + 1, Y = 2 * k + 1, *gb = L->gloss_box, N = L->step;
    const int air = L->smoky && r >= 0 && r < p->rows + 4 && p->from[r] < p->to[r];
    int32_t a = most, b = 0;
    if (air) { a = p->from[r] - RIM; b = p->to[r] - RIM; }
    const int32_t mr = ((Y < 0 ? 0 : Y) >> MIRROR) + RIM + 2; const int mirrored = Y >= 0 && mr < mi->h + 2 && mi->lo[mr] < mi->hi[mr];
    if (mirrored) { const int32_t x0 = (mi->lo[mr] - RIM - 1) << (MIRROR - 1), x1 = (mi->hi[mr] - RIM + 1) << (MIRROR - 1); if (x0 < a) a = x0; if (x1 > b) b = x1; }
    if (a < 0) a = 0;
    if (b > most) b = most;
    if (a >= b) a = b = 0; else { a &= ~3; b = (b + 3) & ~3; if (b > most) b = most; }        /* four are asked together */
    L->air0[at] = a; L->air1[at] = b;
    const int glossy = gloss && k >= gb[1] && k < gb[3];
    if (glossy) { if (a >= b) { a = gb[0]; b = gb[2]; } else { if (gb[0] < a) a = gb[0]; if (gb[2] > b) b = gb[2]; } }
    if (all[0] < all[2]) { const int32_t x0 = all[0] / 2 - 1, x1 = all[2] / 2 + 2; if (a >= b) { a = x0; b = x1; } else { if (x0 < a) a = x0; if (x1 > b) b = x1; } }
    a = a < 0 ? 0 : a & ~3; b = b > most ? most : b;
    L->from_[at] = a; L->to_[at] = b;
    if (a >= b) return;
    const int64_t w2 = L->w / 2 + 16; int16_t *o = L->soft + (int64_t)at * w2 * 4; f4 *veil = L->veil + (int64_t)at * w2, *row = L->row_;
    const int32_t y = Y < 0 ? 0 : Y > L->h ? L->h : Y, j0 = y >> L->log; const f4 down = f4_set((float)(y & (N - 1)) / (float)N), n = f4_set(1.f / (float)N);
    const f4 *u = L->warm + (int64_t)j0 * L->rw, *v = u + L->rw;
    for (int32_t i = a; i < b;) {                                                             /* the room at the middle of every two observers */
        const int32_t q = 2 * i >> L->log; const f4 A = u[q] + (v[q] - u[q]) * down, B = u[q + 1] + (v[q + 1] - u[q + 1]) * down, d = (B - A) * n;
        f4 c = A + d * f4_set((float)(2 * i + 1 - (q << L->log)));
        for (const int32_t e = ((q + 1) << L->log) / 2; i < e; i++, c += d + d) row[i] = c;
    }
    if (k >= 0 && L->stony[k]) {                                                              /* over the stone, what is shown there with its crystals in it, as light again */
        const int16_t *p0 = L->shown + (int64_t)j0 * L->rw * 4, *p1 = p0 + (int64_t)L->rw * 4, *s = L->stone + (int64_t)k * (L->w / 2 + 16) * 4; const int16_t dn = (int16_t)(2 * (y & (N - 1)));
        for (int32_t i = a; i < b; i++) {
            const int32_t q = (2 * i + 1) >> L->log; const int16_t f = (int16_t)((2 * i + 1) & (N - 1)); h8 A, B, S = { 0 }; __builtin_memcpy(&A, p0 + 4 * q, 16); __builtin_memcpy(&B, p1 + 4 * q, 16); __builtin_memcpy(&S, s + 4 * i, 8);
            A += ((B - A) >> (L->log + 1)) * dn; A += ((__builtin_shufflevector(A, A, 4, 5, 6, 7, 4, 5, 6, 7) - A) >> L->log) * f;
            const h8 z = polish(A, S); f4 *o = row + i;
            for (int c = 0; c < 3; c++) (*o)[c] = L->light_of[z[c] < 0 ? 0 : z[c] > 255 * 128 ? 4 * 255 : z[c] >> 5];
        }
    }
    if (glossy) { const f4 *g = gloss + (int64_t)(k - gtop) * (L->w / 2 + 2); for (int32_t i = gb[0]; i < gb[2] && i < b; i++) row[i] += g[i] * (f4){ 1.f, 1.f, 1.f, 0.f } * f4_set(row[i][3]); }
    if (mirrored) {
        const float fy = (float)Y / (float)(1 << MIRROR) + (float)RIM - 0.5f; const int32_t j = (int32_t)fy; const f4 t = f4_set(fy - (float)j);
        const f4 *g = mi->c + (int64_t)(j + 2) * mi->stride, *h = mi->c + (int64_t)((j + 1 < mi->h ? j + 1 : j) + 2) * mi->stride;
        for (int32_t i = L->air0[at]; i < L->air1[at]; i++) {
            const float w = row[i][3];
            if (w <= 0.f) continue;
            const float fx = (float)(2 * i + 1) / (float)(1 << MIRROR) + (float)RIM - 0.5f; const int32_t x = (int32_t)fx; const f4 f = f4_set(fx - (float)x);
            const f4 A = g[x] + (g[x + 1] - g[x]) * f, B = h[x] + (h[x + 1] - h[x]) * f, D = A + (B - A) * t;
            row[i] += (f4){ D[1], D[2], D[3], 0.f } * f4_set(w / (1.f + D[0]));
        }
    }
    const f4 *acc = air ? p->c + (int64_t)r * p->stride + RIM : (const f4 *)0;
    const int32_t s0 = air && p->from[r] - RIM > L->air0[at] ? p->from[r] - RIM : L->air0[at], s1 = !air ? 0 : p->to[r] - RIM < L->air1[at] ? p->to[r] - RIM : L->air1[at]; const f4 faint = f4_set(FAINT);      /* smoke that stands beside the glass is not on it */
    for (int32_t i = a; i < b; i += 4) {
        const f4 A = row[i], B = row[i + 1], C = row[i + 2], D = row[i + 3];
        const f4 t0 = __builtin_shufflevector(A, B, 0, 4, 1, 5), t1 = __builtin_shufflevector(C, D, 0, 4, 1, 5), t2 = __builtin_shufflevector(A, B, 2, 6, 3, 7), t3 = __builtin_shufflevector(C, D, 2, 6, 3, 7);
        f4 c[3] = { __builtin_shufflevector(t0, t1, 0, 1, 4, 5), __builtin_shufflevector(t0, t1, 2, 3, 6, 7), __builtin_shufflevector(t2, t3, 0, 1, 4, 5) };
        if (i + 4 > s0 && i < s1) {
            const f4 a0 = acc[i], a1 = acc[i + 1], a2 = acc[i + 2], a3 = acc[i + 3];
            const f4 g0 = __builtin_shufflevector(a0, a1, 0, 4, 1, 5), g1 = __builtin_shufflevector(a2, a3, 0, 4, 1, 5), g2 = __builtin_shufflevector(a0, a1, 2, 6, 3, 7), g3 = __builtin_shufflevector(a2, a3, 2, 6, 3, 7);
            const f4 m = __builtin_shufflevector(g0, g1, 0, 1, 4, 5), T = f4_exp2n(f4_max(m - faint, f4_set(0.f)) * kd), in = (one - T) / (m + tiny), S0 = __builtin_shufflevector(g0, g1, 2, 3, 6, 7) * in, S1 = __builtin_shufflevector(g2, g3, 0, 1, 4, 5) * in, S2 = __builtin_shufflevector(g2, g3, 2, 3, 6, 7) * in;
            c[0] = c[0] * T + S0; c[1] = c[1] * T + S1; c[2] = c[2] * T + S2;
            const f4 q0 = __builtin_shufflevector(T, S0, 0, 4, 1, 5), q1 = __builtin_shufflevector(S1, S2, 0, 4, 1, 5), q2 = __builtin_shufflevector(T, S0, 2, 6, 3, 7), q3 = __builtin_shufflevector(S1, S2, 2, 6, 3, 7);
            veil[i] = __builtin_shufflevector(q0, q1, 0, 1, 4, 5); veil[i + 1] = __builtin_shufflevector(q0, q1, 2, 3, 6, 7); veil[i + 2] = __builtin_shufflevector(q2, q3, 0, 1, 4, 5); veil[i + 3] = __builtin_shufflevector(q2, q3, 2, 3, 6, 7);
        } else for (int e = 0; e < 4; e++) veil[i + e] = (f4){ 1.f, 0.f, 0.f, 0.f };
        i4 z[3]; for (int e = 0; e < 3; e++) z[e] = i4_from(f4_min(code_of(c[e]), f4_set(255.f)) * f4_set(128.f));
        const h8 zr = __builtin_shufflevector((h8)z[0], (h8)z[1], 0, 8, 2, 10, 4, 12, 6, 14), zb = __builtin_shufflevector((h8)z[2], (h8)z[2], 0, 0, 2, 2, 4, 4, 6, 6);
        const h8 lo_ = __builtin_shufflevector(zr, zb, 0, 1, 8, 8, 2, 3, 10, 10), hi_ = __builtin_shufflevector(zr, zb, 4, 5, 12, 12, 6, 7, 14, 14);
        __builtin_memcpy(o + 4 * i, &lo_, 16); __builtin_memcpy(o + 4 * i + 8, &hi_, 16);
    }
}
#define LOW_BYTES(a, b) __builtin_shufflevector((b16)(a), (b16)(b), 0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 28, 30)
/* a band of the glass, by any lane. `whole` when the last one to draw it was another, or nobody. returns observers changed */
uint32_t smoke_light_band(void *mem, int32_t band, int whole) {
    Light *L = (Light *)mem; Kept *h = &L->band[band];
    const int32_t y0 = band * BAND, y1 = y0 + BAND < L->h ? y0 + BAND : L->h, N = L->step;
    const int fresh = whole || h->lens != L->lens_n, over = h->seen != L->room_n;
    h->lens = L->lens_n;
    TIME_FROM;
    for (int32_t j = y0 ? (y0 - 1) >> L->log : 0; j <= ((y1 + 1) >> L->log) + 1; j++) glow_row(L, j);       /* and for the row on either side that it is woven with */
    TIME(0);
    below(L, band, y0, y1);
    int32_t asked[2], bw[2];
    body(L, band, y0, asked);
    const int32_t *all = L->whole[band], *gb = L->gloss_box, gtop = (y0 >> 1) - 1;
    bw[0] = all[0]; bw[1] = all[2];
    if (h->cols[0] < h->cols[1]) { if (bw[0] >= bw[1] || h->cols[0] < bw[0]) bw[0] = h->cols[0]; if (h->cols[1] > bw[1]) bw[1] = h->cols[1]; if (all[0] != h->cols[0] || all[2] != h->cols[1]) { asked[0] = y0; asked[1] = y1; } }
    h->cols[0] = all[0]; h->cols[1] = all[2]; h->seen = L->room_n;
    int32_t shine[2] = { L->w, 0 };                                                          /* and where the gloss shows it, now or before */
    if (over) {
        const int32_t s0 = 2 * gb[0], s1 = 2 * gb[1] < y1 && 2 * gb[3] > y0 ? 2 * gb[2] : 0;
        if (s0 < s1) { shine[0] = s0; shine[1] = s1; }
        if (h->shine[0] < h->shine[1]) { if (h->shine[0] < shine[0]) shine[0] = h->shine[0]; if (h->shine[1] > shine[1]) shine[1] = h->shine[1]; }
        h->shine[0] = s0 < s1 ? s0 : 0; h->shine[1] = s0 < s1 ? s1 : 0;
        shine[0] -= shine[0] ? 2 : 0; if (shine[1]) shine[1] = shine[1] + 2 < L->w ? shine[1] + 2 : L->w;
    }
    const f4 *solid = h->slot >= 0 && all[0] < all[2] ? body_at(L, h->slot) : (const f4 *)0, *gloss = h->slot >= 0 && gb[0] < gb[2] ? gloss_of(L, h->slot) : (const f4 *)0;
    TIME(1);
    band_rows(L, y0, y1);
    if (L->smoky) smoke(L, band);
    TIME(5);
    gather(L);
    TIME(6);
    const int32_t k0 = (y0 >> 1) - 1; const int64_t w2 = L->w / 2 + 16;
    for (int32_t k = k0; k <= ((y1 - 1) >> 1) + 1; k++) soft_row(L, k, k - k0, gloss, gtop, all);
    uint32_t moved = 0, *line = L->line + 16; int32_t run[TURNS * 32 + 2][2], runs = 0;
    for (int32_t y = y0; y < y1; y++) {
        const int32_t ka = (y >> 1) - k0, kb = ka + (y & 1 ? 1 : -1);
        /* the columns both rows hold at every second observer. where one of them does not, only the room is seen */
        int32_t na = L->from_[ka], nb = L->to_[ka];
        if (L->from_[kb] < L->to_[kb] && na < nb) { if (L->from_[kb] > na) na = L->from_[kb]; if (L->to_[kb] < nb) nb = L->to_[kb]; } else nb = na;
        const int ends = nb < L->w / 2 + 1;                                                  /* an observer is woven with the node beyond it, and the last one has none but at the edge */
        int32_t xa = 2 * na + (na ? 2 : 0), xb = 2 * nb - (ends ? 2 : 0);
        xa = (xa + 3) & ~3; if (ends) xb &= ~3;
        if (na >= nb || xa >= xb) xa = xb = 1 << 16;                                          /* beyond every glass */
        /* the columns this frame may have changed: where smoke is and where it was, what is solid and was asked again, and the coal's light */
        int32_t sa = L->w, sb = 0;
        for (int e = 0; e < 2; e++) { const int32_t q = e ? kb : ka; if (L->air0[q] < L->air1[q]) { if (2 * L->air0[q] - 1 < sa) sa = 2 * L->air0[q] - 1; if (2 * L->air1[q] + 1 > sb) sb = 2 * L->air1[q] + 1; } }
        if (sa < 0) sa = 0;
        if (sb > L->w) sb = L->w;
        const int32_t ta = sa, tb = sb;
        if (y >= asked[0] && y < asked[1] && bw[0] < bw[1]) { if (bw[0] < sa) sa = bw[0]; if (bw[1] > sb) sb = bw[1]; }
        if (shine[0] < shine[1]) { if (shine[0] < sa) sa = shine[0]; if (shine[1] > sb) sb = shine[1]; }
        if (!fresh && L->was_lo[y] < L->was_hi[y]) { if (L->was_lo[y] < sa) sa = L->was_lo[y]; if (L->was_hi[y] > sb) sb = L->was_hi[y]; }
        L->was_lo[y] = ta; L->was_hi[y] = tb;
        if (!fresh) for (int e = 0; e < 2; e++) {                                             /* and those that go from the one weave to the other */
            const int32_t z = e ? xb : xa, was = e ? L->soft_hi[y] : L->soft_lo[y];
            if (z != was) { if ((z < was ? z : was) < sa) sa = z < was ? z : was; if ((z > was ? z : was) > sb) sb = z > was ? z : was; }
        }
        if (sb > L->w) sb = L->w;
        L->soft_lo[y] = xa; L->soft_hi[y] = xb;
        /* and where a node of the room has turned: on the row of nodes over it or the one under it, and at the first and the last of
         * the rows between those also on the one beyond, which smoke is woven with */
        const int32_t at = y & (N - 1);
        if (fresh) { run[0][0] = 0; run[0][1] = L->w; runs = 1; }
        else if (y == y0 || at < 2 || at == N - 1) {
            const int32_t j = y >> L->log, over_ = !at && j ? j - 1 : at == N - 1 && j + 2 < L->rh ? j + 2 : j, most = (L->w + FOUR * N - 1) / (FOUR * N);
            const uint64_t *t = L->turned[j], *t1 = L->turned[j + 1], *t2 = L->turned[over_];
            runs = 0;
            for (int32_t k = 0, open_ = 0; k <= most; k++) {
                const int on = k < most && (t[k >> 6] | t1[k >> 6] | t2[k >> 6]) >> (k & 63) & 1u;
                if (on && !open_) { run[runs][0] = k ? k * FOUR * N - 4 : 0; open_ = 1; } else if (!on && open_) { run[runs][1] = k * FOUR * N + 4 < L->w ? k * FOUR * N + 4 : L->w; runs++; open_ = 0; }
            }
        }
        int32_t part[TURNS * 32 + 2][2], parts = 0;
        for (int32_t k = 0; k < runs; k++) {
            if (sa < sb && run[k][1] >= sa && run[k][0] <= sb) { if (run[k][0] < sa) sa = run[k][0]; if (run[k][1] > sb) sb = run[k][1]; }
            else { part[parts][0] = run[k][0]; part[parts++][1] = run[k][1]; }
        }
        if (sa < sb) { part[parts][0] = sa; part[parts++][1] = sb; }
        if (!parts) continue;
        const int16_t *still = L->still_grain[y & 63], *stone = L->stony[y >> 1] ? L->stone + (int64_t)(y >> 1) * w2 * 4 : (const int16_t *)0;
        /* where only the room is seen its nodes are woven as they are shown */
        const int32_t j0 = y >> L->log; const f4 down = f4_set(((float)(y & (N - 1)) + 0.5f) / (float)N);
        const int16_t *p = L->shown + (int64_t)j0 * L->rw * 4, *q = p + (int64_t)L->rw * 4; const int16_t d0 = (int16_t)(2 * (y & (N - 1)) + 1); const h8 way = { d0, d0, d0, d0, d0, d0, d0, d0 };
        for (int32_t n = 0; n < parts; n++) {
        sa = part[n][0]; sb = part[n][1];
        for (int side = 0; side < 2; side++) {
            const int32_t x0 = side ? (xb > sa ? xb : sa) & -N : sa & -N, x1 = side ? sb : xa < sb ? xa : sb;
            if (x0 >= x1) continue;
            const int32_t i0 = x0 >> L->log, i1 = ((x1 - 1) >> L->log) + 1;
            for (int32_t i = i0; i <= i1; i += 2) { h8 A, B; __builtin_memcpy(&A, p + 4 * i, 16); __builtin_memcpy(&B, q + 4 * i, 16); A += ((B - A) >> (L->log + 1)) * way; __builtin_memcpy(L->node + 4 * i, &A, 16); }        /* a quarter of a step is 32 of these, so nothing is lost */
            for (int32_t i = i0; i < i1; i++) {
                h8 A, B; __builtin_memcpy(&A, L->node + 4 * i, 16); B = __builtin_shufflevector(A, A, 4, 5, 6, 7, 4, 5, 6, 7); A = __builtin_shufflevector(A, A, 0, 1, 2, 3, 0, 1, 2, 3);
                const h8 d = (B - A) >> L->log, two = d + d; h8 v = A + (d >> 1) + __builtin_shufflevector(d, d ^ d, 8, 8, 8, 8, 4, 5, 6, 7);
                if (stone) for (int32_t x = i << L->log, e = x + N; x < e; x += 4) {
                    h8 g0, g1, S; __builtin_memcpy(&g0, still + 4 * (x & 63), 16); __builtin_memcpy(&g1, still + 4 * (x & 63) + 8, 16); __builtin_memcpy(&S, stone + 2 * x, 16);
                    g0 = (g0 + polish(v, __builtin_shufflevector(S, S, 0, 1, 2, 3, 0, 1, 2, 3))) >> 7; v += two; g1 = (g1 + polish(v, __builtin_shufflevector(S, S, 4, 5, 6, 7, 4, 5, 6, 7))) >> 7; v += two;
                    const b16 o = LOW_BYTES(g0, g1);
                    __builtin_memcpy(line + x, &o, 16);
                } else for (int32_t x = i << L->log, e = x + N; x < e; x += 4) {
                    h8 g0, g1; __builtin_memcpy(&g0, still + 4 * (x & 63), 16); __builtin_memcpy(&g1, still + 4 * (x & 63) + 8, 16);
                    g0 = (g0 + v) >> 7; v += two; g1 = (g1 + v) >> 7; v += two;
                    const b16 o = LOW_BYTES(g0, g1);
                    __builtin_memcpy(line + x, &o, 16);
                }
            }
        }
        /* where there is more, between the four nearest */
        const int32_t ia = (sa > xa ? sa : xa) & ~3, ib = sb < xb ? sb : xb;
        if (ia < ib) {
            const int16_t *a = L->soft + (int64_t)ka * w2 * 4, *b = L->soft + (int64_t)kb * w2 * 4;
            const int32_t i0 = ia / 2;
            h8 A, B; __builtin_memcpy(&A, a + 4 * (i0 ? i0 - 1 : 0), 8); __builtin_memcpy(&B, b + 4 * (i0 ? i0 - 1 : 0), 8);
            h8 was = A + ((B - A) >> 2);                                                       /* the node before, in its low half */
            __builtin_memcpy(&A, a + 4 * i0, 16); __builtin_memcpy(&B, b + 4 * i0, 16);
            h8 is = A + ((B - A) >> 2);
            for (int32_t x = ia; x < ib; x += 4) {
                __builtin_memcpy(&A, a + 2 * x + 8, 16); __builtin_memcpy(&B, b + 2 * x + 8, 16);
                const h8 next = A + ((B - A) >> 2);                                           /* nodes x/2 + 2 and x/2 + 3 */
                const h8 l0 = __builtin_shufflevector(is, is, 0, 1, 2, 3, 0, 1, 2, 3), l1 = __builtin_shufflevector(is, is, 4, 5, 6, 7, 4, 5, 6, 7);
                const h8 s0 = __builtin_shufflevector(was, is, 0, 1, 2, 3, 12, 13, 14, 15), s1 = __builtin_shufflevector(is, next, 0, 1, 2, 3, 8, 9, 10, 11);
                h8 g0, g1; __builtin_memcpy(&g0, still + 4 * (x & 63), 16); __builtin_memcpy(&g1, still + 4 * (x & 63) + 8, 16);
                g0 = (g0 + l0 + ((s0 - l0) >> 2)) >> 7; g1 = (g1 + l1 + ((s1 - l1) >> 2)) >> 7;
                const b16 o = LOW_BYTES(g0, g1);
                __builtin_memcpy(line + x, &o, 16);
                was = __builtin_shufflevector(is, is, 4, 5, 6, 7, 4, 5, 6, 7); is = next;
            }
        }
        /* and what is solid, asked of every observer, with the smoke that stands before it */
        if (solid) {
            const f4 *s = solid + (int64_t)(y - y0) * L->w, *u = L->warm + (int64_t)j0 * L->rw, *v = u + L->rw, *va = L->veil + (int64_t)ka * w2, *vb = L->veil + (int64_t)kb * w2, n = f4_set(1.f / (float)N);
            const int32_t e0 = (all[0] > sa ? all[0] : sa) & ~3, e1 = all[2] < sb ? all[2] : sb;
            for (int32_t x = e0; x < e1; x += 4) {
                f4 c[4], px[4]; float any = 0.f;
                for (int e = 0; e < 4; e++) { px[e] = x + e >= all[0] && x + e < all[2] ? s[x + e] : f4_set(0.f); any += px[e][3]; }          /* what lies outside its box is from another time */
                if (any <= 0.f) continue;
                const int32_t i = x >> L->log; const f4 A = u[i] + (v[i] - u[i]) * down, B = u[i + 1] + (v[i + 1] - u[i + 1]) * down, d = (B - A) * n; f4 r = A + d * f4_set((float)(x - (i << L->log)) + 0.5f);
                for (int e = 0; e < 4; e++, r += d) {
                    const int32_t t = (x + e) >> 1, z = t + ((x + e) & 1 ? 1 : -1), zz = z < 0 ? 0 : z;
                    const f4 a = va[t] + (vb[t] - va[t]) * f4_set(0.25f), b = va[zz] + (vb[zz] - va[zz]) * f4_set(0.25f), w = a + (b - a) * f4_set(0.25f);
                    c[e] = (r * f4_set(1.f - px[e][3]) + px[e]) * f4_set(w[0]) + __builtin_shufflevector(w, w, 1, 2, 3, 0);
                }
                const f4 t0 = __builtin_shufflevector(c[0], c[1], 0, 4, 1, 5), t1 = __builtin_shufflevector(c[2], c[3], 0, 4, 1, 5), t2 = __builtin_shufflevector(c[0], c[1], 2, 6, 3, 7), t3 = __builtin_shufflevector(c[2], c[3], 2, 6, 3, 7);
                const f4 z3[3] = { __builtin_shufflevector(t0, t1, 0, 1, 4, 5), __builtin_shufflevector(t0, t1, 2, 3, 6, 7), __builtin_shufflevector(t2, t3, 0, 1, 4, 5) }, g = f4_load(L->grain[y & 63] + (x & 63));
                i4 word = i4_set(0);
                for (int e = 0; e < 3; e++) word |= i4_max(i4_min(i4_from(code_of(z3[e]) + g), i4_set(255)), i4_set(0)) << (8 * e);
                __builtin_memcpy(line + x, &word, 16);
            }
        }
        moved += ll_settle_run((uint32_t)sa, (uint32_t)y, (uint32_t)(sb - sa), line + sa);      /* an observer that shows its sample already sleeps through it */
        }
    }
    for (int v = 1; v < LEVELS; v++) wipe(&L->lv[v]);
    TIME(7);
    return moved;
}
