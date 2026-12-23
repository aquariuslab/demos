/* softpoint.c: iso c11, integers only, no storage of its own and nothing imported. */
#include "softpoint.h"

#define TURN(w)  ((w) & 15u)
#define DOWN(w)  ((w) & 1u)
#define PAD(w)   ((w) & 0xfff0u)
#define PRIME UINT64_C(2147483647)

/* ── the glass's side ──────────────────────────────────────────────────────────────────────────── */

static int32_t named(const SpPlane *p, uint32_t name) {
    for (int32_t f = 0; f < SP_POINTS; f++) if (DOWN(p->glass[f].word) && p->glass[f].held == name) return f;
    return -1;
}
int32_t sp_put(SpPlane *p, uint32_t name, int32_t x, int32_t y, uint32_t pad4) {
    int32_t f = named(p, name);
    for (int32_t i = 0; f < 0 && i < SP_POINTS; i++) if (TURN(p->glass[i].word) == TURN(p->world[i].word) && !DOWN(p->glass[i].word)) f = i;     /* one the world has done with */
    if (f < 0) return -1;
    SpPoint *g = &p->glass[f];
    g->word = TURN(g->word + (DOWN(g->word) ? 0u : 1u)) | (pad4 > 4095u ? 4095u : pad4) << 4;
    g->x = x; g->y = y; g->held = name;
    return f;
}
int32_t sp_move(SpPlane *p, uint32_t name, int32_t x, int32_t y, uint32_t pad4) { return named(p, name) < 0 ? -1 : sp_put(p, name, x, y, pad4); }
int32_t sp_off(SpPlane *p, uint32_t name) {
    const int32_t f = named(p, name);
    if (f >= 0) p->glass[f].word = PAD(p->glass[f].word) | TURN(p->glass[f].word + 1u);
    return f;
}

/* ── the world's side ──────────────────────────────────────────────────────────────────────────── */

uint32_t sp_wake(const SpPlane *p, uint32_t f) {
    const SpPoint *g = &p->glass[f & 15u], *w = &p->world[f & 15u];
    if (TURN(g->word) != TURN(w->word)) return DOWN(w->word) ? SP_LEAVE : SP_MEET;                   /* the world takes one turn a date */
    if (!DOWN(w->word)) return SP_SLEEP;
    return g->x == w->x && g->y == w->y && PAD(g->word) == PAD(w->word) ? SP_SLEEP : SP_MOVE;
}
uint32_t sp_awake(const SpPlane *p) {
    uint32_t m = 0;
    for (uint32_t f = 0; f < SP_POINTS; f++) m |= (uint32_t)(sp_wake(p, f) != SP_SLEEP) << f;
    return m;
}
void sp_meet(SpPlane *p, uint32_t f, uint32_t held, uint32_t date) {
    const SpPoint *g = &p->glass[f & 15u];
    SpPoint *w = &p->world[f & 15u];
    w->x = g->x; w->y = g->y; w->held = held;
    w->word = TURN(w->word + 1u) | PAD(g->word) | date << 16;
}
void sp_take(SpPlane *p, uint32_t f) {
    const SpPoint *g = &p->glass[f & 15u];
    SpPoint *w = &p->world[f & 15u];
    w->x = g->x; w->y = g->y;
    if (TURN(g->word) == TURN(w->word)) w->word = (w->word & 0xffff000fu) | PAD(g->word);
    else { w->held = 0; w->word = TURN(w->word + 1u); }
}
uint32_t sp_stood(const SpPlane *p, uint32_t f, uint32_t date) { return (date - (p->world[f & 15u].word >> 16)) & 0xffffu; }

