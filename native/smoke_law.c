/* smoke_law.c: the smoke of one cigarette in a sealed chamber.
 *
 * the smoke is 65,024 parcels in two films, 512 qbit registers, 2,097,152 bytes. a parcel stands once in each film as
 * one flipped site among 10^30: its bank is its place, its offset its circulation, its side of the glass and its name.
 * the site is the parcel. nothing else stores it.
 *
 * a date reads one film and moves the other:
 *
 *     film b  +=  wind(film a)        wind: the air the smoke of that film drags with it, solved over the whole chamber
 *     circ b  +=  heat(film a)        heat: warm smoke lifts, so a difference of heat across a parcel turns the air
 *
 * and the next date reads the other film. neither line reads what it writes, so each is undone by its own subtraction,
 * whatever the wind is. when a pair of dates closes, the difference between the films is turned about the origin by a
 * lifted rotation drawn from the date. their middle stands, so the smoke stands, and no direction of the flow can pull
 * the films apart. a date out and a date back is the same 2,097,152 bytes.
 *
 * the circulation has all three of its components, so a breath rolls up into a ring and goes on by itself, and air a finger
 * has turned keeps turning. a parcel the lungs hold rests in the magazine until its date.
 *
 * a parcel moves for 1,500 dates and then rests where it is. it is asked nothing more and costs nothing more, its site
 * stands, and on the way back it goes on from there. a register the law touches stays open while it runs and is written in
 * its canonical bytes when somebody asks for them, so nothing is packed only to be unpacked.
 *
 * integers only. what a rounding leaves over is carried by a dither drawn from the parcel and the date, the same on the way
 * back. */
#include "cavity.h"
#include "smoke.h"
#include "smoke_roll.h"
#include "cavity_vec.h"

#define FN static inline __attribute__((unused))
#define LV 6
enum { SX = SMOKE_NX + 4, SY = SMOKE_NY + 4, SZ = SMOKE_NZ + 4, PLANE = SX * SY, NODES = PLANE * SZ };
#define TWO_X (2 * SMOKE_WX)
#define TWO_Z (2 * SMOKE_WZ)
#define ONE UINT32_C(0x3f800000)
#define RADIX UINT64_C(1000000000000000)

typedef struct { int32_t nx, ny, nz, sx, sy; int32_t *w[3], *p[3]; } Level;
typedef struct { int32_t y0, y1, z0, z1, x0, x1; } Box;          /* x0 and x1 in eights */
enum { WALK_BINS = (SMOKE_NX / 2) * (SMOKE_NY / 2) * (SMOKE_NZ / 2), WALK_EVERY = 32 };

typedef struct {
    int32_t x[2][SMOKE_N], y[2][SMOKE_N], z[2][SMOKE_N], cx[2][SMOKE_N], cy[2][SMOKE_N], cz[2][SMOKE_N];   /* the open registers */
    uint8_t order[2][SMOKE_REGISTERS][SMOKE_SLOTS];                                         /* names by rank */
    int32_t dx[SMOKE_N], dy[SMOKE_N], dz[SMOKE_N], kx[SMOKE_N], ky[SMOKE_N], near_n[SMOKE_N], born[SMOKE_N], out[SMOKE_N];
    SmokePlan plan;
    SmokeKept kept;
    SmokeSkin skin; int32_t skinned, lost;                                                  /* the pieces its ash comes in; grains that did not come back as they left */
    uint16_t heat[SMOKE_AGES];
    int32_t n[NODES], b[NODES], t1[NODES], t2[NODES];
    int32_t field[2][3][NODES + NODES / 4];
    Level lv[LV];
    int32_t open_live, open_n, held[2], stale; int64_t walk_date;
    int32_t walk[SMOKE_N], walked; uint32_t bins[WALK_BINS + 1];    /* the parcels in the order of their cells, so a date walks the chamber once */
} Scratch;

uint64_t smoke_scratch_bytes(void) { return sizeof(Scratch); }

FN uint64_t mix64(uint64_t z) {
    z += UINT64_C(0x9E3779B97F4A7C15);
    z = (z ^ (z >> 30)) * UINT64_C(0xBF58476D1CE4E5B9);
    z = (z ^ (z >> 27)) * UINT64_C(0x94D049BB133111EB);
    return z ^ (z >> 31);
}
FN int32_t into(int32_t v, int32_t two) { return v & (two - 1); }                      /* the torus that covers the box twice */
FN int32_t apart(int32_t a, int32_t b, int32_t two) { return into(a - b + two / 2, two) - two / 2; }
FN int32_t halve(int32_t v) { return v / 2; }
FN int32_t at_index(const Level *l, int32_t i, int32_t j, int32_t k) { return ((k + 2) * l->sy + (j + 2)) * l->sx + i + 2; }

/* ── the registers ─────────────────────────────────────────────────────────────────────────────── */

FN uint32_t fold23(uint64_t v) { return (uint32_t)((v ^ (v >> 23) ^ (v >> 46)) & UINT64_C(0x7fffff)); }

static void film_open(const SmokeWorld *w, Scratch *s, int f, int32_t from, int32_t to) {
    for (int32_t r = from; r < to; r++) {
        const uint64_t *q = w->film[f][r] + 4;
        const int32_t base = r * SMOKE_SLOTS;
        for (int32_t i = 0; i < SMOKE_SLOTS; i++, q += 2) {
            const uint64_t bank = q[0], off = q[1];
            const int32_t at = base + (int32_t)(off & 255u);
            const int32_t x = (int32_t)(bank & 65535u), y = (int32_t)((bank >> 16) & 65535u), z = (int32_t)(bank >> 32);
            s->order[f][r][i] = (uint8_t)off;
            s->x[f][at] = off & 256u ? TWO_X - 1 - x : x;
            s->y[f][at] = off & 512u ? TWO_X - 1 - y : y;
            s->z[f][at] = off & 1024u ? TWO_Z - 1 - z : z;
            const uint64_t spin = off >> 11, high = spin / SMOKE_SPINS;
            s->cx[f][at] = (int32_t)(spin - high * SMOKE_SPINS) - SMOKE_SPIN;
            s->cz[f][at] = (int32_t)(high / SMOKE_SPINS) - SMOKE_SPIN;
            s->cy[f][at] = (int32_t)(high % SMOKE_SPINS) - SMOKE_SPIN;
        }
    }
}

