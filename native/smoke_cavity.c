/* smoke_cavity.c: what the smoke links to its cavity: its law, its light, its labels and what a hand may do.
 *
 * what a finger touches is what it moves. on the cigarette it carries it, and a tap there knocks the ash off. in the
 * column it drags the air. anywhere else it is the lens that moves. the button pulls. each is a site at a date. */
#include "cavity.h"
#include "smoke.h"
#include "smoke_light.h"
#include "smoke_roll.h"
#include "cavity_vec.h"

const uint32_t law_origin = 6;
const int32_t  law_pace = 60;
const int64_t  law_turns[2] = { -120, SMOKE_BURN + 900 };
const int64_t  law_life = SMOKE_LIFE;
const uint64_t law_seed[2] = { UINT64_C(0x51A701239E3779B9), 1 };
/* it arrives looking down by six degrees, from a little over three widths away, with the table at the foot of the glass */
const CavityHome law_home = { { 0.5f, 0.5f, 0.60f }, 2.7f, 1.22f, 0.80f, -0.03f, 0.03f, 0, 1150, { -300, 15200 }, { -60000, 180000 }, 46000 };

#define SCRATCH(w) ((void *)((uint8_t *)(w) + ((sizeof(SmokeWorld) + 63u) & ~(size_t)63u)))
#define UNIT (1.f / 65536.f)
enum { TAKE = 1, CARRY = 2, LEAVE = 3, DIP = 8, STIR = 9, LIFT = 10, PULL = 16, LETGO = 17, TAP = 24, STEP = 4 };

uint64_t law_bytes(void) { return ((sizeof(SmokeWorld) + 63u) & ~(size_t)63u) + smoke_scratch_bytes(); }
void     law_arrive(void *w, const uint64_t seed[2]) { smoke_arrive((SmokeWorld *)w, SCRATCH(w), seed); }
void     law_run(void *w, int32_t dates) { smoke_run((SmokeWorld *)w, SCRATCH(w), dates); }
static const SmokeWorld *closed(const void *w) { smoke_close((SmokeWorld *)(uintptr_t)w, SCRATCH(w)); return (const SmokeWorld *)w; }    /* whoever asks for its bytes is given them */
int64_t  law_date(const void *w) { return ((const SmokeWorld *)w)->date; }
uint32_t law_live(const void *w) { return (uint32_t)smoke_live(SCRATCH(w)); }
uint32_t law_touching(const void *m, const void *s) { return smoke_touching(m, (const SmokeSight *)s); }
uint64_t law_light_bytes(int32_t w, int32_t h, int32_t lanes) { return smoke_light_bytes(w, h, lanes); }
int32_t  law_light_mount(void *m, int32_t w, int32_t h, int32_t lanes) { return smoke_light_mount(m, w, h, lanes); }
void     law_light_open(void *m, const void *a, const void *b, float between, int32_t w, int32_t h, const CavityOrder *o) {
    CavityLens l;
    cavity_lens(&l, w, h, o->open, o->view);
    smoke_light_open(m, (const SmokeSight *)a, (const SmokeSight *)b, between, &l);
}
uint32_t law_light_band(void *m, int32_t band, int whole) { return smoke_light_band(m, band, whole); }
uint64_t law_sight_bytes(void) { return sizeof(SmokeSight); }
int64_t  law_sight_date(const void *s) { return ((const SmokeSight *)s)->date; }

/* ── what a date shows ─────────────────────────────────────────────────────────────────────────── */

