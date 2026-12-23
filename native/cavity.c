/* cavity.c: the slab, the lane's frame and the registers of the inputs. */
#include "cavity.h"
#include "liquidlight_core.h"
#include "qbit.h"

#define RADIX UINT64_C(1000000000000000)
#define LANE_ORIGIN UINT64_C(100000000000000)

static struct {
    uint32_t role, lane, lanes, w, h, visit, log_age, arrived, sight_n, mounts;
    uint8_t *world, *sight[2], *light, *arena;
    uint32_t span[3], row, was[4];
    CavityOrder order;
    CavityAnswer answer;
} C __attribute__((aligned(16)));

void *cavity_place(uint64_t bytes);
static uint64_t up64(uint64_t v) { return (v + 63u) & ~UINT64_C(63); }

/* ── the slab ──────────────────────────────────────────────────────────────────────────────────── */

#if defined(__wasm__)
extern uint8_t __heap_base;
void *cavity_place(uint64_t bytes) {                  /* the module grows its own memory and imports nothing */
    uint8_t *base = (uint8_t *)(((uintptr_t)&__heap_base + 63u) & ~(uintptr_t)63);
    const uint64_t need = ((uint64_t)(uintptr_t)base + bytes + 65535u) >> 16, have = __builtin_wasm_memory_size(0);
    if (need > have && __builtin_wasm_memory_grow(0, (size_t)(need - have)) == (size_t)-1) return (uint8_t *)0;
    return base;
}
#else
static uint8_t *given; static uint64_t given_bytes;
void cavity_give(void *p, uint64_t bytes) { given = (uint8_t *)p; given_bytes = bytes; }
void *cavity_place(uint64_t bytes) { return bytes <= given_bytes ? given : (uint8_t *)0; }
#endif

static LlConfig lattice(uint32_t w, uint32_t h, uint32_t lane, uint32_t lanes) {
    LlConfig c;
    __builtin_memset(&c, 0, sizeof c);
    c.width = w; c.height = h; c.flags = LL_CFG_SETTLED | LL_CFG_CODED | LL_CFG_FRAMEBUFFER;
    c.reserved = lane | (lanes << 8) | ((uint32_t)CAVITY_STRIPE_LOG2 << 16);
    return c;
}

static uint64_t parts(uint32_t w, uint32_t h, uint32_t lane, uint32_t lanes, uint32_t role, uint64_t at[5]) {
    const LlConfig c = lattice(w, h, lane, lanes);
    at[0] = role & CAVITY_LAW ? up64(law_bytes()) : 0u;
    at[1] = up64(law_sight_bytes());
    at[4] = role & CAVITY_LIGHT ? at[1] : 0u;
    at[2] = role & CAVITY_LIGHT ? up64(law_light_bytes((int32_t)w, (int32_t)h, (int32_t)lane, (int32_t)lanes)) : 0u;
    at[3] = role & CAVITY_LIGHT ? up64(ll_arena_bytes(&c)) : 0u;
    return at[0] + at[1] + at[4] + at[2] + at[3];
}
CV_API uint64_t cavity_bytes(uint32_t w, uint32_t h, uint32_t lane, uint32_t lanes, uint32_t role) { uint64_t at[5]; return parts(w, h, lane, lanes, role, at); }

/* a lane mounts once a surface. the world stands at the foot of its slab and keeps its date when the surface changes. */
CV_API int32_t cavity_mount(uint32_t w, uint32_t h, uint32_t lane, uint32_t lanes, uint32_t role) {
    uint64_t at[5];
    const LlConfig c = lattice(w, h, lane, lanes);
    uint8_t *base = (uint8_t *)cavity_place(parts(w, h, lane, lanes, role, at));
    if (!base || !w || !h || lane >= lanes || lanes >= CAVITY_LANES || (C.role && C.role != role)) return -1;
    C.world = base; C.sight[0] = base + at[0]; C.sight[1] = at[4] ? C.sight[0] + at[1] : C.sight[0]; C.light = C.sight[1] + (at[4] ? at[4] : at[1]); C.arena = C.light + at[2];
    C.mounts++; __builtin_memset(C.was, 0, sizeof C.was); C.role = role; C.lane = lane; C.lanes = lanes; C.w = w; C.h = h;
    __builtin_memset(&C.answer, 0, sizeof C.answer);              /* a new surface has shown nothing yet */
    if (!(role & CAVITY_LIGHT)) return 0;
    if (ll_init(C.arena, at[3], &c) != 0) return -2;
    return law_light_mount(C.light, (int32_t)w, (int32_t)h, (int32_t)lane, (int32_t)lanes);
}

CV_API CavityOrder  *cavity_order(void)  { return &C.order; }
CV_API CavityAnswer *cavity_answer(void) { return &C.answer; }
CV_API uint64_t     *cavity_log(void)    { return inputs_log()[0]; }

/* ── a lane's frame ────────────────────────────────────────────────────────────────────────────── */

/* steps the world to the order's date, or undoes it there, reads the dial and writes what the light needs into one of its
 * two sights. returns the dates it took. */
