/* smoke_light.c: what an observer of the chamber sees.
 *
 * one query answers one device pixel. the smoke reaches it as three sums over the parcels on its line of sight: how much,
 * how much of the key light, how much of the ember. each parcel is laid once on the lattice whose cell it spans, with the
 * same quadratic spline the law uses, and the lattices are gathered from the coarsest down to the device pixel. the light
 * a parcel holds is read from the shadow the smoke throws on itself.
 *
 * the query is single precision with contraction off: the same bits on every build. nothing it computes enters the law. */
#include "smoke.h"
#include "smoke_light.h"
#include "cavity_vec.h"
#include "liquidlight_core.h"

#define FN static inline __attribute__((unused))
enum { LEVELS = 6, CH = 3, SHX = 32, SHY = 32, SHZ = 64 };

typedef struct { int32_t w, h, stride; float *c[CH]; uint8_t *need; } Plane;

typedef struct {
    int32_t w, h, lane, lanes, stripe;
    float   s, cx, cy, dist;                  /* pixels a chamber width, centre, camera distance in widths */
    int32_t x0, rw;                           /* columns the chamber can reach at any turn */
    float   turn_c, turn_s; int32_t turn;     /* the chamber about its long axis, 1/1024 of a right angle */
    Plane   lv[LEVELS];
    float  *bg[3];                            /* the still room, own rows */
    int32_t *row;                             /* own row -> local, or -1 */
    int32_t bg_turn, bg_ready;
    int32_t burnt_y0, burnt_y1;
    float   shade[(SHZ + 2) * (SHY + 2) * (SHX + 2)];
    float   rho[SHZ * SHY * SHX];
    uint32_t line[8192];
    float   lr[8192], lg[8192], lb[8192];
    float   lid[8192], sill[8192];            /* the silhouette of the panes, a column each */
    int32_t hull_turn;
    /* every parcel as the camera has it: place on the surface, place in the chamber in cells, light, gap to its neighbours */
    float   px[SMOKE_N], py[SMOKE_N], qx[SMOKE_N], qy[SMOKE_N], qz[SMOKE_N], lit[SMOKE_N], warm[SMOKE_N], gap[SMOKE_N], near[SMOKE_N];
} Light;

FN uint64_t up16(uint64_t v) { return (v + 15u) & ~UINT64_C(15); }
FN float fmin_(float a, float b) { return a < b ? a : b; }
FN float fmax_(float a, float b) { return a > b ? a : b; }
FN float clamp01(float a) { return fmin_(fmax_(a, 0.f), 1.f); }
FN float smooth(float a, float b, float x) { const float t = clamp01((x - a) / (b - a)); return t * t * (3.f - 2.f * t); }

static void frame_of(Light *L, int32_t w, int32_t h) {
    const float byh = (float)h * 0.875f / 2.09f, byw = (float)w * 0.84f;
    L->dist = 12.f; L->s = fmin_(byh, byw);
    L->cx = (float)w * 0.5f; L->cy = (float)h * 0.03f + (float)h * 0.875f * 0.5f;
    if (byw < byh) L->cy = (float)h * 0.415f;
    L->rw = ((int32_t)(L->s * 1.52f) + 15) & ~15;
    L->x0 = (int32_t)L->cx - L->rw / 2;
}

uint64_t smoke_light_bytes(int32_t w, int32_t h, int32_t lane, int32_t lanes, int32_t stripe) {
    Light t; t.w = w; t.h = h; frame_of(&t, w, h);
    int32_t own = 0;
    for (int32_t y = 0; y < h; y++) own += (y / stripe) % lanes == lane;
    uint64_t b = up16(sizeof(Light)) + up16((uint64_t)h * 4u) + 3u * up16((uint64_t)own * (uint64_t)w * 4u);
    for (int v = 0; v < LEVELS; v++) {
        const uint64_t lw = (uint64_t)(((t.rw >> v) + 11) & ~3), lh = v ? (uint64_t)((h >> v) + 4) : (uint64_t)own;
        b += CH * up16(lw * lh * 4u) + up16((uint64_t)(h >> v) + 8u);
    }
    return b;
}

int32_t smoke_light_mount(void *mem, int32_t w, int32_t h, int32_t lane, int32_t lanes, int32_t stripe) {
    Light *L = (Light *)mem;
    uint8_t *at = (uint8_t *)mem + up16(sizeof(Light));
    if (w > 8192) return -1;
    for (uint32_t i = 0; i < sizeof(Light); i++) ((uint8_t *)mem)[i] = 0;
    L->w = w; L->h = h; L->lane = lane; L->lanes = lanes; L->stripe = stripe;
    frame_of(L, w, h);
    L->turn_c = 1.f; L->turn_s = 0.f; L->bg_turn = INT32_MIN; L->hull_turn = INT32_MIN;
    L->row = (int32_t *)(void *)at; at += up16((uint64_t)h * 4u);
    int32_t own = 0;
    for (int32_t y = 0; y < h; y++) L->row[y] = (y / stripe) % lanes == lane ? own++ : -1;
    for (int c = 0; c < 3; c++) { L->bg[c] = (float *)(void *)at; at += up16((uint64_t)own * (uint64_t)w * 4u); }
    for (int v = 0; v < LEVELS; v++) {
        Plane *p = &L->lv[v];
        p->w = L->rw >> v; p->stride = (p->w + 11) & ~3; p->h = v ? (h >> v) + 4 : h;
        const uint64_t rows = v ? (uint64_t)p->h : (uint64_t)own;
        for (int c = 0; c < CH; c++) { p->c[c] = (float *)(void *)at; at += up16((uint64_t)p->stride * rows * 4u); }
        p->need = at; at += up16((uint64_t)(h >> v) + 8u);
        for (int32_t y = 0; y < p->h; y++) p->need[y] = 0;
    }
    /* a row of a level is needed where the level below reads it, and at the quarter lattice where the floor mirrors it. */
    for (int32_t y = 0; y < h; y++) L->lv[0].need[y] = L->row[y] >= 0;
    for (int v = 1; v < LEVELS; v++) {
        Plane *p = &L->lv[v], *q = &L->lv[v - 1];
        for (int32_t y = 0; y < q->h; y++) if (q->need[y]) {
            const int32_t j = y >> 1, k = (y & 1) ? j + 1 : j - 1;
            if (j < p->h) p->need[j] = 1;
            if (k >= 0 && k < p->h) p->need[k] = 1;
        }
        if (v == 2) {
            const float floor_y = L->cy + L->s;
            for (int32_t y = 0; y < h; y++) {
                const float up = floor_y - ((float)y + 0.5f);
                const int32_t my = (int32_t)(floor_y + up) >> 2;
                if (L->row[y] >= 0 && up < 0.f && -up < SMOKE_MIRROR * L->s && my >= 0 && my < p->h) p->need[my] = 1;
            }
        }
    }
    return 0;
}

