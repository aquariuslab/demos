/* smoke.h: the chamber, the cigarette, the hands and the dials of the law */
#ifndef SMOKE_H
#define SMOKE_H
#include <stdint.h>

enum {
    SMOKE_NX = 64, SMOKE_NY = 64, SMOKE_NZ = 128,        /* cells of the chamber: twice as tall as it is wide */
    SMOKE_CELL = 10,                                     /* 1,024 places a cell, 2^49 places in all */
    SMOKE_WX = SMOKE_NX << SMOKE_CELL, SMOKE_WZ = SMOKE_NZ << SMOKE_CELL,
    SMOKE_SLOTS = 254, SMOKE_REGISTERS = 256, SMOKE_N = SMOKE_SLOTS * SMOKE_REGISTERS,
    SMOKE_PER_DATE = 8, SMOKE_BURN = SMOKE_N / SMOKE_PER_DATE,
    SMOKE_AGES = 16384,
    SMOKE_LIFE = 1500, SMOKE_WAITS = 900,                /* dates a parcel moves in the chamber, then it rests where it is; the most it waits in the lungs */
    /* the cigarette stands on its filter: 33,000 places tall, 3,300 wide */
    SMOKE_TIP = 33000, SMOKE_END = 12400, SMOKE_RADIUS = 1650, SMOKE_RING = 1850,
    /* a parcel's circulation: three components of 7,873 steps, a step of 16 */
    SMOKE_SPINS = 7873, SMOKE_SPIN = 3936, SMOKE_SPIN_LOG2 = 4,
    /* the dials of the law */
    SMOKE_PSI = 5, SMOKE_WIND = 16, SMOKE_LIFT = 3,
    /* a pull: dates to the lips and back to its stand, dates it takes to swing out of the way and to hang there, and how
     * near the lips that is in 1/32,768; the shortest and the longest draw, parcels a date while it draws, dates the puff
     * takes from the lips to the wall of the chamber */
    SMOKE_PIVOT = 26, SMOKE_RETURN = 42, SMOKE_SWING = 22, SMOKE_LINGER = 78, SMOKE_HOLD = 21600, SMOKE_DRAW_LEAST = 14, SMOKE_DRAW_MOST = 200, SMOKE_DRAW = 48, SMOKE_WAY = 34, SMOKE_SLOWS = 38,
    SMOKE_PULLS = 256
};
#define SMOKE_COOL_Q32 UINT64_C(8497424)                 /* 1 - 2^(-1/350) in 1/2^32: heat halves every 350 dates */

/* ── the ash that has left the rod ─────────────────────────────────────────────────────────────── */

enum { ASH_ONE = 256, ASH_BODIES = 1152, ASH_FALLS = 126, ASH_AWAKE = 128, SMOKE_LUMP = 1320, SMOKE_LUMP_FROM = SMOKE_END - 1320, SMOKE_LUMPS = ((SMOKE_TIP - SMOKE_LUMP_FROM) / SMOKE_LUMP + 1) * 4 };
typedef struct { int32_t x[3][3], v[3][3]; int64_t heat[3][3]; uint16_t met[4]; } AshBody;     /* three grains: where, how fast, what friction has taken, and the step each first struck; 152 bytes */
typedef struct { int64_t date; int32_t top, pad; } AshFall;                     /* the date it broke and where the ash had ended */
typedef struct {
    int32_t top, falls;                                  /* where the ash ends along the rod, and how often it has broken */
    AshFall fall[ASH_FALLS];
    int32_t fell[ASH_BODIES];                            /* the date each body left the rod, -1 while it is on it */
    AshBody body[ASH_BODIES];
} SmokeAsh;
typedef struct {
    int64_t  date;
    uint64_t seed[2];
    uint64_t pad;
    uint64_t film[2][SMOKE_REGISTERS][512];              /* 512 registers of 4,096 bytes */
    SmokeAsh ash;
} SmokeWorld;

/* ── what the hands have made of it: functions of the inputs and the date ──────────────────────── */

