#include "tape.h"
#include "native/pbit/pbit_window.h"
#include <stdlib.h>
#include <string.h>

static int formed(const qr_program *p) {
    return p && p->used <= p->capacity && p->capacity <= SIZE_MAX / sizeof(qr_gate)
           && (!p->capacity || p->data);
}

static int valid(qr_gate x) {
    return x.op <= Q_SWAP && (x.op < Q_CX ? x.b == 0 : x.a != x.b);
}

/* Reserve a whole expansion before changing the length. */
static const char *append(qr_program *p, const qr_gate *seq, size_t n) {
    if (!formed(p)) return "invalid program";
    const size_t limit = SIZE_MAX / sizeof(qr_gate);
    if (n > limit - p->used) return "program exceeds addressable memory";
    const size_t needed = p->used + n;
    if (needed > p->capacity) {
        size_t count = p->capacity ? p->capacity : 16;
        while (count < needed) count = count > limit / 2 ? needed : count * 2;
        qr_gate *data = realloc(p->data, count * sizeof(*data));
        if (!data) return "could not allocate program storage";
        p->data = data;
        p->capacity = count;
    }
    memcpy(p->data + p->used, seq, n * sizeof(*seq));
    p->used = needed;
    return NULL;
}

const char *qr_add(qr_program *p, uint64_t g, uint64_t a, uint64_t b) {
    const qr_gate x = {g, a, b};
    if (!valid(x)) return "invalid gate or operands";
    return append(p, &x, 1);
}

/* Exact Toffoli sequence from colonytech/qbit, bin/exact.mjs. */
const char *qr_ccx(qr_program *p, uint64_t a, uint64_t b, uint64_t c) {
    if (a == b || a == c || b == c) return "ccx needs three distinct sites";
    const qr_gate seq[] = {
        {Q_H,c,0}, {Q_CX,b,c}, {Q_TDG,c,0}, {Q_CX,a,c}, {Q_T,c,0},
        {Q_CX,b,c}, {Q_TDG,c,0}, {Q_CX,a,c}, {Q_T,b,0}, {Q_T,c,0},
        {Q_H,c,0}, {Q_CX,a,b}, {Q_T,a,0}, {Q_TDG,b,0}, {Q_CX,a,b}
    };
    return append(p, seq, sizeof(seq) / sizeof(*seq));
}

void qr_free(qr_program *p) {
    if (p) {
        free(p->data);
        *p = (qr_program){0};
    }
}

/* The page has five header words and 41 three-word instructions.
   The next window reuses those same particles, in either direction. */
enum { BLOCK=BATCH, FIELDS=3 };
static int fill(void *ctx,uint32_t offset,uint64_t word) {
    qr_page *p=ctx;
    unsigned i=START+offset;
    if (qr_read(p,i)) return 1;
    qr_put(p,i,word);
    return qr_read(p,i)!=word;
}
static const char *transfer(const qr_gate *src,size_t n,qr_page *dst) {
    uint64_t fields[BLOCK*FIELDS];
    for (size_t k=0;k<n;k++) {
        fields[3*k]=src[k].op; fields[3*k+1]=src[k].a; fields[3*k+2]=src[k].b;
    }
    return pbit_visit_window(fields,(uint32_t)n*FIELDS,fill,dst);
}

const char *qr_feed(const qr_program *p, qr_page *page, int reverse,
                    const char *(*act)(void *, qr_gate), void *ctx,
                    size_t *rewound) {
    if (!formed(p) || !act || !rewound) return "invalid tape reader";
    if (*rewound > SIZE_MAX - p->used) return "rewind counter overflow";
    for (size_t i = 0; i < p->used; ++i)
        if (!valid(p->data[i])) return "invalid instruction in tape";
    if (pbit_undo_depth() || pbit_vault_count() || pbit_undo_overflow_count() ||
        !pbit_verify_vault()) return "pbit tape requires an empty, intact bank";


    for (size_t left = p->used; left; ) {
        const size_t n = left < BLOCK ? left : BLOCK;
        const size_t first = reverse ? left - n : p->used - left;
        const char *err = transfer(p->data + first, n, page);
        if (err) return err;
        qr_put(page,COUNT,n);
        if (!qr_intact(page)) return "invalid qbit page on tape entry";
        *rewound += n;
        for (size_t i = 0; i < n; ++i) {
            unsigned pos = START + FIELDS*(unsigned)(reverse ? n-1-i : i);
            qr_gate gate = {qr_read(page,pos),qr_read(page,pos+1),qr_read(page,pos+2)};
            err = act(ctx, gate);
            if (err) return err;
        }
        if (qr_read(page,COUNT)!=n || !qr_intact(page)) return "invalid qbit page on tape exit";
        for (unsigned k=0; k<n; ++k) {
            const qr_gate w=p->data[first+k];
            const uint64_t fields[]={w.op,w.a,w.b};
            for (unsigned f=0; f<FIELDS; ++f) {
                const unsigned pos=START+FIELDS*k+f;
                uint64_t v=qr_read(page,pos)^fields[f];
                if (v) return "instruction changed during execution";
                qr_put(page,pos,v);
            }
        }
        qr_put(page,COUNT,qr_read(page,COUNT)^n);
        left -= n;
    }
    return NULL;
}