void smoke_light_turn(void *mem, int32_t turn1024) {
    Light *L = (Light *)mem;
    const float a = (float)turn1024 * (1.57079633f / 1024.f), a2 = a * a;
    L->turn = turn1024;
    L->turn_s = a * (1.f + a2 * (-0.16666667f + a2 * (0.0083333310f + a2 * (-0.00019840874f + a2 * 2.7525562e-6f))));
    L->turn_c = 1.f + a2 * (-0.5f + a2 * (0.041666638f + a2 * (-0.0013888378f + a2 * 2.4760495e-5f)));
}

void smoke_light_view(int32_t w, int32_t h, int32_t turn, float *s, float *cx, float *cy, float *c, float *n) {
    static Light t;
    frame_of(&t, w, h); smoke_light_turn(&t, turn);
    *s = t.s; *cx = t.cx; *cy = t.cy; *c = t.turn_c; *n = t.turn_s;
}

/* ── the still room ────────────────────────────────────────────────────────────────────────────── */

typedef struct { float x, y; } P2;
FN P2 project(const Light *L, float X, float Y, float Z) {      /* X, Y in [-1/2, 1/2], Z in [0, 2] */
    const float xr = X * L->turn_c - Y * L->turn_s, yr = X * L->turn_s + Y * L->turn_c;
    const float p = L->dist / (L->dist + yr);
    P2 o = { L->cx + L->s * xr * p, L->cy - L->s * (Z - 1.f) * p };
    return o;
}
FN float hypot_(float a, float b) { return __builtin_sqrtf(a * a + b * b); }

static void edge_add(Light *L, P2 a, P2 b, float width, float gain, const float rgb[3], float fade_a, float fade_b) {
    const float dx = b.x - a.x, dy = b.y - a.y, len2 = dx * dx + dy * dy;
    if (len2 < 1.f) return;
    const float inv = 1.f / len2, rim = width * 2.f + 1.5f;
    int32_t y0 = (int32_t)(fmin_(a.y, b.y) - rim), y1 = (int32_t)(fmax_(a.y, b.y) + rim) + 1;
    int32_t xa = (int32_t)(fmin_(a.x, b.x) - rim), xb = (int32_t)(fmax_(a.x, b.x) + rim) + 1;
    if (y0 < 0) y0 = 0;
    if (y1 > L->h) y1 = L->h;
    if (xa < 0) xa = 0;
    if (xb > L->w) xb = L->w;
    for (int32_t y = y0; y < y1; y++) {
        const int32_t r = L->row[y];
        if (r < 0) continue;
        for (int32_t x = xa; x < xb; x++) {
            const float px = (float)x + 0.5f - a.x, py = (float)y + 0.5f - a.y;
            const float u = clamp01((px * dx + py * dy) * inv), d = hypot_(px - u * dx, py - u * dy);
            const float k = clamp01(width + 0.5f - d) + 0.12f * clamp01(1.f - d / rim);
            if (k <= 0.f) continue;
            const float g = gain * k * (fade_a + (fade_b - fade_a) * u);
            const int64_t at = (int64_t)r * L->w + x;
            for (int c = 0; c < 3; c++) L->bg[c][at] += g * rgb[c];
        }
    }
}

