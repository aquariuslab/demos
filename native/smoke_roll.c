/* smoke_roll.c: rolls the cigarette. plain arithmetic and the square root only: the same grains in every lane. */
#include "smoke_roll.h"

#define FN static inline __attribute__((unused))
static uint32_t rs;
FN uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
FN float u1(void) { return (float)(rnd() >> 8) * (1.f / 16777216.f); }
FN float sinf_(int32_t turn) { return (float)smoke_sin(turn) * (1.f / 16384.f); }
FN float cosf_(int32_t turn) { return (float)smoke_sin(turn + 16384) * (1.f / 16384.f); }
FN float root(float v) { return __builtin_sqrtf(v); }
FN int32_t clampi(int32_t v, int32_t a, int32_t b) { return v < a ? a : v > b ? b : v; }
FN uint32_t cell_of(float gu, float gv, float tone, float ink) {
    const int32_t a = clampi((int32_t)(gu * 32.f + (gu < 0.f ? -0.5f : 0.5f)), -127, 127), b = clampi((int32_t)(gv * 32.f + (gv < 0.f ? -0.5f : 0.5f)), -127, 127);
    return (uint32_t)(uint8_t)(int8_t)a | (uint32_t)(uint8_t)(int8_t)b << 8 | (uint32_t)clampi((int32_t)(tone * 255.f + 0.5f), 0, 255) << 16 | (uint32_t)clampi((int32_t)(ink * 255.f + 0.5f), 0, 255) << 24;
}
/* each level is the mean of four of the one below */
static void levels(uint32_t *c, int32_t w, int32_t h, int32_t n) {
    for (; n > 1; n--) {
        uint32_t *o = c + (int64_t)w * h;
        for (int32_t y = 0; y < h / 2; y++) for (int32_t x = 0; x < w / 2; x++) {
            const uint32_t q[4] = { c[2 * y * w + 2 * x], c[2 * y * w + 2 * x + 1], c[(2 * y + 1) * w + 2 * x], c[(2 * y + 1) * w + 2 * x + 1] };
            int32_t gu = 0, gv = 0, t = 0, k = 0;
            for (int i = 0; i < 4; i++) { gu += (int8_t)q[i]; gv += (int8_t)(q[i] >> 8); t += (int32_t)(q[i] >> 16 & 255u); k += (int32_t)(q[i] >> 24); }
            o[y * (w / 2) + x] = (uint32_t)(uint8_t)(int8_t)(gu / 4) | (uint32_t)(uint8_t)(int8_t)(gv / 4) << 8 | (uint32_t)((t + 2) / 4) << 16 | (uint32_t)((k + 2) / 4) << 24;
        }
        c = o; w /= 2; h /= 2;
    }
}

FN float smooth(float a, float b, float x) { float t = (x - a) / (b - a); t = t < 0.f ? 0.f : t > 1.f ? 1.f : t; return t * t * (3.f - 2.f * t); }
/* smooth and even, over a lattice that closes about the rod */
static float wander(int32_t round, float x, float y, uint32_t salt) {
    const int32_t a = (int32_t)(x + 4096.f) - 4096, b = (int32_t)(y + 4096.f) - 4096; float fx = x - (float)a, fy = y - (float)b, o[4];
    fx = fx * fx * (3.f - 2.f * fx); fy = fy * fy * (3.f - 2.f * fy);
    for (int i = 0; i < 4; i++) { uint32_t h = (uint32_t)((a + (i & 1)) & round) * UINT32_C(0x9E3779B1) ^ (uint32_t)(b + (i >> 1)) * UINT32_C(0x85EBCA77) ^ salt * UINT32_C(0xC2B2AE3D); h ^= h >> 15; h *= UINT32_C(0x2C1B3C6D); h ^= h >> 13; h *= UINT32_C(0x297A2D39); h ^= h >> 16; o[i] = (float)(h & 65535u) * (1.f / 65535.f); }
    return (o[0] + (o[1] - o[0]) * fx) * (1.f - fy) + (o[2] + (o[3] - o[2]) * fx) * fy;
}

/* ── the paper: fibre on fibre ─────────────────────────────────────────────────────────────────── */

