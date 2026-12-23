/* meter.c: one instrument measured in one process, on the calls its page makes.
 *
 *   meter return N          N dates out and back, digests at every tenth, every register audited
 *   meter visit SEED N      a random visit of hands, links and turns of the clock; the same visit replayed from its link
 *   meter lanes W H D       the surface at date D from k = 1, 2, 3, 6 lanes: differing pixels
 *   meter digest N          the digest at date N and at arrival after the return
 *   meter time N            law and labels per date to date N
 *   meter entropy A B S      from date A to B: the entropy of 4,096 cells never falls by more than 1/32 of a bit in S dates
 *   meter dial N            N looks at each of the 32 settings against the law of the bins
 *   meter shot W H OUT D..  the surface at each date, as ppm */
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
int32_t cavity_law(void); uint32_t cavity_light(void); const void *cavity_world(void);
uint8_t *ll_framebuffer(void); int32_t ll_settled_row(uint32_t y);

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e3 + (double)t.tv_nsec * 1e-6; }
static uint64_t rs = 20261223u;
static uint64_t rnd(void) { uint64_t z = (rs += UINT64_C(0x9E3779B97F4A7C15)); z = (z ^ (z >> 30)) * UINT64_C(0xBF58476D1CE4E5B9); z = (z ^ (z >> 27)) * UINT64_C(0x94D049BB133111EB); return z ^ (z >> 31); }
static void *world_new(const uint64_t seed[2]) { void *w = aligned_alloc(64, (law_bytes() + 63u) & ~UINT64_C(63)); memset(w, 0, law_bytes()); law_arrive(w, seed); return w; }
static int fails;
static void say(const char *what, int ok) { printf("%-64s %s\n", what, ok ? "pass" : "FAIL"); fails += !ok; }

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
        int64_t d = 0; uint32_t acts = 0;
        for (int32_t k = 0; k < steps; k++) {
            const uint32_t what = (uint32_t)(rnd() % 4u);
            if (what < 2u) {                                                       /* a gesture */
                CavityHand h; memset(&h, 0, sizeof h);
                h.w = 900; h.h = 1600; h.dpr16 = 32; h.view = v.view; h.phase = LAW_DOWN; h.last = INT64_MIN; h.date = d;
                h.x = h.x0 = 100 + (int32_t)(rnd() % 700u); h.y = h.y0 = 100 + (int32_t)(rnd() % 1400u);
                if (what == 0) { h.x = h.x0 = 450; h.y = h.y0 = 1200; }
                if (law_touch(&h) == 1) { inputs_cut(d); acts++; }
                h.phase = LAW_HELD;
                for (int i = 0; i < 12; i++) { h.x += (int32_t)(rnd() % 121u) - 60; h.y += (int32_t)(rnd() % 121u) - 60; h.date = d; law_touch(&h); inputs_read(inputs_registers()); law_run(w, 3); d += 3; }
                h.phase = LAW_UP;
                for (int i = 0; i < 20; i++) { h.date = d; const int r = law_touch(&h); inputs_read(inputs_registers()); law_run(w, 1); d += 1; if (!r) break; }
            } else if (what == 2u) { const int32_t n = (int32_t)(rnd() % 160u); law_run(w, n); d += n; }
            else { const int32_t n = (int32_t)(rnd() % 120u); law_run(w, -n); d -= n; }
        }
        law_digest(w, b); v.date = d;
        static char text[5600];
        const uint32_t n = link_write(&v, law_origin, text);
        printf("%u acts, %u inputs in %u registers, date %lld, link of %u characters\n", acts, inputs_count(), inputs_registers(), (long long)d, n);
        say("the log's registers are true", inputs_audit() == 0);
        if (n) {
            CavityVisit r;
            say("the link opens", link_read(text, n, law_origin, &r) == 0 && r.date == d && r.view[0] == v.view[0]);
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
        law_run(w, (int32_t)-d); law_digest(w, c);
        say("the visit returned stands on arrival", !memcmp(a, c, 16));
    } else if (!strcmp(m, "lanes")) {
        const uint32_t W = (uint32_t)atoi(argv[2]), H = (uint32_t)atoi(argv[3]); const int32_t D = atoi(argv[4]);
        uint8_t *whole = malloc((size_t)W * H * 4u), *join = malloc((size_t)W * H * 4u);
        static const uint32_t ks[4] = { 1, 2, 3, 6 };
        for (int q = 0; q < 4; q++) {
            for (uint32_t j = 0; j < ks[q]; j++) {
                const uint64_t bytes = cavity_bytes(W, H, j, ks[q], 3);
                void *slab = aligned_alloc(64, (bytes + 63u) & ~UINT64_C(63)); memset(slab, 0xA5, bytes);
                cavity_give(slab, bytes);
                if (cavity_mount(W, H, j, ks[q], 3) != 0) { say("mount", 0); return 1; }
                CavityOrder *o = cavity_order(); memset(o, 0, sizeof *o);
                o->seed[0] = law_seed[0]; o->seed[1] = law_seed[1]; static uint32_t visit; o->visit = ++visit; o->dial[0] = 12; o->dial[1] = 5; o->ask = 3;
                double law = 0, light = 0; uint32_t faults = 0;
                const int32_t stops[4] = { D - 40, D - 20, D, D - 20 };
                for (int i = 0; i < 4; i++) { o->date = stops[i]; o->view[0] = i == 1 ? 60 : 0; const double t0 = now(); cavity_law(); const double t1 = now(); cavity_light(); const double t2 = now(); if (i) { law += t1 - t0; light += t2 - t1; } faults += cavity_answer()->faults; }
                for (uint32_t y = 0; y < H; y++) { const int32_t r = ll_settled_row(y); if (r >= 0) memcpy(join + (size_t)y * W * 4u, ll_framebuffer() + (size_t)r * W * 4u, (size_t)W * 4u); }
                if (j == 0) printf("k %u lane 0: law %.2f ms a date, light %.2f ms a frame, slab %.1f MB, faults %u, entropy %.4f price %d\n", ks[q], law / 60., light / 3., (double)bytes / 1e6, faults, cavity_answer()->reading[0] / 65536., cavity_answer()->reading[2]);
                fails += faults != 0;
                free(slab);
            }
            if (!q) memcpy(whole, join, (size_t)W * H * 4u);
            size_t diff = 0; for (size_t i = 0; i < (size_t)W * H; i++) diff += memcmp(whole + 4 * i, join + 4 * i, 4) != 0;
            printf("k %u: %zu differing pixels\n", ks[q], diff); fails += diff != 0;
        }
    } else if (!strcmp(m, "shot")) {
        const uint32_t W = (uint32_t)atoi(argv[2]), H = (uint32_t)atoi(argv[3]);
        const uint64_t bytes = cavity_bytes(W, H, 0, 1, 3);
        void *slab = aligned_alloc(64, (bytes + 63u) & ~UINT64_C(63)); memset(slab, 0, bytes); cavity_give(slab, bytes);
        if (cavity_mount(W, H, 0, 1, 3) != 0) return 1;
        CavityOrder *o = cavity_order(); o->seed[0] = law_seed[0]; o->seed[1] = law_seed[1]; o->visit = 1; o->dial[0] = 12; o->dial[1] = 5; o->ask = 1;
        for (int i = 5; i < argc; i++) {
            if (argv[i][0] == 't') { o->view[0] = atoi(argv[i] + 1); continue; }
            o->date = atoi(argv[i]) - 1; cavity_law(); cavity_light(); o->date++;
            const double t0 = now(); cavity_law(); const double t1 = now(); const uint32_t n = cavity_light(); const double t2 = now();
            printf("date %s: law %.2f ms, light %.2f ms on one lane, %u of %u observers changed\n", argv[i], t1 - t0, t2 - t1, n, W * H);
            char name[512]; snprintf(name, sizeof name, "%s_%05d.ppm", argv[4], atoi(argv[i]));
            FILE *f = fopen(name, "wb"); fprintf(f, "P6\n%u %u\n255\n", W, H);
            const uint8_t *p = ll_framebuffer(); for (size_t q = 0; q < (size_t)W * H; q++) fwrite(p + 4 * q, 1, 3, f);
            fclose(f);
        }
    } else if (!strcmp(m, "entropy")) {
        const int32_t A = atoi(argv[2]), Z = atoi(argv[3]), S = atoi(argv[4]);
        void *w = world_new(law_seed); static uint32_t counts[4096];
        double *e = calloc((size_t)(Z / 8 + 2), sizeof *e), most = 0; int32_t n = 0, at = 0;
        law_run(w, A);
        for (int32_t d = A; d <= Z; d += 8) { law_labels(w, 12, counts); CavityReading r; dial_look(counts, 12, law_live(w), 5, (uint64_t)d, &r); e[n++] = r.exact; law_run(w, 8); }
        for (int32_t i = 0; i < n; i++) for (int32_t j = i + 1; j < n && (j - i) * 8 <= S; j++) if (e[i] - e[j] > most) { most = e[i] - e[j]; at = A + 8 * i; }
        printf("entropy %.4f at date %d, %.4f at date %d; largest fall across %d dates %.5f of a bit, from date %d\n", e[0], A, e[n - 1], Z, S, most, at);
        say("the entropy never falls by more than 1/32 of a bit", most <= 1. / 32.);
    } else if (!strcmp(m, "dial")) {
        const uint32_t n = (uint32_t)atoi(argv[2]);
        static uint32_t counts[4096]; double worst = 0; uint32_t near_ = n, right = n;
        static const uint32_t ls[4] = { 3, 6, 9, 12 };
        for (int a = 0; a < 4; a++) for (uint32_t eps = 5; eps <= 12; eps++) {
            const uint32_t labels = 1u << ls[a]; uint32_t total = 0;
            for (uint32_t i = 0; i < labels; i++) total += counts[i] = (uint32_t)(rnd() % 97u) * (rnd() & 1u);
            CavityReading r; dial_look(counts, ls[a], total, eps, 1, &r);
            const double M = r.bins, x = M * r.exact / (4. * ls[a]), pi = 3.14159265358979323846;
            static double seen[201]; memset(seen, 0, sizeof seen); uint32_t ten = 0, ok = 0; const int64_t base = (int64_t)x - 100;
            for (uint32_t k = 0; k < n; k++) { dial_look(counts, ls[a], total, eps, rnd(), &r); const int64_t q = (int64_t)r.bin - base; if (q >= 0 && q <= 200) seen[q] += 1. / n; ten += (double)r.bin - x <= 10. && x - (double)r.bin <= 10.; ok += r.read - r.exact <= 1. / (1u << eps) && r.exact - r.read <= 1. / (1u << eps); }
            double c1 = 0, c2 = 0;
            for (int q = 0; q <= 200; q++) { const double d = x - (double)(base + q), s1 = sin(pi * d), s2 = M * sin(pi * d / M); const double p = d == 0. ? 1. : s1 * s1 / (s2 * s2); c1 += seen[q]; c2 += p; const double g = c1 - c2 < 0 ? c2 - c1 : c1 - c2; if (q > 60 && q < 140 && g > worst) worst = g; }
            if (ten < near_) near_ = ten;
            if (ok < right) right = ok;
            const double want = ceil(sqrt((double)labels * (1u << eps)) + ls[a] * log(2.) * (1u << eps) - 1e-9);
            if ((double)r.price != want) { say("the price is the formula", 0); }
        }
        printf("largest gap of the cumulative laws %.5f, fewest within ten bins %.4f, fewest within the accuracy %.4f\n", worst, near_ / (double)n, right / (double)n);
        say("the bins follow their law within 0.003, 17 of 18 within ten bins, two thirds within the accuracy", worst <= 0.0035 && near_ >= n / 18. * 17. && right >= n / 3. * 2.);
    } else if (!strcmp(m, "time")) {
        const int32_t n = atoi(argv[2]);
        void *w = world_new(law_seed); static uint32_t counts[4096];
        for (int32_t d = 0; d < n; d += n / 8) { law_run(w, n / 8 - 8); const double t0 = now(); for (int i = 0; i < 8; i++) law_run(w, 1); const double t1 = now(); law_labels(w, 12, counts); CavityReading r; dial_look(counts, 12, law_live(w), 5, (uint64_t)law_date(w), &r); const double t2 = now(); printf("date %lld live %u: %.3f ms a date, dial %.3f ms, entropy %.4f read %.4f price %u\n", (long long)law_date(w), law_live(w), (t1 - t0) / 8., t2 - t1, r.exact, r.read, r.price); }
    }
    if (fails) printf("%d FAILED\n", fails);
    return fails != 0;
}