static void room(Light *L) {
    const float W = (float)L->w, H = (float)L->h, S = L->s;
    const float floor_y = L->cy + S;                               /* where the chamber stands */
    for (int32_t y = 0; y < L->h; y++) {
        const int32_t r = L->row[y];
        if (r < 0) continue;
        float *o[3]; for (int c = 0; c < 3; c++) o[c] = L->bg[c] + (int64_t)r * L->w;
        const float v = ((float)y + 0.5f), up = (floor_y - v) / S;       /* 0 at the floor, 2 at the lid */
        for (int32_t x = 0; x < L->w; x++) {
            const float u = ((float)x + 0.5f - L->cx) / S;
            float a, b, c;
            if (up >= 0.f) {                                       /* the wall behind: a pool of cold light, high and to the left */
                const float px = u + 0.42f, py = (up - 1.45f) * 0.62f, q = 1.f / (1.f + 1.9f * (px * px + py * py));
                const float low = 1.f / (1.f + 26.f * up);
                a = 0.0032f + 0.0150f * q * q; b = 0.0042f + 0.0205f * q * q; c = 0.0066f + 0.0310f * q * q;
                a -= a * 0.55f * low; b -= b * 0.55f * low; c -= c * 0.5f * low;
            } else {                                               /* black glass: the wall again, dim, and gone toward the eye */
                const float d = -up, px = u + 0.42f, py = (d - 1.45f) * 0.62f, q = 1.f / (1.f + 1.9f * (px * px + py * py));
                const float f = 0.62f / (1.f + 9.f * d);
                a = (0.0016f + 0.0085f * q * q) * f; b = (0.0021f + 0.0115f * q * q) * f; c = (0.0034f + 0.0175f * q * q) * f;
            }
            const float e = clamp01(1.f - (((float)x + 0.5f) / W - 0.5f) * (((float)x + 0.5f) / W - 0.5f) * 1.5f - (v / H - 0.5f) * (v / H - 0.5f) * 0.9f);
            o[0][x] = a * e; o[1][x] = b * e; o[2][x] = c * e;
        }
    }
    static const float glass[3] = { 0.62f, 0.80f, 1.f };
    static const float C[4][2] = { { -0.5f, -0.5f }, { 0.5f, -0.5f }, { 0.5f, 0.5f }, { -0.5f, 0.5f } };
    const float lw = fmax_(0.55f, S * 0.0011f);
    for (int k = 0; k < 4; k++) {
        const float *a = C[k], *b = C[(k + 1) & 3];
        const float ya = a[0] * L->turn_s + a[1] * L->turn_c, yb = b[0] * L->turn_s + b[1] * L->turn_c;
        const float near_a = 0.5f - 0.5f * ya * 1.41f, near_m = 0.5f - 0.25f * (ya + yb) * 1.41f;
        const float side = (a[0] * L->turn_c - a[1] * L->turn_s) < 0.f ? 1.f : 0.62f;       /* the light stands on the left */
        edge_add(L, project(L, a[0], a[1], 0.f), project(L, a[0], a[1], 2.f), lw, (0.020f + 0.105f * near_a) * side, glass, 0.55f, 1.f);
        edge_add(L, project(L, a[0], a[1], 2.f), project(L, b[0], b[1], 2.f), lw, 0.030f + 0.075f * near_m, glass, 1.f, 1.f);
        edge_add(L, project(L, a[0], a[1], 0.f), project(L, b[0], b[1], 0.f), lw, 0.020f + 0.045f * near_m, glass, 1.f, 1.f);
        P2 p = project(L, a[0], a[1], 0.f), q = project(L, a[0], a[1], 0.22f); q.y = 2.f * p.y - q.y;
        edge_add(L, p, q, lw, (0.008f + 0.035f * near_a) * side, glass, 1.f, 0.f);          /* its foot in the black glass */
    }
    /* the softbox on the near pane: a sheen that has no edge */
    const float nx = -L->turn_s, facing = clamp01(1.f - nx * nx * 1.6f);
    const P2 lo = project(L, -0.47f, -0.5f, 0.06f), hi = project(L, -0.12f, -0.5f, 1.94f);
    for (int32_t y = (int32_t)fmax_(hi.y, 0.f); y < (int32_t)fmin_(lo.y, H); y++) {
        const int32_t r = L->row[y];
        if (r < 0) continue;
        const float v = ((float)y - hi.y) / (lo.y - hi.y), k = facing * 0.0052f * smooth(0.f, 0.22f, v) * smooth(1.f, 0.30f, v);
        for (int32_t x = (int32_t)fmax_(lo.x, 0.f); x < (int32_t)fmin_(hi.x, W); x++) {
            const float q = 2.f * ((float)x + 0.5f - lo.x) / (hi.x - lo.x) - 1.f, e = clamp01(1.f - q * q), g = k * e * e;
            const int64_t at = (int64_t)r * L->w + x;
            for (int c = 0; c < 3; c++) L->bg[c][at] += g * glass[c];
        }
    }
    L->bg_turn = L->turn;
}

/* ── the shadow the smoke throws on itself ─────────────────────────────────────────────────────── */

#define SH(i, j, k) (((k) + 1) * (SHY + 2) * (SHX + 2) + ((j) + 1) * (SHX + 2) + (i) + 1)
static void shadow(Light *L, const SmokeSight *see) {
    /* the key comes from behind, high on the left; the chamber turns under it */
    const float rx = 0.50f, ry = -0.62f;                            /* cells of travel for each cell down, in the room */
    const float ddx = rx * L->turn_c + ry * L->turn_s, ddy = -rx * L->turn_s + ry * L->turn_c;
    const float path = __builtin_sqrtf(1.f + ddx * ddx + ddy * ddy);
    for (int k = 0; k < SHZ + 2; k++) for (int j = 0; j < SHY + 2; j++) for (int i = 0; i < SHX + 2; i++)
        if (k == 0 || k == SHZ + 1 || j == 0 || j == SHY + 1 || i == 0 || i == SHX + 1) L->shade[k * (SHY + 2) * (SHX + 2) + j * (SHX + 2) + i] = 1.f;
    for (int k = SHZ - 1; k >= 0; k--) for (int j = 0; j < SHY; j++) for (int i = 0; i < SHX; i++) {
        const float m = (float)see->thick[k][j][i] * (1.f / 1024.f);
        const float x = (float)i - ddx, y = (float)j - ddy;
        float t = 1.f;
        if (x > -1.f && y > -1.f && x < (float)SHX && y < (float)SHY) {
            const int32_t a = (int32_t)(x + 1.f) - 1, b = (int32_t)(y + 1.f) - 1;
            const float u = x - (float)a, v = y - (float)b;
            const float *p = L->shade + SH(a, b, k + 1);
            t = (p[0] * (1.f - u) + p[1] * u) * (1.f - v) + (p[SHX + 2] * (1.f - u) + p[SHX + 3] * u) * v;
        }
        const float d = m * path * SMOKE_SHADOW;
        L->shade[SH(i, j, k)] = t / (1.f + d + 0.5f * d * d);
    }
}

/* ── the parcels on the lattices ───────────────────────────────────────────────────────────────── */