/* writes the canonical register: sorted sites, count, both folds. the order of the last date is nearly the order of
 * this one, so the sort is a short walk. */
static void film_close(SmokeWorld *w, Scratch *s, int f, int32_t from, int32_t to) {
    uint64_t kb[SMOKE_SLOTS], ko[SMOKE_SLOTS];
    for (int32_t r = from; r < to; r++) {
        const int32_t base = r * SMOKE_SLOTS;
        uint8_t *ord = s->order[f][r];
        uint32_t fb = 0, fo = 0;
        for (int32_t i = 0; i < SMOKE_SLOTS; i++) {
            const int32_t at = base + ord[i];
            const int32_t x = s->x[f][at], y = s->y[f][at], z = s->z[f][at];
            const uint32_t mx = x >= SMOKE_WX, my = y >= SMOKE_WX, mz = z >= SMOKE_WZ;
            const uint64_t bank = (uint64_t)(uint32_t)(mx ? TWO_X - 1 - x : x) | ((uint64_t)(uint32_t)(my ? TWO_X - 1 - y : y) << 16)
                                | ((uint64_t)(uint32_t)(mz ? TWO_Z - 1 - z : z) << 32);
            const uint64_t off = (uint64_t)ord[i] | (mx << 8) | (my << 9) | (mz << 10)
                               | (((uint64_t)(uint32_t)(s->cx[f][at] + SMOKE_SPIN) + SMOKE_SPINS * ((uint64_t)(uint32_t)(s->cy[f][at] + SMOKE_SPIN) + SMOKE_SPINS * (uint64_t)(uint32_t)(s->cz[f][at] + SMOKE_SPIN))) << 11);
            fb ^= fold23(bank); fo ^= fold23(off);
            int32_t j = i;
            while (j > 0 && (kb[j - 1] > bank || (kb[j - 1] == bank && ko[j - 1] > off))) { kb[j] = kb[j - 1]; ko[j] = ko[j - 1]; j--; }
            kb[j] = bank; ko[j] = off;
        }
        uint64_t *q = w->film[f][r];
        uint32_t *head = (uint32_t *)(void *)(q + 2);
        head[1] = ONE | (uint32_t)SMOKE_SLOTS; head[2] = ONE ^ fb; head[3] = ONE ^ fo;
        q += 4;
        for (int32_t i = 0; i < SMOKE_SLOTS; i++) { q[2 * i] = kb[i]; q[2 * i + 1] = ko[i]; ord[i] = (uint8_t)ko[i]; }
    }
}

/* ── what the paper and the lips give ──────────────────────────────────────────────────────────── */

FN int32_t spun(int32_t v) { return v > SMOKE_SPIN ? v - SMOKE_SPINS : v < -SMOKE_SPIN ? v + SMOKE_SPINS : v; }

/* the sites whose date this is leave the magazine for the paper's edge or for the breath, or go back */
static void given(const SmokeWorld *w, Scratch *s, int32_t pull, int32_t first, int32_t end, int64_t t, int sign) {
    if (first >= end) return;
    SmokePose o;
    smoke_pose(&s->plan, t, &o);
    for (int32_t i = first; i < end; i++) {
        int32_t at[3], spin[3];
        smoke_birth(&s->plan, w->seed[0], i, pull, &o, t, at, spin);
        for (int f = 0; f < 2; f++) {
            s->x[f][i] = into(s->x[f][i] + sign * (at[0] - SMOKE_WX / 2), TWO_X);
            s->y[f][i] = into(s->y[f][i] + sign * (at[1] - SMOKE_WX / 2), TWO_X);
            s->z[f][i] = into(s->z[f][i] + sign * at[2], TWO_Z);
            s->cx[f][i] = spun(s->cx[f][i] + sign * spin[0]); s->cy[f][i] = spun(s->cy[f][i] + sign * spin[1]); s->cz[f][i] = spun(s->cz[f][i] + sign * spin[2]);
        }
        if (sign > 0) s->walk[s->walked++] = i;
    }
}
/* who comes into the chamber on a date: some from the paper, some from the lips */
typedef struct { int32_t pull, first, end; } Group;
static int32_t comers(const Scratch *s, int64_t t, Group g[4]) {
    const SmokePlan *p = &s->plan;
    int32_t n = 0;
    if (t < 0) return 0;
    const int32_t a = smoke_burnt(p, t), b = smoke_burnt(p, t + 1);
    if (a < b && s->out[a] == s->born[a]) g[n++] = (Group){ -1, a, b };
    for (int32_t k = p->pulls - 1; k >= 0 && n < 4; k--) {
        const SmokePull *u = &p->pull[k];
        if (t < u->start || t >= u->start + u->span) continue;
        const int64_t d = t - u->start;                                       /* parcel j comes at start + j span / count */
        g[n++] = (Group){ k, u->first + (int32_t)((d * u->count + u->span - 1) / u->span), u->first + (int32_t)(((d + 1) * u->count + u->span - 1) / u->span) };
    }
    return n;
}
static void gives(const SmokeWorld *w, Scratch *s, int64_t t, int sign) {
    Group g[4];
    const int32_t n = comers(s, t, g);
    for (int32_t i = 0; i < n; i++) given(w, s, g[i].pull, g[i].first, g[i].end, t, sign);
}

/* ── the turn between the films ────────────────────────────────────────────────────────────────── */

