/* cavity_shell.c: the cut's side of an instrument. a softshell tree holds every control, the clock runs on integers, and
 * one call a display opportunity reads the lanes' answers, moves the clock and writes the next order. the page that calls
 * it copies bytes and holds no arithmetic of its own. */
#include "cavity.h"
#include "softshell_core.h"

enum { N_ROOT, N_GLASS, N_CLOCK, N_WAY, N_DIAL, N_HAND, N_ENTROPY, N_PRICE, N_PORT, NODES };
enum { DID_LOG = 1, DID_GLASS = 2, DID_LINK = 4 };
enum { HANDS = 8, SLIDE = 6 };

void *cavity_place(uint64_t bytes);

static struct {
    uint32_t w, h, dpr16, open;
    CavityOrder order;
    int64_t date, goal, from;
    int32_t dir, seeking, held, slid, owed, ms_seen;
    uint32_t ms, log_sent, asked, date_us, light_us, spent_dates, link_due, rect[4], dial0[2];
    uint32_t node[NODES];
    int32_t reading[CAVITY_READINGS], ahead[CAVITY_READINGS];      /* the law reads one frame ahead of the light */
    CavityHand hand[HANDS]; int32_t on[HANDS];                /* the node a hand stands on, or -1 */
    char text[NODES][48]; uint32_t text_n[NODES];
    char link[5600]; uint32_t link_n;
} S;
static CavityAnswer answers[CAVITY_LANES];
static CavityOrder *const lane_order = &S.order;

/* ── digits ────────────────────────────────────────────────────────────────────────────────────── */

static uint32_t put_digits(char *o, uint64_t v, uint32_t group) {
    char d[24]; uint32_t n = 0, k = 0;
    do { d[n++] = (char)('0' + v % 10u); v /= 10u; } while (v);
    while (n) { o[k++] = d[--n]; if (group && n && n % 3u == 0) { o[k++] = (char)0xE2; o[k++] = (char)0x80; o[k++] = (char)0xAF; } }
    return k;
}
static uint32_t put_date(char *o, int64_t d) {
    uint32_t k = 0;
    if (d < 0) { o[k++] = (char)0xE2; o[k++] = (char)0x88; o[k++] = (char)0x92; }
    return k + put_digits(o + k, (uint64_t)(d < 0 ? -d : d), 1);
}
static uint32_t put_fixed(char *o, uint32_t v16, uint32_t places) {           /* v16 / 65536 */
    uint32_t p = 1; for (uint32_t i = 0; i < places; i++) p *= 10u;
    const uint64_t t = ((uint64_t)v16 * p + 32768u) >> 16;
    uint32_t k = put_digits(o, t / p, 0);
    o[k++] = '.';
    for (uint32_t q = p / 10u; q; q /= 10u) o[k++] = (char)('0' + (t / q) % 10u);
    return k;
}

/* ── the tree ──────────────────────────────────────────────────────────────────────────────────── */

static void tell(uint32_t which, uint64_t word) {                              /* a node wakes only when its word changes */
    SsCellView c;
    if (ss_read_cell(S.node[which], &c) == 0 && c.state_val == word) return;
    ss_set_state(S.node[which], word, (uint32_t)(word * UINT64_C(0x9E3779B97F4A7C15) >> 32), SS_N3A_DELTA_COMMIT);
}

CV_API int32_t cavity_open(uint32_t w, uint32_t h, uint32_t dpr16) {
    S.w = w; S.h = h; S.dpr16 = dpr16; S.asked = 0; S.log_sent = ~0u;
    if (!S.open) {
        SsConfig c;
        __builtin_memset(&c, 0, sizeof c);
        c.max_nodes = 64; c.n2_frame_cap = 64; c.n2_delta_cap = 1024; c.n5_slot_cap = 64;
        const uint64_t bytes = ss_arena_bytes(&c);
        void *arena = cavity_place(bytes);
        if (!arena || ss_init(arena, bytes, &c) != 0) return -1;
        static const uint8_t kind[NODES] = { SS_KIND_COMPONENT, SS_KIND_LIQUIDLIGHT, SS_KIND_ELEMENT, SS_KIND_TEXT, SS_KIND_ELEMENT, SS_KIND_ELEMENT, SS_KIND_TEXT, SS_KIND_TEXT, SS_KIND_SOFTSPACE };
        static const uint8_t flag[NODES] = { 0, SS_FLAG_APERTURE, 0, 0, 0, 0, 0, 0, SS_FLAG_SOFTSPACE };
        for (uint32_t i = 0; i < NODES; i++) S.node[i] = (uint32_t)ss_mount_node(i ? S.node[0] : SS_NO_PARENT, kind[i], 0x63617631u + i, 0u, 0u, (uint32_t)SS_FLAG_MOUNTED | flag[i]);
        for (int i = 0; i < HANDS; i++) S.on[i] = -1;
        S.dir = 1; S.date_us = 2000; S.light_us = 6000; S.open = 1; S.log_sent = ~0u;
        lane_order->seed[0] = law_seed[0]; lane_order->seed[1] = law_seed[1];
        lane_order->visit = 1; lane_order->dial[0] = 12; lane_order->dial[1] = 5; lane_order->ask = 1;
    }
    ss_set_layout(S.node[N_GLASS], 0u, 0u, w, h, 0u, 1u, SS_CELL_APERTURE);
    ss_commit(); ss_settle();
    return 0;
}