FN void lay(Light *L, int v, float x, float y, const float amount[CH]) {
    Plane *p = &L->lv[v];
    const float scale = (float)(1 << v), fx = (x - (float)L->x0) / scale, fy = y / scale;
    const int32_t i = (int32_t)fx, j = (int32_t)fy;
    if (fx < 1.f || i > p->w - 2 || fy < 1.f || j > p->h - 3) return;
    const float a = fx - (float)i - 0.5f, b = fy - (float)j - 0.5f, area = 1.f / (scale * scale);
    const f4 wx = { 0.5f * (0.5f - a) * (0.5f - a), 0.75f - a * a, 0.5f * (0.5f + a) * (0.5f + a), 0.f };
    const float wy[3] = { 0.5f * (0.5f - b) * (0.5f - b) * area, (0.75f - b * b) * area, 0.5f * (0.5f + b) * (0.5f + b) * area };
    for (int k = 0; k < 3; k++) {
        const int32_t row = j - 1 + k;
        if (!p->need[row]) continue;
        const int64_t at = (int64_t)(v ? row : L->row[row]) * p->stride + i - 1;
        for (int c = 0; c < CH; c++) { float *o = p->c[c] + at; f4_store(o, f4_load(o) + wx * f4_set(wy[k] * amount[c])); }
    }
}

static void clear_planes(Light *L) {
    for (int v = 0; v < LEVELS; v++) {
        Plane *p = &L->lv[v];
        for (int32_t y = 0; y < p->h; y++) {
            if (!p->need[y]) continue;
            const int64_t at = (int64_t)(v ? y : L->row[y]) * p->stride;
            for (int c = 0; c < CH; c++) __builtin_memset(p->c[c] + at, 0, (size_t)p->stride * 4u);
        }
    }
}

/* each finer lattice takes the coarser one through a linear weave */
static void gather(Light *L) {
    for (int v = LEVELS - 2; v >= 0; v--) {
        Plane *p = &L->lv[v], *q = &L->lv[v + 1];
        for (int32_t y = 0; y < p->h; y++) {
            if (!p->need[y]) continue;
            int32_t j = y >> 1, k = (y & 1) ? j + 1 : j - 1;
            if (k < 0) k = 0;
            if (k >= q->h) k = q->h - 1;
            if (j >= q->h) j = q->h - 1;
            const int64_t at = (int64_t)(v ? y : L->row[y]) * p->stride;
            for (int c = 0; c < CH; c++) {
                float *o = p->c[c] + at;
                const float *a = q->c[c] + (int64_t)j * q->stride, *b = q->c[c] + (int64_t)k * q->stride;
                f4 prev = f4_set(0.f), here = f4_load(a) * f4_set(0.75f) + f4_load(b) * f4_set(0.25f);
                for (int32_t i = 0; i < p->w; i += 8) {
                    const int32_t n = i / 2 + 4;
                    const f4 next = n + 4 <= q->stride ? f4_load(a + n) * f4_set(0.75f) + f4_load(b + n) * f4_set(0.25f) : f4_set(0.f);
                    const f4 l = __builtin_shufflevector(prev, here, 3, 4, 5, 6), r = __builtin_shufflevector(here, next, 1, 2, 3, 4);
                    const f4 e = here * f4_set(0.75f) + l * f4_set(0.25f), d = here * f4_set(0.75f) + r * f4_set(0.25f);
                    f4_store(o + i, f4_load(o + i) + __builtin_shufflevector(e, d, 0, 4, 1, 5));
                    f4_store(o + i + 4, f4_load(o + i + 4) + __builtin_shufflevector(e, d, 2, 6, 3, 7));
                    prev = here; here = next;
                }
            }
        }
    }
}

/* where each parcel stands on the surface and how much light reaches it */
static void see_parcels(Light *L, const SmokeSight *see, const float ember[3]) {
    const float S = L->s, unit = 1.f / (float)SMOKE_WX;
    {
        for (int32_t i = 0; i < see->live; i++) {
            const uint16_t *at = see->parcel[i];
            const float X = ((float)at[0] + 0.5f) * unit, Y = ((float)at[1] + 0.5f) * unit, Z = ((float)at[2] * 2.f + 1.f) * unit;
            const float xr = (X - 0.5f) * L->turn_c - (Y - 0.5f) * L->turn_s, yr = (X - 0.5f) * L->turn_s + (Y - 0.5f) * L->turn_c;
            const float p = L->dist / (L->dist + yr);
            L->px[i] = L->cx + S * xr * p; L->py[i] = L->cy - S * (Z - 1.f) * p; L->near[i] = p;
            L->qx[i] = X * (float)SMOKE_NX; L->qy[i] = Y * (float)SMOKE_NX; L->qz[i] = Z * (float)SMOKE_NX;
            /* its own shadow, between the eight nearest */
            const float gx = X * (float)SHX + 0.5f, gy = Y * (float)SHY + 0.5f, gz = Z * (float)SHX + 0.5f;
            const int32_t a = (int32_t)gx, b = (int32_t)gy, c = (int32_t)gz;
            const float u = gx - (float)a, v = gy - (float)b, w = gz - (float)c;
            const float *q = L->shade + c * (SHY + 2) * (SHX + 2) + b * (SHX + 2) + a, *r = q + (SHY + 2) * (SHX + 2);
            L->lit[i] = ((q[0] * (1.f - u) + q[1] * u) * (1.f - v) + (q[SHX + 2] * (1.f - u) + q[SHX + 3] * u) * v) * (1.f - w)
                      + ((r[0] * (1.f - u) + r[1] * u) * (1.f - v) + (r[SHX + 2] * (1.f - u) + r[SHX + 3] * u) * v) * w;
            const float ex = X - ember[0], ey = Y - ember[1], ez = Z - ember[2], e2 = ex * ex + ey * ey + ez * ez;
            L->warm[i] = 1.f / ((1.f + e2 * 190.f) * (1.f + e2 * 190.f));
            /* the gap to its neighbours: (1 / crowd)^(1/3) cells, by two steps of newton from the exponent */
            const float g = 1.f / ((float)at[3] * (1.f / 1024.f) + 0.02f);
            union { float f; uint32_t u; } bits = { g };
            bits.u = bits.u / 3u + 709921077u;
            float cr = bits.f; cr = (2.f * cr + g / (cr * cr)) * (1.f / 3.f); L->gap[i] = (2.f * cr + g / (cr * cr)) * (1.f / 3.f);
        }
    }
}