static void films_turn(Scratch *s, int64_t t, int dir) {
    if (!(t & 1)) return;
    static const uint8_t perm[6][3] = { { 0, 1, 2 }, { 1, 2, 0 }, { 2, 0, 1 }, { 0, 2, 1 }, { 2, 1, 0 }, { 1, 0, 2 } };
    const uint64_t h = mix64((uint64_t)t ^ UINT64_C(0x5eed));
    const uint8_t *pm = perm[(h & 0xffffu) % 6u];
    int32_t sg[3], ta[2], sb[2];
    for (int k = 0; k < 3; k++) sg[k] = (h >> (16 + k)) & 1u ? -1 : 1;
    for (int k = 0; k < 2; k++) {                       /* tan(a/2) in 1/1024, and sin a = 2t/(1+t^2) */
        ta[k] = (int32_t)(((h >> (20 + 9 * k)) & 511u) * 847u >> 9) - 423;
        sb[k] = (2 * ta[k] * 1024) / 1024 * 1024 / (1024 + (ta[k] * ta[k]) / 1024);
    }
    const int32_t two[3] = { TWO_X, TWO_X, TWO_Z };
    int32_t *a[3] = { s->x[0], s->y[0], s->z[0] }, *b[3] = { s->x[1], s->y[1], s->z[1] };
    for (int32_t q = 0; q < s->walked; q++) {
        const int32_t i = s->walk[q];
        int32_t d[3], m[3], e[3];
        for (int k = 0; k < 3; k++) { d[k] = apart(a[k][i], b[k][i], two[k]); m[k] = b[k][i] + halve(d[k]); }
        if (dir > 0) {
            for (int k = 0; k < 3; k++) e[k] = sg[k] * d[pm[k]];
            e[0] -= s_round(e[1] * ta[0], 10); e[1] += s_round(e[0] * sb[0], 10); e[0] -= s_round(e[1] * ta[0], 10);
            e[1] -= s_round(e[2] * ta[1], 10); e[2] += s_round(e[1] * sb[1], 10); e[1] -= s_round(e[2] * ta[1], 10);
            for (int k = 0; k < 3; k++) d[k] = e[k];
        } else {
            for (int k = 0; k < 3; k++) e[k] = d[k];
            e[1] += s_round(e[2] * ta[1], 10); e[2] -= s_round(e[1] * sb[1], 10); e[1] += s_round(e[2] * ta[1], 10);
            e[0] += s_round(e[1] * ta[0], 10); e[1] -= s_round(e[0] * sb[0], 10); e[0] += s_round(e[1] * ta[0], 10);
            for (int k = 0; k < 3; k++) d[pm[k]] = sg[k] * e[k];
        }
        for (int k = 0; k < 3; k++) { b[k][i] = into(m[k] - halve(d[k]), two[k]); a[k][i] = into(b[k][i] + d[k], two[k]); }
    }
}

/* ── the wind ──────────────────────────────────────────────────────────────────────────────────── */

/* quadratic spline over the three nearest cells: weights in 1/1024 that sum to one, slopes in 1/2048 that sum to zero */
FN int32_t spline(int32_t p, int32_t w[3], int32_t d[3]) {
    const int32_t i = p >> SMOKE_CELL, e = 2 * (p & 1023) + 1 - 1024;
    w[0] = ((1024 - e) * (1024 - e)) >> 13; w[2] = ((1024 + e) * (1024 + e)) >> 13; w[1] = 1024 - w[0] - w[2];
    d[0] = e - 1024; d[1] = -2 * e; d[2] = 1024 + e;
    return i;
}

/* what fell outside comes back in with the parity of its field */
static void ghosts_in(int32_t *f, const Level *l, const Box *b, int px, int py, int pz) {
    const int32_t sx = l->sx, pl = l->sx * l->sy;
    for (int32_t k = b->z0 - 1; k <= b->z1; k++) for (int32_t j = b->y0 - 1; j <= b->y1; j++) {
        int32_t *r = f + at_index(l, 0, j, k);
        r[0] += px * r[-1]; r[l->nx - 1] += px * r[l->nx]; r[-1] = 0; r[l->nx] = 0;
    }
    for (int32_t k = b->z0 - 1; k <= b->z1; k++) {
        int32_t *r = f + at_index(l, -2, 0, k);
        if (b->y0 == 0) for (int32_t i = 0; i < sx; i++) { r[i] += py * r[i - sx]; r[i - sx] = 0; }
        r += (l->ny - 1) * sx;
        if (b->y1 == l->ny) for (int32_t i = 0; i < sx; i++) { r[i] += py * r[i + sx]; r[i + sx] = 0; }
    }
    if (b->z0 == 0) { int32_t *r = f + 2 * pl; for (int32_t i = 0; i < pl; i++) { r[i] += pz * r[i - pl]; r[i - pl] = 0; } }
    if (b->z1 == l->nz) { int32_t *r = f + (l->nz + 1) * pl; for (int32_t i = 0; i < pl; i++) { r[i] += pz * r[i + pl]; r[i + pl] = 0; } }
}

static void ghosts_out(int32_t *f, const Level *l, const Box *b, int px, int py, int pz) {
    const int32_t sx = l->sx, pl = l->sx * l->sy;
    for (int32_t k = b->z0; k < b->z1; k++) {
        for (int32_t j = b->y0; j < b->y1; j++) {
            int32_t *r = f + at_index(l, 0, j, k);
            r[-1] = px * r[0]; r[-2] = px * r[1]; r[l->nx] = px * r[l->nx - 1]; r[l->nx + 1] = px * r[l->nx - 2];
        }
        int32_t *r = f + at_index(l, -2, 0, k);
        if (b->y0 == 0) for (int32_t i = 0; i < sx; i++) { r[i - sx] = py * r[i]; r[i - 2 * sx] = py * r[i + sx]; }
        r += (l->ny - 1) * sx;
        if (b->y1 == l->ny) for (int32_t i = 0; i < sx; i++) { r[i + sx] = py * r[i]; r[i + 2 * sx] = py * r[i - sx]; }
    }
    if (b->z0 == 0) { int32_t *r = f + 2 * pl; for (int32_t i = 0; i < pl; i++) { r[i - pl] = pz * r[i]; r[i - 2 * pl] = pz * r[i + pl]; } }
    if (b->z1 == l->nz) { int32_t *r = f + (l->nz + 1) * pl; for (int32_t i = 0; i < pl; i++) { r[i + pl] = pz * r[i]; r[i + 2 * pl] = pz * r[i - pl]; } }
}

static void clear(int32_t *f, const Level *l, const Box *b) {      /* the box and two cells of rim */
    for (int32_t k = b->z0 - 2; k < b->z1 + 2; k++) {
        __builtin_memset(f + at_index(l, -2, b->y0 - 2, k), 0, (size_t)((b->y1 - b->y0 + 4) * l->sx) * 4u);
    }
}

