/* Activate every site, then couple the highest and lowest sites. Read one
   coordinate without visiting its siblings. Repeat at any selected width. */
#include "../qrun.h"
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

static int observe(void *ctx,const char *bits,mpz_srcptr a,mpz_srcptr b,
                   mpz_srcptr c,mpz_srcptr d,mpz_srcptr s,mpz_srcptr t) {
    (void)bits;
    int *ok=ctx;
    *ok=!mpz_sgn(a) && !mpz_cmp_si(b,-1) && !mpz_sgn(c) && !mpz_sgn(d)
          && !mpz_cmp_ui(s,1) && !mpz_sgn(t);
    return !*ok;
}

static int scan(uint64_t n) {
    if (n<2) { fputs("the two-site coupling needs at least two sites\n",stderr); return 1; }
    qr_program p={0};
    const char *err=NULL;
    for (uint64_t i=0;i<n && !err;i++) err=qr_add(&p,Q_H,i,0);
    if (!err) err=qr_add(&p,Q_T,n-1,0);
    if (!err) err=qr_add(&p,Q_CZ,n-1,0);
    const uint64_t addr[]={0,n-1};
    qr_result r;
    int ok=0;
    if (!err) err=qr_probe(&p,n,NULL,addr,2,observe,&ok,&r);
    qr_free(&p);
    if (err) { fprintf(stderr,"%s\n",err); return 1; }
    if (!ok || !r.returned || r.power!=n || r.restored_nodes!=1 ||
        r.gates!=n+2 || r.pbit_words_rewound!=3*r.gates ||
        r.boundary_bytes!=4096 || r.bank_bytes!=237600 ||
        r.support!=(n>=64 ? UINT64_MAX : UINT64_C(1)<<n)) {
        fputs("phase, support, storage or return mismatch\n",stderr); return 1;
    }
    printf("active=%" PRIu64 " gates=%" PRIu64 " page_bytes=%" PRIu64
           " bank_bytes=%" PRIu64 " live_nodes=%" PRIu64 " peak_nodes=%" PRIu64
           " peak_table_bytes=%" PRIu64 " amplitude=-w/sqrt(2)^%" PRIu64
           " norm=1 restored=1\n",n,r.gates,r.boundary_bytes,r.bank_bytes,
           r.nodes,r.peak_nodes,r.peak_node_bytes,n);
    return 0;
}
int main(int argc,char **argv) {
    if (argc==1) return scan(16)||scan(128)||scan(4096)||scan(65536);
    for (int i=1;i<argc;i++) {
        char *end=NULL;
        errno=0;
        uintmax_t n=strtoumax(argv[i],&end,10);
        if (errno || *end || argv[i][0]<'0' || argv[i][0]>'9' || n>UINT64_MAX) return 2;
        if (scan(n)) return 1;
    }
    return 0;
}