CV_API int32_t cavity_law(uint32_t into) {
    if (!C.arrived || C.visit != C.order.visit) { law_arrive(C.world, C.order.seed); C.visit = C.order.visit; C.arrived = 1; }
    if (C.log_age != C.order.log_age) { inputs_read(C.order.registers); C.log_age = C.order.log_age; }
    const int32_t d = (int32_t)(C.order.date - law_date(C.world));
    if (d) law_run(C.world, d);
    C.sight_n = law_see(C.world, C.sight[into & 1u]);
    CavityAnswer *a = &C.answer;
    a->date = law_date(C.world); a->live = law_live(C.world); a->faults = 0;
    if (C.order.ask & 1u) {
        static uint32_t counts[4096];
        CavityReading r;
        const uint32_t labels = C.order.dial[0] > 12u ? 12u : C.order.dial[0];
        law_labels(C.world, labels, -INT64_MAX, INT64_MAX, counts);
        dial_look(counts, labels, a->live, C.order.dial[1], (uint64_t)a->date ^ C.order.seed[0], &r);
        a->reading[0] = (int32_t)(r.read * 65536. + 0.5); a->reading[1] = (int32_t)(r.exact * 65536. + 0.5);
        a->reading[2] = (int32_t)r.price; a->reading[3] = (int32_t)((double)r.bin * 65536. / (double)r.bins);
        law_read(C.world, &C.order, a->reading + 4);
    }
    if (C.order.ask & 2u) { law_digest(C.world, a->digest); a->faults = law_audit(C.world) + (uint32_t)inputs_audit(); }
    return d;
}
CV_API uint8_t *cavity_sight(uint32_t i) { return C.sight[i & 1u]; }
CV_API uint32_t cavity_sight_n(void) { return C.sight_n; }
CV_API uint32_t cavity_sight_room(void) { return (uint32_t)up64(law_sight_bytes()); }

CV_API uint32_t cavity_light(uint32_t a_, uint32_t b) {
    /* a frame that asks nothing new costs nothing */
    static CavityOrder last; static uint32_t shown;
    int same = shown == C.mounts && last.sight[0] == C.order.sight[0] && last.sight[1] == C.order.sight[1] && last.between == C.order.between && last.open[0] == C.order.open[0] && last.open[1] == C.order.open[1] && !(C.order.ask & 2u);
    for (int i = 0; i < CAVITY_VIEW; i++) same &= last.view[i] == C.order.view[i];
    last = C.order; shown = C.mounts;
    ll_frame_begin(0);
    const uint32_t n = same ? 0u : law_light(C.light, C.sight[a_ & 1u], C.sight[b & 1u], (float)C.order.between * (1.f / 65536.f), (int32_t)C.w, (int32_t)C.h, &C.order);
    ll_frame_end();
    CavityAnswer *a = &C.answer;
    a->date = law_sight_date(C.sight[C.order.between < 32768 ? a_ & 1u : b & 1u]); a->moved = n;
    if (!(C.role & CAVITY_LAW)) a->faults = 0;
    for (uint32_t i = 0; i < 4; i++) a->rect[i] = ll_present_rect(i);
    if (C.order.ask & 2u) a->faults += ll_parity_scan() + (ll_seal_audit() != 1);
    C.row = 0;
    return n;
}
CV_API void cavity_spent(uint32_t law_us, uint32_t light_us) { C.answer.law_us = law_us; C.answer.light_us = light_us; }

/* the next run of changed bytes: where it stands here, where it goes on the plate, how long it is. 0 when none is left.
 * there are two plates and a frame goes on the one the page does not read, so it carries what the last frame changed too. */
CV_API const uint32_t *cavity_span(void) {
    const uint32_t *a = C.answer.rect, *b = C.was;
    uint32_t y0 = a[0] < a[2] ? a[1] : C.h, y1 = a[0] < a[2] ? a[3] : 0u;
    if (b[0] < b[2]) { if (b[1] < y0) y0 = b[1]; if (b[3] > y1) y1 = b[3]; }
    if (y0 >= y1) { for (int i = 0; i < 4; i++) C.was[i] = a[i]; return (const uint32_t *)0; }
    if (C.row < y0) C.row = y0;
    while (C.row < y1) {
        const uint32_t y = C.row, s = y >> CAVITY_STRIPE_LOG2;
        uint32_t end = (s + 1u) << CAVITY_STRIPE_LOG2;
        if (end > y1) end = y1;
        C.row = end;
        if (s % C.lanes != C.lane) continue;
        const uint8_t *from = ll_framebuffer() + (uint64_t)(uint32_t)ll_settled_row(y) * C.w * 4u;
        C.span[0] = (uint32_t)(uintptr_t)from; C.span[1] = y * C.w * 4u; C.span[2] = (end - y) * C.w * 4u;
        return C.span;
    }
    for (int i = 0; i < 4; i++) C.was[i] = a[i];
    return (const uint32_t *)0;
}
const void *cavity_world(void) { return C.world; }

/* ── the registers of the inputs ───────────────────────────────────────────────────────────────── */