static Box box_up(const Box *b, const Level *l, int32_t rim) {      /* the box one level coarser, with a rim, inside the level */
    Box o = { (b->y0 >> 1) - rim, ((b->y1 + 1) >> 1) + rim, (b->z0 >> 1) - rim, ((b->z1 + 1) >> 1) + rim, ((b->x0 >> 1) - rim) & ~7, ((b->x1 >> 1) + rim + 7) & ~7 };
    if (o.x0 < 0) o.x0 = 0;
    if (o.x1 > l->nx) o.x1 = l->nx;
    if (o.y0 < 0) o.y0 = 0;
    if (o.z0 < 0) o.z0 = 0;
    if (o.y1 > l->ny) o.y1 = l->ny;
    if (o.z1 > l->nz) o.z1 = l->nz;
    return o;
}

/* 1 4 6 4 1 over a stride, in sixteenths */
FN i4 blur5(const int32_t *p, int32_t st) {
    const i4 c = i4_load(p);
    return i4_round(i4_load(p - 2 * st) + i4_load(p + 2 * st) + ((i4_load(p - st) + i4_load(p + st) + c) << 2) + (c << 1), 4);
}

/* the stream function of the deposited circulation. 1/r is a sum of gaussians whose widths double, so each width is
 * laid on the lattice whose cell it spans, and the sum is gathered from the coarsest up. a plane is blurred along x and y
 * while it is near, and the third axis, the wider gaussians and the 17 bits the gather multiplies close in one pass. rows
 * run four cells at a time and may run into their own rim, which is written after them. */
static void wind(Scratch *s, int c, const Box *box, int px, int py, int pz) {
    Box b[LV];
    b[0] = *box;
    for (int v = 1; v < LV; v++) b[v] = box_up(&b[v - 1], &s->lv[v], 3);
    for (int v = 0; v + 1 < LV; v++) {
        const Level *a = &s->lv[v], *l = &s->lv[v + 1];
        const int32_t Y = a->sx, Z = a->sx * a->sy;
        clear(l->w[c], l, &b[v + 1]);
        for (int32_t k = b[v].z0 >> 1; k < (b[v].z1 + 1) >> 1; k++) for (int32_t j = b[v].y0 >> 1; j < (b[v].y1 + 1) >> 1; j++) {
            const int32_t *q = a->w[c] + at_index(a, b[v].x0, 2 * j, 2 * k);
            int32_t *o = l->w[c] + at_index(l, 0, j, k);
            for (int32_t i = b[v].x0 >> 1; i < (b[v].x1 + 1) >> 1; i += 4, q += 8) {
                const i4 e = i4_load(q) + i4_load(q + Y) + i4_load(q + Z) + i4_load(q + Z + Y), d = i4_load(q + 4) + i4_load(q + 4 + Y) + i4_load(q + 4 + Z) + i4_load(q + 4 + Z + Y);
                const i4 sum = __builtin_shufflevector(e, d, 0, 2, 4, 6) + __builtin_shufflevector(e, d, 1, 3, 5, 7);
                if (i + 4 <= l->nx) i4_store(o + i, sum); else for (int32_t n = i; n < l->nx; n++) o[n] = sum[n - i];
            }
        }
    }
    const i4 top = i4_set(131071);
    for (int v = LV - 1; v >= 0; v--) {
        const Level *l = &s->lv[v], *u = v < LV - 1 ? &s->lv[v + 1] : (const Level *)0;
        const int32_t Y = l->sx, Z = l->sx * l->sy;
        ghosts_out(l->w[c], l, &b[v], px, py, pz);
        for (int32_t k = b[v].z0 - 2; k < b[v].z1 + 2; k++) {
            for (int32_t j = b[v].y0 - 2; j < b[v].y1 + 2; j++) {
                const int32_t *q = l->w[c] + at_index(l, 0, j, k); int32_t *o = s->t1 + (j + 2) * Y + 2;
                for (int32_t i = b[v].x0; i < b[v].x1; i += 4) i4_store(o + i, blur5(q + i, 1));
            }
            for (int32_t j = b[v].y0; j < b[v].y1; j++) {
                const int32_t *q = s->t1 + (j + 2) * Y + 2; int32_t *o = s->t2 + at_index(l, 0, j, k);
                for (int32_t i = b[v].x0; i < b[v].x1; i += 4) i4_store(o + i, blur5(q + i, Y));
            }
        }
        for (int32_t k = b[v].z0; k < b[v].z1; k++) for (int32_t j = b[v].y0; j < b[v].y1; j++) {
            const int32_t *q = s->t2 + at_index(l, 0, j, k); int32_t *o = l->p[c] + at_index(l, 0, j, k);
            int32_t wide[SMOKE_NX / 2 + 12];
            if (u) {                                      /* trilinear from the eight nearest: 27, 9, 3, 1 of 64 */
                const int32_t dk = (k & 1) ? u->sx * u->sy : -u->sx * u->sy, dj = (j & 1) ? u->sx : -u->sx;
                const int32_t *r = u->p[c] + at_index(u, -1, j >> 1, k >> 1);
                for (int32_t i = b[v].x0 >> 1; i < (b[v].x1 >> 1) + 2; i += 4) i4_store(wide + i, 9 * i4_load(r + i) + 3 * (i4_load(r + i + dj) + i4_load(r + i + dk)) + i4_load(r + i + dj + dk));
            }
            for (int32_t i = b[v].x0; i < b[v].x1; i += 8) {
                i4 f = i4_round(blur5(q + i, Z), v), g = i + 4 < l->nx ? i4_round(blur5(q + i + 4, Z), v) : f;
                if (u) {
                    const i4 m = 3 * i4_load(wide + 1 + i / 2), lo = m + i4_load(wide + i / 2), hi = m + i4_load(wide + 2 + i / 2);
                    f += i4_round(__builtin_shufflevector(lo, hi, 0, 4, 1, 5), 6); g += i4_round(__builtin_shufflevector(lo, hi, 2, 6, 3, 7), 6);
                }
                if (v == 0) { f = i4_max(i4_min(i4_round(f, SMOKE_PSI), top), -top); g = i4_max(i4_min(i4_round(g, SMOKE_PSI), top), -top); }
                i4_store(o + i, f);
                if (i + 4 < l->nx) i4_store(o + i + 4, g);
            }
        }
        ghosts_out(l->p[c], l, &b[v], px, py, pz);
    }
}