static float half2(float x) { return f4_exp2n(f4_set(x < -100.f ? -100.f : x))[0]; }
/* how hard it is drawn on: 1 at rest, near 5 at the end of a long pull, and gone when it has burnt out */
static float fire_of(const SmokePlan *p, int64_t t, int64_t last) {
    float f = 0.f;
    for (int32_t k = p->pulls - 1; k >= 0; k--) {
        const SmokePull *u = &p->pull[k];
        const int64_t from = u->t0 + u->in - 3;
        if (t <= from) continue;
        const float full = 1.f - half2(-(float)((t < u->t1 ? t : u->t1) - from) / 7.f), now = full * (t > u->t1 ? half2(-(float)(t - u->t1) / 14.f) : 1.f);
        if (now > f) f = now;
        if (t - from > 200) break;
    }
    const float alive = t < 0 ? 0.f : t <= last ? 1.f : t < last + 240 ? 1.f - (float)(t - last) / 240.f : 0.f;
    const float breath = 0.95f + (float)smoke_sin((int32_t)(t * 311)) * (0.030f / 16384.f) + (float)smoke_sin((int32_t)(t * 903)) * (0.020f / 16384.f);
    return (breath + 3.9f * f) * alive;
}
uint32_t law_see(const void *world, void *sight) {
    const SmokeWorld *w = (const SmokeWorld *)world;
    SmokeSight *s = (SmokeSight *)sight;
    const int32_t *born, *out, *n = smoke_density(SCRATCH(w));
    const SmokePlan *p = smoke_plan_of(w, SCRATCH(w), &born, &out);
    const int64_t t = w->date;
    static float gap[1024];
    if (gap[0] == 0.f) for (int32_t i = 0; i < 1024; i++) {                                    /* (1 / crowd)^(1/3) cells */
        const float g = 1.f / (((float)i + 0.5f) * (32.f / 1024.f) + 0.02f);
        float c = 1.f; for (int q = 0; q < 12; q++) c = (2.f * c + g / (c * c)) * (1.f / 3.f);
        gap[i] = c * 0.125f;
    }
    SmokePose o;
    smoke_pose(p, t, &o);
    static int32_t seen;
    s->date = t; s->n = smoke_burnt(p, t); s->from = smoke_first(p, t); s->seen = ++seen;
    uint32_t still = 2166136261u;
    for (int c = 0; c < 3; c++) {
        s->foot[c] = (float)o.foot[c] * UNIT; s->tip[c] = (float)o.tip[c] * UNIT; s->axis[c] = (float)o.axis[c] * (1.f / 16384.f); s->ex[c] = (float)o.ex[c] * (1.f / 16384.f); s->bend[c] = 0.f;
        still = (still ^ (uint32_t)o.foot[c]) * 16777619u; still = (still ^ (uint32_t)o.axis[c]) * 16777619u;
    }
    s->length = (float)(SMOKE_TIP - o.burnt) * UNIT;
    s->ash = (float)(w->ash.top - (SMOKE_TIP - o.burnt)) * UNIT; s->salt = w->ash.falls;
    {   /* the ash leans as it was laid, and the way it is thrown; and what has left the rod is where it is */
        int32_t lean[3]; smoke_lean(p, &w->ash, t, lean);
        for (int c = 0; c < 3; c++) s->bend[c] = (float)lean[c] * UNIT;
        const SmokeAsh *a = &w->ash;
        s->stirred = a->falls ? (int32_t)((t - a->fall[a->falls - 1].date < ASH_AWAKE ? t : a->fall[a->falls - 1].date + ASH_AWAKE) & 0x3fffffff) + 1 : 0;
        for (int32_t b = 0; b < ASH_BODIES; b++) {
            SmokeFallen *f = &s->ash_[b];
            f->age = -1.f;
            if (a->fell[b] < 0) continue;
            f->age = (float)(t - a->fell[b]); f->s = (float)(b < ROLL_PIECES ? 1 : 0);
            for (int g = 0; g < 3; g++) for (int c = 0; c < 3; c++) f->x[g][c] = (float)a->body[b].x[g][c] * (UNIT / ASH_ONE);
        }
    }
    s->fire = fire_of(p, t, born[SMOKE_N - 1]);
    {
        SmokeKept *k = smoke_kept(SCRATCH(w)); float *r = k->of, *c = k->of + 6; const float was = c[5], by = s->fire - was;
        if (!k->room || k->pose != still) { k->room = 1; k->pose = still; for (int e = 0; e < 3; e++) r[e] = s->tip[e]; r[3] = s->length; r[4] = s->ash; r[5] = s->fire; }
        if (k->at != t >> 2 || k->salt != s->salt || by * by > 0.0025f * was * was) { k->at = t >> 2; k->salt = s->salt; for (int e = 0; e < 3; e++) c[e] = s->bend[e]; c[3] = s->length; c[4] = s->ash; c[5] = s->fire; }
        __builtin_memcpy(&s->room, r, sizeof s->room); __builtin_memcpy(&s->coal, c, sizeof s->coal);
        uint32_t name[2] = { still, 2166136261u };
        for (int e = 0; e < 12; e++) { uint32_t v; __builtin_memcpy(&v, k->of + e, 4); name[e / 6] = (name[e / 6] ^ v) * 16777619u; }
        s->still = (int32_t)(name[0] & 0x7fffffffu); s->laid = (int32_t)((name[1] ^ (uint32_t)s->salt) & 0x7fffffffu);
    }
    s->pull = 0.f; s->lungs = 0.f;
    const int32_t k = smoke_pulling(p, t);
    if (k >= 0) {
        const float q = (float)(smoke_near(p, k, t) - SMOKE_HOLD) * (1.f / (float)(32768 - SMOKE_HOLD));
        s->pull = q < 0.f ? 0.f : q;                                                            /* the lens looks at the coal while it is at the lips, and past it when the breath goes */
    }
    enum { NX = SMOKE_NX + 4, NP = (SMOKE_NX + 4) * (SMOKE_NY + 4) };
    static uint16_t thick[SMOKE_NZ / 2][SMOKE_NY / 2][SMOKE_NX / 2];
    const int32_t live = smoke_live(SCRATCH(w));
    for (int c = 0; c < SMOKE_NZ / 2; c++) for (int j = 0; j < SMOKE_NY / 2; j++) for (int i = 0; i < SMOKE_NX / 2; i++) {
        const int32_t *q = n + (2 * c + 2) * NP + (2 * j + 2) * NX + 2 * i + 2;
        const int32_t m = live > 0 ? (q[0] + q[1] + q[NX] + q[NX + 1] + q[NP] + q[NP + 1] + q[NP + NX] + q[NP + NX + 1]) >> 6 : 0;
        thick[c][j][i] = (uint16_t)(m > 65535 ? 65535 : m);
    }
    /* the vapour over the coal is not yet smoke, and throws no shade */
    for (int c = (int)(s->tip[2] * 32.f) - 7; c < (int)(s->tip[2] * 32.f) + 8; c++) for (int j = 0; j < SMOKE_NY / 2 && c >= 0 && c < SMOKE_NZ / 2; j++) for (int i = 0; i < SMOKE_NX / 2; i++) {
        const float x = ((float)i + 0.5f) / 32.f - s->tip[0], y = ((float)j + 0.5f) / 32.f - s->tip[1], z = ((float)c + 0.5f) / 32.f - s->tip[2], q = (170.f * (x * x + y * y + z * z) - 0.4f) * 0.25f;
        if (q < 1.f) thick[c][j][i] = q <= 0.f ? 0 : (uint16_t)((float)thick[c][j][i] * q * q * (3.f - 2.f * q));
    }
    smoke_shade((const uint16_t (*)[SMOKE_NY / 2][SMOKE_NX / 2])thick, s);
    for (int32_t i = s->from; i < s->n; i++) {
        float *q = s->parcel[i - s->from];
        if (out[i] < t - SMOKE_LIFE) q[3] = -1.f;
        else if (out[i] < t) {
            int32_t at[3];
            const int32_t c = smoke_place(SCRATCH(w), i, at) >> 5;
            q[0] = ((float)at[0] + 0.5f) * UNIT; q[1] = ((float)at[1] + 0.5f) * UNIT; q[2] = ((float)at[2] + 0.5f) * UNIT;
            if (out[i] == born[i]) q[3] = (float)(t - out[i]) + gap[c > 1023 ? 1023 : c];
            else q[3] = (float)(t - out[i] + SMOKE_WAY + SMOKE_BREATH) + ((float)(int32_t)(gap[c > 1023 ? 1023 : c] * 32.f) + smoke_lump(p, w->seed[0], i, born[i])) * (1.f / 32.f);
        } else if (out[i] != born[i] && t > out[i] - SMOKE_WAY) {                              /* on its way from the lips to the chamber's wall, slowing as it comes */
            const int32_t b = smoke_pulling(p, born[i]);
            const SmokePull *u = &p->pull[b];
            int32_t at[3], spin[3];
            smoke_birth(p, w->seed[0], i, b, &o, out[i], at, spin);
            const int64_t j = i - u->first;
            const float early = (float)((j * u->span) % u->count) / (float)u->count, slow = 1.f - 0.01f * SMOKE_SLOWS;
            const float f = ((float)(t - out[i] + SMOKE_WAY) - early) / (float)SMOKE_WAY, e = f + slow * f * (1.f - f), back = (1.f - slow) * early / (float)SMOKE_WAY, wide = 0.14f + 0.86f * e;
            for (int c = 0; c < 3; c++) { const float way = (float)(u->wall[c] - u->lips[c]); q[c] = ((float)u->lips[c] + way * e + ((float)(at[c] - u->wall[c]) + way * back) * wide) * UNIT; }
            q[3] = f <= 0.f ? -1.f : (float)(t - out[i] + SMOKE_WAY + SMOKE_BREATH) + (2.f + smoke_lump(p, w->seed[0], i, born[i])) * (1.f / 32.f);
        } else q[3] = -1.f;
    }
    return (uint32_t)(offsetof(SmokeSight, parcel) + (size_t)(s->n - s->from) * 16u);
}

