#ifndef QRUN_TAPE_H
#define QRUN_TAPE_H

#include <stddef.h>
#include "boundary.h"
#include <stdint.h>
#include "native/qbit/qbit.h"

/* Start with qr_program p = {0}. The caller owns the instruction sequence. */
typedef struct { uint64_t op, a, b; } qr_gate;
typedef struct { qr_gate *data; size_t used, capacity; } qr_program;

const char *qr_add(qr_program *p, uint64_t g, uint64_t a, uint64_t b);
const char *qr_ccx(qr_program *p, uint64_t a, uint64_t b, uint64_t c);
void qr_free(qr_program *p);

/* The reader owns the pbit slab for the call. A nonzero reverse changes
   instruction order only. The callback supplies the operation or its adjoint.
   Keep the program unchanged until the call returns. The counter accumulates
   complete native instructions retrieved from pbit and rewound. */
const char *qr_feed(const qr_program *p, qr_page *page, int reverse,
                    const char *(*act)(void *, qr_gate), void *ctx,
                    size_t *rewound);
#endif