static uint16_t high[ROLL_V][ROLL_U]; static uint8_t tint[ROLL_V][ROLL_U];
static uint32_t rests[ROLL_B], packed[2];                 /* where a fibre lies on another, by rows of nodes; and where filaments touch, and shreds in one length */
/* a fibre comes down on those already there. it is stiff: it bends no faster than so much a cell, and bridges what lies deeper */
static void lay(int32_t *x_, int32_t *y_, int32_t len, uint8_t tone) {
    enum { FLEX = 5, THICK = 8 };
    int32_t z[96], up = -100000;
    for (int32_t i = 0; i < len; i++) { const int32_t s = high[y_[i]][x_[i]]; up = up - FLEX > s ? up - FLEX : s; z[i] = up; }
    up = -100000;
    for (int32_t i = len - 1; i >= 0; i--) { up = up - FLEX > z[i] ? up - FLEX : z[i]; z[i] = up; }
    for (int32_t i = 0; i < len; i++) { rests[y_[i] / ROLL_STEP] += z[i] == high[y_[i]][x_[i]]; high[y_[i]][x_[i]] = (uint16_t)(z[i] + (i < 2 || i > len - 3 ? THICK / 2 : THICK)); tint[y_[i]][x_[i]] = tone; }
}
static void paper(SmokeRoll *r) {
    static int16_t co[256], si[256];
    for (int i = 0; i < 256; i++) { co[i] = (int16_t)(smoke_sin(i * 256 + 16384) / 4); si[i] = (int16_t)(smoke_sin(i * 256) / 4); }
    __builtin_memset(high, 0, sizeof high); __builtin_memset(tint, 230, sizeof tint);
    for (int32_t laid = 0; laid < 5 * ROLL_U * ROLL_V;) {
        int32_t cx[96], cy[96];
        const uint32_t a = rnd(), b = rnd();
        int32_t len = 10 + (int32_t)(a & 31u) * (int32_t)((a >> 5) & 31u) / 14, n = 0;                       /* half a millimetre to three */
        int32_t x = (int32_t)(((uint64_t)rnd() * (ROLL_U << 12)) >> 32), y = (int32_t)(((uint64_t)rnd() * (ROLL_V << 12)) >> 32);
        int32_t th = (int32_t)(b & 65535u), k = ((int32_t)((b >> 16) & 1023u) - 512) * 2; const int32_t dk = (int32_t)(b >> 26) - 32;
        if (!(a >> 12 & 3u)) th = 16384 + (th - 32768) / 4;                                                  /* one in four follows the machine */
        for (; n < len; n++) {
            cx[n] = x >> 12; cy[n] = y >> 12;
            const int32_t t = (th >> 8) & 255;
            x += co[t]; y += si[t]; th += k; k += dk;
            if (x < 0) x += ROLL_U << 12;
            if (x >= ROLL_U << 12) x -= ROLL_U << 12;
            if (y < 0 || y >= ROLL_V << 12) { n++; break; }
        }
        lay(cx, cy, n, (uint8_t)(196u + (a >> 24) % 60u));
        laid += len;
    }
    /* what is even over many fibres: how thick the sheet came out, how the leaf presses on it, and the print of cork */
    const int32_t edge = ROLL_FROM * ROLL_STEP;
    for (int32_t y = 0; y < ROLL_V / 4; y++) for (int32_t x = 0; x < ROLL_U / 4; x++) {
        const float u = ((float)x + 0.5f) * (1.f / (ROLL_U / 4)), v = ((float)y + 0.5f) * 4.f;
        r->broad[y * (ROLL_U / 4) + x] = (uint32_t)(wander(15, u * 16.f, v * (1.f / 40.f), 77u) * 255.f) | (uint32_t)(wander(63, u * 64.f, v * (1.f / 10.f), 5u) * 255.f) << 8 | (uint32_t)(wander(31, u * 32.f, v * (1.f / 34.f), 13u) * 255.f) << 16 | (uint32_t)(wander(127, u * 128.f, v * (1.f / 5.f), 21u) * 255.f) << 24;
    }
    for (int32_t y = 0; y < ROLL_V; y++) for (int32_t x = 0; x < ROLL_U; x++) {
        const int32_t xa = x + 1 == ROLL_U ? 0 : x + 1, xb = x ? x - 1 : ROLL_U - 1, ya = y + 1 < ROLL_V ? y + 1 : y, yb = y ? y - 1 : 0;
        float gu = (float)((int32_t)high[y][xa] - (int32_t)high[y][xb]) * 0.055f, gv = (float)((int32_t)high[ya][x] - (int32_t)high[yb][x]) * 0.055f, ink = 0.f, tone = (float)tint[y][x] * (1.f / 255.f) - 0.6f * (float)(r->broad[(y >> 2) * (ROLL_U / 4) + (x >> 2)] >> 16 & 255u) * (1.f / 255.f);
        if (tone < 0.f) tone = 0.f;
        if (y < edge) {                                                                                      /* it is coated, smoother, and printed */
            const float u = ((float)x + 0.5f) * (1.f / ROLL_U), v = (float)y + 0.5f, f = 0.52f * wander(31, u * 32.f, v * (1.f / 11.f), 901u) + 0.30f * wander(127, u * 128.f, v * (1.f / 4.5f), 903u) + 0.18f * wander(255, u * 256.f, v * 0.45f, 907u);
            const float e = (v - (float)edge) * -0.0097656f;                                                 /* from its edge, in radii */
            gu *= 0.5f; gv *= 0.5f; ink = 0.62f - 0.50f * smooth(0.55f, 0.72f, f) + 0.18f * smooth(0.34f, 0.18f, f) + 0.06f * (f - 0.5f);
            if ((e > 0.385f && e < 0.455f) || (e > 0.605f && e < 0.630f)) ink = 1.f;                         /* two lines of gold */
        }
        if (y == edge - 1 || y == edge) gv -= 1.6f;                                                          /* it ends in a step down to the paper */
        r->paper[y * ROLL_U + x] = cell_of(gu, gv, tone, ink);
    }
    levels(r->paper, ROLL_U, ROLL_V, ROLL_LEVELS);
}

