/* cavity_shell.c: the cut's side of an instrument. a softshell tree holds every control, the clock runs on integers, and
 * one call a display opportunity reads the lanes' answers, moves the glass between two sights and writes the next orders.
 * the page that calls it copies bytes and holds no arithmetic of its own. */
#include "cavity.h"
#include "softshell_core.h"

enum { N_ROOT, N_GLASS, N_TIME, N_WAY, N_DIAL, N_HAND, N_LINE, N_GUIDE, N_PORT, N_ACT, N_FILL, NODES };
enum { DID_LOG = 1, DID_LIGHT = 2, DID_LAW = 4 };
enum { HANDS = SP_POINTS, SLIDE = 6, SIGHTS = 4, FREE = -1, LENS = -2 };

void *cavity_place(uint64_t bytes);

static struct {
    uint32_t w, h, dpr16, mounted;
    CavityOrder order, law;                                   /* what the light is asked, and what the law is asked */
    int64_t date, goal, from, shown[SIGHTS];                  /* the date the law was last sent to; the dates of the sights */
    int32_t dir, seeking, held, slid, sent;
    uint32_t us, ms, log_sent, date_us, dates, dial0[2], live, kilo;    /* the time in microseconds as the page gives it, and in whole milliseconds; the points in contact; what the whole of it weighs in kilobytes */
    uint64_t gone_us;
    int64_t at;                                               /* where the glass stands in the row of sights, in 1/65,536 */
    uint32_t made, called;                                    /* the last sight that is written, and the last that was asked for */
    uint32_t node[NODES];
    int32_t reading[CAVITY_READINGS];
    CavityHand hand[HANDS]; int32_t on[HANDS]; uint32_t down_ms[HANDS], tap_ms; int32_t tap_x, tap_y;
    uint32_t frames, frames_us, fps, guide_ms, said, fresh;
    char text[NODES][96]; uint32_t text_n[NODES];
    char link[5600];
} S;
static CavityAnswer answers[CAVITY_LANES];
/* softpoint: where each finger is and where the world last took it from, 512 bytes, and the control each came down on. the page
 * writes the glass's half as often as the browser tells it of a finger, this side writes the world's half, once a frame */
static struct { SpPlane plane; int32_t over[SP_POINTS]; } T;
#define touch T.plane
CV_API void *cavity_plane(void) { return &T; }

/* ── digits ────────────────────────────────────────────────────────────────────────────────────── */

int32_t cavity_digits(char *o, uint64_t v) {
    char d[24]; uint32_t n = 0; int32_t k = 0;
    do { d[n++] = (char)('0' + v % 10u); v /= 10u; } while (v);
    while (n) { o[k++] = d[--n]; if (n && n % 3u == 0) { o[k++] = (char)0xE2; o[k++] = (char)0x80; o[k++] = (char)0xAF; } }
    return k;
}
int32_t cavity_fixed(char *o, uint32_t v16, uint32_t places) {
    uint32_t p = 1; for (uint32_t i = 0; i < places; i++) p *= 10u;
    const uint64_t t = ((uint64_t)v16 * p + 32768u) >> 16;
    int32_t k = cavity_digits(o, t / p);
    if (!places) return k;
    o[k++] = '.';
    for (uint32_t q = p / 10u; q; q /= 10u) o[k++] = (char)('0' + (t / q) % 10u);
    return k;
}
int32_t cavity_words(char *o, const char *t) { int32_t k = 0; while (t[k]) { o[k] = t[k]; k++; } return k; }

/* ── the tree ──────────────────────────────────────────────────────────────────────────────────── */

static void tell(uint32_t which, uint64_t word) {                              /* a node wakes only when its word changes */
    SsCellView c;
    if (ss_read_cell(S.node[which], &c) == 0 && c.state_val == word) return;
    ss_set_state(S.node[which], word, (uint32_t)(word * UINT64_C(0x9E3779B97F4A7C15) >> 32), SS_N3A_DELTA_COMMIT);
}
static void tell_text(uint32_t which) {
    uint64_t h = UINT64_C(0xcbf29ce484222325);
    for (uint32_t i = 0; i < S.text_n[which]; i++) h = (h ^ (uint8_t)S.text[which][i]) * UINT64_C(0x100000001b3);
    tell(which, h >> 1);
}

