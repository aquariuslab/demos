#include "graph.h"
#include <stdlib.h>
#include <string.h>

void probability(const amplitude *v,mpz_t s,mpz_t t) {
    mpz_srcptr a=v->z[0], b=v->z[1], c=v->z[2], d=v->z[3];
    mpz_set_ui(s,0);
    for (unsigned k=0;k<4;k++) mpz_addmul(s,v->z[k],v->z[k]);
    mpz_mul(t,a,b); mpz_submul(t,a,d); mpz_addmul(t,c,b); mpz_addmul(t,c,d);
}
typedef struct { uint64_t level; id k; } entry;
static int descending(const void *x,const void *y) {
    uint64_t a=((const entry *)x)->level,b=((const entry *)y)->level;
    return (a<b)-(a>b);
}
/* Send exact path multiplicities from parent to child. Free each count
   after the last incoming edge. No basis addresses are enumerated. */
int normalized(graph *h,id root,size_t power) {
    entry *list=calloc(h->live,sizeof(entry));
    mpz_t *weight=calloc(h->n,sizeof(mpz_t));
    if (!list || !weight) { free(list); free(weight); fault(h,"insufficient memory for norm"); }
    size_t n=0;
    for (id i=1;i<h->n;i++) if (h->v[i].value || h->v[i].level) {
        list[n++]=(entry){h->v[i].level,i}; mpz_init(weight[i]);
    }
    qsort(list,n,sizeof(entry),descending);
    mpz_set_ui(weight[root],1);
    mpz_t s,t,u,v; mpz_inits(s,t,u,v,NULL);
    for (size_t i=0;i<n;i++) {
        id k=list[i].k; branch b=h->v[k];
        if (mpz_sgn(weight[k])) {
            if (b.level) {
                if (b.lo) mpz_add(weight[b.lo],weight[b.lo],weight[k]);
                mpz_add(weight[b.hi],weight[b.hi],weight[k]);
            } else {
                probability(b.value,u,v);
                mpz_addmul(s,u,weight[k]); mpz_addmul(t,v,weight[k]);
            }
        }
        mpz_clear(weight[k]);
    }
    mpz_set_ui(u,0); mpz_setbit(u,power);
    int ok=mpz_cmp(u,s)==0 && !mpz_sgn(t) && n==h->live;
    mpz_clears(s,t,u,v,NULL);
    free(list); free(weight); return ok;
}
static int read_leaf(const graph *h,id k,const char *label,qr_visit visit,void *user) {
    const amplitude *v=h->v[k].value;
    mpz_t s,t; mpz_inits(s,t,NULL); probability(v,s,t);
    int result=visit(user,label,v->z[0],v->z[1],v->z[2],v->z[3],s,t);
    mpz_clears(s,t,NULL); return result;
}
int sample_at(graph *h,id k,const uint64_t *ones,size_t n,qr_visit visit,void *user) {
    while (h->v[k].level) {
        branch b=h->v[k]; uint64_t at=b.level-1;
        if (n && ones[n-1]>at) { k=0; break; }
        if (n && ones[n-1]==at) { --n; k=b.hi; } else k=b.lo;
    }
    return read_leaf(h,n?0:k,"probe",visit,user);
}
/* Full-width strings are constructed only for an explicit all-output
   request. A stack entry visits one edge, regardless of index gaps. */
int enumerate(graph *h,id root,size_t width,qr_visit visit,void *user) {
    if (width==SIZE_MAX) return 1;
    char *bits=malloc(width+1);
    task *path=calloc(h->live+1,sizeof(task));
    if (!bits || !path) { free(bits); free(path); return 1; }
    memset(bits,'0',width); bits[width]=0;
    size_t n=1; path[0].x=root; int status=0;
    while (n && !status) {
        task *t=&path[n-1]; branch b=h->v[t->x];
        if (!b.level) { status=read_leaf(h,t->x,bits,visit,user); n--; }
        else if (!t->phase) {
            t->phase=1;
            if (b.lo) path[n++]=(task){.x=b.lo};
        } else if (t->phase==1) {
            t->phase=2; bits[width-b.level]='1';
            path[n++]=(task){.x=b.hi};
        } else { bits[width-b.level]='0'; n--; }
    }
    free(path); free(bits); return status;
}