/* v / 2^n in 64 bits, odd in v like the rest */
FN int64_t l_round(int64_t v, int n) { return (v + ((INT64_C(1) << n) >> 1) + (v >> 63)) >> n; }
enum { STIR_LOG2 = 13, STIR_R = 1 << STIR_LOG2, STIR_TURN = 1, COOLED = 1000 };                              /* a finger is eight cells wide */

/* ── one date ──────────────────────────────────────────────────────────────────────────────────── */

/* sums do not know the order they were added in, so the order is free: it follows the cells, and is made anew now and then.
 * the walk is every parcel that came into the chamber from one date to another, and nothing else. */
static void walk_make(Scratch *s, int f, int64_t from, int64_t to) {
    const int32_t *X = s->x[f], *Y = s->y[f], *Z = s->z[f], *out = s->out;
    const int32_t a = smoke_first(&s->plan, from - 1 + SMOKE_LIFE), n = smoke_burnt(&s->plan, to + 1);
    for (int32_t k = 0; k <= WALK_BINS; k++) s->bins[k] = 0;
#define BIN(i) (((uint32_t)((Z[i] < SMOKE_WZ ? Z[i] : TWO_Z - 1 - Z[i]) >> (SMOKE_CELL + 1)) * (SMOKE_NX / 2) * (SMOKE_NY / 2)) \
    + ((uint32_t)((Y[i] < SMOKE_WX ? Y[i] : TWO_X - 1 - Y[i]) >> (SMOKE_CELL + 1)) * (SMOKE_NX / 2)) + (uint32_t)((X[i] < SMOKE_WX ? X[i] : TWO_X - 1 - X[i]) >> (SMOKE_CELL + 1)))
    for (int32_t i = a; i < n; i++) if (out[i] >= from && out[i] <= to) s->bins[BIN(i) + 1]++;
    for (int32_t k = 0; k < WALK_BINS; k++) s->bins[k + 1] += s->bins[k];
    s->walked = (int32_t)s->bins[WALK_BINS];
    for (int32_t i = a; i < n; i++) if (out[i] >= from && out[i] <= to) s->walk[s->bins[BIN(i)]++] = i;
#undef BIN
}
static void walk_drop(Scratch *s, int64_t t) {                                  /* those that came on one date leave it */
    const int32_t *out = s->out, x = (int32_t)t;
    int32_t n = 0;
    for (int32_t q = 0; q < s->walked; q++) { const int32_t i = s->walk[q]; s->walk[n] = i; n += out[i] != x; }
    s->walked = n;
}
/* the walk of the date before this one, or of the one after it, becomes this one's. on the way out those whose time is up
 * leave it; on the way back they join it again and those that came leave it. */
static void walk_to(Scratch *s, int f, int64_t t, int dir) {
    if (dir > 0) {
        if (t % WALK_EVERY == 0 || s->walk_date != t - 1) walk_make(s, f, t - SMOKE_LIFE + 1, t - 1); else walk_drop(s, t - SMOKE_LIFE);
    } else if (s->walk_date != t) {
        Group g[4];
        if (t % WALK_EVERY == 0 || s->walk_date != t + 1) walk_make(s, f, t - SMOKE_LIFE + 1, t);
        else {
            walk_drop(s, t + 1);
            const int32_t n = comers(s, t + 1 - SMOKE_LIFE, g);
            for (int32_t k = 0; k < n; k++) for (int32_t i = g[k].first; i < g[k].end; i++) s->walk[s->walked++] = i;
        }
    }
    s->walk_date = t;
}
FN int32_t dithered(int32_t v, int n, uint32_t h) { return (v + (int32_t)(h & ((1u << n) - 1u))) >> n; }