/* a surface of w by h observers, of which the rows from top to foot are clear of the browser and the controls */
CV_API int32_t cavity_open(uint32_t w, uint32_t h, uint32_t dpr16, int32_t top, int32_t foot, uint32_t kilo) {
    S.fresh = 1; S.w = w; S.h = h; S.dpr16 = dpr16; S.kilo = kilo; S.log_sent = ~0u; S.sent = 0; S.made = 0; S.called = 0; S.at = 65536; S.dates = 0;
    S.order.open[0] = top; S.order.open[1] = foot;
    if (!S.mounted) {
        SsConfig c;
        __builtin_memset(&c, 0, sizeof c);
        c.max_nodes = 64; c.n2_frame_cap = 64; c.n2_delta_cap = 1024; c.n5_slot_cap = 64;
        const uint64_t bytes = ss_arena_bytes(&c);
        void *arena = cavity_place(bytes);
        if (!arena || ss_init(arena, bytes, &c) != 0) return -1;
        static const uint8_t kind[NODES] = { SS_KIND_COMPONENT, SS_KIND_LIQUIDLIGHT, SS_KIND_ELEMENT, SS_KIND_TEXT, SS_KIND_ELEMENT, SS_KIND_ELEMENT, SS_KIND_TEXT, SS_KIND_TEXT, SS_KIND_SOFTSPACE, SS_KIND_ELEMENT, SS_KIND_ELEMENT };
        static const uint8_t flag[NODES] = { 0, SS_FLAG_APERTURE, 0, 0, 0, 0, 0, 0, SS_FLAG_SOFTSPACE, 0, 0 };
        for (uint32_t i = 0; i < NODES; i++) S.node[i] = (uint32_t)ss_mount_node(i ? S.node[0] : SS_NO_PARENT, kind[i], 0x63617631u + i, 0u, 0u, (uint32_t)SS_FLAG_MOUNTED | flag[i]);
        for (int i = 0; i < HANDS; i++) S.on[i] = FREE;
        S.dir = 1; S.date_us = 2500; S.mounted = 1;
        S.law.seed[0] = law_seed[0]; S.law.seed[1] = law_seed[1];
        S.law.visit = 1; S.law.dial[0] = 12; S.law.dial[1] = 5; S.law.ask = 1;
    }
    ss_set_layout(S.node[N_GLASS], 0u, 0u, w, h, 0u, 1u, SS_CELL_APERTURE);
    ss_commit(); ss_settle();
    return 0;
}
CV_API void cavity_clear(int32_t top, int32_t foot) { S.order.open[0] = top; S.order.open[1] = foot; }

/* ── the visit ─────────────────────────────────────────────────────────────────────────────────── */

CV_API char *cavity_link(void) { return S.link; }
uint32_t cavity_link_write(void) {                                       /* the visit as one register, when it is asked for */
    CavityVisit v = { S.date, S.dir, { S.law.seed[0], S.law.seed[1] }, { 0 }, { S.law.dial[0], S.law.dial[1] } };
    for (int i = 0; i < CAVITY_VIEW; i++) v.view[i] = S.order.view[i];
    return link_write(&v, law_origin, S.link);
}
/* opens a visit from the n characters at cavity_link(). the world arrives at its date by its law. */
CV_API int32_t cavity_arrive(uint32_t n) {
    CavityVisit v;
    const int32_t ok = n > sizeof S.link ? -1 : link_read(S.link, n, law_origin, &v);
    if (ok) return ok;
    S.law.seed[0] = v.seed[0]; S.law.seed[1] = v.seed[1];
    for (int i = 0; i < CAVITY_VIEW; i++) S.order.view[i] = v.view[i];
    S.law.dial[0] = v.dial[0] < 1u || v.dial[0] > 12u ? 12u : v.dial[0]; S.law.dial[1] = v.dial[1] < 5u || v.dial[1] > 12u ? 5u : v.dial[1];
    S.law.visit++; S.date = 0; S.goal = v.date; S.seeking = v.date != 0; S.dir = v.dir;
    return 0;
}

/* ── the hands ─────────────────────────────────────────────────────────────────────────────────── */

void cavity_act(void) { S.dir = 1; S.seeking = 0; inputs_cut(S.date); }        /* to act is to go forward: what stood after this date gives way */
static void ways(void) { S.dir = -S.dir; S.seeking = 0; }
static void stands(CavityHand *h, int32_t i) {
    h->date = S.date; h->w = (int32_t)S.w; h->h = (int32_t)S.h; h->dpr16 = (int32_t)S.dpr16; h->view = S.order.view;
    h->open[0] = S.order.open[0]; h->open[1] = S.order.open[1]; h->held_ms = (int32_t)(S.ms - S.down_ms[i]);
}