/* one sample of smoke of a given width: on the lattice whose cell it spans, and on the next, by how far it lies between */
typedef struct { int l; float a, b; } Width;
FN Width width_of(float sigma) {
    Width w = { 0, 1.f, 0.f };
    float f = fmax_(sigma * 1.55f, 1.f);                            /* spline cells of this width look like that sigma */
    while (f >= 2.f && w.l < LEVELS - 1) { f *= 0.5f; w.l++; }
    if (w.l < LEVELS - 1) { w.b = f - 1.f; if (w.b < 0.04f) w.b = 0.f; if (w.b > 0.96f) w.b = 1.f; w.a = 1.f - w.b; }
    return w;
}
FN void lay_wide(Light *L, const Width *w, float x, float y, float k, float lit, float warm) {
    if (w->a > 0.f) { const float g = k * w->a, o[CH] = { g, g * lit, g * warm }; lay(L, w->l, x, y, o); }
    if (w->b > 0.f) { const float g = k * w->b, o[CH] = { g, g * lit, g * warm }; lay(L, w->l + 1, x, y, o); }
}

/* whether this lane reads any row of a level between two heights of the surface */
FN int reads(const Light *L, int v, float a, float b) {
    const Plane *p = &L->lv[v];
    int32_t j = ((int32_t)a >> v) - 1, k = ((int32_t)b >> v) + 1;
    if (j < 0) j = 0;
    if (k >= p->h) k = p->h - 1;
    for (; j <= k; j++) if (p->need[j]) return 1;
    return 0;
}

/* the ember is walked in golden steps, so on the skin of the column parcel i has i + 13 and i + 21 for neighbours and
 * the four i, i + 13, i + 21, i + 34 bound one cell of it. the cells tile the skin and keep tiling it wherever the wind
 * takes it, so the smoke is drawn as what it is, a sheet of constant mass: thin where it is stretched, bright where it
 * folds. it leaves the coal as vapour, whitens as it cools and thickens with the root of its age. a cell drawn out past a
 * few cells of the chamber is no longer a sheet to the eye and is laid as haze. */
static void lay_smoke(Light *L, int32_t live) {
    const float S = L->s, mass = SMOKE_MASS * S * S / 65536.f, cell = S * (1.f / 64.f);
    const float grain_ = fmax_(S * (1.f / 800.f), 1.f);
    for (int32_t i = 0; i < live; i++) {
        float haze = 1.f;
        const float age = (float)((live - 1 - i) / SMOKE_PER_DATE);
        const float m = mass * L->near[i] * L->near[i] * smooth(2.f, 85.f, age);
        if (m <= 0.f) continue;
        const float thick = SMOKE_THICK * __builtin_sqrtf(age) * cell;
        if (i + 34 < live) {
            const int32_t a = i + 13, b = i + 21, c = i + 34;
            const float ax = L->qx[a] - L->qx[i], ay = L->qy[a] - L->qy[i], az = L->qz[a] - L->qz[i];
            const float bx = L->qx[b] - L->qx[i], by = L->qy[b] - L->qy[i], bz = L->qz[b] - L->qz[i];
            const float cx = L->qx[c] - L->qx[a], cy = L->qy[c] - L->qy[a], cz = L->qz[c] - L->qz[a];
            const float dx = L->qx[c] - L->qx[b], dy = L->qy[c] - L->qy[b], dz = L->qz[c] - L->qz[b];
            const float la = ax * ax + ay * ay + az * az, lb = bx * bx + by * by + bz * bz, lc = cx * cx + cy * cy + cz * cz, ld = dx * dx + dy * dy + dz * dz;
            const float far = __builtin_sqrtf(fmax_(fmax_(la, lb), fmax_(lc, ld)));
            haze = smooth(SMOKE_SHEET, SMOKE_SHEET * 1.8f, far);
            if (haze < 0.999f) {
                const float x0 = L->px[i], y0 = L->py[i], ux = L->px[a] - x0, uy = L->py[a] - y0, vx = L->px[b] - x0, vy = L->py[b] - y0;
                const float wx = L->px[c] - L->px[a] - vx, wy = L->py[c] - L->py[a] - vy;
                const float e1 = fmax_(hypot_(ux, uy), hypot_(ux + wx, uy + wy)), e2 = fmax_(hypot_(vx, vy), hypot_(vx + wx, vy + wy));
                /* the finer lattice at its own spacing, the coarser at its own: a stretched cell is as soft as it is long */
                const Width w = width_of(fmax_(fmax_(thick, 0.6f * grain_), fmax_(e1, e2) * (0.62f / 12.f)));
                const float ymin = fmin_(fmin_(y0, L->py[a]), fmin_(L->py[b], L->py[c])), ymax = fmax_(fmax_(y0, L->py[a]), fmax_(L->py[b], L->py[c]));
                const float lit = 0.25f * (L->lit[i] + L->lit[a] + L->lit[b] + L->lit[c]), warm = 0.25f * (L->warm[i] + L->warm[a] + L->warm[b] + L->warm[c]);
                for (int pass = 0; pass < 2; pass++) {
                    const float part = pass ? w.b : w.a;
                    const int level = w.l + pass;
                    if (part <= 0.f || !reads(L, level, ymin, ymax)) continue;
                    const float inv = 1.f / fmax_(grain_, (float)(1 << level));
                    int32_t k1 = (int32_t)(e1 * inv) + 1, k2 = (int32_t)(e2 * inv) + 1;
                    if (k1 > 32) k1 = 32;
                    if (k2 > 32) k2 = 32;
                    const float f1 = 1.f / (float)k1, f2 = 1.f / (float)k2, k = part * m * (1.f - haze) * f1 * f2;
                    const float o[CH] = { k, k * lit, k * warm };
                    for (int32_t q = 0; q < k2; q++) {
                        const float v = ((float)q + 0.5f) * f2;
                        const float sx = x0 + v * vx, sy = y0 + v * vy, tx = ux + v * wx, ty = uy + v * wy;
                        for (int32_t r = 0; r < k1; r++) { const float u = ((float)r + 0.5f) * f1; lay(L, level, sx + u * tx, sy + u * ty, o); }
                    }
                }
            }
        }
        if (haze > 0.001f) {
            const Width w = width_of(fmax_(2.2f * thick, fmin_(fmax_(SMOKE_SPREAD * L->gap[i], 0.45f), 3.f) * cell * L->near[i]));
            lay_wide(L, &w, L->px[i], L->py[i], m * haze, L->lit[i], L->warm[i]);
        }
    }
}