/* an input is one flipped site: bank origin * 10^14 + 5 * 10^13 + date, offset kind (6), sequence (3), word (40).
 * the kernel keeps a register sorted, so the order of its sites is the order of time. 64 registers, 16,256 inputs. */
static uint64_t log_[CAVITY_LOG][512] __attribute__((aligned(16)));
static CavityInput open_[8][CAVITY_LOG * 254];
static int32_t open_n[8];
static uint32_t log_registers, log_count, log_age;

uint64_t (*inputs_log(void))[512] { return log_; }
uint32_t inputs_registers(void) { return log_registers; }
uint32_t inputs_count(void) { return log_count; }
uint32_t inputs_age(void) { return log_age; }

static CavityInput site_of(const uint64_t s[2]) {
    CavityInput v = { (int64_t)(s[0] % LANE_ORIGIN) - (int64_t)CAVITY_EPOCH, s[1] >> 9, (uint32_t)(s[1] & 63u), (uint32_t)((s[1] >> 6) & 7u) };
    return v;
}
void inputs_read(uint32_t registers) {
    for (int c = 0; c < 8; c++) open_n[c] = 0;
    log_age++;
    log_registers = registers > CAVITY_LOG ? CAVITY_LOG : registers; log_count = 0;
    for (uint32_t r = 0; r < log_registers; r++) {
        q_bind(log_[r]);
        const int n = q_used();
        for (int i = 0; i < n; i++) {
            const CavityInput v = site_of(log_[r] + 4 + 2 * i);
            open_[v.kind >> 3][open_n[v.kind >> 3]++] = v;
            log_count++;
        }
    }
    q_bind((void *)0);
}
int32_t inputs_add(int64_t date, uint32_t kind, uint64_t word) {
    if (date <= -(int64_t)CAVITY_EPOCH || date >= (int64_t)CAVITY_EPOCH || kind > 63u || word >> 40) return Q_INVALID;
    uint32_t r = log_registers ? log_registers - 1u : 0u;
    if (log_registers) { q_bind(log_[r]); if (q_used() == 254) r++; }
    if (r == CAVITY_LOG) { q_bind((void *)0); return Q_FULL; }
    q_bind(log_[r]);
    if (r == log_registers) { q_init(RADIX, 0, 0); log_registers = r + 1u; }
    const uint64_t bank = law_origin * LANE_ORIGIN + (uint64_t)(date + (int64_t)CAVITY_EPOCH);
    uint32_t seq = 0;                                                            /* two inputs of one kind on one date stand apart by it */
    while (seq < 8u && q_bit(bank, kind | (seq << 6) | (word << 9), 0) == 1) seq++;
    const int ok = seq < 8u ? q_gate(Q_X, bank, kind | (seq << 6) | (word << 9)) : Q_FULL;
    q_bind((void *)0);
    if (ok != Q_OK) return ok;
    const CavityInput v = { date, word, kind, seq };
    open_[kind >> 3][open_n[kind >> 3]++] = v;
    log_count++; log_age++;
    return Q_OK;
}
void inputs_cut(int64_t date) {
    uint32_t cut = 0;
    while (log_registers) {
        const uint32_t r = log_registers - 1u;
        q_bind(log_[r]);
        int n = q_used();
        while (n > 0) {
            const uint64_t *s = log_[r] + 4 + 2 * (n - 1);
            if (site_of(s).date < date) break;
            q_gate(Q_X, s[0], s[1]); n--; cut++;                                 /* the same flip removes it */
        }
        if (n > 0) break;
        log_registers = r;
    }
    q_bind((void *)0);
    if (cut) { log_age++; inputs_read(log_registers); }
}
int32_t inputs_audit(void) {
    int32_t bad = 0;
    for (uint32_t r = 0; r < log_registers; r++) {
        uint32_t fb = 0, fo = 0, n = 0;
        const uint64_t *q = log_[r];
        const uint32_t *head = (const uint32_t *)(const void *)(q + 2);
        for (uint32_t i = 0; i < 254u; i++) {
            const uint64_t b = q[4 + 2 * i], o = q[5 + 2 * i];
            if (!b && !o) continue;
            n++; fb ^= (uint32_t)((b ^ (b >> 23) ^ (b >> 46)) & 0x7fffffu); fo ^= (uint32_t)((o ^ (o >> 23) ^ (o >> 46)) & 0x7fffffu);
            if (i && (q[2 + 2 * i] > b || (q[2 + 2 * i] == b && q[3 + 2 * i] >= o))) bad++;
        }
        bad += (head[1] & 511u) != n || head[2] != (UINT32_C(0x3f800000) ^ fb) || head[3] != (UINT32_C(0x3f800000) ^ fo);
    }
    return bad;
}
int32_t inputs_of(uint32_t channel, const CavityInput **list) { *list = open_[channel & 7u]; return open_n[channel & 7u]; }
int32_t inputs_last(uint32_t channel, int64_t date, const CavityInput **list) {
    int32_t lo = 0, hi = inputs_of(channel, list);
    while (lo < hi) { const int32_t m = lo + (hi - lo) / 2; if ((*list)[m].date <= date) lo = m + 1; else hi = m; }
    return lo - 1;
}
