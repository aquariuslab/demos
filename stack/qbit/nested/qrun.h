#ifndef QRUN_H
#define QRUN_H
#include "tape.h"
#include <gmp.h>

typedef struct {
    uint64_t sites, gates, power, boundary_bytes, pbit_words_rewound; /* per direction */
    uint64_t nodes, peak_nodes, peak_node_bytes, peak_coeff_bits, restored_nodes, bank_bytes;
    uint64_t support; /* Saturates at UINT64_MAX. */
    int returned;
} qr_result;

/* An optional export visits occupied addresses only. All pointers expire
   when the callback returns. A nonzero return cancels the export. */
typedef int (*qr_visit)(void *user,const char *bits,mpz_srcptr a,mpz_srcptr b,
                       mpz_srcptr c,mpz_srcptr d,mpz_srcptr s,mpz_srcptr t);
/* NULL basis prepares zero at every site without constructing a bit string.
   Single-threaded. Use one pbit owner. Release the program with qr_free. */
const char *qr_run(const qr_program *p,uint64_t sites,const char *basis,
                   qr_visit visit,void *user,qr_result *out);
const char *qr_probe(const qr_program *p,uint64_t sites,const char *basis,
                     const uint64_t *ones,size_t n,qr_visit visit,void *user,qr_result *out);
#endif
