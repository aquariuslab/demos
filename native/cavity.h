/* cavity.h: one instrument in one zero-import module.
 *
 * the module is instantiated once for the page and once for each lane. the page's instance is the cut: it holds the shell,
 * the clock and the registers of the inputs, and writes the orders. one lane holds the world and steps it at its own pace.
 * the others hold the light. what the world shows of a date is a sight: it is written once and read by every lane, and a
 * frame stands between two of them, so the glass moves at the pace of the display whatever the law takes. the glass is cut
 * into bands of 64 rows, and a lane that is free takes the next one, so a fast core draws more of them than a slow one and
 * none waits. the bus is two orders, the answers, the bands, the input registers, four sights and two plates. */
#ifndef CAVITY_H
#define CAVITY_H
#include <stdint.h>
#include <stddef.h>
#include "softpoint.h"

#define CV_API __attribute__((visibility("default"), used))

enum { CAVITY_LAW = 1, CAVITY_LIGHT = 2 };
enum { CAVITY_BAND = 64, CAVITY_LOG = 64, CAVITY_VIEW = 8, CAVITY_LANES = 12, CAVITY_LAWS = CAVITY_LANES - 1, CAVITY_READINGS = 8 };       /* the last answer is the law's */

typedef struct {                        /* 128 bytes, the cut's word to every lane */
    int64_t  date;                      /* the frame closes on this date */
    uint64_t seed[2];
    int32_t  view[CAVITY_VIEW];
    uint32_t registers, log_age;        /* input registers in use; steps when one changes */
    uint32_t visit;                     /* steps when the world must arrive anew */
    uint32_t ask;                       /* 1 the dial, 2 the digest and every audit */
    uint32_t dial[2];                   /* log2 of the labels, log2 of one over the accuracy */
    uint32_t sight[2];                  /* the two sights a frame stands between, by their number */
    int32_t  open[2];                   /* the rows between which the surface is clear of the browser and of the controls */
    int32_t  between;                   /* how far the frame stands from the first of its two dates to the second, in 1/65,536 */
    uint32_t pad[7];
} CavityOrder;

typedef struct {                        /* 128 bytes, a lane's answer. the first word is written last. */
    uint32_t number, faults;
    int64_t  date;
    uint64_t digest[2];
    uint32_t touching, spare[3];        /* contact points of what the light holds */
    uint32_t moved, live, law_us, light_us;
    int32_t  reading[CAVITY_READINGS];
    uint32_t pad[8];
} CavityAnswer;
_Static_assert(sizeof(CavityOrder) == 128 && sizeof(CavityAnswer) == 128, "one bus");

/* ── the inputs: flipped sites of qbit registers, in the order of time ─────────────────────────── */

typedef struct { int64_t date; uint64_t word; uint32_t kind, seq; } CavityInput;
#define CAVITY_EPOCH UINT64_C(50000000000000)          /* the arrival stands in the middle of 10^14 dates */
int32_t  inputs_add(int64_t date, uint32_t kind, uint64_t word);       /* one site flipped; -2 when the log is full */
void     inputs_cut(int64_t date);                                      /* flips out every site at or after a date */
uint32_t inputs_registers(void);
uint32_t inputs_count(void);
uint32_t inputs_age(void);
void     inputs_read(uint32_t registers);                               /* the lanes' view of the same registers */
int32_t  inputs_audit(void);                                            /* registers whose count, order or folds fail */
int32_t  inputs_of(uint32_t channel, const CavityInput **list);         /* channel = kind >> 3 */
int32_t  inputs_last(uint32_t channel, int64_t date, const CavityInput **list);   /* index of the last one at or before a date, or -1 */
uint64_t (*inputs_log(void))[512];

/* ── the dial: the entropy of any counts, and what it costs to read ────────────────────────────── */

typedef struct { double exact, read; uint32_t bin, bins, price; } CavityReading;
double   dial_log2(uint32_t n);
uint32_t dial_bins(uint32_t labels_log2, uint32_t eps_log2);
uint32_t dial_price(uint32_t labels_log2, uint32_t eps_log2);
void     dial_look(const uint32_t *counts, uint32_t labels_log2, uint32_t total, uint32_t eps_log2, uint64_t key, CavityReading *out);

/* ── the link: a visit as one register ─────────────────────────────────────────────────────────── */

typedef struct { int64_t date; int32_t dir; uint64_t seed[2]; int32_t view[CAVITY_VIEW]; uint32_t dial[2]; } CavityVisit;
uint32_t link_write(const CavityVisit *v, uint32_t origin, char *out);              /* characters written; 0 when it no longer fits */
int32_t  link_read(const char *in, uint32_t n, uint32_t origin, CavityVisit *v);    /* flips the inputs into the log; < 0 refuses */

