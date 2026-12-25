#ifndef QR_GRAPH_H
#define QR_GRAPH_H
#include "qrun.h"
#include <setjmp.h>

typedef size_t id;
typedef struct { mpz_t z[4]; } amplitude;
typedef struct {
    uint64_t level, hash, support;
    id lo,hi,refs,link;
    amplitude *value;
} branch;
typedef struct { id a,b,result; uint64_t epoch; } memo;
typedef struct { id x,y,left; uint64_t level; unsigned phase; } task;
typedef struct {
    branch *v;
    id *table, *drop;
    size_t n,free_head,cap,live,ndrop,drop_cap;
    memo *cache;
    size_t used, cache_cap;
    uint64_t epoch;
    task *stack;
    size_t stack_cap;
    amplitude tmp;
    qr_result *stats;
    jmp_buf fault;
    const char *why;
} graph;

enum action { LOW, HIGH, JOIN, SUM, DIFF, HALF_SUM, HALF_DIFF, ROTATE };
void start_graph(graph *h,qr_result *stats);
void end_graph(graph *h);
id fork_at(graph *h,uint64_t level,id lo,id hi);
id apply(graph *h,int op,uint64_t at,id a,id b);
void commit(graph *h,id old,id root);
_Noreturn void fault(graph *h,const char *reason);
void *resize(graph *h,void *base,size_t n,size_t width);
void probability(const amplitude *v,mpz_t s,mpz_t t);
int normalized(graph *h,id root,size_t power);
int enumerate(graph *h,id root,size_t width,qr_visit visit,void *user);
int sample_at(graph *h,id root,const uint64_t *ones,size_t n,qr_visit visit,void *user);
#endif
