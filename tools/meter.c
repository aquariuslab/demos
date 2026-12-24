/* meter.c: one instrument measured in one process, on the calls its page makes.
 *
 *   meter return N          N dates out and back, digests at every tenth, every register audited
 *   meter visit SEED N [F]  a random visit of N acts: hands on everything, the button, turns of the clock. the same visit
 *                           replayed from its link, and returned to arrival. its link and its digest go to file F
 *   meter lanes W H D       the surface at date D from k = 1, 2, 3, 6 lanes: differing pixels
 *   meter rest W H D N      N frames from date D, once asking only what has changed, once asking every observer, and once
 *                           with bands that go from lane to lane at random: frames that differ
 *   meter digest N          the digest at date N and at arrival after the return
 *   meter time N            law and labels per date to date N
 *   meter entropy A B S     from date A to B: what stands in the world at a date only spreads. S dates later the entropy of
 *                           the same parcels over 4,096 cells is never lower by more than the coarsest accuracy of the dial
 *   meter dial N            N looks at each of the 32 settings against the law of the bins
 *   meter shot W H OUT D..  the surface at each date, as ppm. pD:N holds the button for N dates from date D, tT and uT turn
 *                           and tilt the lens, fX,Y>X,Y:D:N draws a finger from one place to another in N dates */
#define _POSIX_C_SOURCE 200809L
#include "cavity.h"
#include "qbit.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>

void cavity_give(void *p, uint64_t bytes);
uint64_t cavity_bytes(uint32_t w, uint32_t h, uint32_t lane, uint32_t lanes, uint32_t role);
int32_t cavity_mount(uint32_t w, uint32_t h, uint32_t lane, uint32_t lanes, uint32_t role);
CavityOrder *cavity_order(void); CavityAnswer *cavity_answer(void);
int32_t cavity_law(uint32_t into); uint32_t cavity_light_open(uint32_t a, uint32_t b); const uint32_t *cavity_light_band(uint32_t q, uint32_t whole); uint32_t cavity_light_close(void);
uint8_t *ll_framebuffer(void); int32_t ll_settled_row(uint32_t y);

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e3 + (double)t.tv_nsec * 1e-6; }
static uint64_t rs = 20261223u;
static uint64_t rnd(void) { uint64_t z = (rs += UINT64_C(0x9E3779B97F4A7C15)); z = (z ^ (z >> 30)) * UINT64_C(0xBF58476D1CE4E5B9); z = (z ^ (z >> 27)) * UINT64_C(0x94D049BB133111EB); return z ^ (z >> 31); }
static int32_t upto(int32_t n) { return (int32_t)(rnd() % (uint64_t)n); }
static void *world_new(const uint64_t seed[2]) { void *w = aligned_alloc(64, (law_bytes() + 63u) & ~UINT64_C(63)); memset(w, 0, law_bytes()); law_arrive(w, seed); return w; }
static int fails;
static void say(const char *what, int ok) { printf("%-64s %s\n", what, ok ? "pass" : "FAIL"); fails += !ok; }

/* the meter stands where the shell stands: it holds the date, and an act of a hand cuts what stood after it */
static int64_t at_date; static uint32_t acts;
void cavity_act(void) { inputs_cut(at_date); acts++; }
int32_t cavity_digits(char *o, uint64_t v) { return sprintf(o, "%llu", (unsigned long long)v); }
int32_t cavity_fixed(char *o, uint32_t v, uint32_t places) { return sprintf(o, "%.*f", (int)places, v / 65536.); }
int32_t cavity_words(char *o, const char *t) { return sprintf(o, "%s", t); }

static void hand_new(CavityHand *h, int32_t *view, int32_t x, int32_t y) {
    memset(h, 0, sizeof *h);
    h->w = 900; h->h = 1600; h->dpr16 = 32; h->open[0] = 100; h->open[1] = 1300; h->view = view; h->phase = LAW_DOWN; h->last = INT64_MIN; h->date = at_date; h->x = h->x0 = x; h->y = h->y0 = y;
}
static void go(void *w, int32_t n) { inputs_read(inputs_registers()); law_run(w, n); at_date += n; }

/* a lane's share of a frame when the bands are dealt in turn */
static uint32_t of_lanes = 1, this_lane, bands;
static int32_t anew;                                      /* how many bands of 256 another lane has just had */
static void light_all(uint32_t a, uint32_t b) { if (cavity_light_open(a, b)) for (uint32_t q = 0; q < bands; q++) if (q % of_lanes == this_lane) cavity_light_band(q, anew && upto(256) < anew); cavity_light_close(); }