/* ── the cigarette ─────────────────────────────────────────────────────────────────────────────── */

/* a still noise on the skin of a cylinder: the same grain at the same height, whatever the date */
FN float grain(int32_t a, int32_t b) {
    uint32_t h = (uint32_t)a * UINT32_C(0x9E3779B1) ^ (uint32_t)b * UINT32_C(0x85EBCA77);
    h ^= h >> 15; h *= UINT32_C(0x2C1B3C6D); h ^= h >> 13;
    return (float)(h & 0xffffu) * (1.f / 65535.f);
}
FN float mottle(float u, float v) {
    const float fu = u + 4096.f, fv = v + 4096.f;
    const int32_t a = (int32_t)fu, b = (int32_t)fv;
    float x = fu - (float)a, y = fv - (float)b;
    x = x * x * (3.f - 2.f * x); y = y * y * (3.f - 2.f * y);
    return (grain(a, b) * (1.f - x) + grain(a + 1, b) * x) * (1.f - y) + (grain(a, b + 1) * (1.f - x) + grain(a + 1, b + 1) * x) * y;
}

/* a standing cylinder: cork, paper, the burning line, and the ash it leaves standing. returns coverage. */
typedef struct { float tip, foot, rad, ash, soft; } Stick;
FN float paper(const Stick *k, float u, float up, float rgb[3], float *glow) {
    *glow = 0.f;
    const float rad = k->rad, wear = up > k->tip ? 1.f - 0.10f * mottle(3.f + (u < 0.f ? 0.f : 7.f), up / rad * 3.1f) - 0.05f * mottle(u < 0.f ? 1.f : 5.f, up / rad * 9.f) : 1.f;
    const float edge = clamp01((rad * wear - (u < 0.f ? -u : u)) / k->soft + 0.5f);
    if (edge <= 0.f) return 0.f;
    const float n = fmin_(fmax_(u / (rad * wear), -1.f), 1.f), nz = __builtin_sqrtf(fmax_(1.f - n * n, 0.f)), bow = rad * 0.10f * nz;
    const float ragged = rad * 0.34f * (mottle(n * 2.2f + 9.f, 2.f) - 0.5f) * smooth(0.f, rad, k->ash);
    const float top = clamp01((k->tip + k->ash + ragged - bow * 0.5f - up) / k->soft + 0.5f), bottom = clamp01((up - k->foot + bow) / k->soft + 0.5f);
    const float cover = edge * top * bottom;
    if (cover <= 0.f) return 0.f;
    const float turn = n * (1.f + 0.21f * n * n);                                       /* angle about the axis, near enough */
    const float key = clamp01(-n * 0.80f + nz * 0.42f + 0.16f), back = clamp01(n * 1.6f - 0.75f);
    const float day[3] = { 0.050f + 0.80f * key + 0.10f * back, 0.058f + 0.82f * key + 0.12f * back, 0.078f + 0.86f * key + 0.16f * back };
    const float y = (up - k->tip + bow) / rad, filter = k->foot + rad * 6.4f;            /* y: radii above the burning line */
    if (y > 0.f) {                                                                       /* ash */
        const float g = 0.55f * mottle(turn * 3.f, up / rad * 3.4f) + 0.45f * mottle(turn * 7.f + 31.f, up / rad * 8.f);
        const float crack = clamp01((0.36f - g) * 5.f), shade = (0.17f + 0.36f * g) * (1.f - 0.55f * crack);
        for (int c = 0; c < 3; c++) rgb[c] = shade * day[c] * (c == 2 ? 1.03f : 1.f);
        const float hot = clamp01(1.f - y * 1.25f), deep = clamp01(1.f - y * 0.62f);
        *glow = hot * hot * (0.42f + 0.75f * (1.f - g)) + 0.34f * deep * crack;
    } else if (up < filter) {
        const float d1 = (filter - rad * 0.46f - up) / (rad * 0.055f), line = clamp01(1.f - d1 * d1);
        const float g = mottle(turn * 6.f + 11.f, up / rad * 5.f), f = mottle(turn * 15.f, up / rad * 13.f), speck = (f > 0.70f ? 0.74f : 1.f) * (0.86f + 0.26f * g);
        rgb[0] = (0.66f * speck + 0.22f * line) * day[0]; rgb[1] = (0.375f * speck + 0.24f * line) * day[1]; rgb[2] = (0.150f * speck + 0.12f * line) * day[2];
    } else {
        const float laid = 1.f - 0.020f * mottle(2.f, up / rad * 14.f) - 0.030f * mottle(turn * 2.f, up / rad * 2.f);
        const float char_ = clamp01(1.f + y * 2.6f + 0.35f * (mottle(turn * 3.f, 5.f) - 0.5f)), toast = clamp01(1.f + y * 0.85f);
        const float t2 = toast * toast, k0 = laid * (1.f - 0.93f * char_);
        rgb[0] = 0.88f * k0 * (1.f - 0.16f * t2) * day[0]; rgb[1] = 0.87f * k0 * (1.f - 0.34f * t2) * day[1]; rgb[2] = 0.84f * k0 * (1.f - 0.58f * t2) * day[2];
        const float near_ = 1.f / (1.f + y * y * 0.55f);                                 /* the paper under the coal takes its light */
        rgb[0] += k0 * 0.085f * near_ * nz; rgb[1] += k0 * 0.026f * near_ * nz;
        *glow = clamp01(1.f + y * 9.f) * (0.75f + 0.5f * mottle(turn * 5.f, 1.f));
    }
    return cover;
}

