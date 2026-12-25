#include "graph.h"
#include "native/pbit/pbit_core.h"
#include "generated/circuit.inc"
#include <stdlib.h>
#include <string.h>

_Static_assert(sizeof(size_t)==8,"qrun needs a 64-bit target");
_Static_assert(sizeof(cursor)==72,"the decoded cursor has nine words");
_Static_assert(Q_X==0 && Q_Y==1 && Q_Z==2 && Q_S==3 && Q_SDG==4 && Q_H==5 &&
               Q_T==6 && Q_TDG==7 && Q_CX==8 && Q_CZ==9 && Q_SWAP==10,"qbit gate ids");

typedef struct {
    graph h;
    qr_page page;
    int reverse;
} machine;

static id exchange_one(graph *h,id k,uint64_t at) {
    id a=apply(h,LOW,at,k,0), b=apply(h,HIGH,at,k,0);
    return apply(h,JOIN,at,b,a);
}
static id cx(graph *h,id k,uint64_t u,uint64_t v) {
    id a=apply(h,LOW,u,k,0), b=apply(h,HIGH,u,k,0);
    if (!b) return k;
    id next=exchange_one(h,b,v);
    return apply(h,JOIN,u,a,next);
}
static id local_gate(graph *h,id root,uint64_t at,const cursor *w,int reverse) {
    id x=apply(h,LOW,at,root,0), y=apply(h,HIGH,at,root,0);
    if (w->mix[0]) {
        int inv=w->mix[0]==UINT64_MAX;
        id p=apply(h,inv?HALF_SUM:SUM,0,x,y);
        id q=apply(h,inv?HALF_DIFF:DIFF,0,x,y);
        return apply(h,JOIN,at,p,q);
    }
    if (w->exchange[0] && !reverse) { id z=x; x=y; y=z; }
    if (w->rotate[0]&7) x=apply(h,ROTATE+(int)(w->rotate[0]&7),0,x,0);
    if (w->rotate[1]&7) y=apply(h,ROTATE+(int)(w->rotate[1]&7),0,y,0);
    if (w->exchange[0] && reverse) { id z=x; x=y; y=z; }
    return apply(h,JOIN,at,x,y);
}
static id transform(graph *h,id root,qr_gate g,const cursor *w,int reverse) {
    uint64_t u=g.a+1,v=g.b+1;
    if (w->tradeSites[0]) {
        id k=cx(h,root,u,v);
        k=cx(h,k,v,u);
        return cx(h,k,u,v);
    }
    if (!w->control[0]) return local_gate(h,root,u,w,reverse);
    id x=apply(h,LOW,u,root,0),y=apply(h,HIGH,u,root,0);
    if (!y) return root;
    id z=local_gate(h,y,v,w,reverse);
    return apply(h,JOIN,u,x,z);
}
static const char *step(void *ctx,qr_gate g) {
    machine *m=ctx;
    qr_page *p=&m->page;
    uint64_t width=qr_read(p,WIDTH);
    if (g.a>=width || g.b>=width) return "site outside register";
    cursor before={0};
    before.root[0]=qr_read(p,ROOT);
    before.clock[0]=qr_read(p,CLOCK);
    before.power[0]=qr_read(p,POWER);
    cursor w=before;
    if (m->reverse) plan_back(&w,g.op); else plan(&w,g.op);
    id old=w.root[0];
    id next=transform(&m->h,old,g,&w,m->reverse);
    if (m->reverse) plan(&w,g.op); else plan_back(&w,g.op);
    if (memcmp(&before,&w,sizeof w)) return "gate plan did not uncompute";
    if (m->reverse) moveRoot_back(&w,(int64_t)(old^next),g.op);
    else moveRoot(&w,(int64_t)(old^next),g.op);
    if (w.root[0]!=next) return "coordinate transition failed";
    commit(&m->h,old,next);
    qr_put(p,ROOT,w.root[0]); qr_put(p,CLOCK,w.clock[0]); qr_put(p,POWER,w.power[0]);
    return NULL;
}

static const char *execute_program(machine *m,const qr_program *p,uint64_t sites,const char *basis,
                                   int probe,const uint64_t *ones,size_t n,qr_visit visit,void *user,qr_result *r) {
    graph *h=&m->h;
    start_graph(h,r);
    id origin=1;
    if (basis) {
        if (strlen(basis)!=sites || strspn(basis,"01")!=sites) return "invalid basis";
        for (size_t i=0;i<sites;i++)
            if (basis[sites-1-i]=='1') origin=fork_at(h,i+1,0,origin);
    }
    commit(h,0,origin);
    h->v[origin].refs++; /* pin the input for comparison, sharing its nodes */
    size_t seed_nodes=h->live;
    qr_page *page=&m->page;
    qr_clear(page); qr_put(page,ROOT,origin); qr_put(page,WIDTH,sites);
    r->sites=sites; r->boundary_bytes=sizeof *page; r->gates=p->used;
    pbit_init(1,51);
    r->bank_bytes=pbit_resident_slab_bytes();
    size_t fwd=0,back=0;
    const char *err=qr_feed(p,page,0,step,m,&fwd);
    if (err) return err;
    r->pbit_words_rewound=3*fwd;
    id result=qr_read(page,ROOT);
    r->power=qr_read(page,POWER); r->nodes=h->live; r->support=h->v[result].support;
    if (qr_read(page,CLOCK)!=p->used || fwd!=p->used || r->power>p->used)
        return "forward clock or tape mismatch";
    if (!normalized(h,result,r->power)) return "amplitude norm failed";
    int canceled=0;
    if (visit) canceled=probe ? sample_at(h,result,ones,n,visit,user)
                              : enumerate(h,result,sites,visit,user);
    m->reverse=1;
    err=qr_feed(p,page,1,step,m,&back);
    if (err) return err;
    r->restored_nodes=h->live;
    if (back!=fwd || h->live!=seed_nodes || h->v[origin].refs!=2 || !qr_intact(page))
        return "root or storage did not return";
    for (unsigned i=0;i<128;++i) {
        uint64_t wanted=i==WIDTH?sites:i==ROOT?origin:0;
        if (qr_read(page,i)!=wanted) return "boundary page did not return";
    }
    r->returned=1;
    return canceled?"output canceled or too large for a full address, use a sparse probe":NULL;
}
static const char *run(const qr_program *p,uint64_t sites,const char *basis,int probe,
                       const uint64_t *ones,size_t n,qr_visit visit,void *user,qr_result *out) {
    if (!out || !sites || !p || (n && !ones)) return "invalid run";
    if (probe && !visit) return "a probe needs a visitor";
    for (size_t i=0;i<n;++i)
        if (ones[i]>=sites || (i && ones[i-1]>=ones[i])) return "probe sites must be sorted and distinct";
    *out=(qr_result){0};
    machine *m=calloc(1,sizeof(machine));
    if (!m) return "could not allocate runtime";
    const char *err;
    if (setjmp(m->h.fault)) err=m->h.why;
    else err=execute_program(m,p,sites,basis,probe,ones,n,visit,user,out);
    end_graph(&m->h); free(m); return err;
}
const char *qr_run(const qr_program *p,uint64_t sites,const char *basis,
                   qr_visit visit,void *user,qr_result *out) {
    return run(p,sites,basis,0,NULL,0,visit,user,out);
}
const char *qr_probe(const qr_program *p,uint64_t sites,const char *basis,const uint64_t *ones,
                     size_t n,qr_visit visit,void *user,qr_result *out) {
    return run(p,sites,basis,1,ones,n,visit,user,out);
}