/* ── the skin of ash: it shrinks on what it is glued to, and tears ─────────────────────────────── */

enum { SA = ROLL_A, SB = ROLL_B - ROLL_FROM };
static float jx[SB][SA], jy[SB][SA], du[SB][SA], dv[SB][SA], hold[SB][SA][4], pull[SB][SA], ratio[SB][SA][4]; static uint8_t torn[SB][SA];
static const int8_t DX[4] = { 1, 0, 1, -1 }, DY[4] = { 0, 1, 1, 1 };
#define WRAP(i) ((i) < 0 ? (i) + SA : (i) >= SA ? (i) - SA : (i))
static void skin(SmokeSkin *r) {
    enum { SWEEPS = 150 };
    __builtin_memset(du, 0, sizeof du); __builtin_memset(dv, 0, sizeof dv); __builtin_memset(torn, 0, sizeof torn);
    for (int j = 0; j < SB; j++) for (int i = 0; i < SA; i++) { jx[j][i] = (u1() - 0.5f) * 0.62f; jy[j][i] = (u1() - 0.5f) * 0.62f; for (int k = 0; k < 4; k++) hold[j][i][k] = 0.095f * (0.6f + 0.8f * u1()); }
    for (int it = 0; it < SWEEPS; it++) {
        const float eps = 0.20f * ((float)(it + 1) < 0.8f * SWEEPS ? (float)(it + 1) / (0.8f * SWEEPS) : 1.f);
        for (int j = 0; j < SB; j++) for (int i = 0; i < SA; i++) {
            float fx = -0.045f * du[j][i], fy = -0.045f * dv[j][i], w = 0.045f;
            for (int k = 0; k < 8; k++) {
                const int q = k & 3, s = k < 4 ? 1 : -1, oi = k < 4 ? i : WRAP(i - DX[q]), oj = k < 4 ? j : j - DY[q], ni = WRAP(i + s * DX[q]), nj = j + s * DY[q];
                if (nj < 0 || nj >= SB || (torn[oj][oi] >> q & 1)) continue;
                const float g = q < 2 ? 1.f : 0.45f;
                fx += g * (du[nj][ni] - du[j][i] + eps * ((float)(s * DX[q]) + jx[nj][ni] - jx[j][i])); fy += g * (dv[nj][ni] - dv[j][i] + eps * ((float)(s * DY[q]) + jy[nj][ni] - jy[j][i])); w += g;
            }
            du[j][i] += 1.6f * fx / w; dv[j][i] += 1.6f * fy / w;
        }
        if (!(it & 1)) continue;
        for (int j = 0; j < SB; j++) for (int i = 0; i < SA; i++) {
            float most = 0.f;
            for (int k = 0; k < 4; k++) {
                const int ni = WRAP(i + DX[k]), nj = j + DY[k];
                ratio[j][i][k] = 0.f;
                if (nj >= SB || (torn[j][i] >> k & 1)) continue;
                const float rx = (float)DX[k] + jx[nj][ni] - jx[j][i], ry = (float)DY[k] + jy[nj][ni] - jy[j][i];
                const float v = ((du[nj][ni] - du[j][i] + eps * rx) * rx + (dv[nj][ni] - dv[j][i] + eps * ry) * ry) / ((rx * rx + ry * ry) * hold[j][i][k]);
                ratio[j][i][k] = v; if (v > most) most = v;
            }
            pull[j][i] = most;
        }
        /* only the bond that is pulled hardest among its neighbours goes, and then the rest is easier */
        for (int j = 0; j < SB; j++) for (int i = 0; i < SA; i++) for (int k = 0; k < 4; k++) if (ratio[j][i][k] > 1.f) {
            int worst = 1;
            for (int b = j ? -1 : 0; b <= 1 && j + b < SB; b++) for (int a = -1; a <= 1; a++) if (pull[j + b][WRAP(i + a)] > ratio[j][i][k]) worst = 0;
            if (worst) torn[j][i] |= (uint8_t)(1 << k);
        }
    }
    /* what still holds together */
    static uint16_t name[SB][SA]; static int16_t todo[SA * SB][2];
    __builtin_memset(name, 0, sizeof name);
    int32_t n = 0;
    for (int j = 0; j < SB; j++) for (int i = 0; i < SA; i++) if (!name[j][i] && n < ROLL_PIECES) {
        int32_t top = 0; float mu = 0.f, mv = 0.f;
        RollPiece *p = &r->piece[n];
        p->nodes = 0; p->tone = (int16_t)(rnd() & 255u); name[j][i] = (uint16_t)++n; todo[top][0] = (int16_t)i; todo[top++][1] = (int16_t)j;
        while (top) {
            const int x = todo[--top][0], y = todo[top][1];
            int off = x - i; if (off > SA / 2) off -= SA; if (off < -SA / 2) off += SA;
            mu += (float)off + jx[y][x]; mv += (float)y + jy[y][x]; p->nodes++;
            for (int k = 0; k < 4; k++) {
                const int q = k & 1, s = k < 2 ? 1 : -1, ox = k < 2 ? x : WRAP(x - DX[q]), oy = k < 2 ? y : y - DY[q], nx = WRAP(x + s * DX[q]), ny = y + s * DY[q];
                if (ny < 0 || ny >= SB || (torn[oy][ox] >> q & 1) || name[ny][nx]) continue;
                name[ny][nx] = (uint16_t)n; todo[top][0] = (int16_t)nx; todo[top++][1] = (int16_t)ny;
            }
        }
        p->u = (float)i + mu / (float)p->nodes; p->v = mv / (float)p->nodes; p->lift = 0.6f + 0.9f * u1();
    }
    r->pieces = n;
    /* each grain goes with the nearest node */
    for (int y = 0; y < ROLL_SKIN; y++) for (int x = 0; x < ROLL_ROUND; x++) {
        const float fx = ((float)x + 0.5f) / ROLL_FINE - 0.5f, fy = ((float)y + 0.5f) / ROLL_FINE - 0.5f;
        const int ix = (int)(fx + 8.f) - 8, iy = (int)(fy + 8.f) - 8;
        float best = 1e9f; int bi = 0, bj = 0;
        for (int b = -1; b <= 2; b++) for (int a = -1; a <= 2; a++) {
            const int i = WRAP(ix + a), j = iy + b;
            if (j < 0 || j >= SB) continue;
            const float dx = (float)(ix + a) + jx[j][i] - fx, dy = (float)j + jy[j][i] - fy, d = dx * dx + dy * dy;
            if (d < best) { best = d; bi = i; bj = j; }
        }
        r->of[y][x] = (uint16_t)(name[bj][bi] ? name[bj][bi] - 1 : 0);
    }
    for (int32_t k = 0; k < n; k++) { RollPiece *p = &r->piece[k]; p->y0 = ROLL_SKIN; p->y1 = 0; p->x0 = 0; p->wide = 0; }
    for (int y = 0; y < ROLL_SKIN; y += 2) for (int x = 0; x < ROLL_ROUND; x += 2) {
        RollPiece *p = &r->piece[r->of[y][x]]; int off = x - (int)(p->u * ROLL_FINE); if (off > ROLL_ROUND / 2) off -= ROLL_ROUND; if (off < -ROLL_ROUND / 2) off += ROLL_ROUND;
        if (y < p->y0) p->y0 = (int16_t)y;
        if (y + 2 > p->y1) p->y1 = (int16_t)(y + 2);
        if (off < p->x0) p->x0 = (int16_t)off;
        if (off + 2 > p->wide) p->wide = (int16_t)(off + 2);                                                 /* its right side for now */
    }
    for (int32_t k = 0; k < n; k++) r->piece[k].wide = (int16_t)(r->piece[k].wide - r->piece[k].x0);
}

