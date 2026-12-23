/* softpoint.h: what touches the glass, carried into the world.
 *
 * liquidlight gives every device pixel one observer and asks it, once a frame, what light arrives there. softpoint gives
 * every finger one point and asks it, once a date, what it gives. a point stands on an observer. the observer already
 * holds the address of the grain whose light it shows, so a touch goes down the line the light came up: one read, and no
 * search for what was hit.
 *
 * what a point gives is a difference: a potential at the place it stands on now, less the same potential at the place the
 * world last took it from. along a path the differences add up to the two ends. across the pad they add up to the whole.
 * with the ends exchanged they take all of it back. so a thousand events are one touch, nothing is queued, nothing is
 * rounded away, no handler and no history is kept, and a point that has not moved gives nothing and writes nothing. */
#ifndef SOFTPOINT_H
#define SOFTPOINT_H
#include <stdint.h>
#include <stddef.h>

#if defined(__wasm__) && !defined(COLONY_CAVITY_SHIM)                /* linked into one module with others, only what is called stays */
#define SP_API __attribute__((visibility("default"), used))
#else
#define SP_API
#endif

enum { SP_POINTS = 16, SP_BYTES = 512, SP_PX = 256 };              /* a place is counted in 1/256 of a device pixel */
enum { SP_SLEEP = 0, SP_MEET = 1, SP_MOVE = 2, SP_LEAVE = 3 };     /* how a point wakes at a date */

typedef struct {                       /* 16 bytes a finger */
    int32_t  x, y;                     /* where it stands on the glass */
    uint32_t held;                     /* in the world, the address of what it stands on. on the glass, the name the host gave the finger */
    uint32_t word;                     /* turns [3:0], odd while it is down · radius of its pad in 1/4 px [15:4] · the date it met what it stands on [31:16] */
} SpPoint;

typedef struct {                       /* 512 bytes: the whole of touch */
    SpPoint glass[SP_POINTS];          /* where each finger is. the host writes it as often as it likes */
    SpPoint world[SP_POINTS];          /* where the world last took it from */
} SpPlane;
_Static_assert(sizeof(SpPoint) == 16 && sizeof(SpPlane) == SP_BYTES, "sixteen points and two planes");

/* ── the glass's side: bytes, as often as they come ────────────────────────────────────────────── */

SP_API int32_t  sp_put(SpPlane *p, uint32_t name, int32_t x, int32_t y, uint32_t pad4);    /* this finger is here now, its pad this wide. returns its point, -1 when all sixteen are down */
SP_API int32_t  sp_move(SpPlane *p, uint32_t name, int32_t x, int32_t y, uint32_t pad4);   /* the same for one that is down already, and nothing for any other */
SP_API int32_t  sp_off(SpPlane *p, uint32_t name);                                         /* it has left the glass where it last was */

/* ── the world's side: once a date ─────────────────────────────────────────────────────────────── */

SP_API uint32_t sp_awake(const SpPlane *p);                                    /* a bit for each point that wakes */
SP_API uint32_t sp_wake(const SpPlane *p, uint32_t f);                         /* why it wakes. a touch that came and went between two dates still meets, then leaves */
SP_API void     sp_meet(SpPlane *p, uint32_t f, uint32_t held, uint32_t date); /* it stands on what the observer under it holds */
SP_API int64_t  sp_gear(int64_t x, int64_t num, int64_t den);                  /* the potential of a gear: the floor of num x / den */
SP_API int64_t  sp_give(const SpPlane *p, uint32_t f, uint32_t axis, int64_t num, int64_t den);    /* what it gives across (0) or down (1) */
SP_API uint32_t sp_stood(const SpPlane *p, uint32_t f, uint32_t date);         /* the dates it has stood there */
SP_API void     sp_pair(const SpPlane *p, uint32_t a, uint32_t b, int64_t out[8]);         /* two fingers: their sum and difference on the glass, then in the world */
SP_API void     sp_take(SpPlane *p, uint32_t f);                               /* the world's point steps to the glass's */

/* ── the pad: one point, shared softly ─────────────────────────────────────────────────────────── */

SP_API uint32_t sp_root(uint64_t v);                                           /* the floor of the square root */
SP_API uint32_t sp_dome(uint32_t a, uint64_t rr);                              /* hertz: the pressure r from the middle of a pad of radius a, the root of a^2 - r^2 */
SP_API uint64_t sp_press(uint32_t a, uint32_t round);                          /* hertz: the load that makes the pad this wide, a^3 / round */
SP_API uint64_t sp_share(int64_t whole, const uint32_t *weight, uint32_t n, int64_t *part);    /* parts that add up to the whole, each within one of its due */

/* ── a touch that stays in the world, and its seal ─────────────────────────────────────────────── */

SP_API void     sp_pass(uint32_t a[4], uint32_t b[4]);                         /* a point and a site change places. twice is nothing at all */
SP_API void     sp_seal(const SpPlane *p, const uint32_t key[4], uint32_t out[4]);         /* linear over 2^31 - 1, joined like liquidlight's */
#endif