/* ── the visit ─────────────────────────────────────────────────────────────────────────────────── */

static CavityVisit visit(void) {
    CavityVisit v = { S.date, S.dir, { lane_order->seed[0], lane_order->seed[1] }, { 0 }, { lane_order->dial[0], lane_order->dial[1] } };
    for (int i = 0; i < CAVITY_VIEW; i++) v.view[i] = lane_order->view[i];
    return v;
}
CV_API char *cavity_link(void) { return S.link; }
CV_API uint32_t cavity_link_write(void) {
    const CavityVisit v = visit();
    const uint32_t n = link_write(&v, law_origin, S.link);
    if (n) S.link_n = n;                                                        /* a visit past one register keeps its last link */
    return S.link_n;
}
/* opens a visit from the n characters at cavity_link(). the world arrives at its date by its law. */
CV_API int32_t cavity_arrive(uint32_t n) {
    CavityVisit v;
    const int32_t ok = n > sizeof S.link ? -1 : link_read(S.link, n, law_origin, &v);
    if (ok) return ok;
    lane_order->seed[0] = v.seed[0]; lane_order->seed[1] = v.seed[1];
    for (int i = 0; i < CAVITY_VIEW; i++) lane_order->view[i] = v.view[i];
    lane_order->dial[0] = v.dial[0] < 1u || v.dial[0] > 12u ? 12u : v.dial[0]; lane_order->dial[1] = v.dial[1] < 5u || v.dial[1] > 12u ? 5u : v.dial[1];
    lane_order->visit++; S.date = 0; lane_order->date = 0; S.goal = v.date; S.seeking = v.date != 0; S.dir = v.dir;
    return 0;
}

/* ── the hands ─────────────────────────────────────────────────────────────────────────────────── */

static void act(void) {                                 /* to act is to go forward: what stood after this date gives way */
    S.dir = 1; S.seeking = 0;
    inputs_cut(S.date);
}
static void ways(void) { S.dir = -S.dir; S.seeking = 0; S.link_due = 1; }

CV_API void cavity_hand(int32_t id, int32_t phase, int32_t on, int32_t x, int32_t y) {
    int32_t k = -1;
    for (int32_t i = 0; i < HANDS; i++) if (S.on[i] >= 0 && S.hand[i].id == id && S.hand[i].phase != LAW_UP) k = i;
    if (phase == LAW_DOWN) {
        if (k >= 0) return;
        for (int32_t i = 0; i < HANDS && k < 0; i++) if (S.on[i] < 0) k = i;
        if (k < 0) return;
        CavityHand *h = &S.hand[k];
        __builtin_memset(h, 0, sizeof *h);
        h->id = id; h->phase = LAW_DOWN; h->x = h->x0 = x; h->y = h->y0 = y; h->w = (int32_t)S.w; h->h = (int32_t)S.h; h->dpr16 = (int32_t)S.dpr16;
        h->view = lane_order->view; h->date = S.date; h->last = INT64_MIN;
        S.on[k] = on;
        if (on == N_CLOCK) { S.held = 1; S.slid = 0; S.from = S.date; }
        else if (on == N_DIAL) { S.slid = 0; S.dial0[0] = lane_order->dial[0]; S.dial0[1] = lane_order->dial[1]; }
        else { S.on[k] = N_GLASS; if (law_touch(h) == 1) act(); h->phase = LAW_HELD; }
        return;
    }
    if (k < 0) return;
    CavityHand *h = &S.hand[k];
    h->x = x; h->y = y;
    const int32_t dx = (x - h->x0) * 16 / (int32_t)S.dpr16, dy = (y - h->y0) * 16 / (int32_t)S.dpr16;     /* css pixels */
    if (S.on[k] == N_CLOCK) {
        if (dx > SLIDE || dx < -SLIDE) S.slid = 1;
        if (S.slid) { S.goal = S.from + (int64_t)dx * law_pace / 20; S.seeking = 1; }
        if (phase == LAW_UP) { S.held = 0; S.on[k] = -1; if (!S.slid) ways(); S.link_due = 1; }
    } else if (S.on[k] == N_DIAL) {
        if (dy > SLIDE || dy < -SLIDE) S.slid = 1;
        if (S.slid) { const int32_t e = (int32_t)S.dial0[1] - dy / 14; lane_order->dial[1] = (uint32_t)(e < 5 ? 5 : e > 12 ? 12 : e); }
        if (phase == LAW_UP) { S.on[k] = -1; if (!S.slid) lane_order->dial[0] = lane_order->dial[0] % 12u / 3u * 3u + 3u; S.link_due = 1; }
    } else if (phase == LAW_UP) h->phase = LAW_UP;
}
CV_API void cavity_key(int32_t key) {                   /* 0 turn the clock, -1 and 1 a second either way */
    if (!key) { ways(); return; }
    if (!S.seeking) S.goal = S.date;
    S.goal += (int64_t)key * law_pace; S.seeking = 1; S.link_due = 1;
}