/* ── the filaments of the filter: none ever stands in another ──────────────────────────────────── */

static void tow(SmokeRoll *r) {
    enum { G = 128 };                                                       /* cells across: about one filament each */
    static int32_t head[G * G], next[ROLL_TOW]; static float x[ROLL_TOW], y[ROLL_TOW], sx[ROLL_TOW], sy[ROLL_TOW];
    const float least = 0.0088f * 2.f, wall = 0.955f;
    int32_t n = 0;
    for (int32_t i = 0; n < ROLL_TOW; i++) {                                /* sown on a golden spiral, so none is far from its place */
        const float q = root(((float)i + 0.5f) / (float)ROLL_TOW) * wall; const int32_t a = (int32_t)((uint32_t)i * UINT32_C(0x9E3779B1) >> 16);
        x[n] = q * cosf_(a); y[n] = q * sinf_(a); sx[n] = 0.f; sy[n] = 0.f; n++;
    }
    r->filaments = n;
    for (int d = 0; d < ROLL_DEPTH; d++) {
        /* crimped: they wander together in curls, and each a little by itself */
        for (int32_t i = 0; i < n; i++) {
            const int32_t a = (int32_t)(x[i] * 21000.f + y[i] * 9000.f) + d * 9000, b = (int32_t)(y[i] * 26000.f - x[i] * 12000.f) - d * 7000;
            const float curl = d ? 0.016f : 0.010f;
            sx[i] = 0.50f * sx[i] + curl * (1.2f * sinf_(a) + 3.6f * (u1() - 0.5f)); sy[i] = 0.50f * sy[i] + curl * (1.2f * cosf_(b) + 3.6f * (u1() - 0.5f));
            x[i] += sx[i]; y[i] += sy[i];
        }
        for (int it = 0; it < 6; it++) {
            for (int32_t i = 0; i < G * G; i++) head[i] = -1;
            for (int32_t i = 0; i < n; i++) {
                const float q = root(x[i] * x[i] + y[i] * y[i]);
                if (q > wall) { x[i] *= wall / q; y[i] *= wall / q; }
                const int32_t c = clampi((int32_t)((y[i] + 1.f) * (G / 2)), 0, G - 1) * G + clampi((int32_t)((x[i] + 1.f) * (G / 2)), 0, G - 1);
                next[i] = head[c]; head[c] = i;
            }
            for (int32_t i = 0; i < n; i++) {
                const int32_t cx = clampi((int32_t)((x[i] + 1.f) * (G / 2)), 1, G - 2), cy = clampi((int32_t)((y[i] + 1.f) * (G / 2)), 1, G - 2);
                for (int32_t b = cy - 1; b <= cy + 1; b++) for (int32_t a = cx - 1; a <= cx + 1; a++) for (int32_t k = head[b * G + a]; k >= 0; k = next[k]) if (k < i) {
                    const float ex = x[i] - x[k], ey = y[i] - y[k], q = ex * ex + ey * ey;
                    packed[0] += it == 5 && q < least * least * 1.05f;
                    if (q >= least * least) continue;
                    const float l = root(q + 1e-12f), m = 0.5f * (least - l) / l;
                    x[i] += ex * m; y[i] += ey * m; x[k] -= ex * m; y[k] -= ey * m;
                }
            }
        }
        for (int32_t i = 0; i < n; i++) { r->tow[d][i][0] = (int16_t)(x[i] * 16384.f); r->tow[d][i][1] = (int16_t)(y[i] * 16384.f); }
    }
}