/* a point meets what it stands on */
static void meets(int32_t k) {
    CavityHand *h = &S.hand[k];
    const int32_t on = T.over[k];
    sp_meet(&touch, (uint32_t)k, (uint32_t)on, S.ms >> 3);
    __builtin_memset(h, 0, sizeof *h);
    h->id = k; h->phase = LAW_DOWN; h->x = h->x0 = touch.world[k].x / SP_PX; h->y = h->y0 = touch.world[k].y / SP_PX; h->last = INT64_MIN; S.down_ms[k] = S.ms;
    stands(h, k);
    S.on[k] = on;
    if (on == N_TIME) { S.held = 1; S.slid = 0; S.from = S.date; }
    else if (on == N_DIAL) { S.slid = 0; S.dial0[0] = S.law.dial[0]; S.dial0[1] = S.law.dial[1]; S.guide_ms = 2600; }
    else if (on == N_ACT) law_button(h);
    else {
        int32_t lens = 0;
        for (int32_t i = 0; i < HANDS; i++) lens += S.on[i] == LENS;
        S.on[k] = lens || !law_touch(h) ? LENS : N_GLASS;                       /* a second finger joins the one on the lens */
    }
    h->phase = LAW_HELD;
}
/* it has gone somewhere, or it leaves */
static void gives(int32_t k, int leaves) {
    CavityHand *h = &S.hand[k];
    const int32_t x = touch.world[k].x / SP_PX, y = touch.world[k].y / SP_PX, dx = (x - h->x0) * 16 / (int32_t)S.dpr16, dy = (y - h->y0) * 16 / (int32_t)S.dpr16;     /* css pixels */
    h->x = x; h->y = y;
    if (S.on[k] == N_TIME) {
        if (dx > SLIDE || dx < -SLIDE) S.slid = 1;
        if (S.slid) { S.goal = S.from + (int64_t)dx * law_pace / 20; S.seeking = 1; }
        if (leaves) { S.held = 0; S.on[k] = FREE; if (!S.slid) ways(); }
    } else if (S.on[k] == N_DIAL) {
        if (dy > SLIDE || dy < -SLIDE) S.slid = 1;
        if (S.slid) { const int32_t e = (int32_t)S.dial0[1] - dy / 14; S.law.dial[1] = (uint32_t)(e < 5 ? 5 : e > 12 ? 12 : e); }
        S.guide_ms = 2600;
        if (leaves) { S.on[k] = FREE; if (!S.slid) S.law.dial[0] = S.law.dial[0] % 12u / 3u * 3u + 3u; }
    } else if (S.on[k] == N_ACT) {
        if (leaves) { h->phase = LAW_UP; stands(h, k); law_button(h); S.on[k] = FREE; }
    } else if (S.on[k] == LENS) {
        if (leaves) {
            S.on[k] = FREE;
            const int32_t far_ = 7 * (int32_t)S.dpr16 / 16, ox = x - S.tap_x, oy = y - S.tap_y;
            if (S.ms - S.down_ms[k] < 260u && dx * dx + dy * dy < 64) {         /* two taps in one place bring it home */
                if (S.ms - S.tap_ms < 420u && ox * ox + oy * oy < 36 * far_ * far_) { cavity_lens_home(); S.tap_ms = 0; }
                else { S.tap_ms = S.ms; S.tap_x = x; S.tap_y = y; }
            }
        }
    } else if (leaves) h->phase = LAW_UP;
}
/* once a frame: what each point meets, gives and leaves. one that has not moved is not asked */
static void points(float ms) {
    int32_t lens[2] = { -1, -1 }, on = 0;
    for (int32_t k = 0; k < HANDS; k++) if (sp_wake(&touch, (uint32_t)k) == SP_MEET) meets(k);
    for (int32_t k = 0; k < HANDS && on < 2; k++) if (S.on[k] == LENS) lens[on++] = k;
    cavity_lens_hands(S.order.view, (int32_t)S.w, (int32_t)S.h, S.order.open, (int32_t)S.dpr16, &touch, lens, on, ms);
    for (int32_t k = 0; k < HANDS; k++) {
        const uint32_t w = sp_wake(&touch, (uint32_t)k);
        if (w == SP_MOVE || w == SP_LEAVE) { sp_take(&touch, (uint32_t)k); gives(k, w == SP_LEAVE); }
        if (S.on[k] != N_GLASS) continue;
        CavityHand *h = &S.hand[k];
        stands(h, k);
        const int32_t was = h->phase, r = law_touch(h);
        if (was == LAW_UP && r == 0) S.on[k] = FREE;
    }
}
CV_API void cavity_key(int32_t key) {                   /* 0 turn the clock, -1 and 1 a second either way */
    if (!key) { ways(); return; }
    if (!S.seeking) S.goal = S.date;
    S.goal += (int64_t)key * law_pace; S.seeking = 1;
}
CV_API void cavity_wheel(int32_t by) { cavity_lens_near(S.order.view, by); }