/* ── one display opportunity ───────────────────────────────────────────────────────────────────── */

CV_API CavityAnswer *cavity_answers(void) { return answers; }
CV_API const CavityOrder *cavity_ordered(void) { return &S.order; }
CV_API const uint32_t *cavity_rect(void) { return S.rect; }
CV_API const char *cavity_text(uint32_t node) { return S.text[node]; }
CV_API uint32_t cavity_text_n(uint32_t node) { return S.text_n[node]; }
CV_API uint32_t cavity_told(void) { return ss_committed_count(); }
CV_API uint32_t cavity_told_node(uint32_t i) { const uint32_t id = ss_committed_list()[i]; for (uint32_t k = 0; k < NODES; k++) if (S.node[k] == id) return k; return 0; }

/* how many lanes close a frame soonest. cores differ and other work moves, so the crew is measured, not assumed: one
 * more lane or one fewer is tried for a while and kept when the slowest lane closes sooner. */
static struct { uint32_t k, seen, sum, base, base_k, quiet; int32_t step, failed; } crew;
CV_API uint32_t cavity_crew(uint32_t k, uint32_t most) {
    if (crew.k != k) { crew.k = k; crew.seen = 0; crew.sum = 0; }
    if (crew.quiet) { crew.quiet--; return k; }
    if (S.seeking || S.held) return k;
    if (++crew.seen <= 8u) return k;                                              /* the first frames lay the still room */
    uint32_t t = 0;
    for (uint32_t i = 0; i < k; i++) { if (answers[i].light_us > t) t = answers[i].light_us; }
    crew.sum += t;
    if (crew.seen < 48u) return k;
    const uint32_t mean = crew.sum / 40u;
    crew.seen = 8; crew.sum = 0;
    if (crew.step && k != crew.base_k) {                                          /* a trial has closed */
        const int better = (uint64_t)mean * 100u < (uint64_t)crew.base * 95u;
        if (!better) { const uint32_t back = crew.base_k; crew.failed++; crew.step = -crew.step; crew.base = 0; crew.quiet = crew.failed > 1 ? 1500u : 60u; if (crew.failed > 1) crew.failed = 0; return back; }
        crew.failed = 0;
    }
    crew.base = mean; crew.base_k = k;
    if (mean < 7500u) { crew.quiet = 240; return k; }
    if (!crew.step) crew.step = 1;
    if (crew.step > 0 && k >= most) crew.step = -1;
    if (crew.step < 0 && k <= 1u) crew.step = 1;
    return k + (uint32_t)crew.step;
}

