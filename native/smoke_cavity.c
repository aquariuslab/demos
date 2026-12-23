/* smoke_cavity.c: what the smoke links to its cavity: its law, its light, its labels and what a hand may do.
 *
 * a hand takes the cigarette and carries it, or goes into the smoke and drags the air. either way it is a site at a date:
 * one where it starts, one every four dates while it moves, one where it ends, with the law drawing the line between. */
#include "cavity.h"
#include "smoke.h"
#include "smoke_light.h"

const uint32_t law_origin = 6;
const int32_t  law_pace = 60;
const int64_t  law_turns[2] = { -120, SMOKE_BURN + 900 };
const uint64_t law_seed[2] = { UINT64_C(0x51A701239E3779B9), 1 };

#define SCRATCH(w) ((void *)((uint8_t *)(w) + ((sizeof(SmokeWorld) + 63u) & ~(size_t)63u)))
enum { TAKE = 1, CARRY = 2, LEAVE = 3, DIP = 8, STIR = 9, LIFT = 10 };         /* kinds: channel 0 the cigarette, channel 1 the air */
enum { STEP = 4, GLIDE = 48 };

uint64_t law_bytes(void) { return ((sizeof(SmokeWorld) + 63u) & ~(size_t)63u) + smoke_scratch_bytes(); }
void     law_arrive(void *w, const uint64_t seed[2]) { smoke_arrive((SmokeWorld *)w, SCRATCH(w), seed); }
void     law_run(void *w, int32_t dates) { smoke_run((SmokeWorld *)w, SCRATCH(w), dates); }
int64_t  law_date(const void *w) { return ((const SmokeWorld *)w)->date; }
uint32_t law_live(const void *w) { return (uint32_t)smoke_live(SCRATCH(w)); }
uint64_t law_light_bytes(int32_t w, int32_t h, int32_t lane, int32_t lanes) { return smoke_light_bytes(w, h, lane, lanes, CAVITY_STRIPE); }
int32_t  law_light_mount(void *m, int32_t w, int32_t h, int32_t lane, int32_t lanes) { return smoke_light_mount(m, w, h, lane, lanes, CAVITY_STRIPE); }
uint32_t law_light(void *m, const void *sight, const int32_t view[CAVITY_VIEW]) { return smoke_light_frame(m, (const SmokeSight *)sight, SMOKE_TURN0 + view[0]); }
uint64_t law_sight_bytes(void) { return sizeof(SmokeSight); }
int64_t  law_sight_date(const void *s) { return ((const SmokeSight *)s)->date; }
/* what a date shows: where each parcel stands and how crowded it is there, how much smoke each eighth cell holds, the ember */
uint32_t law_see(const void *world, void *sight) {
    enum { B = 1024 };
    const SmokeWorld *w = (const SmokeWorld *)world;
    SmokeSight *s = (SmokeSight *)sight;
    const int32_t *n = smoke_density(SCRATCH(w));
    int32_t x[B], y[B], z[B], c[B];
    s->date = w->date; s->live = smoke_live(SCRATCH(w));
    smoke_ember(w, w->date, &s->ember[0], &s->ember[1], &s->ember[2]);
    enum { NX = SMOKE_NX + 4, NP = (SMOKE_NX + 4) * (SMOKE_NY + 4) };
    for (int k = 0; k < SMOKE_NZ / 2; k++) for (int j = 0; j < SMOKE_NY / 2; j++) for (int i = 0; i < SMOKE_NX / 2; i++) {
        const int32_t *q = n + (2 * k + 2) * NP + (2 * j + 2) * NX + 2 * i + 2;
        const int32_t m = s->live > 0 ? (q[0] + q[1] + q[NX] + q[NX + 1] + q[NP] + q[NP + 1] + q[NP + NX] + q[NP + NX + 1]) >> 6 : 0;
        s->thick[k][j][i] = (uint16_t)(m > 65535 ? 65535 : m);
    }
    for (int32_t i = 0; i < s->live; i += B) {
        const int32_t m = smoke_places(SCRATCH(w), i, s->live - i < B ? s->live - i : B, x, y, z, c);
        for (int32_t k = 0; k < m; k++) { uint16_t *p = s->parcel[i + k]; p[0] = (uint16_t)x[k]; p[1] = (uint16_t)y[k]; p[2] = (uint16_t)(z[k] >> 1); p[3] = (uint16_t)(c[k] > 65535 ? 65535 : c[k]); }
    }
    return (uint32_t)(offsetof(SmokeSight, parcel) + (size_t)s->live * 8u);
}