/* ── one display opportunity ───────────────────────────────────────────────────────────────────── */

CV_API CavityAnswer *cavity_answers(void) { return answers; }
CV_API uint32_t cavity_rate(void) { return S.fps; }                              /* frames the glass showed in the last second */
CV_API const CavityOrder *cavity_ordered(void) { return &S.order; }
CV_API const CavityOrder *cavity_called(void) { return &S.law; }
CV_API const char *cavity_text(uint32_t node) { return S.text[node]; }
CV_API uint32_t cavity_text_n(uint32_t node) { return S.text_n[node]; }
CV_API uint32_t cavity_told(void) { return ss_committed_count(); }
CV_API uint32_t cavity_told_node(uint32_t i) { const uint32_t id = ss_committed_list()[i]; for (uint32_t k = 0; k < NODES; k++) if (S.node[k] == id) return k; return 0; }

/* sends the law on by as many dates as the display has passed, or toward the date it is asked for. one sight at a time, and
 * only when a slot is free of the two the glass stands between. */
static int call(uint32_t passed_us) {
    const uint32_t us = S.date_us ? S.date_us : 1u;
    int32_t due;
    if (S.made != S.called) return 0;                                            /* it is still at work */
    const int64_t low = S.at >> 16;
    if ((int64_t)S.made > low + 1) return 0;
    if (S.seeking) {
        int32_t fits = (int32_t)(26000u / us);
        if (fits < 2) fits = 2;
        const int64_t d = S.goal - S.date;
        due = (int32_t)(d > fits ? fits : d < -fits ? -fits : d);
        if (d == due && !S.held) S.seeking = 0;
        if (!due && S.sent) return 0;
    } else {
        if (S.held && S.sent) return 0;
        /* a law that would take the whole of the time it has goes slower instead: it never holds its lane for more than two thirds */
        const int32_t fits = (int32_t)(30000u / us), want = (int32_t)(((uint64_t)passed_us * (uint32_t)law_pace * (us > 11000u ? 11000u : 1u) / (us > 11000u ? us : 1u) + 400000u) / 1000000u);
        due = want > fits ? fits : want;
        if (due < 1) due = 1;
        due *= S.dir;
        if (law_turns[0] != law_turns[1]) {
            if (S.dir > 0 && S.date + due >= law_turns[1]) S.dir = -1;
            if (S.dir < 0 && S.date + due <= law_turns[0]) S.dir = 1;
        }
    }
    S.date += S.sent ? due : 0;                                                  /* a new surface is first shown where it was */
    S.dates = (uint32_t)(due < 0 ? -due : due); S.sent = 1;
    S.called++;
    S.law.date = S.date; S.law.registers = inputs_registers(); S.law.log_age = inputs_age(); S.law.sight[0] = S.called;
    S.shown[S.called % SIGHTS] = S.date;
    return 1;
}

/* whether the next frame asks anything of the light that the last one did not. where it does not, no lane wakes */
static int asks(void) {
    static uint32_t asked[sizeof(CavityOrder) / 4]; const uint32_t *is = (const uint32_t *)(const void *)&S.order; uint32_t d = S.fresh; S.fresh = 0;
    for (uint32_t i = 0; i < sizeof(CavityOrder) / 4; i++) { d |= asked[i] ^ is[i]; asked[i] = is[i]; }
    return d != 0;
}

/* once for every frame the screen can show: reads the answers of k lanes, moves the glass, writes the next orders. us is when
 * the frame will be seen, in microseconds of any clock that does not stop. returns what the page must copy. nothing here
 * holds a frame back: how often it is called is the screen's affair, and what has not changed costs nothing. */
