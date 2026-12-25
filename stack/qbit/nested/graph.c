/* Each nonterminal splits one qbit coordinate. A missing coordinate
   has children (self,zero). Repeated subtrees share one immutable id.
   Slot zero is the zero function, slot one the coefficient tuple 1. */
#include "graph.h"
#include <stdlib.h>
#include <string.h>

_Noreturn void fault(graph *h,const char *why) {
    h->why=why; longjmp(h->fault,1);
}
void *resize(graph *h,void *base,size_t n,size_t width) {
    if (width && n>SIZE_MAX/width) fault(h,"address space exhausted");
    void *p=realloc(base,n*width);
    if (!p) fault(h,"insufficient memory for the nested graph");
    return p;
}
static size_t bigger(graph *h,size_t n) {
    if (n>SIZE_MAX/2) fault(h,"address size exhausted");
    return n?2*n:64;
}
static uint64_t fold(uint64_t a,uint64_t b) {
    a^=b+UINT64_C(0x9e3779b97f4a7c15)+(a<<6)+(a>>2);
    a=(a^(a>>30))*UINT64_C(0xbf58476d1ce4e5b9);
    return a^(a>>29);
}
static void extend(graph *h) {
    size_t next=bigger(h,h->cap);
    h->v=resize(h,h->v,next,sizeof(branch));
    h->table=resize(h,h->table,next,sizeof(id));
    memset(h->table,0,next*sizeof(id));
    for (id k=1;k<h->n;k++) {
        branch *b=h->v+k;
        if (!b->level && !b->value) continue;
        size_t j=b->hash&(next-1);
        b->link=h->table[j]; h->table[j]=k;
    }
    h->cap=next;
    h->stats->peak_node_bytes=next*sizeof(branch);
}
static void candidate(graph *h,id k) {
    if (h->ndrop==h->drop_cap) {
        h->drop_cap=bigger(h,h->drop_cap);
        h->drop=resize(h,h->drop,h->drop_cap,sizeof(id));
    }
    h->drop[h->ndrop++]=k;
}
static id insert(graph *h,branch v) {
    if (!h->free_head && h->n==h->cap) extend(h);
    id k=h->free_head;
    if (k) h->free_head=h->v[k].link;
    else k=h->n++;
    size_t slot=v.hash&(h->cap-1);
    v.link=h->table[slot]; h->table[slot]=k;
    h->v[k]=v;
    if (++h->live>h->stats->peak_nodes) h->stats->peak_nodes=h->live;
    candidate(h,k);
    return k;
}
static amplitude *new_value(graph *h,const amplitude *src) {
    amplitude *p=resize(h,NULL,1,sizeof(*p));
    for (unsigned j=0;j<4;j++) mpz_init_set(p->z[j],src->z[j]);
    return p;
}
static void clear_value(amplitude *p) {
    for (unsigned j=0;j<4;j++) mpz_clear(p->z[j]);
}
static int equal(const amplitude *a,const amplitude *b) {
    for (unsigned j=0;j<4;j++) if (mpz_cmp(a->z[j],b->z[j])) return 0;
    return 1;
}
static id terminal(graph *h) {
    amplitude *v=&h->tmp;
    uint64_t key=0;
    int nz=0;
    for (unsigned j=0;j<4;j++) {
        mpz_srcptr x=v->z[j];
        size_t bits=mpz_sizeinbase(x,2);
        if (bits>h->stats->peak_coeff_bits) h->stats->peak_coeff_bits=bits;
        nz|=mpz_sgn(x)!=0;
        key=fold(fold(key,mpz_get_ui(x)),2*bits+(mpz_sgn(x)<0));
    }
    if (!nz) return 0;
    for (id k=h->table[key&(h->cap-1)]; k; k=h->v[k].link) {
        branch *b=h->v+k;
        if (!b->level && b->hash==key && equal(v,b->value)) return k;
    }
    id k=insert(h,(branch){.hash=key,.support=1});
    h->v[k].value=new_value(h,v);
    return k;
}
id fork_at(graph *h,uint64_t level,id lo,id hi) {
    if (!hi) return lo;
    if (level<=h->v[lo].level || level<=h->v[hi].level)
        fault(h,"qbit levels out of order");
    uint64_t key=fold(fold(level,lo),hi);
    for (id k=h->table[key&(h->cap-1)]; k; k=h->v[k].link) {
        branch *b=h->v+k;
        if (b->level==level && b->lo==lo && b->hi==hi) return k;
    }
    uint64_t a=h->v[lo].support,b=h->v[hi].support;
    if (lo) h->v[lo].refs++;
    h->v[hi].refs++;
    return insert(h,(branch){.level=level,.hash=key,.lo=lo,.hi=hi,
                 .support=UINT64_MAX-a<b?UINT64_MAX:a+b});
}
/* The current root owns one reference. During an instruction the work
   list protects newly interned nodes until all consumers have run. */