void law_digest(const void *w, uint64_t out[2]) {
    const uint64_t *q = (const uint64_t *)w;
    uint64_t a = UINT64_C(0xcbf29ce484222325), b = UINT64_C(0x9E3779B97F4A7C15);
    for (size_t i = 0; i < sizeof(SmokeWorld) / 8u; i++) { a = (a ^ q[i]) * UINT64_C(0x100000001b3); a ^= a >> 29; b = (b + q[i]) * UINT64_C(0xBF58476D1CE4E5B9); b ^= b >> 32; }
    out[0] = a; out[1] = b;
}
/* every register: 254 sites in order, its count, and both folds */
uint32_t law_audit(const void *world) {
    const SmokeWorld *w = (const SmokeWorld *)world;
    uint32_t bad = 0;
    for (int f = 0; f < 2; f++) for (int r = 0; r < SMOKE_REGISTERS; r++) {
        const uint64_t *q = w->film[f][r];
        const uint32_t *head = (const uint32_t *)(const void *)(q + 2);
        uint32_t fb = 0, fo = 0, n = 0;
        for (int i = 0; i < SMOKE_SLOTS; i++) {
            const uint64_t b = q[4 + 2 * i], o = q[5 + 2 * i];
            fb ^= (uint32_t)((b ^ (b >> 23) ^ (b >> 46)) & 0x7fffffu); fo ^= (uint32_t)((o ^ (o >> 23) ^ (o >> 46)) & 0x7fffffu);
            n += !i || q[2 + 2 * i] < b || (q[2 + 2 * i] == b && q[3 + 2 * i] < o);
        }
        bad += n != SMOKE_SLOTS || head[1] != (UINT32_C(0x3f800000) | SMOKE_SLOTS) || head[2] != (UINT32_C(0x3f800000) ^ fb) || head[3] != (UINT32_C(0x3f800000) ^ fo);
    }
    return bad;
}
/* the chamber in 8, 64, 512 or 4,096 cells: how many parcels each holds */
void law_labels(const void *w, uint32_t labels_log2, uint32_t *counts) {
    enum { B = 1024 };
    int32_t x[B], y[B], z[B], c[B];
    const uint32_t a = labels_log2 / 3u;
    for (uint32_t i = 0; i < (UINT32_C(1) << (3u * a)); i++) counts[i] = 0;
    const int32_t live = smoke_live(SCRATCH(w));
    for (int32_t i = 0; i < live; i += B) {
        const int32_t n = smoke_places(SCRATCH(w), i, live - i < B ? live - i : B, x, y, z, c);
        for (int32_t k = 0; k < n; k++) counts[(((uint32_t)z[k] >> (17u - a)) << (2u * a)) | (((uint32_t)y[k] >> (16u - a)) << a) | ((uint32_t)x[k] >> (16u - a))]++;
    }
}
int32_t law_read(const void *w, const CavityOrder *o, int32_t out[CAVITY_READINGS - 4]) {
    (void)w; (void)o;
    for (int i = 0; i < CAVITY_READINGS - 4; i++) out[i] = 0;
    return 0;
}

/* ── where the hands hold it ───────────────────────────────────────────────────────────────────── */

static int32_t clampi(int32_t v, int32_t a, int32_t b) { return v < a ? a : v > b ? b : v; }
static uint64_t place_word(int32_t x, int32_t y, int32_t z) { return (uint64_t)((uint32_t)x >> 2) | ((uint64_t)((uint32_t)y >> 2) << 14) | ((uint64_t)((uint32_t)z >> 5) << 28); }
static void place_of(uint64_t w, int32_t p[3]) { p[0] = (int32_t)(w & 16383u) << 2; p[1] = (int32_t)((w >> 14) & 16383u) << 2; p[2] = (int32_t)((w >> 28) & 4095u) << 5; }