static void smoke_date(SmokeWorld *w, Scratch *s, int dir) {
    const int64_t t = dir > 0 ? w->date : w->date - 1;                        /* the date entered, or undone */
    const int r = (int)(t & 1), m = r ^ 1;                                    /* the film read, the film moved */
    walk_to(s, r, t, dir);
    if (dir > 0) gives(w, s, t, +1); else films_turn(s, t, -1);
    const int32_t live = s->walked;
    const int third = live > 0 && s->plan.pulls && t >= s->plan.pull[0].start; /* until a breath has come nothing turns about the upright */
    if (live > 0) {
        const Level *l = &s->lv[0];
        int32_t *X = s->x[r], *Y = s->y[r], *Z = s->z[r];
        int32_t xlo = SMOKE_WX, xhi = 0, ylo = SMOKE_WX, yhi = 0, zlo = SMOKE_WZ, zhi = 0;
        for (int32_t q = 0; q < live; q++) {
            const int32_t i = s->walk[q];
            const int32_t x = X[i] < SMOKE_WX ? X[i] : TWO_X - 1 - X[i], y = Y[i] < SMOKE_WX ? Y[i] : TWO_X - 1 - Y[i], z = Z[i] < SMOKE_WZ ? Z[i] : TWO_Z - 1 - Z[i];
            if (x < xlo) xlo = x;
            if (x > xhi) xhi = x;
            if (y < ylo) ylo = y;
            if (y > yhi) yhi = y;
            if (z < zlo) zlo = z;
            if (z > zhi) zhi = z;
        }
        Box b = { ((ylo >> SMOKE_CELL) - 1) & ~1, ((yhi >> SMOKE_CELL) + 3) & ~1, ((zlo >> SMOKE_CELL) - 1) & ~1, ((zhi >> SMOKE_CELL) + 3) & ~1, ((xlo >> SMOKE_CELL) - 2) & ~7, ((xhi >> SMOKE_CELL) + 10) & ~7 };
        if (b.x0 < 0) b.x0 = 0;
        if (b.x1 > SMOKE_NX) b.x1 = SMOKE_NX;
        if (b.y0 < 0) b.y0 = 0;
        if (b.z0 < 0) b.z0 = 0;
        if (b.y1 > SMOKE_NY) b.y1 = SMOKE_NY;
        if (b.z1 > SMOKE_NZ) b.z1 = SMOKE_NZ;
        int32_t *N = s->n, *B = s->b, *G0 = s->lv[0].w[0], *G1 = s->lv[0].w[1], *G2 = s->lv[0].w[2];
        clear(N, l, &b); clear(B, l, &b); clear(G0, l, &b); clear(G1, l, &b);
        if (third) clear(G2, l, &b);
        /* the smoke of film r is laid on the chamber: how much, how warm, how it turns */
        for (int32_t q = 0; q < live; q++) {
            const int32_t i = s->walk[q];
            const int32_t mx = X[i] >= SMOKE_WX, my = Y[i] >= SMOKE_WX, mz = Z[i] >= SMOKE_WZ;
            int32_t wx[4], wy[3], wz[3], d[3];
            const int32_t a = spline(mx ? TWO_X - 1 - X[i] : X[i], wx, d), c = spline(my ? TWO_X - 1 - Y[i] : Y[i], wy, d), e = spline(mz ? TWO_Z - 1 - Z[i] : Z[i], wz, d);
            const int64_t age = t - s->out[i] + (s->out[i] == s->born[i] ? 0 : COOLED);
            const int32_t h = age < SMOKE_AGES ? s->heat[age] : 0;
            const int32_t gx = (my ^ mz ? -s->cx[r][i] : s->cx[r][i]) * (1 << SMOKE_SPIN_LOG2), gy = (mx ^ mz ? -s->cy[r][i] : s->cy[r][i]) * (1 << SMOKE_SPIN_LOG2);
            const int32_t gz = third ? (mx ^ my ? -s->cz[r][i] : s->cz[r][i]) * (1 << SMOKE_SPIN_LOG2) : 0;
            const int32_t ax = gx < 0 ? -gx : gx, ay = gy < 0 ? -gy : gy, az = gz < 0 ? -gz : gz;
            const i4 sx4 = i4_set(gx < 0 ? -1 : 0), sy4 = i4_set(gy < 0 ? -1 : 0), sz4 = i4_set(gz < 0 ? -1 : 0), vx = { wx[0], wx[1], wx[2], 0 };
            const int32_t at = at_index(l, a - 1, c - 1, e - 1);
            for (int kk = 0; kk < 3; kk++) for (int jj = 0; jj < 3; jj++) {
                const int32_t o = at + (kk * SY + jj) * SX, u = (wz[kk] * wy[jj] + 128) >> 8;
                i4_store(N + o, i4_load(N + o) + ((vx * u + 32) >> 6));
                if (h) i4_store(B + o, i4_load(B + o) + ((vx * ((h * u) >> 12) + 32) >> 6));
                const i4 qx = (vx * ((ax * u + 2048) >> 12) + 32) >> 6, qy = (vx * ((ay * u + 2048) >> 12) + 32) >> 6;
                i4_store(G0 + o, i4_load(G0 + o) + ((qx ^ sx4) - sx4));
                i4_store(G1 + o, i4_load(G1 + o) + ((qy ^ sy4) - sy4));
                if (gz) { const i4 qz = (vx * ((az * u + 2048) >> 12) + 32) >> 6; i4_store(G2 + o, i4_load(G2 + o) + ((qz ^ sz4) - sz4)); }
            }
        }
        ghosts_in(N, l, &b, 1, 1, 1); ghosts_in(B, l, &b, 1, 1, 1); ghosts_in(G0, l, &b, 1, -1, -1); ghosts_in(G1, l, &b, -1, 1, -1);
        ghosts_out(N, l, &b, 1, 1, 1); ghosts_out(B, l, &b, 1, 1, 1);
        wind(s, 0, &b, 1, -1, -1); wind(s, 1, &b, -1, 1, -1);
        if (third) { ghosts_in(G2, l, &b, -1, -1, 1); wind(s, 2, &b, -1, -1, 1); }
        const int32_t *P0 = s->lv[0].p[0], *P1 = s->lv[0].p[1], *P2 = s->lv[0].p[2];
        /* and read back where each parcel stands */
        for (int32_t q = 0; q < live; q++) {
            const int32_t i = s->walk[q];
            const int32_t mx = X[i] >= SMOKE_WX, my = Y[i] >= SMOKE_WX, mz = Z[i] >= SMOKE_WZ;
            int32_t wx[3], wy[3], wz[3], dx[3], dy[3], dz[3];
            const int32_t a = spline(mx ? TWO_X - 1 - X[i] : X[i], wx, dx), c = spline(my ? TWO_X - 1 - Y[i] : Y[i], wy, dy), e = spline(mz ? TWO_Z - 1 - Z[i] : Z[i], wz, dz);
            const int32_t at = at_index(l, a - 1, c - 1, e - 1);
            i4 pv = i4_set(0), pd = pv, qv = pv, qw = pv, n4 = pv, bw = pv, bd = pv, rd = pv, rw = pv;
            for (int kk = 0; kk < 3; kk++) for (int jj = 0; jj < 3; jj++) {
                const int32_t o = at + (kk * SY + jj) * SX;
                const int32_t ww = (wz[kk] * wy[jj] + 128) >> 8, zd = s_round(dz[kk] * wy[jj], 8), yd = s_round(wz[kk] * dy[jj], 8);
                const i4 p = i4_load(P0 + o), p1 = i4_load(P1 + o), n = i4_load(N + o) >> 6, bb = i4_load(B + o) >> 6;
                pv += p * zd; pd += p * yd; qv += p1 * zd; qw += p1 * ww;
                n4 += n * ww; bw += bb * ww; bd += bb * yd;
                if (third) { const i4 p2 = i4_load(P2 + o); rd += p2 * yd; rw += p2 * ww; }
            }
            pv = i4_round(pv, 10); pd = i4_round(pd, 10); qv = i4_round(qv, 10); qw = i4_round(qw, 10);
            n4 >>= 10; bw = i4_round(bw, 10); bd = i4_round(bd, 10);
            rd = i4_round(rd, 10); rw = i4_round(rw, 10);
            const int32_t v = pv[0] * wx[0] + pv[1] * wx[1] + pv[2] * wx[2] - (rw[0] * dx[0] + rw[1] * dx[1] + rw[2] * dx[2]);
            const int32_t u = rd[0] * wx[0] + rd[1] * wx[1] + rd[2] * wx[2] - (qv[0] * wx[0] + qv[1] * wx[1] + qv[2] * wx[2]);
            const int32_t h = (qw[0] * dx[0] + qw[1] * dx[1] + qw[2] * dx[2]) - (pd[0] * wx[0] + pd[1] * wx[1] + pd[2] * wx[2]);
            s->dx[i] = mx ? -s_round(u, SMOKE_WIND) : s_round(u, SMOKE_WIND);
            s->dy[i] = my ? -s_round(v, SMOKE_WIND) : s_round(v, SMOKE_WIND);
            s->dz[i] = mz ? -s_round(h, SMOKE_WIND) : s_round(h, SMOKE_WIND);
            const int32_t nn = ((n4[0] * wx[0] + n4[1] * wx[1] + n4[2] * wx[2]) >> 10) + 1;
            const int32_t by = (bd[0] * wx[0] + bd[1] * wx[1] + bd[2] * wx[2]) / nn, bx = (bw[0] * dx[0] + bw[1] * dx[1] + bw[2] * dx[2]) / nn;
            s->near_n[i] = nn;
            uint32_t hash = ((uint32_t)i * UINT32_C(0x9E3779B1)) ^ ((uint32_t)t * UINT32_C(0x85EBCA77));
            hash ^= hash >> 15; hash *= UINT32_C(0x2C1B3C6D); hash ^= hash >> 13;
            s->kx[i] = dithered(my ^ mz ? -by : by, SMOKE_LIFT + SMOKE_SPIN_LOG2, hash);
            s->ky[i] = dithered(mx ^ mz ? bx : -bx, SMOKE_LIFT + SMOKE_SPIN_LOG2, hash >> 8);
        }
        /* a finger drags the air: a stream function of its own speed, gone a few cells away, so nothing is compressed */
        int32_t f[5];
        if (smoke_stirred(t, f)) {
            const int32_t co = smoke_sin(f[4] + 16384), si = smoke_sin(f[4]);
            for (int32_t q = 0; q < live; q++) {
                const int32_t i = s->walk[q];
                const int32_t mx = X[i] >= SMOKE_WX, my = Y[i] >= SMOKE_WX, mz = Z[i] >= SMOKE_WZ;
                const int32_t ax = 2 * (mx ? TWO_X - 1 - X[i] : X[i]) + 1 - SMOKE_WX, ay = 2 * (my ? TWO_X - 1 - Y[i] : Y[i]) + 1 - SMOKE_WX;   /* halves from the axis */
                const int64_t pr = l_round((int64_t)ax * co - (int64_t)ay * si, 15) - f[0], pz = (mz ? TWO_Z - 1 - Z[i] : Z[i]) - f[1];
                const int64_t r2 = pr * pr + pz * pz;
                if (r2 >= INT64_C(32) * STIR_R * STIR_R) continue;
                const int64_t g = (INT64_C(65536) * STIR_R * STIR_R) / ((int64_t)STIR_R * STIR_R + r2), g2 = (g * g) >> 16, g3 = (g2 * g) >> 16;
                const int64_t cross = (int64_t)f[2] * pz - (int64_t)f[3] * pr;
                const int64_t ur = l_round((int64_t)f[2] * g2, 16) - l_round(l_round(4 * cross * pz, 12) * g3, 16 + 2 * STIR_LOG2 - 12);
                const int64_t uz = l_round((int64_t)f[3] * g2, 16) + l_round(l_round(4 * cross * pr, 12) * g3, 16 + 2 * STIR_LOG2 - 12);
                const int32_t ux = (int32_t)l_round(ur * co, 14), uy = -(int32_t)l_round(ur * si, 14);
                s->dx[i] += mx ? -ux : ux; s->dy[i] += my ? -uy : uy; s->dz[i] += mz ? -(int32_t)uz : (int32_t)uz;
                /* and the air goes on turning about the finger's edges when it has passed */
                const int64_t turn = l_round(l_round(cross, STIR_LOG2) * g2, 16) * STIR_TURN, tx = l_round(-turn * si, 14 + 6), ty = l_round(-turn * co, 14 + 6);
                s->kx[i] += (int32_t)(my ^ mz ? -tx : tx); s->ky[i] += (int32_t)(mx ^ mz ? -ty : ty);
            }
        }
        int32_t *MX = s->x[m], *MY = s->y[m], *MZ = s->z[m], *CX = s->cx[m], *CY = s->cy[m];
        for (int32_t q = 0; q < live; q++) {
            const int32_t i = s->walk[q];
            MX[i] = into(MX[i] + dir * s->dx[i], TWO_X); MY[i] = into(MY[i] + dir * s->dy[i], TWO_X); MZ[i] = into(MZ[i] + dir * s->dz[i], TWO_Z);
            CX[i] = spun(CX[i] + dir * s->kx[i]); CY[i] = spun(CY[i] + dir * s->ky[i]);
        }
    }
    if (dir > 0) films_turn(s, t, +1);
    else gives(w, s, t, -1);
    s->lost += smoke_ash_date(&w->ash, &s->skin, &s->plan, t, dir);
    w->date += dir;
}