/* a frame of a mounted slab at a date, between the date before it and itself */
static void frame(int64_t date, int32_t between, double *law, double *light) {
    static uint32_t n;
    CavityOrder *o = cavity_order();
    o->between = 65536; o->registers = inputs_registers(); o->log_age = inputs_age();
    const double t0 = now();
    if (between < 65536) { o->date = date - 1; o->sight[0] = ++n; cavity_law(0); } else o->sight[0] = ++n;
    o->date = date; o->sight[1] = ++n; cavity_law(1);
    const double t1 = now();
    o->between = between; light_all(between < 65536 ? 0 : 1, 1);
    *law += (t1 - t0) / (between < 65536 ? 2. : 1.); *light += now() - t1;
}
static void order_new(int32_t w, int32_t h, uint32_t ask) {
    static uint32_t visit;
    CavityOrder *o = cavity_order(); memset(o, 0, sizeof *o); (void)w; bands = ((uint32_t)h + CAVITY_BAND - 1u) / CAVITY_BAND;
    o->seed[0] = law_seed[0]; o->seed[1] = law_seed[1]; o->visit = ++visit; o->dial[0] = 12; o->dial[1] = 5; o->ask = ask; o->open[0] = h / 14; o->open[1] = h - h / 5;
}

int main(int argc, char **argv) {
    const char *m = argc > 1 ? argv[1] : "return";
    uint64_t a[2], b[2], c[2];
    if (!strcmp(m, "return")) {
        const int32_t n = argc > 2 ? atoi(argv[2]) : 1000, tenth = n / 10;
        void *w = world_new(law_seed);
        law_digest(w, a);
        uint64_t out[11][2]; uint32_t bad = law_audit(w);
        for (int i = 0; i < 10; i++) { law_digest(w, out[i]); law_run(w, tenth); bad += law_audit(w); }
        law_digest(w, out[10]);
        int same = 1;
        for (int i = 9; i >= 0; i--) { law_run(w, -tenth); law_digest(w, b); same &= !memcmp(b, out[i], 16); bad += law_audit(w); }
        law_run(w, -tenth); bad += law_audit(w); law_run(w, tenth); law_digest(w, b);
        printf("arrival %016llx, date %d %016llx\n", (unsigned long long)a[0], tenth * 10, (unsigned long long)out[10][0]);
        say("every tenth on the way back is the tenth on the way out", same);
        say("arrival after the return, and after a look before arrival", !memcmp(a, b, 16));
        say("every register true at every stop", bad == 0);
    } else if (!strcmp(m, "digest")) {
        const int32_t n = atoi(argv[2]);
        void *w = world_new(law_seed);
        law_run(w, n); law_digest(w, a); law_run(w, -n); law_digest(w, b);
        printf("%016llx%016llx %016llx%016llx\n", (unsigned long long)a[0], (unsigned long long)a[1], (unsigned long long)b[0], (unsigned long long)b[1]);
    } else if (!strcmp(m, "visit")) {
        rs = strtoull(argv[2], 0, 0);
        const int32_t steps = atoi(argv[3]);
        void *w = world_new(law_seed);
        law_digest(w, a);
        CavityVisit v = { 0, 1, { law_seed[0], law_seed[1] }, { 0 }, { 12, 5 } };
        uint32_t drags = 0, taps = 0, holds = 0, back = 0, nothing = 0;
        for (int32_t k = 0; k < steps; k++) {
            CavityHand h;
            const int32_t what = upto(9);
            if (what < 5) {                                                        /* a finger goes down somewhere, drags or taps, and lifts */
                if (what == 4) { nothing++; v.view[0] += upto(6001) - 3000; v.view[1] = upto(9000); continue; }     /* or it is the lens that moves */
                const int32_t want = 1 + upto(2); int met = 0;
                for (int q = 0; q < 4000 && !met; q++) { const int32_t x = upto(900), y = upto(1300); hand_new(&h, v.view, x, y); met = law_touch(&h) && (h.mode == want || q > 3000); }
                if (!met) continue;
                const uint32_t was = acts;
                h.phase = LAW_HELD;
                if (what == 0) { h.held_ms = 90; h.phase = LAW_UP; law_touch(&h); go(w, 1 + upto(40)); taps += acts != was; continue; }
                const int32_t far_ = what == 1 ? 260 : 90;
                for (int i = 0; i < 12; i++) { h.x += upto(2 * far_ + 1) - far_; h.y += upto(2 * far_ + 1) - far_; h.date = at_date; h.held_ms += 50; law_touch(&h); go(w, 3); }
                h.phase = LAW_UP;
                for (int i = 0; i < 20; i++) { h.date = at_date; const int r = law_touch(&h); go(w, 1); if (!r) break; }
                drags += acts != was;
            } else if (what == 5) {                                                /* the button is held, and let go */
                hand_new(&h, v.view, 0, 0); law_button(&h);
                go(w, 1 + upto(260));
                h.phase = LAW_UP; h.date = at_date; law_button(&h);
                go(w, 1 + upto(160)); holds++;
            } else if (what < 8) go(w, upto(160));
            else { go(w, -upto(140)); back++; }
        }
        law_digest(w, b); v.date = at_date;
        static char text[5601];
        const uint32_t n = link_write(&v, law_origin, text);
        printf("%u drags, %u taps, %u pulls, %u turns back, %u on the lens; %u inputs in %u registers, date %lld, link of %u characters\n", drags, taps, holds, back, nothing, inputs_count(), inputs_registers(), (long long)at_date, n);
        say("the log's registers are true, and the world's", inputs_audit() == 0 && law_audit(w) == 0);
        if (n) {
            CavityVisit r;
            if (argc > 4) { FILE *f = fopen(argv[4], "w"); fprintf(f, "%.*s\n%016llx%016llx\n", (int)n, text, (unsigned long long)b[0], (unsigned long long)b[1]); fclose(f); }
            say("the link opens", link_read(text, n, law_origin, &r) == 0 && r.date == at_date && r.view[0] == v.view[0]);
            void *w2 = world_new(r.seed);
            law_run(w2, (int32_t)r.date); law_digest(w2, c);
            say("the visit from its link stands on the digest it left", !memcmp(b, c, 16));
            int refused = 0, tried = 0;
            static char worse[5600];
            for (uint32_t i = 0; i < n; i += 1 + n / 400u) for (int bit = 0; bit < 6; bit++) {
                static const char L[65] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
                memcpy(worse, text, n);
                const int at = (int)(strchr(L, text[i]) - L) ^ (1 << bit);
                worse[i] = L[at]; tried++; refused += link_read(worse, n, law_origin, &r) != 0;
            }
            printf("%d links with one flipped bit\n", tried);
            say("every one of them is refused", refused == tried);
            link_read(text, n, law_origin, &r);
        } else say("a visit past one register writes no link", inputs_count() > 230u);
        law_run(w, (int32_t)-at_date); law_digest(w, c);
        say("the visit returned stands on arrival", !memcmp(a, c, 16));
    } else if (!strcmp(m, "lanes")) {
        const uint32_t W = (uint32_t)atoi(argv[2]), H = (uint32_t)atoi(argv[3]); const int32_t D = atoi(argv[4]);
        uint8_t *whole[5], *join = malloc((size_t)W * H * 4u);
        static const uint32_t ks[4] = { 1, 2, 3, 6 };
        for (int i = 0; i < 5; i++) whole[i] = malloc((size_t)W * H * 4u);
        /* a visit with a pull in it, so the breath, the ash and the lens that turns are all on the glass */
        int32_t view[CAVITY_VIEW] = { 0 }; CavityHand h;
        at_date = D - 170; hand_new(&h, view, 0, 0); law_button(&h);
        at_date = D - 70; h.phase = LAW_UP; h.date = at_date; law_button(&h);
        size_t differ[4] = { 0 }; int64_t date[5] = { 0 };
        for (int q = 0; q < 4; q++) for (uint32_t j = 0; j < ks[q]; j++) {
            const uint64_t bytes = cavity_bytes(W, H, j, ks[q], 3);
            void *slab = aligned_alloc(64, (bytes + 63u) & ~UINT64_C(63)); memset(slab, 0xA5, bytes);
            cavity_give(slab, bytes);
            if (cavity_mount(W, H, j, ks[q], 3) != 0) { say("mount", 0); return 1; }
            order_new((int32_t)W, (int32_t)H, 3); of_lanes = ks[q]; this_lane = j;
            double law = 0, light = 0; uint32_t faults = 0;
            const int32_t stops[5] = { D - 120, D - 60, D, D + 1, D - 20 }, turn[5] = { 0, 300, 300, 2300, 0 }, part[5] = { 65536, 65536, 30000, 65536, 50000 };
            for (int i = 0; i < 5; i++) {
                cavity_order()->view[0] = turn[i]; cavity_order()->view[1] = turn[i] * 2; frame(stops[i], part[i], &law, &light); faults += cavity_answer()->faults; date[i] = cavity_answer()->date;
                for (uint32_t y = 0; y < H; y++) { const int32_t r = ll_settled_row(y); if (y / CAVITY_BAND % ks[q] != j) continue; const uint8_t *p = ll_framebuffer() + (size_t)r * W * 4u; if (!q) memcpy(whole[i] + (size_t)y * W * 4u, p, (size_t)W * 4u); else for (uint32_t x = 0; x < W; x++) differ[q] += memcmp(whole[i] + ((size_t)y * W + x) * 4u, p + 4 * x, 4) != 0; }
            }
            if (j == 0) printf("k %u lane 0: light %.2f ms a frame, slab %.1f MB, faults %u, entropy %.4f price %d\n", ks[q], light / 5., (double)bytes / 1e6, faults, cavity_answer()->reading[0] / 65536., cavity_answer()->reading[2]);
            fails += faults != 0;
            free(slab);
        }
        for (int q = 1; q < 4; q++) { printf("k %u: %zu differing pixels in five frames\n", ks[q], differ[q]); fails += differ[q] != 0; }
        (void)join; (void)date;
    } else if (!strcmp(m, "rest")) {
        const uint32_t W = (uint32_t)atoi(argv[2]), H = (uint32_t)atoi(argv[3]); const int32_t D = atoi(argv[4]), n = atoi(argv[5]);
        uint64_t *seen = calloc((size_t)n * 64u, 8); size_t differ[3] = { 0 }; uint32_t faults = 0;
        int32_t view[CAVITY_VIEW] = { 0 }; CavityHand h;
        at_date = D + 4; hand_new(&h, view, 0, 0); law_button(&h); at_date = D + 4 + n / 3; h.phase = LAW_UP; h.date = at_date; law_button(&h);
        at_date = D + n / 2; inputs_add(at_date, 24, 9000);
        for (int pass = 0; pass < 3; pass++) {
            static const int32_t part[3] = { 0, 256, 40 };
            const uint64_t bytes = cavity_bytes(W, H, 0, 1, 3);
            void *slab = aligned_alloc(64, (bytes + 63u) & ~UINT64_C(63)); memset(slab, 0xA5, bytes); cavity_give(slab, bytes);
            if (cavity_mount(W, H, 0, 1, 3) != 0) { say("mount", 0); return 1; }
            order_new((int32_t)W, (int32_t)H, 1); anew = part[pass];
            double law = 0, light = 0; uint64_t moved = 0;
            for (int32_t i = 0; i < n; i++) {
                if (i > 2 * n / 3 && i < 5 * n / 6) cavity_order()->view[0] += 90;                /* the lens turns for a while */
                if (i == n - 1) cavity_order()->ask |= 2u;
                frame(D + i, i & 1 ? 65536 : 20000, &law, &light); moved += cavity_answer()->moved;
                for (uint32_t q = 0; q < bands; q++) {
                    uint64_t k = UINT64_C(0xcbf29ce484222325); const uint8_t *p = ll_framebuffer() + (size_t)q * CAVITY_BAND * W * 4u; const size_t e = (size_t)((q + 1) * CAVITY_BAND < H ? CAVITY_BAND : H - q * CAVITY_BAND) * W / 2u;
                    for (size_t w = 0; w < e; w++) { uint64_t v; memcpy(&v, p + 8 * w, 8); k = (k ^ v) * UINT64_C(0x100000001b3); }
                    if (!pass) seen[(size_t)i * 64u + q] = k; else if (seen[(size_t)i * 64u + q] != k) { if (!differ[pass]++) printf("first at date %d, band %u\n", D + i, q); }
                }
            }
            faults += cavity_answer()->faults;
            printf("%-34s light %.2f ms a frame, %.1f%% of the observers changed in one\n", pass == 0 ? "asked only what has changed" : pass == 1 ? "asked everything" : "bands from lane to lane", light / n, 100. * (double)moved / n / ((double)W * H));
            anew = 0; free(slab);
        }
        say("a band asked only where it has changed is the band asked whole", !differ[1]); say("and it is whichever lane has it", !differ[2]); say("the lattice is true", !faults);
    } else if (!strcmp(m, "shot")) {
        const uint32_t W = (uint32_t)atoi(argv[2]), H = (uint32_t)atoi(argv[3]);
        const uint64_t bytes = cavity_bytes(W, H, 0, 1, 3);
        void *slab = aligned_alloc(64, (bytes + 63u) & ~UINT64_C(63)); memset(slab, 0, bytes); cavity_give(slab, bytes);
        if (cavity_mount(W, H, 0, 1, 3) != 0) return 1;
        order_new((int32_t)W, (int32_t)H, 1);
        for (int i = 5; i < argc; i++) {
            if (argv[i][0] == 't') { cavity_order()->view[0] = atoi(argv[i] + 1); continue; }
            if (argv[i][0] == 'u') { cavity_order()->view[1] = atoi(argv[i] + 1); continue; }
            if (argv[i][0] == 'z') { cavity_order()->view[2] = atoi(argv[i] + 1); continue; }
            if (argv[i][0] == 'h') { cavity_order()->view[5] = atoi(argv[i] + 1); continue; }
            if (argv[i][0] == 'k') { at_date = atoi(argv[i] + 1); inputs_add(at_date, 24, 9000); continue; }
            if (argv[i][0] == 'p') { CavityHand h; at_date = atoi(argv[i] + 1); hand_new(&h, cavity_order()->view, 0, 0); h.w = (int32_t)W; h.h = (int32_t)H; h.open[0] = (int32_t)H / 14; h.open[1] = (int32_t)(H - H / 5); law_button(&h); at_date += atoi(strchr(argv[i], ':') + 1); h.phase = LAW_UP; h.date = at_date; law_button(&h); continue; }
            if (argv[i][0] == 'f') {                                                  /* fX,Y>X,Y:D:N a finger from one place to another, held for N dates from date D */
                CavityHand h; int x0, y0, x1, y1, d, n; if (sscanf(argv[i], "f%d,%d>%d,%d:%d:%d", &x0, &y0, &x1, &y1, &d, &n) != 6) return 1;
                at_date = d; hand_new(&h, cavity_order()->view, x0, y0); h.w = (int32_t)W; h.h = (int32_t)H; h.open[0] = (int32_t)H / 14; h.open[1] = (int32_t)(H - H / 5);
                printf("the finger meets %d\n", law_touch(&h) ? h.mode : -1); h.phase = LAW_HELD; h.held_ms = 200;
                for (int32_t q = 0; q <= n; q++) { h.date = at_date = d + q; h.x = x0 + (x1 - x0) * q / (n ? n : 1); h.y = y0 + (y1 - y0) * q / (n ? n : 1); if (q == n) h.phase = LAW_UP; law_touch(&h); }
                continue;
            }
            double law = 0, light = 0;
            frame(atoi(argv[i]), 65536, &law, &light); law = 0; light = 0; cavity_order()->sight[0]++; frame(atoi(argv[i]) + 1, 65536, &law, &light);
            printf("date %s: law %.2f ms, light %.2f ms on one lane, %u of %u observers changed\n", argv[i], law, light, cavity_answer()->moved, W * H);
            char name[512]; snprintf(name, sizeof name, "%s_%05d.ppm", argv[4], atoi(argv[i]));
            FILE *f = fopen(name, "wb"); fprintf(f, "P6\n%u %u\n255\n", W, H);
            const uint8_t *p = ll_framebuffer(); for (size_t q = 0; q < (size_t)W * H; q++) fwrite(p + 4 * q, 1, 3, f);
            fclose(f);
        }
    } else if (!strcmp(m, "entropy")) {
        const int32_t A = atoi(argv[2]), Z = atoi(argv[3]), S = atoi(argv[4]);
        void *w = world_new(law_seed); static uint32_t counts[4096];
        double *e = calloc((size_t)(Z / 8 + 2), sizeof *e), least = 99, sum = 0, whole = 0, arrived = 0; int32_t n = 0, at = 0, k = 0, falls = 0;
        law_run(w, A);
        for (int32_t d = A; d <= Z; d += 8) {
            CavityReading r; uint32_t all = 0;
            law_labels(w, 12, -INT64_MAX, INT64_MAX, counts); dial_look(counts, 12, law_live(w), 5, (uint64_t)d, &r); whole = r.exact; if (!n) arrived = whole;
            law_labels(w, 12, d + S - law_life, INT64_MAX, counts); for (int i = 0; i < 4096; i++) all += counts[i];
            dial_look(counts, 12, all, 5, (uint64_t)d, &r); e[n++] = r.exact; all = 0;             /* those that will still move S dates from now */
            if (n > S / 8) { law_labels(w, 12, d - law_life, d - S, counts); for (int i = 0; i < 4096; i++) all += counts[i]; dial_look(counts, 12, all, 5, (uint64_t)d, &r); const double up = r.exact - e[n - 1 - S / 8]; sum += up; k++; falls += up < 0; if (up < least) { least = up; at = d - S; } }
            law_run(w, 8);
        }
        printf("entropy %.4f at date %d, %.4f at date %d. the same parcels %d dates later: %.4f of a bit more on average, %.4f at least, from date %d; lower at %d of %d dates\n", arrived, A, whole, Z, S, sum / k, least, at, falls, k);
        say("what stands in the chamber spreads", least >= -1. / 32.);
    } else if (!strcmp(m, "dial")) {
        const uint32_t n = (uint32_t)atoi(argv[2]);
        static uint32_t counts[4096]; double worst = 0; uint32_t near_ = n, right = n;
        static const uint32_t ls[4] = { 3, 6, 9, 12 };
        for (int a4 = 0; a4 < 4; a4++) for (uint32_t eps = 5; eps <= 12; eps++) {
            const uint32_t labels = 1u << ls[a4]; uint32_t total = 0;
            for (uint32_t i = 0; i < labels; i++) total += counts[i] = (uint32_t)(rnd() % 97u) * (rnd() & 1u);
            CavityReading r; dial_look(counts, ls[a4], total, eps, 1, &r);
            const double M = r.bins, x = M * r.exact / (4. * ls[a4]), pi = 3.14159265358979323846;
            static double seen[201]; memset(seen, 0, sizeof seen); uint32_t ten = 0, ok = 0; const int64_t base = (int64_t)x - 100;
            for (uint32_t k = 0; k < n; k++) { dial_look(counts, ls[a4], total, eps, rnd(), &r); const int64_t q = (int64_t)r.bin - base; if (q >= 0 && q <= 200) seen[q] += 1. / n; ten += (double)r.bin - x <= 10. && x - (double)r.bin <= 10.; ok += r.read - r.exact <= 1. / (1u << eps) && r.exact - r.read <= 1. / (1u << eps); }
            double c1 = 0, c2 = 0;
            for (int q = 0; q <= 200; q++) { const double d = x - (double)(base + q), s1 = sin(pi * d), s2 = M * sin(pi * d / M); const double p = d == 0. ? 1. : s1 * s1 / (s2 * s2); c1 += seen[q]; c2 += p; const double g = c1 - c2 < 0 ? c2 - c1 : c1 - c2; if (q > 60 && q < 140 && g > worst) worst = g; }
            if (ten < near_) near_ = ten;
            if (ok < right) right = ok;
            const double want = ceil(sqrt((double)labels * (1u << eps)) + ls[a4] * log(2.) * (1u << eps) - 1e-9);
            if ((double)r.price != want) { say("the price is the formula", 0); }
        }
        printf("largest gap of the cumulative laws %.5f, fewest within ten bins %.4f, fewest within the accuracy %.4f\n", worst, near_ / (double)n, right / (double)n);
        say("the bins follow their law within 0.003, 17 of 18 within ten bins, two thirds within the accuracy", worst <= 0.0035 && near_ >= n / 18. * 17. && right >= n / 3. * 2.);
    } else if (!strcmp(m, "time")) {
        const int32_t n = atoi(argv[2]);
        void *w = world_new(law_seed); static uint32_t counts[4096];
        for (int32_t d = 0; d < n; d += n / 8) { law_run(w, n / 8 - 8); const double t0 = now(); for (int i = 0; i < 8; i++) law_run(w, 1); const double t1 = now(); law_labels(w, 12, -INT64_MAX, INT64_MAX, counts); CavityReading r; dial_look(counts, 12, law_live(w), 5, (uint64_t)law_date(w), &r); const double t2 = now(); printf("date %lld live %u: %.3f ms a date, dial %.3f ms, entropy %.4f read %.4f price %u\n", (long long)law_date(w), law_live(w), (t1 - t0) / 8., t2 - t1, r.exact, r.read, r.price); }
    }
    if (fails) printf("%d FAILED\n", fails);
    return fails != 0;
}