typedef struct {
    int32_t t0, in, t1, t2, lift, land;                  /* it sets out for the lips and the dates that takes; it is let go; it goes back to its stand; its coal leaves the chamber and is back in it */
    int32_t g0, after;                                   /* how near the lips it was when it set out, and the pull it came from, or -1 */
    int32_t first, count, start, span;                   /* the parcels it holds, and the dates over which they enter the chamber */
    int32_t foot[3], tilt, h[2];                         /* where the lips are and how it stands there */
    int32_t lips[3], wall[3], d[3], e1[3], e2[3];        /* the way of the puff, its direction and its ring, 1/16384 */
} SmokePull;
typedef struct { int32_t t, n, rate, pull; } SmokeRate;  /* from date t it burns `rate` parcels a date, into the chamber or into pull */
typedef struct {
    uint32_t age;                                        /* the inputs it was made from */
    int32_t pulls, rates;
    SmokePull pull[SMOKE_PULLS];
    SmokeRate rate[5 * SMOKE_PULLS + 2];
} SmokePlan;
typedef struct {
    int32_t foot[3], axis[3], ex[3], ey[3], tip[3];      /* places; directions in 1/16384 */
    int32_t burnt;
} SmokePose;

int32_t  smoke_sin(int32_t turn65536);                   /* 1/16384 */
void     smoke_plan(SmokePlan *p, uint64_t seed);
void     smoke_dates(const SmokePlan *p, int32_t *born, int32_t *out);   /* the date each parcel leaves the paper, and the date it enters the chamber */
int32_t  smoke_burnt(const SmokePlan *p, int64_t t);     /* parcels that have left the paper before date t */
void     smoke_carried(int64_t t, int32_t at[3]);        /* where the hand holds its foot */
void     smoke_pose(const SmokePlan *p, int64_t t, SmokePose *o);
void     smoke_birth(const SmokePlan *p, uint64_t seed, int32_t i, int32_t pull, const SmokePose *o, int64_t t, int32_t at[3], int32_t spin[3]);
float    smoke_lump(const SmokePlan *p, uint64_t seed, int32_t i, int32_t born);   /* how thick the breath is about parcel i, from 0 to 1 */
int32_t  smoke_stirred(int64_t t, int32_t out[5]);       /* a finger in the smoke: place and speed on the camera's plane, and the plane */
int32_t  smoke_pulling(const SmokePlan *p, int64_t t);   /* the pull that holds it at date t, or -1 */
int32_t  smoke_near(const SmokePlan *p, int32_t pull, int64_t t);    /* how near the lips it is held then, in 1/32,768 */
int32_t  smoke_lungs(const SmokePlan *p, int64_t t);     /* parcels in the lungs */
void     smoke_lean(const SmokePlan *p, const SmokeAsh *a, int64_t t, int32_t out[3]);     /* how far the end of the ash leans out, in places */
void     smoke_ash_new(SmokeAsh *a);
typedef struct { uint32_t pose; int32_t salt, room; int64_t at; float of[12]; } SmokeKept;      /* what the last sight said of the room and of the coal */
SmokeKept *smoke_kept(const void *scratch);
int32_t  smoke_lost(const void *scratch);                                 /* grains of ash that did not come back as they left */

/* ── the law ───────────────────────────────────────────────────────────────────────────────────── */

uint64_t smoke_scratch_bytes(void);
void     smoke_arrive(SmokeWorld *w, void *scratch, const uint64_t seed[2]);
void     smoke_run(SmokeWorld *w, void *scratch, int32_t dates);           /* signed: the law or its inverse. a register it touches is left open */
void     smoke_close(SmokeWorld *w, void *scratch);                         /* the open registers in their 4,096 bytes, when they are asked for */
int32_t  smoke_first(const SmokePlan *p, int64_t t);                        /* every parcel below it has come to rest by a date */
const SmokePlan *smoke_plan_of(const SmokeWorld *w, void *scratch, const int32_t **born, const int32_t **out);
int32_t  smoke_place(const void *scratch, int32_t i, int32_t at[3]);       /* the middle of its films in the chamber; its crowd */
const int32_t *smoke_density(const void *scratch);
int32_t  smoke_live(const void *scratch);                                   /* parcels in the chamber */
void     smoke_stats(const void *scratch, int32_t out[6]);
#endif