void law_digest(const void *w, uint64_t out[2]) {
    const uint64_t *q = (const uint64_t *)(const void *)closed(w);
    uint64_t a = UINT64_C(0xcbf29ce484222325), b = UINT64_C(0x9E3779B97F4A7C15);
    for (size_t i = 0; i < sizeof(SmokeWorld) / 8u; i++) { a = (a ^ q[i]) * UINT64_C(0x100000001b3); a ^= a >> 29; b = (b + q[i]) * UINT64_C(0xBF58476D1CE4E5B9); b ^= b >> 32; }
    out[0] = a; out[1] = b;
}
/* every register: 254 sites in order, its count, and both folds */
uint32_t law_audit(const void *world) {
    const SmokeWorld *w = closed(world);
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
    return bad + (uint32_t)smoke_lost(SCRATCH(world));                                          /* and every grain of ash that is back on the rod came back as it left */
}
/* the chamber in 8, 64, 512 or 4,096 cells: how many parcels each holds, of those that move and came between two dates */
void law_labels(const void *world, uint32_t labels_log2, int64_t after, int64_t before, uint32_t *counts) {
    const SmokeWorld *w = (const SmokeWorld *)world;
    const int32_t *born, *out;
    const SmokePlan *p = smoke_plan_of(w, SCRATCH(w), &born, &out);
    const uint32_t a = labels_log2 / 3u;
    for (uint32_t i = 0; i < (UINT32_C(1) << (3u * a)); i++) counts[i] = 0;
    const int32_t n = smoke_burnt(p, w->date);
    if (before > w->date) before = w->date;
    if (after < w->date - SMOKE_LIFE) after = w->date - SMOKE_LIFE;
    for (int32_t i = smoke_first(p, w->date); i < n; i++) if (out[i] < before && out[i] >= after) {
        int32_t at[3];
        smoke_place(SCRATCH(w), i, at);
        counts[(((uint32_t)at[2] >> (17u - a)) << (2u * a)) | (((uint32_t)at[1] >> (16u - a)) << a) | ((uint32_t)at[0] >> (16u - a))]++;
    }
}
int32_t law_read(const void *w, const CavityOrder *o, int32_t out[CAVITY_READINGS - 4]) {
    (void)w; (void)o;
    for (int i = 0; i < CAVITY_READINGS - 4; i++) out[i] = 0;
    return 0;
}