/* ── the frame ─────────────────────────────────────────────────────────────────────────────────── */

/* the panes hold the smoke: the highest and the lowest point of the glass in each column */
static void hull(Light *L) {
    static const float C[4][2] = { { -0.5f, -0.5f }, { 0.5f, -0.5f }, { 0.5f, 0.5f }, { -0.5f, 0.5f } };
    for (int32_t x = 0; x < L->w; x++) { L->lid[x] = (float)L->h * 4.f; L->sill[x] = -(float)L->h * 4.f; }
    for (int k = 0; k < 8; k++) {
        const float Z = k < 4 ? 2.f : 0.f;
        P2 a = project(L, C[k & 3][0], C[k & 3][1], Z), b = project(L, C[(k + 1) & 3][0], C[(k + 1) & 3][1], Z);
        if (a.x > b.x) { const P2 t = a; a = b; b = t; }
        const float inv = b.x - a.x > 0.01f ? 1.f / (b.x - a.x) : 0.f;
        for (int32_t x = (int32_t)fmax_(a.x - 0.5f, 0.f); x < (int32_t)fmin_(b.x + 0.5f, (float)L->w); x++) {
            const float y = a.y + (b.y - a.y) * clamp01(((float)x + 0.5f - a.x) * inv);
            if (k < 4) L->lid[x] = fmin_(L->lid[x], y); else L->sill[x] = fmax_(L->sill[x], y);
        }
    }
}

static const float fire[3] = { 1.f, 0.36f, 0.075f };

/* one row of smoke over what stands behind it, between two columns: absorbed by how much, lit by its three sums */
static void smoke_over(const Light *L, float *const o[3], int level, int32_t row, float gain, float breath, float v) {
    static const float key[3] = { 0.80f, 0.90f, 1.02f }, amb[3] = { 0.085f, 0.105f, 0.145f };
    const f4 kd = f4_set(-1.4426950f), one = f4_set(1.f), zero = f4_set(0.f), half = f4_set(0.5f), tiny = f4_set(1e-4f), ga = f4_set(gain), row_v = f4_set(v);
    const Plane *p = &L->lv[level];
    const float *d[CH];
    if (row < 0) row = 0;
    for (int c = 0; c < CH; c++) d[c] = p->c[c] + (int64_t)row * p->stride;
    const int32_t xa = L->x0 < 0 ? 0 : L->x0, xb = L->x0 + L->rw > L->w ? L->w : L->x0 + L->rw;
    for (int32_t x = xa; x < xb; x += 4) {
        f4 D, K, E;
        const int32_t i = x - L->x0;
        if (!level) { D = f4_load(d[0] + i); K = f4_load(d[1] + i); E = f4_load(d[2] + i); }
        else {
            const int32_t q = i >> level; const float f = 0.25f * (float)(i & 3) + 0.125f;
            const f4 t = { f, f + 0.25f, f + 0.5f, f + 0.75f };
            D = f4_set(d[0][q]) + (f4_set(d[0][q + 1]) - f4_set(d[0][q])) * t; K = f4_set(d[1][q]) + (f4_set(d[1][q + 1]) - f4_set(d[1][q])) * t; E = f4_set(d[2][q]) + (f4_set(d[2][q + 1]) - f4_set(d[2][q])) * t;
        }
        const f4 g = v < 0.f ? ga : ga * f4_max(f4_min(f4_min(row_v - f4_load(L->lid + x), f4_load(L->sill + x) - row_v) + half, one), zero);
        const f4 T = f4_exp2n(D * kd), in = (one - T) / (D + tiny) * g, keep = one - (one - T) * g;
        for (int c = 0; c < 3; c++) {
            const f4 s = K * f4_set(key[c]) + D * f4_set(amb[c]) + E * f4_set(fire[c] * SMOKE_FIRE * breath);
            if (x + 4 <= xb) f4_store(o[c] + x, f4_load(o[c] + x) * keep + s * in);
            else {
                f4 v = f4_set(0.f);
                for (int32_t q = x; q < xb; q++) v[q - x] = o[c][q];
                v = v * keep + s * in;
                for (int32_t q = x; q < xb; q++) o[c][q] = v[q - x];
            }
        }
    }
}