int64_t sp_gear(int64_t x, int64_t num, int64_t den) {
    const int64_t n = x * num, q = n / den;
    return q - (n % den < 0);
}
int64_t sp_give(const SpPlane *p, uint32_t f, uint32_t axis, int64_t num, int64_t den) {
    const SpPoint *g = &p->glass[f & 15u], *w = &p->world[f & 15u];
    return axis ? sp_gear(g->y, num, den) - sp_gear(w->y, num, den) : sp_gear(g->x, num, den) - sp_gear(w->x, num, den);
}
void sp_pair(const SpPlane *p, uint32_t a, uint32_t b, int64_t out[8]) {
    const SpPoint *side[2] = { p->glass, p->world };
    for (int s = 0; s < 2; s++) {
        const SpPoint *u = &side[s][a & 15u], *v = &side[s][b & 15u];
        out[4 * s] = (int64_t)u->x + v->x; out[4 * s + 1] = (int64_t)u->y + v->y; out[4 * s + 2] = (int64_t)v->x - u->x; out[4 * s + 3] = (int64_t)v->y - u->y;
    }
}

/* ── the pad ───────────────────────────────────────────────────────────────────────────────────── */

uint32_t sp_root(uint64_t v) {
    uint64_t r = 0, bit = UINT64_C(1) << 62;
    while (bit > v) bit >>= 2;
    for (; bit; bit >>= 2) { if (v >= r + bit) { v -= r + bit; r = (r >> 1) + bit; } else r >>= 1; }
    return (uint32_t)r;
}
uint32_t sp_dome(uint32_t a, uint64_t rr) { const uint64_t aa = (uint64_t)a * a; return rr < aa ? sp_root(aa - rr) : 0u; }
uint64_t sp_press(uint32_t a, uint32_t round) { const uint64_t v = (uint64_t)(a & 0xfffffu) * (a & 0xfffffu) * (a & 0xfffffu); return round ? v / round : 0u; }

/* each part is the difference of one potential, the floor of whole * (weight so far) / (all the weight), between its two
 * edges. so the parts add up to the whole whatever the weights are. */
uint64_t sp_share(int64_t whole, const uint32_t *weight, uint32_t n, int64_t *part) {
    uint64_t all = 0, sum = 0;
    for (uint32_t i = 0; i < n; i++) all += weight[i];
    if (!all) { for (uint32_t i = 0; i < n; i++) part[i] = 0; return 0; }
    /* whole = head * all + tail, so no product leaves 64 bits while the weights add up to less than 2^31 */
    const int64_t w = (int64_t)all, head = whole / w - (whole % w < 0), tail = whole - head * w;
    int64_t was = 0;
    for (uint32_t i = 0; i < n; i++) {
        sum += weight[i];
        const int64_t now = head * (int64_t)sum + (int64_t)((uint64_t)tail * sum / all);
        part[i] = now - was; was = now;
    }
    return all;
}

/* ── the passage and the seal ──────────────────────────────────────────────────────────────────── */

void sp_pass(uint32_t a[4], uint32_t b[4]) { for (int i = 0; i < 4; i++) { a[i] ^= b[i]; b[i] ^= a[i]; a[i] ^= b[i]; } }

static uint64_t mod(uint64_t v) { v = (v & PRIME) + (v >> 31); return v >= PRIME ? v - PRIME : v; }
void sp_seal(const SpPlane *p, const uint32_t key[4], uint32_t out[4]) {
    const uint32_t *w = (const uint32_t *)(const void *)p;
    for (int k = 0; k < 4; k++) {
        const uint64_t z = 2u + (uint64_t)key[k] % (PRIME - 3u);
        uint64_t s = 0;
        for (int i = SP_BYTES / 4 - 1; i >= 0; i--) { s = mod(mod(s * z) + (w[i] >> 16)); s = mod(mod(s * z) + (w[i] & 0xffffu)); }
        out[k] = (uint32_t)s;
    }
}

#if defined(__wasm__) && !defined(COLONY_CAVITY_SHIM)
static SpPlane plane; static uint32_t words[64]; static int64_t longs[64];
SP_API SpPlane  *sp_plane(void) { return &plane; }
SP_API uint32_t *sp_words(void) { return words; }
SP_API int64_t  *sp_longs(void) { return longs; }
#endif