/* ── the hands ─────────────────────────────────────────────────────────────────────────────────── */

static SmokePlan plan;                                                                        /* the page's own, for where the cigarette is */
static const SmokePlan *hands(void) { if (plan.age != inputs_age() || !plan.rates) smoke_plan(&plan, law_seed[0]); return &plan; }
static int32_t clampi(int32_t v, int32_t a, int32_t b) { return v < a ? a : v > b ? b : v; }
static uint64_t place_word(int32_t x, int32_t y, int32_t z) { return (uint64_t)((uint32_t)x >> 2) | ((uint64_t)((uint32_t)y >> 2) << 14) | ((uint64_t)((uint32_t)z >> 5) << 28); }
static float away(float x, float y, float ax, float ay, float bx, float by) {                 /* from a point to a line between two */
    const float dx = bx - ax, dy = by - ay, u = ((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy + 1e-6f), t = u < 0.f ? 0.f : u > 1.f ? 1.f : u;
    const float px = x - ax - t * dx, py = y - ay - t * dy;
    return __builtin_sqrtf(px * px + py * py);
}
static uint64_t yaw_of(const CavityLens *l) {                                                  /* the turn whose sine and cosine the lens has, in 1/1024 */
    uint32_t best = 0; float most = -2.f;
    for (uint32_t i = 0; i < 1024u; i++) { const float d = (float)smoke_sin((int32_t)(i * 64u)) * -l->right[1] + (float)smoke_sin((int32_t)(i * 64u + 16384u)) * l->right[0]; if (d > most) { most = d; best = i; } }
    return best;
}

int32_t law_touch(CavityHand *h) {
    CavityLens l;
    cavity_lens(&l, h->w, h->h, h->open, h->view);
    const float css = (float)h->dpr16 / 16.f, x = (float)h->x, y = (float)h->y;
    SmokePose o;
    smoke_pose(hands(), h->date, &o);
    if (h->phase == LAW_DOWN) {
        float foot[3], tip[3], a[3], b[3], c_[3];
        for (int c = 0; c < 3; c++) { foot[c] = (float)o.foot[c] * UNIT; tip[c] = (float)o.tip[c] * UNIT; }
        const float over[3] = { tip[0], tip[1], tip[2] + 1.35f };
        h->mode = 0;
        const int seen = cavity_see(&l, foot, a) && cavity_see(&l, tip, b);
        if (seen && away(x, y, a[0], a[1], b[0], b[1]) < (float)SMOKE_RADIUS * UNIT * l.F * b[2] + 20.f * css) { h->mode = 1; h->word[3] = (int32_t)(b[2] * 65536.f); }
        /* the column stands over the coal and widens as it rises */
        if (!h->mode && seen && cavity_see(&l, over, c_)) {
            const float u = (b[1] - y) / (b[1] - c_[1] + 1e-3f);
            if (u > 0.f && u < 1.1f && away(x, y, b[0], b[1], c_[0], c_[1]) < (0.040f + 0.085f * u) * l.F * b[2] + 12.f * css) h->mode = 2;
        }
        if (!h->mode) return 0;
        int32_t at[3];
        smoke_carried(h->date, at);
        for (int c = 0; c < 3; c++) h->word[c] = at[c];
        return 1;
    }
    if (!h->mode) return 0;
    const int first = h->last == INT64_MIN, over = h->phase == LAW_UP;
    const float mx = (float)(h->x - h->x0), my = (float)(h->y - h->y0);
    if (first && mx * mx + my * my < 49.f * css * css) {                                       /* it has not moved: a tap, or not yet anything */
        if (!over) return 1;
        if (h->mode == 1 && h->held_ms < 420) { cavity_act(); inputs_add(h->date, TAP, yaw_of(&l) * 64u); }
        return 0;
    }
    if (!first && h->date < h->last + (over ? 1 : STEP)) return 1;
    uint64_t w;
    if (h->mode == 1) {
        const float k = 65536.f / (l.F * (float)h->word[3] * UNIT), dx = first ? 0.f : mx * k, dy = first ? 0.f : -my * k;
        const int above = l.ahead[2] < -0.72f;                                                  /* seen from above, up the glass is away along the table */
        const int32_t px = clampi(h->word[0] + (int32_t)(dx * l.right[0] + (above ? dy * l.up[0] : 0.f)), SMOKE_RADIUS + 256, SMOKE_WX - SMOKE_RADIUS - 256);
        const int32_t py = clampi(h->word[1] + (int32_t)(dx * l.right[1] + (above ? dy * l.up[1] : 0.f)), SMOKE_RADIUS + 256, SMOKE_WX - SMOKE_RADIUS - 256);
        w = place_word(px, py, above ? h->word[2] : clampi(h->word[2] + (int32_t)dy, 0, SMOKE_WZ - SMOKE_TIP - 6144));
    } else {
        float d[3];
        const float a = (x - l.cx) / l.F, b = (l.cy - y) / l.F, hx = -l.right[1], hy = l.right[0];
        for (int c = 0; c < 3; c++) d[c] = l.ahead[c] + a * l.right[c] + b * l.up[c];
        const float t = ((0.5f - l.at[0]) * hx + (0.5f - l.at[1]) * hy) / (d[0] * hx + d[1] * hy), r = (l.at[0] + t * d[0] - 0.5f) * l.right[0] + (l.at[1] + t * d[1] - 0.5f) * l.right[1];
        const int32_t pr = clampi((int32_t)(r * 65536.f), -65536, 65532), pz = clampi((int32_t)((l.at[2] + t * d[2]) * 65536.f), 0, SMOKE_WZ - 4);
        w = (uint64_t)(uint32_t)((pr >> 2) + 16384) | ((uint64_t)((uint32_t)pz >> 2) << 15) | (yaw_of(&l) << 30);
    }
    const uint32_t base = h->mode == 1 ? TAKE : DIP;
    if (over) { inputs_add(h->date, base + 2u, h->mode == 1 ? h->last_word : w); return 0; }
    if (!first && w == h->last_word) return 1;
    if (first) cavity_act();
    if (inputs_add(h->date, first ? base : base + 1u, w) != 0) return 1;
    h->last = h->date; h->last_word = w;
    return 1;
}

/* the button: down pulls it to the lips under the lens, up lets it go */
void law_button(const CavityHand *h) {
    if (h->phase == LAW_UP) { inputs_add(h->date, LETGO, 0); return; }
    if (h->phase != LAW_DOWN) return;
    CavityLens l;
    cavity_lens(&l, h->w, h->h, h->open, h->view);
    uint64_t w = 0;
    for (int c = 0; c < 3; c++) w |= (uint64_t)(uint32_t)clampi((int32_t)((l.at[c] - (c < 2 ? 0.5f : 0.f)) * 256.f + 2048.5f), 0, 4095) << (12 * c);
    w |= (uint64_t)(uint32_t)clampi((int32_t)((l.under * 27525.f - 5200.f) / 800.f + 0.5f), 0, 15) << 36;
    cavity_act();
    inputs_add(h->date, PULL, w);
}

/* the line of the dial: bits, and the looks it takes to read them */
int32_t law_line(char *out, const int32_t reading[CAVITY_READINGS], int64_t date) {
    (void)date;
    const int32_t n = cavity_fixed(out, (uint32_t)reading[0], 3);
    return n + cavity_words(out + n, " bits");
}
/* how full the lungs are at a date, in 1/65,536: they fill while it is drawn on and empty as the breath leaves the lips */
int32_t law_fill(int64_t t) {
    const int64_t full = (int64_t)smoke_lungs(hands(), t) * 65536 / (SMOKE_DRAW_MOST * SMOKE_DRAW + SMOKE_PIVOT * SMOKE_PER_DATE);
    return full > 65536 ? 65536 : (int32_t)full;
}