static const SmokePlan *plan_of(const SmokeWorld *w, Scratch *s) {
    if (s->plan.age != inputs_age() || !s->plan.rates) { smoke_plan(&s->plan, w->seed[0]); smoke_dates(&s->plan, s->born, s->out); }
    return &s->plan;
}
const SmokePlan *smoke_plan_of(const SmokeWorld *w, void *scratch, const int32_t **born, const int32_t **out) {
    Scratch *s = (Scratch *)scratch;
    *born = s->born; *out = s->out;
    return plan_of(w, s);
}

int32_t smoke_first(const SmokePlan *p, int64_t t) { return smoke_burnt(p, t - SMOKE_LIFE - SMOKE_WAITS); }

/* the registers that hold what moves are opened once, and more of them as it goes on */
static void opened(const SmokeWorld *w, Scratch *s, int32_t from, int32_t to) {
    if (s->held[0] >= s->held[1]) { s->held[0] = from; s->held[1] = from; }
    for (int f = 0; f < 2; f++) { film_open(w, s, f, from < s->held[0] ? from : s->held[0], s->held[0]); film_open(w, s, f, s->held[1], to > s->held[1] ? to : s->held[1]); }
    if (from < s->held[0]) s->held[0] = from;
    if (to > s->held[1]) s->held[1] = to;
}
void smoke_close(SmokeWorld *w, void *scratch) {
    Scratch *s = (Scratch *)scratch;
    if (s->stale) for (int f = 0; f < 2; f++) film_close(w, s, f, s->held[0], s->held[1]);
    s->stale = 0;
}
void smoke_run(SmokeWorld *w, void *scratch, int32_t dates) {
    Scratch *s = (Scratch *)scratch;
    const int64_t to = w->date + dates, low = to < w->date ? to : w->date, high = to > w->date ? to : w->date;
    const uint32_t age = s->plan.age;
    const SmokePlan *p = plan_of(w, s);
    if (p->age != age) s->walk_date = INT64_MIN;                              /* other hands: who comes when is another list */
    opened(w, s, smoke_first(p, low) / SMOKE_SLOTS, (smoke_burnt(p, high) + SMOKE_SLOTS - 1) / SMOKE_SLOTS);
    for (int32_t k = 0; k < (dates < 0 ? -dates : dates); k++) smoke_date(w, s, dates < 0 ? -1 : 1);
    if (dates) s->stale = 1;
    s->open_n = smoke_burnt(p, w->date); s->open_live = 0;
    for (int32_t i = smoke_first(p, w->date); i < s->open_n; i++) s->open_live += s->out[i] < w->date && s->out[i] >= w->date - SMOKE_LIFE;
}