void commit(graph *h,id old,id root) {
    if (!root) fault(h,"a unitary gate produced the zero state");
    h->v[root].refs++;
    if (old && !--h->v[old].refs) candidate(h,old);
    while (h->ndrop) {
        id k=h->drop[--h->ndrop]; branch *b=&h->v[k];
        if (b->refs || (!b->level && !b->value)) continue;
        id *link=&h->table[b->hash&(h->cap-1)];
        while (*link!=k) link=&h->v[*link].link;
        *link=b->link;
        if (b->value) { clear_value(b->value); free(b->value); }
        if (b->lo && !--h->v[b->lo].refs) candidate(h,b->lo);
        if (b->hi && !--h->v[b->hi].refs) candidate(h,b->hi);
        *b=(branch){.link=h->free_head}; h->free_head=k; h->live--;
    }
}
void start_graph(graph *h,qr_result *stats) {
    h->stats=stats;
    for (unsigned j=0;j<4;j++) mpz_init(h->tmp.z[j]);
    extend(h);
    h->v[0]=(branch){0}; h->n=1;
    h->v[0].value=new_value(h,&h->tmp);
    mpz_set_ui(h->tmp.z[0],1);
    if (terminal(h)!=1) fault(h,"missing unit terminal");
}
void end_graph(graph *h) {
    for (id k=0;k<h->n;k++) if (h->v[k].value) {
        clear_value(h->v[k].value); free(h->v[k].value);
    }
    clear_value(&h->tmp);
    free(h->table); free(h->v); free(h->stack); free(h->cache); free(h->drop);
}

static id arithmetic(graph *h,int op,id a,id b) {
    amplitude *x=h->v[a].value,*y=h->v[b].value;
    int neg=op==DIFF || op==HALF_DIFF;
    for (unsigned j=0;j<4;j++) {
        mpz_ptr p=h->tmp.z[j];
        if (op>=ROTATE) {
            unsigned e=j+(unsigned)(op-ROTATE);
            mpz_ptr dest=h->tmp.z[e&3];
            if (e&4) mpz_neg(dest,x->z[j]); else mpz_set(dest,x->z[j]);
        } else {
            if (neg) mpz_sub(p,x->z[j],y->z[j]); else mpz_add(p,x->z[j],y->z[j]);
            if (op==HALF_SUM || op==HALF_DIFF) {
                if (mpz_odd_p(p)) fault(h,"inverse H received an odd numerator");
                mpz_tdiv_q_2exp(p,p,1);
            }
        }
    }
    return terminal(h);
}

static memo *slot(memo *table,size_t cap,uint64_t epoch,id a,id b) {
    size_t i=fold(a,b)&(cap-1);
    while (table[i].epoch==epoch && (table[i].a!=a || table[i].b!=b))
        i=(i+1)&(cap-1);
    return &table[i];
}
static void remember(graph *h,id x,id y,id result) {
    if (2*h->used>=h->cache_cap) {
        size_t n=bigger(h,h->cache_cap);
        memo *t=resize(h,NULL,n,sizeof(memo));
        memset(t,0,n*sizeof(memo));
        for (size_t i=0;i<h->cache_cap;i++) {
            memo m=h->cache[i];
            if (m.epoch==h->epoch) *slot(t,n,h->epoch,m.a,m.b)=m;
        }
        free(h->cache); h->cache=t; h->cache_cap=n;
    }
    *slot(h->cache,h->cache_cap,h->epoch,x,y)=(memo){x,y,result,h->epoch};
    h->used++;
}
static id child(const graph *h,id n,uint64_t at,int high) {
    const branch *b=&h->v[n];
    if (b->level!=at) return high?0:n;
    return high?b->hi:b->lo;
}
static void push(graph *h,size_t n,id x,id y) {
    if (n==h->stack_cap) {
        h->stack_cap=bigger(h,h->stack_cap);
        h->stack=resize(h,h->stack,h->stack_cap,sizeof(task));
    }
    h->stack[n]=(task){.x=x,.y=y};
}
/* Split, merge, or map one operation across an ordered pair of nested
   coordinates. A shared child pair is evaluated once per traversal.
   Explicit frames keep the native call stack independent of depth. */
id apply(graph *h,int op,uint64_t at,id a,id b) {
    if (++h->epoch==0) {
        if (h->cache_cap) memset(h->cache,0,h->cache_cap*sizeof(memo));
        h->epoch=1;
    }
    h->used=0;
    size_t top=0; id result=0;
    push(h,top++,a,b);
    while (top) {
        task *p=&h->stack[top-1]; id x=p->x,y=p->y;
        if (p->phase==2) {
            result=fork_at(h,p->level,p->left,result);
            remember(h,x,y,result); --top; continue;
        }
        if (p->phase==1) {
            p->left=result; p->phase=2;
            id hi=child(h,x,p->level,1), hj=child(h,y,p->level,1);
            push(h,top++,hi,hj); continue;
        }
        if (h->used) {
            memo *m=slot(h->cache,h->cache_cap,h->epoch,x,y);
            if (m->epoch==h->epoch) { result=m->result; --top; continue; }
        }
        uint64_t u=h->v[x].level, v=h->v[y].level;
        uint64_t d=u>v?u:v;
        if (!x && !y) result=0;
        else if (op<=HIGH && d<=at) result=child(h,x,at,op==HIGH);
        else if (op==JOIN && (!y || d<at)) result=fork_at(h,at,x,y);
        else if (op==SUM && !x) result=y;
        else if ((op==SUM || op==DIFF) && !y) result=x;
        else if ((op==DIFF || op==HALF_DIFF) && x==y) result=0;
        else if (op==HALF_SUM && x==y) result=x;
        else if (op==ROTATE) result=x;
        else if (!d) result=arithmetic(h,op,x,y);
        else {
            if (op==JOIN && d==at) fault(h,"join expects a split pair");
            p->level=d; p->phase=1;
            id lo=child(h,x,d,0), lj=child(h,y,d,0);
            push(h,top++,lo,lj); continue;
        }
        --top;
    }
    return result;
}