/* ── digits ────────────────────────────────────────────────────────────────────────────────────── */

int32_t  cavity_digits(char *out, uint64_t v);                              /* in groups of three. each returns the bytes it wrote */
int32_t  cavity_fixed(char *out, uint32_t v65536, uint32_t places);
int32_t  cavity_words(char *out, const char *text);

/* ── the lens ──────────────────────────────────────────────────────────────────────────────────── */

typedef struct { float F, cx, cy, at[3], right[3], up[3], ahead[3], dist, under; } CavityLens;     /* under: how far below its middle the glass ends, a unit away */
typedef struct {                        /* how an instrument is seen when it arrives, in its own widths */
    float   at[3], dist, tall, wide, low, least;          /* where the lens looks and from how far; what the open part holds; the ground; how low the lens may go */
    int32_t turn, tilt, tilts[2], zooms[2], roam;
} CavityHome;
extern const CavityHome law_home;
void     cavity_sine(int32_t turn65536, float *s, float *c);
void     cavity_lens(CavityLens *o, int32_t w, int32_t h, const int32_t open[2], const int32_t view[CAVITY_VIEW]);
int      cavity_see(const CavityLens *l, const float p[3], float at[3]);             /* a place on the glass, and one over its depth */
int      cavity_lens_hands(int32_t view[CAVITY_VIEW], int32_t w, int32_t h, const int32_t open[2], int32_t dpr16, const SpPlane *touch, const int32_t point[2], int32_t hands, float ms);
void     cavity_lens_home(void);
void     cavity_lens_near(int32_t view[CAVITY_VIEW], int32_t by);

/* ── what an instrument links: its law, its light and its touch ────────────────────────────────── */

#define LAW_DOWN 0
#define LAW_HELD 1
#define LAW_UP   2
typedef struct { int32_t id, phase, x, y, x0, y0, w, h, dpr16, open[2], held_ms; int64_t date; int32_t *view; int32_t mode, word[4]; int64_t last; uint64_t last_word; } CavityHand;

extern const uint32_t law_origin;                       /* the first digit of every bank: 2 fluid, 3 water, 4 beach, 5 brot, 6 smoke */
extern const int32_t  law_pace;                         /* dates a second */
extern const int64_t  law_turns[2];                     /* the clock turns by itself at these dates; equal words never turn */
extern const uint64_t law_seed[2];
extern const int64_t  law_life;                         /* dates a thing moves in the world before it rests */
uint64_t law_bytes(void);
void     law_arrive(void *world, const uint64_t seed[2]);
void     law_run(void *world, int32_t dates);           /* signed: the law or its inverse */
int64_t  law_date(const void *world);
uint32_t law_live(const void *world);                    /* and the points of the world that are in contact */
uint32_t law_touching(const void *light, const void *sight);
void     law_digest(const void *world, uint64_t out[2]);
uint32_t law_audit(const void *world);                  /* faults found */
void     law_labels(const void *world, uint32_t labels_log2, int64_t after, int64_t before, uint32_t *counts);   /* of what came into the world between two dates */
int32_t  law_read(const void *world, const CavityOrder *o, int32_t out[CAVITY_READINGS - 4]);   /* its own further readings */
uint64_t law_sight_bytes(void);
uint32_t law_see(const void *world, void *sight);        /* all the light needs of this date; returns the bytes written */
int64_t  law_sight_date(const void *sight);
uint64_t law_light_bytes(int32_t w, int32_t h, int32_t lanes);
int32_t  law_light_mount(void *light, int32_t w, int32_t h, int32_t lanes);
/* a frame between two dates it was shown: opened once in every lane, then drawn band by band, each band by whichever lane is
 * free. `whole` when that lane was not the last to draw the band. returns the observers that changed. */
void     law_light_open(void *light, const void *a, const void *b, float between, int32_t w, int32_t h, const CavityOrder *o);
uint32_t law_light_band(void *light, int32_t band, int whole);
int32_t  law_touch(CavityHand *h);                      /* 0 when the hand is not on anything of the instrument's: then it moves the lens */
void     law_button(const CavityHand *h);               /* the instrument's own button, down and up */
int32_t  law_fill(int64_t date);                        /* how full the ring of the button is, in 1/65,536 */
int32_t  law_line(char *out, const int32_t reading[CAVITY_READINGS], int64_t date);   /* the instrument's own line of digits; the characters written */
void     cavity_act(void);                              /* a hand acts: what stood after its date gives way, and time goes forward */
#endif