void smoke_arrive(SmokeWorld *w, void *scratch, const uint64_t seed[2]) {
    Scratch *s = (Scratch *)scratch;
    w->date = 0; w->seed[0] = seed[0]; w->seed[1] = seed[1]; w->pad = 0; s->walked = 0; s->plan.rates = 0; s->walk_date = INT64_MIN; s->held[0] = s->held[1] = 0; s->stale = 0;
    int32_t *at = &s->field[0][0][0], *pt = &s->field[1][0][0];
    for (int v = 0; v < LV; v++) {
        Level *l = &s->lv[v];
        l->nx = SMOKE_NX >> v; l->ny = SMOKE_NY >> v; l->nz = SMOKE_NZ >> v; l->sx = l->nx + 4; l->sy = l->ny + 4;
        const int32_t size = l->sx * l->sy * (l->nz + 4);
        for (int c = 0; c < 3; c++) { l->w[c] = at + c * (NODES + NODES / 4); l->p[c] = pt + c * (NODES + NODES / 4); }
        at += size; pt += size;
    }
    uint32_t h = 4096u << 16;                                                  /* heat halves every SMOKE_COOL dates */
    for (int32_t k = 0; k < SMOKE_AGES; k++) { s->heat[k] = (uint16_t)(h >> 16); h -= (uint32_t)(((uint64_t)h * SMOKE_COOL_Q32) >> 32); }
    for (int f = 0; f < 2; f++) for (int32_t r = 0; r < SMOKE_REGISTERS; r++) {
        uint64_t *q = w->film[f][r];
        q[0] = RADIX; q[1] = 0;
        uint32_t *head = (uint32_t *)(void *)(q + 2);
        head[0] = ONE;
        for (int32_t i = 0; i < SMOKE_SLOTS; i++) {
            const int32_t p = r * SMOKE_SLOTS + i;
            s->x[f][p] = SMOKE_WX / 2; s->y[f][p] = SMOKE_WX / 2; s->z[f][p] = 0; s->cx[f][p] = 0; s->cy[f][p] = 0; s->cz[f][p] = 0; s->order[f][r][i] = (uint8_t)i;
        }
    }
    for (int f = 0; f < 2; f++) film_close(w, s, f, 0, SMOKE_REGISTERS);
    s->open_live = 0; s->open_n = 0; s->lost = 0; s->kept.room = 0; s->kept.at = INT64_MIN;
    if (!s->skinned) { smoke_roll_skin(&s->skin, seed[0]); s->skinned = 1; }
    smoke_ash_new(&w->ash);
}

/* the middle of its films, folded into the chamber: where the light finds a parcel, and how crowded it is there */
int32_t smoke_place(const void *scratch, int32_t i, int32_t at[3]) {
    const Scratch *s = (const Scratch *)scratch;
    const int32_t a = into(s->x[1][i] + halve(apart(s->x[0][i], s->x[1][i], TWO_X)), TWO_X), b = into(s->y[1][i] + halve(apart(s->y[0][i], s->y[1][i], TWO_X)), TWO_X);
    const int32_t c = into(s->z[1][i] + halve(apart(s->z[0][i], s->z[1][i], TWO_Z)), TWO_Z);
    at[0] = a < SMOKE_WX ? a : TWO_X - 1 - a; at[1] = b < SMOKE_WX ? b : TWO_X - 1 - b; at[2] = c < SMOKE_WZ ? c : TWO_Z - 1 - c;
    return s->near_n[i];
}
const int32_t *smoke_density(const void *scratch) { return ((const Scratch *)scratch)->n; }
int32_t smoke_live(const void *scratch) { return ((const Scratch *)scratch)->open_live; }
int32_t smoke_lost(const void *scratch) { return ((const Scratch *)scratch)->lost; }
SmokeKept *smoke_kept(const void *scratch) { return (SmokeKept *)(uintptr_t)&((const Scratch *)scratch)->kept; }
void smoke_stats(const void *scratch, int32_t out[6]) {
    const Scratch *s = (const Scratch *)scratch;
    int32_t c = 0, d = 0, g = 0, p = 0; int64_t sum = 0;
    for (int32_t q = 0; q < s->walked; q++) {
        const int32_t i = s->walk[q];
        int32_t v = s->cz[0][i] < 0 ? -s->cz[0][i] : s->cz[0][i]; if (v > c) c = v;
        v = s->cx[0][i] < 0 ? -s->cx[0][i] : s->cx[0][i]; if (v > c) c = v;
        v = s->cy[0][i] < 0 ? -s->cy[0][i] : s->cy[0][i]; if (v > c) c = v;
        v = apart(s->x[0][i], s->x[1][i], TWO_X); v = v < 0 ? -v : v; if (v > d) d = v; sum += v;
        v = s->dz[i] < 0 ? -s->dz[i] : s->dz[i]; if (v > g) g = v;
    }
    for (int32_t i = 0; i < NODES; i++) { const int32_t v = s->lv[0].p[0][i] < 0 ? -s->lv[0].p[0][i] : s->lv[0].p[0][i]; if (v > p) p = v; }
    out[0] = c; out[1] = d; out[2] = g; out[3] = p; out[4] = s->open_live ? (int32_t)(sum / s->open_live) : 0; out[5] = s->open_live;
}
