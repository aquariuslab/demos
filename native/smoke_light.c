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
enum { LEVELS = 6, RIM = 4, MIRROR = 3, SHX = 32, SHY = 32, SHZ = 64 };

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

typedef struct { int32_t w, h, stride; f4 *c; int32_t *slot, *lo, *hi; float fw, fh, inv, area; } Plane;

typedef struct {
    int32_t w, h, lane, lanes, stripe, own;
    CavityLens lens; int32_t seen;                         /* the lens of the still room, and whether it stands */
    int32_t still, salt;
    Plane   lv[LEVELS], mir;
    f4     *room, *coded, *warm, *shown; int32_t rw, rh, lit_box[4]; uint8_t *room_need;     /* the still room, a node for four by four observers; and with the coal's light on the lens */
    float   drawn;                                         /* how hard it was drawn on when its coal was last looked at */
    f4     *body; int32_t *row, *was_lo, *was_hi; int32_t body_box[4];   /* what is solid, own rows */
    float   beam[SHZ][SHY][SHX];
    f4      lamp[(SHZ + 2) * (SHY + 2) * (SHX + 2)];
    uint32_t line[8192];
    f4      acc[8192 + 16], px_row[8192 + 8], room_row[2048 + 8];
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

typedef struct { float x, y, iz; } Spot;
FN Spot spot(const CavityLens *l, const float p[3]) {
    const float v[3] = { p[0] - l->at[0], p[1] - l->at[1], p[2] - l->at[2] }, z = dot(v, l->ahead), i = 1.f / fmax_(z, 0.04f);
    return (Spot){ l->cx + l->F * dot(v, l->right) * i, l->cy - l->F * dot(v, l->up) * i, z > 0.04f ? i : 0.f };
}
FN void ray(const CavityLens *l, float x, float y, float d[3]) {
    const float a = (x - l->cx) / l->F, b = (l->cy - y) / l->F;
    for (int k = 0; k < 3; k++) d[k] = l->ahead[k] + a * l->right[k] + b * l->up[k];
}

/* ── the slab ──────────────────────────────────────────────────────────────────────────────────── */

static void sizes(Light *L, int v) {
    Plane *p = &L->lv[v];
    p->w = (L->w >> v) + 2 * RIM + 1; p->h = (L->h >> v) + 2 * RIM + 1; p->stride = p->w + 3;
}
/* the rows a level is read on: its own stripes at the finest, and above it what the level below reads */
static int32_t rows_of(Light *L, int v, int32_t *slot, const int32_t *below) {
    const Plane *p = &L->lv[v];
    int32_t n = 0;
    for (int32_t r = 0; r < p->h; r++) slot[r] = -1;
    if (!v) { for (int32_t y = 0; y < L->h; y++) if ((y / L->stripe) % L->lanes == L->lane) slot[y + RIM] = 0; }
    else for (int32_t r = 0; r < L->lv[v - 1].h; r++) if (below[r] >= 0) {
        const int32_t y = r - RIM, j = (y >> 1) + RIM, k = y & 1 ? j + 1 : j - 1;
        if (j >= 0 && j < p->h) slot[j] = 0;
        if (k >= 0 && k < p->h) slot[k] = 0;
    }
    for (int32_t r = 0; r < p->h; r++) if (slot[r] == 0) slot[r] = n++;
    return n;
}
static uint64_t lay_out(Light *L, uint8_t *at) {
    uint8_t *const from = at;
    const int real = at != (uint8_t *)0;
#define TAKE(p, bytes) do { if (real) (p) = (void *)at; at += up16(bytes); } while (0)
    static int32_t probe[2][8192 + 64];
    int32_t *below = probe[0];
    for (int v = 0; v < LEVELS; v++) {
        Plane *p = &L->lv[v];
        sizes(L, v);
        int32_t *slot = probe[v & 1];
        const int32_t n = rows_of(L, v, slot, below);
        below = slot;
        TAKE(p->slot, (uint64_t)p->h * 4u); TAKE(p->lo, (uint64_t)p->h * 4u); TAKE(p->hi, (uint64_t)p->h * 4u);
        TAKE(p->c, (uint64_t)n * (uint64_t)p->stride * 16u);
        if (real) {
            for (int32_t r = 0; r < p->h; r++) { p->slot[r] = slot[r]; p->lo[r] = p->w; p->hi[r] = 0; }
            __builtin_memset(p->c, 0, (size_t)n * (size_t)p->stride * 16u);
            p->inv = 1.f / (float)(1 << v); p->area = p->inv * p->inv; p->fw = (float)(p->w - 2); p->fh = (float)(p->h - 2);
        }
    }
    Plane *m = &L->mir;
    *m = L->lv[MIRROR];
    m->c = 0;
    TAKE(m->slot, (uint64_t)m->h * 4u); TAKE(m->lo, (uint64_t)m->h * 4u); TAKE(m->hi, (uint64_t)m->h * 4u); TAKE(m->c, (uint64_t)m->h * (uint64_t)m->stride * 16u);
    if (real) { for (int32_t r = 0; r < m->h; r++) { m->slot[r] = r; m->lo[r] = m->w; m->hi[r] = 0; } __builtin_memset(m->c, 0, (size_t)m->h * (size_t)m->stride * 16u); }
    L->rw = (L->w >> 2) + 3; L->rh = (L->h >> 2) + 3;
    TAKE(L->room, (uint64_t)L->rw * (uint64_t)L->rh * 16u); TAKE(L->coded, (uint64_t)L->rw * (uint64_t)L->rh * 16u); TAKE(L->warm, (uint64_t)L->rw * (uint64_t)L->rh * 16u); TAKE(L->shown, (uint64_t)L->rw * (uint64_t)L->rh * 16u); TAKE(L->room_need, (uint64_t)L->rh);
    L->own = 0;
    for (int32_t y = 0; y < L->h; y++) L->own += (y / L->stripe) % L->lanes == L->lane;
    TAKE(L->body, (uint64_t)L->own * (uint64_t)L->w * 16u);
    TAKE(L->row, (uint64_t)L->h * 4u); TAKE(L->was_lo, (uint64_t)L->h * 4u); TAKE(L->was_hi, (uint64_t)L->h * 4u);
#undef TAKE
    return (uint64_t)(at - from);
}
uint64_t smoke_light_bytes(int32_t w, int32_t h, int32_t lane, int32_t lanes, int32_t stripe) {
    static Light t;
    t.w = w; t.h = h; t.lane = lane; t.lanes = lanes; t.stripe = stripe;
    return w > 8192 || h > 8192 ? UINT64_C(1) << 40 : up16(sizeof(Light)) + lay_out(&t, (uint8_t *)0);
}
static void volume_make(void);
int32_t smoke_light_mount(void *mem, int32_t w, int32_t h, int32_t lane, int32_t lanes, int32_t stripe) {
    Light *L = (Light *)mem;
    if (w > 8192 || h > 8192) return -1;
    __builtin_memset(L, 0, sizeof *L);
    L->w = w; L->h = h; L->lane = lane; L->lanes = lanes; L->stripe = stripe; L->still = INT32_MIN;
    lay_out(L, (uint8_t *)mem + up16(sizeof(Light)));
    int32_t n = 0;
    for (int32_t y = 0; y < h; y++) { L->row[y] = (y / stripe) % lanes == lane ? n++ : -1; L->was_lo[y] = w; L->was_hi[y] = 0; }
    for (int32_t j = 0; j < L->rh; j++) L->room_need[j] = 0;
    for (int32_t y = 0; y < h; y++) if (L->row[y] >= 0) { const int32_t j = (y + 2) >> 2; L->room_need[j] = 1; L->room_need[j + 1] = 1; }
    volume_make();
    /* the beam never moves: a round light with no edge, along its own axis */
    for (int k = 0; k < SHZ; k++) for (int j = 0; j < SHY; j++) for (int i = 0; i < SHX; i++) {
        const float v[3] = { ((float)i + 0.5f) / SHX - AIM[0], ((float)j + 0.5f) / SHY - AIM[1], ((float)k + 0.5f) / SHX - AIM[2] }, a = dot(v, KEY);
        L->beam[k][j][i] = gauss(dot(v, v) - a * a, AMPLE);
    }
    return 0;
}

/* ── noise that belongs to its place ───────────────────────────────────────────────────────────── */

static float volume[33 * 33 * 33];
static void volume_make(void) {
    for (int c = 0; c < 33; c++) for (int b = 0; b < 33; b++) for (int a = 0; a < 33; a++) {
        uint32_t h = (uint32_t)(a & 31) * UINT32_C(0x9E3779B1) ^ (uint32_t)(b & 31) * UINT32_C(0x85EBCA77) ^ (uint32_t)(c & 31) * UINT32_C(0xC2B2AE3D);
        h ^= h >> 15; h *= UINT32_C(0x2C1B3C6D); h ^= h >> 13; h *= UINT32_C(0x297A2D39); h ^= h >> 16;
        volume[(c * 33 + b) * 33 + a] = (float)(h & 0xffffu) * (1.f / 65535.f);
    }
}
FN float mottle(float x, float y, float z) {
    x += 4096.f; y += 4096.f; z += 4096.f;
    const int32_t a = (int32_t)x, b = (int32_t)y, c = (int32_t)z;
    x -= (float)a; y -= (float)b; z -= (float)c;
    x = x * x * (3.f - 2.f * x); y = y * y * (3.f - 2.f * y); z = z * z * (3.f - 2.f * z);
    const float *p = volume + ((c & 31) * 33 + (b & 31)) * 33 + (a & 31);
    const f4 A = { p[0], p[33], p[1089], p[1122] }, B = { p[1], p[34], p[1090], p[1123] }, v = A + (B - A) * f4_set(x);
    const float lo = v[0] + (v[1] - v[0]) * y, hi = v[2] + (v[3] - v[2]) * y;
    return lo + (hi - lo) * z;
}

/* ── the cigarette ─────────────────────────────────────────────────────────────────────────────── */

typedef struct { const SmokeSight *s; float at[3], r, filter, burn, ash, tall, lean[3]; } Stick;
FN float beam_at(const float p[3]) {
    const float v[3] = { p[0] - AIM[0], p[1] - AIM[1], p[2] - AIM[2] }, a = dot(v, KEY);
    return gauss(dot(v, v) - a * a, AMPLE);
}
/* the ash as a body: how far a place is outside it, in radii of the paper. m is the place in those radii, from the axis
 * where the paper burns. its side is worn and flaked, its end is broken round. */
FN float ash_at(const Stick *k, const float m[3], float y) {
    const float salt = (float)(k->s->salt & 15) * 1.9f, e = y / k->tall;
    float q[3], h2 = 0.f;
    for (int c = 0; c < 3; c++) { q[c] = m[c] - k->s->axis[c] * y - k->lean[c] * e * e; h2 += q[c] * q[c]; }
    const float rough = 0.13f * mottle(m[0] * 1.7f + salt, m[1] * 1.7f, m[2] * 1.7f) + 0.10f * mottle(m[0] * 4.6f, m[1] * 4.6f + salt, m[2] * 4.6f);
    const float end = k->tall - 0.62f * mottle(q[0] * 1.6f + salt, q[1] * 1.6f + 3.f, q[2] * 1.6f + 5.f) * fmin_(k->tall, 1.f), u = clamp01((y - end + 0.55f) / 0.55f);
    return __builtin_sqrtf(h2) - (1.02f - rough) * __builtin_sqrtf(fmax_(1.f - u * u, 0.f)) + (y > end ? y - end : 0.f);
}
/* the ray p + t d against the cigarette: how much of the observer it covers, how far it is, what light leaves it there and
 * the size of what is drawn there */
static float stick(const Stick *k, const float O[3], const float d[3], float base, float wide, float out[3], float *depth, float *fine) {
    const SmokeSight *s = k->s;
    const float *a = s->axis, w[3] = { O[0] - k->at[0], O[1] - k->at[1], O[2] - k->at[2] }, R = k->r;
    const float wn = dot(w, a), dn = dot(d, a);
    float wp[3], dp[3], n[3] = { 0.f, 0.f, 0.f }, m[3] = { 0.f, 0.f, 0.f };
    out[0] = out[1] = out[2] = 0.f; *fine = 0.f;
    for (int c = 0; c < 3; c++) { wp[c] = w[c] - wn * a[c]; dp[c] = d[c] - dn * a[c]; }
    const float A = fmax_(dot(dp, dp), 1e-9f), b = dot(dp, wp), C = dot(wp, wp), near2 = C - b * b / A, tc = -b / A, foot = base + wide * tc;
    if (tc <= 0.f || near2 > (R * 1.3f + 2.f * foot) * (R * 1.3f + 2.f * foot)) return 0.f;
    const float gap = __builtin_sqrtf(fmax_(near2, 0.f));
    enum { SIDE, FILTER, ASH, RIM_ } part = SIDE;
    float t = 0.f, z = 0.f, cover = 0.f, y = 0.f;
    /* the ash first, when no paper stands before it: walk the part of the ray inside its hull until the walk goes in */
    int hit = 0;
    const float near_side = tc - __builtin_sqrtf(fmax_(R * R - near2, 0.f) / A), at_side = wn + near_side * dn;
    if (!(gap < R && at_side > 0.f && at_side < k->burn && dn > 0.f)) {
        const float hull = R * 1.06f + 0.5f * foot;
        if (gap < hull) {
            const float half = __builtin_sqrtf((hull * hull - near2) / A);
            float t0 = tc - half, t1 = tc + half;
            const float lo = k->burn, hi = k->burn + k->tall * R * 1.02f;
            if (dn > 1e-6f) { t0 = fmax_(t0, (lo - wn) / dn); t1 = fmin_(t1, (hi - wn) / dn); }
            else if (dn < -1e-6f) { t0 = fmax_(t0, (hi - wn) / dn); t1 = fmin_(t1, (lo - wn) / dn); }
            else if (wn < lo || wn > hi) t1 = t0;
            if (t1 > t0 && t0 > 0.f) {
                *fine = 0.05f * R;
                float was = 1.f, at = t0, least = 1.f;
                for (int i = 0; i <= 9 && !hit; i++) {
                    const float q = t0 + (t1 - t0) * (float)i * (1.f / 9.f);
                    for (int c = 0; c < 3; c++) m[c] = (w[c] + q * d[c] - a[c] * k->burn) / R;
                    y = (wn + q * dn - k->burn) / R;
                    const float f = ash_at(k, m, y);
                    if (f < 0.f) { t = i ? at + (q - at) * was / (was - f) : q; hit = 1; }
                    was = f; at = q; if (f < least) least = f;
                }
                if (hit) {
                    for (int c = 0; c < 3; c++) m[c] = (w[c] + t * d[c] - a[c] * k->burn) / R;
                    y = (wn + t * dn - k->burn) / R; part = ASH; cover = 1.f; z = k->burn + y * R;
                    const float f = ash_at(k, m, y);
                    for (int c = 0; c < 3; c++) { float q[3] = { m[0], m[1], m[2] }; q[c] += 0.05f; n[c] = ash_at(k, q, y + 0.05f * a[c]) - f; }
                    norm3(n);
                    const float g = dot(n, d); if (g * g < 0.10f * dot(d, d)) *fine = -1.f;       /* an edge */
                } else if (least * R < 1.5f * foot) *fine = -1.f;
            }
        }
    }
    if (!hit) {
        const float half = __builtin_sqrtf(fmax_(R * R - near2, 0.f) / A);
        t = tc - half; z = wn + t * dn;
        cover = clamp01((R - gap) / foot + 0.5f);
        if (z < 0.f) { if (dn <= 0.f) return 0.f; t = -wn / dn; z = 0.f; part = FILTER; }
        else if (z > k->burn) { if (dn >= 0.f) return 0.f; t = (k->burn - wn) / dn; z = k->burn; part = RIM_; }
        float h2 = 0.f;
        for (int c = 0; c < 3; c++) { n[c] = wp[c] + t * dp[c]; h2 += n[c] * n[c]; }
        const float hub = __builtin_sqrtf(fmax_(h2, 1e-14f));
        for (int c = 0; c < 3; c++) { m[c] = n[c] / R + a[c] * (z - k->burn) / R; n[c] /= hub; }
        if (part != SIDE) { cover = clamp01((R - hub) / foot + 0.5f); if (part == FILTER) y = hub / R; }
        if (cover <= 0.f) return 0.f;
        if (part != FILTER) y = (z - k->burn) / R;
        if (*fine < 0.f) ;
        else if (y > -0.7f && part != FILTER) *fine = 0.05f * R;
        else if (z > k->filter - 0.8f * R && z < k->filter + 0.1f * R) *fine = 0.02f * R;
    }
    *depth = t;
    float p[3]; for (int c = 0; c < 3; c++) p[c] = O[c] + t * d[c];
    float skin[3], glow = 0.f, gloss = 0.f;
    const float salt = (float)(s->salt & 15) * 1.9f;
    /* its place on the cigarette itself, in radii: about it, and along it from the foot. what is printed or laid there is
     * measured from nothing that moves, so it burns away and never slides */
    const float w0[3] = { p[0] - k->at[0], p[1] - k->at[1], p[2] - k->at[2] }, i1 = 1.f / fmax_(1.f + a[2], 1e-3f);
    const float ex[3] = { 1.f - a[0] * a[0] * i1, -a[0] * a[1] * i1, -a[0] }, ey[3] = { -a[0] * a[1] * i1, 1.f - a[1] * a[1] * i1, -a[1] };
    const float e[3] = { dot(w0, ex) / R, dot(w0, ey) / R, dot(w0, a) / R }, u0 = dot(n, ex), u1 = dot(n, ey);
    if (part == FILTER) {                                                                 /* white fibre in a ring of cork */
        const float ring = smooth(0.90f, 0.95f, y), f = 0.84f + 0.24f * mottle(e[0] * 900.f * R, e[1] * 900.f * R, 3.f);
        skin[0] = 0.78f * f * (1.f - ring) + 0.45f * ring; skin[1] = 0.74f * f * (1.f - ring) + 0.25f * ring; skin[2] = 0.64f * f * (1.f - ring) + 0.10f * ring;
        for (int c = 0; c < 3; c++) n[c] = -a[c];
    } else if (part == ASH) {                                                             /* ash, and the coal under it */
        const float f = mottle(m[0] * 3.1f + salt, m[1] * 3.1f, m[2] * 3.1f), g = mottle(m[0] * 7.7f, m[1] * 7.7f + salt, m[2] * 7.7f), leaf = mottle(m[0] * 1.2f, m[1] * 1.2f, y * 9.f + 1.5f * f);
        const float v = 0.40f * f + 0.34f * g + 0.26f * leaf, crack = clamp01((0.36f - v) * 8.f), shade = (0.12f + 0.52f * v) * (1.f - 0.6f * crack) * smooth(-0.25f, 0.9f, y);
        skin[0] = shade; skin[1] = shade * 0.985f; skin[2] = shade * 0.965f;
        const float hard = s->fire, deep = clamp01(1.f - y / (0.85f + 0.45f * hard)), hot = clamp01(1.f - y / (0.34f + 0.09f * hard));
        const float hub = smooth(0.45f, 0.95f, __builtin_sqrtf(fmax_(dot(m, m) - y * y, 0.f)));
        glow = hard * (hot * hot * (0.16f + 0.84f * hub) * (0.42f + 0.9f * (1.f - v)) + deep * deep * (0.05f + 1.5f * crack) * 0.55f);
        if (k->tall < 1.5f) glow += hard * 0.16f * (1.f - k->tall / 1.5f) * clamp01(1.f - y) * (0.1f + 1.6f * crack + 0.7f * (1.f - v) * (1.f - v));
    } else if (z < k->filter) {                                                           /* cork */
        const float f = mottle(e[0] * 6.f, e[1] * 6.f, e[2] * 5.f), g = mottle(e[0] * 14.f, e[1] * 14.f, e[2] * 12.f), q = (k->filter - z) / R;
        const float speck = (g > 0.68f ? 0.70f : 1.f) * (0.80f + 0.34f * f);
        const float line = clamp01(1.f - 360.f * (q - 0.42f) * (q - 0.42f)) + clamp01(1.f - 1440.f * (q - 0.62f) * (q - 0.62f));
        skin[0] = 0.60f * speck * (1.f - line) + 0.80f * line; skin[1] = 0.335f * speck * (1.f - line) + 0.56f * line; skin[2] = 0.130f * speck * (1.f - line) + 0.22f * line;
        gloss = 0.10f + 0.9f * line;
    } else {                                                                              /* paper, browning into the coal */
        const float laid = 1.f - 0.030f * mottle(e[0] * 0.3f, e[1] * 0.3f, e[2] * 7.f) - 0.040f * mottle(e[0] * 2.f, e[1] * 2.f, e[2] * 1.3f);
        const float rag = y + 0.34f * (mottle(u0 * 2.6f, u1 * 2.6f, salt) - 0.5f) + 0.10f * (mottle(u0 * 9.f, u1 * 9.f, salt) - 0.5f);
        const float black = clamp01(1.f + rag * 2.7f), toast = clamp01(1.f + rag * 0.80f), t2 = toast * toast, k0 = laid * (1.f - 0.95f * black * black);
        skin[0] = 0.86f * k0 * (1.f - 0.18f * t2); skin[1] = 0.85f * k0 * (1.f - 0.38f * t2); skin[2] = 0.82f * k0 * (1.f - 0.62f * t2);
        glow = s->fire * clamp01(1.f + rag * 7.f / (0.55f + 0.45f * s->fire)) * (0.55f + 0.7f * mottle(n[0] * 5.f, n[1] * 5.f, n[2] * 5.f + 3.f));
        if (part == RIM_) for (int c = 0; c < 3; c++) n[c] = a[c];
    }
    const float view[3] = { -d[0], -d[1], -d[2] }; float h[3], hl[3];
    const float vl = 1.f / __builtin_sqrtf(fmax_(dot(view, view), 1e-12f));
    for (int c = 0; c < 3; c++) { h[c] = KEY[c] + view[c] * vl; hl[c] = LOW[c] + view[c] * vl; }
    norm3(h); norm3(hl);
    const float nk = dot(n, KEY), nl = dot(n, LOW), front = clamp01(dot(n, view) * vl), beam = beam_at(p);
    const float wk = clamp01((nk + 0.42f) / 1.42f), wl = clamp01((nl + 0.36f) / 1.36f), key = wk * wk * wk * beam * 3.3f, low = wl * wl * wl * 0.70f;   /* wide lights: no line where they end */
    float sh = clamp01(dot(n, h)), sl = clamp01(dot(n, hl)); sh *= sh; sh *= sh; sh *= sh; sh *= sh; sl *= sl; sl *= sl; sl *= sl; sl *= sl;
    const float edge = 1.f - front, rimlight = edge * edge * edge;
    const float sky = 0.5f + 0.5f * n[2], fill[3] = { 0.028f + 0.050f * front + 0.020f * sky, 0.032f + 0.054f * front + 0.026f * sky, 0.042f + 0.064f * front + 0.040f * sky };
    const float near_ = part == SIDE ? 0.10f * s->fire / (1.f + 0.6f * y * y) : 0.f;      /* the paper under the coal takes its light */
    for (int c = 0; c < 3; c++) {
        const float spec = (sh * beam * 2.4f * KEY_RGB[c] + sl * 0.6f * LOW_RGB[c]) * (0.03f + gloss * 0.5f) + rimlight * 0.05f * (beam * KEY_RGB[c] * clamp01(nk + 0.7f) + 0.5f * LOW_RGB[c] * clamp01(nl + 0.7f)) * (part == ASH ? 0.3f : 1.f);
        out[c] = skin[c] * (key * KEY_RGB[c] + low * LOW_RGB[c] + fill[c] + near_ * FIRE[c]) + spec + glow * 2.6f * FIRE[c] * (c == 0 ? 1.f : 0.45f + 0.55f * fmin_(glow, 1.6f));
    }
    return cover;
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
    const float *a = k->s->axis, la = dot(l, a);
    const f4 wl = dot4(w, l), wa = dot4(w, a), zero = f4_set(0.f), s = f4_min(f4_max((wa - f4_set(la) * wl) * f4_set(1.f / fmax_(1.f - la * la, 1e-4f)), zero), f4_set(k->burn + k->ash)), t = f4_max(s * f4_set(la) - wl, zero);
    const V4 g = { w.x + t * f4_set(l[0]) - s * f4_set(a[0]), w.y + t * f4_set(l[1]) - s * f4_set(a[1]), w.z + t * f4_set(l[2]) - s * f4_set(a[2]) };
    const f4 soft = f4_set(0.006f) + f4_set(0.085f) * t, u = f4_clamp01((f4_sqrt(dotv(g, g)) - f4_set(k->r) + soft) / (soft + soft));
    return u * u * (f4_set(3.f) - u - u);
}
/* whether four rays pass near the cigarette at all */
FN i4 near4(const Stick *k, V4 w, V4 d, f4 base, float wide) {
    const float *a = k->s->axis;
    const f4 wn = dot4(w, a), dn = dot4(d, a);
    const V4 u = { w.x - wn * f4_set(a[0]), w.y - wn * f4_set(a[1]), w.z - wn * f4_set(a[2]) }, v = { d.x - dn * f4_set(a[0]), d.y - dn * f4_set(a[1]), d.z - dn * f4_set(a[2]) };
    const f4 A = f4_max(dotv(v, v), f4_set(1e-9f)), t = -dotv(v, u) / A, lim = f4_set(k->r * 1.3f) + (base + f4_set(wide) * t) * f4_set(2.f);
    return (i4)(t > f4_set(0.f)) & (i4)(dotv(u, u) - t * t * A <= lim * lim);
}
FN float grain2(float x, float y, int plane) {                                                /* mottle on one of its planes */
    x += 4096.f; y += 4096.f;
    const int32_t a = (int32_t)x, b = (int32_t)y;
    x -= (float)a; y -= (float)b; x = x * x * (3.f - 2.f * x); y = y * y * (3.f - 2.f * y);
    const float *p = volume + (plane * 33 + (b & 31)) * 33 + (a & 31), lo = p[0] + (p[1] - p[0]) * x, hi = p[33] + (p[34] - p[33]) * x;
    return lo + (hi - lo) * y;
}
static void room(Light *L, const Stick *k) {
    const CavityLens *l = &L->lens;
    const float wide = 4.f / l->F, lift = fmax_(k->at[2], 0.f) / k->r, fire = k->s->fire * 0.0010f * k->s->tip[2], round = 1.f / (float)(L->w + L->h);
    const f4 one = f4_set(1.f), zero = f4_set(0.f);
    static const float DUST[3] = { 0.0052f * 0.80f, 0.0052f * 0.985f * 0.95f, 0.0052f * 0.96f * 1.15f };
    for (int32_t j = 0; j < L->rh; j++) {
        if (!L->room_need[j]) continue;
        const float v0 = (float)(4 * j) - 2.f, e = (l->cy - v0) / l->F, vy = (v0 - (float)L->h * 0.5f) * round;
        for (int32_t i = 0; i < L->rw; i += 4) {
            const f4 px = { (float)(4 * i) - 2.f, (float)(4 * i) + 2.f, (float)(4 * i) + 6.f, (float)(4 * i) + 10.f }, s = (px - f4_set(l->cx)) * f4_set(1.f / l->F);
            const V4 d = { f4_set(l->ahead[0] + e * l->up[0]) + s * f4_set(l->right[0]), f4_set(l->ahead[1] + e * l->up[1]) + s * f4_set(l->right[1]), f4_set(l->ahead[2] + e * l->up[2]) + s * f4_set(l->right[2]) };
            const f4 dd = dotv(d, d), di = one / f4_sqrt(dd);
            f4 v[3], stop = f4_set(1e6f), mirror = zero;
            sky4(d, di, v);
            const i4 on = (i4)(d.z < f4_set(-1e-5f));
            if (i4_any(on)) {
                const V4 m = { d.x, d.y, f4_pick(on, -d.z, one) };
                const f4 t = f4_set(l->at[2]) / m.z;
                const V4 P = { f4_set(l->at[0]) + t * d.x, f4_set(l->at[1]) + t * d.y, zero }, w = from4(P, k->at);
                const f4 x = P.x - f4_set(0.5f), y = P.y - f4_set(0.5f), r2 = x * x + y * y, up = m.z * di, f = one - up, fres = f4_set(0.045f) + f4_set(0.75f) * f * f * f * f * f;
                const V4 h = { f4_set(KEY[0]) - d.x * di, f4_set(KEY[1]) - d.y * di, f4_set(KEY[2]) + up }, q = { f4_set(LOW[0]) - d.x * di, f4_set(LOW[1]) - d.y * di, f4_set(LOW[2]) + up };
                f4 a = h.z * h.z / dotv(h, h), b = q.z * q.z / dotv(q, q); a *= a; a *= a; a *= a; b *= b; b *= b; b *= b;
                const V4 g = from4(P, AIM);
                const f4 ga = dot4(g, KEY), lit = gauss4(dotv(g, g) - ga * ga, AMPLE) * shade_of(k, w, KEY), warm = shade_of(k, w, LOW) / (one + f4_set(1.6f) * r2);
                const f4 foot = f4_sqrt(w.x * w.x + w.y * w.y) * f4_set(1.f / k->r), close = one - f4_set(0.72f) / (f4_set(1.f + lift) + f4_max(foot - one, zero) * f4_set(1.1f));
                f4 slate;
                for (int c = 0; c < 4; c++) slate[c] = 0.80f + 0.40f * grain2(P.x[c] * 23.f, P.y[c] * 23.f, 1) * grain2(P.x[c] * 61.f, P.y[c] * 61.f, 5);
                const f4 cs = slate * close, k0 = lit * (f4_set(0.020f) + f4_set(0.30f) * a * (f4_set(0.25f) + fres)) * cs, k1 = warm * (f4_set(0.0014f) + f4_set(0.050f) * b * (f4_set(0.2f) + fres)) * cs;
                const V4 n = from4(P, k->s->tip);
                const f4 e2 = dotv(n, n), k2 = f4_set(fire) / (f4_set(0.05f) + e2 * f4_sqrt(e2)) * slate;
                /* the black gloss: the room again, and the cigarette again */
                f4 gloss[3];
                sky4(m, di, gloss);
                for (int c = 0; c < 3; c++) gloss[c] *= f4_set(1.1f);
                const f4 base = t * f4_set(wide * 1.2f);
                const i4 by = near4(k, w, m, base, wide * 1.6f) & on;
                for (int e4 = 0; e4 < 4; e4++) if (by[e4]) {
                    const float O[3] = { P.x[e4], P.y[e4], 0.f }, r[3] = { m.x[e4], m.y[e4], m.z[e4] }; float c[3], z, fine;
                    const float cov = stick(k, O, r, base[e4], wide * 1.6f, c, &z, &fine);
                    if (cov > 0.f) for (int n4 = 0; n4 < 3; n4++) gloss[n4][e4] = gloss[n4][e4] * (1.f - cov) + c[n4] * cov;
                }
                const f4 fade = one / (one + f4_set(0.42f) * r2 * r2), gl = fres * close, keep = f4_pick(on, fade, zero);
                for (int c = 0; c < 3; c++) v[c] = v[c] * (one - keep) + (f4_set(KEY_RGB[c]) * k0 + f4_set(LOW_RGB[c]) * k1 + f4_set(FIRE[c]) * k2 + gloss[c] * gl) * keep;
                stop = f4_pick(on, t, stop); mirror = gl * keep / (one + f4_set(0.10f) * t * t);
            }
            /* the dust in the beam, and the glass darkens toward its corners */
            const f4 dust = shaft(l->at, d, dd, stop), vx = (px - f4_set(l->cx)) * f4_set(round), dim = one - f4_set(1.5f) * f4_clamp01(vx * vx + f4_set(vy * vy * 0.7f));
            f4 z[4], y4[4];
            for (int c = 0; c < 3; c++) { z[c] = (v[c] + f4_set(DUST[c]) * dust) * dim; y4[c] = code_of(z[c]); }
            z[3] = mirror; y4[3] = zero;
            for (int q = 0; q < 2; q++) {
                const f4 *u = q ? y4 : z;
                const f4 t0 = __builtin_shufflevector(u[0], u[1], 0, 4, 1, 5), t1 = __builtin_shufflevector(u[2], u[3], 0, 4, 1, 5), t2 = __builtin_shufflevector(u[0], u[1], 2, 6, 3, 7), t3 = __builtin_shufflevector(u[2], u[3], 2, 6, 3, 7);
                const f4 o[4] = { __builtin_shufflevector(t0, t1, 0, 1, 4, 5), __builtin_shufflevector(t0, t1, 2, 3, 6, 7), __builtin_shufflevector(t2, t3, 0, 1, 4, 5), __builtin_shufflevector(t2, t3, 2, 3, 6, 7) };
                __builtin_memcpy((q ? L->coded : L->room) + (int64_t)j * L->rw + i, o, (size_t)(L->rw - i < 4 ? L->rw - i : 4) * 16u);
            }
        }
    }
}

/* what is solid, observer by observer, where it can be */
static void body(Light *L, const Stick *k, int coal) {
    const CavityLens *l = &L->lens;
    const SmokeSight *s = k->s;
    float top[3]; for (int c = 0; c < 3; c++) top[c] = k->at[c] + s->axis[c] * (k->burn + k->ash);
    float bent[3]; for (int c = 0; c < 3; c++) bent[c] = top[c] + s->bend[c];
    int32_t box[4] = { L->w, L->h, 0, 0 };
    float line_[3]; for (int c = 0; c < 3; c++) line_[c] = k->at[c] + s->axis[c] * (k->burn - 2.2f * k->r);
    const float *ends[3] = { coal ? line_ : k->at, top, bent };
    for (int e = 0; e < 3; e++) {
        const Spot q = spot(l, ends[e]);
        if (q.iz <= 0.f) { box[0] = 0; box[1] = 0; box[2] = L->w; box[3] = L->h; break; }
        const float r = k->r * l->F * q.iz * 1.12f + 3.f;
        if (q.x - r < (float)box[0]) box[0] = q.x - r < 0.f ? 0 : (int32_t)(q.x - r);
        if (q.y - r < (float)box[1]) box[1] = q.y - r < 0.f ? 0 : (int32_t)(q.y - r);
        if (q.x + r > (float)box[2]) box[2] = q.x + r > (float)L->w ? L->w : (int32_t)(q.x + r) + 1;
        if (q.y + r > (float)box[3]) box[3] = q.y + r > (float)L->h ? L->h : (int32_t)(q.y + r) + 1;
    }
    if (coal) {                                                                              /* the coal's own part, and what it was before: the ash may be gone */
        const int32_t tall = (int32_t)(6.f * k->r * l->F / l->dist);
        box[1] = box[1] - tall < L->body_box[1] ? L->body_box[1] : box[1] - tall; box[0] = L->body_box[0]; box[2] = L->body_box[2];
        if (box[3] > L->body_box[3]) box[3] = L->body_box[3];
    } else for (int e = 0; e < 4; e++) L->body_box[e] = box[e];
    for (int32_t y = box[1]; y < box[3]; y++) {
        const int32_t r = L->row[y];
        if (r < 0) continue;
        f4 *o = L->body + (int64_t)r * L->w;
        for (int32_t x = box[0]; x < box[2]; x++) {
            float d[3], c[3], z = 0.f, fine = 0.f;
            ray(l, (float)x + 0.5f, (float)y + 0.5f, d);
            float cov = stick(k, l->at, d, 0.f, 1.f / l->F, c, &z, &fine);
            f4 v = (f4){ c[0] * cov, c[1] * cov, c[2] * cov, cov };
            if ((fine > 0.f && fine * l->F < z * 1.4f) || fine < 0.f || (cov > 0.f && cov < 1.f)) {
                v = f4_set(0.f);
                for (int e = 0; e < 4; e++) {
                    static const float at[4][2] = { { 0.375f, 0.125f }, { 0.875f, 0.375f }, { 0.125f, 0.625f }, { 0.625f, 0.875f } };
                    ray(l, (float)x + at[e][0], (float)y + at[e][1], d);
                    cov = stick(k, l->at, d, 0.f, 1.f / l->F, c, &z, &fine);
                    v += (f4){ c[0] * cov, c[1] * cov, c[2] * cov, cov } * f4_set(0.25f);
                }
            }
            o[x] = v;
        }
    }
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

CV_FN void lay(Plane *p, float x, float y, f4 o) {
    const float fx = x * p->inv + (float)RIM, fy = y * p->inv + (float)RIM;
    if (!(fx > 1.f && fy > 1.f && fx < p->fw && fy < p->fh)) return;
    const int32_t i = (int32_t)fx, j = (int32_t)fy;
    const float a = fx - (float)i - 0.5f, b = fy - (float)j - 0.5f;
    const float w0 = 0.5f * (0.5f - a) * (0.5f - a), w2 = 0.5f * (0.5f + a) * (0.5f + a), v0 = 0.5f * (0.5f - b) * (0.5f - b), v2 = 0.5f * (0.5f + b) * (0.5f + b);
    const float wy[3] = { v0 * p->area, (1.f - v0 - v2) * p->area, v2 * p->area };
    const f4 W0 = f4_set(w0), W1 = f4_set(1.f - w0 - w2), W2 = f4_set(w2);
    for (int k = 0; k < 3; k++) {
        const int32_t r = j - 1 + k, s = p->slot[r];
        if (s < 0) continue;
        f4 *q = p->c + (int64_t)s * p->stride + i - 1;
        const f4 g = o * f4_set(wy[k]);
        q[0] += g * W0; q[1] += g * W1; q[2] += g * W2;
        if (i - 1 < p->lo[r]) p->lo[r] = i - 1;
        if (i + 2 > p->hi[r]) p->hi[r] = i + 2;
    }
}
static void wipe(Plane *p) {
    for (int32_t r = 0; r < p->h; r++) {
        if (p->slot[r] < 0 || p->lo[r] >= p->hi[r]) continue;
        __builtin_memset(p->c + (int64_t)p->slot[r] * p->stride + p->lo[r], 0, (size_t)(p->hi[r] - p->lo[r]) * 16u);
        p->lo[r] = p->w; p->hi[r] = 0;
    }
}
/* one row of a finer lattice through a linear weave of the coarser: adds to o, returns the columns it reached */
static void weave(const Plane *q, int32_t r, f4 *o, int32_t width, int32_t *lo, int32_t *hi) {
    const int32_t y = r - RIM, j = (y >> 1) + RIM, k = y & 1 ? j + 1 : j - 1;
    int32_t cl = q->w, ch = 0;
    const f4 *a = 0, *b = 0;
    if (j >= 0 && j < q->h && q->slot[j] >= 0 && q->lo[j] < q->hi[j]) { a = q->c + (int64_t)q->slot[j] * q->stride; cl = q->lo[j]; ch = q->hi[j]; }
    if (k >= 0 && k < q->h && q->slot[k] >= 0 && q->lo[k] < q->hi[k]) { b = q->c + (int64_t)q->slot[k] * q->stride; if (q->lo[k] < cl) cl = q->lo[k]; if (q->hi[k] > ch) ch = q->hi[k]; }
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
    for (int v = LEVELS - 2; v >= 1; v--) {
        Plane *p = &L->lv[v];
        for (int32_t r = 0; r < p->h; r++) if (p->slot[r] >= 0) weave(&L->lv[v + 1], r, p->c + (int64_t)p->slot[r] * p->stride, p->w, &p->lo[r], &p->hi[r]);
    }
}

typedef struct { int l; float a, b; } Width;
FN Width width_of(float sigma) {                                                              /* the lattice whose cell it spans, and the next, by how far it lies between */
    Width w = { 0, 1.f, 0.f };
    float f = fmax_(sigma * 1.55f, 1.f);
    while (f >= 2.f && w.l < LEVELS - 1) { f *= 0.5f; w.l++; }
    if (w.l < LEVELS - 1) { w.b = f - 1.f; if (w.b < 0.04f) w.b = 0.f; if (w.b > 0.96f) w.b = 1.f; w.a = 1.f - w.b; }
    return w;
}
FN int reads(const Plane *p, float a, float b) {                                              /* whether this lane reads any row between two heights */
    int32_t j = (int32_t)(fmax_(a, -64.f) * p->inv + (float)RIM) - 1, k = (int32_t)(fmin_(fmax_(b, -64.f), 16384.f) * p->inv + (float)RIM) + 1;
    if (j < 0) j = 0;
    if (k >= p->h) k = p->h - 1;
    for (; j <= k; j++) if (p->slot[j] >= 0) return 1;
    return 0;
}

/* parcels leave the coal and the lips in golden steps about a ring, so on its skin parcel i has i + 13 and i + 21 for
 * neighbours and the four i, i + 13, i + 21, i + 34 bound one cell of it. the cells tile the skin and keep tiling it
 * wherever the wind takes it, so the smoke is drawn as what it is, a sheet of constant mass: thin where it is stretched,
 * bright where it folds. a cell drawn out past a few cells of the chamber is no longer a sheet to the eye and is haze. */
static void smoke(Light *L, int32_t from, int32_t n, const float focus, const Stick *k, float sharp) {
    const CavityLens *l = &L->lens;
    const float mass = MASS * l->F * l->F / 65536.f, cell = l->F * (1.f / 64.f), sheet2 = SHEET / 64.f, least = fmax_(sharp, 1.f);
    float top[3]; for (int c = 0; c < 3; c++) top[c] = k->at[c] + k->s->axis[c] * (k->burn + fmax_(k->ash - 0.45f * k->r, 0.f));
    const Spot A = spot(l, k->at), B = spot(l, top);
    const float sx = B.x - A.x, sy = B.y - A.y, sl = 1.f / fmax_(sx * sx + sy * sy, 1.f), ra = k->r * l->F * A.iz, rb = k->r * l->F * B.iz;
    /* whether a place on the glass lies on the cigarette, whose coal end is cut straight */
#define ON(X, Y) (((X) - A.x) * sx * sl + ((Y) - A.y) * sy * sl)
#define OFF(X, Y) (((X) - A.x) * sy - ((Y) - A.y) * sx)
#define HIDDEN(X, Y) (ON(X, Y) > 0.f && ON(X, Y) < 1.f && OFF(X, Y) * OFF(X, Y) * sl < (ra + (rb - ra) * ON(X, Y)) * (ra + (rb - ra) * ON(X, Y)))
    for (int32_t i = from; i < n; i++) {
        if (L->age[i] < 0.f || L->iz[i] <= 0.f) continue;
        const int breath = L->age[i] >= (float)SMOKE_BREATH;
        const float age = breath ? L->age[i] - (float)SMOKE_BREATH : L->age[i], iz = L->iz[i];
        const float m = mass * iz * iz * (breath ? 0.70f * smooth(0.f, 5.f, age) : smooth(0.f, 40.f, age));
        if (m <= 0.f) continue;
        /* what stands behind the paper is not seen */
        const float along = clamp01(((L->px[i] - A.x) * sx + (L->py[i] - A.y) * sy) * sl), offx = L->px[i] - A.x - along * sx, offy = L->py[i] - A.y - along * sy, girth = ra + (rb - ra) * along + 24.f;
        const int behind = offx * offx + offy * offy < girth * girth && iz < A.iz + (B.iz - A.iz) * along;
        const float blur = APERTURE * l->F * fmax_(iz - focus, focus - iz), thick = fmax_(THICK * __builtin_sqrtf(age) * cell * iz, blur);
        float haze = 1.f;
        if (i + 34 < n && L->age[i + 13] >= 0.f && L->age[i + 21] >= 0.f && L->age[i + 34] >= 0.f && L->iz[i + 13] > 0.f && L->iz[i + 21] > 0.f && L->iz[i + 34] > 0.f) {
            const int32_t a = i + 13, b = i + 21, c = i + 34;
#define SPAN(p, q) ((L->qx[p] - L->qx[q]) * (L->qx[p] - L->qx[q]) + (L->qy[p] - L->qy[q]) * (L->qy[p] - L->qy[q]) + (L->qz[p] - L->qz[q]) * (L->qz[p] - L->qz[q]))
            const float far_ = __builtin_sqrtf(fmax_(fmax_(SPAN(a, i), SPAN(b, i)), fmax_(SPAN(c, a), SPAN(c, b))));
#undef SPAN
            haze = breath && age < (float)(SMOKE_WAY + 20) ? smooth(3.f * sheet2, 5.f * sheet2, far_) : smooth(sheet2, sheet2 * 1.8f, far_);
            if (breath) { const float least_ = 0.90f - 0.62f * smooth((float)SMOKE_WAY - 8.f, (float)SMOKE_WAY + 40.f, age); if (haze < least_) haze = least_; }
            if (haze < 0.999f) {
                const float x0 = L->px[i], y0 = L->py[i], ux = L->px[a] - x0, uy = L->py[a] - y0, vx = L->px[b] - x0, vy = L->py[b] - y0;
                const float wx = L->px[c] - L->px[a] - vx, wy = L->py[c] - L->py[a] - vy;
                const float e1 = __builtin_sqrtf(fmax_(ux * ux + uy * uy, (ux + wx) * (ux + wx) + (uy + wy) * (uy + wy))), e2 = __builtin_sqrtf(fmax_(vx * vx + vy * vy, (vx + wx) * (vx + wx) + (vy + wy) * (vy + wy)));
                const Width w = width_of(fmax_(fmax_(thick, 0.6f * least), fmax_(e1, e2) * (0.62f / 12.f)));
                const float ymin = fmin_(fmin_(y0, L->py[a]), fmin_(L->py[b], L->py[c])), ymax = fmax_(fmax_(y0, L->py[a]), fmax_(L->py[b], L->py[c]));
                f4 lit = f4_set(0.f); int have = 0;
                for (int pass = 0; pass < 2; pass++) {
                    const float part = pass ? w.b : w.a;
                    Plane *p = &L->lv[w.l + pass];
                    if (part <= 0.f || !reads(p, ymin, ymax)) continue;
                    if (!have) { lit = (L->lit[i] + L->lit[a] + L->lit[b] + L->lit[c]) * f4_set(0.25f); have = 1; }
                    const float inv = 1.f / (1.45f * fmax_(least, 1.f / p->inv));
                    int32_t k1 = (int32_t)(e1 * inv) + 1, k2 = (int32_t)(e2 * inv) + 1;
                    if (k1 > 32) k1 = 32;
                    if (k2 > 32) k2 = 32;
                    const float f1 = 1.f / (float)k1, f2 = 1.f / (float)k2;
                    const f4 o = lit * f4_set(part * m * (1.f - haze) * f1 * f2);
                    for (int32_t q = 0; q < k2; q++) {
                        const float v = ((float)q + 0.5f) * f2, ax = x0 + v * vx, ay = y0 + v * vy, tx = ux + v * wx, ty = uy + v * wy;
                        for (int32_t r = 0; r < k1; r++) { const float u = ((float)r + 0.5f) * f1, X = ax + u * tx, Y = ay + u * ty; if (!behind || !HIDDEN(X, Y)) lay(p, X, Y, o); }
                    }
                }
            }
        }
        if (haze > 0.001f) {
            float hx = L->px[i], hy = L->py[i], wide = fmin_(fmax_(SPREAD * L->gap[i], 0.45f), 4.5f) * cell * iz;
            if (breath && i + 17 < n && L->age[i + 17] >= (float)SMOKE_BREATH && L->iz[i + 17] > 0.f) {      /* i + 17 stands across the ring: the breath between them */
                const float qx = L->px[i + 17] - hx, qy = L->py[i + 17] - hy, d2 = qx * qx + qy * qy, most = 0.26f * l->F * iz;
                if (d2 < most * most) { const uint32_t h = (uint32_t)i * UINT32_C(2654435761); const float at = 0.5f + (h & 1u << 14 ? 0.46f : -0.46f) * __builtin_sqrtf((float)(h >> 16 & 1023u) * (1.f / 1023.f)); hx += at * qx; hy += at * qy; wide = fmax_(wide * 0.7f, (0.150f - 0.07f * smooth((float)SMOKE_WAY - 8.f, (float)SMOKE_WAY + 40.f, age)) * __builtin_sqrtf(d2)); }
            }
            const Width w = width_of(fmax_(2.2f * thick, wide));
            const f4 o = L->lit[i] * f4_set(m * haze);
            if (behind && HIDDEN(L->px[i], L->py[i])) continue;
            if (w.a > 0.f) lay(&L->lv[w.l], hx, hy, o * f4_set(w.a));
            if (w.b > 0.f) lay(&L->lv[w.l + 1], hx, hy, o * f4_set(w.b));
        }
    }
}
/* the smoke in the black gloss: a third of the parcels, three times each, on one coarse lattice */
static void smoke_below(Light *L, int32_t from, int32_t n) {
    const CavityLens *l = &L->lens;
    const float mass = 3.f * MASS * l->F * l->F / 65536.f, at = l->cy + l->F * 0.02f;
    for (int32_t i = from + 2 - (from + 2) % 3; i < n; i += 3) {
        if (L->age[i] < 0.f) continue;
        const float p[3] = { L->qx[i], L->qy[i], -L->qz[i] };
        const Spot q = spot(l, p);
        if (q.iz <= 0.f || q.y < at) continue;
        lay(&L->mir, q.x, q.y, L->lit[i] * f4_set(mass * q.iz * q.iz * smooth(1.f, 46.f, L->age[i])));
    }
}

/* ── the frame ─────────────────────────────────────────────────────────────────────────────────── */

typedef struct { float x, y, rx, ry; f4 c; float ball, salt; int over; } Sprite;     /* ball: 1 shaded as a grain, 0 flat */
static int32_t sprites(const Light *L, const SmokeSight *s, const Stick *k, Sprite *o) {
    const CavityLens *l = &L->lens;
    int32_t n = 0;
    const Spot base = spot(l, k->at);
    for (int32_t i = 0; i < s->flakes; i++) {
        const float *f = s->flake[i], size = (float)(int32_t)f[3], heat = f[3] - size, r = size * (1.f / 65536.f);
        const Spot q = spot(l, f);
        if (q.iz <= 0.f) continue;
        const float R = fmax_(r * l->F * q.iz, 0.45f), part = fmin_(r * l->F * q.iz / R, 1.f), b = beam_at(f), salt = (float)(i * 7 & 1023) * 0.37f, tone = 0.55f + 0.75f * volume[(i * 53) & 32767];
        const f4 grey = (rgb_(KEY_RGB, 0.30f * (0.08f + b)) + rgb_(LOW_RGB, 0.060f) + (f4){ 0.010f, 0.012f, 0.016f, 0.f }) * f4_set(part * tone), hot = rgb_(FIRE, 5.f * heat * heat * part);
        const float g[3] = { f[0], f[1], 0.f }, m[3] = { f[0], f[1], -f[2] };
        const Spot sh = spot(l, g), mi = spot(l, m);
        const float lift = f[2] / fmax_(r, 1e-6f), flat = clamp01(-l->ahead[2] * 1.6f + 0.12f);
        o[n++] = (Sprite){ sh.x, sh.y, R * (1.25f + 0.10f * lift), R * (1.25f + 0.10f * lift) * flat, { 0.f, 0.f, 0.f, 0.62f * part / (1.f + 0.12f * lift * lift) }, 0.f, 0.f, base.iz < sh.iz };
        o[n++] = (Sprite){ mi.x, mi.y, R, R, (grey + hot) * f4_set(0.30f / (1.f + 0.02f * lift)) + (f4){ 0.f, 0.f, 0.f, 0.f }, 1.f, salt, base.iz < mi.iz };
        o[n++] = (Sprite){ q.x, q.y, R, R, grey + hot + (f4){ 0.f, 0.f, 0.f, part }, 1.f, salt, base.iz < q.iz };
    }
    return n;
}
static void blend(f4 *row, int32_t w, float y, const Sprite *s, int32_t *lo, int32_t *hi) {
    const float dy = (y - s->y) / s->ry, soft = 1.f / s->rx;
    if (dy * dy >= (1.24f + soft) * (1.24f + soft)) return;
    int32_t a = (int32_t)fmax_(s->x - s->rx * 1.24f - 1.5f, 0.f), b = (int32_t)fmin_(s->x + s->rx * 1.24f + 2.5f, (float)w);
    for (int32_t x = a; x < b; x++) {
        const float dx = ((float)x + 0.5f - s->x) / s->rx, r2 = dx * dx + dy * dy, r = __builtin_sqrtf(r2);
        float cov = clamp01(1.f - r2), shade = 1.f;
        if (s->ball > 0.f) {
            const float n = s->rx > 1.2f ? mottle(dx * 1.5f + s->salt, dy * 1.5f, s->salt * 0.7f) : 0.4f, g = s->rx > 2.f ? mottle(dx * 3.6f, dy * 3.6f + s->salt, 9.f) : 0.5f;
            cov = clamp01((0.62f + 0.62f * n - r) * s->rx + 0.5f);
            shade = fmax_((0.62f - 0.40f * dx - 0.46f * dy) * (0.30f + 1.25f * g) * (0.55f + 0.9f * n), 0.05f);
        }
        if (cov <= 0.f) continue;
        const f4 c = s->c * (f4){ shade, shade, shade, 1.f } * f4_set(cov);
        row[x] = row[x] * f4_set(1.f - c[3]) + (f4){ c[0], c[1], c[2], 0.f };
    }
    if (a < *lo) *lo = a;
    if (b > *hi) *hi = b;
}

/* the observers of a row that would change, in runs. what the glass shows already is not asked again. */
static uint32_t settle(const Light *L, int32_t y, int32_t a, int32_t b) {
    const uint8_t *shown = ll_framebuffer() + (uint64_t)(uint32_t)ll_settled_row((uint32_t)y) * (uint64_t)(uint32_t)L->w * 4u;
    uint32_t moved = 0;
    int32_t from = -1, to = 0;
    for (int32_t x = a; x < b; x += 4) {
        if (x + 4 <= L->w) {
            const i4 w = i4_load((const int32_t *)(const void *)(L->line + x)), s = i4_load((const int32_t *)(const void *)(shown + 4 * (int64_t)x));
            if (!i4_any((((w >> 2) & 0xff) | ((w >> 4) & 0xff00) | ((w >> 6) & 0xff0000) | i4_set((int32_t)0xff000000u)) ^ s)) continue;
        }
        if (from >= 0 && x - to > 28) { moved += ll_settle_run((uint32_t)from, (uint32_t)y, (uint32_t)(to - from), L->line + from); from = -1; }
        if (from < 0) from = x;
        to = x + 4;
    }
    if (from >= 0) moved += ll_settle_run((uint32_t)from, (uint32_t)y, (uint32_t)((to > L->w ? L->w : to) - from), L->line + from);
    return moved;
}

/* the coal's own light in the lens. it is smooth, so the room's nodes carry it: those it left are the room again, those it
 * reaches are lit. */
static void glow(Light *L, const Spot *coal, float R, float reach, float bare, float fire, int fresh) {
    const int32_t rw = L->rw, box[4] = { (int32_t)fmax_((coal->x - reach) * 0.25f, 0.f), (int32_t)fmax_((coal->y - reach) * 0.25f, 0.f), (int32_t)fmin_((coal->x + reach) * 0.25f + 3.f, (float)rw), (int32_t)fmin_((coal->y + reach) * 0.25f + 3.f, (float)L->rh) };
    const float g0 = 1.f / fmax_(R * R * 0.55f, 0.5f), far2 = 1.f / (reach * reach);
    for (int32_t j = 0; j < L->rh; j++) {
        if (!L->room_need[j]) continue;
        const int64_t at = (int64_t)j * rw;
        const int32_t a = fresh ? 0 : L->lit_box[0], b = fresh ? rw : L->lit_box[2];
        if ((fresh || (j >= L->lit_box[1] && j < L->lit_box[3])) && a < b) { __builtin_memcpy(L->warm + at + a, L->room + at + a, (size_t)(b - a) * 16u); __builtin_memcpy(L->shown + at + a, L->coded + at + a, (size_t)(b - a) * 16u); }
        if (j < box[1] || j >= box[3]) continue;
        const float dy = (float)(4 * j) - 1.5f - coal->y;
        for (int32_t i = box[0]; i < box[2]; i++) {
            const float dx = (float)(4 * i) - 1.5f - coal->x, d2 = dx * dx + dy * dy, edge = 1.f - d2 * far2;
            if (edge <= 0.f) continue;
            const float q = 1.f / (1.f + d2 * g0), g = (q * q * 0.17f * bare + 0.012f / (1.f + d2 * g0 * 0.05f)) * edge * edge * fire;
            const f4 v = L->room[at + i] + (f4){ FIRE[0] * g, FIRE[1] * g, FIRE[2] * 1.2f * g, 0.f };
            L->warm[at + i] = v; L->shown[at + i] = code_of(v);
        }
    }
    for (int e = 0; e < 4; e++) L->lit_box[e] = box[e];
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
uint32_t smoke_light_frame(void *mem, const SmokeSight *a, const SmokeSight *b, float between, const CavityLens *lens) {
    static Sprite sprite[3 * SMOKE_FLAKES];
    Light *L = (Light *)mem;
    const int moved_lens = !L->seen || !same_lens(&L->lens, lens), fresh = moved_lens || L->still != b->still;
    L->lens = *lens; L->seen = 1;
    const CavityLens *l = &L->lens;
    Stick k; k.s = b; k.r = (float)SMOKE_RADIUS / SMOKE_WX; k.burn = b->length; k.ash = b->ash; k.filter = k.r * 6.4f;
    k.tall = fmax_(k.ash / k.r, 0.05f);
    for (int c = 0; c < 3; c++) { k.at[c] = b->foot[c]; k.lean[c] = b->bend[c] / k.r; }
    TIME_FROM;
    if (fresh) { room(L, &k); L->still = b->still; }
    TIME(0);
    const int32_t was[4] = { L->body_box[0], L->body_box[1], L->body_box[2], L->body_box[3] };
    if (fresh) {
        for (int32_t y = was[1]; y < was[3]; y++) if (L->row[y] >= 0) __builtin_memset(L->body + (int64_t)L->row[y] * L->w + was[0], 0, (size_t)(was[2] - was[0]) * 16u);
        body(L, &k, 0);
        L->drawn = b->fire;
    } else if ((b->date & 3) == 0 || (b->fire - L->drawn) * (b->fire - L->drawn) > 0.0025f * L->drawn * L->drawn || L->salt != b->salt) { body(L, &k, 1); L->drawn = b->fire; }
    L->salt = b->salt;
    TIME(1);
    for (int v = 0; v < LEVELS; v++) wipe(&L->lv[v]);
    wipe(&L->mir);
    const int32_t from = a->from < b->from ? a->from : b->from, n = a->n > b->n ? a->n : b->n;
    const Spot coal = spot(l, b->tip);
    const float focus = 1.f / l->dist + (coal.iz - 1.f / l->dist) * b->pull;                  /* a pull draws the focus to the coal */
    TIME(2);
    if (n > from) { lamps(L, b); TIME(3); parcels(L, a, b, between, from, n); TIME(4); smoke(L, from, n, focus, &k, (float)L->w * (1.f / 1600.f)); if (l->ahead[2] < 0.2f) smoke_below(L, from, n); TIME(5); }
    gather(L);
    TIME(6);
    static int32_t head[260], link_[8 * SMOKE_FLAKES][2];
    const int32_t ns = sprites(L, b, &k, sprite);
    int32_t links = 0;
    for (int32_t i = 0; i < 260; i++) head[i] = -1;
    for (int32_t i = ns - 1; i >= 0; i--) {                                                   /* the last laid comes first off the list, so each row meets them in order */
        const float up = sprite[i].y - sprite[i].ry * 1.24f - 2.f, dn_ = sprite[i].y + sprite[i].ry * 1.24f + 2.f;
        for (int32_t q = up < 0.f ? 0 : (int32_t)up >> 5; q <= (dn_ < 0.f ? -1 : (int32_t)fmin_(dn_, (float)(L->h - 1)) >> 5) && links < 8 * SMOKE_FLAKES; q++) { link_[links][0] = i; link_[links][1] = head[q]; head[q] = links++; }
    }
#define EACH(i) for (int32_t q_ = head[y >> 5], i; q_ >= 0 && ((i = link_[q_][0]), 1); q_ = link_[q_][1])

    const float R = k.r * l->F * coal.iz, reach = R * (9.f + 5.f * b->fire);
    const f4 one = f4_set(1.f), zero = f4_set(0.f), kd = f4_set(-1.4426950f), tiny = f4_set(1e-4f);
    const Plane *p0 = &L->lv[0], *mi = &L->mir;
    const int32_t lw[4] = { L->lit_box[0], L->lit_box[1], L->lit_box[2], L->lit_box[3] };
    glow(L, &coal, R, reach, clamp01(0.75f - 0.9f * dot(b->axis, l->ahead)), b->fire, fresh);     /* as much of it as faces the lens */
    int32_t lb[4]; for (int e = 0; e < 4; e++) lb[e] = e < 2 ? (lw[e] < L->lit_box[e] ? lw[e] : L->lit_box[e]) : (lw[e] > L->lit_box[e] ? lw[e] : L->lit_box[e]);
    uint32_t moved = 0;
    for (int32_t y = 0; y < L->h; y++) {
        const int32_t r = L->row[y];
        if (r < 0) continue;
        const float v = (float)y + 0.5f;
        /* the smoke of this row */
        int32_t lo = p0->w, hi = 0;
        f4 *acc = L->acc;
        weave(&L->lv[1], y + RIM, acc, p0->w, &lo, &hi);
        if (p0->lo[y + RIM] < p0->hi[y + RIM]) {
            const f4 *q = p0->c + (int64_t)p0->slot[y + RIM] * p0->stride;
            for (int32_t x = p0->lo[y + RIM]; x < p0->hi[y + RIM]; x++) acc[x] += q[x];
            if (p0->lo[y + RIM] < lo) lo = p0->lo[y + RIM];
            if (p0->hi[y + RIM] > hi) hi = p0->hi[y + RIM];
        }
        const int32_t alo = lo, ahi = hi;
        int32_t sa = lo - RIM, sb = hi - RIM;                                                    /* columns this frame touches */
        if (sa < 0) sa = 0;
        if (sb > L->w) sb = L->w;
        if (y >= L->body_box[1] && y < L->body_box[3]) { if (L->body_box[0] < sa) sa = L->body_box[0]; if (L->body_box[2] > sb) sb = L->body_box[2]; }
        /* the mirrored smoke, on its own lattice */
        const int32_t mr = (y >> MIRROR) + RIM;
        const int mirrored = mr < mi->h && mi->lo[mr] < mi->hi[mr];
        if (mirrored) { const int32_t x0 = (mi->lo[mr] - RIM - 1) << MIRROR, x1 = (mi->hi[mr] - RIM + 1) << MIRROR; if (x0 < sa) sa = x0 < 0 ? 0 : x0; if (x1 > sb) sb = x1 > L->w ? L->w : x1; }
        EACH(i) if (sprite[i].y - sprite[i].ry * 1.24f - 1.5f < v && sprite[i].y + sprite[i].ry * 1.24f + 1.5f > v) {
            const int32_t x0 = (int32_t)fmax_(sprite[i].x - sprite[i].rx * 1.24f - 2.f, 0.f), x1 = (int32_t)fmin_(sprite[i].x + sprite[i].rx * 1.24f + 3.f, (float)L->w);
            if (x0 < x1) { if (x0 < sa) sa = x0; if (x1 > sb) sb = x1; }
        }
        const int32_t ta = sa, tb = sb;
        if (L->was_lo[y] < sa) sa = L->was_lo[y];
        if (L->was_hi[y] > sb) sb = L->was_hi[y];
        L->was_lo[y] = ta; L->was_hi[y] = tb;
        if (y >= 4 * lb[1] - 4 && y < 4 * lb[3]) { const int32_t x0 = 4 * lb[0] - 4 < 0 ? 0 : 4 * lb[0] - 4, x1 = 4 * lb[2] > L->w ? L->w : 4 * lb[2]; if (x0 < x1) { if (x0 < sa) sa = x0; if (x1 > sb) sb = x1; } }
        if (fresh) { sa = 0; sb = L->w; }
        sa &= ~3; sb = (sb + 3) & ~3;
        if (sa >= sb) continue;

        /* where only the room is seen its nodes are woven as they are shown */
        const int32_t ia = (ta > sb ? sb : ta < sa ? sa : ta) & ~3, ib = ((tb > sb ? sb : tb < ia ? ia : tb) + 3) & ~3;
        const float grain_y = (float)y * 0.00583715f;
        if (ia > sa || ib < sb) {
            const int32_t j = (y + 2) >> 2; const float t = ((float)((y + 2) & 3) + 0.5f) * 0.25f;
            const f4 *p = L->shown + (int64_t)j * L->rw, *q = p + L->rw;
            for (int side = 0; side < 2; side++) {
                const int32_t x0 = side ? ib : sa, x1 = side ? sb : ia;
                if (x0 >= x1) continue;
                f4 A = p[x0 >> 2] + (q[x0 >> 2] - p[x0 >> 2]) * f4_set(t), B = p[(x0 >> 2) + 1] + (q[(x0 >> 2) + 1] - p[(x0 >> 2) + 1]) * f4_set(t);
                for (int32_t x = x0; x < x1; x += 4) {
                    const int32_t i = (x >> 2) + 2;
                    const f4 C = p[i] + (q[i] - p[i]) * f4_set(t), d = (B - A) * f4_set(0.25f), e = (C - B) * f4_set(0.25f);
                    const f4 r0 = A + d * f4_set(2.5f), r1 = r0 + d, r2 = B + e * f4_set(0.5f), r3 = r2 + e;
                    const f4 xs = { (float)x, (float)(x + 1), (float)(x + 2), (float)(x + 3) };
                    f4 g = xs * f4_set(0.06711056f) + f4_set(grain_y); g = g - f4_from(i4_from(g)); g = g * f4_set(52.9829189f); g = g - f4_from(i4_from(g));
                    const i4 a0 = i4_from(r0 + f4_set(g[0])), a1 = i4_from(r1 + f4_set(g[1])), a2 = i4_from(r2 + f4_set(g[2])), a3 = i4_from(r3 + f4_set(g[3]));
                    const i4 k0 = __builtin_shufflevector(a0, a1, 0, 4, 1, 5), k1 = __builtin_shufflevector(a2, a3, 0, 4, 1, 5), k2 = __builtin_shufflevector(a0, a1, 2, 6, 3, 7), k3 = __builtin_shufflevector(a2, a3, 2, 6, 3, 7);
                    const i4 R_ = __builtin_shufflevector(k0, k1, 0, 1, 4, 5), G_ = __builtin_shufflevector(k0, k1, 2, 3, 6, 7), B_ = __builtin_shufflevector(k2, k3, 0, 1, 4, 5);
                    const i4 word = ((R_ << 2) | (R_ >> 6)) | (((G_ << 2) | (G_ >> 6)) << 10) | (((B_ << 2) | (B_ >> 6)) << 20);
                    __builtin_memcpy(L->line + x, &word, 16);
                    A = B; B = C;
                }
            }
        }
        const int32_t fa = sa, fb = sb;
        sa = ia; sb = ib;
        /* the still room, woven from its nodes */
        f4 *row = L->px_row;
        {
            const int32_t j = (y + 2) >> 2; const float t = ((float)((y + 2) & 3) + 0.5f) * 0.25f;
            const f4 *p = L->warm + (int64_t)j * L->rw, *q = p + L->rw;
            f4 *w = L->room_row;
            for (int32_t i = sa >> 2; i <= (sb >> 2) + 1 && i < L->rw; i++) w[i] = p[i] + (q[i] - p[i]) * f4_set(t);
            for (int32_t x = sa; x < sb; x += 4) {
                const int32_t i = x >> 2;
                const f4 A = w[i], B = w[i + 1], C = w[i + 2], d = (B - A) * f4_set(0.25f), e = (C - B) * f4_set(0.25f);
                row[x] = A + d * f4_set(2.5f); row[x + 1] = A + d * f4_set(3.5f); row[x + 2] = B + e * f4_set(0.5f); row[x + 3] = B + e * f4_set(1.5f);
            }
        }
        if (mirrored) {
            const float fy = v / (float)(1 << MIRROR) + (float)RIM - 0.5f; const int32_t j = (int32_t)fy; const float t = fy - (float)j;
            const f4 *p = mi->c + (int64_t)j * mi->stride, *q = mi->c + (int64_t)(j + 1 < mi->h ? j + 1 : j) * mi->stride;
            for (int32_t x = sa; x < sb; x++) {
                const float w = row[x][3];
                if (w <= 0.f) continue;
                const float fx = ((float)x + 0.5f) / (float)(1 << MIRROR) + (float)RIM - 0.5f; const int32_t i = (int32_t)fx; const f4 u = f4_set(fx - (float)i);
                const f4 A = p[i] + (p[i + 1] - p[i]) * u, B = q[i] + (q[i + 1] - q[i]) * u, D = A + (B - A) * f4_set(t);
                const float in = 1.f / (1.f + D[0]);
                row[x] += (f4){ D[1], D[2], D[3], 0.f } * f4_set(in * w);
            }
        }
        EACH(i) if (!sprite[i].over) blend(row, L->w, v, &sprite[i], &lo, &hi);
        if (y >= L->body_box[1] && y < L->body_box[3]) {
            const f4 *s = L->body + (int64_t)r * L->w;
            for (int32_t x = L->body_box[0]; x < L->body_box[2]; x++) row[x] = row[x] * f4_set(1.f - s[x][3]) + s[x];
        }
        EACH(i) if (sprite[i].over) blend(row, L->w, v, &sprite[i], &lo, &hi);

        for (int32_t x = sa; x < sb; x += 4) {
            const f4 A = row[x], B = row[x + 1], C = row[x + 2], D = row[x + 3];
            const f4 t0 = __builtin_shufflevector(A, B, 0, 4, 1, 5), t1 = __builtin_shufflevector(C, D, 0, 4, 1, 5), t2 = __builtin_shufflevector(A, B, 2, 6, 3, 7), t3 = __builtin_shufflevector(C, D, 2, 6, 3, 7);
            f4 c[3] = { __builtin_shufflevector(t0, t1, 0, 1, 4, 5), __builtin_shufflevector(t0, t1, 2, 3, 6, 7), __builtin_shufflevector(t2, t3, 0, 1, 4, 5) };
            const int32_t q = x + RIM;
            if (q + 4 > alo && q < ahi) {
                const f4 a0 = acc[q], a1 = acc[q + 1], a2 = acc[q + 2], a3 = acc[q + 3];
                const f4 s0 = __builtin_shufflevector(a0, a1, 0, 4, 1, 5), s1 = __builtin_shufflevector(a2, a3, 0, 4, 1, 5), s2 = __builtin_shufflevector(a0, a1, 2, 6, 3, 7), s3 = __builtin_shufflevector(a2, a3, 2, 6, 3, 7);
                const f4 m = __builtin_shufflevector(s0, s1, 0, 1, 4, 5), T = f4_exp2n(m * kd), in = (one - T) / (m + tiny);
                c[0] = c[0] * T + __builtin_shufflevector(s0, s1, 2, 3, 6, 7) * in; c[1] = c[1] * T + __builtin_shufflevector(s2, s3, 0, 1, 4, 5) * in; c[2] = c[2] * T + __builtin_shufflevector(s2, s3, 2, 3, 6, 7) * in;
            }
            const f4 xs = { (float)x, (float)(x + 1), (float)(x + 2), (float)(x + 3) };
            /* a still grain below one step carries what falls between */
            f4 g = xs * f4_set(0.06711056f) + f4_set(grain_y); g = g - f4_from(i4_from(g)); g = g * f4_set(52.9829189f); g = g - f4_from(i4_from(g));
            i4 word = i4_set(0);
            for (int e = 0; e < 3; e++) {
                const i4 z = i4_max(i4_min(i4_from(code_of(c[e]) + g), i4_set(255)), i4_set(0));
                word |= ((z << 2) | (z >> 6)) << (10 * e);
            }
            __builtin_memcpy(L->line + x, &word, 16);
        }
        for (int32_t x = alo; x < ahi; x++) acc[x] = zero;
        moved += settle(L, y, fa, fb);
    }
    TIME(7);
    return moved;
}