void smoke_carried(const SmokeWorld *w, int64_t t, int32_t *x, int32_t *y, int32_t *z) {
    const CavityInput *l;
    int32_t i = inputs_last(0, t, &l), p[3], q[3];
    (void)w;
    *x = SMOKE_WX / 2; *y = SMOKE_WX / 2; *z = 0;
    if (i < 0) return;
    place_of(l[i].word, p);
    const int32_t s = (int32_t)(t - l[i].date < 4096 ? t - l[i].date : 4096) + 1;
    if (l[i].kind == CARRY && i > 0 && s < STEP) { place_of(l[i - 1].word, q); for (int k = 0; k < 3; k++) p[k] = q[k] + (p[k] - q[k]) * s / STEP; }
    if (l[i].kind == LEAVE) { const int32_t u = s < GLIDE ? s : GLIDE; p[2] -= (int32_t)((int64_t)p[2] * u * u * (3 * GLIDE - 2 * u) / ((int64_t)GLIDE * GLIDE * GLIDE)); }
    *x = p[0]; *y = p[1]; *z = p[2];
}
/* a finger in the smoke at date t: place and speed on the camera's plane, and how the plane stood */
int32_t smoke_stirred(const SmokeWorld *w, int64_t t, int32_t out[5]) {
    const CavityInput *l;
    const int32_t i = inputs_last(1, t, &l);
    (void)w;
    if (i < 1 || l[i].kind != STIR || t - l[i].date >= STEP) return 0;
    const int32_t s = (int32_t)(t - l[i].date) + 1;
    const int32_t r1 = ((int32_t)(l[i].word & 32767u) - 16384) * 4, z1 = (int32_t)((l[i].word >> 15) & 32767u) * 4;
    const int32_t r0 = ((int32_t)(l[i - 1].word & 32767u) - 16384) * 4, z0 = (int32_t)((l[i - 1].word >> 15) & 32767u) * 4;
    out[0] = r0 + (r1 - r0) * s / STEP; out[1] = z0 + (z1 - z0) * s / STEP;
    out[2] = clampi((r1 - r0) / STEP, -4095, 4095); out[3] = clampi((z1 - z0) / STEP, -4095, 4095);
    out[4] = (int32_t)(l[i].word >> 30);
    return 1;
}

/* ── the touch ─────────────────────────────────────────────────────────────────────────────────── */

int32_t law_touch(CavityHand *h) {
    float s, cx, cy, c, n;
    smoke_light_view(h->w, h->h, SMOKE_TURN0 + h->view[0], &s, &cx, &cy, &c, &n);
    const float px = ((float)h->x - cx) / s, up = 1.f - ((float)h->y - cy) / s, css = (float)h->dpr16 / (16.f * s);
    int32_t x, y, z;
    if (h->phase == LAW_DOWN) {
        smoke_carried((const SmokeWorld *)0, h->date, &x, &y, &z);
        const float fx = (float)x / SMOKE_WX - 0.5f, fy = (float)y / SMOKE_WX - 0.5f, at = fx * c - fy * n, foot = (float)z / SMOKE_WX, tip = foot + (float)SMOKE_TIP / SMOKE_WX;
        const float wide = 0.5f * ((c < 0.f ? -c : c) + (n < 0.f ? -n : n));
        h->word[0] = x; h->word[1] = y; h->word[2] = z;
        if (px > at - 26.f * css && px < at + 26.f * css && up > foot - 26.f * css && up < tip + 14.f * css) h->mode = 1;
        else if (px > -wide && px < wide && up > 0.f && up < 2.f) h->mode = 2;
        else { h->mode = 3; h->word[0] = h->view[0]; }
        return h->mode < 3 ? 1 : 2;
    }
    if (h->mode == 3) { h->view[0] = clampi(h->word[0] + (int32_t)((float)(h->x - h->x0) / s * 900.f), -1024 - SMOKE_TURN0, 1024 - SMOKE_TURN0); return h->phase != LAW_UP; }
    const int first = h->last == INT64_MIN, over = h->phase == LAW_UP;
    if (!first && h->date < h->last + (over ? 1 : STEP)) return 1;
    uint64_t w;
    if (h->mode == 1) {
        const float dx = (float)(h->x - h->x0) / s * SMOKE_WX, dz = (float)(h->y0 - h->y) / s * SMOKE_WX;
        x = clampi(h->word[0] + (int32_t)(first ? 0.f : dx * c), SMOKE_RADIUS + 256, SMOKE_WX - SMOKE_RADIUS - 256);
        y = clampi(h->word[1] - (int32_t)(first ? 0.f : dx * n), SMOKE_RADIUS + 256, SMOKE_WX - SMOKE_RADIUS - 256);
        z = clampi(h->word[2] + (int32_t)(first ? 0.f : dz), 0, SMOKE_WZ - SMOKE_TIP - 6144);
        w = place_word(x, y, z);
    } else {
        const int32_t r = clampi((int32_t)(px * SMOKE_WX), -65536, 65532), v = clampi((int32_t)(up * SMOKE_WX), 0, SMOKE_WZ - 4);
        w = (uint64_t)(uint32_t)((r >> 2) + 16384) | ((uint64_t)((uint32_t)v >> 2) << 15) | ((uint64_t)((uint32_t)((SMOKE_TURN0 + h->view[0]) / 4) & 1023u) << 30);
    }
    const uint32_t base = h->mode == 1 ? TAKE : DIP;
    if (over) {
        if (first) return 0;
        inputs_add(h->date, base + 2u, h->mode == 1 ? h->last_word : w);
        return 0;
    }
    if (!first && w == h->last_word) return 1;
    if (inputs_add(h->date, first ? base : base + 1u, w) != 0) return over ? 0 : 1;
    h->last = h->date; h->last_word = w;
    return 1;
}