uint32_t smoke_light_frame(void *mem, const SmokeSight *see, int32_t turn) {
    Light *L = (Light *)mem;
    if (turn != L->turn) smoke_light_turn(L, turn);
    const int fresh = L->bg_turn != L->turn || !L->bg_ready;
    if (fresh) { room(L); L->bg_ready = 1; }
    int32_t sa = (int32_t)(L->cx - 0.96f * L->s) & ~3, sb = ((int32_t)(L->cx + 0.96f * L->s) + 4) & ~3;
    if (fresh || sa < 0) sa = 0;
    if (fresh || sb > L->w) sb = L->w;
    const int32_t ex = see->ember[0], ey = see->ember[1], ez = see->ember[2];
    const float unit = 1.f / (float)SMOKE_WX, ember[3] = { (float)ex * unit, (float)ey * unit, (float)ez * unit };
    const float lit = see->date >= 0 && see->date < SMOKE_BURN + 240 ? (see->date < SMOKE_BURN ? 1.f : 1.f - (float)(see->date - SMOKE_BURN) / 240.f) : 0.f;
    const float S = L->s, floor_y = L->cy + S;
    clear_planes(L);
    if (see->live > 0) { shadow(L, see); see_parcels(L, see, ember); lay_smoke(L, see->live); }
    gather(L);

    const P2 tip = project(L, ember[0] - 0.5f, ember[1] - 0.5f, ember[2]);
    const float rad = (float)SMOKE_RADIUS * unit * S, foot = ember[2] - (float)(SMOKE_TIP - (int32_t)(((int64_t)(SMOKE_TIP - SMOKE_END) * (see->date < 0 ? 0 : (see->date > SMOKE_BURN ? SMOKE_BURN : see->date))) / SMOKE_BURN)) * unit;
    const float tip_up = (floor_y - tip.y), foot_up = foot * S;
    const float burnt = (float)(SMOKE_TIP - SMOKE_END) * (float)(see->date < 0 ? 0 : (see->date > SMOKE_BURN ? SMOKE_BURN : see->date)) / (float)SMOKE_BURN * unit * S;
    Stick stick = { tip_up, foot_up, rad, rad * 0.16f + fmin_(burnt * 0.92f, rad * 2.5f), 1.f };
    /* the ember breathes with its own date */
    const int64_t bd = see->date < 0 ? 0 : see->date;
    const float ph = (float)(bd % 211) / 211.f, ph2 = (float)(bd % 73) / 73.f;
    const float breath = lit * (0.86f + 0.10f * (ph < 0.5f ? ph : 1.f - ph) * 2.f + 0.04f * (ph2 < 0.5f ? ph2 : 1.f - ph2) * 2.f);
    const f4 one = f4_set(1.f);
    if (L->hull_turn != L->turn) { hull(L); L->hull_turn = L->turn; }
    uint32_t moved = 0;
    for (int32_t y = 0; y < L->h; y++) {
        const int32_t r = L->row[y];
        if (r < 0) continue;
        const float *b[3]; for (int c = 0; c < 3; c++) b[c] = L->bg[c] + (int64_t)r * L->w;
        float *o[3] = { L->lr, L->lg, L->lb };
        for (int c = 0; c < 3; c++) __builtin_memcpy(o[c] + sa, b[c] + sa, (size_t)(sb - sa) * 4u);
        const float v = (float)y + 0.5f, up = floor_y - v, mup = up < 0.f ? -up : up;
        const float fade = up < 0.f ? clamp01(1.f - mup / (SMOKE_MIRROR * S)) * clamp01(1.f - mup / (SMOKE_MIRROR * S)) : 1.f, mirror = up < 0.f ? 0.36f * fade : 1.f;

        /* the glow of the ember on the room, and the paper */
        if (breath > 0.f) {
            const float dy = (mup - tip_up) / S;
            const int32_t reach = (int32_t)(0.42f * S);
            int32_t xa = (int32_t)tip.x - reach, xb = (int32_t)tip.x + reach;
            if (xa < 0) xa = 0;
            if (xb > L->w) xb = L->w;
            if (dy < 0.42f && dy > -0.42f) for (int32_t x = xa; x < xb; x++) {
                const float dx = ((float)x + 0.5f - tip.x) / S, d2 = dx * dx + dy * dy, q = 1.f / (1.f + d2 * 420.f);
                const float g = breath * mirror * (0.045f * q * q + 0.0050f * clamp01(1.f - d2 * 5.67f) * clamp01(1.f - d2 * 5.67f));
                o[0][x] += g * fire[0]; o[1][x] += g * fire[1] * 0.92f; o[2][x] += g * fire[2];
            }
        }
        if (mup < tip_up + stick.ash + rad && mup > foot_up - 3.f && !(up < 0.f && mup < foot_up)) {
            stick.soft = up < 0.f ? 1.f + mup * 0.02f : 1.f;
            int32_t xa = (int32_t)(tip.x - rad) - 2, xb = (int32_t)(tip.x + rad) + 3;
            if (xa < 0) xa = 0;
            if (xb > L->w) xb = L->w;
            for (int32_t x = xa; x < xb; x++) {
                float rgb[3], glow;
                const float cov = paper(&stick, (float)x + 0.5f - tip.x, mup, rgb, &glow);
                if (cov <= 0.f) continue;
                const float g = glow * breath * 1.7f;
                for (int c = 0; c < 3; c++) o[c][x] = o[c][x] * (1.f - cov * fade) + cov * mirror * (rgb[c] * 0.80f + g * fire[c] * (0.35f + 0.65f * glow));
            }
        }
        /* the smoke: first the one the black glass mirrors, then the one in front of it. the panes hold it. */
        if (up < 0.f && mirror > 0.f) smoke_over(L, o, 2, (int32_t)(floor_y + up) >> 2, mirror, breath, -1.f);
        smoke_over(L, o, 0, r, 1.f, breath, v);
        /* exposure 1.35, a shoulder x(1 + 0.18x)/(1 + 0.62x) and the code of the display are one rational of the root, within
         * 0.17 of a step of the three in turn. a still grain below one step carries what falls between. */
        const float gy = (float)y * 0.00583715f;
        for (int32_t x = sa; x < sb; x += 4) {
            const f4 xs = { (float)x, (float)(x + 1), (float)(x + 2), (float)(x + 3) };
            f4 g = xs * f4_set(0.06711056f) + f4_set(gy); g = g - f4_from(i4_from(g)); g = g * f4_set(52.9829189f); g = g - f4_from(i4_from(g));
            i4 word = i4_set(0);
            for (int c = 0; c < 3; c++) {
                const f4 s = f4_sqrt(f4_load(o[c] + x));
                const f4 q = s * (f4_set(69.169281f) + s * (f4_set(-4580.4032f) + s * (f4_set(287073.84f) + s * f4_set(-10847.325f))))
                           / (one + s * (f4_set(-8.3520246f) + s * (f4_set(754.8739f) + s * f4_set(360.88431f))));
                const i4 v = i4_max(i4_min(i4_from(q + g), i4_set(255)), i4_set(0));
                word |= ((v << 2) | (v >> 6)) << (10 * c);
            }
            __builtin_memcpy(L->line + x, &word, 16);
        }
        moved += ll_settle_run((uint32_t)sa, (uint32_t)y, (uint32_t)(sb - sa), L->line + sa);
    }
    return moved;
}