/* ── the leaf, and the shreds cut from it ──────────────────────────────────────────────────────── */

FN float dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
FN void unit(float v[3]) { const float k = 1.f / root(dot(v, v) + 1e-20f); v[0] *= k; v[1] *= k; v[2] *= k; }
static void leaf(SmokeRoll *r) {
    enum { L = ROLL_LEAF };
    static float h[L][L];
    __builtin_memset(h, 0, sizeof h);
    /* cells of the leaf bulge between its veins; the veins branch */
    for (int32_t q = 0; q < 5000; q++) { const int32_t cx = (int32_t)(rnd() & (L - 1)), cy = (int32_t)(rnd() & (L - 1)); const float s = 2.f + 3.f * u1();
        for (int32_t b = -5; b <= 5; b++) for (int32_t a = -5; a <= 5; a++) { const float d = 1.f - (float)(a * a + b * b) / (s * s); if (d > 0.f) { float *o = &h[(cy + b) & (L - 1)][(cx + a) & (L - 1)]; const float v = 0.8f * root(d) * s; if (v > *o) *o = v; } } }
    for (int32_t v = 0; v < 90; v++) { float x = u1() * L, y = u1() * L; int32_t a = (int32_t)(rnd() & 65535u), turn = (int32_t)(rnd() & 255u) - 128; const float w = v < 8 ? 2.6f : 1.2f; const int32_t len = v < 8 ? 300 : 60;
        for (int32_t i = 0; i < len; i++) { x += cosf_(a); y += sinf_(a); a += turn; turn += (int32_t)(rnd() & 31u) - 15;
            for (int32_t b = -3; b <= 3; b++) for (int32_t c = -3; c <= 3; c++) { const float d = 1.f - (float)(b * b + c * c) / (w * w + 0.5f); if (d > 0.f) { float *o = &h[((int32_t)y + b) & (L - 1)][((int32_t)x + c) & (L - 1)]; const float z = 3.f + 2.2f * w * d; if (z > *o) *o = z; } } } }
    for (int32_t y = 0; y < L; y++) for (int32_t x = 0; x < L; x++) r->leaf[y * L + x] = cell_of((h[y][(x + 1) & (L - 1)] - h[y][(x - 1) & (L - 1)]) * 0.30f, (h[(y + 1) & (L - 1)][x] - h[(y - 1) & (L - 1)][x]) * 0.30f, 0.55f + 0.05f * h[y][x], 0.f);
    levels(r->leaf, L, L, 4);
}
static void shreds(SmokeRoll *r) {
    enum { MOST = ROLL_SHREDS * ROLL_LINKS, G = 14, GZ = 28 };
    static int32_t head[GZ][G][G], next[MOST]; static float p[MOST][3], w[MOST][3], nn[MOST][3]; static int16_t of[MOST], at[MOST];
    const float STEP = 0.125f, AX[3] = { 0.095f, 0.066f, 0.024f }, wall = 0.93f;               /* half its width, its link, its thickness */
    int32_t n = 0;
    for (int32_t s = 0; s < ROLL_SHREDS; s++) {
        RollShred *q = &r->shred[s];
        const int32_t links = 8 + (int32_t)(rnd() % (ROLL_LINKS - 8)), a = (int32_t)(rnd() & 65535u), b = (int32_t)(rnd() & 65535u);
        const float tilt = 0.75f * u1() * u1() + 0.05f, c = root(1.f - tilt * tilt), rad = root(u1()) * 0.85f, z0 = u1() * ROLL_PERIOD;
        float d[3] = { tilt * cosf_(b), tilt * sinf_(b), (rnd() & 1u) ? c : -c }, m[3] = { rad * cosf_(a), rad * sinf_(a), z0 };
        q->links = (int16_t)links; q->leaf[0] = (int16_t)(rnd() & (ROLL_LEAF - 1)); q->leaf[1] = (int16_t)(rnd() & (ROLL_LEAF - 1)); q->turn = (int16_t)(rnd() & 3u);
        float v[3] = { u1() - 0.5f, u1() - 0.5f, 0.3f * (u1() - 0.5f) };
        const float e = dot(v, d); for (int k = 0; k < 3; k++) v[k] -= e * d[k];
        unit(v);
        for (int32_t i = 0; i < links; i++) {
            const float t = ((float)i - 0.5f * (float)links) * STEP;
            for (int k = 0; k < 3; k++) { p[n][k] = m[k] + d[k] * t; w[n][k] = v[k]; }
            of[n] = (int16_t)s; at[n] = (int16_t)i; n++;
        }
    }
    for (int it = 0; it < 48; it++) {
        __builtin_memset(head, 0xff, sizeof head);
        for (int32_t i = 0; i < n; i++) {
            const float h = root(p[i][0] * p[i][0] + p[i][1] * p[i][1]);
            if (h > wall) { p[i][0] *= wall / h; p[i][1] *= wall / h; }
            float z = p[i][2]; while (z < 0.f) z += ROLL_PERIOD; while (z >= ROLL_PERIOD) z -= ROLL_PERIOD;
            int32_t *c = &head[clampi((int32_t)(z * (GZ / ROLL_PERIOD)), 0, GZ - 1)][clampi((int32_t)((p[i][1] + 1.f) * (G / 2)), 0, G - 1)][clampi((int32_t)((p[i][0] + 1.f) * (G / 2)), 0, G - 1)];
            next[i] = *c; *c = i;
            /* the frame of a link: along its shred, across it, and out of it */
            const int32_t a = at[i] ? i - 1 : i, b = i + 1 < n && of[i + 1] == of[i] ? i + 1 : i;
            float t[3] = { p[b][0] - p[a][0], p[b][1] - p[a][1], p[b][2] - p[a][2] }; unit(t);
            const float e = dot(w[i], t); for (int k = 0; k < 3; k++) w[i][k] -= e * t[k];
            unit(w[i]);
            nn[i][0] = t[1] * w[i][2] - t[2] * w[i][1]; nn[i][1] = t[2] * w[i][0] - t[0] * w[i][2]; nn[i][2] = t[0] * w[i][1] - t[1] * w[i][0];
        }
        for (int32_t cz = 0; cz < GZ; cz++) for (int32_t cy = 0; cy < G; cy++) for (int32_t cx = 0; cx < G; cx++) for (int32_t i = head[cz][cy][cx]; i >= 0; i = next[i])
            for (int32_t b = 0; b < 27; b++) {
                const int32_t x = cx + b % 3 - 1, y = cy + b / 3 % 3 - 1; int32_t z = cz + b / 9 - 1;
                if (x < 0 || y < 0 || x >= G || y >= G) continue;
                z = z < 0 ? GZ - 1 : z >= GZ ? 0 : z;
                for (int32_t k = head[z][y][x]; k >= 0; k = next[k]) {
                    if (k >= i || (of[k] == of[i] && at[i] - at[k] < 3 && at[k] - at[i] < 3)) continue;
                    float d[3] = { p[i][0] - p[k][0], p[i][1] - p[k][1], p[i][2] - p[k][2] };
                    while (d[2] > ROLL_PERIOD * 0.5f) d[2] -= ROLL_PERIOD;
                    while (d[2] < -ROLL_PERIOD * 0.5f) d[2] += ROLL_PERIOD;
                    const float l2 = dot(d, d);
                    if (l2 > 0.037f || l2 < 1e-10f) continue;
                    const float l = root(l2); float o[3] = { d[0] / l, d[1] / l, d[2] / l };
                    const float wi = dot(w[i], o), ni = dot(nn[i], o), wk = dot(w[k], o), nk = dot(nn[k], o), ti = 1.f - wi * wi - ni * ni, tk = 1.f - wk * wk - nk * nk;
                    const float need = root(AX[0] * AX[0] * wi * wi + AX[2] * AX[2] * ni * ni + AX[1] * AX[1] * (ti > 0.f ? ti : 0.f)) + root(AX[0] * AX[0] * wk * wk + AX[2] * AX[2] * nk * nk + AX[1] * AX[1] * (tk > 0.f ? tk : 0.f));
                    packed[1] += it == 47 && l < need * 1.05f;
                    if (l >= need) continue;
                    /* they part along the way that is shortest for thin things: out of their faces */
                    const float side = ni >= 0.f ? 1.f : -1.f; float g[3];
                    for (int q = 0; q < 3; q++) g[q] = o[q] + 1.2f * side * nn[i][q];
                    unit(g);
                    const float m = 0.42f * (need - l);
                    for (int q = 0; q < 3; q++) { p[i][q] += m * g[q]; p[k][q] -= m * g[q]; w[i][q] -= 0.10f * wi * o[q]; w[k][q] -= 0.10f * wk * o[q]; }       /* and they turn flat on one another */
                }
            }
        for (int k = 0; k < 3; k++) for (int32_t i = 0; i + 1 < n; i++) if (of[i + 1] == of[i]) {                          /* a shred keeps its length, and is stiff */
            float d[3] = { p[i + 1][0] - p[i][0], p[i + 1][1] - p[i][1], p[i + 1][2] - p[i][2] }; const float l = root(dot(d, d) + 1e-12f), m = 0.5f * (l - STEP) / l;
            for (int q = 0; q < 3; q++) { p[i][q] += m * d[q]; p[i + 1][q] -= m * d[q]; }
            if (i + 2 < n && of[i + 2] == of[i]) for (int q = 0; q < 3; q++) { const float mid = 0.5f * (p[i][q] + p[i + 2][q]) - p[i + 1][q]; p[i + 1][q] += 0.16f * mid; p[i][q] -= 0.08f * mid; p[i + 2][q] -= 0.08f * mid; }
        }
    }
    for (int32_t i = 0; i < n; i++) { const float h = root(p[i][0] * p[i][0] + p[i][1] * p[i][1]); if (h > 0.90f) { p[i][0] *= 0.90f / h; p[i][1] *= 0.90f / h; } }
    for (int32_t i = 0; i < n; i++) { RollLink *l = &r->shred[of[i]].link[at[i]]; for (int k = 0; k < 3; k++) { l->p[k] = p[i][k]; l->w[k] = w[i][k]; } }
}

static void sow(uint64_t seed, uint32_t part) { rs = ((uint32_t)(seed ^ (seed >> 32)) ^ part * UINT32_C(0x9E3779B1)) | 1u; for (int i = 0; i < 8; i++) rnd(); }
void smoke_roll_skin(SmokeSkin *r, uint64_t seed) { sow(seed, 2); skin(r); }
void smoke_roll(SmokeRoll *r, uint64_t seed) {
    smoke_roll_skin(&r->skin, seed);
    __builtin_memset(rests, 0, sizeof rests); packed[0] = packed[1] = 0;
    sow(seed, 1); paper(r); sow(seed, 3); leaf(r); sow(seed, 4); shreds(r); sow(seed, 5); tow(r);
    const float a_row = (float)ROLL_STEP * (float)SMOKE_TIP / (float)ROLL_V / (float)SMOKE_RADIUS;                /* a row of nodes, in radii */
    r->touch[0] = packed[0];
    for (int32_t b = 0; b < ROLL_B; b++) r->touch[b + 1] = r->touch[b] + rests[b] + (b >= ROLL_FROM ? (uint32_t)((float)packed[1] * a_row / ROLL_PERIOD) : 0u);
}