CV_API uint32_t cavity_cut(uint32_t us, uint32_t lanes) {
    uint32_t did = 0, touching = 0;
    ss_settle();
    for (uint32_t i = 0; i < lanes; i++) if (answers[i].touching > touching) touching = answers[i].touching;
    const CavityAnswer *law = &answers[CAVITY_LAWS];
    if (S.called && law->number == S.called && S.made != S.called) {
        S.made = S.called;
        if (S.dates) S.date_us = (3u * S.date_us + law->law_us / S.dates) / 4u;
        for (int i = 0; i < CAVITY_READINGS; i++) S.reading[i] = law->reading[i];
    }
    S.live = law->live + touching;
    uint32_t passed = S.gone_us ? us - S.us : 16000u;
    S.us = us; S.gone_us += passed; S.ms = (uint32_t)(S.gone_us / 1000u);
    S.frames++; S.frames_us += passed;
    if (S.frames_us >= 500000u) { S.fps = (uint32_t)(((uint64_t)S.frames * 1000000u + S.frames_us / 2u) / S.frames_us); S.frames = 0; S.frames_us = 0; }
    if (passed > 66000u) passed = 66000u;
    S.guide_ms = S.guide_ms > passed / 1000u ? S.guide_ms - passed / 1000u : 0u;
    points((float)passed * 0.001f);
    /* the glass moves along the row of sights at the pace of the law's own clock, and eases when the law is behind */
    if (S.made) {
        const int64_t last = (int64_t)S.made << 16, lead = last - S.at;
        int64_t step = S.seeking || S.held ? lead : (int64_t)passed * law_pace * 65536 / 1000000 / (S.dates ? (int64_t)S.dates : 1);
        if (step > lead) step = lead;
        if (lead < 52428 && !S.seeking && !S.held) step = step * lead / 52428;
        if (S.at < 65536) S.at = 65536;
        S.at += step;
        const uint32_t a = (uint32_t)(S.at >> 16), b = a < S.made ? a + 1u : a;
        S.order.sight[0] = a; S.order.sight[1] = b; S.order.between = b > a ? (int32_t)(S.at & 65535) : 65536;
        S.order.date = S.shown[(S.order.between < 32768 ? a : b) % SIGHTS];
    }
    if (call(passed)) did |= DID_LAW;
    if (S.log_sent != inputs_age()) { S.log_sent = inputs_age(); did |= DID_LOG; }
    if (S.made && asks()) did |= DID_LIGHT;
    /* the shell. digits are read, not watched: four times a second */
    const int64_t shown = S.order.date;
    if (!S.said || S.ms - S.said >= 250u || (S.guide_ms && S.ms - S.said >= 60u)) {
        static const char *const dot = "  \xC2\xB7  ";
        S.said = S.ms ? S.ms : 1u;
        char *o = S.text[N_LINE]; int32_t n = 0;
        if (S.fps) { n = cavity_digits(o, S.fps); n += cavity_words(o + n, " fps"); n += cavity_words(o + n, dot); n += cavity_digits(o + n, S.kilo); n += cavity_words(o + n, " kB"); n += cavity_words(o + n, dot); n += cavity_digits(o + n, S.live); n += cavity_words(o + n, " contact points"); }
        S.text_n[N_LINE] = (uint32_t)n;
        o = S.text[N_GUIDE]; n = 0;                                               /* what the dial reads, while a hand is on it */
        if (S.guide_ms) { n = law_line(o, S.reading, shown); n += cavity_words(o + n, dot); n += cavity_digits(o + n, UINT64_C(1) << S.law.dial[0]); n += cavity_words(o + n, " cells"); n += cavity_words(o + n, dot); n += cavity_words(o + n, "\xC2\xB1" "1/"); n += cavity_digits(o + n, UINT64_C(1) << S.law.dial[1]); }
        S.text_n[N_GUIDE] = (uint32_t)n;
    }
    {
        char *o = S.text[N_HAND]; int32_t n = cavity_words(o, "rotate("); n += cavity_fixed(o + n, (uint32_t)S.reading[3] * 360u, 1); n += cavity_words(o + n, "deg)"); S.text_n[N_HAND] = (uint32_t)n;
        o = S.text[N_WAY]; S.text_n[N_WAY] = (uint32_t)cavity_words(o, S.held ? "held" : S.dir < 0 ? "back" : "on");
        o = S.text[N_FILL]; S.text_n[N_FILL] = (uint32_t)cavity_fixed(o, (uint32_t)law_fill(shown), 3);
    }
    tell_text(N_LINE); tell_text(N_GUIDE); tell_text(N_HAND); tell_text(N_WAY); tell_text(N_FILL);
    ss_commit();
    return did;
}
