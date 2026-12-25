/* Thread.ghz, parityWire and nondemolition in the native gate interface.
   Each read uses one fresh record site. The tape grows by 4*n-1 gates.
   Only the two occupied paths before and after a read are exported. */
#include "../qrun.h"
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *prepare(qr_program *p,uint64_t n,int minus) {
    /* Density.lean assigns the minus sign to the all-zero path. */
    const char *err=qr_add(p,Q_H,0,0);
    if (!err && minus) err=qr_add(p,Q_Z,0,0);
    if (!err && minus) err=qr_add(p,Q_X,0,0);
    for (uint64_t i=1;!err && i<n;i++) err=qr_add(p,Q_CX,i-1,i);
    return err;
}

static const char *read_sign(qr_program *p,uint64_t n,uint64_t carrier,uint64_t record) {
    const char *err=NULL;
    size_t first=p->used;
    for (uint64_t i=0;!err && i<n;i++) err=qr_add(p,Q_H,i,0);
    for (uint64_t i=0;!err && i<n;i++)
        if (i!=carrier) err=qr_add(p,Q_CX,i,carrier);
    size_t end=p->used;
    if (!err) err=qr_add(p,Q_CX,carrier,record);
    /* H and CX are self-adjoint. Undo the braid and retain the record. */
    while (!err && end>first) {
        qr_gate g=p->data[--end];
        err=qr_add(p,g.op,g.a,g.b);
    }
    return err;
}

typedef struct {
    uint64_t n,reads;
    int minus;
    unsigned seen;
} check;

static int branch(void *ctx,const char *bits,mpz_srcptr a,mpz_srcptr b,mpz_srcptr c,
                  mpz_srcptr d,mpz_srcptr s,mpz_srcptr t) {
    check *v=ctx;
    /* Most significant sites come first. Every record must equal the sign. */
    for (uint64_t i=0;i<v->reads;i++)
        if (bits[i]!='0'+v->minus) return 1;
    const char *data=bits+v->reads;
    int one=data[0]=='1';
    if (strspn(data,one?"1":"0")!=v->n || (v->seen & (1u<<one))) return 1;
    /* After r reads the denominator is sqrt(2)^(1+2*n*r).
       Check the entire signed numerator and probability in integers. */
    mpz_t expected;
    mpz_init_set_ui(expected,1);
    mpz_mul_2exp(expected,expected,v->n*v->reads);
    if (!one && v->minus) mpz_neg(expected,expected);
    int ok=!mpz_cmp(a,expected) && !mpz_sgn(b) && !mpz_sgn(c) && !mpz_sgn(d);
    mpz_mul(expected,expected,expected);
    ok=ok && !mpz_cmp(s,expected) && !mpz_sgn(t);
    mpz_clear(expected);
    if (ok) v->seen|=1u<<one;
    return !ok;
}

static int run(uint64_t n,const uint64_t *carriers,size_t count,int minus) {
    qr_program p={0};
    qr_result r={0};
    const char *err=prepare(&p,n,minus);
    size_t reads=0;
    while (!err) {
        check v={n,reads,minus,0};
        err=qr_run(&p,n+reads,NULL,branch,&v,&r);
        if (!err && (v.seen!=3 || r.support!=2 || r.power!=1+2*n*reads))
            err="branch, phase or normalization mismatch";
        if (!err && (!r.returned || r.restored_nodes!=1 || r.gates!=p.used ||
                     r.pbit_words_rewound!=3*r.gates || r.boundary_bytes!=4096 ||
                     r.bank_bytes!=237600))
            err="storage or return mismatch";
        if (err || reads==count) break;
        err=read_sign(&p,n,carriers[reads],n+reads);
        reads++;
    }
    qr_free(&p);
    if (err) {
        fprintf(stderr,"sites=%" PRIu64 " minus=%d reads=%zu: %s\n",n,minus,reads,err);
        return 1;
    }
    printf("sites=%" PRIu64 " ghz=%c basis=1/2,1/2 carriers=",n,minus?'-':'+');
    for (size_t i=0;i<count;i++) printf("%s%" PRIu64,i?",":"",carriers[i]);
    printf(" records=");
    for (size_t i=0;i<count;i++) putchar('0'+minus);
    printf(" phase=exact gates=%" PRIu64 " page_bytes=%" PRIu64 " bank_bytes=%" PRIu64
           " peak_nodes=%" PRIu64 " peak_table_bytes=%" PRIu64 " restored=1\n",
           r.gates,r.boundary_bytes,r.bank_bytes,r.peak_nodes,r.peak_node_bytes);
    return 0;
}

static int both(uint64_t n,const uint64_t *carriers,size_t count) {
    return run(n,carriers,count,0) || run(n,carriers,count,1);
}

static int parse(const char *arg,uint64_t *out) {
    char *end=NULL;
    errno=0;
    uintmax_t v=strtoumax(arg,&end,10);
    if (errno || *end || *arg<'0' || *arg>'9' || v>UINT64_MAX) return 0;
    *out=v;
    return 1;
}

int main(int argc,char **argv) {
    if (argc==1) {
        const uint64_t single[]={0},all[]={0,1,2,0},wide[]={63};
        return both(1,single,1) || both(3,all,4) || both(128,wide,1);
    }
    uint64_t n;
    if (argc<3 || !parse(argv[1],&n) || !n || n>UINT64_MAX-(uint64_t)(argc-2)) {
        fputs("usage: distinguish sites carrier [carrier ...]\n",stderr);
        return 2;
    }
    size_t count=(size_t)argc-2;
    uint64_t *carriers=calloc(count,sizeof(*carriers));
    if (!carriers) { fputs("insufficient memory for carriers\n",stderr); return 1; }
    for (size_t i=0;i<count;i++) {
        if (!parse(argv[i+2],&carriers[i]) || carriers[i]>=n) {
            fputs("carrier must be a zero-based data site\n",stderr);
            free(carriers);
            return 2;
        }
    }
    int status=both(n,carriers,count);
    free(carriers);
    return status;
}