/* reads the answers of k lanes, moves the clock, writes the next order. returns what the page must copy. */
CV_API uint32_t cavity_cut(uint32_t ms, uint32_t lanes) {
    uint32_t did = 0;
    ss_settle();
    /* the frame that closed */
    S.rect[0] = S.w; S.rect[1] = S.h; S.rect[2] = 0; S.rect[3] = 0;
    const uint32_t law_us = S.asked ? answers[CAVITY_LAWS].law_us : 0u;
    uint32_t light_us = 0;
    for (uint32_t i = 0; i < lanes && S.asked; i++) {
        const CavityAnswer *a = &answers[i];
        if (a->light_us > light_us) light_us = a->light_us;
        if (a->rect[0] >= a->rect[2]) continue;
        if (a->rect[0] < S.rect[0]) S.rect[0] = a->rect[0];
        if (a->rect[1] < S.rect[1]) S.rect[1] = a->rect[1];
        if (a->rect[2] > S.rect[2]) S.rect[2] = a->rect[2];
        if (a->rect[3] > S.rect[3]) S.rect[3] = a->rect[3];
        did |= DID_GLASS;
    }
    if (S.asked) {
        for (int i = 0; i < CAVITY_READINGS; i++) { S.reading[i] = S.ahead[i]; S.ahead[i] = answers[CAVITY_LAWS].reading[i]; }
        if (S.spent_dates) S.date_us = (3u * S.date_us + law_us / S.spent_dates) / 4u;
        S.light_us = (3u * S.light_us + light_us) / 4u;
    }
    /* the clock */
    uint32_t passed = S.ms_seen ? ms - S.ms : 0u;
    S.ms = ms; S.ms_seen = 1;
    if (passed > 50u) passed = 50u;
    const uint32_t date_us = S.date_us ? S.date_us : 1u, room_us = 14500u;
    int32_t fits = (int32_t)(room_us / date_us), due = 0;
    if (fits < 1) fits = 1;
    if (S.seeking) {
        fits = (int32_t)((room_us + 10000u) / date_us); if (fits < 2) fits = 2;
        const int64_t d = S.goal - S.date;
        due = (int32_t)(d > fits ? fits : d < -fits ? -fits : d);
        if (d == due && !S.held) { S.seeking = 0; S.link_due = 1; }
        S.owed = 0;
    } else if (!S.held) {
        S.owed += (int32_t)passed * law_pace;
        due = S.owed / 1000; S.owed -= due * 1000;
        if (due > fits) due = fits;                                              /* late lanes dilate the clock */
        due *= S.dir;
    }
    /* the hands act on the date the order starts from */
    for (int32_t k = 0; k < HANDS; k++) if (S.on[k] == N_GLASS) {
        CavityHand *h = &S.hand[k];
        h->date = S.date; h->w = (int32_t)S.w; h->h = (int32_t)S.h;
        const int32_t was = h->phase, r = law_touch(h);
        if (was == LAW_UP && r == 0) { S.on[k] = -1; S.link_due = 1; }
    }
    S.date += due;
    if (law_turns[0] != law_turns[1] && !S.seeking) {
        if (S.dir > 0 && S.date >= law_turns[1]) S.dir = -1;
        if (S.dir < 0 && S.date <= law_turns[0]) S.dir = 1;
    }
    S.spent_dates = (uint32_t)(due < 0 ? -due : due);
    lane_order->date = S.date; lane_order->registers = inputs_registers(); lane_order->log_age = inputs_age();
    if (S.log_sent != inputs_age()) { S.log_sent = inputs_age(); did |= DID_LOG; }
    /* the shell */
    const int64_t shown = S.asked ? answers[0].date : S.date;
    S.asked = 1;
    tell(N_CLOCK, (uint64_t)(shown + INT64_C(500000000000000)));
    tell(N_WAY, S.held ? 3u : S.dir < 0 ? 1u : 2u);
    tell(N_HAND, (uint32_t)S.reading[3]); tell(N_ENTROPY, (uint32_t)S.reading[0]); tell(N_PRICE, (uint32_t)S.reading[2]);
    ss_commit();
    S.text_n[N_CLOCK] = put_date(S.text[N_CLOCK], shown);
    S.text[N_WAY][0] = (char)0xE2; S.text[N_WAY][1] = (char)0x80; S.text[N_WAY][2] = (char)(S.dir < 0 ? 0xB9 : 0xBA); S.text_n[N_WAY] = 3;
    S.text_n[N_ENTROPY] = put_fixed(S.text[N_ENTROPY], (uint32_t)S.reading[0], 3);
    S.text_n[N_PRICE] = put_digits(S.text[N_PRICE], (uint32_t)S.reading[2], 1);
    { char *o = S.text[N_HAND]; __builtin_memcpy(o, "rotate(", 7); uint32_t k = 7 + put_fixed(o + 7, (uint32_t)S.reading[3] * 360u, 2); __builtin_memcpy(o + k, "deg)", 4); S.text_n[N_HAND] = k + 4u; }
    if (S.link_due && !S.seeking) { S.link_due = 0; did |= DID_LINK; }
    return did;
}
